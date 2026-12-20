#include "network_module_internal.h"

using namespace network_module_detail;

namespace network_module_detail
{
bool IsLoopbackAddress(std::string_view address)
{
    const auto parsed = sf::IpAddress::fromString(address);
    if (!parsed) return false;
    if (*parsed == sf::IpAddress::LocalHostV4 || *parsed == sf::IpAddress::LocalHostV6) return true;

    if (!parsed->isV6()) return false;
    const auto bytes = parsed->toBytes();
    return std::all_of(bytes.begin(), bytes.begin() + 10, [](std::uint8_t value) { return value == 0; }) &&
           bytes[10] == 0xff && bytes[11] == 0xff && bytes[12] == 127;
}

bool IsProxyPort(std::string_view text)
{
    if (text.empty()) return false;
    unsigned int value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc{} && end == text.data() + text.size() && value <= 65535;
}

bool ParseProxyV1Header(std::string_view line, std::string& source_address)
{
    std::istringstream stream{ std::string(line) };
    std::string signature;
    std::string family;
    std::string source;
    std::string destination;
    std::string source_port;
    std::string destination_port;
    std::string extra;
    if (!(stream >> signature >> family >> source >> destination >> source_port >> destination_port) ||
        stream >> extra || signature != "PROXY" || (family != "TCP4" && family != "TCP6") ||
        !IsProxyPort(source_port) || !IsProxyPort(destination_port))
        return false;

    const auto parsed_source = sf::IpAddress::fromString(source);
    const auto parsed_destination = sf::IpAddress::fromString(destination);
    if (!parsed_source || !parsed_destination) return false;

    const bool ipv4 = family == "TCP4";
    if (parsed_source->isV4() != ipv4 || parsed_destination->isV4() != ipv4 ||
        *parsed_source == sf::IpAddress::AnyV4 || *parsed_source == sf::IpAddress::AnyV6)
        return false;

    source_address = parsed_source->toString();
    return true;
}

uint16_t EncodeExpProgressBps(const CPlayerFlower& flower)
{
    const std::int64_t required = flower.ExpRequired();
    if (required <= 0) return 0;

    long double progress =
        static_cast<long double>(std::max<std::int64_t>(0, flower.m_exp)) / static_cast<long double>(required);
    progress = std::clamp(progress, 0.0L, 1.0L);
    return static_cast<uint16_t>(std::clamp<long long>(std::llround(progress * 10000.0L), 0, 10000));
}

size_t PacketLengthAt(const std::vector<uint8_t>& buffer, size_t offset)
{
    if (offset + packet_length_prefix_size > buffer.size()) return 0;
    return static_cast<size_t>(buffer[offset]) | (static_cast<size_t>(buffer[offset + 1]) << 8);
}

void CompactSentPackets(CPlayer& player)
{
    if (player.m_send_offset == 0) return;
    if (player.m_send_offset >= player.m_send_buffer.size())
    {
        player.m_send_buffer.clear();
        player.m_send_offset = 0;
        return;
    }

    size_t erase_until = 0;
    while (erase_until + packet_length_prefix_size <= player.m_send_buffer.size())
    {
        size_t packet_len = PacketLengthAt(player.m_send_buffer, erase_until);
        size_t packet_end = erase_until + packet_length_prefix_size + packet_len;
        if (packet_end > player.m_send_buffer.size() || packet_end > player.m_send_offset) break;
        erase_until = packet_end;
    }

    if (erase_until == 0) return;
    player.m_send_buffer.erase(player.m_send_buffer.begin(), player.m_send_buffer.begin() + erase_until);
    player.m_send_offset -= erase_until;
}

size_t PendingSendBytes(const CPlayer& player)
{
    if (player.m_send_offset >= player.m_send_buffer.size()) return 0;
    return player.m_send_buffer.size() - player.m_send_offset;
}

size_t SnapshotBacklogSkipBytes()
{
    const size_t max_backlog = CSnapshotService::backlog_skip_bytes;
    const size_t min_backlog =
        std::min(std::max<size_t>(1, game_config::network_snapshot_backlog_min_bytes), max_backlog);
    const size_t packet_multiplier = std::max<size_t>(1, game_config::network_snapshot_backlog_packet_multiplier);
    size_t configured = game_config::network_snapshot_backlog_skip_bytes;
    if (configured == 0)
        configured = std::max(min_backlog, game_config::network_snapshot_packet_budget * packet_multiplier);
    return std::clamp(configured, min_backlog, max_backlog);
}

bool IsSlotOperate(const ClientOperate& op)
{
    return op.type == ClientOperate::Type::Equip || op.type == ClientOperate::Type::Unequip;
}

std::string ToLower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return text;
}

