#include "server_messages.h"

bool ServerMessage::ValidDetachmentFieldChunks(const std::vector<SDetachmentFieldChunk>& chunks)
{
    for (std::size_t i = 0; i < chunks.size(); ++i)
    {
        if (std::any_of(chunks[i].values.begin(), chunks[i].values.end(), [](std::int16_t value) {
            return value == (std::numeric_limits<std::int16_t>::min)();
        })) return false;
        for (std::size_t j = i + 1; j < chunks.size(); ++j)
            if (chunks[i].x == chunks[j].x && chunks[i].y == chunks[j].y) return false;
    }
    return true;
}

ServerMessage ServerMessage::parse(const uint8_t* data, size_t len)
{
    ServerMessage msg{};
    if (!data || len < 1) return msg;

    size_t offset = 0;
    msg.type = static_cast<Type>(data[offset++]);

    switch (msg.type)
    {
    case Type::Welcome:
        if (len < 32)
        {
            msg.type = Type::Unknown;
            break;
        }
        msg.player_id = ReadU32(data, offset);
        msg.player_session_generation = ReadU64(data, offset);
        msg.owner_entity_id = ReadU32(data, offset);
        msg.tick_rate = data[offset++];
        msg.world_id = ReadU32(data, offset);
        msg.world_generation = ReadU64(data, offset);
        if (offset < len)
        {
            uint8_t map_len = data[offset++];
            if (offset + map_len + 1 != len)
            {
                msg.type = Type::Unknown;
                break;
            }
            msg.map_name.assign(reinterpret_cast<const char*>(data + offset),
                                reinterpret_cast<const char*>(data + offset + map_len));
            offset += map_len;
            if (offset < len) msg.weather_enabled = data[offset++];
        }
        break;
    case Type::Snapshot: {
        if (len < server_snapshot_header_size)
        {
            msg.type = Type::Unknown;
            break;
        }
        msg.snapshot_id = ReadU32(data, offset);
        msg.base_snapshot_id = ReadU32(data, offset);
        msg.server_tick = ReadU64(data, offset);
        msg.owner_entity_id = ReadU32(data, offset);
        msg.view_radius = UnpackViewRadius(ReadI32(data, offset));

        uint16_t count = ReadU16(data, offset);
        uint16_t removed_count = ReadU16(data, offset);
        msg.entities.reserve(count);
        florrbt::Vector2f snapshot_origin = { 0.f, 0.f };
        bool has_snapshot_origin = false;
        for (uint16_t i = 0; i < count; ++i)
        {
            ServerEntitySnap snap;
            if (!ServerEntitySnap::parse(data, len, offset, snap, snapshot_origin, has_snapshot_origin))
            {
                msg.entities.clear();
                msg.type = Type::Unknown;
                break;
            }
            if (!has_snapshot_origin)
            {
                snapshot_origin = snap.pos;
                has_snapshot_origin = true;
            }
            msg.entities.push_back(snap);
        }
        if (msg.type == Type::Unknown) break;
        if (offset + static_cast<size_t>(removed_count) * sizeof(net_entity_id) > len)
        {
            msg.entities.clear();
            msg.type = Type::Unknown;
            break;
        }
        msg.removed_entity_ids.reserve(removed_count);
        for (uint16_t i = 0; i < removed_count; ++i)
            msg.removed_entity_ids.push_back(ReadU32(data, offset));
        if (offset + server_environment_weather_count + server_environment_wind_size > len)
        {
            msg.entities.clear();
            msg.removed_entity_ids.clear();
            msg.type = Type::Unknown;
            break;
        }
        for (size_t i = 0; i < server_environment_weather_count; ++i)
            msg.weather_intensity[i] = data[offset++];
        msg.wind_direction = data[offset++];
        msg.wind_speed = data[offset++];
        break;
    }
    case Type::DebugTicket: {
        if (len != 1 + dev_debug::ticket_size) { msg.type = Type::Unknown; break; }
        msg.debug_ticket.assign(reinterpret_cast<const char*>(data + offset), dev_debug::ticket_size);
        if (!dev_debug::IsTicket(msg.debug_ticket)) msg.type = Type::Unknown;
        offset += dev_debug::ticket_size;
        break;
    }
    case Type::SkillResult: {
        if (len != 4)
        {
            msg.type = Type::Unknown;
            break;
        }
        const uint8_t result = data[offset++];
        if (!IsKnownSkillRequestResult(result))
        {
            msg.type = Type::Unknown;
            break;
        }
        msg.skill_result = static_cast<ESkillRequestResult>(result);
        msg.skill_index = data[offset++];
        msg.skill_count = data[offset++];
        break;
    }
    case Type::ClientFeatures:
    case Type::AccountLinks:
    case Type::MobInfo: {
    case Type::RoomConfigSchema:
    case Type::RoomConfigState:
    case Type::RoomConfigResult:
        if (len < 3) { msg.type = Type::Unknown; break; }
        const auto count = ReadU16(data, offset);
        if (!count || count > max_service_payload_size || offset + count != len) { msg.type = Type::Unknown; break; }
        msg.service_payload.assign(reinterpret_cast<const char*>(data + offset), count);
        break;
    }
    case Type::AuthResult: {
        if (len < 3)
        {
            msg.type = Type::Unknown;
            break;
        }
        const uint8_t result_code = data[offset++];
        if (!IsKnownAuthResultCode(result_code))
        {
            msg.type = Type::Unknown;
            break;
        }
        msg.auth_result_code = static_cast<EAuthResultCode>(result_code);
        uint8_t message_len = data[offset++];
        if (offset + message_len > len)
        {
            msg.type = Type::Unknown;
            break;
        }
        msg.auth_message.assign(reinterpret_cast<const char*>(data + offset),
                                reinterpret_cast<const char*>(data + offset + message_len));
        offset += message_len;
        if (offset < len)
        {
            const uint8_t email_policy = data[offset++];
            if (!IsKnownEmailPolicy(email_policy))
            {
                msg.type = Type::Unknown;
                break;
            }
            msg.email_policy = static_cast<EEmailPolicy>(email_policy);
        }
        if (offset < len) msg.email_bound = data[offset++] != 0;
        if (offset < len)
        {
            if (offset + 10 > len) { msg.type = Type::Unknown; break; }
            const auto device_size = data[offset++], token_size = data[offset++];
            msg.auth_recovery_expires_at = ReadU64(data, offset);
            if ((device_size && device_size != auth_recovery_device_size) ||
                (token_size && token_size != auth_recovery_token_size) || offset + device_size + token_size != len)
            { msg.type = Type::Unknown; break; }
            msg.auth_recovery_device_id.assign(reinterpret_cast<const char*>(data + offset), device_size); offset += device_size;
            msg.auth_recovery_token.assign(reinterpret_cast<const char*>(data + offset), token_size);
        }
        break;
    }
    case Type::OwnerState:
        if (len < 7)
        {
            msg.type = Type::Unknown;
            break;
        }
        msg.level = data[offset++];
        msg.flags = data[offset++];
        msg.petal_slots = data[offset++];
        msg.secondary_slots_count = data[offset++];
        {
            const size_t slot_bytes =
                (static_cast<size_t>(*msg.petal_slots) + static_cast<size_t>(*msg.secondary_slots_count)) *
                owner_slot_packet_size;
            if (offset + 2 + slot_bytes <= len)
            {
                msg.exp_progress_bps = ReadU16(data, offset);
            } else
            {
                msg.exp_progress_bps = 0;
            }
            if (offset + slot_bytes > len)
            {
                msg.type = Type::Unknown;
                break;
            }
        }
        if (msg.type == Type::Unknown)
        {
            break;
        }
        msg.owner_slots.reserve(*msg.petal_slots);
        for (uint8_t i = 0; i < *msg.petal_slots; ++i)
        {
            SOwnerPetalSlot slot;
            slot.petal_type = data[offset++];
            slot.rarity = data[offset++];
            msg.owner_slots.push_back(slot);
        }
        msg.secondary_slots.reserve(*msg.secondary_slots_count);
        for (uint8_t i = 0; i < *msg.secondary_slots_count; ++i)
        {
            SOwnerPetalSlot slot;
            slot.petal_type = data[offset++];
            slot.rarity = data[offset++];
            msg.secondary_slots.push_back(slot);
        }
        if (offset < len)
        {
            if (offset + 3 > len)
            {
                msg.type = Type::Unknown;
                break;
            }
            msg.talent_points = ReadU16(data, offset);
            uint8_t talent_count = data[offset++];
            if (offset + static_cast<size_t>(talent_count) * talent_packet_item_size > len)
            {
                msg.type = Type::Unknown;
                break;
            }
            msg.talents.reserve(talent_count);
            for (uint8_t i = 0; i < talent_count; ++i)
            {
                STalentPacketItem talent;
                talent.id = static_cast<ETalentId>(ReadU16(data, offset));
                talent.rarity = data[offset++];
                talent.rank = data[offset++];
                msg.talents.push_back(talent);
            }
        }
        break;
    case Type::Inventory: {
        if (len < 3)
        {
            msg.type = Type::Unknown;
            break;
        }
        uint16_t count = ReadU16(data, offset);
        if (offset + static_cast<size_t>(count) * inventory_item_packet_size > len)
        {
            msg.type = Type::Unknown;
            break;
        }
        msg.inventory.reserve(count);
        for (uint16_t i = 0; i < count; ++i)
        {
            SInventoryItem item;
            item.petal_type = data[offset++];
            item.rarity = data[offset++];
            item.count = ReadU32(data, offset);
            msg.inventory.push_back(item);
        }
        if (offset + 18 > len) { msg.type = Type::Unknown; break; }
        msg.inventory_revision = ReadU64(data, offset); msg.inventory_last_request = ReadU64(data, offset);
        const auto scope_size = data[offset++], actor_size = data[offset++];
        if (offset + scope_size + actor_size != len) { msg.type = Type::Unknown; break; }
        msg.inventory_scope.assign(reinterpret_cast<const char*>(data + offset), scope_size); offset += scope_size;
        msg.inventory_actor_scope.assign(reinterpret_cast<const char*>(data + offset), actor_size);
        break;
    }
    case Type::Chat: {
        if (len < 20)
        {
            msg.type = Type::Unknown;
            break;
        }
        uint8_t flag = data[offset++];
        if (flag > static_cast<uint8_t>(EChatFlag::Squad))
        {
            msg.type = Type::Unknown;
            break;
        }
        msg.chat.flag = static_cast<EChatFlag>(flag);
        msg.chat.player_id = ReadU32(data, offset);
        msg.chat.session_generation = ReadU64(data, offset);
        msg.chat.time = ReadU32(data, offset);
        uint8_t name_len = data[offset++];
        uint8_t message_len = data[offset++];
        if (offset + name_len + message_len > len)
        {
            msg.type = Type::Unknown;
            break;
        }
        msg.chat.player_name.assign(reinterpret_cast<const char*>(data + offset),
                                    reinterpret_cast<const char*>(data + offset + name_len));
        offset += name_len;
        msg.chat.message.assign(reinterpret_cast<const char*>(data + offset),
                                reinterpret_cast<const char*>(data + offset + message_len));
        offset += message_len;
        break;
    }
    case Type::PartyState: {
        if (len < 14) { msg.type = Type::Unknown; break; }
        msg.party.leader_id = ReadU32(data, offset);
        msg.party.leader_generation = ReadU64(data, offset);
        const auto count = data[offset++];
        if (count > SPartyState::max_members || offset + size_t(count) * 38 > len)
        { msg.type = Type::Unknown; break; }
        for (size_t i = 0; i < count; ++i)
        {
            if (offset + 38 > len) { msg.type = Type::Unknown; break; }
            SPartyMember member;
            member.player_id = ReadU32(data, offset); member.session_generation = ReadU64(data, offset);
            const auto flags = data[offset++];
            if (flags & ~3u) { msg.type = Type::Unknown; break; }
            member.connected = (flags & 1) != 0; member.has_entity = (flags & 2) != 0;
            member.world_id = ReadU32(data, offset); member.world_generation = ReadU64(data, offset);
            member.entity_id = ReadU32(data, offset); member.entity_generation = ReadU64(data, offset);
            const auto size = data[offset++];
            if (offset + size > len) { msg.type = Type::Unknown; break; }
            member.name.assign(reinterpret_cast<const char*>(data + offset), size); offset += size;
            msg.party.members.push_back(std::move(member));
        }
        if (offset != len || !IsValidPartyState(msg.party)) msg.type = Type::Unknown;
        break;
    }
    case Type::EconomyResult: {
        if (len < 30) { msg.type = Type::Unknown; break; }
        const auto operation = data[offset++], outcome = data[offset++], recorded = data[offset++];
        if (operation < 1 || operation > 3 || outcome > static_cast<unsigned>(EEconomyOutcome::Pending) || recorded > 1)
        { msg.type = Type::Unknown; break; }
        msg.economy_operation = static_cast<EEconomyOperation>(operation); msg.economy_outcome = static_cast<EEconomyOutcome>(outcome);
        msg.economy_recorded = recorded != 0;
        msg.economy_request_id = ReadU64(data, offset); msg.inventory_revision = ReadU64(data, offset);
        const auto size = data[offset++];
        if (offset + size + 9 > len) { msg.type = Type::Unknown; break; }
        msg.inventory_scope.assign(reinterpret_cast<const char*>(data + offset), size); offset += size;
        if (offset + 9 > len)
        {
            msg.type = Type::Unknown;
            break;
        }
        msg.craft_success = data[offset++] != 0;
        msg.craft_petal_type = data[offset++];
        msg.craft_rarity = data[offset++];
        msg.craft_consumed = ReadU32(data, offset);
        uint16_t count = ReadU16(data, offset);
        if (offset + static_cast<size_t>(count) * inventory_item_packet_size > len)
        {
            msg.type = Type::Unknown;
            break;
        }
        msg.craft_items.reserve(count);
        for (uint16_t i = 0; i < count; ++i)
        {
            SInventoryItem item;
            item.petal_type = data[offset++];
            item.rarity = data[offset++];
            item.count = ReadU32(data, offset);
            msg.craft_items.push_back(item);
        }
        break;
    }
    case Type::Environment:
        if (len != 25)
        {
            msg.type = Type::Unknown;
            break;
        }
        msg.environment_anchor_tick = ReadU64(data, offset);
        msg.time_of_day = ReadU16(data, offset);
        msg.day_duration_seconds = ReadF32(data, offset);
        msg.fixed_dt_seconds = ReadF32(data, offset);
        for (size_t i = 0; i < server_environment_weather_count; ++i)
            msg.weather_intensity[i] = data[offset++];
        msg.wind_direction = data[offset++];
        msg.wind_speed = data[offset++];
        break;
    case Type::CodexFull:
        if (len < 2)
        {
            msg.type = Type::Unknown;
            break;
        }
        {
            uint16_t count = ReadU16(data, offset);
            if (offset + static_cast<size_t>(count) * 7 > len)
            {
                msg.type = Type::Unknown;
                break;
            }
            msg.codex_entries.reserve(count);
            for (uint16_t i = 0; i < count; ++i)
            {
                SCodexEntry entry;
                entry.mob_type = data[offset++];
                entry.rarity = data[offset++];
                entry.count = ReadU32(data, offset);
                msg.codex_entries.push_back(entry);
            }
        }
        break;
    case Type::CodexDelta:
        if (len < 1)
        {
            msg.type = Type::Unknown;
            break;
        }
        {
            uint8_t count = data[offset++];
            if (offset + static_cast<size_t>(count) * 6 > len)
            {
                msg.type = Type::Unknown;
                break;
            }
            msg.codex_delta_entries.reserve(count);
            for (uint8_t i = 0; i < count; ++i)
            {
                SCodexEntry entry;
                entry.mob_type = data[offset++];
                entry.rarity = data[offset++];
                entry.count = ReadU32(data, offset);
                msg.codex_delta_entries.push_back(entry);
            }
        }
        break;
    case Type::CodexLoot:
        if (len < 2)
        {
            msg.type = Type::Unknown;
            break;
        }
        {
            uint16_t count = ReadU16(data, offset);
            if (offset + static_cast<size_t>(count) * 6 > len)
            {
                msg.type = Type::Unknown;
                break;
            }
            msg.codex_loot_entries.reserve(count);
            for (uint16_t i = 0; i < count; ++i)
            {
                SCodexLootEntry entry;
                entry.mob_type = data[offset++];
                entry.mob_rarity = data[offset++];
                entry.petal_type = data[offset++];
                entry.drop_rarity = data[offset++];
                entry.drop_rate = ReadU16(data, offset);
                msg.codex_loot_entries.push_back(entry);
            }
        }
        break;
    case Type::CombatFeedback: {
        if (offset >= len) { msg.type = Type::Unknown; break; }
        const size_t count = data[offset++];
        if (count > combat_hit_limit || offset + count * combat_hit_size > len)
        { msg.type = Type::Unknown; break; }
        for (size_t i = 0; i < count; ++i)
        {
            SCombatHit hit;
            hit.target_id = ReadU32(data, offset);
            hit.target_generation = ReadU64(data, offset);
            hit.pos.x = UnpackCoord(ReadI32(data, offset));
            hit.pos.y = UnpackCoord(ReadI32(data, offset));
            hit.radius = UnpackRadius(ReadU16(data, offset));
            hit.amount = ReadF32(data, offset);
            hit.kind = data[offset++];
            hit.source_type = data[offset++];
            hit.source_rarity = data[offset++];
            if (!std::isfinite(hit.amount) || hit.amount < 0.f || hit.kind > 3)
            { msg.type = Type::Unknown; msg.combat_hits.clear(); break; }
            msg.combat_hits.push_back(hit);
        }
        break;
    }
    case Type::LightningChain:
        if (len < 1)
        {
            msg.type = Type::Unknown;
            break;
        }
        {
            uint8_t count = data[offset++];
            if (offset + static_cast<size_t>(count) * 8 > len)
            {
                msg.type = Type::Unknown;
                break;
            }
            msg.lightning_points.reserve(count);
            for (uint8_t i = 0; i < count; ++i)
            {
                const float x = UnpackCoord(ReadI32(data, offset));
                const float y = UnpackCoord(ReadI32(data, offset));
                msg.lightning_points.push_back({ x, y });
            }
            // 兼容旧消息缺少样式字段时的普通白色闪电。
            if (offset < len) msg.lightning_style = data[offset++];
        }
        break;
    case Type::DetachmentField: {
        // Header including type: world, generation, plane, sequence, cell
        // size, background, flags, chunk count.
        if (len < 24) { msg.type = Type::Unknown; break; }
        msg.world_id = ReadU32(data, offset);
        msg.world_generation = ReadU64(data, offset);
        msg.field_plane = data[offset++];
        msg.field_sequence = ReadU32(data, offset);
        msg.field_cell_size = ReadU16(data, offset);
        msg.field_background = data[offset++];
        const std::uint8_t flags = data[offset++];
        msg.field_baseline = (flags & 1) != 0;
        msg.field_batch_begin = (flags & 2) != 0;
        msg.field_batch_end = (flags & 4) != 0;
        const bool relative = (flags & 8) != 0;
        const auto count = ReadU16(data, offset);
        if (!msg.world_generation || msg.field_plane > 1 || !msg.field_cell_size || (flags & ~15u) ||
            count > detachment_field_chunk_limit || (!msg.field_baseline && !msg.field_sequence) ||
            (count == 0 && !(msg.field_batch_begin && msg.field_batch_end)) ||
            offset + static_cast<std::size_t>(count) * (relative ? 516 : 260) != len)
        { msg.type = Type::Unknown; break; }
        msg.field_chunks.reserve(count);
        for (std::uint16_t i = 0; i < count; ++i)
        {
            SDetachmentFieldChunk chunk;
            chunk.x = static_cast<std::int16_t>(ReadU16(data, offset));
            chunk.y = static_cast<std::int16_t>(ReadU16(data, offset));
            if (std::any_of(msg.field_chunks.begin(), msg.field_chunks.end(), [&](const auto& prior) {
                return prior.x == chunk.x && prior.y == chunk.y;
            }))
            { msg.type = Type::Unknown; msg.field_chunks.clear(); break; }
            bool valid = true;
            for (auto& value : chunk.values)
            {
                if (relative)
                {
                    value = static_cast<std::int16_t>(ReadU16(data, offset));
                    valid &= value != (std::numeric_limits<std::int16_t>::min)();
                }
                else
                    value = static_cast<std::int16_t>(std::lround(
                        (static_cast<int>(data[offset++]) - msg.field_background) * (32767.0 / 255.0)));
            }
            if (!valid) { msg.type = Type::Unknown; msg.field_chunks.clear(); break; }
            msg.field_chunks.push_back(std::move(chunk));
        }
        break;
    }
    default:
        msg.type = Type::Unknown;
        break;
    }
    return msg;
}

