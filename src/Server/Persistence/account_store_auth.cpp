#include "account_store_internal.h"

using namespace account_store_detail;

bool CAccountDataStore::PrepareAuthentication(const std::string& name, const std::string& password,
                                               const std::string& email, const std::string& client_ip,
                                               bool register_mode, SAccountAuthWork& work, std::string* error,
                                               const std::string& device_id, const std::string& recovery_token,
                                               const std::string& invitation_code)
{
    if (error) error->clear();
    work = {};
    if (name.empty() || name.starts_with("@sandbox:"))
    {
        if (error) *error = name.empty() ? "Account name is empty" : "Account name is reserved for internal gameplay state";
        return false;
    }
    if (!IsValidClientIp(client_ip))
    {
        if (error) *error = "Invalid client IP";
        return false;
    }

    const SPlayerAccount* account = FindAccountConst(name);
    std::string normalized_email;
    if (register_mode)
    {
        if (password.empty())
        {
            if (error) *error = "Password is empty";
            return false;
        }
        if (!email.empty() && !NormalizeEmailAddress(email, normalized_email))
        {
            if (error) *error = "Email address is invalid";
            return false;
        }
        if (account)
        {
            if (error) *error = "Account already exists";
            return false;
        }
        if (!normalized_email.empty() && FindAccountByEmail(normalized_email))
        {
            if (error) *error = "Email address is already in use";
            return false;
        }
        const auto invitation = NormalizeInvitation(invitation_code);
        if ((game_config::account_registration_requires_invite || !invitation.empty()) && !ValidateInvitation(invitation, error)) return false;
        work.invitation_code = invitation;
    }
    else if (!account)
    {
        if (error) *error = "Account does not exist";
        return false;
    }
    if (!register_mode && RegistrationPending(*account, error)) return false;

    if ((!device_id.empty() && !IsLowerHex(device_id, 32)) ||
        (!recovery_token.empty() && (!IsLowerHex(recovery_token, 64) || device_id.empty() || register_mode || !password.empty())))
    {
        if (error) *error = "Invalid recovery credential";
        return false;
    }
    if (!register_mode && password.empty() && recovery_token.empty())
    { if (error) *error = "Password or recovery credential is required"; return false; }
    if (!recovery_token.empty())
    {
        const auto credential = std::find_if(account->recovery_credentials.begin(), account->recovery_credentials.end(),
            [&](const auto& entry) { return entry.device_id == device_id; });
        if (credential == account->recovery_credentials.end() || credential->expires_at <= UtcNowSeconds())
        { if (error) *error = "Recovery credential expired or revoked; enter your password"; return false; }
        work.recovery_credential = *credential;
    }

    work.account_name = name;
    work.password = password;
    work.email = register_mode ? std::move(normalized_email) : account->email;
    work.client_ip = client_ip;
    work.register_mode = register_mode;
    work.device_id = device_id;
    work.recovery_token = recovery_token;
    work.recovery_mode = !recovery_token.empty();
    if (account)
    {
        work.stored_password_hash = account->password;
        work.email_verified = account->email_verified;
    }
    return true;
}

bool CAccountDataStore::PrepareAuthentication(const std::string& name, const std::string& password,
                                               bool register_mode, SAccountAuthWork& work, std::string* error)
{
    return PrepareAuthentication(name, password, {}, {}, register_mode, work, error);
}

