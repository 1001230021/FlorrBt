#include "support/server_fixture.h"

using namespace runtime_test;

TEST(DynamicRoomsRestoreIntoANewServerWithStableIdentities)
{
    const auto path = Session().directory / "rooms.json";
    std::uint32_t active_id = 0, waiting_id = 0;
    std::uint64_t generation = 0;
    SEntityHandle mob_ref;
    std::string error;
    {
        CServerTestAccess original;
        auto* module = original.server.GetWorldModule();
        auto* waiting = module->CreateRoomWorld("data/maps/test.tmj", world_controller_keys::sandbox, 4321);
        CHECK(waiting != nullptr);
        if (!waiting) return;
        waiting_id = waiting->GetId();
        auto* active = module->CreateRoomGameWorld(4321);
        CHECK(active != nullptr);
        if (!active) return;
        active_id = active->GetId(); generation = active->GetInstanceGeneration();
        mob_ref = Spawn(*active, EMobType::Bee)->GetHandle();
        CHECK(CHotReloadSnapshotService::Capture(original.server, path, error));
    }
    CServerTestAccess restored;
    CGameWorld* main_before = restored.server.GetMainWorld();
    CHECK(CHotReloadSnapshotService::Restore(restored.server, path, error));
    if (!error.empty()) std::printf("restore: %s\n", error.c_str());
    CHECK(restored.server.GetMainWorld() == main_before);
    auto* room = restored.server.GetWorldModule()->FindRoomWorld(4321);
    CHECK(room && room->GetId() == active_id);
    if (!room) return;
    CHECK(room->GetInstanceGeneration() == generation);
    CHECK(room->ResolveEntity(mob_ref) != nullptr);
    CHECK(restored.server.FindWorldById(waiting_id) != nullptr);
}

TEST(SnapshotPreservesIntrinsicStatsRandomStreamAndAllocatorHighWater)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    auto* summon = Spawn(world, EMobType::SummonedBeetle);
    SMobStats stats = *summon->GetBaseStats();
    stats.max_health *= 3.f; stats.damage *= 7.f;
    summon->RestoreBaseStats(stats);
    summon->Health() = 123.f;
    const auto summon_ref = summon->GetHandle();
    auto* rock = Spawn(world, EMobType::Rock);
    const auto rock_ref = rock->GetHandle();
    const float rock_max = rock->GetBaseStats()->max_health;
    auto* retired = Spawn(world, EMobType::Bee);
    const auto retired_generation = retired->Generation();
    retired->MarkForDestroy(); world.FlushEntityRemovals();
    auto expected_rng = GetRng();
    const auto path = Session().directory / "stats.json";
    std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    CHECK(GetRng()() == expected_rng());
    summon = dynamic_cast<CMobBase*>(world.ResolveEntity(summon_ref));
    rock = dynamic_cast<CMobBase*>(world.ResolveEntity(rock_ref));
    CHECK(summon && rock);
    if (!summon || !rock) return;
    CHECK_NEAR(summon->GetBaseStats()->damage, stats.damage, 0.001);
    CHECK_NEAR(summon->GetBaseStats()->max_health, stats.max_health, 0.001);
    CHECK_NEAR(summon->Health(), 123.f, 0.001);
    CHECK_NEAR(rock->GetBaseStats()->max_health, rock_max, 0.001);
    CHECK(Spawn(world, EMobType::Bee)->Generation() > retired_generation);
}

