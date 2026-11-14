#pragma once
#include <cstdint>
#include <string_view>

// 客户端通讯命令注册表。客户端指令（bind/宏）展开为这里的命令，
// 命令再用现有二进制包或控制面 JSON 包上线，字节布局不因注册表改变。
namespace command_ids
{
enum class ECommandId : std::uint16_t
{
    InputFrame = 1,
    ChatSay = 2,
    SkillUse = 3,
    TalentAllocate = 4,
    EconomyCraft = 5,
    EconomyForge = 6,
    LoadoutSet = 7,
    RoomConfigApply = 8,
};

enum class ECommandShape : std::uint8_t
{
    Instant,
    Sustained,
    Transactional,
};

enum class ECommandWire : std::uint8_t
{
    Binary,
    ControlJson,
};

struct SCommandSpec
{
    ECommandId id;
    std::string_view name;
    ECommandShape shape;
    ECommandWire wire;
    std::uint8_t packet_type;
    // 0 表示不参与核心命令集哈希（传输层或尚未上线的命令）。
    std::uint32_t since_version;
};

inline constexpr SCommandSpec kCommands[] = {
    {ECommandId::InputFrame, "input.frame", ECommandShape::Sustained, ECommandWire::Binary, 0xf8, 1},
    {ECommandId::ChatSay, "chat.say", ECommandShape::Instant, ECommandWire::Binary, 0xf1, 1},
    {ECommandId::SkillUse, "skill.use", ECommandShape::Instant, ECommandWire::Binary, 0xf9, 1},
    {ECommandId::TalentAllocate, "talent.allocate", ECommandShape::Instant, ECommandWire::Binary, 0xf4, 1},
    {ECommandId::EconomyCraft, "economy.craft", ECommandShape::Transactional, ECommandWire::Binary, 0xfa, 1},
    {ECommandId::EconomyForge, "economy.forge", ECommandShape::Transactional, ECommandWire::Binary, 0xfa, 1},
    {ECommandId::LoadoutSet, "loadout.set", ECommandShape::Transactional, ECommandWire::Binary, 0xfa, 1},
    {ECommandId::RoomConfigApply, "room_config.apply", ECommandShape::Transactional, ECommandWire::ControlJson, 0xfd, 0},
};

inline constexpr std::size_t kCommandCount = sizeof(kCommands) / sizeof(kCommands[0]);

inline const SCommandSpec* Find(std::string_view name)
{
    for (const SCommandSpec& spec : kCommands)
        if (spec.name == name) return &spec;
    return nullptr;
}

inline const SCommandSpec* Find(ECommandId id)
{
    for (const SCommandSpec& spec : kCommands)
        if (spec.id == id) return &spec;
    return nullptr;
}

// FNV-1a：用于握手时校验两端核心命令集一致。
inline std::uint32_t CoreCommandHash()
{
    std::uint32_t hash = 2166136261u;
    const auto mix = [&hash](std::uint8_t byte) {
        hash ^= byte;
        hash *= 16777619u;
    };
    for (const SCommandSpec& spec : kCommands)
    {
        if (spec.since_version == 0) continue;
        mix(static_cast<std::uint8_t>(spec.id & 0xff));
        mix(static_cast<std::uint8_t>((spec.id >> 8) & 0xff));
        mix(static_cast<std::uint8_t>(spec.shape));
        mix(spec.packet_type);
        for (const char ch : spec.name) mix(static_cast<std::uint8_t>(ch));
        mix(0);
    }
    return hash;
}
}
