#include "support/server_fixture.h"

using namespace runtime_test;

TEST(CodexIgnoresExpensiveKills)
{
    CServerTestAccess fixture; auto& world = fixture.World(); auto* player = fixture.Player(world);
    const auto before = player->GetCodex().size();
    player->RecordCodexKill(static_cast<uint8_t>(EMobType::Beetle), static_cast<uint8_t>(ERarity::Expensive));
    CHECK(player->GetCodex().size() == before);
    player->RecordCodexKill(static_cast<uint8_t>(EMobType::Beetle), static_cast<uint8_t>(ERarity::Common));
    CHECK(player->GetCodex().size() == before + 1);
}

TEST(CharacterRewardHotReloadRejectsStaleWorldBeforeChangingLiveEntities)
{
    CServerTestAccess fixture; auto& world = fixture.World(); auto* player = fixture.Player(world);
    const auto body = player->GetEntity()->GetHandle();
    const auto snapshot = Session().directory / "before-reward-world.json";
    std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, snapshot, error));
    std::uint64_t sequence = 0;
    CHECK(CAccountDataStore::GetNextRewardSequence(player->GetAccountName(), sequence));
    const SInventoryItem item{static_cast<std::uint8_t>(EPetalType::Basic), static_cast<std::uint8_t>(ERarity::Common), 1};
    const auto result = CAccountDataStore::GrantReward(player->GetAccountName(), sequence, std::span(&item, 1), 0);
    CHECK(result.accepted && CAccountDataStore::Flush(&error));
    CHECK(!CHotReloadSnapshotService::Restore(fixture.server, snapshot, error));
    CHECK(error.find("reward") != std::string::npos);
    CHECK(player->GetEntity() && player->GetEntity()->GetHandle() == body);
    CHECK(world.ResolveEntity(body) == player->GetEntity());
}

TEST(TickTimeDomainsHotReloadPreservesUtcDeadlineAndAgesRealSessionTimers)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    auto* player = fixture.Player(world);
    const auto player_id = player->GetId();
    player->MuteFor(120.f);
    player->RestrictWorldStay({world.GetId(), world.GetInstanceGeneration()}, 120.f);
    player->SetSecondChanceCooldown(120.f);
    fixture.server.StartTitanForgeCooldown(EPetalType::Basic);
    const auto index = static_cast<std::size_t>(EPetalType::Basic);
    const auto deadline = fixture.server.GetTitanForgeDeadlines()[index];
    const auto path = Session().directory / "tick-time-domain-roundtrip.json";
    std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    auto root = LoadJsonFile(path, error); CHECK(root); if (!root) return;
    auto* sections = json_object_get(root.get(), "sections");
    auto* forge = json_object_get(sections, "titan_forge_cooldowns");
    CHECK(CSnapshotReader(forge).UInt32("version") == 2);
    auto* entry = json_array_get(json_object_get(forge, "data"), 0);
    CHECK(CSnapshotReader(entry).Int64("deadline_utc_ms") == deadline);
    auto* players = json_object_get(json_object_get(sections, "players"), "data");
    CHECK(json_array_size(players) == 1);
    auto* saved = json_array_get(players, 0);
    const auto captured = CSnapshotReader(saved).Int64("timers_captured_utc_ms");
    const auto saved_mute = CSnapshotReader(saved).Float("mute_timer");
    const auto saved_world_stay = CSnapshotReader(saved).Float("world_stay_seconds");
    CHECK(captured > 60000);
    const auto adjusted_capture = captured - 60000;
    CSnapshotWriter(saved).Int64("timers_captured_utc_ms", adjusted_capture);
    CHECK(WriteJsonAtomically(path, root.get(), error));
    const auto before_restore = SUtcDeadline::UnixMilliseconds(SFrameTime::utc_clock::now());
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    const auto after_restore = SUtcDeadline::UnixMilliseconds(SFrameTime::utc_clock::now());
    player = fixture.server.GetNetworkModule()->FindPlayerById(player_id);
    CHECK(player); if (!player) return;
    // Restore loads worlds before arming session timers. Bound the instant of
    // that restoration with UTC samples, including both mock offline time and
    // actual capture/write/map-load time instead of assuming a 60s remainder.
    const auto check_restored_timer = [&](float actual, float saved_remaining) {
        const float lower = AdvanceRemainingSeconds(saved_remaining,
            static_cast<double>(after_restore - adjusted_capture) / 1000.0);
        const float upper = AdvanceRemainingSeconds(saved_remaining,
            static_cast<double>(before_restore - adjusted_capture) / 1000.0);
        CHECK(actual >= lower - .05f && actual <= upper + .05f);
    };
    check_restored_timer(player->GetMuteTimer(), saved_mute);
    check_restored_timer(player->WorldStayRemaining(), saved_world_stay);
    CHECK(player->GetSecondChanceCooldown() == 120.f);
    CHECK(!player->IsConnected() && !player->IsTimedOut());
    CHECK(fixture.server.GetTitanForgeDeadlines()[index] == deadline);
    CHECK(!fixture.server.CanTitanForgePetal(EPetalType::Basic));
}

