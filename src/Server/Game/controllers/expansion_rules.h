#pragma once
#include "../../../Shared/mob_skill_rules.h"
#include "../../../Shared/tools.h"
#include <algorithm>
#include <cmath>

namespace expansion_rules
{
inline constexpr float mantis_burst_interval = .15f;
inline constexpr float fire_burrow_release_interval = .2f;
inline constexpr float leech_grab_contact_radius_multiplier = .2f;
inline constexpr float leech_grab_break_radius_multiplier = 1.5f;
inline constexpr float leech_cling_follow_per_second = 4.f;
inline constexpr float leech_cling_max_follow = .225f;
inline constexpr float leech_cling_velocity_blend = .25f;
inline constexpr float leech_cling_surface_radius_scale = .4f;
inline constexpr float leech_drain_contact_fraction = .5f;
inline int GhostBasicCount(ERarity rarity)
{
    // 与 CMechaFlower 的四个基础槽位、每级增加一个及十五个上限一致。
    return std::min(15, 4 + GetLevel(rarity));
}
inline void TickNazarDefense(float dt, int& charges, float& guard, float& reload)
{
    if (!std::isfinite(dt) || dt <= 0.f) return;
    guard = std::max(0.f, guard - dt);
    if (reload > 0.f && (reload = std::max(0.f, reload - dt)) == 0.f) charges = 3;
}
inline bool StartNazarGuard(ERarity rarity, int& charges, float& guard, float& reload)
{
    const float duration = NazarBeetleGuardSeconds(rarity);
    if (duration <= 0.f || guard > 0.f || charges <= 0) return false;
    --charges; guard = duration;
    // 沿用同品质邪眼护符的冷却曲线；第三次消耗后补充整组充能，守护期间受击不重置计时。
    if (charges == 0) reload = 60.f * std::pow(.7f, static_cast<float>(GetLevel(rarity) - 1));
    return true;
}
inline float RoachSpeedFactor(float health, float maximum)
{
    if (!std::isfinite(health) || !std::isfinite(maximum) || maximum <= 0.f) return .15f;
    return .15f + .85f * std::clamp(health / maximum, 0.f, 1.f);
}
}