TEST(LegacyLoadedMissilesBindAfterDependentObjectsExist)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    auto* dandelion = Spawn(world, EMobType::Dandelion);
    auto* hornet = Spawn(world, EMobType::Hornet);
    dandelion->Tick(0.f); hornet->Tick(0.f);
    const auto dandelion_ref = dandelion->GetHandle(), hornet_ref = hornet->GetHandle();
    const auto path = Session().directory / "legacy-ammo.json";
    std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    auto root = LoadJsonFile(path, error);
    CHECK(root != nullptr); if (!root) return;
    json_t* worlds = SavedWorlds(root.get());
    for (size_t w = 0; w < json_array_size(worlds); ++w)
    {
        json_t* entities = json_object_get(json_array_get(worlds, w), "entities");
        for (size_t e = 0; e < json_array_size(entities); ++e)
        {
            json_t* data = json_object_get(json_array_get(entities, e), "data");
            json_t* runtime = json_object_get(data, "runtime");
            if (!json_is_object(runtime)) continue;
            json_object_del(runtime, "loaded_missile_world_id");
            json_object_del(runtime, "loaded_missile_world_instance_generation");
            json_t* missiles = json_object_get(runtime, "loaded_missiles");
            for (size_t i = 0; i < json_array_size(missiles); ++i)
            {
                json_object_del(json_array_get(missiles, i), "world_id");
                json_object_del(json_array_get(missiles, i), "world_instance_generation");
            }
        }
    }
    CHECK(WriteJsonAtomically(path, root.get(), error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    dandelion = dynamic_cast<CMobBase*>(world.ResolveEntity(dandelion_ref));
    hornet = dynamic_cast<CMobBase*>(world.ResolveEntity(hornet_ref));
    CHECK(dandelion && hornet); if (!dandelion || !hornet) return;
    CHECK(dynamic_cast<IAttackableMob*>(dandelion)->TryAttack(nullptr));
    const auto count = world.GetEntityCount();
    hornet->Tick(0.f);
    CHECK(world.GetEntityCount() == count);
}

TEST(RestoredDisconnectedPlayersHaveNoHeldInput)
{
    CServerTestAccess fixture;
    auto* player = fixture.Player(fixture.World());
    auto* mob = dynamic_cast<CMobBase*>(player->GetEntity());
    auto* controller = dynamic_cast<CPlayerController*>(mob->GetController());
    ClientOperate input;
    input.type = ClientOperate::Type::Input; input.move_x = 100; input.is_attacking = true;
    controller->PushOperate(input); mob->Tick(0.05f);
    const auto path = Session().directory / "input.json";
    std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    player = fixture.server.GetNetworkModule()->FindPlayerById(1);
    CHECK(player && !player->IsConnected()); if (!player) return;
    mob = dynamic_cast<CMobBase*>(player->GetEntity());
    CHECK(mob != nullptr); if (!mob) return;
    const auto position = mob->Pos();
    mob->Tick(0.05f);
    CHECK(mob->Pos() == position);
    CHECK(!dynamic_cast<IAttackableMob*>(mob)->IsAttacking());
}

TEST(DestroyingWorldMigratesPlayersAndQueuesFallbackRespawn)
{
    CServerTestAccess fixture;
    auto* module = fixture.server.GetWorldModule();
    auto* room = module->CreateWorld("data/maps/test.tmj", world_controller_keys::open);
    CHECK(room != nullptr); if (!room) return;
    auto* player = fixture.Player(*room);
    CHECK(module->DestroyWorldById(room->GetId()));
    CHECK(player->GetEntity() && player->GetEntity()->GameWorld() == &fixture.World());
    room = module->CreateWorld("data/maps/test.tmj", world_controller_keys::open);
    CHECK(room != nullptr); if (!room) return;
    auto* removed = fixture.Player(*room, 2);
    removed->GetEntity()->MarkForDestroy();
    CHECK(module->DestroyWorldById(room->GetId()));
    CHECK(!removed->GetEntity() && removed->NeedsRespawn());
    CPlayerLifecycleService{}.RespawnDeadControlledEntities(fixture.server.GetNetworkModule()->GetPlayers(),
        fixture.World(), *fixture.server.GetNetworkModule());
    CHECK(removed->GetEntity() && !removed->NeedsRespawn());
}

TEST(PlayerHornetExecutesDashAndReleasesCarriedMobOnDeath)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    auto* hornet = Spawn(world, EMobType::Hornet, ERarity::Eternal);
    hornet->SetController(std::make_unique<CPlayerController>());
    auto* skills = dynamic_cast<ISkillCasterMob*>(hornet);
    CHECK(skills->TryCastSkill(2, nullptr));
    const auto hornet_ref = hornet->GetHandle();
    std::string error;
    const auto path = Session().directory / "active-hornet-skill.json";
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    hornet = dynamic_cast<CMobBase*>(world.ResolveEntity(hornet_ref));
    CHECK(hornet != nullptr); if (!hornet) return;
    hornet->Tick(game_config::mob_hornet_skill_windup_time + 0.01f);
    const auto position = hornet->Pos();
    hornet->Tick(0.1f);
    CHECK(DistanceSq(hornet->Pos(), position) > 0.f);

    auto* carrier = Spawn(world, EMobType::Hornet, ERarity::Eternal, {5000.f, 5000.f});
    carrier->SetController(std::make_unique<CPlayerController>());
    auto* carried = Spawn(world, EMobType::Hornet, ERarity::Ultra, {5100.f, 5000.f});
    auto* enemy = Spawn(world, EMobType::Bee, ERarity::Common, {5400.f, 5000.f});
    enemy->SetTeam(123);
    CHECK(dynamic_cast<ISkillCasterMob*>(carrier)->TryCastSkill(3, enemy));
    CHECK(carried->SkipWorldTick());
    carrier->MarkForDestroy(); world.FlushEntityRemovals();
    CHECK(!carried->SkipWorldTick());
    CHECK(!world.IsCarriedEntity(*carried));
}

