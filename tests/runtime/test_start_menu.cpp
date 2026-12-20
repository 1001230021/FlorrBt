#include "support/server_fixture.h"

using namespace runtime_test;

namespace
{
void CheckMenuCheckpointStack(const CPlayer& player, std::uint8_t top_count)
{
    CHECK(player.m_cp_stack.size() == 2);
    if (player.m_cp_stack.size() != 2) return;
    CHECK(player.m_cp_stack[0].checkpoint_id == 70001 && player.m_cp_stack[0].level == 1 && player.m_cp_stack[0].count == 3);
    CHECK(player.m_cp_stack[1].checkpoint_id == 70002 && player.m_cp_stack[1].level == 2 && player.m_cp_stack[1].count == top_count);
}

json_t* MenuSavedPlayers(json_t* root)
{
    return json_object_get(json_object_get(json_object_get(root, "sections"), "players"), "data");
}

void RemoveMenuSnapshotFields(json_t* saved)
{
    for (const char* field : {"in_start_menu", "menu_resume_world_id", "menu_resume_world_generation", "menu_resume_after_death"})
        json_object_del(saved, field);
}

struct CMenuRemovalProbe final : IGameController
{
    int defeated = 0;
    std::vector<EEntityRemovalReason> removed;
    std::string_view SnapshotKey() const override { return "test.menu_removal"; }
    void OnTick(CGameWorld&, float) override {}
    void OnMobDefeated(CGameWorld&, CMobBase&) override { ++defeated; }
    void OnEntityRemoved(CGameWorld&, CEntity&, EEntityRemovalReason reason) override { removed.push_back(reason); }
};
}

TEST(StartMenuAliveReturnKeepsZeroAndPositiveCpCountsAndOriginalWorld)
{
    // A zero-count CP is still the current location when leaving ALIVE. Using
    // Respawn and then restoring counts would silently select the lower CP.
    for (const std::uint8_t count : {std::uint8_t{0}, std::uint8_t{2}})
    {
        CServerTestAccess fixture;
        auto* world = fixture.server.GetWorldModule()->CreateWorld("data/maps/test.tmj", world_controller_keys::open);
        CHECK(world); if (!world) return;
        world->SetController(nullptr); world->ClearEntitiesForRestore();
        const auto checkpoint = CServerTestAccess::SetMenuCheckpoints(*world);
        auto* player = fixture.Player(*world);
        player->m_cp_stack = {{70001, 1, 3}, {70002, 2, count}}; player->m_cp_check_phase = 6;
        const auto body = player->GetEntity()->GetHandle();
        const auto session = player->SessionGeneration();
        const SWorldHandle resume{world->GetId(), world->GetInstanceGeneration()};
        CPlayerLifecycleService lifecycle; std::string error;
        CHECK(lifecycle.ReturnToStartMenu(*player, error));
        CHECK(error.empty()); CHECK(player->IsInStartMenu() && !player->GetEntity() && !player->HasOwnedEntity());
        CHECK(!player->NeedsRespawn() && !player->MenuResumeAfterDeath());
        CHECK(player->MenuResumeWorld() == resume && player->SessionGeneration() == session);
        CheckMenuCheckpointStack(*player, count); CHECK(player->m_cp_check_phase == 6);
        CHECK(lifecycle.ReturnToStartMenu(*player, error)); // Duplicate menu requests are harmless.
        CheckMenuCheckpointStack(*player, count);
        world->FlushEntityRemovals(); CHECK(!world->ResolveEntity(body));
        lifecycle.RespawnDeadControlledEntities(fixture.server.GetNetworkModule()->GetPlayers(), fixture.World(), *fixture.server.GetNetworkModule());
        CHECK(!player->GetEntity() && !player->NeedsRespawn());
        CHECK(lifecycle.StartFromMenu(*player, fixture.server, error));
        CHECK(player->GetWorld() == world && player->GetEntity());
        if (!player->GetEntity()) return;
        CHECK(!player->IsInStartMenu() && !player->MenuResumeWorld().generation && !player->MenuResumeAfterDeath());
        CHECK(CheckpointContainsPoint(checkpoint, player->GetEntity()->Pos().x, player->GetEntity()->Pos().y));
        CheckMenuCheckpointStack(*player, count);
    }
}

TEST(StartMenuDeadReturnDefersCpConsumptionUntilExplicitStart)
{
    CServerTestAccess fixture; auto& world = fixture.World();
    const auto checkpoint = CServerTestAccess::SetMenuCheckpoints(world);
    auto* player = fixture.Player(world);
    player->m_cp_stack = {{70001, 1, 3}, {70002, 2, 2}};
    auto* flower = dynamic_cast<CPlayerFlower*>(player->GetEntity());
    CHECK(flower); if (!flower) return;
    flower->EnterDeathState();
    CPlayerLifecycleService lifecycle; std::string error;
    CHECK(lifecycle.ReturnToStartMenu(*player, error));
    CHECK(player->IsInStartMenu() && player->MenuResumeAfterDeath() && !player->NeedsRespawn());
    CheckMenuCheckpointStack(*player, 2);
    world.FlushEntityRemovals();
    for (int tick = 0; tick < 3; ++tick)
        lifecycle.RespawnDeadControlledEntities(fixture.server.GetNetworkModule()->GetPlayers(), world, *fixture.server.GetNetworkModule());
    CHECK(!player->GetEntity()); CheckMenuCheckpointStack(*player, 2);
    CHECK(lifecycle.StartFromMenu(*player, fixture.server, error));
    CHECK(player->GetEntity() && !player->GetEntity()->IsDead());
    if (!player->GetEntity()) return;
    CHECK(CheckpointContainsPoint(checkpoint, player->GetEntity()->Pos().x, player->GetEntity()->Pos().y));
    CheckMenuCheckpointStack(*player, 1);
}

