#include "support/server_fixture.h"

using namespace runtime_test;

TEST(SandboxReentryUsesFreshInventoryIdentityAndReloadPreservesIt)
{
    CServerTestAccess fixture;
    auto& world = fixture.World(); auto* player = fixture.Player(world);
    world.SetController(CreateWorldController(world_controller_keys::sandbox));
    const auto old_scope = player->GetInventoryAccountName();
    const auto type = static_cast<uint8_t>(EPetalType::Basic), rarity = static_cast<uint8_t>(ERarity::Common);
    CAccountDataStore::AddItem(old_scope, type, rarity, 5);
    auto delayed = CServerTestAccess::EconomyRequest(fixture, *player, EEconomyOperation::Craft);
    delayed.petal_type = type; delayed.rarity = rarity; delayed.count = 5;
    world.SetController(CreateWorldController(world_controller_keys::open));
    world.SetController(CreateWorldController(world_controller_keys::sandbox));
    const auto next_scope = player->GetInventoryAccountName();
    CHECK(next_scope != old_scope);
    const auto before = CAccountDataStore::GetInventory(next_scope);
    CServerTestAccess::SendEconomy(fixture, *player, delayed);
    CHECK(CAccountDataStore::GetInventory(next_scope) == before);
    SEconomyReceipt receipt; CHECK(!CAccountDataStore::FindEconomyReceipt(next_scope, delayed.context.request_id, receipt));
    std::string error;
    const auto path = Session().directory / "sandbox-instance-identity.json";
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    player = fixture.server.GetNetworkModule()->FindPlayerById(1);
    CHECK(player && player->GetInventoryAccountName() == next_scope);
    if (player) CHECK(CAccountDataStore::GetInventory(player->GetInventoryAccountName()) == before);
}

TEST(PvpRolesRejectOverlappingTeamsOverflowAndReusedSessions)
{
    CControllerParams params;
    for (const auto* value : {"1", "255", "2147483647"})
    {
        params.Set("start_team", value);
        CHECK(!CreateWorldController(world_controller_keys::pvp, params));
    }
    params.Set("start_team", "2"); params.Set("spectator_team", "3");
    CHECK(!CreateWorldController(world_controller_keys::pvp, params));
    params.Set("spectator_team", "200");
    CServerTestAccess fixture; auto& world = fixture.World();
    world.SetController(CreateWorldController(world_controller_keys::pvp, params));
    auto* controller = dynamic_cast<CAntHelPvpController*>(world.GetController());
    CHECK(controller); if (!controller) return;
    auto* first = fixture.Player(world, 1); auto* second = fixture.Player(world, 2); auto* spectator = fixture.Player(world, 3);
    for (auto* player : {first, second, spectator}) controller->OnPlayerArrivalCommitted(world, *player);
    CHECK(controller->HasMatchTeam(*first) && controller->HasMatchTeam(*second));
    CHECK(!controller->HasMatchTeam(*spectator) && controller->PlayerTeam(3) == 200);
    CPlayer reused(sf::TcpSocket{}, 1, "runtime-player"); reused.Authenticate("runtime-player");
    CHECK(!controller->HasMatchTeam(reused));
    auto saved = MakeJsonObject(); CSnapshotWriter writer(saved.get()); controller->CaptureSnapshot(writer);
    CAntHelPvpController restored(params); std::string error;
    CHECK(restored.RestoreSnapshot(CSnapshotReader(saved.get()), controller->SnapshotVersion(), error));
    CHECK(restored.HasMatchTeam(*first) && !restored.HasMatchTeam(*spectator) && !restored.HasMatchTeam(reused));
    json_object_set_new(saved.get(), "player_role_3", json_integer(1));
    CHECK(!restored.RestoreSnapshot(CSnapshotReader(saved.get()), controller->SnapshotVersion(), error));
}

