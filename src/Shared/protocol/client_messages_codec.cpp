#include "client_messages.h"

ClientOperate ClientOperate::parse(const uint8_t* data, size_t len)
{
    ClientOperate op{};
    if (!data || len < 1) return op;

    uint8_t first = data[0];
    if (first == client_skill_packet_type)
    {
        if (len < client_skill_packet_size)
        {
            op.type = Type::Unknown;
            return op;
        }
        op.type = Type::Skill;
        op.skill_index = data[1];
        return op;
    }
    uint8_t type_code = first & client_type_mask;
    op.type = static_cast<Type>(type_code);

    switch (op.type)
    {
    case Type::Input:
        if (len < 3)
        {
            op.type = Type::Unknown;
            break;
        }
        op.move_x = static_cast<int8_t>(data[1]);
        op.move_y = static_cast<int8_t>(data[2]);
        break;
    case Type::Equip:
        if (len < 3)
        {
            op.type = Type::Unknown;
            break;
        }
        op.petal_type = data[1];
        op.slot_index = (data[2] >> 4) & 0x0F;
        op.rarity = data[2] & 0x0F;
        break;
    case Type::Unequip:
        op.slot_index = (first >> 2) & 0x0F;
        break;
    case Type::Chores:
        op.is_attacking = ((first >> chore_attack_bit) & bit_mask) != 0;
        op.is_defending = ((first >> chore_defend_bit) & bit_mask) != 0;
        op.agree = ((first >> chore_agree_bit) & bit_mask) != 0;
        op.disconnect = ((first >> chore_disconnect_bit) & bit_mask) != 0;
        op.is_digging = ((first >> chore_digging_bit) & bit_mask) != 0;
        break;
    case Type::Skill:
        op.type = Type::Unknown;
        break;
    default:
        op.type = Type::Unknown;
        break;
    }
    return op;
}

size_t ClientOperate::pack(const ClientOperate& op, uint8_t* out)
{
    if (!out) return 0;

    switch (op.type)
    {
    case Type::Input:
        out[0] = 0x00;
        out[1] = static_cast<uint8_t>(op.move_x.value_or(0));
        out[2] = static_cast<uint8_t>(op.move_y.value_or(0));
        return 3;
    case Type::Equip:
        out[0] = 0x01;
        out[1] = op.petal_type.value_or(0);
        out[2] = ((op.slot_index.value_or(0) & 0x0F) << 4) | (op.rarity.value_or(0) & 0x0F);
        return 3;
    case Type::Unequip:
        out[0] = 0x02 | ((op.slot_index.value_or(0) & 0x0F) << 2);
        return 1;
    case Type::Chores:
        out[0] = static_cast<uint8_t>(Type::Chores);
        if (op.is_attacking.value_or(false)) out[0] |= (bit_mask << chore_attack_bit);
        if (op.is_defending.value_or(false)) out[0] |= (bit_mask << chore_defend_bit);
        if (op.agree.value_or(false)) out[0] |= (bit_mask << chore_agree_bit);
        if (op.disconnect.value_or(false)) out[0] |= (bit_mask << chore_disconnect_bit);
        if (op.is_digging.value_or(false)) out[0] |= (bit_mask << chore_digging_bit);
        return 1;
    case Type::Skill:
        out[0] = client_skill_packet_type;
        out[1] = op.skill_index.value_or(0);
        return client_skill_packet_size;
    default:
        return 0;
    }
}

size_t ClientSkillRequest::GetPacketSize(const uint8_t* data, size_t len)
{
    if (!data || len < client_skill_packet_size || !IsPacketStart(data[0])) return 0;
    return client_skill_packet_size;
}

ClientSkillRequest ClientSkillRequest::parse(const uint8_t* data, size_t len, bool* ok)
{
    ClientSkillRequest request;
    if (ok) *ok = false;
    if (!data || len < client_skill_packet_size || !IsPacketStart(data[0])) return request;
    request.skill_index = data[1];
    if (ok) *ok = true;
    return request;
}

