#include "snapshot_types.h"

bool ServerEntitySnap::ParsePallid(const uint8_t* data, size_t len, size_t& offset, ServerEntitySnap& snap)
{
    if (offset + entity_pallid_packet_size > len) return false;
    const std::uint8_t flags = data[offset++];
    const std::uint8_t phase = (flags >> 1) & 3u;
    if (phase > 2 || (flags & 0xf0u)) return false;
    SEntityPallidSnap state;
    state.plane = flags & 1u;
    state.phase = phase;
    state.detachment = data[offset++];
    state.lock_deciseconds = ReadU16(data, offset);
    if (flags & 8u)
    {
        if (offset + sizeof(float) > len) return false;
        state.deferred_delta = ReadF32(data, offset);
    }
    if (!std::isfinite(state.deferred_delta)) return false;
    if ((state.lock_deciseconds || state.deferred_delta != 0.f) &&
        !HasFlag(static_cast<ServerEntityFlag>(snap.flags), ServerEntityFlag::Owner))
        return false;
    snap.pallid = state;
    return true;
}

void ServerEntitySnap::PackPallid(const SEntityPallidSnap& state, uint8_t* out, size_t& offset)
{
    out[offset++] = static_cast<uint8_t>((state.phase << 1) | state.plane |
        (state.deferred_delta != 0.f ? 8u : 0u));
    out[offset++] = state.detachment;
    WriteU16(out, offset, state.lock_deciseconds);
    if (state.deferred_delta != 0.f) WriteF32(out, offset, state.deferred_delta);
}

bool ServerEntitySnap::CanPackCompact(const ServerEntitySnap& snap, florrbt::Vector2f origin, net_entity_id owner_entity_id)
{
    if (snap.entity_id == owner_entity_id) return false;
    if ((snap.flags & static_cast<uint16_t>(ServerEntityFlag::Owner)) != 0) return false;
    if (!snap.name.empty() || !snap.primary_slots.empty()) return false;
    if (!snap.hallucinations.empty()) return false;
    if (snap.presentation.HasState() || snap.runtime_value.has_value() || snap.segment) return false;
    return CanPackRelativeCoord(snap.pos.x - origin.x) && CanPackRelativeCoord(snap.pos.y - origin.y);
}

