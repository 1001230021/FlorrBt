#pragma once
#include "party.h"
#include "entity_type.h"
#include "entity_presentation.h"
#include "dev_debug_protocol.h"
#include "inventory.h"
#include "economy.h"
#include "math_types.h"
#include "state_type.h"
#include "talent_type.h"
#include "version.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

constexpr uint8_t bit_mask = 0x01;
constexpr uint8_t client_type_mask = 0x03;
constexpr uint8_t chore_agree_bit = 4;
constexpr uint8_t chore_attack_bit = 2;
constexpr uint8_t chore_defend_bit = 3;
constexpr uint8_t chore_disconnect_bit = 5;
constexpr uint8_t chore_digging_bit = 6;
constexpr uint8_t client_auth_packet_type = 0xf0;
constexpr uint8_t client_chat_packet_type = 0xf1;
constexpr uint8_t client_talent_packet_type = 0xf4;
constexpr uint8_t client_state_request_packet_type = 0xf5;
constexpr uint8_t client_mob_info_packet_type = 0xf6;
constexpr size_t client_mob_info_packet_size = 8;
constexpr uint8_t client_snapshot_ack_packet_type = 0xf7;
constexpr uint8_t client_input_frame_packet_type = 0xf8;
// 旧操作头的两位类型已用完，单次技能请求使用独立消息。
constexpr uint8_t client_skill_packet_type = 0xf9;
// 连接后必须先发送版本握手，拒绝不兼容客户端。
constexpr uint8_t client_version_packet_type = 0xfb;
constexpr uint8_t client_economy_packet_type = 0xfa;
constexpr uint8_t client_account_link_packet_type = 0xfc;
constexpr size_t max_service_payload_size = 16384;
constexpr size_t client_version_packet_size = 4;
constexpr size_t client_compact_packet_size = 1;
constexpr size_t client_extended_packet_size = 3;
constexpr size_t client_auth_header_size = 8;
constexpr size_t client_chat_header_size = 3;
constexpr size_t client_snapshot_ack_packet_size = 5;
constexpr size_t client_input_frame_packet_size = 16;
constexpr size_t client_skill_packet_size = 2;
constexpr size_t client_talent_header_size = 3;
constexpr size_t talent_packet_item_size = 4;
constexpr size_t max_client_talent_items = 64;
constexpr size_t inventory_item_packet_size = 6;
constexpr size_t owner_slot_packet_size = 2;
constexpr size_t legacy_entity_state_packet_size = 2;
constexpr size_t entity_state_packet_size = 3;
constexpr size_t entity_hallucination_parameter_count = 6;
// 致幻参数在服务端限制为 ±8；1/1024 精度的 int16 定点数可覆盖该范围。
constexpr float net_hallucination_param_scale = 1024.f;
constexpr size_t entity_hallucination_packet_size = entity_hallucination_parameter_count * 2;
constexpr size_t max_auth_name_size = 32;
constexpr size_t max_auth_password_size = 64;
constexpr size_t max_auth_email_size = 254;
constexpr size_t max_auth_code_size = 32;
constexpr size_t auth_recovery_device_size = 32;
constexpr size_t auth_recovery_token_size = 64;
constexpr size_t max_chat_message_size = 180;
constexpr size_t packet_length_prefix_size = 2;
// 字段布局以各消息的 pack/parse 为准，协议变更须同步客户端与往返测试。

enum class EChatFlag : uint8_t
{
    Global = 0,
    Local = 1,
    Server = 2,
    Whisper = 3,
    Squad = 4,
};

enum class ClientMsgType : uint8_t
{
    PlayerInput = 0,
    EquipPetal,
    UnequipPetal,
    Chores,
};

struct ClientOperate
{
    enum class Type : uint8_t
    {
        Input = 0x00,
        Equip = 0x01,
        Unequip = 0x02,
        Chores = 0x03,
        Skill = 0x04,
        Unknown = 0xff,
    } type = Type::Unknown;

    std::optional<int8_t> move_x;
    std::optional<int8_t> move_y;

    std::optional<uint8_t> petal_type;
    std::optional<uint8_t> slot_index;
    std::optional<uint8_t> rarity;

    std::optional<bool> is_attacking;
    std::optional<bool> is_defending;
    std::optional<bool> agree;
    std::optional<bool> disconnect;
    std::optional<bool> is_digging;
    std::optional<uint8_t> skill_index;

    static ClientOperate parse(const uint8_t* data, size_t len)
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

    static size_t pack(const ClientOperate& op, uint8_t* out)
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
};

struct ClientSkillRequest
{
    uint8_t skill_index = 0;

    static bool IsPacketStart(uint8_t value) { return value == client_skill_packet_type; }

    static size_t GetPacketSize(const uint8_t* data, size_t len)
    {
        if (!data || len < client_skill_packet_size || !IsPacketStart(data[0])) return 0;
        return client_skill_packet_size;
    }

    static ClientSkillRequest parse(const uint8_t* data, size_t len, bool* ok = nullptr)
    {
        ClientSkillRequest request;
        if (ok) *ok = false;
        if (!data || len < client_skill_packet_size || !IsPacketStart(data[0])) return request;
        request.skill_index = data[1];
        if (ok) *ok = true;
        return request;
    }
};

struct ClientVersionPacket
{
    uint8_t major = 0;
    uint8_t minor = 0;
    uint8_t patch = 0;

    static bool IsPacketStart(uint8_t value) { return value == client_version_packet_type; }

    static size_t GetPacketSize(const uint8_t* data, size_t len)
    {
        if (!data || len < client_version_packet_size) return 0;
        if (!IsPacketStart(data[0])) return 0;
        return client_version_packet_size;
    }

    static ClientVersionPacket parse(const uint8_t* data, size_t len, bool* ok = nullptr)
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