size_t ClientVersionPacket::GetPacketSize(const uint8_t* data, size_t len)
{
    if (!data || len < client_version_packet_size) return 0;
    if (!IsPacketStart(data[0])) return 0;
    return client_version_packet_size;
}

ClientVersionPacket ClientVersionPacket::parse(const uint8_t* data, size_t len, bool* ok)
{
    ClientVersionPacket packet;
    if (ok) *ok = false;
    if (!data || len < client_version_packet_size) return packet;
    if (!IsPacketStart(data[0])) return packet;
    packet.major = data[1];
    packet.minor = data[2];
    packet.patch = data[3];
    if (ok) *ok = true;
    return packet;
}

ClientMobInfoRequest ClientMobInfoRequest::parse(const uint8_t* data, size_t len, bool* ok)
{
    if (ok) *ok = false;
    ClientMobInfoRequest request;
    if (!data || len != client_mob_info_packet_size || data[0] != client_mob_info_packet_type) return request;
    request.request_id = std::uint32_t(data[1]) | (std::uint32_t(data[2]) << 8) |
        (std::uint32_t(data[3]) << 16) | (std::uint32_t(data[4]) << 24);
    request.mob_type = std::uint16_t(data[5]) | (std::uint16_t(data[6]) << 8);
    request.rarity = data[7];
    if (ok) *ok = true;
    return request;
}

size_t ClientAuthRequest::GetPacketSize(const uint8_t* data, size_t len)
{
    if (!data || len < client_auth_header_size) return 0;
    if (!IsPacketStart(data[0])) return 0;
    return client_auth_header_size + static_cast<size_t>(data[2]) + static_cast<size_t>(data[3]) +
           static_cast<size_t>(data[4]) + static_cast<size_t>(data[5]) + static_cast<size_t>(data[6]) + static_cast<size_t>(data[7]);
}

ClientAuthRequest ClientAuthRequest::parse(const uint8_t* data, size_t len, bool* ok)
{
    ClientAuthRequest request;
    if (ok) *ok = false;
    if (!data || len < client_auth_header_size) return request;
    if (!IsPacketStart(data[0])) return request;

    size_t offset = 0;
    offset++;
    const uint8_t mode = data[offset++];
    if (mode > static_cast<uint8_t>(Mode::SelectGarden)) return request;
    request.mode = static_cast<Mode>(mode);
    uint8_t name_len = data[offset++];
    uint8_t password_len = data[offset++];
    uint8_t email_len = data[offset++];
    uint8_t code_len = data[offset++];
    uint8_t device_len = data[offset++];
    uint8_t token_len = data[offset++];
    if (name_len == 0 || name_len > max_auth_name_size) return request;
    if (password_len > max_auth_password_size) return request;
    if (email_len > max_auth_email_size || code_len > max_auth_code_size) return request;
    if ((device_len && device_len != auth_recovery_device_size) || (token_len && token_len != auth_recovery_token_size)) return request;
    if (offset + name_len + password_len + email_len + code_len + device_len + token_len != len) return request;

    request.name.assign(reinterpret_cast<const char*>(data + offset),
                        reinterpret_cast<const char*>(data + offset + name_len));
    offset += name_len;
    request.password.assign(reinterpret_cast<const char*>(data + offset),
                            reinterpret_cast<const char*>(data + offset + password_len));
    offset += password_len;
    request.email.assign(reinterpret_cast<const char*>(data + offset),
                         reinterpret_cast<const char*>(data + offset + email_len));
    offset += email_len;
    auto& request_code = IsRegistration(request.mode) ? request.invitation_code : request.code;
    request_code.assign(reinterpret_cast<const char*>(data + offset),
                        reinterpret_cast<const char*>(data + offset + code_len));
    if (IsRegistration(request.mode) && !IsValidInvitationCode(request.invitation_code)) return request;
    offset += code_len;
    request.recovery_device_id.assign(reinterpret_cast<const char*>(data + offset), device_len);
    offset += device_len;
    request.recovery_token.assign(reinterpret_cast<const char*>(data + offset), token_len);
    if (ok) *ok = true;
    return request;
}

