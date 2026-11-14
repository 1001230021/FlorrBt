#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace expansion_logic
{
inline float Scale(int level) { return std::pow(3.f, static_cast<float>(std::max(1, level) - 1)); }
inline float HealingScale(int level)
{
    return std::pow(3.f, std::min(5.f, float(std::max(1, level) - 1))) *
           std::pow(std::sqrt(3.f), float(std::max(0, level - 6)));
}
inline int BloodCopies(int level) { return level >= 7 ? 5 : level >= 6 ? 3 : 1; }
inline int PharaohSummonLevel(int crown_level) { return std::max(1, crown_level - 3); }
inline float BloodSelfDamage(int level, int copies) { return 5.f * Scale(level) / std::max(1, copies); }
inline float ClayMultiplier(float distance, float tile, float full_distance_tiles = 10.f)
{
    return 1.f + 19.f * std::clamp(distance / std::max(1.f, tile * full_distance_tiles), 0.f, 1.f);
}
inline float ReleaseDebt(float& remaining, float& seconds, float dt)
{
    if (!(dt > 0.f) || !std::isfinite(dt)) return 0.f;
    const float before = remaining;
    const float released = remaining * std::min(1.f, dt / std::max(seconds, .000001f));
    remaining = std::max(0.f, remaining - released);
    seconds = std::max(0.f, seconds - dt);
    return before - remaining;
}
inline std::uint64_t NextRandom(std::uint64_t& state)
{
    if (!state) state = 0x9e3779b97f4a7c15ULL;
    state ^= state >> 12; state ^= state << 25; state ^= state >> 27;
    return state * 2685821657736338717ULL;
}
inline float Roll(std::uint64_t& state)
{
    return float(NextRandom(state) >> 40) / 16777216.f;
}
inline float LuckyProbability(float base, float luck, float bonus_per_point = .01f)
{
    return std::clamp(base + std::max(0.f, luck) * std::max(0.f, bonus_per_point), 0.f, .95f);
}
inline int RollFace(std::uint64_t& state)
{
    return 1 + std::min(5, int(Roll(state) * 6.f));
}
inline int DominoVariant(int a, int b) { return (a - 1) * 6 + b - 1; }
}
