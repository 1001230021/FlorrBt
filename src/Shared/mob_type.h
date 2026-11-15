#pragma once
#include "mod_mob_type.h"
#include <array>
#include <cstdint>
#include <string_view>

// 这里只定义基础生物；玩法专属类型在 mod_mob_type.h 中声明并通过 RegisterModMob 注册。
enum class EMobType : int
{
    None = 0,
    Beetle,
    Gambler,
    NormalLadybug,
    MechaFlower,
    NormalFlower,
    PlayerFlower,
    SoldierAnt,
    SoldierFireAnt,
    SoldierTermite,
    SummonedBeetle,
    SummonedSoldierAnt,
    BandageBeetle,
    Bee,
    Hornet,
    BumbleBee,
    Rock,
    BabyAnt,
    WorkerAnt,
    QueenAnt,
    AntHole,
    Spider,
    Sandstorm,
    Dummy,
    Dandelion,
    AntEgg,
    FireAntEgg,
    TermiteEgg,
    QueenAntEgg,
    QueenFireAntEgg,
    BabyFireAnt,
    WorkerFireAnt,
    FireQueenAnt,
    BabyTermite,
    WorkerTermite,
    TermiteOvermind,
    LeafPiece,
    LeafcutterSoldier,
    Titan,
    Firefly,
    Bubble,
    Crab,
    Jellyfish,
    MagicFirefly,
    FireflyLarva,
    Cactus = 45,
    Centipede = 46,
    EvilCentipede = 47,
    DesertCentipede = 48,
    Square = 49,
    DarkLadybug = 50,
    YellowLadybug = 51,
    Scorpion = 52,
    FireAntBurrow = 53,
    Shell = 54,
    Starfish = 55,
    Digger = 56,
    Sponge = 57,
    Leech = 58,
    Fly = 59,
    Leafbug = 60,
    Mantis = 61,
    TermiteMound = 62,
    Bush = 63,
    Roach = 70,
    Moth = 71,
    HelBeetle = 72,
    Wasp = 73,
    HelSpider = 74,
    HelCentipede = 75,
    HelWasp = 76,
    NazarBeetle = 77,
    MechaWasp = 78,
    MechaSpider = 79,
    GoldenLeafbug = 81,
    MechaCrab = 82,
    PharaohBeetle = 83,
    Tomb = 84,
    Silverfish = 85,
    Garbage = 86,
    DiverAnt = 87,
    Ghost = 88,
    SummonedMummy = 89,
    SummonedSandstorm = 90,

};

using MobType = EMobType;

// 玩法专属 ID 映射到基础类型之外的共享编号空间。
constexpr EMobType ToMobType(EModMobType type) { return static_cast<EMobType>(type); }

inline constexpr std::array<std::string_view, 91> mob_type_names = {
    "None", "Beetle", "Gambler", "NormalLadybug", "MechaFlower", "NormalFlower", "PlayerFlower", "SoldierAnt",
    "SoldierFireAnt", "SoldierTermite", "SummonedBeetle", "SummonedSoldierAnt", "BandageBeetle", "Bee", "Hornet", "BumbleBee",
    "Rock", "BabyAnt", "WorkerAnt", "QueenAnt", "AntHole", "Spider", "Sandstorm", "Dummy",
    "Dandelion", "AntEgg", "FireAntEgg", "TermiteEgg", "QueenAntEgg", "QueenFireAntEgg", "BabyFireAnt", "WorkerFireAnt",
    "FireQueenAnt", "BabyTermite", "WorkerTermite", "TermiteOvermind", "LeafPiece", "LeafcutterSoldier", "Titan", "Firefly",
    "Bubble", "Crab", "Jellyfish", "MagicFirefly", "FireflyLarva", "Cactus", "Centipede", "EvilCentipede",
    "DesertCentipede", "Square", "DarkLadybug", "YellowLadybug", "Scorpion", "FireAntBurrow", "Shell", "Starfish",
    "Digger", "Sponge", "Leech", "Fly", "Leafbug", "Mantis", "TermiteMound", "Bush",
    "None", "None", "None", "None", "None", "None", "Roach", "Moth",
    "HelBeetle", "Wasp", "HelSpider", "HelCentipede", "HelWasp", "NazarBeetle", "MechaWasp", "MechaSpider",
    "None", "GoldenLeafbug", "MechaCrab", "PharaohBeetle", "Tomb", "Silverfish", "Garbage", "DiverAnt",
    "Ghost", "SummonedMummy", "SummonedSandstorm",
};

static_assert(static_cast<size_t>(EMobType::SummonedSandstorm) + 1 == mob_type_names.size(),
              "mob type names must stay aligned with EMobType");
static_assert(mob_type_names.size() <= 91,
              "native mob ids grew into the reserved network entity range");

inline std::string_view GetMobTypeName(EMobType type)
{
    size_t index = static_cast<size_t>(type);
    if (index < mob_type_names.size() && (index == 0 || mob_type_names[index] != "None")) return mob_type_names[index];
    const std::string_view mod_name = GetModMobTypeName(static_cast<int>(index));
    return mod_name.empty() ? "UnknownMob" : mod_name;
}

inline std::string_view GetMobTypeName(uint8_t type) { return GetMobTypeName(static_cast<EMobType>(type)); }

// 随机生成分级：与 EMobType 同层维护，供玩法（如 mob_pvp）决定哪些类型可被配置生成。
// 内部体节、召唤物、玩法专属实体与调试实体不允许进入生成池。
enum class EMobSpawnClass : std::uint8_t
{
    Spawnable = 0,
    NoVisual,  // 默认花朵：没有独立贴图
    Internal,  // 复合体节、召唤物、玩法内部实体与调试实体
};

