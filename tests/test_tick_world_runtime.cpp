#include "test_framework.h"
#include "Server/Game/gameworld.h"
#include "Server/Game/player.h"
#include "Server/server.h"
#include "Shared/game_config.h"
#include <vector>

namespace
{
struct CTickProbe final : CEntity
{
    std::vector<int>& phases;
    float moved_seconds = 0.f;
    CTickProbe(CGameWorld& world, std::vector<int>& order)
        : CEntity(&world, 1000.f, 1000.f, 1.f, MakeMobEntityType(5)), phases(order) {}
    bool CanCollide() const override { return false; }
    void OnTickBegin(float) override { phases.push_back(1); }
    void OnTickIntent(float) override { phases.push_back(2); }
    void OnTickForces(float) override { phases.push_back(3); }
    void OnTickMotion(float dt) override { phases.push_back(4); moved_seconds += dt; }
    void OnTickConstraints(float) override { phases.push_back(5); }
    void OnTickEnvironment(float) override { phases.push_back(6); }
    void OnTickActions(float) override { phases.push_back(7); }
    void OnTickActionRequests(float) override { phases.push_back(8); }
    void OnTickEffects(float) override { phases.push_back(9); }
};
struct CTickRules final : IGameController
{
    std::vector<int>& phases;
    bool allow_idle = false;
    CTickRules(std::vector<int>& order, bool sleep = false) : phases(order), allow_idle(sleep) {}
    void OnTick(CGameWorld&, float dt) override { CHECK_NEAR(dt, .05, .000001); phases.push_back(0); }
    void OnTickCompleted(CGameWorld&) override { phases.push_back(10); }
    bool AllowsEmptyWorldSleep() const override { return allow_idle; }
    std::string_view SnapshotKey() const override { return "test.tick_time_domains"; }
};
}

TEST(TickTimeDomainsWorldPreservesAllCombatPhasesAcrossLongStall)
{
    CGameWorld world{"data/maps/test.tmj", 485};
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    std::vector<int> phases;
    CHECK(world.SetController(std::make_unique<CTickRules>(phases)));
    auto probe = std::make_unique<CTickProbe>(world, phases);
    auto* actor = probe.get(); world.InsertEntity(std::move(probe));
    world.SetTickPolicy(CGameWorld::ETickPolicy::EmptyPassive);
    auto frame = SFrameTime::Synthetic(.05f); frame.real_elapsed_seconds = 600.0;
    world.Tick(frame);
    const std::vector<int> expected{0,1,2,3,4,5,6,7,8,9,10};
    CHECK(phases == expected && !world.WasLastTickPassive());
    CHECK_NEAR(actor->moved_seconds, .05, .000001);
    CHECK(world.GetTickTelemetry().simulated_ticks > 0);
}

TEST(TickTimeDomainsIdleRequiresControllerConsentAndWakesBeforeCombat)
{
    CGameWorld world{"data/maps/test.tmj", 486};
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    std::vector<int> phases;
    CHECK(world.SetController(std::make_unique<CTickRules>(phases)));
    world.SetTickPolicy(CGameWorld::ETickPolicy::EmptyPassive);
    auto frame = SFrameTime::Synthetic(.05f);
    world.Tick(frame);
    CHECK(!world.WasLastTickPassive() && !phases.empty());
    CHECK(world.SetController(std::make_unique<CTickRules>(phases, true)));
    world.SetTickPolicy(CGameWorld::ETickPolicy::EmptyPassive);
    phases.clear();
    world.Tick(frame);
    CHECK(world.WasLastTickPassive() && phases.empty());
    CHECK(world.PassiveDeadlines().Schedule(SSteadyDeadline{frame.steady_now, true}, [&](const SFrameTime&) {
        world.InsertEntity(std::make_unique<CTickProbe>(world, phases));
    }) != 0);
    world.Tick(frame);
    CHECK(!world.WasLastTickPassive() && phases.size() == 11);
    CHECK(world.GetTickTelemetry().idle_ticks == 1);
}

TEST(TickTimeDomainsPlayerRealDeadlinesAdvanceWhileCombatCooldownKeepsFixedStep)
{
    CPlayer player(sf::TcpSocket{}, 99901, "tick-clock-test");
    player.RestoreDisconnectedSession("offline", 120.f, 120.f, false, 0, 120.f, false);
    player.RestrictWorldStay({1, 1}, 120.f);
    auto frame = SFrameTime::Synthetic(.05f);
    frame.synthetic = false;
    frame.steady_now += std::chrono::seconds(60);
    frame.real_elapsed_seconds = 60.0;
    player.TickTimeout(frame);
    CHECK_NEAR(player.GetMuteTimer(), 60.0, .1);
    CHECK_NEAR(player.WorldStayRemaining(), 60.0, .1);
    CHECK_NEAR(player.GetSecondChanceCooldown(), 119.95, .001);
    const auto grace = player.GetTimeoutLeft();
    frame.utc_now += std::chrono::hours(24);
    player.TickTimeout(frame); // catch-up: same steady time, another fixed step.
    CHECK_NEAR(player.GetTimeoutLeft(), grace, .0001);
    CHECK_NEAR(player.GetSecondChanceCooldown(), 119.9, .001);
    // Reconnect admission checks expiry before EndTick refreshes cached floats.
    CHECK(!player.IsTimedOut());
    CHECK(player.IsTimedOut(SFrameTime::steady_clock::time_point::max()));
    CHECK(player.GetTimeoutLeft(SFrameTime::steady_clock::time_point::max()) == 0.f);
    CHECK(!player.IsTimedOut()); // The explicit query does not mutate the timer.
    // A newly armed mute must not inherit the preceding scheduling stall.
    player.MuteFor(180.f);
    frame.steady_now = SFrameTime::steady_clock::now() - std::chrono::seconds(60);
    player.TickTimeout(frame);
    CHECK_NEAR(player.GetMuteTimer(), 180.0, .001);
}

TEST(TickTimeDomainsForgeDeadlineRestoreCountsOfflineTime)
{
    CServer server;
    CServer::TTitanForgeDeadlines deadlines{};
    const auto type = EPetalType::Basic;
    const auto index = static_cast<std::size_t>(type);
    const auto utc = SFrameTime::utc_clock::now();
    deadlines[index] = SUtcDeadline::After(12 * 3600.0, utc).unix_ms;
    server.RestoreTitanForgeDeadlines(deadlines);
    CHECK(!server.CanTitanForgePetal(type));
    CHECK(server.GetTitanForgeDeadlines()[index] == deadlines[index]);
    deadlines[index] = SUtcDeadline::UnixMilliseconds(utc - std::chrono::seconds(1));
    server.RestoreTitanForgeDeadlines(deadlines);
    CHECK(server.CanTitanForgePetal(type));
    CHECK(server.GetTitanForgeCooldowns()[index] == 0.f);
}