size_t ClientAuthRequest::pack(const ClientAuthRequest& request, uint8_t* out)
{
    if (!out) return 0;

    size_t name_len = std::min(request.name.size(), max_auth_name_size);
    size_t password_len = std::min(request.password.size(), max_auth_password_size);
    size_t email_len = std::min(request.email.size(), max_auth_email_size);
    const auto& wire_code = IsRegistration(request.mode) ? request.invitation_code : request.code;
    if (IsRegistration(request.mode) && !IsValidInvitationCode(wire_code)) return 0;
    size_t code_len = std::min(wire_code.size(), max_auth_code_size);
    const auto device_len = request.recovery_device_id.size(), token_len = request.recovery_token.size();
    if ((device_len && device_len != auth_recovery_device_size) || (token_len && token_len != auth_recovery_token_size)) return 0;
    if (name_len == 0) return 0;

    size_t offset = 0;
    out[offset++] = client_auth_packet_type;
    out[offset++] = static_cast<uint8_t>(request.mode);
    out[offset++] = static_cast<uint8_t>(name_len);
    out[offset++] = static_cast<uint8_t>(password_len);
    out[offset++] = static_cast<uint8_t>(email_len);
    out[offset++] = static_cast<uint8_t>(code_len);
    out[offset++] = static_cast<uint8_t>(device_len);
    out[offset++] = static_cast<uint8_t>(token_len);
    std::copy_n(request.name.data(), name_len, out + offset);
    offset += name_len;
    std::copy_n(request.password.data(), password_len, out + offset);
    offset += password_len;
    std::copy_n(request.email.data(), email_len, out + offset);
    offset += email_len;
    std::copy_n(wire_code.data(), code_len, out + offset);
    offset += code_len;
    std::copy_n(request.recovery_device_id.data(), device_len, out + offset); offset += device_len;
    std::copy_n(request.recovery_token.data(), token_len, out + offset); offset += token_len;
    return offset;
}

size_t ClientAuthRequest::GetPackedSize(const ClientAuthRequest& request)
{
    if ((!request.recovery_device_id.empty() && request.recovery_device_id.size() != auth_recovery_device_size) ||
        (!request.recovery_token.empty() && request.recovery_token.size() != auth_recovery_token_size)) return 0;
    size_t name_len = std::min(request.name.size(), max_auth_name_size);
    if (name_len == 0) return 0;
    const auto& wire_code = IsRegistration(request.mode) ? request.invitation_code : request.code;
    if (IsRegistration(request.mode) && !IsValidInvitationCode(wire_code)) return 0;
    return client_auth_header_size + name_len + std::min(request.password.size(), max_auth_password_size) +
           std::min(request.email.size(), max_auth_email_size) +
           std::min(wire_code.size(), max_auth_code_size) + request.recovery_device_id.size() + request.recovery_token.size();
}

size_t ClientChatRequest::GetPacketSize(const uint8_t* data, size_t len)
{
    if (!data || len < client_chat_header_size) return 0;
    if (!IsPacketStart(data[0])) return 0;
    return client_chat_header_size + data[2];
}

ClientChatRequest ClientChatRequest::parse(const uint8_t* data, size_t len, bool* ok)
{
    ClientChatRequest request;
    if (ok) *ok = false;
    if (!data || len < client_chat_header_size) return request;
    if (!IsPacketStart(data[0])) return request;

    uint8_t flag = data[1];
    if (flag > static_cast<uint8_t>(EChatFlag::Squad)) return request;
    request.flag = static_cast<EChatFlag>(flag);

    uint8_t message_len = data[2];
    if (message_len == 0 || message_len > max_chat_message_size) return request;
    if (client_chat_header_size + message_len > len) return request;

    request.message.assign(reinterpret_cast<const char*>(data + client_chat_header_size),
                           reinterpret_cast<const char*>(data + client_chat_header_size + message_len));
    if (ok) *ok = true;
    return request;
}