TEST(AntennaeTalentUsesCurrentDefinitionWithoutReplacingStaticIdentity)
{
    auto& talents = AntennaeTalents();
    auto* identity = &talents.back();
    const float old_value = game_config::default_antennae_horizon_ultra;
    game_config::default_antennae_horizon_ultra = 23.f;
    CAntennaeBehavior behavior;
    auto stats = EmptyFlowerStats(); STalentContext context; context.flower_stats = &stats;
    talents.back().Apply(ETalentEvent::RebuildFlowerStats, context);
    CHECK_NEAR(stats.horizon, behavior.GetStats(ERarity::Ultra).horizon, 0.001f);
    CHECK(&AntennaeTalents().back() == identity);
    stats = EmptyFlowerStats(); talents.front().Apply(ETalentEvent::RebuildFlowerStats, context);
    CHECK_NEAR(stats.horizon, game_config::default_horizon * (1.f + 22.f / 3.f), 0.001f);
    game_config::default_antennae_horizon_ultra = old_value;
}

TEST(WorldTerrainHistorySurvivesControllerReplacementAndSnapshotRestore)
{
    CServerTestAccess fixture;
    auto* world = fixture.server.GetWorldModule()->CreateWorld("data/maps/test.tmj", world_controller_keys::mutable_terrain);
    CHECK(world && world->GetMap() && !world->GetMap()->walls.empty()); if (!world || !world->GetMap()) return;
    const auto id = world->GetId();
    const auto wall = world->GetMap()->walls.front();
    const auto before = world->GetMap()->walls.size();
    world->Terrain().EraseTerrain({wall.center.x, wall.center.y}, 1.f);
    const auto after = world->GetMap()->walls.size();
    CHECK(after < before);
    const auto revision = world->Terrain().Revision();
    struct CWriter final : IPlayerSceneWriter
    {
        size_t tiles = 0, walls = 0;
        bool TerrainTile(std::uint8_t, std::uint16_t, std::uint16_t, std::uint32_t) override { ++tiles; return true; }
        bool RemoveWall(florrbt::Vector2f, florrbt::Vector2f) override { ++walls; return true; }
    } first, second, restored;
    CHECK(world->Terrain().WritePlayerScene(first)); CHECK(first.walls > 0);
    world->SetController(CreateWorldController(world_controller_keys::open));
    CHECK(world->Terrain().Revision() == revision && world->GetMap()->walls.size() == after);
    CHECK(world->Terrain().WritePlayerScene(second));
    CHECK(second.tiles == first.tiles && second.walls == first.walls);
    const auto path = Session().directory / "world-terrain.json";
    std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    world = fixture.server.FindWorldById(id);
    CHECK(world); if (!world) return;
    CHECK(world->Terrain().WritePlayerScene(restored));
    CHECK(world->GetMap()->walls.size() == after && world->Terrain().Revision() == revision);
    CHECK(restored.tiles == first.tiles && restored.walls == first.walls);
    auto invalid = MakeJsonObject(); CSnapshotWriter writer(invalid.get()); world->Terrain().CaptureSnapshot(writer);
    json_object_set_new(invalid.get(), "terrain_dirty", json_pack("[[i,i]]", -1, 0));
    CHECK(!world->Terrain().RestoreSnapshot(CSnapshotReader(invalid.get()), 1, error));
    CHECK(world->GetMap()->walls.size() == after && world->Terrain().Revision() == revision);

    auto legacy = LoadJsonFile(path, error); CHECK(legacy); if (!legacy) return;
    auto* section = json_object_get(json_object_get(legacy.get(), "sections"), "worlds");
    CHECK(json_integer_value(json_object_get(section, "version")) == 2);
    auto* worlds = json_object_get(section, "data");
    for (size_t i = 0; i < json_array_size(worlds); ++i)
    {
        auto* saved = json_array_get(worlds, i);
        if (CSnapshotReader(saved).UInt32("world_id") != id) continue;
        auto* controller = json_object_get(saved, "controller");
        auto* controller_data = json_object_get(controller, "data");
        auto* terrain = json_object_get(saved, "terrain");
        CHECK(json_object_update(controller_data, terrain) == 0);
        json_object_set_new(controller, "type", json_string("world_controller.mutable_terrain"));
        json_object_set_new(controller, "version", json_integer(1));
        json_object_del(saved, "terrain");
    }
    json_object_set_new(section, "version", json_integer(1));
    const auto legacy_path = Session().directory / "legacy-controller-terrain.json";
    CHECK(WriteJsonAtomically(legacy_path, legacy.get(), error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, legacy_path, error));
    world = fixture.server.FindWorldById(id); CHECK(world);
    if (world) CHECK(world->GetMap()->walls.size() == after);
}

