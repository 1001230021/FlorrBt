#include "test_framework.h"
#include "Server/Game/systems/frame_time.h"
#include "Server/Game/systems/passive_deadlines.h"
#include "Server/Game/systems/tick_telemetry.h"
#include <limits>

TEST(TickTimeDomainsStallsAndCatchUpKeepFixedSimulationStep)
{
    using namespace std::chrono;
    CFrameClock clock;
    const auto steady = SFrameTime::steady_clock::time_point{seconds(100)};
    const auto utc = SFrameTime::utc_clock::time_point{seconds(1000)};
    const auto first = clock.Sample(.05f, steady, utc);
    CHECK(first.valid && !first.synthetic && first.real_elapsed_seconds == 0.0);
    const auto synthetic = SFrameTime::Synthetic(.6f);
    CHECK(synthetic.valid && synthetic.synthetic);
    CHECK_NEAR(synthetic.real_elapsed_seconds, .6, .000001);
    const auto stalled = clock.Sample(.05f, steady + seconds(3), utc + seconds(3));
    CHECK_NEAR(stalled.simulation_dt, .05, .000001);
    CHECK_NEAR(stalled.real_elapsed_seconds, 3.0, .000001);
    const auto catch_up = clock.Sample(.05f, steady + seconds(3), utc - hours(24));
    CHECK_NEAR(catch_up.simulation_dt, .05, .000001);
    CHECK(catch_up.real_elapsed_seconds == 0.0);
    const auto backwards = clock.Sample(.05f, steady, utc + hours(24));
    CHECK(backwards.steady_now == catch_up.steady_now && backwards.real_elapsed_seconds == 0.0);
    CHECK(!clock.Sample(-1.f, steady, utc).valid);
    clock.Reset();
    CHECK(clock.Sample(.05f, steady, utc).real_elapsed_seconds == 0.0);
}

TEST(TickTimeDomainsSteadyAndPersistedUtcDeadlinesHaveSeparateClocks)
{
    using namespace std::chrono;
    const auto steady = SFrameTime::steady_clock::time_point{seconds(100)};
    const auto utc = SFrameTime::utc_clock::time_point{seconds(1000)};
    const auto grace = SSteadyDeadline::After(10.0, steady);
    const auto persistent = SUtcDeadline::After(12.0 * 3600.0, utc);
    CHECK_NEAR(grace.Remaining(steady + seconds(3)), 7.0, .000001);
    CHECK(!grace.IsDue(steady + seconds(9)) && grace.IsDue(steady + seconds(10)));
    // Only the UTC integer crosses the process/snapshot boundary.
    const SUtcDeadline restored{persistent.unix_ms};
    CHECK_NEAR(restored.Remaining(utc + hours(5)), 7.0 * 3600.0, .000001);
    CHECK(restored.IsDue(utc + hours(12)));
    CHECK(SUtcDeadline::After(.0001, utc).unix_ms == SUtcDeadline::UnixMilliseconds(utc) + 1);
    CHECK(!SSteadyDeadline::After(-1, steady).armed);
    CHECK(SUtcDeadline::After((std::numeric_limits<double>::infinity)(), utc).unix_ms == 0);
    CHECK(AdvanceRemainingSeconds(10.f, 30.0) == 0.f);
    CHECK(AdvanceRemainingSeconds(10.f, -1.0) == 10.f);
}

TEST(TickTimeDomainsPercentilesStayBoundedAndRetainLifetimeBudgetTotals)
{
    STickCostTelemetry costs;
    for (int i = 1; i <= 400; ++i) costs.Record(i, 300.0, i % 2 != 0);
    CHECK(costs.samples == 400 && costs.window_samples == 256);
    CHECK(costs.budget_overruns == 100 && costs.simulated_ticks == 200 && costs.idle_ticks == 200);
    CHECK_NEAR(costs.total_ms, 80200.0, .000001);
    CHECK_NEAR(costs.AverageMs(), 200.5, .000001);
    CHECK_NEAR(costs.P95Ms(), 388.0, .000001);
    CHECK_NEAR(costs.P99Ms(), 398.0, .000001);
    CHECK(costs.PercentileMs(0.0) == 145.0 && costs.PercentileMs(1.0) == 400.0);
    costs.Record((std::numeric_limits<double>::quiet_NaN)(), 1.0);
    CHECK(costs.samples == 400);
}

TEST(TickTimeDomainsPassiveDispatchIsBoundedCancelableAndDefersNewWork)
{
    using namespace std::chrono;
    const auto steady = SFrameTime::steady_clock::time_point{seconds(100)};
    const auto utc = SFrameTime::utc_clock::time_point{seconds(1000)};
    SFrameTime frame{.05f, 1000.0, steady + seconds(30), utc + seconds(30), true};
    CPassiveDeadlines tasks;
    int calls = 0;
    CPassiveDeadlines::TId canceled = 0;
    CHECK(tasks.Schedule(SSteadyDeadline::After(10, steady), [&](const SFrameTime& now) {
        ++calls;
        CHECK(tasks.Cancel(canceled));
        CHECK(tasks.Schedule(SUtcDeadline::After(1, utc), [&](const SFrameTime&) { ++calls; }) != 0);
        tasks.Advance(now); // A recursive dispatch cannot bypass the next-frame boundary.
    }) != 0);
    canceled = tasks.Schedule(SUtcDeadline::After(20, utc), [&](const SFrameTime&) { calls += 100; });
    tasks.Advance(frame);
    CHECK(calls == 1 && tasks.Size() == 1);
    tasks.Advance(frame);
    CHECK(calls == 2 && tasks.Size() == 0);
    for (std::size_t i = 0; i < CPassiveDeadlines::capacity; ++i)
        CHECK(tasks.Schedule(SUtcDeadline::After(100, utc), [](const SFrameTime&) {}) != 0);
    CHECK(tasks.Schedule(SUtcDeadline::After(100, utc), [](const SFrameTime&) {}) == 0);
    tasks.Clear();
    CHECK(tasks.Size() == 0);
}
