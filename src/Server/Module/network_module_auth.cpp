#include "network_module_internal.h"

using namespace network_module_detail;

void INetworkModule::ProcessEmailDeliveryResults()
{
    if (!m_email_verification_service) return;

    for (CEmailVerificationService::SDeliveryResult& result :
         m_email_verification_service->TakeDeliveryResults())
    {
        const auto pending = m_email_delivery_requests.find(result.player_id);
        if (pending == m_email_delivery_requests.end() || pending->second != result.request_id) continue;
        m_email_delivery_requests.erase(pending);

        CPlayer* player = FindPlayerById(result.player_id);
        if (!player || !player->IsConnected()) continue;
        if (result.success)
            QueueAuthResult(*player, EAuthResultCode::VerificationCodeSent, "Verification code sent");
        else
            QueueAuthResult(*player, EAuthResultCode::Failed,
                            result.error.empty() ? "Verification email could not be delivered" : result.error);
    }
}

bool INetworkModule::RequestVerificationCode(CPlayer& player, const std::string& account_name,
                                              const std::string& email, bool registration)
{
    if (!m_email_verification_service)
    {
        QueueAuthResult(player, EAuthResultCode::Failed, "Email verification service is unavailable");
        return false;
    }

    std::uint64_t request_id = 0;
    std::string error;
    const CEmailVerificationService::EPurpose purpose = registration
                                                            ? CEmailVerificationService::EPurpose::Registration
                                                            : CEmailVerificationService::EPurpose::Binding;
    if (!m_email_verification_service->RequestCode(player.GetId(), account_name, email, player.GetRemoteAddress(),
                                                   purpose, request_id, error))
    {
        QueueAuthResult(player, EAuthResultCode::Failed,
                        error.empty() ? "Unable to request verification code" : error);
        return false;
    }

    m_email_delivery_requests.insert_or_assign(player.GetId(), request_id);
    m_auth_deadlines.insert_or_assign(
        player.GetId(), std::chrono::steady_clock::now() +
                            std::chrono::seconds(std::max(1, game_config::email_send_timeout_seconds) +
                                                 std::max(1, game_config::email_verification_ttl_seconds) +
                                                 auth_verification_grace_seconds));
    QueueAuthResult(player, EAuthResultCode::VerificationCodeSending, "Sending verification code");
    return true;
}

void INetworkModule::ClearPendingEmailAuthentication(std::uint32_t player_id)
{
    m_pending_verified_logins.erase(player_id);
    m_email_delivery_requests.erase(player_id);
}

void INetworkModule::CancelAuthenticationRequest(std::uint32_t player_id)
{
    auto pending = m_player_auth_requests.find(player_id);
    if (pending == m_player_auth_requests.end()) return;

    const std::uint64_t request_id = pending->second;
    m_player_auth_requests.erase(pending);
    m_pending_auth_requests.erase(
        std::remove_if(m_pending_auth_requests.begin(), m_pending_auth_requests.end(),
                       [request_id](const SPendingAuthRequest& request) { return request.request_id == request_id; }),
        m_pending_auth_requests.end());
}

bool INetworkModule::IsLoginRateLimited(const CPlayer& player, const std::string& account_name)
{
    const auto now = std::chrono::steady_clock::now();
    const auto window = std::chrono::seconds(auth_failure_window_seconds);
    for (auto entry = m_auth_failures.begin(); entry != m_auth_failures.end();)
    {
        if (now >= entry->second.blocked_until && now - entry->second.last_failure >= window)
            entry = m_auth_failures.erase(entry);
        else
            ++entry;
    }

    std::string key = player.GetRemoteAddress();
    key.push_back('\n');
    key += account_name;
    const auto found = m_auth_failures.find(key);
    if (found != m_auth_failures.end()) return now < found->second.blocked_until;
    return m_auth_failures.size() >= auth_failure_state_limit;
}

void INetworkModule::RecordLoginFailure(const CPlayer& player, const std::string& account_name)
{
    std::string key = player.GetRemoteAddress();
    key.push_back('\n');
    key += account_name;

    const auto now = std::chrono::steady_clock::now();
    SAuthFailureState& state = m_auth_failures[key];
    if (state.failures == 0 || now - state.last_failure >= std::chrono::seconds(auth_failure_window_seconds))
        state = {};
    state.last_failure = now;
    ++state.failures;
    if (state.failures < auth_failure_limit) return;

    const int exponent = std::clamp(state.failures - auth_failure_limit, 0, 3);
    state.blocked_until = now + std::chrono::seconds(auth_failure_lock_seconds * (1 << exponent));
}