TEST(StartMenuFlowerDepartureIsNotADefeatEvenWithLethalSpongeDebt)
{
    CServerTestAccess fixture; auto& world = fixture.World(); auto* player = fixture.Player(world);
    auto probe = std::make_unique<CMenuRemovalProbe>(); auto* observer = probe.get();
    world.SetController(std::move(probe), false);
    auto* flower = dynamic_cast<CPlayerFlower*>(player->GetEntity()); CHECK(flower); if (!flower) return;
    const auto handle = flower->GetHandle();
    const auto inventory = CAccountDataStore::GetInventory(player->GetAccountName());
    flower->AddState(std::make_unique<CSpongeDebtState>(flower, ERarity::Rare,
        std::vector<SPetalDamageDebt>{{1.e9f, 1.f, EDamageType::Normal, handle, false, 100.f}}));
    std::string error; CHECK(CPlayerLifecycleService{}.ReturnToStartMenu(*player, error));
    CHECK(flower->IsMarkedForDes() && flower->RemovalReason() == EEntityRemovalReason::Despawned);
    world.FlushEntityRemovals();
    CHECK(!world.ResolveEntity(handle) && observer->defeated == 0);
    CHECK(std::find(observer->removed.begin(), observer->removed.end(), EEntityRemovalReason::Despawned) != observer->removed.end());
    CHECK(CAccountDataStore::GetInventory(player->GetAccountName()) == inventory);
}

TEST(StartMenuNpcDepartureRestoresOriginalAiOrDespawnsWithoutKill)
{
    for (const auto type : {EMobType::Bee, EMobType::AntEgg})
    {
        CServerTestAccess fixture; auto& world = fixture.World(); auto* player = fixture.Player(world);
        auto probe = std::make_unique<CMenuRemovalProbe>(); auto* observer = probe.get();
        world.SetController(std::move(probe), false);
        auto* npc = Spawn(world, type); npc->SetTeam(27);
        const auto handle = npc->GetHandle(); auto* ai = npc->GetController();
        const auto inventory = CAccountDataStore::GetInventory(player->GetAccountName());
        CHECK(fixture.server.GetNetworkModule()->AssignPlayerEntity(player->GetId(), world, npc->Id()));
        CHECK(player->HasNpcInventory() && npc->HasPlayerControlLease());
        const auto health = npc->Health();
        const auto temporary = player->GetInventoryAccountName();
        CAccountDataStore::AddItem(temporary, static_cast<std::uint8_t>(EPetalType::Basic), static_cast<std::uint8_t>(ERarity::Common), 2);
        npc->SetTeam(99);
        player->m_cp_stack = {{70001, 1, 3}, {70002, 2, 0}};
        std::string error; CHECK(CPlayerLifecycleService{}.ReturnToStartMenu(*player, error));
        CHECK(!player->HasNpcInventory() && !player->MenuResumeAfterDeath());
        CHECK(npc->Health() == health && !npc->IsPlayerControlled() && !npc->HasPlayerControlLease());
        if (ai) CHECK(npc->GetController() == ai && !npc->IsMarkedForDes() && npc->Team() == 27);
        else CHECK(npc->IsMarkedForDes() && npc->HasTag(EEntityTag::NoDefeatRewards));
        world.FlushEntityRemovals(); CHECK(observer->defeated == 0);
        CHECK((world.ResolveEntity(handle) != nullptr) == (ai != nullptr));
        SPlayerAccount discarded; CHECK(!CAccountDataStore::CaptureSandboxAccount(temporary, discarded));
        CHECK(CAccountDataStore::GetInventory(player->GetAccountName()) == inventory);
        CheckMenuCheckpointStack(*player, 0);
    }
}

TEST(StartMenuHotReloadPreservesAliveDeadAndZeroCpSessionsWithoutAutoRespawn)
{
    for (const bool dead : {false, true})
    {
        CServerTestAccess fixture; auto& world = fixture.World(); auto* player = fixture.Player(world);
        CServerTestAccess::SetMenuCheckpoints(world);
        const std::uint8_t count = dead ? 2 : 0;
        player->m_cp_stack = {{70001, 1, 3}, {70002, 2, count}}; player->m_cp_check_phase = 5;
        if (dead) dynamic_cast<CPlayerFlower*>(player->GetEntity())->EnterDeathState();
        const SWorldHandle resume{world.GetId(), world.GetInstanceGeneration()};
        const auto session = player->SessionGeneration();
        std::string error; CHECK(CPlayerLifecycleService{}.ReturnToStartMenu(*player, error));
        const auto path = Session().directory / (dead ? "menu-dead.json" : "menu-alive.json");
        CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
        auto data = LoadJsonFile(path, error); CHECK(data); if (!data) return;
        auto* section = json_object_get(json_object_get(data.get(), "sections"), "players");
        CHECK(json_integer_value(json_object_get(section, "version")) == 3);
        CSnapshotReader saved(json_array_get(MenuSavedPlayers(data.get()), 0));
        CHECK(saved.Bool("in_start_menu") && saved.Bool("menu_resume_after_death") == dead);
        CHECK(saved.UInt32("menu_resume_world_id") == resume.id && saved.UInt64("menu_resume_world_generation") == resume.generation);
        CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
        player = fixture.server.GetNetworkModule()->FindPlayerById(1); CHECK(player); if (!player) return;
        CHECK(player->IsInStartMenu() && player->MenuResumeAfterDeath() == dead && player->MenuResumeWorld() == resume);
        CHECK(!player->GetEntity() && !player->NeedsRespawn() && player->SessionGeneration() == session);
        CheckMenuCheckpointStack(*player, count); CHECK(player->m_cp_check_phase == 5);
        auto* restored_world = fixture.server.FindWorldById(resume.id); CHECK(restored_world); if (!restored_world) return;
        CPlayerLifecycleService{}.RespawnDeadControlledEntities(fixture.server.GetNetworkModule()->GetPlayers(), *restored_world, *fixture.server.GetNetworkModule());
        CHECK(!player->GetEntity());
        const auto checkpoint = CServerTestAccess::SetMenuCheckpoints(*restored_world);
        CHECK(CPlayerLifecycleService{}.StartFromMenu(*player, fixture.server, error));
        CHECK(player->GetWorld() == restored_world && player->GetEntity()); if (!player->GetEntity()) return;
        CHECK(CheckpointContainsPoint(checkpoint, player->GetEntity()->Pos().x, player->GetEntity()->Pos().y));
        CheckMenuCheckpointStack(*player, dead ? 1 : 0);
    }
}