bool ServerEntitySnap::parse(const uint8_t* data, size_t len, size_t& offset, ServerEntitySnap& snap,
                      florrbt::Vector2f origin, bool has_origin)
{
    if (!data || offset + server_entity_format_size > len) return false;

    snap.name.clear();
    snap.primary_slots.clear();
    snap.states.clear();
    snap.hallucinations.clear();
    snap.mana = 0.f;
    snap.max_mana = 0.f;
    snap.presentation = {};
    snap.runtime_value.reset();
    snap.segment.reset();
    snap.pallid.reset();

    const uint8_t encoded_format = data[offset++];
    const bool with_pallid = (encoded_format & server_entity_snap_pallid) != 0;
    const uint8_t format = encoded_format & ~server_entity_snap_pallid;
    if (format == server_entity_snap_compact || format == server_entity_snap_compact_states)
    {
        if (!has_origin || offset + (server_entity_compact_size - server_entity_format_size) > len) return false;

        snap.entity_id = ReadU32(data, offset);
        snap.generation = ReadU64(data, offset);
        snap.entity_type = data[offset++];
        snap.team = data[offset++];
        float rel_x = UnpackRelativeCoord(static_cast<net_relative_coord>(ReadU16(data, offset)));
        float rel_y = UnpackRelativeCoord(static_cast<net_relative_coord>(ReadU16(data, offset)));
        snap.pos = florrbt::Vector2f(origin.x + rel_x, origin.y + rel_y);
        snap.radius = UnpackRadius(ReadU16(data, offset));
        snap.hp_percent = UnpackPercent(data[offset++]);
        snap.shield_percent = UnpackPercent(data[offset++]);
        snap.flags = ReadU16(data, offset);
        snap.angle = static_cast<int16_t>(ReadU16(data, offset));
        snap.rarity = data[offset++];

        if (format == server_entity_snap_compact_states)
        {
            if (offset + 1 > len) return false;
            const uint8_t state_count = data[offset++];
            if (offset + static_cast<size_t>(state_count) * entity_state_packet_size > len) return false;
            snap.states.reserve(state_count);
            for (uint8_t i = 0; i < state_count; ++i)
            {
                SEntityStateSnap state;
                state.type = static_cast<EStateType>(data[offset++]);
                state.rarity = data[offset++];
                state.value = data[offset++];
                if (!IsKnownStateType(state.type)) return false;
                snap.states.push_back(state);
            }
        }
        return !with_pallid || ParsePallid(data, len, offset, snap);
    }

    const bool with_segment = format == server_entity_snap_full_segment;
    const bool with_runtime = format == server_entity_snap_full_runtime;
    const bool with_presentation = format == server_entity_snap_full_presentation || with_runtime || with_segment;
    const bool with_states = format == server_entity_snap_full_states || with_presentation;
    if (format != server_entity_snap_full && !with_states) return false;
    if (offset + server_entity_fixed_size > len) return false;

    snap.entity_id = ReadU32(data, offset);
    snap.generation = ReadU64(data, offset);
    snap.entity_type = data[offset++];
    snap.team = data[offset++];
    // 参数求值顺序未定义；读取会推进偏移，必须先依次读完再构造。
    snap.pos.x = UnpackCoord(ReadI32(data, offset));
    snap.pos.y = UnpackCoord(ReadI32(data, offset));
    snap.radius = UnpackRadius(ReadU16(data, offset));
    snap.hp_percent = UnpackPercent(data[offset++]);
    snap.shield_percent = UnpackPercent(data[offset++]);
    snap.flags = ReadU16(data, offset);
    snap.angle = static_cast<int16_t>(ReadU16(data, offset));
    snap.rarity = data[offset++];
    if ((snap.flags & static_cast<uint16_t>(ServerEntityFlag::Owner)) != 0)
    {
        if (offset + sizeof(float) * 2 > len) return false;
        snap.mana = ReadF32(data, offset);
        snap.max_mana = ReadF32(data, offset);
    }
    uint8_t name_len = data[offset++];
    if (offset + name_len > len) return false;

    snap.name.assign(reinterpret_cast<const char*>(data + offset),
                     reinterpret_cast<const char*>(data + offset + name_len));
    offset += name_len;
    if (offset + 1 > len) return false;

    uint8_t slot_count = data[offset++];
    snap.primary_slots.reserve(slot_count);
    for (uint8_t i = 0; i < slot_count; ++i)
    {
        SOwnerPetalSlot slot;
        if (!ParseEntityOwnerPetalSlot(data, len, offset, slot)) return false;
        snap.primary_slots.push_back(slot);
    }

    if (offset + 1 > len) return false;
    uint8_t state_count = data[offset++];
    const size_t state_packet_size = with_states
                                         ? entity_state_packet_size
                                         : legacy_entity_state_packet_size;
    if (offset + static_cast<size_t>(state_count) * state_packet_size > len) return false;
    snap.states.reserve(state_count);
    for (uint8_t i = 0; i < state_count; ++i)
    {
        SEntityStateSnap state;
        state.type = static_cast<EStateType>(data[offset++]);
        state.rarity = data[offset++];
        if (with_states) state.value = data[offset++];
        if (!IsKnownStateType(state.type)) return false;
        snap.states.push_back(state);
    }

    if (with_states)
    {
        if (offset + 1 > len) return false;
        const uint8_t hallucination_count = data[offset++];
        if (offset + static_cast<size_t>(hallucination_count) * entity_hallucination_packet_size > len)
            return false;
        snap.hallucinations.reserve(hallucination_count);
        for (uint8_t i = 0; i < hallucination_count; ++i)
        {
            std::array<float, entity_hallucination_parameter_count> parameters{};
            for (float& parameter : parameters)
                parameter = static_cast<float>(static_cast<int16_t>(ReadU16(data, offset))) /
                            net_hallucination_param_scale;
            snap.hallucinations.push_back(parameters);
        }
    }
    if (with_presentation)
    {
        if (offset + entity_presentation_packet_size > len) return false;
        snap.presentation.action = static_cast<EEntityAnimation>(data[offset++]);
        snap.presentation.variant = data[offset++];
        snap.presentation.sequence = ReadU16(data, offset);
        snap.presentation.elapsed = static_cast<float>(ReadU16(data, offset)) / 1000.f;
        snap.presentation.duration = static_cast<float>(ReadU16(data, offset)) / 1000.f;
        snap.presentation.aim_angle = UnpackAngle(static_cast<int16_t>(ReadU16(data, offset)));
        if (!snap.presentation.IsValid()) return false;
    }
    std::uint8_t extra_flags = 0;
    if (with_segment)
    {
        if (offset + 1 > len) return false;
        extra_flags = data[offset++];
        if (extra_flags & ~1u) return false;
    }
    if (with_runtime || (extra_flags & 1))
    {
        if (offset + sizeof(float) > len) return false;
        const float value = ReadF32(data, offset);
        if (!std::isfinite(value) || value < 0.f) return false;
        snap.runtime_value = value;
    }
    if (with_segment)
    {
        if (offset + 14 > len) return false;
        SEntitySegmentSnap segment;
        segment.root_id = ReadU32(data, offset); segment.root_generation = ReadU64(data, offset);
        segment.index = ReadU16(data, offset);
        if (!segment.root_generation || !segment.index || segment.root_id == snap.entity_id) return false;
        snap.segment = segment;
    }
    return !with_pallid || ParsePallid(data, len, offset, snap);
}