SAccountAuthResult CAccountDataStore::ExecuteAuthentication(SAccountAuthWork work)
{
    SAccountAuthResult result;
    result.account_name = std::move(work.account_name);
    result.email = std::move(work.email);
    result.client_ip = std::move(work.client_ip);
    result.observed_password_hash = work.stored_password_hash;
    result.device_id = std::move(work.device_id);
    result.invitation_code = std::move(work.invitation_code);
    result.register_mode = work.register_mode;
    result.email_verification_required = !work.email_verified;

    if (work.register_mode)
    {
        uint8_t salt[16];
        if (!PlatformRandomBytes(salt, sizeof(salt)))
        {
            result.error = "Failed to generate salt";
            return result;
        }

        char hash[128];
        const int hash_result = argon2id_hash_encoded(2, // 迭代次数。
                                                      65536, // 内存开销，单位 KiB。
                                                      1, // 并行度。
                                                      work.password.c_str(), work.password.length(), salt,
                                                      sizeof(salt),
                                                      32, // 哈希字节数。
                                                      hash, sizeof(hash));
        if (hash_result != ARGON2_OK)
        {
            result.error = "Password hashing failed";
            return result;
        }

        result.generated_password_hash = hash;
        result.success = IssueRecoveryCredential(result, result.generated_password_hash);
        return result;
    }

    if (work.recovery_mode)
    {
        const auto secret = work.recovery_token + ":" + work.stored_password_hash;
        if (work.recovery_credential.expires_at <= UtcNowSeconds() ||
            argon2id_verify(work.recovery_credential.verifier.c_str(), secret.data(), secret.size()) != ARGON2_OK)
        { result.error = "Invalid or expired recovery credential"; return result; }
        result.recovery_verified = true;
        result.recovery_credential = std::move(work.recovery_credential);
        result.recovery_token = std::move(work.recovery_token);
        result.success = true;
        return result;
    }

    if (argon2id_verify(work.stored_password_hash.c_str(), work.password.c_str(), work.password.length()) != ARGON2_OK)
    {
        result.error = "Wrong password";
        return result;
    }

    result.password_verified = true;
    result.success = IssueRecoveryCredential(result, work.stored_password_hash);
    return result;
}

bool CAccountDataStore::CommitRegistration(const SAccountAuthResult& result, std::string* error)
{
    if (!result.success || !result.register_mode)
    {
        if (error) *error = "Invalid registration result";
        return false;
    }
    return CommitRegistrationInternal(result.account_name, result.generated_password_hash, result.email,
                                      result.client_ip, false, error, result.invitation_code, true);
}

bool CAccountDataStore::CommitVerifiedRegistration(const SAccountAuthResult& result, std::string* error)
{
    if (!result.success || !result.register_mode)
    {
        if (error) *error = "Invalid registration result";
        return false;
    }
    return CommitRegistrationInternal(result.account_name, result.generated_password_hash, result.email,
                                      result.client_ip, true, error, result.invitation_code, true);
}

bool CAccountDataStore::CommitRegistration(const std::string& name, const std::string& password_hash,
                                            const std::string& email, const std::string& trusted_ip,
                                            std::string* error)
{
    return CommitRegistrationInternal(name, password_hash, email, trusted_ip, false, error);
}

