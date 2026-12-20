#include "network_module_internal.h"
#include "../Game/gameworld.h"

using namespace network_module_detail;

INetworkModule::EProxyHeaderResult INetworkModule::ResolveTrustedProxyHeader(CPlayer& player)
{
    const auto pending = m_proxy_header_pending.find(player.GetId());
    if (pending == m_proxy_header_pending.end()) return EProxyHeaderResult::Resolved;

    auto& buffer = player.m_receive_buffer;
    const size_t compared = std::min(buffer.size(), proxy_v1_prefix.size());
    if (!std::equal(buffer.begin(), buffer.begin() + compared, proxy_v1_prefix.begin()))
    {
        m_proxy_header_pending.erase(pending);
        return EProxyHeaderResult::Resolved;
    }
    if (buffer.size() < proxy_v1_prefix.size()) return EProxyHeaderResult::NeedMoreData;

    static constexpr std::array<std::uint8_t, 2> terminator{ '\r', '\n' };
    const auto line_end = std::search(buffer.begin() + proxy_v1_prefix.size(), buffer.end(), terminator.begin(),
                                      terminator.end());
    if (line_end == buffer.end())
    {
        if (buffer.size() <= proxy_v1_max_header_size) return EProxyHeaderResult::NeedMoreData;
        m_proxy_header_pending.erase(pending);
        return EProxyHeaderResult::Rejected;
    }

    const size_t header_size = static_cast<size_t>(std::distance(buffer.begin(), line_end)) + terminator.size();
    if (header_size > proxy_v1_max_header_size)
    {
        m_proxy_header_pending.erase(pending);
        return EProxyHeaderResult::Rejected;
    }

    const std::string_view line(reinterpret_cast<const char*>(buffer.data()), header_size - terminator.size());
    std::string source_address;
    m_proxy_header_pending.erase(pending);
    if (!ParseProxyV1Header(line, source_address)) return EProxyHeaderResult::Rejected;
    if (IsIpBanned(source_address))
    {
        LOG_INFO("network", "Rejected banned proxied IP: " + source_address);
        return EProxyHeaderResult::Rejected;
    }

    player.SetRemoteAddress(source_address);
    buffer.erase(buffer.begin(), buffer.begin() + header_size);
    return EProxyHeaderResult::Resolved;
}

