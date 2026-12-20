#include "network_module_internal.h"
#include "../Game/gameworld.h"

using namespace network_module_detail;

bool INetworkModule::QueueAuthResult(CPlayer& player, EAuthResultCode code, const std::string& message,
                                    const SAccountAuthResult* authentication)
{
    ServerMessage msg;
    msg.type = ServerMessage::Type::AuthResult;
    msg.auth_result_code = code;
    msg.auth_message = message;
    msg.email_policy = static_cast<EEmailPolicy>(game_config::GetEmailPolicy());
    msg.email_bound = false;
    if (authentication && (code == EAuthResultCode::Authenticated || code == EAuthResultCode::EmailBound))
    {
        msg.auth_recovery_device_id = authentication->device_id;
        msg.auth_recovery_token = authentication->recovery_token;
        msg.auth_recovery_expires_at = static_cast<std::uint64_t>(authentication->recovery_credential.expires_at);
    }
    if (player.IsAuthenticated())
    {
        SAccountEmailState email_state;
        if (CAccountDataStore::GetEmailState(player.GetAccountName(), email_state))
            msg.email_bound = email_state.verified;
    }
    if (!QueueMessage(player, msg)) return false;
    if (player.IsAuthenticated() && (code == EAuthResultCode::Authenticated || code == EAuthResultCode::EmailBound)) return QueueAccountLinks(player);
    return true;
}

bool INetworkModule::QueueWelcome(CPlayer& player)
{
    return QueuePlayerBaseline(player, true);
}

bool INetworkModule::QueuePlayerState(CPlayer& player)
{
    return QueuePlayerBaseline(player, false);
}

bool INetworkModule::QueuePlayerBaseline(CPlayer& player, bool full_scene)
{
    if (m_scene_build_player || !player.IsAuthenticated()) return false;
    if (const auto pending = m_pending_scene_syncs.find(player.GetId());
        pending != m_pending_scene_syncs.end() && pending->second.generation == player.SessionGeneration())
        full_scene = full_scene || pending->second.full_scene;
    m_pending_scene_syncs[player.GetId()] = {player.SessionGeneration(), full_scene};
    const CEntity* owner = player.GetEntity();
    const CGameWorld* player_world = owner ? owner->GameWorld() : nullptr;
    if (!player.IsConnected() || !player_world || player_world->IsRecovering() || !owner || owner->IsMarkedForDes()) return false;
    std::vector<std::uint8_t> staged;
    struct CSceneGuard
    {
        INetworkModule& network;
        ~CSceneGuard() { network.m_scene_build_player = nullptr; network.m_scene_build_buffer = nullptr; }
    } guard{*this};
    m_scene_build_player = &player; m_scene_build_buffer = &staged; m_scene_build_failed = false;
    ServerMessage msg;
    msg.type = ServerMessage::Type::Welcome;
    msg.player_id = player.GetId();
    msg.player_session_generation = player.SessionGeneration();
    msg.world_id = player_world->GetId();
    msg.world_generation = player_world->GetInstanceGeneration();
    msg.tick_rate = static_cast<uint8_t>(std::round(1.f / game_config::server_fixed_dt));

    msg.owner_entity_id = static_cast<net_entity_id>(owner->Id());
    msg.map_name = player_world->GetMapPath();
    msg.weather_enabled = player_world->ExtensionConfig().weather_visuals ? 1 : 0;

    if (full_scene && !QueueMessage(player, msg))
    {
        LOG_WARN("network", "QueueWelcome: Welcome message queue failed for player " + std::to_string(player.GetId()));
        player.DetachSocket();
        return false;
    }
    const bool environment_queued = !full_scene || QueueEnvironment(player);
    if (!environment_queued)
    {
        LOG_WARN("network", "QueueWelcome: Environment queue failed for player " + std::to_string(player.GetId()));
        player.DetachSocket();
        return false;
    }
    QueueCodexFull(player);
    if (full_scene) QueueCodexLoot(player);
    if (!m_server.Extensions().PublishPlayerState(player)) m_scene_build_failed = true;
    if (!QueueClientFeatures(player, true)) m_scene_build_failed = true;
    // 等待房额外下发配置表与当前值；失败与其它场景包一样整体重试。
    if (QueueRoomConfigSchema(player, true)) QueueRoomConfigState(player);
    QueueInventory(player);
    QueueOwnerStateUpdate(player);
    struct CWriter final : IPlayerSceneWriter
    {
        INetworkModule& network; CPlayer& player;
        CWriter(INetworkModule& n, CPlayer& p) : network(n), player(p) {}
        bool TerrainTile(std::uint8_t layer, std::uint16_t row, std::uint16_t col, std::uint32_t gid) override
        { return network.SendTerrainDelta(player, layer, row, col, gid); }
        bool RemoveWall(florrbt::Vector2f min, florrbt::Vector2f max) override
        { return network.SendTerrainWallRemove(player, min, max); }
    } writer{*this, player};
    if (full_scene && !player_world->Terrain().WritePlayerScene(writer)) m_scene_build_failed = true;
    if (const auto* controller = player_world->GetController(); full_scene && controller &&
        !controller->WritePlayerScene(*player_world, player, writer)) m_scene_build_failed = true;
    if (m_scene_build_failed)
    {
        LOG_ERROR("network", "Scene baseline is invalid or exceeds its bounded budget; reconnect required");
        player.DetachSocket();
        return false;
    }
    // 场景初始化完整组包后才入队；保留旧帧已发送部分，由 TCP 保证其先于 Welcome。
    DropQueuedSnapshots(player);
    const size_t limit = std::max(game_config::network_max_send_buffer_size, staged.size());
    if (PendingSendBytes(player) > limit - staged.size()) return false;
    player.m_send_buffer.insert(player.m_send_buffer.end(), staged.begin(), staged.end());
    ResetSnapshotState(player);
    m_pending_scene_syncs.erase(player.GetId());
    return true;
}

