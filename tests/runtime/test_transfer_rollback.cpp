#include "support/transition_controllers.h"

using namespace runtime_test;

TEST(CompoundTransferRollbackRestoresObjectsReferencesIndexesAndAllocators)
{
    Session();
    CGameWorld source("data/maps/test.tmj", 301), target("data/maps/test.tmj", 302);
    source.SetController(nullptr); target.SetController(nullptr);
    source.ClearEntitiesForRestore(); target.ClearEntitiesForRestore();
    auto* root = Spawn(source, EMobType::FireflyLarva);
    CPlayer player(sf::TcpSocket{}, 1, "rollback-compound"); player.Authenticate("rollback-compound");
    player.SetOwnedEntity(root); player.m_cp_stack.push_back({123, 1, 2});
    auto* assembly = dynamic_cast<IMultiSegmentRootMob*>(root);
    const auto refs = assembly->GetSegmentReferences();
    CHECK(!refs.empty()); if (refs.empty()) return;
    const auto root_ref = root->GetHandle();
    const auto original_pos = root->Pos();
    const auto source_count = source.GetEntityCount(), target_generation = target.NextEntityGeneration();
    for (int fail_after : {1, 2})
    {
        CServerTestAccess::FailTransferAfter(source, fail_after);
        const auto result = source.TransferPlayerEntityToWorld(player, target, florrbt::Vector2f{500.f, 500.f});
        CHECK(!result && !result.error.empty());
        CHECK(player.GetEntity() == root && source.ResolveEntity(root_ref) == root && root->Pos() == original_pos);
        CHECK(source.GetEntityCount() == source_count && target.GetEntityCount() == 0);
        CHECK(target.NextEntityGeneration() == target_generation && player.m_cp_stack.size() == 1);
        CHECK(source.FindClosestEntity(root->Pos(), 1.f, [&](const CEntity* entity) { return entity == root; }) == root);
        for (const auto& ref : refs)
        {
            const auto* body = dynamic_cast<IMultiSegmentBodyMob*>(source.ResolveEntity(ref.entity_ref));
            CHECK(body && body->RootHandle().RefersTo(root_ref));
        }
    }
    CHECK(Spawn(target, EMobType::Bee)->Id() == 0);
    CHECK(source.TransferPlayerEntityToWorld(player, target, florrbt::Vector2f{500.f, 500.f}));
    CHECK(player.GetEntity() == root && source.GetEntityCount() == 0 && target.GetEntityCount() == source_count + 1);
}

TEST(TransferFailurePreservesPvpMembershipLoadoutAndPacketQueues)
{
    CServerTestAccess fixture;
    auto& source = fixture.World();
    source.SetController(CreateWorldController(world_controller_keys::pvp));
    auto* player = fixture.Player(source);
    source.GetController()->OnPlayerArrivalCommitted(source, *player);
    CEntity* entity = player->GetEntity(); const auto ref = entity->GetHandle(); const int team = entity->Team();
    auto before = MakeJsonObject(); CSnapshotWriter before_writer(before.get()); source.GetController()->CaptureSnapshot(before_writer);
    auto* target = fixture.server.GetWorldModule()->CreateWorld("data/maps/test.tmj", world_controller_keys::open);
    CHECK(target != nullptr); if (!target) return;
    target->SetController(nullptr); target->ClearEntitiesForRestore();
    const auto queue_size = player->m_send_buffer.size();
    CServerTestAccess::FailTransferAfter(source, 1);
    CHECK(!source.TransferPlayerEntityToWorld(*player, *target, florrbt::Vector2f{500.f, 500.f}));
    auto after = MakeJsonObject(); CSnapshotWriter after_writer(after.get()); source.GetController()->CaptureSnapshot(after_writer);
    CHECK(json_equal(before.get(), after.get()));
    CHECK(player->GetEntity() == entity && source.ResolveEntity(ref) == entity && entity->Team() == team);
    CHECK(player->m_send_buffer.size() == queue_size && target->GetEntityCount() == 0);
}