    bool MatchesServer() const
    {
        return major == florrbt::version_major && minor == florrbt::version_minor && patch == florrbt::version_patch;
    }
};

struct ClientMobInfoRequest
{
    std::uint32_t request_id = 0;
    std::uint16_t mob_type = 0;
    std::uint8_t rarity = 0;

    static ClientMobInfoRequest parse(const uint8_t* data, size_t len, bool* ok = nullptr)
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
};

struct ClientAuthRequest
{
    enum class Mode : uint8_t
    {
        Login = 0,
        Register = 1,
        RequestRegistrationCode = 2,
        RequestBindingCode = 3,
        ConfirmBinding = 4,
        AccountLogin = 5,
        AccountRegister = 6,
        EnterGame = 7,
        ReturnToMenu = 8,
    };

    Mode mode = Mode::Login;
    std::string name;
    std::string password;
    std::string email;
    std::string code;
    std::string recovery_device_id;
    std::string recovery_token;

    static bool IsPacketStart(uint8_t value) { return value == client_auth_packet_type; }

    static size_t GetPacketSize(const uint8_t* data, size_t len)
    {
        if (!data || len < client_auth_header_size) return 0;
        if (!IsPacketStart(data[0])) return 0;
        return client_auth_header_size + static_cast<size_t>(data[2]) + static_cast<size_t>(data[3]) +
               static_cast<size_t>(data[4]) + static_cast<size_t>(data[5]) + static_cast<size_t>(data[6]) + static_cast<size_t>(data[7]);
    }

    static ClientAuthRequest parse(const uint8_t* data, size_t len, bool* ok = nullptr)
    {
        ClientAuthRequest request;
        if (ok) *ok = false;
        if (!data || len < client_auth_header_size) return request;
        if (!IsPacketStart(data[0])) return request;

        size_t offset = 0;
        offset++;
        const uint8_t mode = data[offset++];
        if (mode > static_cast<uint8_t>(Mode::ReturnToMenu)) return request;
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
        request.code.assign(reinterpret_cast<const char*>(data + offset),
                            reinterpret_cast<const char*>(data + offset + code_len));
        offset += code_len;
        request.recovery_device_id.assign(reinterpret_cast<const char*>(data + offset), device_len);
        offset += device_len;
        request.recovery_token.assign(reinterpret_cast<const char*>(data + offset), token_len);
        if (ok) *ok = true;
        return request;
    }

    static size_t pack(const ClientAuthRequest& request, uint8_t* out)
    {
        if (!out) return 0;

        size_t name_len = std::min(request.name.size(), max_auth_name_size);
        size_t password_len = std::min(request.password.size(), max_auth_password_size);
        size_t email_len = std::min(request.email.size(), max_auth_email_size);
        size_t code_len = std::min(request.code.size(), max_auth_code_size);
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
        std::copy_n(request.code.data(), code_len, out + offset);
        offset += code_len;
        std::copy_n(request.recovery_device_id.data(), device_len, out + offset); offset += device_len;
        std::copy_n(request.recovery_token.data(), token_len, out + offset); offset += token_len;
        return offset;
    }

    static size_t GetPackedSize(const ClientAuthRequest& request)
    {
        if ((!request.recovery_device_id.empty() && request.recovery_device_id.size() != auth_recovery_device_size) ||
            (!request.recovery_token.empty() && request.recovery_token.size() != auth_recovery_token_size)) return 0;
        size_t name_len = std::min(request.name.size(), max_auth_name_size);
        if (name_len == 0) return 0;
        return client_auth_header_size + name_len + std::min(request.password.size(), max_auth_password_size) +
               std::min(request.email.size(), max_auth_email_size) +
               std::min(request.code.size(), max_auth_code_size) + request.recovery_device_id.size() + request.recovery_token.size();
    }
};

struct ClientChatRequest
{
    EChatFlag flag = EChatFlag::Global;
    std::string message;

    static bool IsPacketStart(uint8_t value) { return value == client_chat_packet_type; }

    static size_t GetPacketSize(const uint8_t* data, size_t len)
    {
        if (!data || len < client_chat_header_size) return 0;
        if (!IsPacketStart(data[0])) return 0;
        return client_chat_header_size + data[2];
    }

    static ClientChatRequest parse(const uint8_t* data, size_t len, bool* ok = nullptr)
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

    static size_t pack(const ClientChatRequest& request, uint8_t* out)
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

    static size_t GetPackedSize(const ClientChatRequest& request)
    {
        size_t message_len = std::min(request.message.size(), max_chat_message_size);
        return message_len == 0 ? 0 : client_chat_header_size + message_len;
    }
};


struct ClientEconomyRequest
{
    static constexpr size_t header_size = 20;
    static constexpr size_t max_slots = 64;
    EEconomyOperation operation = EEconomyOperation::Craft;
    SEconomyRequestContext context;
    uint8_t petal_type = 0, rarity = 0;
    uint32_t count = 0;
    std::vector<SInventoryItem> primary, secondary;