TEST(ModePreparationFailurePreservesControllerBodiesAndProgressScopes)
{
    struct CPrevious final : COpenController
    {
        int departures = 0;
        void OnPlayerDepartureCommitted(CGameWorld&, CPlayer&, CEntity*) override { ++departures; }
    };
    struct CRejected final : COpenController
    {
        bool PrepareActivation(CWorldPreparation&, std::string& error) const override
        { error = "测试：准备失败"; return false; }
    };
    CServerTestAccess fixture; auto& world = fixture.World();
    auto previous = std::make_unique<CPrevious>(); auto* original = previous.get();
    CHECK(world.SetController(std::move(previous)));
    auto* player = fixture.Player(world, 1); const auto body = player->GetEntity()->GetHandle();
    const auto scope = player->GetInventoryAccountName();
    const auto rejected = world.SetController(std::make_unique<CRejected>());
    CHECK(!rejected && !rejected.recovering && world.GetController() == original && original->departures == 0);
    CHECK(player->GetEntity()->GetHandle() == body && player->GetInventoryAccountName() == scope);
    auto* missing = fixture.Player(world, 2); missing->Authenticate("missing-progress-record");
    const auto accounts_before = CAccountDataStore::SnapshotAccounts().size();
    const auto bad_scope = world.SetController(CreateWorldController(world_controller_keys::sandbox));
    CHECK(!bad_scope && !world.IsRecovering() && world.GetController() == original && original->departures == 0);
    CHECK(CAccountDataStore::SnapshotAccounts().size() == accounts_before);
    CHECK(!player->HasIsolatedProgress());
    auto* destination = fixture.server.GetWorldModule()->CreateWorld("data/maps/test.tmj", world_controller_keys::sandbox);
    CHECK(destination); if (!destination) return;
    const auto missing_body = missing->GetEntity()->GetHandle();
    CHECK(!world.TransferPlayerEntityToWorld(*missing, *destination, florrbt::Vector2f{1024, 1024}));
    CHECK(missing->GetWorld() == &world && missing->GetEntity()->GetHandle() == missing_body);
    CHECK(original->departures == 0);
    auto* npc = Spawn(*destination, EMobType::MechaFlower);
    CHECK(!fixture.server.GetNetworkModule()->AssignPlayerEntity(missing->GetId(), *destination, npc->Id()));
    CHECK(!npc->IsPlayerControlled() && missing->GetEntity()->GetHandle() == missing_body);
}

TEST(ModeCommitExceptionFreezesRoomAndBlocksSnapshotsAndEconomy)
{
    struct CBroken final : COpenController
    {
        void OnPlayerArrivalCommitted(CGameWorld&, CPlayer&) override { throw std::runtime_error("测试：进入回调失败"); }
    };
    CServerTestAccess fixture; auto& world = fixture.World(); auto* player = fixture.Player(world);
    const auto result = world.SetController(std::make_unique<CBroken>());
    CHECK(!result && result.committed && result.recovering && world.IsRecovering());
    const auto pos = player->GetEntity()->Pos();
    auto* mob = dynamic_cast<CMobBase*>(player->GetEntity()); mob->m_vel = {100, 0};
    world.Tick(1.f); CHECK(player->GetEntity()->Pos() == pos);
    CHECK(!fixture.server.GetNetworkModule()->QueueOwnerStateUpdate(*player));
    const auto inventory = CAccountDataStore::GetInventory(player->GetInventoryAccountName());
    auto request = CServerTestAccess::EconomyRequest(fixture, *player, EEconomyOperation::Craft);
    request.petal_type = static_cast<uint8_t>(EPetalType::Basic); request.rarity = 1; request.count = 5;
    CServerTestAccess::SendEconomy(fixture, *player, request);
    SEconomyReceipt receipt;
    CHECK(CAccountDataStore::FindEconomyReceipt(player->GetInventoryAccountName(), request.context.request_id, receipt));
    CHECK(receipt.outcome == EEconomyOutcome::Forbidden && CAccountDataStore::GetInventory(player->GetInventoryAccountName()) == inventory);
    std::string error;
    CHECK(!CHotReloadSnapshotService::Capture(fixture.server, Session().directory / "recovery-incomplete.json", error));
    CHECK(world.SetController(CreateWorldController(world_controller_keys::open)));
    CHECK(!world.IsRecovering());
}