bool INetworkModule::QueueDetachmentField(CPlayer& player, bool force_baseline)
{
    CEntity* owner = player.GetEntity();
    CGameWorld* world = owner ? owner->GameWorld() : nullptr;
    if (!player.IsConnected() || !player.IsAuthenticated() || !owner || !world || owner->IsMarkedForDes())
    {
        m_detachment_field_publications.erase(player.GetId());
        return false;
    }

    const int chunk_world_size = world->GetCellSize() * CDetachmentField::chunk_size;
    // The client field is only rendered near the observer (six cells); send
    // two cells of margin for bilinear interpolation and camera motion.
    const float radius = static_cast<float>(world->GetCellSize() * 8);
    const auto chunk_coord = [=](double coordinate) {
        return static_cast<int>(std::floor(coordinate / chunk_world_size));
    };
    const int min_x = std::clamp(chunk_coord(owner->Pos().x - radius) - 1, -32768, 32767);
    const int min_y = std::clamp(chunk_coord(owner->Pos().y - radius) - 1, -32768, 32767);
    const int max_x = std::clamp(chunk_coord(owner->Pos().x + radius) + 1, -32768, 32767);
    const int max_y = std::clamp(chunk_coord(owner->Pos().y + radius) + 1, -32768, 32767);
    const auto plane = static_cast<std::uint8_t>(owner->Plane());
    const SWorldHandle world_ref{world->GetId(), world->GetInstanceGeneration()};
    const auto background = static_cast<std::uint8_t>(std::lround(
        std::clamp(world->GetBackground(owner->Plane()), 0.f, 1.f) * 255.f));
    const auto current = m_detachment_field_publications.find(player.GetId());
    const bool baseline = force_baseline || current == m_detachment_field_publications.end() ||
        !current->second.valid || current->second.session_generation != player.SessionGeneration() ||
        current->second.world != world_ref || current->second.plane != plane ||
        current->second.min_chunk_x != min_x || current->second.min_chunk_y != min_y ||
        current->second.max_chunk_x != max_x || current->second.max_chunk_y != max_y ||
        m_server.GetTick() >= current->second.next_baseline_tick || current->second.sequence >= UINT32_MAX - 1;
    const std::uint64_t known_revision = baseline ? 0 : current->second.field_revision;
    if (!baseline && current != m_detachment_field_publications.end() && known_revision == world->FieldRevision())
        return true;

    const auto chunks = world->DetachmentField().GetChunks(owner->Plane(), {min_x, min_y, max_x, max_y});
    using TChunkRevisions = std::unordered_map<std::uint32_t, std::uint64_t>;
    TChunkRevisions next_revisions;
    next_revisions.reserve(chunks.size());
    const auto chunk_key = [](int x, int y) {
        return (static_cast<std::uint32_t>(static_cast<std::uint16_t>(x)) << 16) |
               static_cast<std::uint16_t>(y);
    };
    std::vector<ServerMessage::SDetachmentFieldChunk> changed;
    changed.reserve(chunks.size() + (baseline ? 0 : current->second.chunk_revisions.size()));
    for (const auto& chunk : chunks)
    {
        if (chunk.chunk_x < -32768 || chunk.chunk_x > 32767 || chunk.chunk_y < -32768 || chunk.chunk_y > 32767)
            continue;
        const auto key = chunk_key(chunk.chunk_x, chunk.chunk_y);
        next_revisions.emplace(key, chunk.revision);
        const auto old = baseline ? TChunkRevisions::const_iterator{} : current->second.chunk_revisions.find(key);
        if (baseline || old == current->second.chunk_revisions.end() || old->second != chunk.revision)
        {
            ServerMessage::SDetachmentFieldChunk packet_chunk;
            packet_chunk.x = static_cast<std::int16_t>(chunk.chunk_x);
            packet_chunk.y = static_cast<std::int16_t>(chunk.chunk_y);
            packet_chunk.values = chunk.deviations;
            changed.push_back(std::move(packet_chunk));
        }
    }
    if (!baseline)
        for (const auto& [key, revision] : current->second.chunk_revisions)
        {
            (void)revision;
            if (next_revisions.contains(key)) continue;
            ServerMessage::SDetachmentFieldChunk cleared;
            cleared.x = static_cast<std::int16_t>(static_cast<std::uint16_t>(key >> 16));
            cleared.y = static_cast<std::int16_t>(static_cast<std::uint16_t>(key));
            cleared.values.fill(0);
            changed.push_back(std::move(cleared));
        }
    if (!baseline && changed.empty() && current->second.background == background)
    {
        auto& publication = current->second;
        publication.field_revision = world->FieldRevision();
        return true;
    }

    auto sequence = baseline && current == m_detachment_field_publications.end() ? 1u :
        current == m_detachment_field_publications.end() ? 1u : current->second.sequence + 1u;
    if (sequence == 0) sequence = 1;
    const std::size_t packet_count = std::max<std::size_t>(1,
        (changed.size() + ServerMessage::detachment_field_chunk_limit - 1) /
            ServerMessage::detachment_field_chunk_limit);
    for (std::size_t packet = 0; packet < packet_count; ++packet)
    {
        const std::size_t first = packet * ServerMessage::detachment_field_chunk_limit;
        const std::size_t last = std::min(changed.size(), first + ServerMessage::detachment_field_chunk_limit);
        ServerMessage message;
        message.type = ServerMessage::Type::DetachmentField;
        message.world_id = world_ref.id;
        message.world_generation = world_ref.generation;
        message.field_plane = plane;
        message.field_sequence = sequence;
        message.field_cell_size = static_cast<std::uint16_t>(world->GetCellSize());
        message.field_background = background;
        message.field_baseline = baseline;
        message.field_batch_begin = packet == 0;
        message.field_batch_end = packet + 1 == packet_count;
        message.field_chunks.insert(message.field_chunks.end(), changed.begin() + first, changed.begin() + last);
        if (!QueueMessage(player, message)) return false;
    }

    const std::uint64_t next_baseline_tick = baseline ? m_server.GetTick() + 200 : current->second.next_baseline_tick;
    m_detachment_field_publications.insert_or_assign(player.GetId(), SDetachmentFieldPublication{
        player.SessionGeneration(), world_ref, plane, sequence, world->FieldRevision(),
        next_baseline_tick, min_x, min_y, max_x, max_y, background, true, std::move(next_revisions)});
    return true;
}