bool CAccountDataStore::CommitRegistrationInternal(const std::string& name, const std::string& password_hash,
                                                    const std::string& email, const std::string& trusted_ip,
                                                    bool email_verified, std::string* error,
                                                    const std::string& invitation_code, bool enforce_invitation)
{
    if (g_economy_operation_active) { if (error) *error = "Cannot register accounts during an economy operation"; return false; }
    if (error) error->clear();
    if (name.empty() || name.starts_with("@sandbox:") || password_hash.empty())
    {
        if (error) *error = "Invalid registration result";
        return false;
    }
    std::string normalized_email;
    if (email.empty())
    {
        if (email_verified)
        {
            if (error) *error = "Verified registration requires an email address";
            return false;
        }
    } else if (!NormalizeEmailAddress(email, normalized_email))
    {
        if (error) *error = "Email address is invalid";
        return false;
    }
    if (!IsValidClientIp(trusted_ip))
    {
        if (error) *error = "Invalid trusted IP";
        return false;
    }
    if (FindAccountConst(name))
    {
        if (error) *error = "Account already exists";
        return false;
    }
    if (!normalized_email.empty() && FindAccountByEmail(normalized_email))
    {
        if (error) *error = "Email address is already in use";
        return false;
    }
    const auto invitation = NormalizeInvitation(invitation_code);
    const bool consume_invitation = enforce_invitation && !invitation.empty();
    if (enforce_invitation && (game_config::account_registration_requires_invite || consume_invitation) &&
        !ValidateInvitation(invitation, error)) return false;

    SPlayerAccount new_account;
    new_account.name = name;
    new_account.password = password_hash;
    new_account.email = std::move(normalized_email);
    new_account.email_verified = email_verified;
    new_account.trusted_ip = trusted_ip;
    new_account.level = 1;
    new_account.exp = 0;
    new_account.slots = DefaultSlots();
    new_account.extra_json = "{}";
    if (!GenerateOpaqueId(new_account.account_id)) { if (error) *error = "Cannot allocate account identity"; return false; }
    do {
        if (!GenerateOpaqueId(new_account.character.character_id)) { if (error) *error = "Cannot allocate character identity"; return false; }
    } while (new_account.character.character_id == new_account.account_id ||
        std::any_of(g_accounts.begin(), g_accounts.end(), [&](const auto& existing) {
            return existing.character.character_id == new_account.character.character_id || existing.account_id == new_account.character.character_id;
        }));
    g_accounts.push_back(std::move(new_account));
    // Account creation and removal of its transient proof share one durable snapshot.
    // Queue directly so even a surrounding save batch has an actual completion fence.
    auto consumed = consume_invitation ? g_invitations.extract(invitation) : std::set<std::string>::node_type{};
    std::uint64_t registration_generation = 0;
    if (QueueAccountSave(&registration_generation, error))
    {
        if (enforce_invitation) g_registration_fences[g_accounts.back().account_id] = registration_generation;
        return true;
    }

    // 持久化管线接受后账号才算提交，同名排队请求仍可重试。
    g_accounts.pop_back();
    if (consumed) g_invitations.insert(std::move(consumed));
    return false;
}

bool CAccountDataStore::CommitLogin(SAccountAuthResult& result, std::string* error)
{
    if (error) error->clear();
    if (!result.success || result.register_mode)
    {
        if (error) *error = "Invalid login result";
        return false;
    }

    SPlayerAccount* account = FindAccount(result.account_name);
    if (!account)
    {
        if (error) *error = "Account does not exist";
        return false;
    }
    if (RegistrationPending(*account, error)) return false;

    if (result.password_verified || result.recovery_verified)
    {
        if (result.observed_password_hash.empty() || account->password != result.observed_password_hash)
        {
            if (error) *error = "Account credentials changed during login";
            return false;
        }
    } else
    {
        if (error) *error = "Login result contains no verified credential";
        return false;
    }
    if (result.recovery_verified)
    {
        const auto found = std::find(account->recovery_credentials.begin(), account->recovery_credentials.end(), result.recovery_credential);
        if (found == account->recovery_credentials.end() || found->expires_at <= UtcNowSeconds())
        { if (error) *error = "Recovery credential changed during login"; return false; }
    }

    result.email = account->email;
    result.email_verification_required = !account->email_verified;
    return true;
}

bool CAccountDataStore::GetIdentityState(const std::string& name, std::string& id, std::vector<SLinkedIdentity>& links)
{
    const auto* account = FindAccountConst(name);
    if (!account || name.starts_with("@sandbox:")) return false;
    id = account->account_id; links = account->linked_identities; return !id.empty();
}

bool CAccountDataStore::IdentityProofCurrent(const std::string& name, const std::string& id, const std::string& password_hash)
{
    const auto* account = FindAccountConst(name);
    return account && !name.starts_with("@sandbox:") && account->account_id == id && !id.empty() &&
        !password_hash.empty() && account->password == password_hash;
}