TEST(CommittedTransferFailureReportsRecoveryWithoutPretendingRollback)
{
    struct CBroken final : COpenController
    {
        void OnPlayerArrivalCommitted(CGameWorld&, CPlayer&) override { throw std::runtime_error("测试：迁移后回调失败"); }
    };
    CServerTestAccess fixture; auto& source = fixture.World(); auto* player = fixture.Player(source);
    auto* destination = fixture.server.GetWorldModule()->CreateWorld("data/maps/test.tmj", world_controller_keys::open);
    CHECK(destination); if (!destination) return;
    CHECK(destination->SetController(std::make_unique<CBroken>()));
    const auto result = source.TransferPlayerEntityToWorld(*player, *destination, florrbt::Vector2f{1024, 1024});
    CHECK(result.committed && result.recovering);
    CHECK(player->GetWorld() == destination && source.IsRecovering() && destination->IsRecovering());
}

TEST(EconomyLoadoutIsAtomicAndNpcRequestsCannotCrossControlScopes)
{
    CServerTestAccess fixture;
    auto& world = fixture.World(); auto* player = fixture.Player(world);
    const auto formal = CAccountDataStore::GetInventory(player->GetAccountName());
    auto* npc = dynamic_cast<CFlower*>(Spawn(world, EMobType::MechaFlower));
    CHECK(npc); if (!npc) return;
    npc->LoadPetalSlot(0, FindPetalPrototype(EPetalType::Basic), ERarity::Common);
    npc->LoadPetalSlot(1, FindPetalPrototype(EPetalType::Rose), ERarity::Common);
    CHECK(fixture.server.GetNetworkModule()->AssignPlayerEntity(player->GetId(), world, npc->Id()));
    auto request = CServerTestAccess::EconomyRequest(fixture, *player, EEconomyOperation::Loadout);
    const auto original = CAccountDataStore::GetSlots(player->GetInventoryAccountName());
    request.primary = original; request.secondary.resize(original.size());
    npc->GetSlots()[0].SpawnCopy(0, npc);
    auto* petal = npc->GetSlots()[0].m_p_petals[0]; CHECK(petal);
    std::swap(request.primary[0], request.primary[1]);
    request.primary.back() = {255, 1, 1};
    CServerTestAccess::SendEconomy(fixture, *player, request);
    CHECK(CAccountDataStore::GetSlots(player->GetInventoryAccountName()) == original);
    CHECK(npc->GetSlots()[0].m_p_petals[0] == petal && petal && !petal->IsMarkedForDes());

    request = CServerTestAccess::EconomyRequest(fixture, *player, EEconomyOperation::Loadout);
    request.primary = original; request.secondary.resize(original.size());
    std::swap(request.primary[0], request.primary[1]);
    npc->GetSlots()[2].SetBanSource(777, true);
    CServerTestAccess::SendEconomy(fixture, *player, request);
    CHECK(CAccountDataStore::GetSlots(player->GetInventoryAccountName()) == request.primary);
    CHECK(npc->GetSlots()[0].m_p_proto->m_type == EPetalType::Rose);
    CHECK(npc->GetSlots()[2].IsBanned());
    CHECK(petal->IsMarkedForDes());
    npc->GetSlots()[0].SpawnCopy(0, npc);
    auto* replacement = npc->GetSlots()[0].m_p_petals[0];
    CServerTestAccess::SendEconomy(fixture, *player, request);
    CHECK(npc->GetSlots()[0].m_p_petals[0] == replacement);

    auto* second = Spawn(world, EMobType::MechaFlower);
    const auto old_scope = player->GetInventoryAccountName();
    CHECK(fixture.server.GetNetworkModule()->AssignPlayerEntity(player->GetId(), world, second->Id()));
    const auto next = CAccountDataStore::GetSlots(player->GetInventoryAccountName());
    CHECK(player->GetInventoryAccountName() != old_scope);
    CServerTestAccess::SendEconomy(fixture, *player, request);
    CHECK(CAccountDataStore::GetSlots(player->GetInventoryAccountName()) == next);
    CHECK(CAccountDataStore::GetInventory(player->GetAccountName()) == formal);
}