void INetworkModule::ClearLoginFailures(const CPlayer& player, const std::string& account_name)
{
    std::string key = player.GetRemoteAddress();
    key.push_back('\n');
    key += account_name;
    m_auth_failures.erase(key);
}

INetworkModule::EPlayerBufferResult INetworkModule::HandleAuthRequest(CPlayer& player, const ClientAuthRequest& request)
{
    if (request.mode == ClientAuthRequest::Mode::SelectGarden)
    {
        std::string error;
        if (!player.IsAuthenticated() || player.GetAccountName() != request.name ||
            !m_player_lifecycle_service.SelectGardenFromMenu(player, m_server, error))
        {
            QueueAuthResult(player, EAuthResultCode::Failed, error.empty() ? "Login before selecting Garden" : error);
            return EPlayerBufferResult::Continue;
        }
        ResetSceneForStartMenu(player);
        if (!QueueAuthResult(player, EAuthResultCode::ReturnedToMenu, "Garden selected; saved location cleared") ||
            !QueueInventory(player))
            player.DetachSocket();
        return EPlayerBufferResult::Continue;
    }
    if (request.mode == ClientAuthRequest::Mode::ReturnToMenu)
    {
        std::string error;
        if (!player.IsAuthenticated() || player.GetAccountName() != request.name ||
            !m_player_lifecycle_service.ReturnToStartMenu(player, error))
        {
            QueueAuthResult(player, EAuthResultCode::Failed, error.empty() ? "Unable to return to the menu" : error);
            return EPlayerBufferResult::Continue;
        }
        ResetSceneForStartMenu(player);
        if (!QueueAuthResult(player, EAuthResultCode::ReturnedToMenu, "Returned to the start menu") || !QueueInventory(player))
        {
            // 身体退场已提交，保留 CPlayer 和 cp；重连后重新发送菜单基线。
            player.DetachSocket();
        }
        return EPlayerBufferResult::Continue;
    }
    if (request.mode == ClientAuthRequest::Mode::EnterGame)
    {
        if (!player.IsAuthenticated() || player.GetAccountName() != request.name || player.GetEntity())
        {
            QueueAuthResult(player, EAuthResultCode::Failed, "Login before entering the game");
            return EPlayerBufferResult::Continue;
        }
        std::string error;
        if (!m_player_lifecycle_service.StartFromMenu(player, m_server, error))
        {
            QueueAuthResult(player, EAuthResultCode::Failed, error);
            return EPlayerBufferResult::Continue;
        }
        QueueAuthResult(player, EAuthResultCode::Authenticated, "Entered game");
        m_player_lifecycle_service.NotifyPlayerLogin(player, *this);
        return EPlayerBufferResult::Continue;
    }
    const bool account_only = request.mode == ClientAuthRequest::Mode::AccountLogin ||
                              request.mode == ClientAuthRequest::Mode::AccountRegister;
    const bool login_mode = request.mode == ClientAuthRequest::Mode::Login || request.mode == ClientAuthRequest::Mode::AccountLogin;
    const bool binding_request = request.mode == ClientAuthRequest::Mode::RequestBindingCode ||
                                 request.mode == ClientAuthRequest::Mode::ConfirmBinding;
    if (player.IsAuthenticated() && !binding_request)
    {
        QueueAuthResult(player, EAuthResultCode::Failed, "Already authenticated");
        return EPlayerBufferResult::Continue;
    }
    if (binding_request && !game_config::IsEmailBindingEnabled())
    {
        QueueAuthResult(player, EAuthResultCode::Failed, "Email binding is disabled");
        return EPlayerBufferResult::Continue;
    }

    if (m_player_auth_requests.contains(player.GetId()) ||
        std::any_of(m_pending_registration_commits.begin(), m_pending_registration_commits.end(), [&](const auto& pending) {
            return pending.player_id == player.GetId() && pending.session_generation == player.SessionGeneration();
        }))
    {
        QueueAuthResult(player, EAuthResultCode::Failed, "Authentication already in progress");
        return EPlayerBufferResult::Continue;
    }

    if (!IsValidUtf8(request.name))
    {
        LOG_WARN("network", "Player " + std::to_string(player.GetId()) + " sent an invalid-UTF-8 account name");
        QueueAuthResult(player, EAuthResultCode::Failed, "Invalid name encoding");
        return EPlayerBufferResult::Continue;
    }

    if (IsNameBanned(request.name))
    {
        QueueAuthResult(player, EAuthResultCode::Failed, "Name is banned");
        return EPlayerBufferResult::Continue;
    }
    if (login_mode && IsLoginRateLimited(player, request.name))
    {
        QueueAuthResult(player, EAuthResultCode::Failed, "Too many login attempts; try again later");
        return EPlayerBufferResult::Continue;
    }

    const bool queues_authentication = login_mode || request.mode == ClientAuthRequest::Mode::Register || account_only;
    if (queues_authentication && m_player_auth_requests.size() >= auth_queue_limit)
    {
        QueueAuthResult(player, EAuthResultCode::Failed, "Authentication service is busy");
        return EPlayerBufferResult::Continue;
    }

    if (request.mode == ClientAuthRequest::Mode::RequestRegistrationCode)
    {
        QueueAuthResult(player, EAuthResultCode::Failed, "Registration no longer requires an email code");
        return EPlayerBufferResult::Continue;
    }

    auto pending_login = m_pending_verified_logins.find(player.GetId());
    if (pending_login != m_pending_verified_logins.end() &&
        std::chrono::steady_clock::now() >= pending_login->second.expires_at)
    {
        ClearPendingEmailAuthentication(player.GetId());
        pending_login = m_pending_verified_logins.end();
    }
    const std::string binding_account_name = player.IsAuthenticated()
                                                 ? player.GetAccountName()
                                                 : pending_login != m_pending_verified_logins.end()
                                                       ? pending_login->second.account_name
                                                       : std::string{};
    if (request.mode == ClientAuthRequest::Mode::RequestBindingCode)
    {
        if (binding_account_name.empty() || binding_account_name != request.name)
        {
            QueueAuthResult(player, EAuthResultCode::Failed, "Login again before binding an email address");
            return EPlayerBufferResult::Continue;
        }

        std::string error;
        if (!CAccountDataStore::ValidateEmailForBinding(request.name, request.email, &error))
        {
            QueueAuthResult(player, EAuthResultCode::Failed,
                            error.empty() ? "Unable to bind email address" : error);
            return EPlayerBufferResult::Continue;
        }
        RequestVerificationCode(player, request.name, request.email, false);
        return EPlayerBufferResult::Continue;
    }

    if (request.mode == ClientAuthRequest::Mode::ConfirmBinding)
    {
        if (binding_account_name.empty() || binding_account_name != request.name)
        {
            QueueAuthResult(player, EAuthResultCode::Failed, "Login again before binding an email address");
            return EPlayerBufferResult::Continue;
        }
        if (!m_email_verification_service)
        {
            QueueAuthResult(player, EAuthResultCode::Failed, "Email verification service is unavailable");
            return EPlayerBufferResult::Continue;
        }

        std::string error;
        if (!m_email_verification_service->VerifyCode(request.name, request.email,
                                                       CEmailVerificationService::EPurpose::Binding,
                                                       request.code, error))
        {
            QueueAuthResult(player, EAuthResultCode::Failed,
                            error.empty() ? "Email verification failed" : error);
            return EPlayerBufferResult::Continue;
        }
        if (!CAccountDataStore::ConfirmEmail(request.name, request.email, &error))
        {
            QueueAuthResult(player, EAuthResultCode::Failed,
                            error.empty() ? "Unable to confirm email address" : error);
            return EPlayerBufferResult::Continue;
        }
        m_email_verification_service->ForgetChallenge(request.name, request.email,
                                                      CEmailVerificationService::EPurpose::Binding);

        if (player.IsAuthenticated())
        {
            ClearPendingEmailAuthentication(player.GetId());
            QueueAuthResult(player, EAuthResultCode::EmailBound, "Email bound");
            return EPlayerBufferResult::Continue;
        }

        const std::string account_name = pending_login->second.account_name;
        const std::string trusted_ip_to_commit = pending_login->second.trusted_ip_to_commit;
        const auto authentication = pending_login->second.authentication;
        const bool register_mode = pending_login->second.register_mode;
        const bool pending_account_only = pending_login->second.account_only;
        ClearPendingEmailAuthentication(player.GetId());
        return ApplyAuthentication(player, account_name, register_mode, EAuthResultCode::EmailBound, "Email bound",
                                   trusted_ip_to_commit, &authentication, pending_account_only);
    }

    const bool register_mode = request.mode == ClientAuthRequest::Mode::Register || request.mode == ClientAuthRequest::Mode::AccountRegister;
    if (register_mode)
    {
        if (IsLoginRateLimited(player, "@registration"))
        {
            QueueAuthResult(player, EAuthResultCode::Failed, "Too many registration attempts; try again later");
            return EPlayerBufferResult::Continue;
        }
        if (m_active_auth_accounts.contains(request.name))
        {
            QueueAuthResult(player, EAuthResultCode::Failed, "Authentication already in progress");
            return EPlayerBufferResult::Continue;
        }

        SAccountAuthWork validation;
        std::string error;
        if (!CAccountDataStore::PrepareAuthentication(request.name, request.password, request.email,
                                                       player.GetRemoteAddress(), true, validation, &error, {}, {}, request.invitation_code))
        {
            RecordLoginFailure(player, "@registration");
            QueueAuthResult(player, EAuthResultCode::Failed,
                            error.empty() ? "Invalid registration request" : error);
            return EPlayerBufferResult::Continue;
        }
    } else if (!login_mode)
    {
        QueueAuthResult(player, EAuthResultCode::Failed, "Unsupported authentication mode");
        return EPlayerBufferResult::Continue;
    }

    if (m_next_auth_request_id == 0) m_next_auth_request_id = 1;
    SPendingAuthRequest pending;
    pending.request_id = m_next_auth_request_id++;
    pending.player_id = player.GetId();
    pending.account_name = request.name;
    pending.password = request.password;
    pending.email = request.email;
    pending.recovery_device_id = request.recovery_device_id;
    pending.recovery_token = request.recovery_token;
    pending.invitation_code = register_mode ? request.invitation_code : std::string{};
    pending.register_mode = register_mode;
    pending.account_only = account_only;
    m_player_auth_requests.emplace(pending.player_id, pending.request_id);
    m_pending_auth_requests.push_back(std::move(pending));
    return EPlayerBufferResult::Continue;
}

