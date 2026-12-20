#pragma once

#include "../../../Shared/rarity.h"
#include <algorithm>
#include <cmath>

class CEntity;

namespace information_chain
{
inline constexpr float jump_range = 384.f;
inline constexpr double transfer_fraction = 0.5;
inline constexpr double terrain_conversion = 0.5;
inline constexpr double overload_multiplier = 8.0;

// The chain carries signed detachment units. A higher-rarity receiver halves
// the attempted transfer once per rarity level, matching Phantom Fang.
inline double TransferAmount(double budget, double target_detachment, int rarity_gap)
{
    if (!std::isfinite(budget) || !std::isfinite(target_detachment) || budget == 0.0) return 0.0;
    const double capacity = budget > 0.0 ? 1.0 - std::clamp(target_detachment, 0.0, 1.0)
                                        : std::clamp(target_detachment, 0.0, 1.0);
    const double attempted = std::ldexp(std::abs(budget) * transfer_fraction, -std::max(0, rarity_gap));
    return std::copysign(std::min(capacity, attempted), budget);
}
}

// Settles the entire signed budget synchronously. Positive budgets overload
// towards 1, negative budgets draw receivers towards 0. Any remaining budget
// continues through the ground and is absorbed by the world's sparse field.
void EmitInformationChain(CEntity& origin, double signed_budget, ERarity source_rarity);
void EmitInformationBurst(CEntity& origin, double signed_budget, ERarity source_rarity);