std::string Trim(std::string_view text)
{
    size_t begin = 0;
    while (begin < text.size() && std::isspace(static_cast<unsigned char>(text[begin])))
        ++begin;

    size_t end = text.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1])))
        --end;

    return std::string(text.substr(begin, end - begin));
}

} // namespace network_module_detail

bool INetworkModule::FlushSendBuffer(CPlayer& player)
{
    CompactSentPackets(player);
    while (!player.m_send_buffer.empty())
    {
        size_t sent = 0;
        auto status = player.GetSocket().send(player.m_send_buffer.data() + player.m_send_offset,
                                              player.m_send_buffer.size() - player.m_send_offset, sent);
        if (sent > 0)
        {
            player.m_send_offset += sent;
            CompactSentPackets(player);
        }

        if (status == sf::Socket::Status::Done)
        {
            if (sent == 0 && !player.m_send_buffer.empty()) return true;
            continue;
        }
        if (status == sf::Socket::Status::Partial || status == sf::Socket::Status::NotReady) return true;
        if (status == sf::Socket::Status::Disconnected) return false;
        LOG_WARN("network", "Send failed for player " + std::to_string(player.GetId()));
        return false;
    }
    return true;
}

void INetworkModule::DropQueuedSnapshots(CPlayer& player)
{
    CompactSentPackets(player);
    if (player.m_send_buffer.empty()) return;

    size_t scan_offset = 0;
    if (player.m_send_offset > 0)
    {
        size_t first_len = PacketLengthAt(player.m_send_buffer, 0);
        size_t first_end = packet_length_prefix_size + first_len;
        if (first_end > player.m_send_buffer.size()) return;
        scan_offset = first_end;
    }

    std::vector<uint8_t> kept;
    kept.reserve(player.m_send_buffer.size());
    kept.insert(kept.end(), player.m_send_buffer.begin(), player.m_send_buffer.begin() + scan_offset);

    size_t dropped_packets = 0;
    size_t offset = scan_offset;
    while (offset + packet_length_prefix_size <= player.m_send_buffer.size())
    {
        size_t packet_len = PacketLengthAt(player.m_send_buffer, offset);
        size_t packet_payload = offset + packet_length_prefix_size;
        size_t packet_end = packet_payload + packet_len;
        if (packet_len == 0 || packet_end > player.m_send_buffer.size())
        {
            kept.insert(kept.end(), player.m_send_buffer.begin() + offset, player.m_send_buffer.end());
            offset = player.m_send_buffer.size();
            break;
        }

        uint8_t type = player.m_send_buffer[packet_payload];
        if (type == static_cast<uint8_t>(ServerMessage::Type::Snapshot))
        {
            dropped_packets++;
        } else
        {
            kept.insert(kept.end(), player.m_send_buffer.begin() + offset, player.m_send_buffer.begin() + packet_end);
        }
        offset = packet_end;
    }

    if (offset < player.m_send_buffer.size())
    {
        kept.insert(kept.end(), player.m_send_buffer.begin() + offset, player.m_send_buffer.end());
    }
    if (dropped_packets == 0) return;

    player.m_send_buffer.swap(kept);
}