TEST(StartMenuSandboxHotReloadRetainsScopeIdentityAndTemporaryProgress)
{
    CServerTestAccess fixture; auto& world = fixture.World(); auto* player = fixture.Player(world);
    world.SetController(CreateWorldController(world_controller_keys::sandbox));
    CHECK(player->HasIsolatedProgress());
    const auto scope = player->GetProgressAccountName();
    const auto formal = CAccountDataStore::GetInventory(player->GetAccountName());
    const auto type = static_cast<std::uint8_t>(EPetalType::Leaf), rarity = static_cast<std::uint8_t>(ERarity::Rare);
    CAccountDataStore::AddItem(scope, type, rarity, 7);
    const auto inventory = CAccountDataStore::GetInventory(scope);
    const SWorldHandle resume{world.GetId(), world.GetInstanceGeneration()};
    std::string error; CHECK(CPlayerLifecycleService{}.ReturnToStartMenu(*player, error));
    const auto path = Session().directory / "menu-sandbox.json";
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    player = fixture.server.GetNetworkModule()->FindPlayerById(1); CHECK(player); if (!player) return;
    CHECK(player->IsInStartMenu() && !player->GetEntity() && !player->HasNpcInventory());
    CHECK(player->MenuResumeWorld() == resume && player->HasIsolatedProgress() && player->ProgressWorld() == resume);
    CHECK(player->GetInventoryAccountName() == scope && CAccountDataStore::GetInventory(scope) == inventory);
    CHECK(CAccountDataStore::GetInventory(player->GetAccountName()) == formal);
    CHECK(CPlayerLifecycleService{}.StartFromMenu(*player, fixture.server, error));
    CHECK(player->GetWorld() && player->GetWorld()->GetId() == resume.id);
    CHECK(player->GetProgressAccountName() == scope && CAccountDataStore::GetInventory(scope) == inventory);
}

TEST(StartMenuLegacyPlayersOneAndTwoMigrateLiveAndAccountOnlySessions)
{
    for (const int version : {1, 2})
    {
        CServerTestAccess fixture; auto& world = fixture.World(); auto* live = fixture.Player(world);
        live->m_cp_stack = {{70001, 1, 3}, {70002, 2, 2}};
        const auto body = live->GetEntity()->GetHandle();
        auto account_only = std::make_unique<CPlayer>(sf::TcpSocket{}, 2, "runtime-player");
        account_only->Authenticate("runtime-player");
        CHECK(fixture.server.GetNetworkModule()->InsertRestoredPlayer(std::move(account_only)));
        const auto path = Session().directory / ("menu-legacy-v" + std::to_string(version) + ".json");
        std::string error; CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
        auto data = LoadJsonFile(path, error); CHECK(data); if (!data) return;
        auto* section = json_object_get(json_object_get(data.get(), "sections"), "players");
        json_object_set_new(section, "version", json_integer(version));
        auto* saved = MenuSavedPlayers(data.get());
        for (size_t i = 0; i < json_array_size(saved); ++i) RemoveMenuSnapshotFields(json_array_get(saved, i));
        CHECK(WriteJsonAtomically(path, data.get(), error));
        CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
        live = fixture.server.GetNetworkModule()->FindPlayerById(1);
        auto* menu = fixture.server.GetNetworkModule()->FindPlayerById(2);
        CHECK(live && menu); if (!live || !menu) return;
        CHECK(live->GetEntity() && live->GetEntity()->GetHandle() == body && !live->IsInStartMenu());
        CheckMenuCheckpointStack(*live, 2);
        CHECK(menu->IsInStartMenu() && !menu->GetEntity() && !menu->NeedsRespawn());
        CHECK(menu->MenuResumeWorld() == SWorldHandle{} && !menu->MenuResumeAfterDeath());
        CPlayerLifecycleService{}.RespawnDeadControlledEntities(fixture.server.GetNetworkModule()->GetPlayers(), fixture.World(), *fixture.server.GetNetworkModule());
        CHECK(!menu->GetEntity());
    }
}

TEST(StartMenuMountedSandboxHotReloadUsesResumeWorldAffiliation)
{
    CServerTestAccess fixture; auto& parent = fixture.World(); auto* player = fixture.Player(parent);
    parent.SetController(CreateWorldController(world_controller_keys::sandbox));
    const SWorldHandle progress{parent.GetId(), parent.GetInstanceGeneration()};
    const auto scope = player->GetProgressAccountName();
    auto* entry = Spawn(parent, EMobType::TermiteMound, ERarity::Common, player->GetEntity()->Pos());
    CHECK(fixture.server.GetWorldModule()->EnterMountedWorld(*player, entry->GetHandle()));
    fixture.server.GetWorldModule()->Tick(0.f);
    CHECK(player->GetWorld() && player->GetWorld() != &parent);
    if (!player->GetWorld() || player->GetWorld() == &parent) return;
    const SWorldHandle resume{player->GetWorld()->GetId(), player->GetWorld()->GetInstanceGeneration()};
    std::string error; CHECK(CPlayerLifecycleService{}.ReturnToStartMenu(*player, error));
    const auto path = Session().directory / "menu-mounted-sandbox.json";
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    player = fixture.server.GetNetworkModule()->FindPlayerById(1); CHECK(player); if (!player) return;
    CHECK(player->IsInStartMenu() && !player->GetEntity());
    CHECK(player->MenuResumeWorld() == resume && player->ProgressWorld() == progress);
    CHECK(player->HasIsolatedProgress() && player->GetProgressAccountName() == scope);
    CHECK(CPlayerLifecycleService{}.StartFromMenu(*player, fixture.server, error));
    CHECK(player->GetWorld() && player->GetWorld()->GetId() == resume.id);
    CHECK(player->GetAffiliationWorld() && player->GetAffiliationWorld()->GetId() == progress.id);
    CHECK(player->GetProgressAccountName() == scope);
}

