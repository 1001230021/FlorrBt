#include "support/server_fixture.h"

using namespace runtime_test;

TEST(SandboxTransferIsolatesProgressAndRestoresStableIdentity)
{
    CServerTestAccess fixture;
    auto& source = fixture.World();
    auto* sandbox = fixture.server.GetWorldModule()->CreateWorld("data/maps/test.tmj", world_controller_keys::sandbox);
    CHECK(sandbox != nullptr); if (!sandbox) return;
    auto* player = fixture.Player(source);
    const auto identity = player->GetAccountName();
    const auto inventory = CAccountDataStore::GetInventory(identity);
    const auto slots = CAccountDataStore::GetSlots(identity);
    CHECK(source.TransferPlayerEntityToWorld(*player, *sandbox, florrbt::Vector2f{1000, 1000}));
    CHECK(player->GetAccountName() == identity);
    CHECK(player->HasIsolatedProgress());
    const auto scope = player->GetProgressAccountName();
    auto* controller = sandbox->GetController();
    CHECK(controller->HandlePlayerCommand(*sandbox, *player, {"add", "Basic", "Rare", "4"}));
    CHECK(CAccountDataStore::GetInventory(identity) == inventory);
    CHECK(CAccountDataStore::HasItem(scope, static_cast<uint8_t>(EPetalType::Basic), static_cast<uint8_t>(ERarity::Rare), 4));
    CPlayerLifecycleService lifecycle;
    CHECK(lifecycle.SpawnPlayer(*player, *sandbox, EPlayerSpawnReason::Respawn) != nullptr);
    CHECK(player->GetProgressAccountName() == scope);
    CHECK(CAccountDataStore::HasItem(scope, static_cast<uint8_t>(EPetalType::Basic), static_cast<uint8_t>(ERarity::Rare), 4));
    CHECK(sandbox->TransferPlayerEntityToWorld(*player, source, florrbt::Vector2f{1000, 1000}));
    CHECK(!player->HasIsolatedProgress());
    CHECK(player->GetAccountName() == identity);
    CHECK(CAccountDataStore::GetInventory(identity) == inventory);
    CHECK(CAccountDataStore::GetSlots(identity) == slots);
    SPlayerAccount removed; CHECK(!CAccountDataStore::CaptureSandboxAccount(scope, removed));
}

TEST(SandboxPermissionsTargetsAndMalformedCommandsStayScoped)
{
    CServerTestAccess fixture;
    CControllerParams params; params.Set("enable_permission", "true");
    auto* sandbox = fixture.server.GetWorldModule()->CreateWorld("data/maps/test.tmj", world_controller_keys::sandbox, params);
    CHECK(sandbox != nullptr); if (!sandbox) return;
    auto* owner = fixture.Player(fixture.World(), 1);
    auto* member = fixture.Player(fixture.World(), 2);
    auto* outside = fixture.Player(fixture.World(), 3);
    std::string error;
    CHECK(CAccountDataStore::CommitRegistration("boundary-member", "offline-fixture-hash", "", "127.0.0.1", &error));
    CHECK(CAccountDataStore::CommitRegistration("boundary-outside", "offline-fixture-hash", "", "127.0.0.1", &error));
    member->Authenticate("boundary-member"); outside->Authenticate("boundary-outside");
    CHECK(fixture.World().TransferPlayerEntityToWorld(*owner, *sandbox, florrbt::Vector2f{1000, 1000}));
    CHECK(fixture.World().TransferPlayerEntityToWorld(*member, *sandbox, florrbt::Vector2f{1100, 1000}));
    auto* controller = sandbox->GetController();
    const auto before = CAccountDataStore::GetInventory(member->GetProgressAccountName());
    controller->HandlePlayerCommand(*sandbox, *member, {"perm", "boundary-member"});
    controller->HandlePlayerCommand(*sandbox, *member, {"add", "Basic", "Rare", "2"});
    CHECK(CAccountDataStore::GetInventory(member->GetProgressAccountName()) == before);
    controller->HandlePlayerCommand(*sandbox, *owner, {"perm", "boundary-member"});
    controller->HandlePlayerCommand(*sandbox, *member, {"add", "Basic", "Rare", "2"});
    CHECK(CAccountDataStore::GetInventory(member->GetProgressAccountName()) != before);
    const auto position = outside->GetEntity()->Pos();
    controller->HandlePlayerCommand(*sandbox, *owner, {"kill", "boundary-outside"});
    controller->HandlePlayerCommand(*sandbox, *owner, {"tele", "boundary-outside", "0,0"});
    CHECK(!outside->GetEntity()->IsMarkedForDes());
    CHECK(outside->GetEntity()->Pos() == position);
    controller->HandlePlayerCommand(*sandbox, *owner, {"tele"});
    controller->HandlePlayerCommand(*sandbox, *owner, {"add"});
    controller->HandlePlayerCommand(*sandbox, *owner, {"add", "boundary-member", "Basic", "Rare", "3"});
    CHECK(CAccountDataStore::HasItem(member->GetProgressAccountName(), static_cast<uint8_t>(EPetalType::Basic), static_cast<uint8_t>(ERarity::Rare), 5));
    controller->HandlePlayerCommand(*sandbox, *owner, {"add", "Basic", "Rare", "1", "junk"});
    controller->HandlePlayerCommand(*sandbox, *owner, {"tele", "1,2", "junk"});
}