INetworkModule::EPlayerBufferResult INetworkModule::ProcessPlayerBuffer(CPlayer& player)
{
    const EProxyHeaderResult proxy_result = ResolveTrustedProxyHeader(player);
    if (proxy_result == EProxyHeaderResult::NeedMoreData) return EPlayerBufferResult::Continue;
    if (proxy_result == EProxyHeaderResult::Rejected) return EPlayerBufferResult::RequestedDisconnect;

    CAccountDataStore::CSaveBatch account_save_batch;
    bool queue_slot_state = false;
    auto flush_slot_state = [&]() -> EPlayerBufferResult {
        if (!queue_slot_state) return EPlayerBufferResult::Continue;
        QueueInventory(player);
        QueueOwnerState(player);
        queue_slot_state = false;
        if (!FlushSendBuffer(player)) return EPlayerBufferResult::RequestedDisconnect;
        return EPlayerBufferResult::Continue;
    };

    while (player.m_receive_buffer.size() >= 1)
    {
        // 首包必须是协议版本；在解析其他消息前拒绝不兼容客户端。
        if (!player.IsAuthenticated() && !player.IsVersionVerified())
        {
            if (player.m_receive_buffer[0] == client_version_packet_type)
            {
                if (player.m_receive_buffer.size() < client_version_packet_size) return flush_slot_state();

                bool version_ok = false;
                ClientVersionPacket version_packet =
                    ClientVersionPacket::parse(player.m_receive_buffer.data(), client_version_packet_size, &version_ok);
                player.m_receive_buffer.erase(player.m_receive_buffer.begin(),
                                              player.m_receive_buffer.begin() + client_version_packet_size);
                if (version_ok && version_packet.MatchesServer())
                {
                    player.SetVersionVerified(true);
                    continue;
                }
                LOG_WARN("network", "Player " + std::to_string(player.GetId()) +
                                        " rejected: client version mismatch (" +
                                        std::to_string(version_packet.major) + "." + std::to_string(version_packet.minor) +
                                        "." + std::to_string(version_packet.patch) + ")");
                QueueAuthResult(player, EAuthResultCode::Failed,
                                "Outdated client version; refresh the page to reconnect");
                FlushSendBuffer(player);
                return EPlayerBufferResult::RequestedDisconnect;
            }
            LOG_WARN("network", "Player " + std::to_string(player.GetId()) +
                                    " rejected: first packet is not the version handshake");
            QueueAuthResult(player, EAuthResultCode::Failed,
                            "Outdated client version; refresh the page to reconnect");
            FlushSendBuffer(player);
            return EPlayerBufferResult::RequestedDisconnect;
        }

        if (player.m_receive_buffer[0] == client_account_link_packet_type)
        {
            if (player.m_receive_buffer.size() < 3) return flush_slot_state();
            const size_t size = player.m_receive_buffer[1] | (size_t(player.m_receive_buffer[2]) << 8);
            if (!size || size > 8192 || !player.IsAuthenticated()) return EPlayerBufferResult::RequestedDisconnect;
            if (player.m_receive_buffer.size() < size + 3) return flush_slot_state();
            std::string payload(reinterpret_cast<const char*>(player.m_receive_buffer.data() + 3), size);
            player.m_receive_buffer.erase(player.m_receive_buffer.begin(), player.m_receive_buffer.begin() + size + 3);
            HandleAccountLinkRequest(player, payload); continue;
        }
        if (ClientAuthRequest::IsPacketStart(player.m_receive_buffer[0]))
        {
            size_t packet_size =
                ClientAuthRequest::GetPacketSize(player.m_receive_buffer.data(), player.m_receive_buffer.size());
            if (packet_size == 0 || player.m_receive_buffer.size() < packet_size) return flush_slot_state();

            bool ok = false;
            ClientAuthRequest request = ClientAuthRequest::parse(player.m_receive_buffer.data(), packet_size, &ok);
            player.m_receive_buffer.erase(player.m_receive_buffer.begin(),
                                          player.m_receive_buffer.begin() + packet_size);
            if (!ok)
            {
                LOG_WARN("network", "Player " + std::to_string(player.GetId()) + " sent a malformed auth packet");
                return EPlayerBufferResult::RequestedDisconnect;
            }

            EPlayerBufferResult result = HandleAuthRequest(player, request);
            if (result != EPlayerBufferResult::Continue) return result;
            continue;
        }

        if (ClientChatRequest::IsPacketStart(player.m_receive_buffer[0]))
        {
            size_t packet_size =
                ClientChatRequest::GetPacketSize(player.m_receive_buffer.data(), player.m_receive_buffer.size());
            if (packet_size == 0 || player.m_receive_buffer.size() < packet_size) return flush_slot_state();

            bool ok = false;
            ClientChatRequest request = ClientChatRequest::parse(player.m_receive_buffer.data(), packet_size, &ok);
            player.m_receive_buffer.erase(player.m_receive_buffer.begin(),
                                          player.m_receive_buffer.begin() + packet_size);
            if (!player.IsAuthenticated())
            {
                QueueAuthResult(player, EAuthResultCode::Failed, "Please login first");
                return EPlayerBufferResult::RequestedDisconnect;
            }
            if (ok)
            {
                HandleChatRequest(player, request);
            } else
            {
                LOG_WARN("network", "Player " + std::to_string(player.GetId()) + " sent a malformed chat packet");
                return EPlayerBufferResult::RequestedDisconnect;
            }
            continue;
        }

        if (ClientEconomyRequest::IsPacketStart(player.m_receive_buffer[0]))
        {
            if (std::count_if(m_economy_replies.begin(), m_economy_replies.end(), [&](const auto& reply) {
                return player.MatchesSession(reply.session);
            }) >= 32) return flush_slot_state();
            const auto packet_size = ClientEconomyRequest::GetPacketSize(player.m_receive_buffer.data(), player.m_receive_buffer.size());
            if (!packet_size || player.m_receive_buffer.size() < packet_size) return flush_slot_state();
            bool ok = false;
            const auto request = ClientEconomyRequest::parse(player.m_receive_buffer.data(), packet_size, &ok);
            if (!ok || !player.IsAuthenticated()) return EPlayerBufferResult::RequestedDisconnect;
            player.m_receive_buffer.erase(player.m_receive_buffer.begin(), player.m_receive_buffer.begin() + packet_size);
            HandleEconomyRequest(player, request);
            continue;
        }

        if (ClientTalentRequest::IsPacketStart(player.m_receive_buffer[0]))
        {
            size_t packet_size =
                ClientTalentRequest::GetPacketSize(player.m_receive_buffer.data(), player.m_receive_buffer.size());
            if (packet_size == 0 || player.m_receive_buffer.size() < packet_size) return flush_slot_state();

            bool ok = false;
            ClientTalentRequest request = ClientTalentRequest::parse(player.m_receive_buffer.data(), packet_size, &ok);
            player.m_receive_buffer.erase(player.m_receive_buffer.begin(),
                                          player.m_receive_buffer.begin() + packet_size);
            if (!player.IsAuthenticated())
            {
                QueueAuthResult(player, EAuthResultCode::Failed, "Please login first");
                return EPlayerBufferResult::RequestedDisconnect;
            }
            if (ok)
            {
                HandleTalentRequest(player, request);
            } else
            {
                LOG_WARN("network", "Player " + std::to_string(player.GetId()) + " sent a malformed talent packet");
                return EPlayerBufferResult::RequestedDisconnect;
            }
            continue;
        }

        if (ClientInputFrame::IsPacketStart(player.m_receive_buffer[0]))
        {
            size_t packet_size =
                ClientInputFrame::GetPacketSize(player.m_receive_buffer.data(), player.m_receive_buffer.size());
            if (packet_size == 0 || player.m_receive_buffer.size() < packet_size) return flush_slot_state();

            bool ok = false;
            ClientInputFrame frame = ClientInputFrame::parse(player.m_receive_buffer.data(), packet_size, &ok);
            player.m_receive_buffer.erase(player.m_receive_buffer.begin(),
                                          player.m_receive_buffer.begin() + packet_size);
            if (!player.IsAuthenticated())
            {
                QueueAuthResult(player, EAuthResultCode::Failed, "Please login first");
                return EPlayerBufferResult::RequestedDisconnect;
            }
            if (ok)
            {
                HandleInputFrame(player, frame);
            } else
            {
                LOG_WARN("network", "Player " + std::to_string(player.GetId()) + " sent a malformed input frame");
                return EPlayerBufferResult::RequestedDisconnect;
            }
            continue;
        }

        if (ClientSnapshotAck::IsPacketStart(player.m_receive_buffer[0]))
        {
            size_t packet_size =
                ClientSnapshotAck::GetPacketSize(player.m_receive_buffer.data(), player.m_receive_buffer.size());
            if (packet_size == 0 || player.m_receive_buffer.size() < packet_size) return flush_slot_state();

            bool ok = false;
            ClientSnapshotAck ack = ClientSnapshotAck::parse(player.m_receive_buffer.data(), packet_size, &ok);
            player.m_receive_buffer.erase(player.m_receive_buffer.begin(),
                                          player.m_receive_buffer.begin() + packet_size);
            if (!player.IsAuthenticated())
            {
                QueueAuthResult(player, EAuthResultCode::Failed, "Please login first");
                return EPlayerBufferResult::RequestedDisconnect;
            }
            if (ok)
            {
                HandleSnapshotAck(player, ack);
            } else
            {
                LOG_WARN("network", "Player " + std::to_string(player.GetId()) + " sent a malformed snapshot ack");
                return EPlayerBufferResult::RequestedDisconnect;
            }
            continue;
        }

        if (ClientSkillRequest::IsPacketStart(player.m_receive_buffer[0]))
        {
            size_t packet_size =
                ClientSkillRequest::GetPacketSize(player.m_receive_buffer.data(), player.m_receive_buffer.size());
            if (packet_size == 0 || player.m_receive_buffer.size() < packet_size) return flush_slot_state();

            bool ok = false;
            ClientSkillRequest request =
                ClientSkillRequest::parse(player.m_receive_buffer.data(), packet_size, &ok);
            player.m_receive_buffer.erase(player.m_receive_buffer.begin(),
                                          player.m_receive_buffer.begin() + packet_size);
            if (!player.IsAuthenticated())
            {
                QueueAuthResult(player, EAuthResultCode::Failed, "Please login first");
                return EPlayerBufferResult::RequestedDisconnect;
            }
            if (!ok)
            {
                LOG_WARN("network", "Player " + std::to_string(player.GetId()) + " sent a malformed skill packet");
                return EPlayerBufferResult::RequestedDisconnect;
            }

            // 技能请求沿用普通操作的归属及死亡校验；控制器在模拟帧内校验施法者、技能序号及冷却。
            auto* flower = dynamic_cast<CPlayerFlower*>(player.GetEntity());
            if (flower && flower->m_is_dead)
            {
                QueueSkillResult(player, ESkillRequestResult::NoControlledMob, request.skill_index, 0);
                continue;
            }

            ClientOperate operation;
            operation.type = ClientOperate::Type::Skill;
            operation.skill_index = request.skill_index;
            if (!player.HandleOperate(operation))
                QueueSkillResult(player, ESkillRequestResult::NoControlledMob, request.skill_index, 0);
            continue;
        }

        if (player.m_receive_buffer[0] == kRoomConfigRequestType)
        {
            if (player.m_receive_buffer.size() < kRoomConfigHeaderSize) return flush_slot_state();
            const uint16_t json_len = static_cast<uint16_t>(player.m_receive_buffer[1]) |
                                      static_cast<uint16_t>(player.m_receive_buffer[2] << 8);
            if (json_len == 0 || json_len > max_service_payload_size) return EPlayerBufferResult::RequestedDisconnect;
            const size_t packet_size = kRoomConfigHeaderSize + json_len;
            if (player.m_receive_buffer.size() < packet_size) return flush_slot_state();
            std::string payload(player.m_receive_buffer.begin() + kRoomConfigHeaderSize,
                                player.m_receive_buffer.begin() + packet_size);
            player.m_receive_buffer.erase(player.m_receive_buffer.begin(),
                                          player.m_receive_buffer.begin() + packet_size);
            if (!player.IsAuthenticated())
            {
                QueueAuthResult(player, EAuthResultCode::Failed, "Please login first");
                return EPlayerBufferResult::RequestedDisconnect;
            }
            HandleRoomConfigRequest(player, payload);
            continue;
        }

        if (player.m_receive_buffer[0] == client_mob_info_packet_type)
        {
            if (player.m_receive_buffer.size() < client_mob_info_packet_size) return flush_slot_state();
            const auto request = ClientMobInfoRequest::parse(player.m_receive_buffer.data(), client_mob_info_packet_size);
            player.m_receive_buffer.erase(player.m_receive_buffer.begin(), player.m_receive_buffer.begin() + client_mob_info_packet_size);
            if (!player.IsAuthenticated() || !QueueMobInfo(player, request)) return EPlayerBufferResult::RequestedDisconnect;
            continue;
        }

        if (player.m_receive_buffer[0] == client_state_request_packet_type)
        {
            player.m_receive_buffer.erase(player.m_receive_buffer.begin());
            if (!player.IsAuthenticated())
            {
                QueueAuthResult(player, EAuthResultCode::Failed, "Please login first");
                return EPlayerBufferResult::RequestedDisconnect;
            }
            if (!QueueInventory(player) || (player.GetEntity() && !QueueOwnerState(player)))
                return EPlayerBufferResult::RequestedDisconnect;
            // 显式状态请求视为一次完整重同步：强制重发配置表与当前值。
            QueueRoomConfigSchema(player, true);
            QueueRoomConfigState(player);
            queue_slot_state = false;
            if (!FlushSendBuffer(player)) return EPlayerBufferResult::RequestedDisconnect;
            continue;
        }

        if (!player.IsAuthenticated())
        {
            QueueAuthResult(player, EAuthResultCode::Failed, "Please login first");
            return EPlayerBufferResult::RequestedDisconnect;
        }

        // 专用/保留字节不得落入旧两位操作码解析，避免将 0xfb 误判为断线。
        if (player.m_receive_buffer[0] >= 0xf0) return EPlayerBufferResult::RequestedDisconnect;
        uint8_t type = player.m_receive_buffer[0] & client_type_mask;
        if (type == static_cast<uint8_t>(ClientOperate::Type::Equip) ||
            type == static_cast<uint8_t>(ClientOperate::Type::Unequip))
            return EPlayerBufferResult::RequestedDisconnect;
        size_t packet_size = (type == static_cast<uint8_t>(ClientOperate::Type::Input) ||
                              type == static_cast<uint8_t>(ClientOperate::Type::Equip))
                                 ? client_extended_packet_size
                                 : client_compact_packet_size;
        if (player.m_receive_buffer.size() < packet_size) return flush_slot_state();

        ClientOperate op = ClientOperate::parse(player.m_receive_buffer.data(), packet_size);
        if (op.type != ClientOperate::Type::Unknown)
        {
            bool op_queues_slot_state = IsSlotOperate(op);
            if (op.disconnect.value_or(false))
            {
                if (player.IsAuthenticated() && !player.RecoveryDeviceId().empty())
                    CAccountDataStore::RevokeRecoveryCredential(player.GetAccountName(), player.RecoveryDeviceId());
                player.SetRecoveryDeviceId({});
                return EPlayerBufferResult::RequestedDisconnect;
            }
            else if (op.agree.value_or(false))
            {
                auto* flower = dynamic_cast<CPlayerFlower*>(player.GetEntity());
                if ((!player.GetEntity() && (player.HasOwnedEntity() || player.NeedsRespawn())) ||
                    (flower && flower->m_is_dead))
                {
                    CGameWorld* respawn_world = player.GetWorld();
                    if (!respawn_world) respawn_world = m_server.GetMainWorld();
                    if (respawn_world) m_player_lifecycle_service.RespawnPlayer(player, *respawn_world, *this);
                } else player.HandleOperate(op);
            } else
            {
                auto* flower = dynamic_cast<CPlayerFlower*>(player.GetEntity());
                if (!flower || !flower->m_is_dead) player.HandleOperate(op);
            }
            queue_slot_state = queue_slot_state || op_queues_slot_state;
        }
        player.m_receive_buffer.erase(player.m_receive_buffer.begin(), player.m_receive_buffer.begin() + packet_size);
    }
    return flush_slot_state();
}

