#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

enum class EEntityAnimation : std::uint8_t
{
    Idle, Windup, Attack, Recover, Burrow, Emerge, Teleport, Summon, Guard, DeathLock, Drain
};

struct SEntityPresentation
{
    EEntityAnimation action = EEntityAnimation::Idle;
    std::uint8_t variant = 0;
    std::uint16_t sequence = 0;
    float elapsed = 0.f;
    float duration = 0.f;
    float aim_angle = 0.f;
    bool operator==(const SEntityPresentation&) const = default;
    bool HasState() const { return action != EEntityAnimation::Idle || sequence != 0; }
    bool IsValid() const
    {
        return action <= EEntityAnimation::Drain && std::isfinite(elapsed) && std::isfinite(duration) &&
               std::isfinite(aim_angle) && elapsed >= 0.f && elapsed <= 65.535f &&
               duration >= 0.f && duration <= 65.535f;
    }
    void Begin(EEntityAnimation next, float seconds, float aim, std::uint8_t detail = 0)
    {
        if (next > EEntityAnimation::Drain || !std::isfinite(seconds) || seconds < 0.f || !std::isfinite(aim)) return;
        ++sequence;
        if (sequence == 0) ++sequence;
        action = next; variant = detail; elapsed = 0.f;
        duration = std::min(seconds, 65.535f);
        aim_angle = std::remainder(aim, 6.2831853071795864769f);
    }
    void Advance(float dt)
    {
        if (action == EEntityAnimation::Idle || !std::isfinite(dt) || dt <= 0.f) return;
        elapsed = std::min(65.535f, elapsed + dt);
        if (duration > 0.f && elapsed >= duration) Begin(EEntityAnimation::Idle, 0.f, aim_angle);
    }
};
