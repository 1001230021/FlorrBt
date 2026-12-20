#pragma once
#include "../chat_flag.h"
#include "../party.h"
#include "../entity_type.h"
#include "../entity_presentation.h"
#include "../dev_debug_protocol.h"
#include "../inventory.h"
#include "../economy.h"
#include "../math_types.h"
#include "../state_type.h"
#include "../talent_type.h"
#include "../version.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <unordered_set>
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
constexpr size_t max_auth_invitation_code_size = 6;
constexpr size_t auth_recovery_device_size = 32;
constexpr size_t auth_recovery_token_size = 64;
constexpr size_t max_chat_message_size = 180;
constexpr size_t packet_length_prefix_size = 2;
// 字段布局以各消息的 pack/parse 为准，协议变更须同步客户端与往返测试。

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

    static ClientOperate parse(const uint8_t* data, size_t len);

    static size_t pack(const ClientOperate& op, uint8_t* out);
};

struct ClientSkillRequest
{
    uint8_t skill_index = 0;

    static bool IsPacketStart(uint8_t value) { return value == client_skill_packet_type; }

    static size_t GetPacketSize(const uint8_t* data, size_t len);

    static ClientSkillRequest parse(const uint8_t* data, size_t len, bool* ok = nullptr);
};

struct ClientVersionPacket
{
    uint8_t major = 0;
    uint8_t minor = 0;
    uint8_t patch = 0;

    static bool IsPacketStart(uint8_t value) { return value == client_version_packet_type; }

    static size_t GetPacketSize(const uint8_t* data, size_t len);

    static ClientVersionPacket parse(const uint8_t* data, size_t len, bool* ok = nullptr);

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

    static ClientMobInfoRequest parse(const uint8_t* data, size_t len, bool* ok = nullptr);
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
        SelectGarden = 9,
    };

    Mode mode = Mode::Login;
    std::string name;
    std::string password;
    std::string email;
    std::string code;
    // Registration uses the existing code wire slot; email binding keeps code separate.
    std::string invitation_code;
    std::string recovery_device_id;
    std::string recovery_token;

    static bool IsPacketStart(uint8_t value) { return value == client_auth_packet_type; }

    static bool IsRegistration(Mode mode) { return mode == Mode::Register || mode == Mode::AccountRegister; }

    static bool IsValidInvitationCode(const std::string& code)
    {
        return code.empty() || (code.size() == max_auth_invitation_code_size &&
            std::all_of(code.begin(), code.end(), [](unsigned char value) {
                return (value >= '0' && value <= '9') || (value >= 'A' && value <= 'Z') ||
                    (value >= 'a' && value <= 'z');
            }));
    }

    static size_t GetPacketSize(const uint8_t* data, size_t len);

    static ClientAuthRequest parse(const uint8_t* data, size_t len, bool* ok = nullptr);

    static size_t pack(const ClientAuthRequest& request, uint8_t* out);

    static size_t GetPackedSize(const ClientAuthRequest& request);
};

struct ClientChatRequest
{
    EChatFlag flag = EChatFlag::Global;
    std::string message;

    static bool IsPacketStart(uint8_t value) { return value == client_chat_packet_type; }

    static size_t GetPacketSize(const uint8_t* data, size_t len);

    static ClientChatRequest parse(const uint8_t* data, size_t len, bool* ok = nullptr);

    static size_t pack(const ClientChatRequest& request, uint8_t* out);

    static size_t GetPackedSize(const ClientChatRequest& request);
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
    static size_t GetPacketSize(const uint8_t* data, size_t length);
    static ClientEconomyRequest parse(const uint8_t* data, size_t length, bool* ok = nullptr);
    static size_t GetPackedSize(const ClientEconomyRequest& request);
    static size_t pack(const ClientEconomyRequest& request, uint8_t* out);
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

    static size_t GetPacketSize(const uint8_t* data, size_t len);

    static ClientTalentRequest parse(const uint8_t* data, size_t len, bool* ok = nullptr);

    static size_t pack(const ClientTalentRequest& request, uint8_t* out);

    static size_t GetPackedSize(const ClientTalentRequest& request);
};

struct ClientSnapshotAck
{
    uint32_t snapshot_id = std::numeric_limits<uint32_t>::max();

    static bool IsPacketStart(uint8_t value) { return value == client_snapshot_ack_packet_type; }

    static size_t GetPacketSize(const uint8_t* data, size_t len);

    static ClientSnapshotAck parse(const uint8_t* data, size_t len, bool* ok = nullptr);

    static size_t pack(const ClientSnapshotAck& ack, uint8_t* out);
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

    static size_t GetPacketSize(const uint8_t* data, size_t len);

    static ClientInputFrame parse(const uint8_t* data, size_t len, bool* ok = nullptr);

    static size_t pack(const ClientInputFrame& frame, uint8_t* out);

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