TEST(CompoundTransferRejectsASecondControllerWithoutSplittingTheAssembly)
{
    CServerTestAccess fixture;
    auto& source = fixture.World();
    auto* first = fixture.Player(source, 1); auto* second = fixture.Player(source, 2);
    auto* root = Spawn(source, EMobType::FireflyLarva);
    auto* assembly = dynamic_cast<IMultiSegmentRootMob*>(root);
    CEntity* body = source.ResolveEntity(assembly->GetSegmentReferences().front().entity_ref);
    first->SetOwnedEntity(root); second->SetOwnedEntity(body);
    auto* target = fixture.server.GetWorldModule()->CreateWorld("data/maps/test.tmj", world_controller_keys::open);
    CHECK(target != nullptr); if (!target) return;
    target->SetController(nullptr); target->ClearEntitiesForRestore();
    const auto count = source.GetEntityCount();
    CHECK(!source.TransferPlayerEntityToWorld(*first, *target, florrbt::Vector2f{500.f, 500.f}));
    CHECK(first->GetEntity() == root && second->GetEntity() == body && source.GetEntityCount() == count);
    CHECK(target->GetEntityCount() == 0);
}

TEST(HornetAttachedAmmoAndStateOwnersSurviveWorldTransfer)
{
    Session();
    CGameWorld source("data/maps/test.tmj", 303), target("data/maps/test.tmj", 304);
    source.SetController(nullptr); target.SetController(nullptr);
    source.ClearEntitiesForRestore(); target.ClearEntitiesForRestore();
    CPlayer player(sf::TcpSocket{}, 1, "hornet-ammo"); player.Authenticate("hornet-ammo");
    auto* hornet = Spawn(source, EMobType::Hornet); player.SetOwnedEntity(hornet); hornet->Tick(0.f);
    CMissile* ammo = nullptr;
    source.ForEachEntity([&](CEntity* entity) { if (auto* missile = dynamic_cast<CMissile*>(entity); missile && missile->GetOwner() == hornet) ammo = missile; });
    CHECK(ammo && ammo->IsAttachedToOwner()); if (!ammo) return;
    hornet->AddState(std::make_unique<CInvincibleState>(hornet, 5.f, ERarity::Common));
    const auto old_ammo = ammo->GetHandle(); const float health = ammo->Health();
    CHECK(source.TransferPlayerEntityToWorld(player, target, florrbt::Vector2f{500.f, 500.f}));
    CHECK(ammo->GetOwner() == hornet && ammo->GameWorld() == &target && ammo->IsAttachedToOwner());
    CHECK(source.ResolveEntity(old_ammo) == nullptr && ammo->Health() == health);
    CHECK(hornet->GetStates().front()->ResolveOwner() == hornet);
    const auto count = target.GetEntityCount(); hornet->Tick(0.f); CHECK(target.GetEntityCount() == count);
    CHECK(dynamic_cast<IHornetMob*>(hornet)->TryCastMissileInDirection({1.f, 0.f}));
}