    static bool IsPacketStart(uint8_t byte) { return byte == client_economy_packet_type; }
    static size_t GetPacketSize(const uint8_t* data, size_t length)
    {
        if (!data || length < header_size || !IsPacketStart(data[0])) return 0;
        const size_t start = header_size + data[2] + data[3];
        if (data[1] == static_cast<uint8_t>(EEconomyOperation::Craft) || data[1] == static_cast<uint8_t>(EEconomyOperation::Forge))
            return start + 6;
        if (data[1] != static_cast<uint8_t>(EEconomyOperation::Loadout)) return start;
        if (length < start + 2) return 0;
        return start + 2 + (size_t(data[start]) + data[start + 1]) * 2;
    }
    static ClientEconomyRequest parse(const uint8_t* data, size_t length, bool* ok = nullptr)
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
    static size_t GetPackedSize(const ClientEconomyRequest& request)
    {
        if (!request.context.request_id || request.context.inventory_scope.empty() || request.context.inventory_scope.size() > 255 ||
            request.context.actor_scope.size() > 255 || static_cast<unsigned>(request.operation) < 1 || static_cast<unsigned>(request.operation) > 3)
            return 0;
        if (request.operation == EEconomyOperation::Loadout && (request.primary.size() > max_slots || request.secondary.size() > max_slots)) return 0;
        return header_size + request.context.inventory_scope.size() + request.context.actor_scope.size() +
            (request.operation == EEconomyOperation::Loadout ? 2 + 2 * (request.primary.size() + request.secondary.size()) : 6);
    }
    static size_t pack(const ClientEconomyRequest& request, uint8_t* out)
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
    std::string Fingerprint() const
    {
        const auto size = GetPackedSize(*this);
        if (!size) return {};
        std::vector<uint8_t> bytes(size); pack(*this, bytes.data());
        constexpr char hex[] = "0123456789abcdef";
        std::string result; result.reserve(size * 2);
        for (auto byte : bytes) { result += hex[byte >> 4]; result += hex[byte & 15]; }
        return result;
    }
  private:
    static uint64_t ReadCounter(const uint8_t* data, size_t& offset)
    { uint64_t result = 0; for (unsigned i = 0; i < 8; ++i) result |= uint64_t(data[offset++]) << (i * 8); return result; }
    static void WriteCounter(uint8_t* out, size_t& offset, uint64_t value)
    { for (unsigned i = 0; i < 8; ++i) out[offset++] = static_cast<uint8_t>(value >> (i * 8)); }
};

enum class ClientTalentAction : uint8_t { Add = 1, Remove = 2 };
struct STalentPacketItem
{
    ETalentId id = ETalentId::None;
    uint8_t rarity = 0;
    uint8_t rank = 0;
};

struct ClientTalentRequest
{
    ClientTalentAction action = ClientTalentAction::Add;
    std::vector<STalentPacketItem> talents;

    static bool IsPacketStart(uint8_t value) { return value == client_talent_packet_type; }

    static size_t GetPacketSize(const uint8_t* data, size_t len)
    {
        if (!data || len < client_talent_header_size) return 0;
        if (!IsPacketStart(data[0])) return 0;
        uint8_t count = data[2];
        if (count == 0 || count > max_client_talent_items) return 0;
        return client_talent_header_size + static_cast<size_t>(count) * talent_packet_item_size;
    }

    static ClientTalentRequest parse(const uint8_t* data, size_t len, bool* ok = nullptr)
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

    static size_t pack(const ClientTalentRequest& request, uint8_t* out)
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

    static size_t GetPackedSize(const ClientTalentRequest& request)
    {
        if (request.talents.empty()) return 0;
        return client_talent_header_size +
               std::min(request.talents.size(), max_client_talent_items) * talent_packet_item_size;
    }
};

struct ClientSnapshotAck
{
    uint32_t snapshot_id = std::numeric_limits<uint32_t>::max();

    static bool IsPacketStart(uint8_t value) { return value == client_snapshot_ack_packet_type; }

    static size_t GetPacketSize(const uint8_t* data, size_t len)
    {
        if (!data || len < client_snapshot_ack_packet_size) return 0;
        if (!IsPacketStart(data[0])) return 0;
        return client_snapshot_ack_packet_size;
    }

    static ClientSnapshotAck parse(const uint8_t* data, size_t len, bool* ok = nullptr)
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

    static size_t pack(const ClientSnapshotAck& ack, uint8_t* out)
    {
        if (!out) return 0;
        out[0] = client_snapshot_ack_packet_type;
        out[1] = static_cast<uint8_t>(ack.snapshot_id & 0xff);
        out[2] = static_cast<uint8_t>((ack.snapshot_id >> 8) & 0xff);
        out[3] = static_cast<uint8_t>((ack.snapshot_id >> 16) & 0xff);
        out[4] = static_cast<uint8_t>((ack.snapshot_id >> 24) & 0xff);
        return client_snapshot_ack_packet_size;
    }
};

struct ClientInputFrame
{
    static constexpr uint8_t attacking_bit = 0;
    static constexpr uint8_t defending_bit = 1;
    static constexpr uint8_t digging_bit = 2;

    uint32_t sequence = 0;
    uint64_t target_server_tick = 0;
    int8_t move_x = 0;
    int8_t move_y = 0;
    bool is_attacking = false;
    bool is_defending = false;
    bool is_digging = false;

    static bool IsPacketStart(uint8_t value) { return value == client_input_frame_packet_type; }

    static size_t GetPacketSize(const uint8_t* data, size_t len)
    {
        if (!data || len < client_input_frame_packet_size || !IsPacketStart(data[0])) return 0;
        return client_input_frame_packet_size;
    }

    static ClientInputFrame parse(const uint8_t* data, size_t len, bool* ok = nullptr)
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

    static size_t pack(const ClientInputFrame& frame, uint8_t* out)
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

    ClientOperate ToOperate() const
    {
        ClientOperate op;
        op.type = ClientOperate::Type::Input;
        op.move_x = move_x;
        op.move_y = move_y;
        op.is_attacking = is_attacking;
        op.is_defending = is_defending;
        op.is_digging = is_digging;
        return op;
    }
};

// base_snapshot_id 为 UINT32_MAX 时表示全量快照；每次快照均携带天气和风向。

using net_coord = int32_t;
using net_relative_coord = int16_t;
using net_entity_id = uint32_t;

