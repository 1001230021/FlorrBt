#pragma once
#include "math_types.h"
#include <cstdint>

struct SCombatFeedbackHit
{
    std::uint32_t target_id = 0;
    florrbt::Vector2f pos{};
    float radius = 0.f;
    float amount = 0.f;
    std::uint8_t kind = 0; // 基础伤害类型：普通、中毒、闪电、真实。
    std::uint8_t source_type = 0;
    std::uint8_t source_rarity = 0;
    std::uint64_t target_generation = 0;
    // Server-side visibility metadata. Combat feedback packets remain unchanged.
    std::uint8_t world_plane = 0;
};