TEST(MainWorldSelectionDoesNotLeaveNetworkOrContextBoundToDeletedWorld)
{
    CServerTestAccess fixture;
    auto* module = fixture.server.GetWorldModule();
    auto* player = fixture.Player(fixture.World());
    const auto old_id = fixture.World().GetId();
    auto* replacement = module->CreateWorld("data/maps/test.tmj", world_controller_keys::open);
    CHECK(replacement != nullptr); if (!replacement) return;
    CHECK(module->SetMainWorld(replacement->GetId()));
    CHECK(fixture.server.GetMainWorld() == replacement && fixture.server.GameContext()->MainWorld() == replacement);
    CHECK(module->DestroyWorldById(old_id));
    CHECK(player->GetEntity() && player->GetEntity()->GameWorld() == replacement);
    CHECK(fixture.server.GetNetworkModule()->GameContext() == fixture.server.GameContext());
    player->m_send_buffer.clear(); player->m_send_offset = 0;
    CHECK(fixture.server.GetNetworkModule()->QueueWelcome(*player));
    const auto size = size_t(player->m_send_buffer[0]) | (size_t(player->m_send_buffer[1]) << 8);
    const auto message = ServerMessage::parse(player->m_send_buffer.data() + 2, size);
    CHECK(message.type == ServerMessage::Type::Welcome && message.map_name == replacement->GetMapPath());
    auto* room = module->CreateRoomWorld("data/maps/test.tmj", world_controller_keys::open, 7001);
    CHECK(room && !module->SetMainWorld(room->GetId()));
    CHECK(!module->SetMainWorld(UINT32_MAX) && fixture.server.GetMainWorld() == replacement);
}