void INetworkModule::UpdateDetachmentFieldViews()
{
    for (const auto& player : m_players)
    {
        if (!player) continue;
        if (m_pending_scene_syncs.contains(player->GetId())) continue;
        QueueDetachmentField(*player);
    }
    for (auto it = m_detachment_field_publications.begin(); it != m_detachment_field_publications.end();)
    {
        const auto* player = FindPlayerById(it->first);
        if (!player || !player->IsAuthenticated() || !player->IsConnected() ||
            player->SessionGeneration() != it->second.session_generation)
            it = m_detachment_field_publications.erase(it);
        else ++it;
    }
}

void INetworkModule::RetryPendingSceneSyncs()
{
    const auto pending = m_pending_scene_syncs;
    for (const auto& [id, request] : pending)
    {
        CPlayer* player = FindPlayerById(id);
        if (!player || player->SessionGeneration() != request.generation) { m_pending_scene_syncs.erase(id); continue; }
        if (!player->IsConnected() || !player->IsAuthenticated()) continue;
        if (!FlushSendBuffer(*player)) { player->DetachSocket(); continue; }
        QueuePlayerBaseline(*player, request.full_scene);
    }
}

bool INetworkModule::QueueEnvironment(CPlayer& player)
{
    const IWeatherDiurnalView* system = m_server.Extensions().Globals().Find<IWeatherDiurnalView>();
    if (!system) return false;

    const SWeatherDiurnalClientState environment = system->GetClientState();
    ServerMessage msg;
    msg.type = ServerMessage::Type::Environment;
    msg.environment_anchor_tick = m_server.GetTick();
    msg.time_of_day = static_cast<std::uint16_t>(
        std::llround(std::clamp(environment.time_of_day, 0.0, 1.0) * static_cast<double>(UINT16_MAX)));
    msg.day_duration_seconds = static_cast<float>(system->DayDurationSeconds());
    msg.fixed_dt_seconds = m_server.GetFixedDtSeconds();
    for (std::size_t index = 0; index < server_environment_weather_count; ++index)
    {
        const float intensity =
            index < static_cast<std::size_t>(EWeatherType::Count) ? environment.weather_intensity[index] : 0.f;
        msg.weather_intensity[index] =
            static_cast<std::uint8_t>(std::llround(std::clamp(intensity, 0.f, 1.f) * 255.f));
    }
    const SWeatherDiurnalSnapshot snapshot = system->GetWeatherDiurnalSnapshot();
    msg.wind_direction = static_cast<std::uint8_t>(std::llround(
        std::clamp(snapshot.meteorology.wind_direction_degrees / 360.f, 0.f, 1.f) * 255.f));
    msg.wind_speed = static_cast<std::uint8_t>(
        std::llround(std::clamp(snapshot.meteorology.wind_speed / 20.f, 0.f, 1.f) * 255.f));
    return QueueMessage(player, msg);
}