size_t ServerMessage::pack(const ServerMessage& msg, uint8_t* out)
{
    if (!out) return 0;

    size_t offset = 0;
    out[offset++] = static_cast<uint8_t>(msg.type);

    switch (msg.type)
    {
    case Type::Welcome:
        WriteU32(out, offset, msg.player_id.value_or(0));
        WriteU64(out, offset, msg.player_session_generation);
        WriteU32(out, offset, msg.owner_entity_id.value_or(0));
        out[offset++] = msg.tick_rate.value_or(60);
        WriteU32(out, offset, msg.world_id);
        WriteU64(out, offset, msg.world_generation);
        {
            uint8_t map_len = static_cast<uint8_t>(std::min<size_t>(msg.map_name.size(), UINT8_MAX));
            out[offset++] = map_len;
            std::copy_n(msg.map_name.data(), map_len, out + offset);
            offset += map_len;
            out[offset++] = msg.weather_enabled.value_or(1);
        }
        return offset;
    case Type::Snapshot: {
        WriteU32(out, offset, msg.snapshot_id.value_or(0));
        WriteU32(out, offset, msg.base_snapshot_id.value_or(full_snapshot_base_id));
        WriteU64(out, offset, msg.server_tick.value_or(0));
        WriteU32(out, offset, msg.owner_entity_id.value_or(0));
        WriteI32(out, offset, PackViewRadius(msg.view_radius.value_or(0.f)));
        uint16_t count = static_cast<uint16_t>(std::min<size_t>(msg.entities.size(), UINT16_MAX));
        WriteU16(out, offset, count);
        uint16_t removed_count =
            static_cast<uint16_t>(std::min<size_t>(msg.removed_entity_ids.size(), UINT16_MAX));
        WriteU16(out, offset, removed_count);
        florrbt::Vector2f snapshot_origin = { 0.f, 0.f };
        bool has_snapshot_origin = false;
        net_entity_id owner_id = msg.owner_entity_id.value_or(0);
        for (uint16_t i = 0; i < count; ++i)
        {
            ServerEntitySnap::pack(msg.entities[i], out, offset, snapshot_origin, owner_id, has_snapshot_origin);
            if (!has_snapshot_origin)
            {
                snapshot_origin = msg.entities[i].pos;
                has_snapshot_origin = true;
            }
        }
        for (uint16_t i = 0; i < removed_count; ++i) WriteU32(out, offset, msg.removed_entity_ids[i]);
        for (size_t i = 0; i < server_environment_weather_count; ++i)
            out[offset++] = msg.weather_intensity[i];
        out[offset++] = msg.wind_direction;
        out[offset++] = msg.wind_speed;
        return offset;
    }
    case Type::DebugTicket: {
        if (!dev_debug::IsTicket(msg.debug_ticket)) return 0;
        std::copy_n(msg.debug_ticket.data(), dev_debug::ticket_size, out + offset);
        return offset + dev_debug::ticket_size;
    }
    case Type::SkillResult:
        out[offset++] = static_cast<uint8_t>(msg.skill_result.value_or(ESkillRequestResult::Unavailable));
        out[offset++] = msg.skill_index;
        out[offset++] = msg.skill_count;
        return offset;
    case Type::ClientFeatures:
    case Type::AccountLinks:
    case Type::MobInfo:
    case Type::RoomConfigSchema:
    case Type::RoomConfigState:
    case Type::RoomConfigResult:
        if (msg.service_payload.empty() || msg.service_payload.size() > max_service_payload_size) return 0;
        WriteU16(out, offset, static_cast<uint16_t>(msg.service_payload.size()));
        std::copy(msg.service_payload.begin(), msg.service_payload.end(), out + offset);
        return offset + msg.service_payload.size();
    case Type::AuthResult: {
        out[offset++] = static_cast<uint8_t>(msg.auth_result_code.value_or(EAuthResultCode::Failed));
        if ((!msg.auth_recovery_device_id.empty() && msg.auth_recovery_device_id.size() != auth_recovery_device_size) ||
            (!msg.auth_recovery_token.empty() && msg.auth_recovery_token.size() != auth_recovery_token_size)) return 0;
        uint8_t message_len = static_cast<uint8_t>(std::min<size_t>(msg.auth_message.size(), UINT8_MAX));
        out[offset++] = message_len;
        std::copy_n(msg.auth_message.data(), message_len, out + offset);
        offset += message_len;
        out[offset++] = static_cast<uint8_t>(msg.email_policy.value_or(EEmailPolicy::Disabled));
        out[offset++] = msg.email_bound.value_or(false) ? 1 : 0;
        out[offset++] = static_cast<uint8_t>(msg.auth_recovery_device_id.size());
        out[offset++] = static_cast<uint8_t>(msg.auth_recovery_token.size());
        WriteU64(out, offset, msg.auth_recovery_expires_at);
        std::copy_n(msg.auth_recovery_device_id.data(), msg.auth_recovery_device_id.size(), out + offset); offset += msg.auth_recovery_device_id.size();
        std::copy_n(msg.auth_recovery_token.data(), msg.auth_recovery_token.size(), out + offset); offset += msg.auth_recovery_token.size();
        return offset;
    }
    case Type::OwnerState: {
        uint8_t slot_count = static_cast<uint8_t>(std::min<size_t>(msg.owner_slots.size(), UINT8_MAX));
        uint8_t secondary_slot_count =
            static_cast<uint8_t>(std::min<size_t>(msg.secondary_slots.size(), UINT8_MAX));
        out[offset++] = msg.level.value_or(1);
        out[offset++] = msg.flags.value_or(0);
        out[offset++] = slot_count;
        out[offset++] = secondary_slot_count;
        WriteU16(out, offset, std::min<uint16_t>(msg.exp_progress_bps.value_or(0), 10000));
        for (uint8_t i = 0; i < slot_count; ++i)
        {
            out[offset++] = msg.owner_slots[i].petal_type;
            out[offset++] = msg.owner_slots[i].rarity;
        }
        for (uint8_t i = 0; i < secondary_slot_count; ++i)
        {
            out[offset++] = msg.secondary_slots[i].petal_type;
            out[offset++] = msg.secondary_slots[i].rarity;
        }
        WriteU16(out, offset, msg.talent_points.value_or(0));
        uint8_t talent_count = static_cast<uint8_t>(std::min<size_t>(msg.talents.size(), UINT8_MAX));
        out[offset++] = talent_count;
        for (uint8_t i = 0; i < talent_count; ++i)
        {
            const STalentPacketItem& talent = msg.talents[i];
            WriteU16(out, offset, static_cast<uint16_t>(talent.id));
            out[offset++] = talent.rarity;
            out[offset++] = talent.rank;
        }
        return offset;
    }
    case Type::Inventory: {
        uint16_t count = static_cast<uint16_t>(std::min<size_t>(msg.inventory.size(), UINT16_MAX));
        WriteU16(out, offset, count);
        for (uint16_t i = 0; i < count; ++i)
        {
            const SInventoryItem& item = msg.inventory[i];
            out[offset++] = item.petal_type;
            out[offset++] = item.rarity;
            WriteU32(out, offset, std::min(item.count, max_inventory_item_count));
        }
        if (msg.inventory_scope.size() > 255 || msg.inventory_actor_scope.size() > 255) return 0;
        WriteU64(out, offset, msg.inventory_revision); WriteU64(out, offset, msg.inventory_last_request);
        out[offset++] = static_cast<uint8_t>(msg.inventory_scope.size()); out[offset++] = static_cast<uint8_t>(msg.inventory_actor_scope.size());
        std::copy(msg.inventory_scope.begin(), msg.inventory_scope.end(), out + offset); offset += msg.inventory_scope.size();
        std::copy(msg.inventory_actor_scope.begin(), msg.inventory_actor_scope.end(), out + offset); offset += msg.inventory_actor_scope.size();
        return offset;
    }
    case Type::Chat: {
        out[offset++] = static_cast<uint8_t>(msg.chat.flag);
        WriteU32(out, offset, msg.chat.player_id);
        WriteU64(out, offset, msg.chat.session_generation);
        WriteU32(out, offset, msg.chat.time);
        uint8_t name_len = static_cast<uint8_t>(std::min<size_t>(msg.chat.player_name.size(), UINT8_MAX));
        uint8_t message_len =
            static_cast<uint8_t>(std::min<size_t>(msg.chat.message.size(), max_chat_message_size));
        out[offset++] = name_len;
        out[offset++] = message_len;
        std::copy_n(msg.chat.player_name.data(), name_len, out + offset);
        offset += name_len;
        std::copy_n(msg.chat.message.data(), message_len, out + offset);
        offset += message_len;
        return offset;
    }
    case Type::PartyState:
        if (!IsValidPartyState(msg.party)) return 0;
        WriteU32(out, offset, msg.party.leader_id); WriteU64(out, offset, msg.party.leader_generation);
        out[offset++] = static_cast<uint8_t>(msg.party.members.size());
        for (const auto& member : msg.party.members)
        {
            WriteU32(out, offset, member.player_id); WriteU64(out, offset, member.session_generation);
            out[offset++] = (member.connected ? 1 : 0) | (member.has_entity ? 2 : 0);
            WriteU32(out, offset, member.world_id); WriteU64(out, offset, member.world_generation);
            WriteU32(out, offset, member.entity_id); WriteU64(out, offset, member.entity_generation);
            out[offset++] = static_cast<uint8_t>(member.name.size());
            std::copy(member.name.begin(), member.name.end(), out + offset); offset += member.name.size();
        }
        return offset;
    case Type::EconomyResult:
        if (msg.inventory_scope.size() > 255) return 0;
        out[offset++] = static_cast<uint8_t>(msg.economy_operation); out[offset++] = static_cast<uint8_t>(msg.economy_outcome);
        out[offset++] = msg.economy_recorded ? 1 : 0;
        WriteU64(out, offset, msg.economy_request_id); WriteU64(out, offset, msg.inventory_revision);
        out[offset++] = static_cast<uint8_t>(msg.inventory_scope.size());
        std::copy(msg.inventory_scope.begin(), msg.inventory_scope.end(), out + offset); offset += msg.inventory_scope.size();
        out[offset++] = msg.craft_success.value_or(false) ? 1 : 0;
        out[offset++] = msg.craft_petal_type;
        out[offset++] = msg.craft_rarity;
        WriteU32(out, offset, msg.craft_consumed);
        {
            uint16_t count = static_cast<uint16_t>(std::min<size_t>(msg.craft_items.size(), UINT16_MAX));
            WriteU16(out, offset, count);
            for (uint16_t i = 0; i < count; ++i)
            {
                const SInventoryItem& item = msg.craft_items[i];
                out[offset++] = item.petal_type;
                out[offset++] = item.rarity;
                WriteU32(out, offset, std::min(item.count, max_inventory_item_count));
            }
        }
        return offset;
    case Type::Environment:
        WriteU64(out, offset, msg.environment_anchor_tick.value_or(0));
        WriteU16(out, offset, msg.time_of_day.value_or(0));
        WriteF32(out, offset, msg.day_duration_seconds.value_or(1.f));
        WriteF32(out, offset, msg.fixed_dt_seconds.value_or(0.05f));
        for (size_t i = 0; i < server_environment_weather_count; ++i)
            out[offset++] = msg.weather_intensity[i];
        out[offset++] = msg.wind_direction;
        out[offset++] = msg.wind_speed;
        return offset;
    case Type::CodexFull: {
        uint16_t count = static_cast<uint16_t>(std::min<size_t>(msg.codex_entries.size(), UINT16_MAX));
        WriteU16(out, offset, count);
        for (uint16_t i = 0; i < count; ++i)
        {
            const SCodexEntry& entry = msg.codex_entries[i];
            out[offset++] = entry.mob_type;
            out[offset++] = entry.rarity;
            WriteU32(out, offset, entry.count);
        }
        return offset;
    }
    case Type::CodexDelta: {
        uint8_t count = static_cast<uint8_t>(std::min<size_t>(msg.codex_delta_entries.size(), UINT8_MAX));
        out[offset++] = count;
        for (uint8_t i = 0; i < count; ++i)
        {
            const SCodexEntry& entry = msg.codex_delta_entries[i];
            out[offset++] = entry.mob_type;
            out[offset++] = entry.rarity;
            WriteU32(out, offset, entry.count);
        }
        return offset;
    }
    case Type::CodexLoot: {
        uint16_t count = static_cast<uint16_t>(std::min<size_t>(msg.codex_loot_entries.size(), UINT16_MAX));
        WriteU16(out, offset, count);
        for (uint16_t i = 0; i < count; ++i)
        {
            const SCodexLootEntry& entry = msg.codex_loot_entries[i];
            out[offset++] = entry.mob_type;
            out[offset++] = entry.mob_rarity;
            out[offset++] = entry.petal_type;
            out[offset++] = entry.drop_rarity;
            WriteU16(out, offset, entry.drop_rate);
        }
        return offset;
    }
    case Type::LightningChain: {
        uint8_t count = static_cast<uint8_t>(std::min<size_t>(msg.lightning_points.size(), UINT8_MAX));
        out[offset++] = count;
        for (uint8_t i = 0; i < count; ++i)
        {
            WriteI32(out, offset, PackCoord(msg.lightning_points[i].x));
            WriteI32(out, offset, PackCoord(msg.lightning_points[i].y));
        }
        out[offset++] = msg.lightning_style;
        return offset;
    }
    case Type::CombatFeedback: {
        const size_t count = std::min(msg.combat_hits.size(), combat_hit_limit);
        out[offset++] = static_cast<uint8_t>(count);
        for (size_t i = 0; i < count; ++i)
        {
            const auto& hit = msg.combat_hits[i];
            WriteU32(out, offset, hit.target_id);
            WriteU64(out, offset, hit.target_generation);
            WriteI32(out, offset, PackCoord(hit.pos.x));
            WriteI32(out, offset, PackCoord(hit.pos.y));
            WriteU16(out, offset, PackRadius(hit.radius));
            WriteF32(out, offset, hit.amount);
            out[offset++] = hit.kind;
            out[offset++] = hit.source_type;
            out[offset++] = hit.source_rarity;
        }
        return offset;
    }
    case Type::TerrainDelta:
        out[offset++] = msg.terrain_layer;
        WriteU16(out, offset, msg.terrain_row);
        WriteU16(out, offset, msg.terrain_col);
        WriteU32(out, offset, msg.terrain_gid);
        return offset;
    case Type::TerrainWallRemove:
        WriteI32(out, offset, PackCoord(msg.wall_remove_min.x));
        WriteI32(out, offset, PackCoord(msg.wall_remove_min.y));
        WriteI32(out, offset, PackCoord(msg.wall_remove_max.x));
        WriteI32(out, offset, PackCoord(msg.wall_remove_max.y));
        return offset;
    case Type::DetachmentField: {
        if (!msg.world_generation || msg.field_plane > 1 || !msg.field_cell_size ||
            msg.field_chunks.size() > detachment_field_chunk_limit ||
            !ValidDetachmentFieldChunks(msg.field_chunks) ||
            (!msg.field_baseline && !msg.field_sequence) ||
            (msg.field_chunks.empty() && !(msg.field_batch_begin && msg.field_batch_end))) return 0;
        WriteU32(out, offset, msg.world_id); WriteU64(out, offset, msg.world_generation);
        out[offset++] = msg.field_plane; WriteU32(out, offset, msg.field_sequence);
        WriteU16(out, offset, msg.field_cell_size); out[offset++] = msg.field_background;
        out[offset++] = (msg.field_baseline ? 1 : 0) | (msg.field_batch_begin ? 2 : 0) |
                        (msg.field_batch_end ? 4 : 0) | 8;
        WriteU16(out, offset, static_cast<std::uint16_t>(msg.field_chunks.size()));
        for (const auto& chunk : msg.field_chunks)
        {
            WriteU16(out, offset, static_cast<std::uint16_t>(chunk.x));
            WriteU16(out, offset, static_cast<std::uint16_t>(chunk.y));
            for (const auto value : chunk.values)
                WriteU16(out, offset, static_cast<std::uint16_t>(value));
        }
        return offset;
    }
    default:
        return 0;
    }
}