TEST(SandboxSnapshotKeepsTemporaryProgressAndPermissionSessions)
{
    const auto path = Session().directory / "sandbox-boundaries.json";
    std::string error; std::uint32_t world_id = 0;
    SEntityHandle victim_ref, drop_ref;
    {
        CServerTestAccess fixture;
        CControllerParams params; params.Set("enable_permission", "true");
        auto* sandbox = fixture.server.GetWorldModule()->CreateWorld("data/maps/test.tmj", world_controller_keys::sandbox, params);
        CHECK(sandbox != nullptr); if (!sandbox) return; world_id = sandbox->GetId();
        auto* player = fixture.Player(fixture.World());
        CHECK(fixture.World().TransferPlayerEntityToWorld(*player, *sandbox, florrbt::Vector2f{1000, 1000}));
        sandbox->GetController()->HandlePlayerCommand(*sandbox, *player, {"add", "Basic", "Rare", "6"});
        auto* victim = Spawn(*sandbox, EMobType::Rock);
        victim_ref = victim->GetHandle();
        victim->ApplyDamageDirect(std::min(0.01f, victim->Health() * 0.5f), player->GetEntity(), EDamageType::Normal);
        auto* drop = sandbox->InsertEntity(std::make_unique<CDrop>(sandbox, player->GetEntity()->Pos(),
            EPetalType::Basic, ERarity::Rare, static_cast<int>(player->GetId())));
        drop_ref = drop->GetHandle();
        CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    }
    CServerTestAccess restored;
    CHECK(CHotReloadSnapshotService::Restore(restored.server, path, error));
    if (!error.empty()) std::printf("sandbox restore: %s\n", error.c_str());
    auto* player = restored.server.GetNetworkModule()->FindPlayerById(1);
    auto* world = restored.server.FindWorldById(world_id);
    CHECK(player && world); if (!player || !world) return;
    CHECK(player->GetAccountName() == "runtime-player");
    CHECK(player->HasIsolatedProgress());
    auto* victim = dynamic_cast<CMobBase*>(world->ResolveEntity(victim_ref));
    auto* drop = dynamic_cast<CDrop*>(world->ResolveEntity(drop_ref));
    CHECK(victim && drop); if (!victim || !drop) return;
    CHECK(victim->GetDamageData().size() == 1);
    if (victim->GetDamageData().empty()) return;
    CHECK(victim->GetDamageData().front().ResolvePlayer(world->GameContext()) == player);
    CHECK(drop->IsOwnedBy(*player));
    CHECK(CAccountDataStore::HasItem(player->GetProgressAccountName(), static_cast<uint8_t>(EPetalType::Basic), static_cast<uint8_t>(ERarity::Rare), 6));
    player->AttachSocket(sf::TcpSocket{});
    world->GetController()->HandlePlayerCommand(*world, *player, {"add", "Basic", "Rare", "1"});
    CHECK(CAccountDataStore::HasItem(player->GetProgressAccountName(), static_cast<uint8_t>(EPetalType::Basic), static_cast<uint8_t>(ERarity::Rare), 7));
    world->SetController(std::make_unique<COpenController>());
    CHECK(!player->HasIsolatedProgress());
    CHECK(player->GetAccountName() == "runtime-player");
    CHECK(victim->GetDamageData().front().ResolvePlayer(world->GameContext()) == nullptr);
    CHECK(!drop->IsOwnedBy(*player));
}