TEST(DeathLoadoutPersistsWithoutSpawningAndSameWorldRespawnKeepsScene)
{
    CServerTestAccess fixture; auto& world = fixture.World(); auto* player = fixture.Player(world);
    std::string error;
    CHECK(CAccountDataStore::CommitRegistration("death-loadout", "offline-fixture-hash", "", "127.0.0.1", &error));
    player->Authenticate("death-loadout"); player->RestoreSavedLoadout();
    auto* corpse = dynamic_cast<CPlayerFlower*>(player->GetEntity()); CHECK(corpse); if (!corpse) return;
    const auto type = static_cast<uint8_t>(EPetalType::Rose);
    CAccountDataStore::AddItem(player->GetInventoryAccountName(), type, 1, 3);
    const auto live_actor = CServerTestAccess::EconomyRequest(fixture, *player, EEconomyOperation::Loadout).context.actor_scope;
    corpse->EnterDeathState();
    auto request = CServerTestAccess::EconomyRequest(fixture, *player, EEconomyOperation::Loadout);
    CHECK(!request.context.actor_scope.empty() && request.context.actor_scope == live_actor);
    request.primary = CAccountDataStore::GetSlots(player->GetInventoryAccountName());
    request.primary.resize(corpse->GetSlots().size()); request.secondary.resize(request.primary.size());
    request.primary[0] = {type, 1, 1}; request.secondary[0] = {type, 1, 1};
    CServerTestAccess::SendEconomy(fixture, *player, request);
    SEconomyReceipt receipt;
    CHECK(CAccountDataStore::FindEconomyReceipt(player->GetInventoryAccountName(), request.context.request_id, receipt));
    CHECK(receipt.outcome == EEconomyOutcome::Completed);
    CHECK(corpse->GetSlots()[0].m_p_proto->m_type == EPetalType::Rose);
    const auto inventory = CAccountDataStore::GetInventory(player->GetInventoryAccountName());
    CServerTestAccess::SendEconomy(fixture, *player, request);
    CHECK(CAccountDataStore::GetInventory(player->GetInventoryAccountName()) == inventory);
    for (int i = 0; i < 100; ++i) corpse->Tick(0.05f);
    CHECK(corpse->m_is_dead && corpse->Health() == 0.f);
    for (const auto& slot : corpse->GetSlots())
        for (const auto* petal : slot.m_p_petals) CHECK(!petal);
    CHECK(corpse->ReviveFromYggdrasil(0.5f));
    CHECK(corpse->GetSlots()[0].m_p_proto->m_type == EPetalType::Rose);
    corpse->EnterDeathState();

    player->m_send_buffer.clear(); player->m_send_offset = 0;
    CHECK(CPlayerLifecycleService{}.RespawnPlayer(*player, world, *fixture.server.GetNetworkModule()));
    auto* revived = dynamic_cast<CPlayerFlower*>(player->GetEntity());
    CHECK(revived && revived != corpse && !revived->IsDead()); if (!revived) return;
    CHECK(revived->GetSlots()[0].m_p_proto->m_type == EPetalType::Rose);
    CHECK(CAccountDataStore::GetSecondarySlots(player->GetInventoryAccountName())[0] == request.secondary[0]);
    const auto messages = CServerTestAccess::QueuedMessages(*player);
    CHECK(std::any_of(messages.begin(), messages.end(), [](const auto& msg) { return msg.type == ServerMessage::Type::OwnerState; }));
    CHECK(std::any_of(messages.begin(), messages.end(), [](const auto& msg) { return msg.type == ServerMessage::Type::Inventory; }));
    CHECK(std::none_of(messages.begin(), messages.end(), [](const auto& msg) {
        return msg.type == ServerMessage::Type::Welcome || msg.type == ServerMessage::Type::TerrainDelta ||
            msg.type == ServerMessage::Type::TerrainWallRemove;
    }));
    const auto saved = CAccountDataStore::GetSlots(player->GetInventoryAccountName());
    auto stale = CServerTestAccess::EconomyRequest(fixture, *player, EEconomyOperation::Loadout);
    CHECK(stale.context.actor_scope != live_actor);
    stale.context.actor_scope = live_actor; stale.primary = request.primary; stale.secondary = request.secondary;
    std::swap(stale.primary[0], stale.primary[1]);
    CServerTestAccess::SendEconomy(fixture, *player, stale);
    CHECK(CAccountDataStore::FindEconomyReceipt(player->GetInventoryAccountName(), stale.context.request_id, receipt));
    CHECK(receipt.outcome == EEconomyOutcome::Forbidden);
    CHECK(CAccountDataStore::GetSlots(player->GetInventoryAccountName()) == saved);
}

