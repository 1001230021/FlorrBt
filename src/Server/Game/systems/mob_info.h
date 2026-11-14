#pragma once
#include "../entities/mob.h"
#include "../../../Shared/mob_spawn_size.h"
#include <optional>

struct SMobInfo
{
    SMobStats stats;
    float minimum_radius_scale = 1.f;
    float maximum_radius_scale = 1.f;
    float maximum_health_scale = 1.f;
    int segment_count = 0;
};

// 只读取原型，不创建实体或触发生物初始化、副实体生成及随机数消耗。
inline std::optional<SMobInfo> BuildMobInfo(EMobType type, ERarity rarity)
{
    if (!IsKnownRarity(rarity)) return std::nullopt;
    const auto* prototype = FindMobPrototype(type);
    if (!prototype) return std::nullopt;
    SMobInfo info{prototype->BuildStats(rarity)};
    info.segment_count = prototype->ResolveSegmentCount(rarity);
    const auto size = MobSpawnSize(type);
    info.minimum_radius_scale = size.minimum;
    info.maximum_radius_scale = size.maximum;
    info.maximum_health_scale = size.scales_health ? size.maximum : 1.f;
    return info;
}