TEST(DelayedRewardsAndDropsCannotCrossSandboxProgressScopes)
{
    CServerTestAccess fixture;
    auto& source = fixture.World(); auto* player = fixture.Player(source);
    auto* normal = Spawn(source, EMobType::Rock);
    normal->ApplyDamageDirect(std::min(0.01f, normal->Health() * 0.5f), player->GetEntity(), EDamageType::Normal);
    CHECK(normal->GetDamageData().size() == 1); if (normal->GetDamageData().empty()) return;
    auto* sandbox = fixture.server.GetWorldModule()->CreateWorld("data/maps/test.tmj", world_controller_keys::sandbox);
    CHECK(sandbox); if (!sandbox) return;
    CHECK(source.TransferPlayerEntityToWorld(*player, *sandbox, florrbt::Vector2f{1000, 1000}));
    CHECK(normal->GetDamageData().front().ResolvePlayer(source.GameContext()) == nullptr);
    auto* temporary = Spawn(*sandbox, EMobType::Rock);
    temporary->ApplyDamageDirect(std::min(0.01f, temporary->Health() * 0.5f), player->GetEntity(), EDamageType::Normal);
    CHECK(temporary->GetDamageData().size() == 1); if (temporary->GetDamageData().empty()) return;
    auto* drop = static_cast<CDrop*>(sandbox->InsertEntity(std::make_unique<CDrop>(sandbox, player->GetEntity()->Pos(),
        EPetalType::Basic, ERarity::Rare, static_cast<int>(player->GetId()))));
    CHECK(drop->IsOwnedBy(*player));
    CHECK(sandbox->TransferPlayerEntityToWorld(*player, source, florrbt::Vector2f{1000, 1000}));
    CHECK(normal->GetDamageData().front().ResolvePlayer(source.GameContext()) == player);
    CHECK(temporary->GetDamageData().front().ResolvePlayer(sandbox->GameContext()) == nullptr);
    CHECK(!drop->IsOwnedBy(*player));
}

TEST(SceneInitializationIsAtomicAndRetriesBeforePublishingSnapshots)
{
    CServerTestAccess fixture;
    fixture.CheckAtomicSceneSync();
}

TEST(ReportWorkerFiltersHistoryAndDiscardsRecycledSessions)
{
    CServerTestAccess fixture;
    auto* reporter = fixture.Player(fixture.World(), 1);
    auto* target = fixture.Player(fixture.World(), 2);
    target->Authenticate("report-target");
    std::promise<void> started, release;
    auto proceed = release.get_future().share();
    std::string observed;
    CReportReviewService service([&](const std::string& transcript) {
        observed = transcript; started.set_value(); proceed.wait(); return 60.f;
    });
    SChatEntry current, previous;
    current.player_id = previous.player_id = target->GetId();
    current.system_time = previous.system_time = static_cast<std::uint32_t>(
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count());
    current.sender_session = target->SessionRef(); current.message = "current-session";
    previous.sender_session = target->SessionRef(); --previous.sender_session.generation;
    previous.message = "old-session-must-not-be-reviewed";
    std::string error;
    CHECK(service.Submit(*reporter, *target, {previous, current}, error));
    CHECK(!service.Submit(*reporter, *target, {current}, error));
    CHECK(started.get_future().wait_for(std::chrono::seconds(10)) == std::future_status::ready);
    CHECK(fixture.server.GetNetworkModule()->KickPlayer(2, "offline session reuse test"));
    auto* replacement = fixture.Player(fixture.World(), 2);
    replacement->Authenticate("report-target");
    release.set_value();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (service.PendingCount() && std::chrono::steady_clock::now() < deadline)
    { service.Process(fixture.server); std::this_thread::yield(); }
    CHECK(service.PendingCount() == 0);
    CHECK(!replacement->IsMuted());
    CHECK(observed.find("current-session") != std::string::npos);
    CHECK(observed.find("old-session") == std::string::npos);
}