size_t ServerMessage::GetPackedSize(const ServerMessage& msg)
{
    switch (msg.type)
    {
    case Type::Welcome:
        return 32 + std::min<size_t>(msg.map_name.size(), UINT8_MAX);
    case Type::Snapshot: {
        size_t size = server_snapshot_header_size;
        size_t count = std::min<size_t>(msg.entities.size(), UINT16_MAX);
        florrbt::Vector2f snapshot_origin = { 0.f, 0.f };
        bool has_snapshot_origin = false;
        net_entity_id owner_id = msg.owner_entity_id.value_or(0);
        for (size_t i = 0; i < count; ++i)
        {
            size +=
                ServerEntitySnap::GetPackedSize(msg.entities[i], snapshot_origin, owner_id, has_snapshot_origin);
            if (!has_snapshot_origin)
            {
                snapshot_origin = msg.entities[i].pos;
                has_snapshot_origin = true;
            }
        }
        size += std::min<size_t>(msg.removed_entity_ids.size(), UINT16_MAX) * sizeof(net_entity_id);
        size += server_environment_weather_count + server_environment_wind_size;
        return size;
    }
    case Type::DebugTicket:
        return 1 + dev_debug::ticket_size;
    case Type::SkillResult:
        return 4;
    case Type::AuthResult:
        if ((!msg.auth_recovery_device_id.empty() && msg.auth_recovery_device_id.size() != auth_recovery_device_size) ||
            (!msg.auth_recovery_token.empty() && msg.auth_recovery_token.size() != auth_recovery_token_size)) return 0;
        return 15 + std::min<size_t>(msg.auth_message.size(), UINT8_MAX) + msg.auth_recovery_device_id.size() + msg.auth_recovery_token.size();
    case Type::OwnerState:
        return 10 +
               (std::min<size_t>(msg.owner_slots.size(), UINT8_MAX) +
                std::min<size_t>(msg.secondary_slots.size(), UINT8_MAX)) *
                   owner_slot_packet_size +
               std::min<size_t>(msg.talents.size(), UINT8_MAX) * talent_packet_item_size;
    case Type::Inventory:
        return msg.inventory_scope.size() > 255 || msg.inventory_actor_scope.size() > 255 ? 0 :
            21 + msg.inventory_scope.size() + msg.inventory_actor_scope.size() + std::min<size_t>(msg.inventory.size(), UINT16_MAX) * inventory_item_packet_size;
    case Type::Chat:
        return 20 + std::min<size_t>(msg.chat.player_name.size(), UINT8_MAX) +
               std::min<size_t>(msg.chat.message.size(), max_chat_message_size);
    case Type::ClientFeatures:
    case Type::AccountLinks:
    case Type::MobInfo:
    case Type::RoomConfigSchema:
    case Type::RoomConfigState:
    case Type::RoomConfigResult:
        return msg.service_payload.empty() || msg.service_payload.size() > max_service_payload_size ? 0 : 3 + msg.service_payload.size();
    case Type::PartyState: {
        if (!IsValidPartyState(msg.party)) return 0;
        size_t size = 14;
        for (const auto& member : msg.party.members) size += 38 + member.name.size();
        return size;
    }
    case Type::EconomyResult:
        return msg.inventory_scope.size() > 255 ? 0 : 30 + msg.inventory_scope.size() +
            std::min<size_t>(msg.craft_items.size(), UINT16_MAX) * inventory_item_packet_size;
    case Type::Environment:
        return 25;
    case Type::CombatFeedback:
        return 2 + std::min(msg.combat_hits.size(), combat_hit_limit) * combat_hit_size;
    case Type::CodexFull:
        return 3 + std::min<size_t>(msg.codex_entries.size(), UINT16_MAX) * 6;
    case Type::CodexDelta:
        return 2 + std::min<size_t>(msg.codex_delta_entries.size(), UINT8_MAX) * 6;
    case Type::CodexLoot:
        return 3 + std::min<size_t>(msg.codex_loot_entries.size(), UINT16_MAX) * 6;
    case Type::LightningChain:
        return 3 + std::min<size_t>(msg.lightning_points.size(), UINT8_MAX) * 8;
    case Type::TerrainDelta:
        return 10;
    case Type::TerrainWallRemove:
        return 17;
    case Type::DetachmentField:
        if (!msg.world_generation || msg.field_plane > 1 || !msg.field_cell_size ||
            msg.field_chunks.size() > detachment_field_chunk_limit ||
            !ValidDetachmentFieldChunks(msg.field_chunks) ||
            (!msg.field_baseline && !msg.field_sequence) ||
            (msg.field_chunks.empty() && !(msg.field_batch_begin && msg.field_batch_end))) return 0;
        return 24 + msg.field_chunks.size() * 516;
    default:
        return 0;
    }
}
