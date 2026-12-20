#pragma once

#include "client_messages.h"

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
// The upper format bit adds a fixed tail to either the full or compact record.
constexpr uint8_t server_entity_snap_pallid = 0x80;
constexpr size_t entity_pallid_packet_size = 4;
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
        int16_t motion_x = 0;
        int16_t motion_y = 0;
        int16_t motion_vx = 0;
        int16_t motion_vy = 0;
        int16_t motion_ax = 0;
        int16_t motion_ay = 0;
        int16_t residual_x = 0;
        int16_t residual_y = 0;
        int16_t residual_vx = 0;
        int16_t residual_vy = 0;
        uint8_t hurt_flash_centiseconds = 0;
        uint16_t hurt_flash_sequence = 0;
    };

    std::vector<SCopy> copies;
};

constexpr size_t entity_owner_slot_header_size = 4;
constexpr size_t entity_owner_slot_copy_base_size = 25;
constexpr size_t entity_owner_slot_copy_visual_size = 2;
constexpr float net_slot_motion_position_scale = 32.f;
constexpr float net_slot_motion_velocity_scale = 2.f;
constexpr float net_slot_motion_acceleration_scale = 0.25f;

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
        copy.motion_x = static_cast<int16_t>(ReadU16(data, offset));
        copy.motion_y = static_cast<int16_t>(ReadU16(data, offset));
        copy.motion_vx = static_cast<int16_t>(ReadU16(data, offset));
        copy.motion_vy = static_cast<int16_t>(ReadU16(data, offset));
        copy.motion_ax = static_cast<int16_t>(ReadU16(data, offset));
        copy.motion_ay = static_cast<int16_t>(ReadU16(data, offset));
        copy.residual_x = static_cast<int16_t>(ReadU16(data, offset));
        copy.residual_y = static_cast<int16_t>(ReadU16(data, offset));
        copy.residual_vx = static_cast<int16_t>(ReadU16(data, offset));
        copy.residual_vy = static_cast<int16_t>(ReadU16(data, offset));
        copy.hurt_flash_centiseconds = data[offset++];
        copy.hurt_flash_sequence = ReadU16(data, offset);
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
        WriteU16(out, offset, static_cast<uint16_t>(slot.copies[i].motion_x));
        WriteU16(out, offset, static_cast<uint16_t>(slot.copies[i].motion_y));
        WriteU16(out, offset, static_cast<uint16_t>(slot.copies[i].motion_vx));
        WriteU16(out, offset, static_cast<uint16_t>(slot.copies[i].motion_vy));
        WriteU16(out, offset, static_cast<uint16_t>(slot.copies[i].motion_ax));
        WriteU16(out, offset, static_cast<uint16_t>(slot.copies[i].motion_ay));
        WriteU16(out, offset, static_cast<uint16_t>(slot.copies[i].residual_x));
        WriteU16(out, offset, static_cast<uint16_t>(slot.copies[i].residual_y));
        WriteU16(out, offset, static_cast<uint16_t>(slot.copies[i].residual_vx));
        WriteU16(out, offset, static_cast<uint16_t>(slot.copies[i].residual_vy));
        out[offset++] = slot.copies[i].hurt_flash_centiseconds;
        WriteU16(out, offset, slot.copies[i].hurt_flash_sequence);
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

struct SEntityPallidSnap
{
    std::uint8_t plane = 0;
    std::uint8_t phase = 0;
    std::uint8_t detachment = 0;
    std::uint16_t lock_deciseconds = 0;
    float deferred_delta = 0.f;
    bool operator==(const SEntityPallidSnap&) const = default;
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
    X(segment, std::optional<SEntitySegmentSnap>, = {}, snap_eq::Scalar)                  \
    X(pallid, std::optional<SEntityPallidSnap>, = {}, snap_eq::Scalar)

struct ServerEntitySnap
{
#define SNAPSHOT_FIELD_MEMBER(member, type, def, cmp) type member def;
    // 仅向拥有者发送按叠加顺序排列的致幻仿射参数，用于移动预测和幻影渲染。
    PER_SNAPSHOT_FIELD(SNAPSHOT_FIELD_MEMBER)
#undef SNAPSHOT_FIELD_MEMBER

    static bool ParsePallid(const uint8_t* data, size_t len, size_t& offset, ServerEntitySnap& snap);

    static void PackPallid(const SEntityPallidSnap& state, uint8_t* out, size_t& offset);

    static bool CanPackCompact(const ServerEntitySnap& snap, florrbt::Vector2f origin, net_entity_id owner_entity_id);

    static bool parse(const uint8_t* data, size_t len, size_t& offset, ServerEntitySnap& snap,
                      florrbt::Vector2f origin = { 0.f, 0.f }, bool has_origin = false);

    static void pack(const ServerEntitySnap& snap, uint8_t* out, size_t& offset, florrbt::Vector2f origin = { 0.f, 0.f },
                     net_entity_id owner_entity_id = 0, bool has_origin = false);

    static size_t GetPackedSize(const ServerEntitySnap& snap);

    static size_t GetPackedSize(const ServerEntitySnap& snap, florrbt::Vector2f origin, net_entity_id owner_entity_id,
                                bool has_origin);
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
                lhs.copies[copy].visual_number != rhs.copies[copy].visual_number ||
                lhs.copies[copy].motion_x != rhs.copies[copy].motion_x ||
                lhs.copies[copy].motion_y != rhs.copies[copy].motion_y ||
                lhs.copies[copy].motion_vx != rhs.copies[copy].motion_vx ||
                lhs.copies[copy].motion_vy != rhs.copies[copy].motion_vy ||
                lhs.copies[copy].motion_ax != rhs.copies[copy].motion_ax ||
                lhs.copies[copy].motion_ay != rhs.copies[copy].motion_ay ||
                lhs.copies[copy].residual_x != rhs.copies[copy].residual_x ||
                lhs.copies[copy].residual_y != rhs.copies[copy].residual_y ||
                lhs.copies[copy].residual_vx != rhs.copies[copy].residual_vx ||
                lhs.copies[copy].residual_vy != rhs.copies[copy].residual_vy ||
                lhs.copies[copy].motion_ax != rhs.copies[copy].motion_ax ||
                lhs.copies[copy].motion_ay != rhs.copies[copy].motion_ay ||
                lhs.copies[copy].hurt_flash_centiseconds != rhs.copies[copy].hurt_flash_centiseconds ||
                lhs.copies[copy].hurt_flash_sequence != rhs.copies[copy].hurt_flash_sequence)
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