TEST(ReportWorkerHasBoundedQueueCancellationAndJoinedShutdown)
{
    CServerTestAccess fixture;
    auto* target = fixture.Player(fixture.World());
    std::promise<void> release;
    auto proceed = release.get_future().share();
    CReportReviewService service([&](const std::string&) { proceed.wait(); return 60.f; });
    std::vector<std::unique_ptr<CPlayer>> reporters;
    std::string error;
    for (int i = 0; i < 33; ++i)
    {
        auto player = std::make_unique<CPlayer>(sf::TcpSocket{}, 100 + i, "queued");
        player->Authenticate("queued-" + std::to_string(i));
        CHECK(service.Submit(*player, *target, {}, error) == (i < 32));
        reporters.push_back(std::move(player));
    }
    CHECK(service.PendingCount() == 32);
    service.CancelPending();
    CHECK(service.PendingCount() == 0);
    release.set_value();
    service.ShutDown();
    service.Process(fixture.server);
    CHECK(!target->IsMuted());
    CHECK(!service.Submit(*reporters.front(), *target, {}, error));
}

TEST(EouBoardBorrowIsRevokedBeforeControllerDestruction)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    world.SetController(std::make_unique<CAntKingdomController>());
    auto* controller = dynamic_cast<CAntKingdomController*>(world.GetController());
    auto* entity = Spawn(world, ToMobType(EModMobType::EouWorker));
    auto* worker = dynamic_cast<IEouMob*>(entity);
    CHECK(worker && controller); if (!worker || !controller) return;
    worker->SetBoard(&controller->WallBoard());
    CHECK(worker->Board() != nullptr);
    world.SetController(std::make_unique<COpenController>());
    CHECK(worker->Board() == nullptr);
    entity->Tick(0.05f);
}

TEST(TerrainEditsAndNativeWallMessagesStayInTheirWorld)
{
    CServerTestAccess fixture;
    auto& first = *fixture.server.GetWorlds()[1];
    first.SetController(std::make_unique<CMutableTerrainController>());
    auto* second = fixture.server.GetWorldModule()->CreateWorld("data/maps/test.tmj", world_controller_keys::mutable_terrain);
    CHECK(second); if (!second) return;
    auto* observer = fixture.Player(first, 1);
    auto* editor = fixture.Player(*second, 2);
    const auto has_terrain_message = [](const CPlayer& player) {
        for (size_t offset = 0; offset + 2 < player.m_send_buffer.size();)
        {
            const size_t length = player.m_send_buffer[offset] | (size_t(player.m_send_buffer[offset + 1]) << 8);
            if (!length || offset + length + 2 > player.m_send_buffer.size()) break;
            const auto type = static_cast<ServerMessage::Type>(player.m_send_buffer[offset + 2]);
            if (type == ServerMessage::Type::TerrainDelta || type == ServerMessage::Type::TerrainWallRemove) return true;
            offset += length + 2;
        }
        return false;
    };
    auto* flower = dynamic_cast<CPlayerFlower*>(editor->GetEntity());
    CHECK(flower); if (!flower) return;
    CHECK(flower->EquipPetal(0, FindPetalPrototype(ToPetalType(EModPetalType::Eraser)), ERarity::Common));
    flower->m_defending = true;
    const auto wall_count = first.GetMap()->walls.size();
    bool edited = false;
    for (int row = 1; row < second->GetMap()->height - 1 && !edited; ++row)
        for (int col = 1; col < second->GetMap()->width - 1 && !edited; ++col)
        {
            flower->Pos() = {float(col * second->GetMap()->tile_width), float(row * second->GetMap()->tile_height)};
            second->GetController()->OnTick(*second, 1.f);
            auto data = MakeJsonObject(); CSnapshotWriter writer(data.get()); second->Terrain().CaptureSnapshot(writer);
            edited = json_array_size(json_object_get(data.get(), "terrain_dirty")) > 0 ||
                json_array_size(json_object_get(data.get(), "terrain_wall_removes")) > 0;
        }
    CHECK(edited);
    CHECK(!has_terrain_message(*observer));
    first.GetController()->OnTick(first, 1.f);
    auto data = MakeJsonObject(); CSnapshotWriter writer(data.get()); first.Terrain().CaptureSnapshot(writer);
    CHECK(json_array_size(json_object_get(data.get(), "terrain_dirty")) == 0);
    CHECK(first.GetMap()->walls.size() == wall_count);

    CWall board; board.Reload(*second);
    const auto client_before = second->GetMap()->walls;
    bool removed = false;
    for (const auto& wall : client_before)
    {
        if (wall.max_x - wall.min_x <= 2 || wall.max_y - wall.min_y <= 2) continue;
        const int row = static_cast<int>(wall.center.y / board.TileSize());
        const int col = static_cast<int>(wall.center.x / board.TileSize());
        if (board.CommitRemove(row, col)) { removed = true; break; }
    }
    CHECK(removed);
    CHECK(!has_terrain_message(*observer));
    struct CRecorder : IPlayerSceneWriter
    {
        std::vector<std::pair<florrbt::Vector2f, florrbt::Vector2f>> rectangles;
        bool TerrainTile(std::uint8_t, std::uint16_t, std::uint16_t, std::uint32_t) override { return true; }
        bool RemoveWall(florrbt::Vector2f min, florrbt::Vector2f max) override { rectangles.emplace_back(min, max); return true; }
    } recorded;
    CHECK(board.WritePlayerScene(recorded));
    auto client_after = client_before;
    for (const auto& [min, max] : recorded.rectangles)
        std::erase_if(client_after, [&](const auto& wall) {
            return wall.max_x >= min.x && wall.min_x <= max.x && wall.max_y >= min.y && wall.min_y <= max.y;
        });
    CHECK(client_after.size() == second->GetMap()->walls.size());
    board.DetachWorld(*second);
}