constexpr EMobSpawnClass GetMobSpawnClass(EMobType type)
{
    switch (type)
    {
    case EMobType::None:
    case EMobType::SummonedBeetle:
    case EMobType::SummonedSoldierAnt:
    case EMobType::SummonedMummy:
    case EMobType::SummonedSandstorm:
    case EMobType::LeafPiece:
    case EMobType::Dummy:
    case EMobType::Garbage:
    case EMobType::Tomb:
        return EMobSpawnClass::Internal;
    case EMobType::NormalFlower:
    case EMobType::PlayerFlower:
        return EMobSpawnClass::NoVisual;
    default:
        break;
    }
    // 玩法专属 ID（EOU 单元、*_body 体节）没有独立生成语义。
    if (IsModMobTypeId(static_cast<int>(type))) return EMobSpawnClass::Internal;
    return EMobSpawnClass::Spawnable;
}

constexpr bool IsMobTypeSpawnable(EMobType type)
{
    return GetMobSpawnClass(type) == EMobSpawnClass::Spawnable;
}

// 持久化、控制台和调试入口共用此校验，覆盖基础类型与玩法专属类型。
inline bool IsKnownMobTypeId(int value)
{
    if (value <= static_cast<int>(EMobType::None) || value >= kMobIdCapacity) return false;
    if (static_cast<size_t>(value) < mob_type_names.size() && mob_type_names[static_cast<size_t>(value)] != "None") return true;
    return !GetModMobTypeName(value).empty();
}

inline bool MatchMobTypeAlias(std::string_view text, EMobType type)
{
    if (text == GetMobTypeName(type)) return true;

    switch (type)
    {
    case EMobType::NormalLadybug:
        return text == "lady" || text == "ladybug" || text == "clady" || text == "normal_ladybug";
    case EMobType::MechaFlower:
        return text == "mf" || text == "mechaflower" || text == "mecha_flower";
    case EMobType::Beetle:
        return text == "btl";
    case EMobType::BandageBeetle:
        return text == "mummy" || text == "bandagebeetle" || text == "bandage_beetle";
    case EMobType::SoldierAnt:
        return text == "sa" || text == "sat" || text == "soldierant" || text == "soldier_ant" ||
               text == "soidierant";
    case EMobType::SoldierFireAnt:
        return text == "sfa" || text == "soldierfireant";
    case EMobType::SoldierTermite:
        return text == "sta" || text == "stm" || text == "soldiertermite";
    case EMobType::SummonedSoldierAnt:
        return text == "ssat";
    case EMobType::Bee:
        return text == "bee";
    case EMobType::Hornet:
        return text == "hornet";
    case EMobType::BumbleBee:
        return text == "bumblebee" || text == "bumble_bee" || text == "bbb";
    case EMobType::Crab:
        return text == "crab";
    case EMobType::Jellyfish:
        return text == "jellyfish" || text == "jelly";
    case EMobType::MagicFirefly:
        return text == "magicfirefly" || text == "magic_firefly" || text == "mfirefly";
    case EMobType::FireflyLarva:
        return text == "fireflylarva" || text == "firefly_larva" || text == "fflarva";
    case EMobType::Rock:
        return text == "rock";
    case EMobType::Bubble:
        return text == "bubble";
    case EMobType::BabyAnt:
        return text == "ba" || text == "babyant" || text == "baby_ant";
    case EMobType::WorkerAnt:
        return text == "wa" || text == "workerant" || text == "worker_ant";
    case EMobType::QueenAnt:
        return text == "qa" || text == "queenant" || text == "queen_ant";
    case EMobType::AntHole:
        return text == "ah" || text == "anthole" || text == "ant_hole";
    case EMobType::Spider:
        return text == "spider" || text == "spi";
    case EMobType::Sandstorm:
        return text == "sandstorm" || text == "ss";
    case EMobType::Dummy:
        return text == "dummy" || text == "training_dummy" || text == "trainingdummy";
    case EMobType::Dandelion:
        return text == "dande" || text == "dandelion";
    case EMobType::AntEgg:
        return text == "egg" || text == "antegg" || text == "ant_egg";
    case EMobType::FireAntEgg:
        return text == "fgg" || text == "fireantegg" || text == "fire_ant_egg";
    case EMobType::TermiteEgg:
        return text == "tgg" || text == "termiteegg" || text == "termite_egg";
    case EMobType::QueenAntEgg:
        return text == "qaegg" || text == "queenantegg" || text == "queen_ant_egg";
    case EMobType::QueenFireAntEgg:
        return text == "fqaegg" || text == "queenfireantegg" || text == "queen_fire_ant_egg";
    case EMobType::BabyFireAnt:
        return text == "bfa" || text == "babyfireant" || text == "baby_fire_ant";
    case EMobType::WorkerFireAnt:
        return text == "wfa" || text == "workerfireant" || text == "worker_fire_ant";
    case EMobType::FireQueenAnt:
        return text == "fqa" || text == "firequeenant" || text == "fire_queen_ant";
    case EMobType::BabyTermite:
        return text == "bta" || text == "babytermite" || text == "baby_termite";
    case EMobType::WorkerTermite:
        return text == "wta" || text == "workertermite" || text == "worker_termite";
    case EMobType::TermiteOvermind:
        return text == "ovm" || text == "overmind" || text == "termiteovermind" || text == "termite_overmind";
    case EMobType::LeafPiece:
        return text == "lp" || text == "leafpiece" || text == "leaf_piece";
    case EMobType::LeafcutterSoldier:
        return text == "lcs" || text == "leafcuttersoldier" || text == "leafcutter_soldier";
    case EMobType::Titan:
        return text == "titan";
    default:
        return false;
    }
}