constexpr uint8_t server_entity_snap_full = 0;
constexpr uint8_t server_entity_snap_compact = 1;
constexpr uint8_t server_entity_snap_compact_states = 2;
constexpr uint8_t server_entity_snap_full_states = 3;
constexpr uint8_t server_entity_snap_full_presentation = 4;
constexpr uint8_t server_entity_snap_full_runtime = 5;
constexpr uint8_t server_entity_snap_full_segment = 6;
constexpr size_t entity_presentation_packet_size = 10;
constexpr float net_coord_scale = 64.f;
constexpr float net_relative_coord_scale = 1.f;
constexpr float net_radius_scale = 1.f;
constexpr float net_angle_scale = 1000.f;
constexpr float net_percent_scale = 255.f;
constexpr size_t server_entity_fixed_size = 32;
constexpr size_t server_entity_format_size = 1;
constexpr size_t server_entity_compact_size = 28;
constexpr uint32_t full_snapshot_base_id = std::numeric_limits<uint32_t>::max();
constexpr uint32_t uint32_sequence_half_range = 0x80000000u;

// 回绕序号按半空间比较；恰好相差半空间时无法判断先后，两个方向都不接受。
inline uint32_t Uint32SequenceDistance(uint32_t value, uint32_t previous) { return value - previous; }

inline bool IsNewerUint32Sequence(uint32_t value, uint32_t previous)
{
    const uint32_t distance = Uint32SequenceDistance(value, previous);
    return distance != 0 && distance < uint32_sequence_half_range;
}

constexpr size_t server_snapshot_header_size = 29;
// 天气按 EWeatherType 顺序编码为 u8；风向为角度/360*255，风速为限幅至 [0,20] 后的 speed/20*255。
constexpr size_t server_environment_weather_count = 4;
constexpr size_t server_environment_wind_size = 2;
// 房间提供的可见装备不能作为背包物品编辑。
constexpr uint8_t owner_state_loadout_locked = 1u << 0;
constexpr uint8_t owner_state_npc_inventory = 1u << 1;
constexpr uint8_t owner_state_temporary_inventory = 1u << 2;

inline net_coord PackCoord(float value) { return static_cast<net_coord>(std::round(value * net_coord_scale)); }

inline float UnpackCoord(net_coord value) { return static_cast<float>(value) / net_coord_scale; }

inline bool CanPackRelativeCoord(float value)
{
    float packed = std::round(value * net_relative_coord_scale);
    return packed >= static_cast<float>(std::numeric_limits<net_relative_coord>::min()) &&
           packed <= static_cast<float>(std::numeric_limits<net_relative_coord>::max());
}

inline net_relative_coord PackRelativeCoord(float value)
{
    float packed = std::round(value * net_relative_coord_scale);
    packed = std::clamp(packed, static_cast<float>(std::numeric_limits<net_relative_coord>::min()),
                        static_cast<float>(std::numeric_limits<net_relative_coord>::max()));
    return static_cast<net_relative_coord>(packed);
}

inline float UnpackRelativeCoord(net_relative_coord value)
{
    return static_cast<float>(value) / net_relative_coord_scale;
}

inline net_coord PackViewRadius(float value) { return PackCoord(value); }

inline float UnpackViewRadius(net_coord value) { return UnpackCoord(value); }

inline uint16_t PackRadius(float value)
{
    return static_cast<uint16_t>(std::clamp(std::round(std::max(0.f, value) * net_radius_scale), 0.f, 65535.f));
}

inline float UnpackRadius(uint16_t value) { return static_cast<float>(value) / net_radius_scale; }

inline uint8_t PackPercent(float value)
{
    return static_cast<uint8_t>(std::clamp(std::round(value * net_percent_scale), 0.f, net_percent_scale));
}

inline float UnpackPercent(uint8_t value) { return static_cast<float>(value) / net_percent_scale; }

inline int16_t PackAngle(float radians) { return static_cast<int16_t>(std::round(radians * net_angle_scale)); }

inline float UnpackAngle(int16_t value) { return static_cast<float>(value) / net_angle_scale; }

inline void WriteU16(uint8_t* out, size_t& offset, uint16_t value)
{
    out[offset++] = static_cast<uint8_t>(value & 0xff);
    out[offset++] = static_cast<uint8_t>((value >> 8) & 0xff);
}

inline uint16_t ReadU16(const uint8_t* data, size_t& offset)
{
    uint16_t value = static_cast<uint16_t>(data[offset]) | (static_cast<uint16_t>(data[offset + 1]) << 8);
    offset += 2;
    return value;
}

inline void WriteU32(uint8_t* out, size_t& offset, uint32_t value)
{
    out[offset++] = static_cast<uint8_t>(value & 0xff);
    out[offset++] = static_cast<uint8_t>((value >> 8) & 0xff);
    out[offset++] = static_cast<uint8_t>((value >> 16) & 0xff);
    out[offset++] = static_cast<uint8_t>((value >> 24) & 0xff);
}

inline uint32_t ReadU32(const uint8_t* data, size_t& offset)
{
    uint32_t value = static_cast<uint32_t>(data[offset]) | (static_cast<uint32_t>(data[offset + 1]) << 8) |
                     (static_cast<uint32_t>(data[offset + 2]) << 16) | (static_cast<uint32_t>(data[offset + 3]) << 24);
    offset += 4;
    return value;
}

inline void WriteU64(uint8_t* out, size_t& offset, uint64_t value)
{
    WriteU32(out, offset, static_cast<uint32_t>(value & 0xffffffffu));
    WriteU32(out, offset, static_cast<uint32_t>(value >> 32));
}

inline uint64_t ReadU64(const uint8_t* data, size_t& offset)
{
    uint64_t low = ReadU32(data, offset);
    uint64_t high = ReadU32(data, offset);
    return low | (high << 32);
}

inline void WriteI32(uint8_t* out, size_t& offset, int32_t value)
{
    out[offset++] = static_cast<uint8_t>(value & 0xff);
    out[offset++] = static_cast<uint8_t>((value >> 8) & 0xff);
    out[offset++] = static_cast<uint8_t>((value >> 16) & 0xff);
    out[offset++] = static_cast<uint8_t>((value >> 24) & 0xff);
}