TEST(StartMenuSnapshotRejectsControlledBodyAndWrongIsolatedScope)
{
    CServerTestAccess fixture; auto& world = fixture.World(); auto* player = fixture.Player(world);
    world.SetController(CreateWorldController(world_controller_keys::sandbox));
    const auto body = player->GetEntity()->GetHandle();
    const auto path = Session().directory / "menu-contradictory-body.json";
    std::string error; CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    auto data = LoadJsonFile(path, error); CHECK(data); if (!data) return;
    CSnapshotWriter(json_array_get(MenuSavedPlayers(data.get()), 0)).Field("in_start_menu", true);
    CHECK(WriteJsonAtomically(path, data.get(), error));
    CHECK(!CHotReloadSnapshotService::Restore(fixture.server, path, error));
    player = fixture.server.GetNetworkModule()->FindPlayerById(1); CHECK(player); if (!player) return;
    CHECK(!player->IsInStartMenu() && player->GetEntity() && player->GetEntity()->GetHandle() == body);
    CHECK(CPlayerLifecycleService{}.ReturnToStartMenu(*player, error));
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    data = LoadJsonFile(path, error); CHECK(data); if (!data) return;
    auto* progress = json_object_get(json_array_get(MenuSavedPlayers(data.get()), 0), "isolated_progress");
    CHECK(json_is_object(progress)); if (!json_is_object(progress)) return;
    CSnapshotWriter(progress).UInt64("world_generation", player->ProgressWorld().generation + 1);
    CHECK(WriteJsonAtomically(path, data.get(), error));
    CHECK(!CHotReloadSnapshotService::Restore(fixture.server, path, error));
    player = fixture.server.GetNetworkModule()->FindPlayerById(1); CHECK(player); if (!player) return;
    CHECK(player->IsInStartMenu() && player->HasIsolatedProgress() && !player->GetEntity() && !player->NeedsRespawn());
}

TEST(StartMenuMountedWorldSurvivesIdleTimeoutWhileMenuOwnsAffiliation)
{
    CServerTestAccess fixture; auto& parent = fixture.World(); auto* player = fixture.Player(parent);
    auto* worlds = fixture.server.GetWorldModule();
    auto* entrance = Spawn(parent, EMobType::TermiteMound, ERarity::Common, player->GetEntity()->Pos());
    const auto entrance_ref = entrance->GetHandle();
    CHECK(worlds->EnterMountedWorld(*player, entrance->GetHandle())); worlds->Tick(0.f);
    auto* child = player->GetWorld(); CHECK(child && child != &parent); if (!child || child == &parent) return;
    const SWorldHandle resume{child->GetId(), child->GetInstanceGeneration()};
    std::string error; CHECK(CPlayerLifecycleService{}.ReturnToStartMenu(*player, error));
    // Keep this fixture about room occupancy, with no unrelated boss/loot ticks.
    child->SetController(nullptr); child->ClearEntitiesForRestore();
    CHECK(child->GetPlayerCount() == 0 && parent.GetPlayerCount() == 0);
    CHECK(fixture.server.HasMountedWorldForEntrance(entrance_ref));
    auto stale_entrance = entrance_ref; ++stale_entrance.generation;
    CHECK(!fixture.server.HasMountedWorldForEntrance(stale_entrance));
    CHECK(player->MenuResumeWorld() == resume);
    worlds->Tick(31.f);
    child = worlds->FindWorldById(resume.id);
    CHECK(child && child->GetInstanceGeneration() == resume.generation); if (!child) return;
    CHECK(parent.ResolveEntity(entrance_ref) && !parent.ResolveEntity(entrance_ref)->IsMarkedForDes());
    CHECK(player->IsInStartMenu() && !player->GetEntity() && !player->NeedsRespawn());
    CHECK(player->MenuResumeWorld() == resume);
    const auto topology = worlds->CaptureTopology();
    CHECK(topology.mounts.size() == 1);
    if (!topology.mounts.empty()) CHECK(topology.mounts[0].empty_seconds == 0.f);
    CHECK(CPlayerLifecycleService{}.StartFromMenu(*player, fixture.server, error));
    CHECK(player->GetWorld() == child && player->GetEntity() && !player->IsInStartMenu());
    CHECK(child->GetPlayerCount() == 1 && parent.GetPlayerCount() == 0);
    CHECK(worlds->RequestCloseMountedWorld(resume, false));
    worlds->Tick(0.f);
    CHECK(!worlds->FindWorldById(resume.id) && !fixture.server.HasMountedWorldForEntrance(entrance_ref));
    CHECK(player->GetWorld() == &parent);
}

TEST(StartMenuLegacyMigrationOnlySynthesizesMissingSandboxProgressForVersionOne)
{
    for (const int version : {1, 2})
    {
        CServerTestAccess fixture; auto& world = fixture.World(); auto* player = fixture.Player(world);
        world.SetController(CreateWorldController(world_controller_keys::sandbox));
        CHECK(player->HasIsolatedProgress());
        const auto path = Session().directory / ("menu-legacy-sandbox-v" + std::to_string(version) + ".json");
        std::string error; CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
        auto data = LoadJsonFile(path, error); CHECK(data); if (!data) return;
        auto* section = json_object_get(json_object_get(data.get(), "sections"), "players");
        json_object_set_new(section, "version", json_integer(version));
        auto* saved = json_array_get(MenuSavedPlayers(data.get()), 0);
        RemoveMenuSnapshotFields(saved); json_object_del(saved, "isolated_progress"); json_object_del(saved, "legacy_progress_scope");
        CHECK(WriteJsonAtomically(path, data.get(), error));
        CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error) == (version == 1));
        player = fixture.server.GetNetworkModule()->FindPlayerById(1); CHECK(player); if (!player) return;
        CHECK(player->GetEntity() && player->HasIsolatedProgress() && !player->IsInStartMenu());
    }
}