bool CAccountDataStore::LinkIdentity(const std::string& name, const std::string& id, const std::string& password_hash,
                                    const SLinkedIdentity& identity, std::string* error)
{
    if (g_economy_operation_active || !IdentityProofCurrent(name, id, password_hash)) { if (error) *error = "account_changed"; return false; }
    auto* account = FindAccount(name); const auto previous = account->linked_identities;
    const auto existing = std::find_if(previous.begin(), previous.end(), [&](const auto& item) { return item.provider == identity.provider; });
    if (existing != previous.end()) {
        if (existing->application == identity.application && existing->subject == identity.subject) return true;
        if (error) *error = "provider_already_linked"; return false;
    }
    account->linked_identities.push_back(identity); bool migrated = false;
    if (!ValidateAccountIdentities(g_accounts, migrated, error) || !Save(error)) { account->linked_identities = previous; return false; }
    return true;
}

bool CAccountDataStore::UnlinkIdentity(const std::string& name, const std::string& id, const std::string& password_hash,
                                      const std::string& provider, std::string* error)
{
    if (g_economy_operation_active || !IdentityProofCurrent(name, id, password_hash)) { if (error) *error = "account_changed"; return false; }
    auto* account = FindAccount(name);
    if (provider == "email") {
        if (game_config::IsEmailBindingRequired()) { if (error) *error = "email_required"; return false; }
        const auto email = account->email; const bool verified = account->email_verified;
        account->email.clear(); account->email_verified = false;
        if (Save(error)) return true; account->email = email; account->email_verified = verified; return false;
    }
    const auto previous = account->linked_identities;
    std::erase_if(account->linked_identities, [&](const auto& item) { return item.provider == provider; });
    if (Save(error)) return true; account->linked_identities = previous; return false;
}

bool CAccountDataStore::CommitRecoveryCredential(const SAccountAuthResult& result, std::string* error)
{
    if (error) error->clear();
    if (result.device_id.empty()) return true;
    auto* account = FindAccount(result.account_name);
    const auto& expected_password = result.register_mode ? result.generated_password_hash : result.observed_password_hash;
    if (!account || !result.success || account->password != expected_password ||
        !ValidRecoveryCredential(result.recovery_credential) || result.recovery_credential.device_id != result.device_id ||
        result.recovery_credential.expires_at <= UtcNowSeconds())
    { if (error) *error = "Recovery credential is no longer valid"; return false; }
    if (result.recovery_verified)
        return std::find(account->recovery_credentials.begin(), account->recovery_credentials.end(), result.recovery_credential) !=
            account->recovery_credentials.end();
    if (!result.register_mode && !result.password_verified)
    { if (error) *error = "Recovery credential requires verified authentication"; return false; }
    auto previous = account->recovery_credentials;
    std::erase_if(account->recovery_credentials, [&](const auto& credential) {
        return credential.device_id == result.device_id || credential.expires_at <= UtcNowSeconds();
    });
    if (account->recovery_credentials.size() >= max_recovery_credentials) account->recovery_credentials.erase(account->recovery_credentials.begin());
    account->recovery_credentials.push_back(result.recovery_credential);
    std::sort(account->recovery_credentials.begin(), account->recovery_credentials.end(), [](const auto& a, const auto& b) {
        return a.expires_at != b.expires_at ? a.expires_at < b.expires_at : a.device_id < b.device_id;
    });
    if (Save(error)) return true;
    account->recovery_credentials = std::move(previous);
    return false;
}

bool CAccountDataStore::RevokeRecoveryCredential(const std::string& name, const std::string& device_id, std::string* error)
{
    auto* account = FindAccount(name);
    if (!account || !IsLowerHex(device_id, 32)) return false;
    auto previous = account->recovery_credentials;
    std::erase_if(account->recovery_credentials, [&](const auto& credential) { return credential.device_id == device_id; });
    if (previous == account->recovery_credentials || Save(error)) return true;
    account->recovery_credentials = std::move(previous);
    return false;
}

