#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

enum class EWorldPlane : std::uint8_t { Material, Pallid };
enum class EDetachmentPhase : std::uint8_t { Stable, Collapsing, Aggregate };
inline constexpr float ghost_detachment_value = 0.5f;
inline constexpr float detachment_endpoint_epsilon = 0.001f;

struct SDetachmentEnvironment
{
    float equilibrium = 0.f;
    float time_constant = 8.f;
};

// Calibrated to the previous clean-world (8s) and 60% environment (480s)
// response. The concentration update itself remains a single exponential.
inline float DetachmentResponseTime(float concentration)
{
    return 8.f + (480.f - 8.f) * std::clamp(concentration / 0.60f, 0.f, 1.f);
}

struct SDetachmentState
{
    float value = 0.f;
    EDetachmentPhase phase = EDetachmentPhase::Stable;
    float lock_remaining = 0.f;
    double deferred_delta = 0.0;
    int lock_slot = -1;
    std::uint64_t lock_slot_epoch = 0;
    std::uint8_t lock_rarity = 0;

    bool Locked() const { return lock_remaining > 0.f; }
    bool ReadyToTransform() const
    { return phase == EDetachmentPhase::Collapsing && value >= 1.f && !Locked() && !HasDeferredLock(); }
    bool HasDeferredLock() const { return lock_slot >= 0; }
    double DeferredDelta() const
    {
        return deferred_delta;
    }

    double RecordDeferredDelta(double delta)
    {
        if (!std::isfinite(delta)) return 0.0;
        const double previous = deferred_delta;
        deferred_delta = std::clamp(previous + delta, -1.0e9, 1.0e9);
        return deferred_delta - previous;
    }

    void ClearDeferredLock()
    {
        lock_remaining = 0.f;
        deferred_delta = 0.0;
        lock_slot = -1;
        lock_slot_epoch = 0;
        lock_rarity = 0;
    }

    void CheckThreshold(float threshold)
    {
        if (phase == EDetachmentPhase::Stable && value >= threshold) phase = EDetachmentPhase::Collapsing;
    }

    bool Apply(float delta, float threshold)
    {
        if (!std::isfinite(delta) || phase == EDetachmentPhase::Aggregate || ReadyToTransform()) return false;
        if (Locked()) return HasDeferredLock() && RecordDeferredDelta(delta) != 0.0;
        const float next = std::clamp(value + delta, 0.f, 1.f);
        if (next == value) return false;
        value = next;
        phase = value >= threshold ? EDetachmentPhase::Collapsing : EDetachmentPhase::Stable;
        return true;
    }

    void Advance(float dt, SDetachmentEnvironment environment, float threshold)
    {
        if (!(dt > 0.f) || !std::isfinite(dt) || phase == EDetachmentPhase::Aggregate || ReadyToTransform()) return;
        const float locked_time = std::min(dt, lock_remaining);
        if (locked_time > 0.f && HasDeferredLock())
        {
            const double attempted = (static_cast<double>(environment.equilibrium) - value) *
                                     locked_time / environment.time_constant;
            RecordDeferredDelta(attempted);
        }
        lock_remaining -= locked_time;
        dt -= locked_time;
        if (HasDeferredLock()) return; // The entity settles and emits overload before simulating the remainder.
        if (dt <= 0.f) return;
        value += (environment.equilibrium - value) * -std::expm1(-dt / environment.time_constant);
        // Exponential convergence needs a finite endpoint for conversion and cleansing.
        if (environment.equilibrium >= 1.f && value >= 1.f - detachment_endpoint_epsilon) value = 1.f;
        if (environment.equilibrium <= 0.f && value <= detachment_endpoint_epsilon) value = 0.f;
        phase = value >= threshold ? EDetachmentPhase::Collapsing : EDetachmentPhase::Stable;
    }
};