bool INetworkModule::QueueMessage(CPlayer& player, const ServerMessage& msg, size_t packed_size)
{
    const bool staging = m_scene_build_player == &player;
    const auto fail = [&]() { if (staging) m_scene_build_failed = true; return false; };
    if (!staging && m_pending_scene_syncs.contains(player.GetId()) &&
        msg.type != ServerMessage::Type::AuthResult && msg.type != ServerMessage::Type::Chat &&
        msg.type != ServerMessage::Type::DebugTicket) return false;
    if (!staging) CompactSentPackets(player);
    auto& buffer = staging ? *m_scene_build_buffer : player.m_send_buffer;
    constexpr size_t scene_budget = 4u * 1024u * 1024u;
    const size_t limit = staging ? scene_budget : game_config::network_max_send_buffer_size;
    const size_t pending = staging ? buffer.size() : PendingSendBytes(player);
    const size_t len = packed_size > 0 ? packed_size : ServerMessage::GetPackedSize(msg);
    if (len == 0 || len > UINT16_MAX)
    {
        if (msg.type == ServerMessage::Type::Snapshot)
        {
            LOG_WARN("network", "Snapshot packet size is invalid: " + std::to_string(len) + " bytes");
        }
        return fail();
    }
    if (pending > limit || len + packet_length_prefix_size > limit - pending)
    {
        LOG_WARN("network", "Player " + std::to_string(player.GetId()) + " output buffer overflow");
        return fail();
    }

    thread_local std::vector<uint8_t> payload(UINT16_MAX);
    if (payload.size() < UINT16_MAX) payload.resize(UINT16_MAX);
    size_t packed_len = ServerMessage::pack(msg, payload.data());
    if (packed_len == 0 || packed_len > UINT16_MAX || packed_len != len) return fail();

    const size_t begin = buffer.size();
    uint16_t packet_len = static_cast<uint16_t>(packed_len);
    buffer.resize(begin + packet_length_prefix_size);
    buffer[begin] = static_cast<uint8_t>(packet_len & 0xff);
    buffer[begin + 1] = static_cast<uint8_t>((packet_len >> 8) & 0xff);
    buffer.insert(buffer.end(), payload.begin(), payload.begin() + packed_len);
    return true;
}

void INetworkModule::HandleSnapshotAck(CPlayer& player, const ClientSnapshotAck& ack)
{
    if (ack.snapshot_id == full_snapshot_base_id)
    {
        ResetSnapshotState(player);
        return;
    }

    auto state_it = m_client_snapshot_states.find(player.GetId());
    if (state_it == m_client_snapshot_states.end()) return;
    SClientSnapshotState& state = state_it->second;
    if (state.acked_snapshot_id && !IsNewerUint32Sequence(ack.snapshot_id, *state.acked_snapshot_id)) return;

    auto history_it = std::find_if(state.history.begin(), state.history.end(), [&](const auto& entry) {
        return entry.snapshot_id == ack.snapshot_id;
    });
    if (history_it == state.history.end())
    {
        state.acked_snapshot_id.reset();
        return;
    }

    state.acked_snapshot_id = ack.snapshot_id;
    // 历史按发送顺序排列，按位置删除可兼容 ID 回绕。
    state.history.erase(state.history.begin(), history_it);
}

void INetworkModule::HandleInputFrame(CPlayer& player, const ClientInputFrame& frame)
{
    const std::uint64_t current_tick = m_server.GetTick();
    std::uint32_t delay_ticks = CPlayerController::MIN_INPUT_DELAY_TICKS;
    if (frame.target_server_tick > current_tick)
    {
        const std::uint64_t requested_delay = frame.target_server_tick - current_tick;
        delay_ticks = static_cast<std::uint32_t>(
            std::min<std::uint64_t>(requested_delay, CPlayerController::MAX_INPUT_DELAY_TICKS));
    }
    player.HandleScheduledOperate(frame.ToOperate(), delay_ticks, frame.sequence);
}