TEST(DeathLoadoutDoesNotActivateEquipmentAurasBeforeRevival)
{
    CServerTestAccess fixture; auto& world = fixture.World(); auto* player = fixture.Player(world);
    std::string error;
    CHECK(CAccountDataStore::CommitRegistration("death-aura", "offline-fixture-hash", "", "127.0.0.1", &error));
    player->Authenticate("death-aura"); player->RestoreSavedLoadout();
    auto* corpse = dynamic_cast<CPlayerFlower*>(player->GetEntity()); CHECK(corpse); if (!corpse) return;
    corpse->EnterDeathState();
    const auto max_health = corpse->GetFinalStats()->max_health;
    const auto radius = corpse->Radius();
    const auto type = static_cast<uint8_t>(EPetalType::Corruption), rarity = static_cast<uint8_t>(ERarity::Primordial);
    CAccountDataStore::AddItem(player->GetInventoryAccountName(), type, rarity, 1);
    auto request = CServerTestAccess::EconomyRequest(fixture, *player, EEconomyOperation::Loadout);
    request.primary = CAccountDataStore::GetSlots(player->GetInventoryAccountName());
    request.primary.resize(corpse->GetSlots().size()); request.secondary.resize(request.primary.size());
    request.primary[0] = {type, rarity, 1};
    CServerTestAccess::SendEconomy(fixture, *player, request);
    SEconomyReceipt receipt;
    CHECK(CAccountDataStore::FindEconomyReceipt(player->GetInventoryAccountName(), request.context.request_id, receipt));
    CHECK(receipt.outcome == EEconomyOutcome::Completed);
    corpse->RebuildFinalStats();
    for (int i = 0; i < 20; ++i) corpse->Tick(0.05f);
    CHECK(corpse->IsDead() && !corpse->HasState<CCorruptionState>());
    CHECK(corpse->Health() == 0.f && corpse->GetFinalStats()->max_health == max_health && corpse->Radius() == radius);
    CHECK(corpse->ReviveFromYggdrasil(0.5f));
    corpse->Tick(0.05f);
    CHECK(corpse->HasState<CCorruptionState>());
}

TEST(DeathLoadoutStillHonorsControllerLocksAndForbiddenForge)
{
    struct CLocked final : IGameController
    {
        void OnTick(CGameWorld&, float) override {}
        std::string_view SnapshotKey() const override { return "test.death_loadout_locked"; }
        bool LocksPetalLoadout() const override { return true; }
    };
    CServerTestAccess fixture; auto& world = fixture.World(); auto* player = fixture.Player(world);
    auto* corpse = dynamic_cast<CPlayerFlower*>(player->GetEntity()); CHECK(corpse); if (!corpse) return;
    corpse->EnterDeathState();
    auto request = CServerTestAccess::EconomyRequest(fixture, *player, EEconomyOperation::Forge);
    request.petal_type = static_cast<uint8_t>(EPetalType::Basic); request.rarity = static_cast<uint8_t>(ERarity::Super); request.count = 5;
    CServerTestAccess::SendEconomy(fixture, *player, request);
    SEconomyReceipt receipt;
    CHECK(CAccountDataStore::FindEconomyReceipt(player->GetInventoryAccountName(), request.context.request_id, receipt));
    CHECK(receipt.outcome == EEconomyOutcome::Forbidden);
    CHECK(world.SetController(std::make_unique<CLocked>()));
    request = CServerTestAccess::EconomyRequest(fixture, *player, EEconomyOperation::Loadout);
    request.primary.resize(corpse->GetSlots().size()); request.secondary.resize(request.primary.size());
    const auto inventory = CAccountDataStore::GetInventory(player->GetInventoryAccountName());
    CServerTestAccess::SendEconomy(fixture, *player, request);
    CHECK(CAccountDataStore::FindEconomyReceipt(player->GetInventoryAccountName(), request.context.request_id, receipt));
    CHECK(receipt.outcome == EEconomyOutcome::Forbidden);
    CHECK(CAccountDataStore::GetInventory(player->GetInventoryAccountName()) == inventory);
}