TEST(LightningFindsLargeTargetByItsEdge)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    auto* source = Spawn(world, EMobType::Bee);
    auto* target = Spawn(world, EMobType::QueenAnt, ERarity::Primordial, {2400.f, 1000.f});
    source->SetTeam(123); target->SetTeam(456);
    const float health = target->Health();
    world.ChainLightning(*source, health * 0.01f, 1, source);
    CHECK(target->Health() < health);
}

namespace
{
class STestBoard : public CTileBoard
{
  public:
    int Width() const override { return 20; }
    int Height() const override { return 20; }
    float TileSize() const override { return 100.f; }
    bool TileSolid(int, int col) const override { return col == 7; }
    bool HasTile(int row, int col) const override { return TileSolid(row, col); }
    bool CommitRemove(int, int, int) override { return false; }
    bool CommitPlace(int, int, std::uint32_t) override { return false; }
    void CaptureSnapshot(CSnapshotWriter&) const override {}
    bool RestoreSnapshot(const CSnapshotReader&, std::uint32_t, std::string&) override { return true; }
    void Reload(CGameWorld&) override {}
};
class STestForager : public CEOUMob<SMobStats>
{
  public:
    using CEOUMob<SMobStats>::CEOUMob;
    float DepositFood(float) override { return 0.f; }
    void Scan() { EouFoodTick(100.f, 1.f); }
};
}

TEST(FoodSearchAdvancesPastFourUnreachableCandidates)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    STestBoard board;
    SMobStats stats; stats.horizon = 2000.f;
    STestForager worker(&world, {550.f, 550.f}, 10.f, ToMobType(EModMobType::EouWorker), ERarity::Common, stats);
    worker.SetBoard(&board);
    for (int i = 0; i < 5; ++i)
    {
        auto* food = dynamic_cast<CEouFoodMob*>(Spawn(world, ToMobType(EModMobType::EouFood), ERarity::Common,
              i == 4 ? florrbt::Vector2f{50.f, 550.f} : florrbt::Vector2f{850.f, 500.f + i * 30.f}));
        CHECK(food != nullptr);
        if (food) food->SetFoodTotal(100.f);
    }
    worker.Scan(); CHECK(!worker.HasTarget());
    worker.Scan(); CHECK(worker.HasTarget());
    worker.SetTarget({850.f, 550.f});
    CHECK(worker.HasTarget()); // failed replacement preserves the previous path
}

TEST(SemanticRestoreFailureRollsBackWorldTopologyAndLiveState)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    auto* mob = Spawn(world, EMobType::Bee);
    const auto ref = mob->GetHandle();
    auto* module = fixture.server.GetWorldModule();
    auto* room = module->CreateRoomWorld("data/maps/test.tmj", world_controller_keys::sandbox, 5432);
    CHECK(room != nullptr); if (!room) return;
    const auto room_id = room->GetId();
    const auto path = Session().directory / "bad-semantic.json";
    std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    auto root = LoadJsonFile(path, error);
    CHECK(root != nullptr); if (!root) return;
    json_t* first_world = json_array_get(SavedWorlds(root.get()), 0);
    json_t* entity = json_array_get(json_object_get(first_world, "entities"), 0);
    json_object_set_new(json_object_get(entity, "data"), "mob_type", json_integer(999));
    CHECK(WriteJsonAtomically(path, root.get(), error));
    CHECK(module->DestroyWorldById(room_id));
    mob->Health() = 77.f;
    CHECK(!CHotReloadSnapshotService::Restore(fixture.server, path, error));
    CHECK(!error.empty());
    CHECK(module->FindRoomWorld(5432) == nullptr);
    CHECK(module->FindWorldById(room_id) == nullptr);
    CHECK(fixture.server.GetMainWorld() == &world);
    mob = dynamic_cast<CMobBase*>(world.ResolveEntity(ref));
    CHECK(mob != nullptr);
    if (mob) CHECK_NEAR(mob->Health(), 77.f, 0.001);
}

