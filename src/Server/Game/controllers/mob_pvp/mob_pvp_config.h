#pragma once
#include "../../../../Shared/math_types.h"
#include "../../../../Shared/mob_type.h"
#include "../../../../Shared/rarity.h"
#include <string>
#include <vector>

// mob_pvp 的生成表：一个简单结构体的 vector，既用于开局生成，也携带额外初始化信息。
// player 为空表示由默认 AI 控制器接管；有值时按账号名动态解析房间内玩家。
struct SMobPvpEntry
{
    std::string player;
    int team = 0; // 0 = 混战；1..15 = 队伍
    EMobType mob = EMobType::Beetle;
    ERarity rarity = ERarity::Common; // 实际品质；生成时统一标记 Expensive
    float x = 0.f;
    float y = 0.f;
};

inline constexpr int kMobPvpMaxEntries = 32;
inline constexpr int kMobPvpMaxMobs = 64;
inline constexpr int kMobPvpMaxTeam = 15;
inline constexpr std::size_t kMobPvpMaxEntryJson = 8192;

// 解析/序列化使用固定字段名，服务端与客户端都以规范形式往返。
bool ParseMobPvpEntries(const std::string& json, std::vector<SMobPvpEntry>& out, std::string& error);
std::string SerializeMobPvpEntries(const std::vector<SMobPvpEntry>& entries);
// 单条校验：品质、队伍、坐标与生物类型是否可生成。
bool ValidateMobPvpEntries(const std::vector<SMobPvpEntry>& entries, std::string& error);

// 可生成生物按名称排序，schema 选项与随机填充共用同一份清单。
std::vector<EMobType> SpawnableMobTypes();
bool FindSpawnableMobType(std::string_view name, EMobType& out);
bool ParseRarityName(std::string_view name, ERarity& out);