TEST(HotReloadCanReplaceMainWorldMapAndIdentityWithoutPinnedReferences)
{
    CServerTestAccess fixture;
    const auto all = fixture.server.GetWorlds();
    CHECK(all.size() >= 2); if (all.size() < 2) return;
    CGameWorld* old_selected = all.back(); const auto selected_id = old_selected->GetId();
    fixture.Player(*old_selected);
    const auto path = Session().directory / "replacement-main.json";
    std::string error; CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    auto root = LoadJsonFile(path, error); CHECK(root != nullptr); if (!root) return;
    json_t* sections = json_object_get(root.get(), "sections");
    json_t* topology = json_object_get(json_object_get(sections, "world_topology"), "data");
    json_object_set_new(topology, "main_world", json_integer(selected_id));
    json_t* worlds = json_object_get(topology, "worlds");
    for (size_t i = 0; i < json_array_size(worlds); ++i)
    {
        json_t* entry = json_array_get(worlds, i);
        if (CSnapshotReader(entry).UInt32("id") == selected_id)
            json_object_set_new(entry, "map_path", json_string("data/maps/test.tmj"));
    }
    CGameWorld replacement("data/maps/test.tmj", selected_id);
    auto replacement_terrain = MakeJsonObject();
    CSnapshotWriter terrain_writer(replacement_terrain.get());
    replacement.Terrain().CaptureSnapshot(terrain_writer);
    worlds = SavedWorlds(root.get());
    for (size_t i = 0; i < json_array_size(worlds); ++i)
    {
        json_t* entry = json_array_get(worlds, i);
        if (CSnapshotReader(entry).UInt32("world_id") == selected_id)
        {
            json_object_set_new(entry, "map_path", json_string("data/maps/test.tmj"));
            // 显式替换地图时一并替换地形基线，不能把旧地图修改套到新资源。
            json_object_set(entry, "terrain", replacement_terrain.get());
        }
    }
    CHECK(WriteJsonAtomically(path, root.get(), error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    CGameWorld* main = fixture.server.GetMainWorld();
    CHECK(main && main != old_selected && main->GetId() == selected_id && main->GetMapPath() == "data/maps/test.tmj");
    CHECK(fixture.server.GameContext()->MainWorld() == main);
    auto* player = fixture.server.GetNetworkModule()->FindPlayerById(1);
    CHECK(player && player->GetEntity() && player->GetEntity()->GameWorld() == main);
    player->AttachSocket(sf::TcpSocket{});
    CHECK(fixture.server.GetNetworkModule()->QueueWelcome(*player));
}

TEST(SameWorldCompoundTeleportRollsBackEveryPositionOnStagingFailure)
{
    Session();
    CGameWorld world("data/maps/test.tmj", 305);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* root = Spawn(world, EMobType::FireflyLarva);
    CPlayer player(sf::TcpSocket{}, 1, "teleport-rollback"); player.Authenticate("teleport-rollback");
    player.SetOwnedEntity(root);
    const auto generation = world.NextEntityGeneration();
    std::vector<std::pair<CEntity*, florrbt::Vector2f>> positions;
    world.ForEachEntity([&](CEntity* entity) { positions.emplace_back(entity, entity->Pos()); });
    CServerTestAccess::FailTransferAfter(world, 2);
    CHECK(!world.TransferPlayerEntityToWorld(player, world, florrbt::Vector2f{500.f, 500.f}));
    for (const auto& [entity, pos] : positions) CHECK(entity->Pos() == pos);
    CHECK(player.GetEntity() == root && world.NextEntityGeneration() == generation);
    const auto before = root->Pos();
    CHECK(world.TransferPlayerEntityToWorld(player, world, florrbt::Vector2f{500.f, 500.f}));
    const auto delta = root->Pos() - before;
    for (const auto& [entity, pos] : positions) CHECK(entity->Pos() == pos + delta);
}

TEST(WorldTransferCostSeparatesDependencyWorkFromCheckpointCopies)
{
    Session();
    for (const size_t count : {size_t{0}, size_t{1000}, size_t{10000}})
    {
        CGameWorld source("data/maps/test.tmj", 501), destination("data/maps/test.tmj", 502);
        source.SetController(nullptr); destination.SetController(nullptr);
        source.ClearEntitiesForRestore(); destination.ClearEntitiesForRestore();
        for (size_t i = 0; i < count; ++i)
            Spawn(source, EMobType::Bee, ERarity::Common, {float(i % 100) * 20.f, float(i / 100) * 20.f});
        CPlayer player(sf::TcpSocket{}, 1, "runtime-player"); player.Authenticate("runtime-player");
        auto* controlled = Spawn(source, EMobType::Bee); player.SetOwnedEntity(controlled);
        const auto same = CWorldTransfer::Move(player, source, source, {500.f, 500.f});
        CHECK(same.committed && !same.recovering);
        CHECK(same.cost.dependencies == 1 && same.cost.dependency_candidates == count + 1);
        CHECK(same.cost.entity_index_entries_copied == 0 && same.cost.spatial_entries_copied == count + 1);
        const auto moved = CWorldTransfer::Move(player, source, destination, {600.f, 600.f});
        CHECK(moved.committed && !moved.recovering && player.GetEntity() == controlled);
        CHECK(moved.cost.dependencies == 1 && moved.cost.dependency_candidates == count + 1);
        CHECK(moved.cost.spatial_entries_copied == count + 1 && moved.cost.entity_index_entries_copied >= count + 1);
        std::printf("TRANSFER_COST entities=%zu same_ms=%.3f cross_ms=%.3f checkpoint_ms=%.3f copied_indices=%zu\n",
            count + 1, same.cost.total_ms, moved.cost.total_ms, moved.cost.checkpoint_ms, moved.cost.entity_index_entries_copied);
    }
}

TEST(CommittedNotificationsCannotReenterOrDestroyTransitionParticipants)
{
    CServerTestAccess fixture;
    auto& source = fixture.World(); auto* player = fixture.Player(source);
    CEntity* original = player->GetEntity();
    auto* module = fixture.server.GetWorldModule();
    auto* target = module->CreateWorld("data/maps/test.tmj", world_controller_keys::open);
    CHECK(target != nullptr); if (!target) return;
    auto* other = Spawn(*target, EMobType::Bee);
    int notices = 0;
    auto controller = std::make_unique<SMutatingMembershipController>();
    controller->on_enter = [&](CGameWorld& world, CPlayer& entering) {
        ++notices;
        CHECK(!world.TransferPlayerEntityToWorld(entering, source, florrbt::Vector2f{1000.f, 1000.f}));
        CHECK(!module->DestroyWorldById(world.GetId()));
        CHECK(!module->SetMainWorld(world.GetId()));
        CHECK(!fixture.server.GetNetworkModule()->KickPlayer(entering.GetId(), "nested"));
        entering.SetOwnedEntity(other);
        CHECK(entering.GetEntity() == original);
        world.SetController(nullptr);
        CHECK(world.GetController() != nullptr);
    };
    target->SetController(std::move(controller));
    CHECK(source.TransferPlayerEntityToWorld(*player, *target, florrbt::Vector2f{500.f, 500.f}));
    CHECK(notices == 1 && player->GetEntity() == original && original->GameWorld() == target);
    CHECK(!player->IsTransitionActive() && !source.IsTransitionActive() && !target->IsTransitionActive());
}

TEST(LiveControllerReplacementGuardsControlAndSessionLifetime)
{
    CServerTestAccess fixture;
    auto& world = fixture.World(); auto* player = fixture.Player(world);
    auto* original = player->GetEntity(); auto* other = Spawn(world, EMobType::Bee);
    auto controller = std::make_unique<SMutatingMembershipController>();
    int notices = 0;
    controller->on_enter = [&](CGameWorld& current, CPlayer& entering) {
        ++notices;
        CHECK(current.IsTransitionActive() && entering.IsTransitionActive());
        CHECK(!fixture.server.GetNetworkModule()->KickPlayer(entering.GetId(), "rebind callback"));
        entering.SetOwnedEntity(other);
        CHECK(entering.GetEntity() == original);
        bool refused = false;
        try { fixture.server.GetNetworkModule()->ClearPlayersForRestore(); }
        catch (const std::logic_error&) { refused = true; }
        CHECK(refused);
    };
    world.SetController(std::move(controller));
    CHECK(notices == 1 && player->GetEntity() == original);
    CHECK(!world.IsTransitionActive() && !player->IsTransitionActive());
    CHECK(player->m_send_buffer.size() > 2);
    CHECK(player->m_send_buffer[2] != static_cast<std::uint8_t>(ServerMessage::Type::Welcome));
}

TEST(TransferredRelicClearsSourceZoneAndRebindsBannedSlotState)
{
    Session();
    CGameWorld source("data/maps/test.tmj", 306), target("data/maps/test.tmj", 307);
    source.SetController(nullptr); target.SetController(nullptr);
    source.ClearEntitiesForRestore(); target.ClearEntitiesForRestore();
    CPlayer player(sf::TcpSocket{}, 1, "relic-transfer"); player.Authenticate("relic-transfer");
    auto* flower = dynamic_cast<CPlayerFlower*>(Spawn(source, EMobType::PlayerFlower)); player.SetOwnedEntity(flower);
    SPetalStats stats; stats.health = 10.f; stats.radius = 2.f;
    auto petal = std::make_unique<CRelicPetal>(2.f, flower, 0, stats, EPetalType::Relic);
    auto* relic = dynamic_cast<CRelicPetal*>(source.InsertEntity(std::move(petal)));
    auto zone = std::make_unique<CStateZone>(&source, flower->Pos(), 20.f,
        CStateZone::MakeStateFactory<CPsionicConnectionState>(1.f, ERarity::Common));
    CEntity* zone_ptr = source.InsertEntity(std::move(zone)); const auto zone_ref = zone_ptr->GetHandle();
    relic->m_state_zone_ref = zone_ref;
    auto ban = std::make_unique<CBanSlotState>(flower, 10.f, 0, ERarity::Common);
    auto* ban_ptr = ban.get(); flower->AddState(std::move(ban));
    CHECK(source.TransferPlayerEntityToWorld(player, target, florrbt::Vector2f{500.f, 500.f}));
    CHECK(zone_ptr->IsMarkedForDes());
    CHECK(ban_ptr->ResolveOwner() == flower);
    flower->RemoveState(ban_ptr);
    CHECK(!flower->GetSlots()[0].IsBanned());
    source.FlushEntityRemovals(); target.FlushEntityRemovals();
    CHECK(source.ResolveEntity(zone_ref) == nullptr && source.GetEntityCount() == 0);
    CHECK(player.GetEntity() == flower);
}