TEST(TickTimeDomainsHotReloadMigratesV1AndExpiresV2ForgeDeadlines)
{
    CServerTestAccess fixture;
    fixture.server.StartTitanForgeCooldown(EPetalType::Basic);
    const auto path = Session().directory / "tick-time-domain-forge-migration.json";
    std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    auto root = LoadJsonFile(path, error); CHECK(root); if (!root) return;
    auto* sections = json_object_get(root.get(), "sections");
    auto* forge = json_object_get(sections, "titan_forge_cooldowns");
    CSnapshotWriter(forge).Field("version", 1);
    auto* entry = json_array_get(json_object_get(forge, "data"), 0);
    CHECK(entry); if (!entry) return;
    json_object_del(entry, "deadline_utc_ms");
    CSnapshotWriter(entry).Field("remaining_seconds", 60.f);
    CHECK(WriteJsonAtomically(path, root.get(), error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    const auto index = static_cast<std::size_t>(EPetalType::Basic);
    CHECK_NEAR(fixture.server.GetTitanForgeCooldowns()[index], 60.f, 1.f);
    CHECK(!fixture.server.CanTitanForgePetal(EPetalType::Basic));
    // A persisted UTC deadline is authoritative even if its old remaining
    // duration still says a minute. No sleep or live server is involved.
    CSnapshotWriter(forge).Field("version", 2);
    CSnapshotWriter(entry).Int64("deadline_utc_ms",
        SUtcDeadline::UnixMilliseconds(SFrameTime::utc_clock::now()) - 1000);
    CHECK(WriteJsonAtomically(path, root.get(), error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    CHECK(fixture.server.CanTitanForgePetal(EPetalType::Basic));
    CHECK(fixture.server.GetTitanForgeCooldowns()[index] == 0.f);
}

TEST(DetachmentFieldWorldAdvancesInPassiveModeAndFeedsLocalEntityEnvironment)
{
    (void)Session();
    CGameWorld world("data/maps/test.tmj", 487);
    world.SetController(nullptr);
    world.SetPallidEnabled(true);
    CHECK(world.ConfigureDetachmentEnvironment(EWorldPlane::Pallid, {.60f, 480.f}));
    world.SetTickPolicy(CGameWorld::ETickPolicy::EmptyPassive);
    const florrbt::Vector2f hotspot{1024.f, 1024.f};
    auto beetle = CreateMob(EMobType::Beetle, &world, hotspot, ERarity::Common);
    auto* mob = dynamic_cast<CMobBase*>(world.InsertEntity(std::move(beetle)));
    CHECK(mob); if (!mob) return;
    mob->SetController(nullptr);
    mob->RestorePlaneState(EWorldPlane::Pallid, {0.f, EDetachmentPhase::Stable, 0.f});
    CHECK(world.DetachmentField().AddPulse({77, {}}, EWorldPlane::Pallid, hotspot, 0.f, .8f));
    for (int i = 0; i < 4; ++i) world.Tick(.05f);
    CHECK(!world.WasLastTickPassive());
    CHECK(world.DetachmentField().Stats().steps == 1);
    CHECK(world.DetachmentField().Sample(EWorldPlane::Pallid, hotspot) > .60f);
    // The completed field step becomes visible at the *next* exposure interval.
    CHECK_NEAR(mob->Detachment().value, .6 * (1.0 - std::exp(-.2 / 480.0)), .000001);
    world.Tick(.05f);
    CHECK(!world.WasLastTickPassive());
    CHECK(mob->Detachment().value > 0.f);

    auto ghost_entity = CreateMob(EMobType::Ghost, &world, {2048.f, 2048.f}, ERarity::Common);
    auto* ghost = dynamic_cast<CMobBase*>(world.InsertEntity(std::move(ghost_entity)));
    CHECK(ghost); if (!ghost) return;
    CHECK_NEAR(ghost->Detachment().value, ghost_detachment_value, .0001f);
    ghost->RestorePlaneState(EWorldPlane::Pallid,
        {ghost_detachment_value, EDetachmentPhase::Stable, 0.f});
    for (int i = 0; i < 4; ++i) world.Tick(.05f);
    CHECK(ghost->Detachment().value > ghost_detachment_value);
}

TEST(CharacterLifecycleLegacyTopologyRecoversPublicAreaRegistration)
{
    CServerTestAccess fixture;
    const auto path = Session().directory / "legacy-public-topology.json";
    std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    auto root = LoadJsonFile(path, error); CHECK(root); if (!root) return;
    auto* sections = json_object_get(root.get(), "sections");
    auto* topology = json_object_get(json_object_get(sections, "world_topology"), "data");
    auto* worlds = json_object_get(topology, "worlds");
    for (std::size_t i = 0; i < json_array_size(worlds); ++i)
        json_object_del(json_array_get(worlds, i), "persistent_public");
    CHECK(WriteJsonAtomically(path, root.get(), error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    auto* main = fixture.server.GetMainWorld();
    CHECK(main && fixture.server.IsPersistentPublicWorld(*main));
}