TEST(StartMenuSnapshotRejectsInvalidResumeHandlesAndContradictoryState)
{
    CServerTestAccess fixture; auto& world = fixture.World(); auto* player = fixture.Player(world);
    player->m_cp_stack = {{70001, 1, 3}, {70002, 2, 0}};
    const SWorldHandle resume{world.GetId(), world.GetInstanceGeneration()};
    std::string error; CHECK(CPlayerLifecycleService{}.ReturnToStartMenu(*player, error));
    const auto path = Session().directory / "menu-invalid-snapshot.json";
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    auto original = LoadJsonFile(path, error); CHECK(original); if (!original) return;
    for (int invalid = 0; invalid < 7; ++invalid)
    {
        CJsonOwner data(json_deep_copy(original.get()));
        auto* saved = json_array_get(MenuSavedPlayers(data.get()), 0); CSnapshotWriter writer(saved);
        switch (invalid)
        {
        case 0: writer.UInt64("menu_resume_world_generation", resume.generation + 1); break;
        case 1: writer.Field("menu_resume_world_id", UINT32_MAX - 1); break;
        case 2: writer.Field("in_start_menu", false); break;
        case 3: writer.Field("in_start_menu", "true"); break;
        case 4: writer.Field("menu_resume_world_generation", "not-a-generation"); break;
        case 5: writer.UInt64("menu_resume_world_generation", 0); writer.Field("menu_resume_after_death", true); break;
        case 6: writer.Node("npc_inventory", json_object()); break;
        }
        CHECK(WriteJsonAtomically(path, data.get(), error));
        error.clear(); CHECK(!CHotReloadSnapshotService::Restore(fixture.server, path, error)); CHECK(!error.empty());
        // Failed restore rolls back to the existing menu session, including CP.
        player = fixture.server.GetNetworkModule()->FindPlayerById(1); CHECK(player); if (!player) return;
        CHECK(player->IsInStartMenu() && !player->GetEntity() && !player->NeedsRespawn());
        CHECK(player->MenuResumeWorld() == resume); CheckMenuCheckpointStack(*player, 0);
    }
}

TEST(StartMenuStaleResumeGenerationFallsBackWithoutApplyingOldCheckpoints)
{
    CServerTestAccess fixture; auto& main = fixture.World(); auto* player = fixture.Player(main);
    auto* other = fixture.server.GetWorldModule()->CreateWorld("data/maps/test.tmj", world_controller_keys::open);
    CHECK(other); if (!other) return;
    other->SetController(nullptr); other->ClearEntitiesForRestore();
    std::string error; CHECK(CPlayerLifecycleService{}.ReturnToStartMenu(*player, error));
    CHECK(player->RestoreStartMenuState(true, {other->GetId(), other->GetInstanceGeneration() + 1}, false));
    player->m_cp_stack = {{70001, 1, 3}, {70002, 2, 0}};
    CHECK(CPlayerLifecycleService{}.StartFromMenu(*player, fixture.server, error));
    CHECK(player->GetWorld() == &main && player->GetEntity() && !player->IsInStartMenu());
    CHECK(player->m_cp_stack.empty());
}

TEST(StartMenuWorldDeletionClearsCpAndSandboxScopeAndRemainsInMenu)
{
    CServerTestAccess fixture; auto& main = fixture.World(); auto* player = fixture.Player(main);
    auto* worlds = fixture.server.GetWorldModule();
    auto* sandbox = worlds->CreateWorld("data/maps/test.tmj", world_controller_keys::sandbox);
    CHECK(sandbox); if (!sandbox) return;
    CHECK(main.TransferPlayerEntityToWorld(*player, *sandbox, florrbt::Vector2f{1000.f, 1000.f}));
    CHECK(player->HasIsolatedProgress()); const auto scope = player->GetProgressAccountName();
    const auto deleted_id = sandbox->GetId();
    player->m_cp_stack = {{70001, 1, 3}, {70002, 2, 0}};
    std::string error; CHECK(CPlayerLifecycleService{}.ReturnToStartMenu(*player, error));
    CHECK(worlds->DestroyWorldById(deleted_id));
    CHECK(!worlds->FindWorldById(deleted_id));
    CHECK(player->IsInStartMenu() && !player->GetEntity() && !player->NeedsRespawn() && player->m_cp_stack.empty());
    CHECK(!player->HasIsolatedProgress() && player->GetInventoryAccountName() == player->GetAccountName());
    SPlayerAccount discarded; CHECK(!CAccountDataStore::CaptureSandboxAccount(scope, discarded));
    const auto path = Session().directory / "menu-after-world-deleted.json";
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    player = fixture.server.GetNetworkModule()->FindPlayerById(1); CHECK(player); if (!player) return;
    CHECK(player->IsInStartMenu() && !player->GetEntity() && !player->NeedsRespawn());
    CHECK(CPlayerLifecycleService{}.StartFromMenu(*player, fixture.server, error));
    CHECK(player->GetEntity() && player->GetWorld() == fixture.server.GetMainWorld());
    CHECK(player->m_cp_stack.empty());
}

TEST(StartMenuReconnectWithoutBodyRetainsNonMenuWorld)
{
    CServerTestAccess fixture;
    auto* room = fixture.server.GetWorldModule()->CreateRoomWorld("data/maps/test.tmj", world_controller_keys::open, 7802);
    CHECK(room); if (!room) return;
    room->SetController(nullptr); room->ClearEntitiesForRestore();
    const auto checkpoint = CServerTestAccess::SetMenuCheckpoints(*room);
    auto* player = fixture.Player(*room); player->m_cp_stack = {{70001, 1, 3}, {70002, 2, 2}};
    player->DetachSocket(); player->GetEntity()->MarkForDestroy(); room->FlushEntityRemovals();
    CHECK(!player->GetEntity() && !player->IsInStartMenu() && player->GetWorld() == room);
    std::string error; CHECK(CPlayerLifecycleService{}.StartFromMenu(*player, fixture.server, error));
    CHECK(player->GetWorld() == room && player->GetEntity()); if (!player->GetEntity()) return;
    CHECK(CheckpointContainsPoint(checkpoint, player->GetEntity()->Pos().x, player->GetEntity()->Pos().y));
    CheckMenuCheckpointStack(*player, 1);
}