void ServerEntitySnap::pack(const ServerEntitySnap& snap, uint8_t* out, size_t& offset, florrbt::Vector2f origin,
                     net_entity_id owner_entity_id, bool has_origin)
{
    if (has_origin && CanPackCompact(snap, origin, owner_entity_id))
    {
        const uint8_t format = snap.states.empty() ? server_entity_snap_compact : server_entity_snap_compact_states;
        out[offset++] = format | (snap.pallid ? server_entity_snap_pallid : 0);
        WriteU32(out, offset, snap.entity_id);
        WriteU64(out, offset, snap.generation);
        out[offset++] = snap.entity_type;
        out[offset++] = snap.team;
        WriteU16(out, offset, static_cast<uint16_t>(PackRelativeCoord(snap.pos.x - origin.x)));
        WriteU16(out, offset, static_cast<uint16_t>(PackRelativeCoord(snap.pos.y - origin.y)));
        WriteU16(out, offset, PackRadius(snap.radius));
        out[offset++] = PackPercent(snap.hp_percent);
        out[offset++] = PackPercent(snap.shield_percent);
        WriteU16(out, offset, snap.flags);
        WriteU16(out, offset, static_cast<uint16_t>(snap.angle));
        out[offset++] = snap.rarity;
        if (!snap.states.empty())
        {
            const uint8_t state_count =
                static_cast<uint8_t>(std::min<size_t>(snap.states.size(), UINT8_MAX));
            out[offset++] = state_count;
            for (uint8_t i = 0; i < state_count; ++i)
            {
                out[offset++] = static_cast<uint8_t>(snap.states[i].type);
                out[offset++] = snap.states[i].rarity;
                out[offset++] = snap.states[i].value;
            }
        }
        if (snap.pallid) PackPallid(*snap.pallid, out, offset);
        return;
    }

    const uint8_t format = snap.segment ? server_entity_snap_full_segment : snap.runtime_value ? server_entity_snap_full_runtime :
                    snap.presentation.HasState() ? server_entity_snap_full_presentation : server_entity_snap_full_states;
    out[offset++] = format | (snap.pallid ? server_entity_snap_pallid : 0);
    WriteU32(out, offset, snap.entity_id);
    WriteU64(out, offset, snap.generation);
    out[offset++] = snap.entity_type;
    out[offset++] = snap.team;
    WriteI32(out, offset, PackCoord(snap.pos.x));
    WriteI32(out, offset, PackCoord(snap.pos.y));
    WriteU16(out, offset, PackRadius(snap.radius));
    out[offset++] = PackPercent(snap.hp_percent);
    out[offset++] = PackPercent(snap.shield_percent);
    WriteU16(out, offset, snap.flags);
    WriteU16(out, offset, static_cast<uint16_t>(snap.angle));
    out[offset++] = snap.rarity;
    if ((snap.flags & static_cast<uint16_t>(ServerEntityFlag::Owner)) != 0)
    {
        WriteF32(out, offset, snap.mana);
        WriteF32(out, offset, snap.max_mana);
    }
    uint8_t name_len = static_cast<uint8_t>(std::min<size_t>(snap.name.size(), UINT8_MAX));
    out[offset++] = name_len;
    std::copy_n(snap.name.data(), name_len, out + offset);
    offset += name_len;
    uint8_t slot_count = static_cast<uint8_t>(std::min<size_t>(snap.primary_slots.size(), UINT8_MAX));
    out[offset++] = slot_count;
    for (uint8_t i = 0; i < slot_count; ++i)
        PackEntityOwnerPetalSlot(snap.primary_slots[i], out, offset);
    uint8_t state_count = static_cast<uint8_t>(std::min<size_t>(snap.states.size(), UINT8_MAX));
    out[offset++] = state_count;
    for (uint8_t i = 0; i < state_count; ++i)
    {
        out[offset++] = static_cast<uint8_t>(snap.states[i].type);
        out[offset++] = snap.states[i].rarity;
        out[offset++] = snap.states[i].value;
    }
    uint8_t hallucination_count =
        static_cast<uint8_t>(std::min<size_t>(snap.hallucinations.size(), UINT8_MAX));
    out[offset++] = hallucination_count;
    for (uint8_t i = 0; i < hallucination_count; ++i)
    {
        for (float parameter : snap.hallucinations[i])
        {
            const float packed = std::clamp(std::round(parameter * net_hallucination_param_scale),
                                            -32768.f, 32767.f);
            WriteU16(out, offset, static_cast<uint16_t>(static_cast<int16_t>(packed)));
        }
    }
    if (snap.presentation.HasState() || snap.runtime_value || snap.segment)
    {
        out[offset++] = static_cast<uint8_t>(snap.presentation.action);
        out[offset++] = snap.presentation.variant;
        WriteU16(out, offset, snap.presentation.sequence);
        WriteU16(out, offset, static_cast<uint16_t>(std::clamp(std::round(snap.presentation.elapsed * 1000.f), 0.f, 65535.f)));
        WriteU16(out, offset, static_cast<uint16_t>(std::clamp(std::round(snap.presentation.duration * 1000.f), 0.f, 65535.f)));
        WriteU16(out, offset, static_cast<uint16_t>(PackAngle(snap.presentation.aim_angle)));
    }
    if (snap.segment) out[offset++] = snap.runtime_value ? 1 : 0;
    if (snap.runtime_value) WriteF32(out, offset, *snap.runtime_value);
    if (snap.segment)
    {
        WriteU32(out, offset, snap.segment->root_id); WriteU64(out, offset, snap.segment->root_generation);
        WriteU16(out, offset, snap.segment->index);
    }
    if (snap.pallid) PackPallid(*snap.pallid, out, offset);
}