INetworkModule::SSnapshotHistoryEntry INetworkModule::PrepareSnapshotForSend(CPlayer& player, ServerMessage& msg,
                                                                              size_t full_size,
                                                                              size_t& actual_size)
{
    msg.base_snapshot_id = full_snapshot_base_id;
    msg.removed_entity_ids.clear();
    actual_size = full_size;

    SSnapshotHistoryEntry full_entry;
    full_entry.snapshot_id = msg.snapshot_id.value_or(0);
    full_entry.server_tick = msg.server_tick.value_or(0);
    full_entry.entities.reserve(msg.entities.size());
    for (const ServerEntitySnap& snap : msg.entities) full_entry.entities.insert_or_assign(snap.entity_id, snap);

    auto state_it = m_client_snapshot_states.find(player.GetId());
    if (state_it == m_client_snapshot_states.end() || !state_it->second.acked_snapshot_id) return full_entry;

    const std::uint32_t base_id = *state_it->second.acked_snapshot_id;
    auto base_it = std::find_if(state_it->second.history.begin(), state_it->second.history.end(),
                                [base_id](const auto& entry) { return entry.snapshot_id == base_id; });
    if (base_it == state_it->second.history.end())
    {
        state_it->second.acked_snapshot_id.reset();
        return full_entry;
    }

    ServerMessage delta;
    delta.type = ServerMessage::Type::Snapshot;
    delta.snapshot_id = msg.snapshot_id;
    delta.base_snapshot_id = base_id;
    delta.server_tick = msg.server_tick;
    delta.owner_entity_id = msg.owner_entity_id;
    delta.view_radius = msg.view_radius;
    std::copy_n(msg.weather_intensity, server_environment_weather_count, delta.weather_intensity);
    delta.wind_direction = msg.wind_direction;
    delta.wind_speed = msg.wind_speed;

    for (const ServerEntitySnap& snap : msg.entities)
    {
        auto old_it = base_it->entities.find(snap.entity_id);
        if (old_it == base_it->entities.end() || !SameServerEntitySnap(snap, old_it->second))
            delta.entities.push_back(snap);
    }

    for (const auto& [entity_id, old_snap] : base_it->entities)
    {
        (void)old_snap;
        if (full_entry.entities.find(entity_id) == full_entry.entities.end())
            delta.removed_entity_ids.push_back(entity_id);
    }
    std::sort(delta.removed_entity_ids.begin(), delta.removed_entity_ids.end());

    const size_t delta_size = ServerMessage::GetPackedSize(delta);
    if (delta_size < full_size)
    {
        msg = std::move(delta);
        actual_size = delta_size;
    }
    return full_entry;
}

void INetworkModule::RecordSentSnapshot(CPlayer& player, SSnapshotHistoryEntry entry)
{
    SClientSnapshotState& state = m_client_snapshot_states[player.GetId()];
    state.history.push_back(std::move(entry));
    while (state.history.size() > snapshot_history_limit) state.history.pop_front();
    if (state.acked_snapshot_id &&
        std::none_of(state.history.begin(), state.history.end(), [&](const auto& history_entry) {
            return history_entry.snapshot_id == *state.acked_snapshot_id;
        }))
        state.acked_snapshot_id.reset();
}

void INetworkModule::RecordSnapshotBuildTime(double elapsed_ms)
{
    SSnapshotTelemetry& telemetry = m_snapshot_telemetry;
    telemetry.build_count++;
    telemetry.last_build_ms = elapsed_ms;
    m_snapshot_build_total_ms += elapsed_ms;
    telemetry.average_build_ms = m_snapshot_build_total_ms / static_cast<double>(telemetry.build_count);
    telemetry.max_build_ms = std::max(telemetry.max_build_ms, elapsed_ms);
}

void INetworkModule::RecordSnapshotBatchTime(double elapsed_ms)
{
    SSnapshotTelemetry& telemetry = m_snapshot_telemetry;
    telemetry.batch_count++;
    telemetry.last_batch_ms = elapsed_ms;
    m_snapshot_batch_total_ms += elapsed_ms;
    telemetry.average_batch_ms = m_snapshot_batch_total_ms / static_cast<double>(telemetry.batch_count);
    telemetry.max_batch_ms = std::max(telemetry.max_batch_ms, elapsed_ms);
}

void INetworkModule::RecordQueuedSnapshot(const ServerMessage& msg, size_t full_size, size_t actual_size)
{
    SSnapshotTelemetry& telemetry = m_snapshot_telemetry;
    if (msg.base_snapshot_id.value_or(full_snapshot_base_id) == full_snapshot_base_id)
        telemetry.full_snapshots_queued++;
    else
        telemetry.delta_snapshots_queued++;
    telemetry.full_snapshot_bytes += full_size;
    telemetry.actual_snapshot_bytes += actual_size;
    telemetry.changed_entities += msg.entities.size();
    telemetry.removed_entities += msg.removed_entity_ids.size();
}

void INetworkModule::ResetSnapshotState(CPlayer& player) { m_client_snapshot_states.erase(player.GetId()); }