inline int32_t ReadI32(const uint8_t* data, size_t& offset)
{
    uint32_t value = static_cast<uint32_t>(data[offset]) | (static_cast<uint32_t>(data[offset + 1]) << 8) |
                     (static_cast<uint32_t>(data[offset + 2]) << 16) | (static_cast<uint32_t>(data[offset + 3]) << 24);
    offset += 4;
    return static_cast<int32_t>(value);
}

inline void WriteF32(uint8_t* out, size_t& offset, float value)
{
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    WriteU32(out, offset, bits);
}

inline float ReadF32(const uint8_t* data, size_t& offset)
{
    const std::uint32_t bits = ReadU32(data, offset);
    float value = 0.f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

enum class ServerEntityFlag : uint16_t
{
    None = 0,
    Attacking = 1 << 0,
    Defending = 1 << 1,
    Dead = 1 << 2,
    Owner = 1 << 3,
    VisualVariantMask = 0x0070,
    Antennae = 1 << 7,
    Summoned = 1 << 8,
    Shortcut = 1 << 9,
    Attached = 1 << 10,
    CarryingLeafPiece = 1 << 10,
    OwnedPetal = 1 << 11,
    SkillWindupMask = 0xf000,
};

constexpr uint16_t server_entity_skill_windup_shift = 12;
constexpr uint16_t server_entity_skill_windup_mask = 0xf000;
constexpr uint16_t server_entity_visual_variant_shift = 4;
constexpr uint16_t server_entity_visual_variant_mask = 0x0070;

inline uint16_t PackServerEntityVisualVariant(uint8_t variant)
{
    return static_cast<uint16_t>((static_cast<uint16_t>(variant) & 0x07u)
                                 << server_entity_visual_variant_shift);
}

inline uint8_t GetServerEntityVisualVariant(uint16_t flags)
{
    return static_cast<uint8_t>((flags & server_entity_visual_variant_mask) >>
                                server_entity_visual_variant_shift);
}

inline uint16_t PackServerEntitySkillWindup(uint8_t skill_id)
{
    return static_cast<uint16_t>((static_cast<uint16_t>(skill_id) & 0x0f) << server_entity_skill_windup_shift);
}

inline ServerEntityFlag operator|(ServerEntityFlag lhs, ServerEntityFlag rhs)
{
    return static_cast<ServerEntityFlag>(static_cast<uint16_t>(lhs) | static_cast<uint16_t>(rhs));
}

inline bool HasFlag(ServerEntityFlag flags, ServerEntityFlag flag)
{
    return (static_cast<uint16_t>(flags) & static_cast<uint16_t>(flag)) != 0;
}

struct SOwnerPetalSlot
{
    enum class EVisualType : uint8_t
    {
        None = 0,
        Angle = 1,
        Size = 2,
        Counter = 3, // 各副本的无符号计数，如充能数或累计命中。
        CounterFloat = 4,
        Variant = 5,
    };

    uint8_t petal_type = 0;
    uint8_t rarity = 0;
    EVisualType visual_type = EVisualType::None;
    enum class ECopyState : uint8_t
    {
        Alive = 0,
        Loading = 1,
    };

    struct SCopy
    {
        ECopyState state = ECopyState::Loading;
        uint8_t progress = 0;
        uint16_t visual_value = 0;
        float visual_number = 0.f;
    };

    std::vector<SCopy> copies;
};

constexpr size_t entity_owner_slot_header_size = 4;
constexpr size_t entity_owner_slot_copy_base_size = 2;
constexpr size_t entity_owner_slot_copy_visual_size = 2;

inline bool IsKnownOwnerPetalVisualType(SOwnerPetalSlot::EVisualType type)
{
    return type == SOwnerPetalSlot::EVisualType::None || type == SOwnerPetalSlot::EVisualType::Angle ||
           type == SOwnerPetalSlot::EVisualType::Size || type == SOwnerPetalSlot::EVisualType::Counter ||
           type == SOwnerPetalSlot::EVisualType::CounterFloat || type == SOwnerPetalSlot::EVisualType::Variant;
}

inline size_t GetEntityOwnerPetalCopyPackedSize(const SOwnerPetalSlot& slot)
{
    return entity_owner_slot_copy_base_size +
           (slot.visual_type == SOwnerPetalSlot::EVisualType::None ? 0 :
            slot.visual_type == SOwnerPetalSlot::EVisualType::CounterFloat ? sizeof(float) : entity_owner_slot_copy_visual_size);
}

inline bool ParseEntityOwnerPetalSlot(const uint8_t* data, size_t len, size_t& offset, SOwnerPetalSlot& slot)
{
    if (!data || offset + entity_owner_slot_header_size > len) return false;

    slot.petal_type = data[offset++];
    slot.rarity = data[offset++];
    slot.visual_type = static_cast<SOwnerPetalSlot::EVisualType>(data[offset++]);
    if (!IsKnownOwnerPetalVisualType(slot.visual_type)) return false;
    const uint8_t copy_count = data[offset++];
    const size_t copy_size = GetEntityOwnerPetalCopyPackedSize(slot);
    if (offset + static_cast<size_t>(copy_count) * copy_size > len) return false;

    slot.copies.clear();
    slot.copies.reserve(copy_count);
    for (uint8_t i = 0; i < copy_count; ++i)
    {
        SOwnerPetalSlot::SCopy copy;
        copy.state = static_cast<SOwnerPetalSlot::ECopyState>(data[offset++]);
        copy.progress = data[offset++];
        if (slot.visual_type == SOwnerPetalSlot::EVisualType::CounterFloat)
        {
            copy.visual_number = ReadF32(data, offset);
            if (!std::isfinite(copy.visual_number) || copy.visual_number < 0.f) return false;
        }
        else if (slot.visual_type != SOwnerPetalSlot::EVisualType::None) copy.visual_value = ReadU16(data, offset);
        if (copy.state != SOwnerPetalSlot::ECopyState::Alive &&
            copy.state != SOwnerPetalSlot::ECopyState::Loading)
            return false;
        slot.copies.push_back(copy);
    }
    return true;
}

inline void PackEntityOwnerPetalSlot(const SOwnerPetalSlot& slot, uint8_t* out, size_t& offset)
{
    out[offset++] = slot.petal_type;
    out[offset++] = slot.rarity;
    out[offset++] = static_cast<uint8_t>(slot.visual_type);
    const uint8_t copy_count = static_cast<uint8_t>(std::min<size_t>(slot.copies.size(), UINT8_MAX));
    out[offset++] = copy_count;
    for (uint8_t i = 0; i < copy_count; ++i)
    {
        out[offset++] = static_cast<uint8_t>(slot.copies[i].state);
        out[offset++] = slot.copies[i].progress;
        if (slot.visual_type == SOwnerPetalSlot::EVisualType::CounterFloat)
            WriteF32(out, offset, slot.copies[i].visual_number);
        else if (slot.visual_type != SOwnerPetalSlot::EVisualType::None)
            WriteU16(out, offset, slot.copies[i].visual_value);
    }
}

inline size_t GetEntityOwnerPetalSlotPackedSize(const SOwnerPetalSlot& slot)
{
    return entity_owner_slot_header_size +
           std::min<size_t>(slot.copies.size(), UINT8_MAX) * GetEntityOwnerPetalCopyPackedSize(slot);
}

struct SEntityStateSnap
{
    EStateType type = EStateType::None;
    uint8_t rarity = 0;
    uint8_t value = 0;
};

// 结构体与差量比较共用字段表：X(成员, 类型, 初始值, 比较器)。
// 含逗号的模板类型须先定义别名，避免被宏拆成多个参数。
using SnapHallucinationArray = std::array<float, entity_hallucination_parameter_count>;
struct SEntitySegmentSnap
{
    net_entity_id root_id = 0;
    std::uint64_t root_generation = 0;
    std::uint16_t index = 0;
    bool operator==(const SEntitySegmentSnap&) const = default;
};

#define PER_SNAPSHOT_FIELD(X)                                                             \
    X(entity_id, net_entity_id, = 0, snap_eq::Scalar)                                      \
    X(generation, uint64_t, = 0, snap_eq::Scalar)                                         \
    X(entity_type, uint8_t, = 0, snap_eq::Scalar)                                          \
    X(team, uint8_t, = 0, snap_eq::Scalar)                                                 \
    X(pos, florrbt::Vector2f, = {}, snap_eq::Pos)                                               \
    X(radius, float, = 0.f, snap_eq::Radius)                                               \
    X(hp_percent, float, = 1.f, snap_eq::Percent)                                          \
    X(shield_percent, float, = 0.f, snap_eq::Percent)                                      \
    X(flags, uint16_t, = 0, snap_eq::Scalar)                                               \
    X(angle, int16_t, = 0, snap_eq::Scalar)                                                \
    X(rarity, uint8_t, = 0, snap_eq::Scalar)                                               \
    X(mana, float, = 0.f, snap_eq::Scalar)                                                 \
    X(max_mana, float, = 0.f, snap_eq::Scalar)                                             \
    X(name, std::string, , snap_eq::Name)                                                  \
    X(primary_slots, std::vector<SOwnerPetalSlot>, , snap_eq::OwnerSlots)                  \
    X(states, std::vector<SEntityStateSnap>, , snap_eq::States)                            \
    X(hallucinations, std::vector<SnapHallucinationArray>, , snap_eq::Hallucinations)         \
    X(presentation, SEntityPresentation, = {}, snap_eq::Scalar)                            \
    X(runtime_value, std::optional<float>, = {}, snap_eq::Scalar)                          \
    X(segment, std::optional<SEntitySegmentSnap>, = {}, snap_eq::Scalar)

struct ServerEntitySnap
{
#define SNAPSHOT_FIELD_MEMBER(member, type, def, cmp) type member def;
    // 仅向拥有者发送按叠加顺序排列的致幻仿射参数，用于移动预测和幻影渲染。
    PER_SNAPSHOT_FIELD(SNAPSHOT_FIELD_MEMBER)
#undef SNAPSHOT_FIELD_MEMBER

    static bool CanPackCompact(const ServerEntitySnap& snap, florrbt::Vector2f origin, net_entity_id owner_entity_id)
    {
        if (snap.entity_id == owner_entity_id) return false;
        if ((snap.flags & static_cast<uint16_t>(ServerEntityFlag::Owner)) != 0) return false;
        if (!snap.name.empty() || !snap.primary_slots.empty()) return false;
        if (!snap.hallucinations.empty()) return false;
        if (snap.presentation.HasState() || snap.runtime_value.has_value() || snap.segment) return false;
        return CanPackRelativeCoord(snap.pos.x - origin.x) && CanPackRelativeCoord(snap.pos.y - origin.y);
    }

    static bool parse(const uint8_t* data, size_t len, size_t& offset, ServerEntitySnap& snap,
                      florrbt::Vector2f origin = { 0.f, 0.f }, bool has_origin = false)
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

        uint8_t format = data[offset++];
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
            return true;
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
        return true;
    }

    static void pack(const ServerEntitySnap& snap, uint8_t* out, size_t& offset, florrbt::Vector2f origin = { 0.f, 0.f },
                     net_entity_id owner_entity_id = 0, bool has_origin = false)
    {
        if (has_origin && CanPackCompact(snap, origin, owner_entity_id))
        {
            out[offset++] = snap.states.empty() ? server_entity_snap_compact : server_entity_snap_compact_states;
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
            return;
        }

        out[offset++] = snap.segment ? server_entity_snap_full_segment : snap.runtime_value ? server_entity_snap_full_runtime :
                        snap.presentation.HasState() ? server_entity_snap_full_presentation : server_entity_snap_full_states;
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
    }

    static size_t GetPackedSize(const ServerEntitySnap& snap)
    {
        size_t size = server_entity_format_size + server_entity_fixed_size +
                      std::min<size_t>(snap.name.size(), UINT8_MAX) + 1 + 1 +
                      std::min<size_t>(snap.states.size(), UINT8_MAX) * entity_state_packet_size + 1 +
                      std::min<size_t>(snap.hallucinations.size(), UINT8_MAX) * entity_hallucination_packet_size;
        if ((snap.flags & static_cast<uint16_t>(ServerEntityFlag::Owner)) != 0) size += sizeof(float) * 2;
        if (snap.presentation.HasState() || snap.runtime_value || snap.segment) size += entity_presentation_packet_size;
        if (snap.runtime_value) size += sizeof(float);
        if (snap.segment) size += 15;
        const size_t slot_count = std::min<size_t>(snap.primary_slots.size(), UINT8_MAX);
        for (size_t i = 0; i < slot_count; ++i) size += GetEntityOwnerPetalSlotPackedSize(snap.primary_slots[i]);
        return size;
    }

    static size_t GetPackedSize(const ServerEntitySnap& snap, florrbt::Vector2f origin, net_entity_id owner_entity_id,
                                bool has_origin)
    {
        if (!has_origin || !CanPackCompact(snap, origin, owner_entity_id)) return GetPackedSize(snap);
        return server_entity_compact_size +
               (snap.states.empty()
                    ? 0
                    : 1 + std::min<size_t>(snap.states.size(), UINT8_MAX) * entity_state_packet_size);
    }
};