void INetworkModule::QueueCodexFull(CPlayer& player)
{
    // 包含零进度项，供客户端绘制完整图鉴。
    ServerMessage msg;
    msg.type = ServerMessage::Type::CodexFull;
    const auto& codex = player.GetCodex();
    msg.codex_entries.reserve(
        (mob_type_names.size() - 1) * (static_cast<int>(ERarity::Primordial) - static_cast<int>(ERarity::Common) + 1));
    for (std::size_t mob = 1; mob < mob_type_names.size(); ++mob)
    {
        for (int rarity = static_cast<int>(ERarity::Common); rarity <= static_cast<int>(ERarity::Primordial); ++rarity)
        {
            const uint32_t key = (static_cast<uint32_t>(mob) << 8) | static_cast<uint32_t>(rarity);
            uint32_t count = 0;
            const auto it = codex.find(key);
            if (it != codex.end()) count = it->second;
            msg.codex_entries.push_back(
                { static_cast<uint8_t>(mob), static_cast<uint8_t>(rarity), count });
        }
    }
    if (!QueueMessage(player, msg))
    {
        LOG_WARN("network", "QueueCodexFull failed (" + std::to_string(msg.codex_entries.size()) + " entries)");
    }
}

void INetworkModule::QueueCodexLoot(CPlayer& player)
{
    ServerMessage msg;
    msg.type = ServerMessage::Type::CodexLoot;
    for (const auto& [key, drops] : GetDropRateTable())
    {
        for (const SDropRate& drop : drops)
        {
            msg.codex_loot_entries.push_back(
                { static_cast<uint8_t>(key.mob_type), static_cast<uint8_t>(key.rarity),
                  static_cast<uint8_t>(drop.type), static_cast<uint8_t>(drop.rarity),
                  static_cast<uint16_t>(std::clamp(drop.drop_rate, 0.0, 1.0) * 10000.0) });
            if (msg.codex_loot_entries.size() == 1024)
            {
                if (!QueueMessage(player, msg)) return;
                msg.codex_loot_entries.clear();
            }
        }
    }
    QueueMessage(player, msg);
}