size_t ServerEntitySnap::GetPackedSize(const ServerEntitySnap& snap)
{
    size_t size = server_entity_format_size + server_entity_fixed_size +
                  std::min<size_t>(snap.name.size(), UINT8_MAX) + 1 + 1 +
                  std::min<size_t>(snap.states.size(), UINT8_MAX) * entity_state_packet_size + 1 +
                  std::min<size_t>(snap.hallucinations.size(), UINT8_MAX) * entity_hallucination_packet_size;
    if ((snap.flags & static_cast<uint16_t>(ServerEntityFlag::Owner)) != 0) size += sizeof(float) * 2;
    if (snap.presentation.HasState() || snap.runtime_value || snap.segment) size += entity_presentation_packet_size;
    if (snap.runtime_value) size += sizeof(float);
    if (snap.segment) size += 15;
    if (snap.pallid) size += entity_pallid_packet_size + (snap.pallid->deferred_delta != 0.f ? sizeof(float) : 0);
    const size_t slot_count = std::min<size_t>(snap.primary_slots.size(), UINT8_MAX);
    for (size_t i = 0; i < slot_count; ++i) size += GetEntityOwnerPetalSlotPackedSize(snap.primary_slots[i]);
    return size;
}

size_t ServerEntitySnap::GetPackedSize(const ServerEntitySnap& snap, florrbt::Vector2f origin, net_entity_id owner_entity_id,
                                bool has_origin)
{
    if (!has_origin || !CanPackCompact(snap, origin, owner_entity_id)) return GetPackedSize(snap);
    return server_entity_compact_size + (snap.pallid ? entity_pallid_packet_size +
        (snap.pallid->deferred_delta != 0.f ? sizeof(float) : 0) : 0) +
           (snap.states.empty()
                ? 0
                : 1 + std::min<size_t>(snap.states.size(), UINT8_MAX) * entity_state_packet_size);
}