void INetworkModule::HandleChatRequest(CPlayer& player, const ClientChatRequest& request)
{
    if (Trim(request.message) == "/dev_debug")
    {
        if (!ValidateRconAuthorization(player))
            SendRconPrivateMessage(m_server, *this, player, "Use /rcon <password> before dev_debug.");
        else if (!QueueDebugTicket(player))
            SendRconPrivateMessage(m_server, *this, player, "Unable to issue a debug ticket; close another observer and retry.");
        return;
    }
    if (HandleRconCommand(m_server, *this, player, request.message)) return;

    if (player.GetWorld() && player.GetWorld()->IsRecovering() && !request.message.empty() && request.message.front() == '/')
    {
        if (auto* chat = m_server.Extensions().Globals().Find<IChatService>())
            chat->SendSystem(player, "房间正在恢复，暂不能执行玩法命令。");
        return;
    }

    CEntity* entity = player.GetEntity();
    if (!entity || entity->IsMarkedForDes()) return;

    if (!request.message.empty() && request.message.front() == '/')
    {
        report::HandleServerCommand(player, request.message);
        return;
    }

    m_server.Extensions().Globals().Find<IChatService>()->HandleMessage(player, request.flag, request.message);
}

void INetworkModule::HandleTalentRequest(CPlayer& player, const ClientTalentRequest& request)
{
    if (player.GetWorld() && player.GetWorld()->IsRecovering()) return;
    bool changed = false;
    if (m_server.Extensions().CanUseFeature(player, "talent", feature_access::edit))
        if (auto* feature = m_server.Extensions().Globals().Find<ITalentFeature>()) changed = feature->Apply(player, request);

    QueueOwnerState(player);
    if (changed) QueueInventory(player);
}