namespace snap_eq
{
template <typename T> inline bool Scalar(const T& a, const T& b) { return a == b; }
inline bool Pos(const florrbt::Vector2f& a, const florrbt::Vector2f& b)
{
    return PackCoord(a.x) == PackCoord(b.x) && PackCoord(a.y) == PackCoord(b.y);
}
inline bool Radius(float a, float b) { return PackRadius(a) == PackRadius(b); }
inline bool Percent(float a, float b) { return PackPercent(a) == PackPercent(b); }
inline bool Name(const std::string& a, const std::string& b) { return a == b; }

inline bool OwnerSlots(const std::vector<SOwnerPetalSlot>& a, const std::vector<SOwnerPetalSlot>& b)
{
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
    {
        const SOwnerPetalSlot& lhs = a[i];
        const SOwnerPetalSlot& rhs = b[i];
        if (lhs.petal_type != rhs.petal_type || lhs.rarity != rhs.rarity || lhs.visual_type != rhs.visual_type ||
            lhs.copies.size() != rhs.copies.size())
            return false;
        for (size_t copy = 0; copy < lhs.copies.size(); ++copy)
        {
            if (lhs.copies[copy].state != rhs.copies[copy].state ||
                lhs.copies[copy].progress != rhs.copies[copy].progress ||
                lhs.copies[copy].visual_value != rhs.copies[copy].visual_value ||
                lhs.copies[copy].visual_number != rhs.copies[copy].visual_number)
                return false;
        }
    }
    return true;
}

inline bool States(const std::vector<SEntityStateSnap>& a, const std::vector<SEntityStateSnap>& b)
{
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i].type != b[i].type || a[i].rarity != b[i].rarity || a[i].value != b[i].value) return false;
    return true;
}