TEST(SnapshotRestoreRebuildsPristineMapBeforeReplayingTerrain)
{
    CServerTestAccess fixture;
    auto& world = *fixture.server.GetWorlds()[1];
    world.SetController(std::make_unique<CMutableTerrainController>());
    const auto original_walls = world.GetMap()->walls.size();
    const auto path = Session().directory / "pristine-terrain.json";
    std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    world.RemoveWallsInRect({-100000, -100000}, {100000, 100000});
    CHECK(world.GetMap()->walls.empty());
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    if (!error.empty()) std::printf("terrain restore: %s\n", error.c_str());
    CHECK(world.GetMap()->walls.size() == original_walls);
    CHECK(world.GetController()->SnapshotKey() == world_controller_keys::mutable_terrain);
}

TEST(DeathmatchAssignsAndRestoresTeamsAcrossEntryRespawnAndControllerChange)
{
    CServerTestAccess fixture;
    auto* player = fixture.Player(fixture.World());
    fixture.World().SetController(std::make_unique<CDeathmatchController>(CControllerParams{}));
    CHECK(player->GetEntity()->Team() == 0);
    CPlayerLifecycleService lifecycle;
    CHECK(lifecycle.SpawnPlayer(*player, fixture.World(), EPlayerSpawnReason::Respawn) != nullptr);
    CHECK(player->GetEntity()->Team() == 0);
    fixture.World().SetController(std::make_unique<COpenController>());
    CHECK(player->GetEntity()->Team() == game_config::mob_player_flower_team);
}