TEST(OwnedPetalSnapshotFlagIsRecipientScopedEvenWithinOneSharedBuildBatch)
{
    CServerTestAccess fixture; auto& world = fixture.World();
    auto* first = fixture.Player(world, 1); auto* second = fixture.Player(world, 2);
    auto* first_flower = dynamic_cast<CFlower*>(first->GetEntity());
    auto* second_flower = dynamic_cast<CFlower*>(second->GetEntity());
    CHECK(first_flower && second_flower); if (!first_flower || !second_flower) return;
    auto make_petal = [&](CFlower* owner, bool detached) {
        auto petal = FindPetalPrototype(EPetalType::Basic)->m_factory(owner, 0, ERarity::Common);
        petal->InitializeRarity(ERarity::Common); petal->m_detach_from_slot = detached;
        return world.InsertEntity(std::move(petal))->Id();
    };
    const auto first_id = make_petal(first_flower, false), second_id = make_petal(second_flower, false);
    const auto detached_id = make_petal(first_flower, true);
    const auto flag = static_cast<std::uint16_t>(ServerEntityFlag::OwnedPetal);
    CHECK(flag == (1u << 11));
    CSnapshotService service;
    auto verify = [&](const CSnapshotService::SBuildResult& result, int owned_id) {
        for (const auto id : {first_id, second_id, detached_id})
        {
            const auto found = std::find_if(result.message.entities.begin(), result.message.entities.end(),
                [&](const auto& snap) { return snap.entity_id == id; });
            CHECK(found != result.message.entities.end()); if (found == result.message.entities.end()) continue;
            CHECK(((found->flags & flag) != 0) == (id == owned_id));
        }
    };
    // Both orders exercise reuse of a cached petal built for a different owner.
    for (const bool reverse : {false, true})
    {
        CSnapshotService::CBuildBatch batch;
        auto* a = reverse ? second : first; auto* b = reverse ? first : second;
        CSnapshotService::SBuildResult first_result, second_result, repeated;
        CHECK(service.BuildSnapshot(*a, 72, first_result, batch));
        CHECK(service.BuildSnapshot(*b, 72, second_result, batch));
        CHECK(service.BuildSnapshot(*a, 72, repeated, batch));
        verify(first_result, reverse ? second_id : first_id);
        verify(second_result, reverse ? first_id : second_id);
        verify(repeated, reverse ? second_id : first_id);
    }
}

TEST(StartMenuNetworkModeEightReturnsResultSixInventoryAndKeepsCheckpoints)
{
    CServerTestAccess fixture; auto& world = fixture.World(); auto* player = fixture.Player(world);
    player->m_cp_stack = {{70001, 1, 3}, {70002, 2, 0}};
    const auto body = player->GetEntity()->GetHandle(); const auto session = player->SessionGeneration();
    const SWorldHandle resume{world.GetId(), world.GetInstanceGeneration()};
    const auto inventory = CAccountDataStore::GetInventory(player->GetInventoryAccountName());
    CServerTestAccess::PrimeMenuSceneState(fixture, *player);
    const auto packet = CServerTestAccess::MenuAuthPacket(ClientAuthRequest::Mode::ReturnToMenu);
    CHECK(packet.size() > 8 && packet[1] == 8);
    // An incomplete network read must not commit a departure or discard bytes.
    CHECK(CServerTestAccess::ProcessMenuInput(fixture, *player, {packet.begin(), packet.begin() + 7}));
    CHECK(player->GetEntity() && player->GetEntity()->GetHandle() == body && !player->IsInStartMenu());
    CHECK(player->m_receive_buffer.size() == 7);
    CHECK(CServerTestAccess::ProcessMenuInput(fixture, *player, {packet.begin() + 7, packet.end()}));
    CHECK(player->m_receive_buffer.empty());
    CHECK(player->IsAuthenticated() && player->IsConnected() && player->IsInStartMenu() && !player->GetEntity());
    CHECK(player->MenuResumeWorld() == resume && player->SessionGeneration() == session);
    CHECK(CServerTestAccess::MenuSceneStateCleared(fixture, *player));
    CheckMenuCheckpointStack(*player, 0);
    const auto messages = CServerTestAccess::QueuedMessages(*player);
    CHECK(messages.size() == 2); if (messages.size() != 2) return;
    CHECK(messages[0].type == ServerMessage::Type::AuthResult && messages[0].auth_result_code == EAuthResultCode::ReturnedToMenu);
    CHECK(messages[0].auth_result_code && static_cast<std::uint8_t>(*messages[0].auth_result_code) == 6);
    CHECK(messages[1].type == ServerMessage::Type::Inventory && messages[1].inventory == inventory);
    CHECK(messages[1].inventory_scope == player->GetInventoryAccountName() && messages[1].inventory_actor_scope.empty());
    CHECK(std::none_of(messages.begin(), messages.end(), [](const auto& msg) {
        return msg.type == ServerMessage::Type::Snapshot || msg.type == ServerMessage::Type::Welcome || msg.type == ServerMessage::Type::OwnerState;
    }));
}

TEST(StartMenuNetworkEnterGameDoesNotAuthenticateAgainOrEraseZeroCountCp)
{
    CServerTestAccess fixture; auto& world = fixture.World();
    const auto checkpoint = CServerTestAccess::SetMenuCheckpoints(world);
    auto* player = fixture.Player(world); player->m_cp_stack = {{70001, 1, 3}, {70002, 2, 0}};
    player->m_cp_check_phase = 6; player->SetRecoveryDeviceId(std::string(32, 'a'));
    const auto session = player->SessionGeneration();
    CHECK(CServerTestAccess::ProcessMenuInput(fixture, *player, CServerTestAccess::MenuAuthPacket(ClientAuthRequest::Mode::ReturnToMenu)));
    player->m_send_buffer.clear(); player->m_send_offset = 0;
    const auto enter = CServerTestAccess::MenuAuthPacket(ClientAuthRequest::Mode::EnterGame);
    CHECK(CServerTestAccess::ProcessMenuInput(fixture, *player, enter));
    CHECK(fixture.server.GetNetworkModule()->FindPlayerById(player->GetId()) == player);
    CHECK(player->GetWorld() == &world && player->GetEntity() && !player->IsInStartMenu());
    if (!player->GetEntity()) return;
    CHECK(player->SessionGeneration() == session && player->RecoveryDeviceId() == std::string(32, 'a'));
    CheckMenuCheckpointStack(*player, 0); CHECK(player->m_cp_check_phase == 6);
    CHECK(CheckpointContainsPoint(checkpoint, player->GetEntity()->Pos().x, player->GetEntity()->Pos().y));
    const auto messages = CServerTestAccess::QueuedMessages(*player);
    CHECK(std::any_of(messages.begin(), messages.end(), [](const auto& msg) {
        return msg.type == ServerMessage::Type::AuthResult && msg.auth_result_code == EAuthResultCode::Authenticated;
    }));
    CHECK(std::any_of(messages.begin(), messages.end(), [](const auto& msg) { return msg.type == ServerMessage::Type::Welcome; }));
    const auto body = player->GetEntity()->GetHandle();
    player->m_send_buffer.clear(); player->m_send_offset = 0;
    CHECK(CServerTestAccess::ProcessMenuInput(fixture, *player, enter));
    CHECK(player->GetEntity() && player->GetEntity()->GetHandle() == body);
    CheckMenuCheckpointStack(*player, 0);
    const auto duplicate = CServerTestAccess::QueuedMessages(*player);
    CHECK(duplicate.size() == 1 && duplicate[0].type == ServerMessage::Type::AuthResult && duplicate[0].auth_result_code == EAuthResultCode::Failed);
}

