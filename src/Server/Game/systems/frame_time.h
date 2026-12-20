#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

// Physics consumes simulation_dt only. Real timers use steady_now; persisted
// calendar deadlines use utc_now. A delayed frame never changes the fixed step.
struct SFrameTime
{
    using steady_clock = std::chrono::steady_clock;
    using utc_clock = std::chrono::system_clock;
    float simulation_dt = 0.05f;
    double real_elapsed_seconds = 0.0;
    steady_clock::time_point steady_now{};
    utc_clock::time_point utc_now{};
    bool valid = false;
    bool synthetic = false;

    static SFrameTime Synthetic(float dt)
    { return {dt, static_cast<double>(dt), steady_clock::now(), utc_clock::now(), true, true}; }
};

class CFrameClock
{
  public:
    // Explicit clock samples make stall/catch-up and calendar-jump tests deterministic.
    SFrameTime Sample(float dt, SFrameTime::steady_clock::time_point steady_now,
                      SFrameTime::utc_clock::time_point utc_now)
    {
        if (!std::isfinite(dt) || dt <= 0.f) return {};
        if (m_previous && steady_now < *m_previous) steady_now = *m_previous;
        const double elapsed = m_previous ? std::chrono::duration<double>(steady_now - *m_previous).count() : 0.0;
        m_previous = steady_now;
        return {dt, elapsed, steady_now, utc_now, true};
    }
    void Reset() { m_previous.reset(); }
  private:
    std::optional<SFrameTime::steady_clock::time_point> m_previous;
};

struct SSteadyDeadline
{
    SFrameTime::steady_clock::time_point at{};
    bool armed = false;
    static SSteadyDeadline After(double seconds, SFrameTime::steady_clock::time_point now)
    {
        if (!std::isfinite(seconds) || seconds <= 0.0) return {};
        const double available = std::chrono::duration<double>(SFrameTime::steady_clock::time_point::max() - now).count();
        if (seconds >= available) return {SFrameTime::steady_clock::time_point::max(), true};
        return {now + std::chrono::duration_cast<SFrameTime::steady_clock::duration>(std::chrono::duration<double>(seconds)), true};
    }
    double Remaining(SFrameTime::steady_clock::time_point now) const
    { return !armed || now >= at ? 0.0 : std::chrono::duration<double>(at - now).count(); }
    bool IsDue(SFrameTime::steady_clock::time_point now) const { return armed && now >= at; }
};

// Store the integer deadline, not a remaining duration, in durable records.
struct SUtcDeadline
{
    std::int64_t unix_ms = 0;
    static std::int64_t UnixMilliseconds(SFrameTime::utc_clock::time_point now)
    { return std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count(); }
    static SUtcDeadline After(double seconds, SFrameTime::utc_clock::time_point now)
    {
        if (!std::isfinite(seconds) || seconds <= 0.0) return {};
        const auto now_ms = UnixMilliseconds(now);
        const long double result = static_cast<long double>(now_ms) + std::ceil(static_cast<long double>(seconds) * 1000.0L);
        if (result >= static_cast<long double>((std::numeric_limits<std::int64_t>::max)()))
            return {(std::numeric_limits<std::int64_t>::max)()};
        return {static_cast<std::int64_t>(result)};
    }
    double Remaining(SFrameTime::utc_clock::time_point now) const
    {
        if (unix_ms <= 0) return 0.0;
        return std::max(0.0, static_cast<double>(static_cast<long double>(unix_ms) - UnixMilliseconds(now)) / 1000.0);
    }
    bool IsDue(SFrameTime::utc_clock::time_point now) const
    { return unix_ms > 0 && UnixMilliseconds(now) >= unix_ms; }
};

inline float AdvanceRemainingSeconds(float remaining, double elapsed)
{
    if (!std::isfinite(remaining) || remaining <= 0.f) return 0.f;
    if (!std::isfinite(elapsed) || elapsed < 0.0) return remaining;
    return static_cast<float>(std::max(0.0, static_cast<double>(remaining) - elapsed));
}