size_t ClientChatRequest::pack(const ClientChatRequest& request, uint8_t* out)
{
    if (!out) return 0;
    size_t message_len = std::min(request.message.size(), max_chat_message_size);
    if (message_len == 0) return 0;

    out[0] = client_chat_packet_type;
    out[1] = static_cast<uint8_t>(request.flag);
    out[2] = static_cast<uint8_t>(message_len);
    std::copy_n(request.message.data(), message_len, out + client_chat_header_size);
    return client_chat_header_size + message_len;
}

size_t ClientChatRequest::GetPackedSize(const ClientChatRequest& request)
{
    size_t message_len = std::min(request.message.size(), max_chat_message_size);
    return message_len == 0 ? 0 : client_chat_header_size + message_len;
}

size_t ClientEconomyRequest::GetPacketSize(const uint8_t* data, size_t length)
{
    if (!data || length < header_size || !IsPacketStart(data[0])) return 0;
    const size_t start = header_size + data[2] + data[3];
    if (data[1] == static_cast<uint8_t>(EEconomyOperation::Craft) || data[1] == static_cast<uint8_t>(EEconomyOperation::Forge))
        return start + 6;
    if (data[1] != static_cast<uint8_t>(EEconomyOperation::Loadout)) return start;
    if (length < start + 2) return 0;
    return start + 2 + (size_t(data[start]) + data[start + 1]) * 2;
}

ClientEconomyRequest ClientEconomyRequest::parse(const uint8_t* data, size_t length, bool* ok)
{
    if (ok) *ok = false;
    ClientEconomyRequest result;
    if (!data || length < header_size || GetPacketSize(data, length) != length || !data[2]) return result;
    if (data[1] < 1 || data[1] > 3) return result;
    result.operation = static_cast<EEconomyOperation>(data[1]);
    size_t offset = 4;
    result.context.request_id = ReadCounter(data, offset);
    result.context.expected_revision = ReadCounter(data, offset);
    if (!result.context.request_id || offset + data[2] + data[3] > length) return result;
    result.context.inventory_scope.assign(reinterpret_cast<const char*>(data + offset), data[2]); offset += data[2];
    result.context.actor_scope.assign(reinterpret_cast<const char*>(data + offset), data[3]); offset += data[3];
    if (result.operation == EEconomyOperation::Loadout)
    {
        const auto primary_count = data[offset++], secondary_count = data[offset++];
        if (primary_count > max_slots || secondary_count > max_slots) return result;
        for (auto [items, size] : {std::pair{&result.primary, primary_count}, std::pair{&result.secondary, secondary_count}})
            for (size_t i = 0; i < size; ++i)
            {
                const auto type = data[offset++], rarity = data[offset++];
                if ((!type) != (!rarity)) return result;
                items->push_back({type, rarity, type ? 1u : 0u});
            }
    }
    else
    {
        result.petal_type = data[offset++]; result.rarity = data[offset++];
        for (unsigned i = 0; i < 4; ++i) result.count |= uint32_t(data[offset++]) << (8 * i);
    }
    if (ok) *ok = offset == length;
    return result;
}

size_t ClientEconomyRequest::GetPackedSize(const ClientEconomyRequest& request)
{
    if (!request.context.request_id || request.context.inventory_scope.empty() || request.context.inventory_scope.size() > 255 ||
        request.context.actor_scope.size() > 255 || static_cast<unsigned>(request.operation) < 1 || static_cast<unsigned>(request.operation) > 3)
        return 0;
    if (request.operation == EEconomyOperation::Loadout && (request.primary.size() > max_slots || request.secondary.size() > max_slots)) return 0;
    return header_size + request.context.inventory_scope.size() + request.context.actor_scope.size() +
        (request.operation == EEconomyOperation::Loadout ? 2 + 2 * (request.primary.size() + request.secondary.size()) : 6);
}