TEST(StartMenuGardenSelectionClearsSavedLocationAndWaitsForExplicitEntry)
{
    CServerTestAccess fixture;
    auto& garden = fixture.World();
    CHECK(garden.GetMapName() == "garden");
    const auto garden_checkpoint = CServerTestAccess::SetMenuCheckpoints(garden);
    auto* source = fixture.server.GetWorldModule()->CreateWorld("data/maps/test.tmj", world_controller_keys::open);
    CHECK(source != nullptr);
    if (!source) return;
    auto* player = fixture.Player(*source);
    player->m_cp_stack = {{70001, 1, 3}, {70002, 2, 0}};
    const auto session = player->SessionGeneration();
    const auto inventory = CAccountDataStore::GetInventory(player->GetAccountName());
    CHECK(CServerTestAccess::ProcessMenuInput(fixture, *player,
        CServerTestAccess::MenuAuthPacket(ClientAuthRequest::Mode::ReturnToMenu)));
    const SWorldHandle original{source->GetId(), source->GetInstanceGeneration()};
    CHECK(player->MenuResumeWorld() == original);
    CheckMenuCheckpointStack(*player, 0);
    player->m_send_buffer.clear(); player->m_send_offset = 0;

    const auto select = CServerTestAccess::MenuAuthPacket(ClientAuthRequest::Mode::SelectGarden);
    CHECK(select.size() > 8 && select[1] == 9);
    CHECK(CServerTestAccess::ProcessMenuInput(fixture, *player, {select.begin(), select.begin() + 7}));
    CheckMenuCheckpointStack(*player, 0);
    CHECK(CServerTestAccess::ProcessMenuInput(fixture, *player, {select.begin() + 7, select.end()}));
    CHECK(player->IsInStartMenu() && !player->GetEntity() && !player->NeedsRespawn());
    CHECK(player->m_cp_stack.empty());
    const SWorldHandle selected{garden.GetId(), garden.GetInstanceGeneration()};
    CHECK(player->MenuResumeWorld() == selected && !player->MenuResumeAfterDeath());
    CHECK(player->SessionGeneration() == session);
    CHECK(CAccountDataStore::GetInventory(player->GetAccountName()) == inventory);
    const auto messages = CServerTestAccess::QueuedMessages(*player);
    CHECK(!messages.empty() && messages[0].type == ServerMessage::Type::AuthResult &&
          messages[0].auth_result_code == EAuthResultCode::ReturnedToMenu);
    CHECK(std::any_of(messages.begin(), messages.end(), [](const auto& msg) {
        return msg.type == ServerMessage::Type::Inventory;
    }));
    CHECK(std::none_of(messages.begin(), messages.end(), [](const auto& msg) {
        return msg.type == ServerMessage::Type::Welcome || msg.type == ServerMessage::Type::Snapshot;
    }));
    CHECK(CServerTestAccess::ProcessMenuInput(fixture, *player, select));
    CHECK(!player->GetEntity() && player->MenuResumeWorld() == selected && player->m_cp_stack.empty());

    CHECK(CServerTestAccess::ProcessMenuInput(fixture, *player,
        CServerTestAccess::MenuAuthPacket(ClientAuthRequest::Mode::EnterGame)));
    CHECK(player->GetWorld() == &garden && player->GetEntity() && !player->IsInStartMenu());
    CHECK(player->m_cp_stack.empty());
    if (player->GetEntity())
        CHECK(!CheckpointContainsPoint(garden_checkpoint, player->GetEntity()->Pos().x, player->GetEntity()->Pos().y));
}

TEST(StartMenuGardenSelectionRejectsUnauthenticatedLiveWrongAccountAndRestrictedPlayers)
{
    CServerTestAccess fixture;
    auto* source = fixture.server.GetWorldModule()->CreateWorld("data/maps/test.tmj", world_controller_keys::open);
    CHECK(source != nullptr);
    if (!source) return;
    auto* player = fixture.Player(*source);
    const auto body = player->GetEntity()->GetHandle();
    player->m_cp_stack = {{70001, 1, 3}, {70002, 2, 0}};
    const auto select = CServerTestAccess::MenuAuthPacket(ClientAuthRequest::Mode::SelectGarden);
    CHECK(CServerTestAccess::ProcessMenuInput(fixture, *player, select));
    CHECK(player->GetEntity() && player->GetEntity()->GetHandle() == body);
    CheckMenuCheckpointStack(*player, 0);

    std::string error;
    CPlayerLifecycleService lifecycle;
    CHECK(lifecycle.ReturnToStartMenu(*player, error));
    const auto saved = player->MenuResumeWorld();
    CHECK(CServerTestAccess::ProcessMenuInput(fixture, *player,
        CServerTestAccess::MenuAuthPacket(ClientAuthRequest::Mode::SelectGarden, "another-account")));
    CHECK(player->MenuResumeWorld() == saved);
    CheckMenuCheckpointStack(*player, 0);

    player->RestrictWorldStay({source->GetId(), source->GetInstanceGeneration()}, 60.f);
    CHECK(!lifecycle.SelectGardenFromMenu(*player, fixture.server, error));
    CHECK(player->MenuResumeWorld() == saved);
    CheckMenuCheckpointStack(*player, 0);
    player->TickTimeout(61.f);
    error.clear();
    CHECK(lifecycle.SelectGardenFromMenu(*player, fixture.server, error));
    CHECK(error.empty() && player->m_cp_stack.empty());

    CPlayer anonymous(sf::TcpSocket{}, 123, "anonymous-menu");
    anonymous.SetVersionVerified(true);
    const auto anonymous_select = CServerTestAccess::MenuAuthPacket(ClientAuthRequest::Mode::SelectGarden, "anonymous-menu");
    CHECK(CServerTestAccess::ProcessMenuInput(fixture, anonymous, anonymous_select));
    CHECK(!anonymous.IsAuthenticated() && !anonymous.GetEntity() && !anonymous.MenuResumeWorld().generation);
    const auto reply = CServerTestAccess::QueuedMessages(anonymous);
    CHECK(!reply.empty() && reply.back().type == ServerMessage::Type::AuthResult &&
          reply.back().auth_result_code == EAuthResultCode::Failed);
}

