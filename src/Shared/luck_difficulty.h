#pragma once
#include <cmath>

inline float CloverDifficultyBonus(float luck)
{
    if (!std::isfinite(luck) || luck <= 0.f) return 0.f;
    return static_cast<float>(2.5 * std::log1p(.8 * static_cast<double>(luck)) / std::log(9.0));
}