TEST(PlayerHornetSummonProducesActualMobs)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    world.RemoveWallsInRect({-1.e8f, -1.e8f}, {1.e8f, 1.e8f});
    auto* caster = Spawn(world, EMobType::Hornet, ERarity::Eternal);
    caster->SetController(std::make_unique<CPlayerController>());
    Spawn(world, EMobType::PlayerFlower, ERarity::Common, {1100.f, 1000.f});
    const auto minimum = game_config::mob_hornet_skill1_min_nearby_players;
    game_config::mob_hornet_skill1_min_nearby_players = 0;
    CHECK(dynamic_cast<ISkillCasterMob*>(caster)->TryCastSkill(1, nullptr));
    game_config::mob_hornet_skill1_min_nearby_players = minimum;
    caster->Tick(game_config::mob_hornet_skill_windup_time + 0.01f);
    int hornets = 0;
    world.ForEachEntity([&](CEntity* entity) {
        if (auto* mob = dynamic_cast<CMobBase*>(entity); mob && mob->GetMobType() == EMobType::Hornet) ++hornets;
    });
    CHECK(hornets > 1);
}

TEST(LegacyHornetControllerActionsMigrateIntoMobRuntime)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    auto* mob = Spawn(world, EMobType::Hornet, ERarity::Eternal);
    const auto ref = mob->GetHandle();
    CHECK(mob->GetController()->SnapshotKey() == "controller.hornet_special");
    CHECK(dynamic_cast<ISkillCasterMob*>(mob)->TryCastSkill(2, nullptr));
    const auto path = Session().directory / "legacy-hornet-actions.json";
    std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    auto root = LoadJsonFile(path, error);
    CHECK(root != nullptr); if (!root) return;
    json_t* first_world = json_array_get(SavedWorlds(root.get()), 0);
    json_t* data = json_object_get(json_array_get(json_object_get(first_world, "entities"), 0), "data");
    json_t* runtime = json_object_get(data, "runtime");
    json_t* controller = json_object_get(json_object_get(data, "controller"), "data");
    CHECK(json_object_update(controller, json_object_get(runtime, "special_actions")) == 0);
    json_object_del(runtime, "special_actions");
    json_object_set_new(data, "runtime_version", json_integer(1));
    CHECK(WriteJsonAtomically(path, root.get(), error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    mob = dynamic_cast<CMobBase*>(world.ResolveEntity(ref));
    CHECK(mob != nullptr); if (!mob) return;
    CHECK(dynamic_cast<ISkillCasterMob*>(mob)->IsSkillBusy());
    mob->Tick(game_config::mob_hornet_skill_windup_time + 0.01f);
    const auto position = mob->Pos();
    mob->Tick(0.1f);
    CHECK(DistanceSq(position, mob->Pos()) > 0.f);
}

TEST(RuntimeSnapshotsRejectUnregisteredSpawnEnums)
{
    Session();
    CJsonOwner data = MakeJsonObject();
    CSnapshotWriter writer(data.get());
    writer.Field("summon_type", 91); // 89/90 为召唤物，91 属于网络掉落实体，不能作为生物。
    CFireflyController controller;
    std::string error;
    CHECK(!controller.RestoreSnapshot(CSnapshotReader(data.get()), 1, error));
    CGameWorld world("data/maps/test.tmj");
    auto hole = CreateMob(EMobType::AntHole, &world, {}, ERarity::Common);
    CHECK(hole != nullptr); if (!hole) return;
    CJsonOwner queue = MakeJsonArray(), entry = MakeJsonObject();
    CSnapshotWriter item(entry.get());
    item.Field("type", 999); item.Field("rarity", 1);
    AppendJson(queue.get(), entry.release());
    writer.Node("spawn_queue", queue.release());
    CHECK(!hole->RestoreRuntimeSnapshot(CSnapshotReader(data.get()), 1, error));
}

TEST(TopologyRejectsMainWorldOwnershipAndSharedRoomWorldsBeforeMutation)
{
    CServerTestAccess fixture;
    auto* module = fixture.server.GetWorldModule();
    CEntity* sentinel = Spawn(fixture.World(), EMobType::Bee);
    const SEntityHandle sentinel_ref = sentinel->GetHandle();
    const auto original = module->CaptureTopology();
    CHECK(original.worlds.size() >= 3);
    if (original.worlds.size() < 3) return;
    std::string error;

    auto bad = original;
    bad.rooms.push_back({6100, original.main_world, IWorldModule::SWorldRef::invalid_id, 0.f});
    CHECK(!module->RestoreTopology(bad, error));
    CHECK(fixture.World().ResolveEntity(sentinel_ref) == sentinel);
    bad = original;
    bad.rooms.push_back({6100, original.worlds[1].id, original.main_world, 0.f});
    CHECK(!module->ValidateTopology(bad, error));
    bad = original;
    bad.rooms.push_back({6100, original.worlds[1].id, original.worlds[2].id, 0.f});
    bad.rooms.push_back({6101, original.worlds[2].id, IWorldModule::SWorldRef::invalid_id, 0.f});
    CHECK(!module->ValidateTopology(bad, error));
    bad = original;
    bad.rooms.push_back({6100, original.worlds[1].id, original.worlds[1].id, 0.f});
    CHECK(module->ValidateTopology(bad, error)); // an unstarted room legitimately uses one world
}

TEST(EmptyWaitingWorldRetiresDuringAnOccupiedGame)
{
    CServerTestAccess fixture;
    auto* module = fixture.server.GetWorldModule();
    auto* waiting = module->CreateRoomWorld("data/maps/test.tmj", world_controller_keys::sandbox, 6102);
    CHECK(waiting != nullptr); if (!waiting) return;
    const auto waiting_id = waiting->GetId();
    auto* game = module->CreateRoomGameWorld(6102);
    CHECK(game != nullptr); if (!game) return;
    CPlayer* player = fixture.Player(*game);
    CEntity* controlled = player->GetEntity();
    module->Tick(0.f); // exercise lifecycle only, without game/controller simulation
    CHECK(module->FindWorldById(waiting_id) == nullptr);
    CHECK(module->FindRoomWorld(6102) == game);
    CHECK(player->GetEntity() == controlled);

    waiting = module->CreateRoomWorld("data/maps/test.tmj", world_controller_keys::sandbox, 6103);
    CHECK(waiting != nullptr); if (!waiting) return;
    const auto occupied_waiting_id = waiting->GetId();
    game = module->CreateRoomGameWorld(6103);
    CHECK(game != nullptr); if (!game) return;
    fixture.Player(*waiting, 2);
    module->Tick(0.f);
    CHECK(module->FindWorldById(occupied_waiting_id) == waiting);
}

TEST(DeletingGameWorldAlsoClosesItsWaitingWorldAndMigratesPlayers)
{
    CServerTestAccess fixture;
    auto* module = fixture.server.GetWorldModule();
    auto* waiting = module->CreateRoomWorld("data/maps/test.tmj", world_controller_keys::sandbox, 6104);
    CHECK(waiting != nullptr); if (!waiting) return;
    const auto waiting_id = waiting->GetId();
    auto* game = module->CreateRoomGameWorld(6104);
    CHECK(game != nullptr); if (!game) return;
    const auto game_id = game->GetId();
    CPlayer* waiting_player = fixture.Player(*waiting);
    CHECK(module->DestroyWorldById(game_id));
    CHECK(module->FindWorldById(game_id) == nullptr);
    CHECK(module->FindWorldById(waiting_id) == nullptr);
    CHECK(module->FindRoomWorld(6104) == nullptr);
    CHECK(waiting_player->GetEntity() && waiting_player->GetEntity()->GameWorld() == &fixture.World());
    CHECK(module->CaptureTopology().rooms.empty());
    CHECK(module->CreateRoomWorld("data/maps/test.tmj", world_controller_keys::sandbox, 6104) != nullptr);
}

TEST(CompoundWorldTransferMovesTheWholeAssemblyFromRootOrBody)
{
    Session();
    CGameWorld source("data/maps/test.tmj", 100), target("data/maps/test.tmj", 101);
    source.SetController(nullptr); target.SetController(nullptr);
    source.ClearEntitiesForRestore(); target.ClearEntitiesForRestore();
    CPlayer player(sf::TcpSocket{}, 1, "compound-transfer");
    player.Authenticate("compound-transfer");
    auto* root = Spawn(source, EMobType::FireflyLarva);
    auto* assembly = dynamic_cast<IMultiSegmentRootMob*>(root);
    CHECK(assembly && !assembly->GetSegmentReferences().empty());
    if (!assembly || assembly->GetSegmentReferences().empty()) return;
    const auto references = assembly->GetSegmentReferences();
    const auto root_ref = root->GetHandle();
    player.SetOwnedEntity(root);
    const auto source_count = source.GetEntityCount();
    CHECK(source.TransferPlayerEntityToWorld(player, target, florrbt::Vector2f{500.f, 500.f}));
    CHECK(player.GetEntity() == root && source.ResolveEntity(root_ref) == nullptr);
    CHECK(source.GetEntityCount() == 0 && target.GetEntityCount() == source_count);
    for (const auto& reference : references) CHECK(source.ResolveEntity(reference.entity_ref) == nullptr);
    for (const auto& reference : assembly->GetSegmentReferences())
    {
        auto* body = dynamic_cast<IMultiSegmentBodyMob*>(target.ResolveEntity(reference.entity_ref));
        CHECK(body && body->RootHandle().RefersTo(root->GetHandle()));
    }
    CEntity* body = target.ResolveEntity(assembly->GetSegmentReferences().front().entity_ref);
    player.SetOwnedEntity(body);
    CHECK(target.TransferPlayerEntityToWorld(player, source, florrbt::Vector2f{800.f, 800.f}));
    CHECK(player.GetEntity() == body && root->GameWorld() == &source);
    CHECK(source.GetEntityCount() == source_count && target.GetEntityCount() == 0);
    for (const auto& reference : assembly->GetSegmentReferences())
        CHECK(source.ResolveEntity(reference.entity_ref) != nullptr);
}

TEST(WorldTransferCancelsSpatialSkillsAndQueuedInputWithoutResettingCooldowns)
{
    Session();
    CGameWorld source("data/maps/test.tmj", 102), target("data/maps/test.tmj", 103);
    source.SetController(nullptr); target.SetController(nullptr);
    source.ClearEntitiesForRestore(); target.ClearEntitiesForRestore();
    CPlayer player(sf::TcpSocket{}, 1, "skill-transfer");
    player.Authenticate("skill-transfer");
    auto* hornet = Spawn(source, EMobType::Hornet, ERarity::Eternal);
    hornet->SetController(std::make_unique<CPlayerController>());
    player.SetOwnedEntity(hornet);
    auto* skills = dynamic_cast<ISkillCasterMob*>(hornet);
    CHECK(skills->TryCastSkill(2, nullptr));
    hornet->Tick(game_config::mob_hornet_skill_windup_time + 0.01f);
    ClientOperate input; input.type = ClientOperate::Type::Input; input.move_x = 100;
    dynamic_cast<CPlayerController*>(hornet->GetController())->PushOperate(input);
    const florrbt::Vector2f arrival{8000.f, 8000.f};
    CHECK(source.TransferPlayerEntityToWorld(player, target, arrival));
    CHECK(player.GetEntity() == hornet);
    CHECK(!hornet->IsMovementControlledBySkill() && !skills->IsSkillBusy());
    hornet->Tick(0.05f);
    CHECK(hornet->Pos() == arrival);

    auto* crab = Spawn(source, EMobType::Crab);
    crab->SetController(std::make_unique<CPlayerController>());
    player.SetOwnedEntity(crab);
    auto* crab_skills = dynamic_cast<ISkillCasterMob*>(crab);
    CHECK(crab_skills->TryCastSkill(0, nullptr));
    CHECK(source.TransferPlayerEntityToWorld(player, target, arrival));
    CHECK(player.GetEntity() == crab);
    CHECK(!crab_skills->IsSkillBusy());
    CHECK(!crab_skills->CanCastSkill(0)); // transfer must not bypass the charged cooldown
    crab->Tick(0.05f);
    CHECK(crab->Pos() == arrival);
}