inline bool Hallucinations(const std::vector<SnapHallucinationArray>& a,
                           const std::vector<SnapHallucinationArray>& b)
{
    return a == b;
}
}

#define SNAPSHOT_FIELD_COMPARE(member, type, def, cmp) if (!cmp(lhs.member, rhs.member)) return false;
inline bool SameServerEntitySnap(const ServerEntitySnap& lhs, const ServerEntitySnap& rhs)
{
    PER_SNAPSHOT_FIELD(SNAPSHOT_FIELD_COMPARE)
    return true;
}
#undef SNAPSHOT_FIELD_COMPARE
#undef PER_SNAPSHOT_FIELD

struct SChatMessage
{
    EChatFlag flag = EChatFlag::Global;
    uint32_t player_id = 0;
    uint64_t session_generation = 0;
    uint32_t time = 0;
    std::string player_name;
    std::string message;
};

enum class EAuthResultCode : uint8_t
{
    Failed = 0,
    Authenticated = 1,
    EmailBindingRequired = 2,
    VerificationCodeSending = 3,
    VerificationCodeSent = 4,
    EmailBound = 5,
    ReturnedToMenu = 6,
};

enum class ESkillRequestResult : uint8_t
{
    Success = 0,
    NoControlledMob = 1,
    NoSkills = 2,
    InvalidIndex = 3,
    Unavailable = 4,
};

enum class EEmailPolicy : uint8_t
{
    Disabled = 0,
    Optional = 1,
    Required = 2,
};

inline bool IsKnownEmailPolicy(uint8_t value)
{
    return value <= static_cast<uint8_t>(EEmailPolicy::Required);
}

inline bool IsKnownAuthResultCode(uint8_t value)
{
    return value <= static_cast<uint8_t>(EAuthResultCode::ReturnedToMenu);
}

inline bool IsKnownSkillRequestResult(uint8_t value)
{
    return value <= static_cast<uint8_t>(ESkillRequestResult::Unavailable);
}

