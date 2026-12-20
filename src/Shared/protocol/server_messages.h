#pragma once

#include "snapshot_types.h"
#include "../combat_feedback.h"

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
        DetachmentField = 0x26,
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
    std::uint8_t lightning_style = 0; // 0 白色，1 魔法蓝，2 信息过载紫，3 信息逆过载青。

    // 两次快照间按目标和伤害类型汇总实际扣血，客户端不得用取整后的血量比例推算。
    using SCombatHit = SCombatFeedbackHit;
    static constexpr size_t combat_hit_size = 29;
    static constexpr size_t combat_hit_limit = 64;
    std::vector<SCombatHit> combat_hits;

    // Sparse field chunks store 16x16 signed relative samples at 1/32767.
    // Absolute concentration is clamp(background / 255 + sample / 32767, 0, 1).
    // Signed chunk coordinates allow fields around negative world positions.
    struct SDetachmentFieldChunk
    {
        std::int16_t x = 0, y = 0;
        std::array<std::int16_t, 256> values{};
    };
    std::uint32_t field_sequence = 0;
    std::uint16_t field_cell_size = 64;
    std::uint8_t field_plane = 0, field_background = 0;
    bool field_baseline = false, field_batch_begin = false, field_batch_end = false;
    std::vector<SDetachmentFieldChunk> field_chunks;
    static constexpr std::size_t detachment_field_chunk_limit = 64;

    static bool ValidDetachmentFieldChunks(const std::vector<SDetachmentFieldChunk>& chunks);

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

    static ServerMessage parse(const uint8_t* data, size_t len);

    static size_t pack(const ServerMessage& msg, uint8_t* out);

    static size_t GetPackedSize(const ServerMessage& msg);
};