bool CAccountDataStore::CommitTrustedIp(const std::string& name, const std::string& client_ip, std::string* error)
{
    if (error) error->clear();
    if (client_ip.empty() || !IsValidClientIp(client_ip))
    {
        if (error) *error = "Invalid trusted IP";
        return false;
    }

    SPlayerAccount* account = FindAccount(name);
    if (!account)
    {
        if (error) *error = "Account does not exist";
        return false;
    }
    if (account->trusted_ip == client_ip) return true;

    const std::string previous_trusted_ip = account->trusted_ip;
    account->trusted_ip = client_ip;
    if (Save(error)) return true;

    account->trusted_ip = previous_trusted_ip;
    return false;
}

bool CAccountDataStore::CommitRegistration(const std::string& name, const std::string& password_hash,
                                            std::string* error)
{
    (void)name;
    (void)password_hash;
    if (error) *error = "A valid email address is required";
    return false;
}

bool CAccountDataStore::LoginOrRegister(const std::string& name, const std::string& password,
                                         const std::string& email, const std::string& client_ip, bool register_mode,
                                         SAccountAuthResult* result_out, std::string* error)
{
    SAccountAuthWork work;
    if (!PrepareAuthentication(name, password, email, client_ip, register_mode, work, error)) return false;

    SAccountAuthResult result = ExecuteAuthentication(std::move(work));
    if (!result.success)
    {
        if (error) *error = result.error;
        if (result_out) *result_out = std::move(result);
        return false;
    }

    const bool committed = register_mode ? CommitRegistration(result, error) : CommitLogin(result, error);
    if (result_out) *result_out = result;
    if (!committed) return false;
    if (result.email_verification_required)
    {
        if (error) *error = "Email verification required";
        return false;
    }
    if (error) error->clear();
    return true;
}

bool CAccountDataStore::LoginOrRegister(const std::string& name, const std::string& password, bool register_mode,
                                         std::string* error)
{
    return LoginOrRegister(name, password, {}, {}, register_mode, nullptr, error);
}

bool CAccountDataStore::GetEmailState(const std::string& name, SAccountEmailState& state, std::string* error)
{
    if (error) error->clear();
    state = {};
    const SPlayerAccount* account = FindAccountConst(name);
    if (!account)
    {
        if (error) *error = "Account does not exist";
        return false;
    }
    state.email = account->email;
    state.verified = account->email_verified;
    return true;
}

bool CAccountDataStore::ValidateEmailForBinding(const std::string& name, const std::string& email, std::string* error)
{
    if (error) error->clear();
    const SPlayerAccount* account = FindAccountConst(name);
    if (!account)
    {
        if (error) *error = "Account does not exist";
        return false;
    }

    std::string normalized_email;
    if (!NormalizeEmailAddress(email, normalized_email))
    {
        if (error) *error = "A valid email address is required";
        return false;
    }
    if (FindAccountByEmail(normalized_email, &name))
    {
        if (error) *error = "Email address is already in use";
        return false;
    }
    if (account->email_verified)
    {
        if (error) *error = "Account email is already verified";
        return false;
    }
    return true;
}

bool CAccountDataStore::ConfirmEmail(const std::string& name, const std::string& email, std::string* error)
{
    if (error) error->clear();
    SPlayerAccount* account = FindAccount(name);
    if (!account)
    {
        if (error) *error = "Account does not exist";
        return false;
    }

    std::string normalized_email;
    if (!NormalizeEmailAddress(email, normalized_email))
    {
        if (error) *error = "A valid email address is required";
        return false;
    }
    if (FindAccountByEmail(normalized_email, &name))
    {
        if (error) *error = "Email address is already in use";
        return false;
    }
    std::string current_email;
    const bool current_valid = NormalizeEmailAddress(account->email, current_email);
    if (account->email_verified)
    {
        if (current_valid && current_email == normalized_email) return true;
        if (error) *error = "Account email is already verified";
        return false;
    }

    const std::string previous_email = account->email;
    const bool previous_verified = account->email_verified;
    account->email = std::move(normalized_email);
    account->email_verified = true;
    if (Save(error)) return true;

    account->email = previous_email;
    account->email_verified = previous_verified;
    return false;
}