TEST(EconomyRepliesWaitForDurableReceiptAndReplayDoesNotConsumeAgain)
{
    CServerTestAccess fixture;
    auto* player = fixture.Player(fixture.World());
    const auto type = static_cast<uint8_t>(EPetalType::Basic), rarity = static_cast<uint8_t>(ERarity::Common);
    CAccountDataStore::AddItem(player->GetInventoryAccountName(), type, rarity, 10);
    CHECK(CAccountDataStore::Flush());
    auto request = CServerTestAccess::EconomyRequest(fixture, *player, EEconomyOperation::Craft);
    request.petal_type = type; request.rarity = rarity; request.count = 5;
    {
        CAccountDataStore::CSaveBatch hold;
        CServerTestAccess::SendEconomy(fixture, *player, request, false);
        const auto messages = CServerTestAccess::QueuedMessages(*player);
        CHECK(std::none_of(messages.begin(), messages.end(), [](const auto& msg) {
            return msg.type == ServerMessage::Type::EconomyResult;
        }));
    }
    const auto after = CAccountDataStore::GetInventory(player->GetInventoryAccountName());
    CHECK(CAccountDataStore::Flush());
    CServerTestAccess::SendEconomy(fixture, *player, request);
    const auto messages = CServerTestAccess::QueuedMessages(*player);
    CHECK(std::any_of(messages.begin(), messages.end(), [&](const auto& msg) {
        return msg.type == ServerMessage::Type::EconomyResult && msg.economy_request_id == request.context.request_id &&
               msg.economy_recorded && msg.economy_outcome == EEconomyOutcome::Completed;
    }));
    CServerTestAccess::SendEconomy(fixture, *player, request);
    CHECK(CAccountDataStore::GetInventory(player->GetInventoryAccountName()) == after);
}

TEST(MobInfoNetworkRequiresUnlockAndHandlesFragmentedRequests)
{
    CServerTestAccess fixture; auto* player = fixture.Player(fixture.World());
    const auto type = static_cast<uint8_t>(EMobType::Cactus);
    const auto rarity = static_cast<uint8_t>(ERarity::Common);
    const std::vector<uint8_t> request{0xf6, 17, 0, 0, 0, type, 0, rarity};
    player->m_send_buffer.clear(); player->m_send_offset = 0;
    CServerTestAccess::SendMobInfo(fixture, *player, {request.begin(), request.begin() + 3});
    CHECK(CServerTestAccess::QueuedMessages(*player).empty());
    CServerTestAccess::SendMobInfo(fixture, *player, {request.begin() + 3, request.end()});
    auto messages = CServerTestAccess::QueuedMessages(*player);
    CHECK(messages.size() == 1); if (messages.size() != 1) return;
    CJsonOwner payload(json_loads(messages[0].service_payload.c_str(), 0, nullptr));
    CHECK(messages[0].type == ServerMessage::Type::MobInfo);
    CHECK(!json_is_true(json_object_get(payload.get(), "available")));
    CHECK(!json_object_get(payload.get(), "stats"));
    // Expensive 不进入图鉴：必须由同列实际击杀解锁。
    player->LoadCodex({{type, static_cast<uint8_t>(ERarity::Common), 1}});
    const auto before = fixture.World().GetEntityCount();
    player->m_send_buffer.clear(); player->m_send_offset = 0;
    CServerTestAccess::SendMobInfo(fixture, *player, request);
    messages = CServerTestAccess::QueuedMessages(*player); CHECK(messages.size() == 1);
    if (messages.size() != 1) return;
    payload.reset(json_loads(messages[0].service_payload.c_str(), 0, nullptr));
    CHECK(json_is_true(json_object_get(payload.get(), "available")));
    CHECK(json_integer_value(json_object_get(payload.get(), "requestId")) == 17);
    const auto* stats = json_object_get(payload.get(), "stats");
    CHECK_NEAR(json_number_value(json_object_get(stats, "health")), 35, .0001);
    CHECK_NEAR(json_number_value(json_object_get(stats, "healthMax")), 52.5, .0001);
    CHECK(fixture.World().GetEntityCount() == before);
}