size_t ClientEconomyRequest::pack(const ClientEconomyRequest& request, uint8_t* out)
{
    if (!out || !GetPackedSize(request)) return 0;
    size_t offset = 0;
    out[offset++] = client_economy_packet_type; out[offset++] = static_cast<uint8_t>(request.operation);
    out[offset++] = static_cast<uint8_t>(request.context.inventory_scope.size());
    out[offset++] = static_cast<uint8_t>(request.context.actor_scope.size());
    WriteCounter(out, offset, request.context.request_id); WriteCounter(out, offset, request.context.expected_revision);
    for (const auto* scope : {&request.context.inventory_scope, &request.context.actor_scope})
    { std::copy(scope->begin(), scope->end(), out + offset); offset += scope->size(); }
    if (request.operation == EEconomyOperation::Loadout)
    {
        out[offset++] = static_cast<uint8_t>(request.primary.size()); out[offset++] = static_cast<uint8_t>(request.secondary.size());
        for (const auto* items : {&request.primary, &request.secondary})
            for (const auto& item : *items) { out[offset++] = item.petal_type; out[offset++] = item.rarity; }
    }
    else
    {
        out[offset++] = request.petal_type; out[offset++] = request.rarity;
        for (unsigned i = 0; i < 4; ++i) out[offset++] = static_cast<uint8_t>(request.count >> (8 * i));
    }
    return offset;
}

size_t ClientTalentRequest::GetPacketSize(const uint8_t* data, size_t len)
{
    if (!data || len < client_talent_header_size) return 0;
    if (!IsPacketStart(data[0])) return 0;
    uint8_t count = data[2];
    if (count == 0 || count > max_client_talent_items) return 0;
    return client_talent_header_size + static_cast<size_t>(count) * talent_packet_item_size;
}

ClientTalentRequest ClientTalentRequest::parse(const uint8_t* data, size_t len, bool* ok)
{
    ClientTalentRequest request;
    if (ok) *ok = false;
    if (!data || len < client_talent_header_size) return request;
    if (!IsPacketStart(data[0])) return request;

    size_t offset = 1;
    uint8_t action = data[offset++];
    if (action != static_cast<uint8_t>(ClientTalentAction::Add) &&
        action != static_cast<uint8_t>(ClientTalentAction::Remove))
        return request;
    request.action = static_cast<ClientTalentAction>(action);

    uint8_t count = data[offset++];
    if (count == 0 || count > max_client_talent_items) return request;
    if (offset + static_cast<size_t>(count) * talent_packet_item_size > len) return request;

    request.talents.reserve(count);
    for (uint8_t i = 0; i < count; ++i)
    {
        STalentPacketItem talent;
        uint16_t id = static_cast<uint16_t>(data[offset]) | (static_cast<uint16_t>(data[offset + 1]) << 8);
        offset += 2;
        talent.id = static_cast<ETalentId>(id);
        talent.rarity = data[offset++];
        talent.rank = data[offset++];
        request.talents.push_back(talent);
    }

    if (ok) *ok = true;
    return request;
}

size_t ClientTalentRequest::pack(const ClientTalentRequest& request, uint8_t* out)
{
    if (!out || request.talents.empty()) return 0;
    const size_t count = std::min(request.talents.size(), max_client_talent_items);

    size_t offset = 0;
    out[offset++] = client_talent_packet_type;
    out[offset++] = static_cast<uint8_t>(request.action);
    out[offset++] = static_cast<uint8_t>(count);
    for (size_t i = 0; i < count; ++i)
    {
        const STalentPacketItem& talent = request.talents[i];
        uint16_t id = static_cast<uint16_t>(talent.id);
        out[offset++] = static_cast<uint8_t>(id & 0xff);
        out[offset++] = static_cast<uint8_t>((id >> 8) & 0xff);
        out[offset++] = talent.rarity;
        out[offset++] = talent.rank;
    }
    return offset;
}

size_t ClientTalentRequest::GetPackedSize(const ClientTalentRequest& request)
{
    if (request.talents.empty()) return 0;
    return client_talent_header_size +
           std::min(request.talents.size(), max_client_talent_items) * talent_packet_item_size;
}