struct ServerMessage
{
    enum class Type : uint8_t
    {
        Welcome = 0x00,
        Snapshot = 0x01,
        AuthResult = 0x02,
        OwnerState = 0x10,
        Inventory = 0x11,
        Chat = 0x12,
        Environment = 0x14,
        CodexFull = 0x15,
        CodexDelta = 0x16,
        CodexLoot = 0x17,
        LightningChain = 0x18,
        TerrainDelta = 0x19,
        TerrainWallRemove = 0x1a,
        CombatFeedback = 0x1b,
        DebugTicket = 0x1c,
        SkillResult = 0x1d,
        EconomyResult = 0x1e,
        PartyState = 0x1f,
        ClientFeatures = 0x20,
        AccountLinks = 0x21,
        MobInfo = 0x22,
        RoomConfigSchema = 0x23,
        RoomConfigState = 0x24,
        RoomConfigResult = 0x25,
        Unknown = 0xff,
    } type = Type::Unknown;

    std::optional<uint32_t> player_id;
    std::uint64_t player_session_generation = 0;
    std::uint32_t world_id = 0;
    std::uint64_t world_generation = 0;
    SPartyState party;
    std::string service_payload;
    std::optional<net_entity_id> owner_entity_id;
    std::optional<uint8_t> tick_rate;
    std::string map_name;
    std::string debug_ticket;
    std::optional<uint8_t> weather_enabled;

    std::optional<uint32_t> snapshot_id;
    std::optional<uint32_t> base_snapshot_id;
    std::optional<uint64_t> server_tick;
    std::optional<float> view_radius;
    std::vector<ServerEntitySnap> entities;
    std::vector<net_entity_id> removed_entity_ids;

    std::optional<std::uint64_t> environment_anchor_tick;
    std::optional<std::uint16_t> time_of_day;
    std::optional<float> day_duration_seconds;
    std::optional<float> fixed_dt_seconds;
    std::uint8_t weather_intensity[server_environment_weather_count] = {};
    std::uint8_t wind_direction = 0;
    std::uint8_t wind_speed = 0;

    // 图鉴登录时发送完整击杀表，后续仅增量更新；掉落表独立发送。
    struct SCodexEntry
    {
        uint8_t mob_type = 0;
        uint8_t rarity = 0;
        uint32_t count = 0;
    };
    std::vector<SCodexEntry> codex_entries;
    std::vector<SCodexEntry> codex_delta_entries;
    struct SCodexLootEntry
    {
        uint8_t mob_type = 0;
        uint8_t mob_rarity = 0;
        uint8_t petal_type = 0;
        uint8_t drop_rarity = 0;
        uint16_t drop_rate = 0; // 概率乘以 10000。
    };
    std::vector<SCodexLootEntry> codex_loot_entries;

    // 连锁闪电视效使用世界坐标节点。
    std::vector<florrbt::Vector2f> lightning_points;
    std::uint8_t lightning_style = 0; // 0 为普通白色，1 为魔法蓝色。

    // 两次快照间按目标和伤害类型汇总实际扣血，客户端不得用取整后的血量比例推算。
    struct SCombatHit
    {
        net_entity_id target_id = 0;
        florrbt::Vector2f pos{};
        float radius = 0.f;
        float amount = 0.f;
        uint8_t kind = 0; // 基础伤害类型：普通、中毒、闪电、真实。
        uint8_t source_type = 0;
        uint8_t source_rarity = 0;
        uint64_t target_generation = 0;
    };
    static constexpr size_t combat_hit_size = 29;
    static constexpr size_t combat_hit_limit = 64;
    std::vector<SCombatHit> combat_hits;

    // 地形编辑包含瓦片层索引、行列与含翻转位的原始 gid。
    std::uint8_t terrain_layer = 0;
    std::uint16_t terrain_row = 0;
    std::uint16_t terrain_col = 0;
    std::uint32_t terrain_gid = 0;

    // 以世界坐标矩形标识橡皮删除的墙体范围。
    florrbt::Vector2f wall_remove_min = { 0.f, 0.f };
    florrbt::Vector2f wall_remove_max = { 0.f, 0.f };

    std::optional<uint8_t> flags;

    std::optional<uint8_t> level;
    std::optional<uint16_t> exp_progress_bps;
    std::optional<uint8_t> petal_slots;
    std::vector<SOwnerPetalSlot> owner_slots;
    std::optional<uint8_t> secondary_slots_count;
    std::vector<SOwnerPetalSlot> secondary_slots;
    std::optional<uint16_t> talent_points;
    std::vector<STalentPacketItem> talents;
    std::optional<EAuthResultCode> auth_result_code;
    std::string auth_recovery_device_id;
    std::string auth_recovery_token;
    std::uint64_t auth_recovery_expires_at = 0;
    std::string auth_message;
    std::optional<EEmailPolicy> email_policy;
    std::optional<bool> email_bound;
    std::optional<ESkillRequestResult> skill_result;
    uint8_t skill_index = 0;
    uint8_t skill_count = 0;
    std::vector<SInventoryItem> inventory;
    std::string inventory_scope, inventory_actor_scope;
    std::uint64_t inventory_revision = 0, inventory_last_request = 0;
    std::uint64_t economy_request_id = 0;
    EEconomyOperation economy_operation = EEconomyOperation::Craft;
    EEconomyOutcome economy_outcome = EEconomyOutcome::Invalid;
    bool economy_recorded = false;
    SChatMessage chat;
    std::optional<bool> craft_success;
    uint8_t craft_petal_type = 0;
    uint8_t craft_rarity = 0;
    uint32_t craft_consumed = 0;
    std::vector<SInventoryItem> craft_items;

    static ServerMessage parse(const uint8_t* data, size_t len)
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
        default:
            msg.type = Type::Unknown;
            break;
        }
        return msg;
    }

    static size_t pack(const ServerMessage& msg, uint8_t* out)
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
        default:
            return 0;
        }
    }

    static size_t GetPackedSize(const ServerMessage& msg)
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
        default:
            return 0;
        }
    }
};