TEST(WorldSimulationDefersTransfersAndTicksMovedEntitiesOncePerFrame)
{
    CServerTestAccess fixture;
    auto& first = fixture.World();
    auto& second = *fixture.server.GetWorlds()[1];
    class CCounter final : public CMob<SMobStats>
    {
      public:
        int ticks = 0;
        explicit CCounter(CGameWorld& world) : CMob(&world, {1000, 1000}, 1.f, EMobType::Bee, ERarity::Common, SMobStats{}) {}
        void OnTickActions(float) override { ++ticks; }
        bool CanCollide() const override { return false; }
        bool CollidesWithWalls() const override { return false; }
    };
    class CMove final : public IGameController
    {
      public:
        CPlayer& player; CGameWorld& destination; bool requested = false;
        CMove(CPlayer& p, CGameWorld& d) : player(p), destination(d) {}
        std::string_view SnapshotKey() const override { return "test.move_on_tick"; }
        void OnTick(CGameWorld& world, float) override
        {
            if (requested) return;
            requested = true;
            const auto result = world.TransferPlayerEntityToWorld(player, destination, florrbt::Vector2f{1000, 1000});
            CHECK(result.deferred && !result.committed);
            CHECK(player.GetEntity()->GameWorld() == &world);
        }
    };
    auto* player = fixture.Player(first);
    player->GetEntity()->MarkForDestroy(); first.FlushEntityRemovals();
    auto* counter = static_cast<CCounter*>(first.InsertEntity(std::make_unique<CCounter>(first)));
    player->SetOwnedEntity(counter);
    second.Tick(0.05f); // Deliberately different world-local tick counters.
    first.SetController(std::make_unique<CMove>(*player, second));
    fixture.server.GetWorldModule()->Tick(0.05f);
    CHECK(counter->ticks == 1 && counter->GameWorld() == &second);
    CHECK(counter->ActiveTickMarker() == 0);
    second.SetController(std::make_unique<CMove>(*player, first));
    fixture.server.GetWorldModule()->Tick(0.05f);
    CHECK(counter->ticks == 2 && counter->GameWorld() == &first);
    fixture.server.GetWorldModule()->Tick(0.05f);
    CHECK(counter->ticks == 3);
}

TEST(ControllerFactoryKeysAreUniqueAndRoundTrip)
{
    Session();
    std::string error;
    for (const auto& factory : SnapshotControllerFactories())
    {
        auto controller = CreateSnapshotController(factory.key);
        CHECK(controller && controller->SnapshotKey() == factory.key);
        if (!controller) continue;
        CJsonOwner data = MakeJsonObject();
        CSnapshotWriter writer(data.get());
        controller->CaptureSnapshot(writer);
        CHECK(controller->RestoreSnapshot(CSnapshotReader(data.get()), controller->SnapshotVersion(), error));
    }
    for (const auto& [type, prototype] : GetMobRegistry())
        if (prototype->m_controller_factory)
            for (ERarity rarity : {ERarity::Common, ERarity::Super, ERarity::Eternal, ERarity::Primordial})
            {
                auto controller = prototype->m_controller_factory(rarity);
                CHECK(!controller || CreateSnapshotController(controller->SnapshotKey()) != nullptr);
            }
}

TEST(CleanupDrainsOwnerDependenciesAndBrokenChains)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    CMobBase* first = Spawn(world, EMobType::Bee);
    CMobBase* second = Spawn(world, EMobType::Bee, ERarity::Common, {1100.f, 1000.f});
    auto* chain = world.InsertEntity(std::make_unique<CChainEntity>(&world, *first, *second, 100.f, 100.f, -1.f, nullptr));
    const auto chain_ref = chain->GetHandle();
    auto* shot = world.InsertEntity(std::make_unique<CMissile>(&world, first->Pos(), 2.f,
        florrbt::Vector2f{1, 0}, 0.f, 1.f, 1.f, 10.f, first));
    const auto shot_ref = shot->GetHandle();
    auto* child = world.InsertEntity(std::make_unique<CMissile>(&world, first->Pos(), 2.f,
        florrbt::Vector2f{1, 0}, 0.f, 1.f, 1.f, 10.f, shot));
    const auto child_ref = child->GetHandle();
    first->MarkForDestroy(EEntityRemovalReason::Defeated);
    world.FlushEntityRemovals();
    CHECK(world.ResolveEntity(chain_ref) == nullptr);
    CHECK(world.ResolveEntity(shot_ref) == nullptr);
    CHECK(world.ResolveEntity(child_ref) == nullptr);
    CHECK(world.GetEntityCount() == 1);
}

TEST(SnapshotAckWrapResetEvictionAndPartialQueueAreConsistent)
{
    CServerTestAccess fixture;
    fixture.CheckSnapshotProtocol();
}