size_t ClientSnapshotAck::GetPacketSize(const uint8_t* data, size_t len)
{
    if (!data || len < client_snapshot_ack_packet_size) return 0;
    if (!IsPacketStart(data[0])) return 0;
    return client_snapshot_ack_packet_size;
}

ClientSnapshotAck ClientSnapshotAck::parse(const uint8_t* data, size_t len, bool* ok)
{
    ClientSnapshotAck ack;
    if (ok) *ok = false;
    if (!data || len < client_snapshot_ack_packet_size || !IsPacketStart(data[0])) return ack;

    size_t offset = 1;
    ack.snapshot_id = static_cast<uint32_t>(data[offset]) |
                      (static_cast<uint32_t>(data[offset + 1]) << 8) |
                      (static_cast<uint32_t>(data[offset + 2]) << 16) |
                      (static_cast<uint32_t>(data[offset + 3]) << 24);
    if (ok) *ok = true;
    return ack;
}

size_t ClientSnapshotAck::pack(const ClientSnapshotAck& ack, uint8_t* out)
{
    if (!out) return 0;
    out[0] = client_snapshot_ack_packet_type;
    out[1] = static_cast<uint8_t>(ack.snapshot_id & 0xff);
    out[2] = static_cast<uint8_t>((ack.snapshot_id >> 8) & 0xff);
    out[3] = static_cast<uint8_t>((ack.snapshot_id >> 16) & 0xff);
    out[4] = static_cast<uint8_t>((ack.snapshot_id >> 24) & 0xff);
    return client_snapshot_ack_packet_size;
}

size_t ClientInputFrame::GetPacketSize(const uint8_t* data, size_t len)
{
    if (!data || len < client_input_frame_packet_size || !IsPacketStart(data[0])) return 0;
    return client_input_frame_packet_size;
}

ClientInputFrame ClientInputFrame::parse(const uint8_t* data, size_t len, bool* ok)
{
    ClientInputFrame frame;
    if (ok) *ok = false;
    if (!data || len < client_input_frame_packet_size || !IsPacketStart(data[0])) return frame;

    size_t offset = 1;
    frame.sequence = static_cast<uint32_t>(data[offset]) |
                     (static_cast<uint32_t>(data[offset + 1]) << 8) |
                     (static_cast<uint32_t>(data[offset + 2]) << 16) |
                     (static_cast<uint32_t>(data[offset + 3]) << 24);
    offset += 4;
    for (uint8_t byte = 0; byte < 8; ++byte)
        frame.target_server_tick |= static_cast<uint64_t>(data[offset++]) << (byte * 8);
    frame.move_x = static_cast<int8_t>(data[offset++]);
    frame.move_y = static_cast<int8_t>(data[offset++]);
    const uint8_t flags = data[offset];
    frame.is_attacking = ((flags >> attacking_bit) & bit_mask) != 0;
    frame.is_defending = ((flags >> defending_bit) & bit_mask) != 0;
    frame.is_digging = ((flags >> digging_bit) & bit_mask) != 0;
    if (ok) *ok = true;
    return frame;
}

size_t ClientInputFrame::pack(const ClientInputFrame& frame, uint8_t* out)
{
    if (!out) return 0;
    size_t offset = 0;
    out[offset++] = client_input_frame_packet_type;
    for (uint8_t byte = 0; byte < 4; ++byte)
        out[offset++] = static_cast<uint8_t>((frame.sequence >> (byte * 8)) & 0xff);
    for (uint8_t byte = 0; byte < 8; ++byte)
        out[offset++] = static_cast<uint8_t>((frame.target_server_tick >> (byte * 8)) & 0xff);
    out[offset++] = static_cast<uint8_t>(frame.move_x);
    out[offset++] = static_cast<uint8_t>(frame.move_y);
    uint8_t flags = 0;
    if (frame.is_attacking) flags |= bit_mask << attacking_bit;
    if (frame.is_defending) flags |= bit_mask << defending_bit;
    if (frame.is_digging) flags |= bit_mask << digging_bit;
    out[offset++] = flags;
    return offset;
}