TEST(StartMenuNetworkConfirmationFailureDetachesSafelyAndReconnectRestoresCp)
{
    for (const bool allow_auth_only : {false, true})
    {
        CServerTestAccess fixture; auto& world = fixture.World();
        const auto checkpoint = CServerTestAccess::SetMenuCheckpoints(world);
        auto* player = fixture.Player(world); const auto id = player->GetId(); const auto session = player->SessionGeneration();
        player->m_cp_stack = {{70001, 1, 3}, {70002, 2, 0}};
        const auto confirmation_size = CServerTestAccess::MenuConfirmationSize(fixture, *player);
        CHECK(confirmation_size > 1);
        auto packet = CServerTestAccess::MenuAuthPacket(ClientAuthRequest::Mode::ReturnToMenu);
        const auto trailing_enter = CServerTestAccess::MenuAuthPacket(ClientAuthRequest::Mode::EnterGame);
        packet.insert(packet.end(), trailing_enter.begin(), trailing_enter.end());
        {
            struct CSendLimitRestore {
                decltype(game_config::network_max_send_buffer_size) value;
                ~CSendLimitRestore() { game_config::network_max_send_buffer_size = value; }
            } restore{game_config::network_max_send_buffer_size};
            game_config::network_max_send_buffer_size = allow_auth_only ? confirmation_size : 1;
            // Both auth-result admission failure and inventory admission failure
            // clear buffers during the handler. The parser must not erase twice
            // or run the trailing EnterGame after DetachSocket clears it.
            CHECK(CServerTestAccess::ProcessMenuInput(fixture, *player, packet));
        }
        CHECK(!player->IsConnected() && player->IsAuthenticated() && player->IsInStartMenu() && !player->GetEntity());
        CHECK(!player->NeedsRespawn() && player->m_receive_buffer.empty() && player->m_send_buffer.empty());
        CHECK(fixture.server.GetNetworkModule()->FindPlayerById(id) == player);
        CheckMenuCheckpointStack(*player, 0);
        auto pending = std::make_unique<CPlayer>(sf::TcpSocket{}, 2, "runtime-player");
        auto* incoming = pending.get(); CHECK(fixture.server.GetNetworkModule()->InsertRestoredPlayer(std::move(pending)));
        CHECK(CServerTestAccess::CompleteMenuAccountReconnect(fixture, *incoming));
        CHECK(fixture.server.GetNetworkModule()->FindPlayerById(id) == player);
        CHECK(fixture.server.GetNetworkModule()->FindPlayerById(2) == nullptr);
        CHECK(player->SessionGeneration() == session && player->IsInStartMenu() && !player->NeedsRespawn());
        CheckMenuCheckpointStack(*player, 0);
        // The reconnect flush uses an intentionally disconnected offline socket;
        // a fresh fixture socket models the next transport becoming available.
        player->AttachSocket(sf::TcpSocket{});
        CHECK(CServerTestAccess::ProcessMenuInput(fixture, *player, CServerTestAccess::MenuAuthPacket(ClientAuthRequest::Mode::EnterGame)));
        CHECK(player->GetWorld() == &world && player->GetEntity()); if (!player->GetEntity()) return;
        CHECK(CheckpointContainsPoint(checkpoint, player->GetEntity()->Pos().x, player->GetEntity()->Pos().y));
        CheckMenuCheckpointStack(*player, 0);
    }
}

TEST(StartMenuNetworkAccountOnlyReconnectReusesSamePlayerScopeAndSession)
{
    for (const bool already_in_menu : {false, true})
    {
        CServerTestAccess fixture; auto& world = fixture.World(); auto* player = fixture.Player(world);
        world.SetController(CreateWorldController(world_controller_keys::sandbox));
        CHECK(player->HasIsolatedProgress());
        const auto id = player->GetId(); const auto session = player->SessionGeneration();
        const auto scope = player->GetProgressAccountName(); const auto body = player->GetEntity()->GetHandle();
        const auto inventory = CAccountDataStore::GetInventory(scope);
        const SWorldHandle resume{world.GetId(), world.GetInstanceGeneration()};
        player->m_cp_stack = {{70001, 1, 3}, {70002, 2, 0}}; player->SetRecoveryDeviceId(std::string(32, 'b'));
        if (already_in_menu)
            CHECK(CServerTestAccess::ProcessMenuInput(fixture, *player, CServerTestAccess::MenuAuthPacket(ClientAuthRequest::Mode::ReturnToMenu)));
        player->DetachSocket();
        auto pending = std::make_unique<CPlayer>(sf::TcpSocket{}, 2, "runtime-player");
        pending->SetRemoteAddress("192.0.2.42"); auto* incoming = pending.get();
        CHECK(fixture.server.GetNetworkModule()->InsertRestoredPlayer(std::move(pending)));
        CHECK(CServerTestAccess::CompleteMenuAccountReconnect(fixture, *incoming));
        CHECK(fixture.server.GetNetworkModule()->GetPlayers().size() == 1);
        CHECK(fixture.server.GetNetworkModule()->FindPlayerById(id) == player && !fixture.server.GetNetworkModule()->FindPlayerById(2));
        CHECK(player->SessionGeneration() == session && player->RecoveryDeviceId() == std::string(32, 'b'));
        CHECK(player->GetRemoteAddress() == "192.0.2.42" && player->IsInStartMenu() && !player->GetEntity());
        CHECK(!player->NeedsRespawn() && player->MenuResumeWorld() == resume && player->HasIsolatedProgress());
        CHECK(player->GetProgressAccountName() == scope && CAccountDataStore::GetInventory(scope) == inventory);
        CheckMenuCheckpointStack(*player, 0);
        world.FlushEntityRemovals(); CHECK(!world.ResolveEntity(body));
    }
}
