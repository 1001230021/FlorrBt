#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

// Lifetime totals plus exact nearest-rank percentiles of the latest 256 ticks.
// Recording allocates nothing; sorting happens only when telemetry is queried.
struct STickCostTelemetry
{
    static constexpr std::size_t window_capacity = 256;
    std::uint64_t samples = 0;
    std::uint64_t budget_overruns = 0;
    std::uint64_t simulated_ticks = 0;
    std::uint64_t idle_ticks = 0;
    double last_ms = 0.0;
    double total_ms = 0.0;
    double max_ms = 0.0;
    double budget_ms = 0.0;
    std::size_t window_samples = 0;

    void Record(double cost_ms, double tick_budget_ms, bool simulated = true)
    {
        if (!std::isfinite(cost_ms) || cost_ms < 0.0) return;
        budget_ms = std::isfinite(tick_budget_ms) ? std::max(0.0, tick_budget_ms) : 0.0;
        last_ms = cost_ms;
        total_ms += cost_ms;
        max_ms = std::max(max_ms, cost_ms);
        if (budget_ms > 0.0 && cost_ms > budget_ms) ++budget_overruns;
        if (simulated) ++simulated_ticks; else ++idle_ticks;
        m_recent[static_cast<std::size_t>(samples % window_capacity)] = cost_ms;
        ++samples;
        window_samples = std::min(window_capacity, window_samples + 1);
    }
    double AverageMs() const { return samples ? total_ms / static_cast<double>(samples) : 0.0; }
    double PercentileMs(double quantile) const
    {
        if (!window_samples || !std::isfinite(quantile)) return 0.0;
        auto sorted = m_recent;
        std::sort(sorted.begin(), sorted.begin() + window_samples);
        const auto rank = static_cast<std::size_t>(std::ceil(std::clamp(quantile, 0.0, 1.0) * window_samples));
        return sorted[std::max<std::size_t>(1, rank) - 1];
    }
    double P95Ms() const { return PercentileMs(0.95); }
    double P99Ms() const { return PercentileMs(0.99); }
  private:
    std::array<double, window_capacity> m_recent{};
};