void INetworkModule::SendCodexDelta(CPlayer& player, uint8_t mob_type, uint8_t rarity, uint32_t count)
{
    if (!player.IsConnected() || !player.IsAuthenticated()) return;
    ServerMessage msg;
    msg.type = ServerMessage::Type::CodexDelta;
    msg.codex_delta_entries.push_back({ mob_type, rarity, count });
    QueueMessage(player, msg);
}

void INetworkModule::BroadcastLightningChain(CGameWorld& world, const std::vector<florrbt::Vector2f>& points,
                                             std::uint8_t style)
{
    ServerMessage msg;
    msg.type = ServerMessage::Type::LightningChain;
    msg.lightning_points = points;
    msg.lightning_style = style;
    for (const auto& player : m_players)
    {
        if (!player || !player->IsConnected() || !player->IsAuthenticated()) continue;
        CEntity* entity = player->GetEntity();
        if (!entity || entity->GameWorld() != &world) continue;
        QueueMessage(*player, msg);
    }
}

bool INetworkModule::SendTerrainDelta(CPlayer& player, uint8_t layer, uint16_t row, uint16_t col, uint32_t gid)
{
    ServerMessage msg;
    msg.type = ServerMessage::Type::TerrainDelta;
    msg.terrain_layer = layer;
    msg.terrain_row = row;
    msg.terrain_col = col;
    msg.terrain_gid = gid;
    return QueueMessage(player, msg);
}

void INetworkModule::BroadcastTerrainDelta(CGameWorld& world, uint8_t layer, uint16_t row, uint16_t col, uint32_t gid)
{
    m_dev_debug->BroadcastTerrain(world, layer, row, col, gid);
    for (const auto& player : m_players)
    {
        if (!player || !player->IsConnected() || !player->IsAuthenticated()) continue;
        CEntity* entity = player->GetEntity();
        if (!entity || entity->GameWorld() != &world) continue;
        SendTerrainDelta(*player, layer, row, col, gid);
    }
}

bool INetworkModule::SendTerrainWallRemove(CPlayer& player, florrbt::Vector2f min_pos, florrbt::Vector2f max_pos)
{
    ServerMessage msg;
    msg.type = ServerMessage::Type::TerrainWallRemove;
    msg.wall_remove_min = min_pos;
    msg.wall_remove_max = max_pos;
    return QueueMessage(player, msg);
}

void INetworkModule::BroadcastTerrainWallRemove(CGameWorld& world, florrbt::Vector2f min_pos, florrbt::Vector2f max_pos)
{
    m_dev_debug->BroadcastWallRemoval(world, min_pos.x, min_pos.y, max_pos.x, max_pos.y);
    for (const auto& player : m_players)
    {
        if (!player || !player->IsConnected() || !player->IsAuthenticated()) continue;
        CEntity* entity = player->GetEntity();
        if (!entity || entity->GameWorld() != &world) continue;
        SendTerrainWallRemove(*player, min_pos, max_pos);
    }
}

void INetworkModule::BroadcastEnvironmentIfChanged()
{
    const IWeatherDiurnalView* system = m_server.Extensions().Globals().Find<IWeatherDiurnalView>();
    if (!system) return;
    // 客户端由时间锚点外推，天气随快照同步；环境消息仅在连接、日长改变或时间跳变时重发。
    const SWeatherDiurnalSnapshot snapshot = system->GetWeatherDiurnalSnapshot();
    const float day_duration = static_cast<float>(system->DayDurationSeconds());
    const bool day_changed = day_duration != m_last_environment_day_duration;
    const double raw_jump = std::abs(snapshot.time_of_day - m_last_environment_time_of_day);
    const double time_jump = std::min(raw_jump, 1.0 - raw_jump);
    // 自然推进约每帧 2e-6，远小于命令造成的时间跳变。
    const bool time_jumped = time_jump > 0.002;
    if (!day_changed && !time_jumped) return;
    m_last_environment_day_duration = day_duration;
    m_last_environment_time_of_day = snapshot.time_of_day;

    // 此处只入队，发送由网络线程负责，避免并发发送导致误断线。
    for (const auto& player : m_players)
    {
        if (!player || !player->IsConnected() || !player->IsAuthenticated()) continue;
        QueueEnvironment(*player);
    }
}