INetworkModule::EPlayerBufferResult INetworkModule::ApplyAuthentication(CPlayer& player,
                                                                        const std::string& account_name,
                                                                        bool register_mode,
                                                                        EAuthResultCode result_code,
                                                                        const std::string& result_message,
                                                                        const std::string& trusted_ip_to_commit,
                                                                        const SAccountAuthResult* authentication, bool account_only)
{
    for (const auto& existing_player : m_players)
    {
        if (!existing_player || existing_player.get() == &player) continue;
        if (!existing_player->IsAuthenticated()) continue;
        if (existing_player->GetAccountName() != account_name) continue;
        if (existing_player->IsConnected())
        {
            QueueAuthResult(player, EAuthResultCode::Failed, "Account is already online");
            return EPlayerBufferResult::Continue;
        }
    }

    auto commit_trusted_ip = [&](CPlayer& response_player) {
        if (authentication)
        {
            std::string credential_error;
            if (!CAccountDataStore::CommitRecoveryCredential(*authentication, &credential_error))
            {
                QueueAuthResult(response_player, EAuthResultCode::Failed, "Failed to commit recovery credential");
                FlushSendBuffer(response_player);
                return false;
            }
            response_player.SetRecoveryDeviceId(authentication->device_id);
        }
        else if (player.IsAuthenticated()) response_player.SetRecoveryDeviceId(player.RecoveryDeviceId());
        if (trusted_ip_to_commit.empty()) return true;
        std::string error;
        if (CAccountDataStore::CommitTrustedIp(account_name, trusted_ip_to_commit, &error)) return true;

        QueueAuthResult(response_player, EAuthResultCode::Failed, "Failed to update trusted IP");
        FlushSendBuffer(response_player);
        LOG_ERROR("account", "Failed to update trusted IP for " + account_name +
                                 (error.empty() ? std::string{} : ": " + error));
        return false;
    };

    if (account_only)
    {
        if (CPlayer* previous = FindReconnectablePlayer(account_name, &player))
        {
            std::string error;
            if (!m_player_lifecycle_service.ReturnToStartMenu(*previous, error))
            {
                QueueAuthResult(player, EAuthResultCode::Failed, error);
                return EPlayerBufferResult::Continue;
            }
            previous->SetRemoteAddress(player.GetRemoteAddress());
            previous->AttachSocket(std::move(player.GetSocket()));
            ResetSceneForStartMenu(*previous);
            if (!commit_trusted_ip(*previous) ||
                !QueueAuthResult(*previous, result_code, "Logged in", authentication) || !QueueInventory(*previous) ||
                !FlushSendBuffer(*previous)) previous->DetachSocket();
            m_auth_deadlines.erase(player.GetId());
            return EPlayerBufferResult::RemovePendingPlayer;
        }
        // 登录后的 CPlayer 持有账号和背包，显式入场前不生成身体。
        if (!commit_trusted_ip(player)) return EPlayerBufferResult::RequestedDisconnect;
        player.Authenticate(account_name);
        player.SetUseNewPlayerSpawn(register_mode);
        m_auth_deadlines.erase(player.GetId());
        if (!QueueAuthResult(player, result_code, result_message.empty() ? "Logged in" : result_message, authentication) ||
            !QueueInventory(player))
            return EPlayerBufferResult::RequestedDisconnect;
        return EPlayerBufferResult::Continue;
    }

    if (CPlayer* reconnect_player = FindReconnectablePlayer(account_name, &player))
    {
        reconnect_player->SetRemoteAddress(player.GetRemoteAddress());
        reconnect_player->AttachSocket(std::move(player.GetSocket()));
        std::string resume_error;
        if (!reconnect_player->GetEntity() &&
            !m_player_lifecycle_service.StartFromMenu(*reconnect_player, m_server, resume_error))
        {
            QueueAuthResult(*reconnect_player, EAuthResultCode::Failed, "Failed to enter world");
            FlushSendBuffer(*reconnect_player);
            reconnect_player->DetachSocket();
            LOG_ERROR("network", "Failed to restore an entity for account " + account_name);
            return EPlayerBufferResult::RemovePendingPlayer;
        }
        if (!commit_trusted_ip(*reconnect_player))
        {
            reconnect_player->DetachSocket();
            return EPlayerBufferResult::RemovePendingPlayer;
        }
        m_auth_deadlines.erase(player.GetId());
        QueueAuthResult(*reconnect_player, result_code,
                        result_message.empty() ? "Reconnected" : result_message, authentication);
        m_player_lifecycle_service.NotifyPlayerLogin(*reconnect_player, *this);
        if (!FlushSendBuffer(*reconnect_player))
        {
            reconnect_player->DetachSocket();
            return EPlayerBufferResult::RemovePendingPlayer;
        }
        LOG_INFO("network",
                 "Account " + account_name + " reconnected as player " + std::to_string(reconnect_player->GetId()));
        return EPlayerBufferResult::RemovePendingPlayer;
    }

    player.Authenticate(account_name);
    player.SetUseNewPlayerSpawn(register_mode);
    std::string login_spawn_error;
    if (!m_player_lifecycle_service.StartFromMenu(player, m_server, login_spawn_error))
    {
        QueueAuthResult(player, EAuthResultCode::Failed, "Failed to enter world");
        FlushSendBuffer(player);
        LOG_ERROR("network", "Failed to create an entity for account " + account_name);
        return EPlayerBufferResult::RequestedDisconnect;
    }
    if (!commit_trusted_ip(player)) return EPlayerBufferResult::RequestedDisconnect;

    m_auth_deadlines.erase(player.GetId());
    QueueAuthResult(player, result_code,
                    result_message.empty() ? (register_mode ? "Registered" : "Logged in") : result_message, authentication);
    m_player_lifecycle_service.NotifyPlayerLogin(player, *this);
    if (!FlushSendBuffer(player))
    {
        player.DetachSocket();
        return EPlayerBufferResult::RequestedDisconnect;
    }
    LOG_INFO("network", "Account " + account_name + " authenticated as player " + std::to_string(player.GetId()));
    return EPlayerBufferResult::Continue;
}
