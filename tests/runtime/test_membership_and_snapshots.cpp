#include "support/transition_controllers.h"

using namespace runtime_test;

TEST(SpawnArrivalRemovalDoesNotLeaveEnvironmentSynchronizationWithDanglingActor)
{
    class CRemoveSpawn final : public IGameController
    {
      public:
        void OnTick(CGameWorld&, float) override {}
        std::string_view SnapshotKey() const override { return "test.remove_spawn"; }
        void OnPlayerEntityReady(CGameWorld& world, CPlayer&, CPlayerFlower& flower, EPlayerSpawnReason) override
        {
            flower.MarkForDestroy();
            world.FlushEntityRemovals();
        }
    };
    CServerTestAccess fixture;
    auto& world = fixture.World();
    auto* player = fixture.Player(world);
    world.SetController(std::make_unique<CRemoveSpawn>());
    CPlayerLifecycleService lifecycle;
    CHECK(lifecycle.SpawnPlayer(*player, world, EPlayerSpawnReason::Respawn) == nullptr);
    CHECK(player->GetEntity() == nullptr);
}

TEST(PossessionPreflightIsSideEffectFreeAndCommitClearsOnlyCrossWorldCheckpoints)
{
    CServerTestAccess fixture;
    auto& source = fixture.World();
    auto* target = fixture.server.GetWorldModule()->CreateWorld("data/maps/test.tmj", world_controller_keys::open);
    CHECK(target != nullptr); if (!target) return;
    target->SetController(nullptr); target->ClearEntitiesForRestore();
    auto* player = fixture.Player(source);
    CEntity* original = player->GetEntity();
    auto* network = fixture.server.GetNetworkModule();
    for (bool remove_now : {false, true})
    {
        auto* candidate = Spawn(*target, EMobType::Bee);
        const auto candidate_ref = candidate->GetHandle();
        IController* old_controller = candidate->GetController();
        auto hook = std::make_unique<SMutatingMembershipController>();
        hook->preflight = [remove_now](const SPlayerTransitionView&, EPlayerTransitionSide, std::string& error) {
            if (remove_now) throw std::runtime_error("preflight failure");
            error = "preflight rejected"; return false;
        };
        hook->on_leave = [&, candidate_ref, remove_now](CGameWorld&, CPlayer&) {
            target->ResolveEntity(candidate_ref)->MarkForDestroy();
            if (remove_now) target->FlushEntityRemovals();
        };
        // Installing a probe is not itself the transition under test. Live
        // controller replacement now correctly dispatches departure/arrival.
        source.SetController(std::move(hook), false);
        CHECK(!network->AssignPlayerEntity(player->GetId(), *target, candidate_ref.id));
        CHECK(player->GetEntity() == original);
        CHECK(candidate->GetController() == old_controller && !candidate->IsMarkedForDes());
        candidate->MarkForDestroy();
        target->FlushEntityRemovals();
        CHECK(target->ResolveEntity(candidate_ref) == nullptr);
    }
    source.SetController(nullptr, false);
    player->m_cp_stack.push_back({123, 1, 2});
    auto enter_hook = std::make_unique<SMutatingMembershipController>();
    enter_hook->on_enter = [](CGameWorld& world, CPlayer& entering) {
        entering.GetEntity()->MarkForDestroy();
        world.FlushEntityRemovals();
    };
    target->SetController(std::move(enter_hook));
    auto* candidate = Spawn(*target, EMobType::Bee);
    CHECK(network->AssignPlayerEntity(player->GetId(), *target, candidate->Id()));
    CHECK(player->GetEntity() == nullptr && player->HasOwnedEntity());
    CHECK(player->m_cp_stack.empty());
    target->SetController(nullptr);
    player->SetOwnedEntity(original);
    player->m_cp_stack.push_back({123, 1, 2});
    candidate = Spawn(*target, EMobType::Bee);
    CHECK(network->AssignPlayerEntity(player->GetId(), *target, candidate->Id()));
    CHECK(player->GetEntity() == candidate && player->m_cp_stack.empty());
    auto death_hook = std::make_unique<SMutatingMembershipController>();
    death_hook->on_enter = [](CGameWorld&, CPlayer& entering) {
        dynamic_cast<CPlayerFlower*>(entering.GetEntity())->EnterDeathState();
    };
    target->SetController(std::move(death_hook), false);
    auto* dying_flower = Spawn(*target, EMobType::PlayerFlower);
    CHECK(network->AssignPlayerEntity(player->GetId(), *target, dying_flower->Id()));
    CHECK(player->GetEntity() == dying_flower && dying_flower->IsDead());
}

TEST(CommittedArrivalMayRemoveTheEntityWithoutReturningADanglingPointer)
{
    Session();
    CGameWorld source("data/maps/test.tmj", 115), target("data/maps/test.tmj", 116);
    source.SetController(nullptr); target.SetController(nullptr);
    source.ClearEntitiesForRestore(); target.ClearEntitiesForRestore();
    CPlayer player(sf::TcpSocket{}, 1, "enter-hook-transfer");
    player.Authenticate("enter-hook-transfer");
    auto controller = std::make_unique<SMutatingMembershipController>();
    controller->on_enter = [](CGameWorld& world, CPlayer& entering) {
        entering.GetEntity()->MarkForDestroy();
        world.FlushEntityRemovals();
    };
    target.SetController(std::move(controller));
    player.SetOwnedEntity(Spawn(source, EMobType::Bee));
    const auto committed = source.TransferPlayerEntityToWorld(player, target, florrbt::Vector2f{500.f, 500.f});
    CHECK(committed && !committed.entity.IsValid());
    CHECK(player.GetEntity() == nullptr && player.HasOwnedEntity());
    CHECK(source.GetEntityCount() == 0 && target.GetEntityCount() == 0);
    auto death_hook = std::make_unique<SMutatingMembershipController>();
    death_hook->on_enter = [](CGameWorld&, CPlayer& entering) {
        dynamic_cast<CPlayerFlower*>(entering.GetEntity())->EnterDeathState();
    };
    target.SetController(std::move(death_hook));
    auto* dying_flower = Spawn(source, EMobType::PlayerFlower);
    player.SetOwnedEntity(dying_flower);
    CHECK(source.TransferPlayerEntityToWorld(player, target, florrbt::Vector2f{500.f, 500.f}));
    CHECK(player.GetEntity() == dying_flower && dying_flower->IsDead());
}

TEST(DroppingPlayerDoesNotReuseEntityDeletedByLeaveHook)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    auto* player = fixture.Player(world);
    const auto entity_ref = player->GetEntity()->GetHandle();
    int calls = 0;
    world.SetController(std::make_unique<SDestructiveLeaveController>(&calls, true));
    CHECK(fixture.server.GetNetworkModule()->KickPlayer(player->GetId(), "offline regression"));
    CHECK(calls == 1 && world.ResolveEntity(entity_ref) == nullptr);
    CHECK(fixture.server.GetNetworkModule()->GetPlayers().empty());
}

TEST(SnapshotBatchesShareAnImmutablePassAndReleaseCachedPointers)
{
    Session();
    CGameWorld world("data/maps/test.tmj", 117);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    CPlayer first(sf::TcpSocket{}, 1, "snapshot-batch-first"), second(sf::TcpSocket{}, 2, "snapshot-batch-second");
    first.Authenticate("snapshot-batch-first"); second.Authenticate("snapshot-batch-second");
    auto* first_mob = Spawn(world, EMobType::Bee);
    auto* second_mob = Spawn(world, EMobType::Bee);
    first.SetOwnedEntity(first_mob); second.SetOwnedEntity(second_mob);
    CSnapshotService service;
    CSnapshotService::SBuildResult first_result, second_result;
    {
        CSnapshotService::CBuildBatch batch;
        CHECK(service.BuildSnapshot(first, 0, first_result, batch));
        CHECK(service.BuildSnapshot(second, 0, second_result, batch));
        CHECK(first_result.message.entities.size() == 2 && second_result.message.entities.size() == 2);
        for (const auto& entity : second_result.message.entities)
            CHECK(((entity.flags & static_cast<std::uint16_t>(ServerEntityFlag::Owner)) != 0) ==
                  (entity.entity_id == static_cast<net_entity_id>(second_mob->Id())));
    }
    first_mob->Pos().x += 10.f;
    CSnapshotService::CBuildBatch next_batch;
    CHECK(service.BuildSnapshot(first, 0, first_result, next_batch));
    CHECK(first_result.message.entities.front().pos == first_mob->Pos());
}

TEST(SparseRestoredPlayerIdsDoNotAllocateEveryMissingId)
{
    CServerTestAccess fixture;
    fixture.CheckSparsePlayerIds();
}

TEST(SnapshotPreflightRejectsDuplicateControlAndUnallocatablePlayerIds)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    auto* first = fixture.Player(world, 1);
    auto* second = fixture.Player(world, 2);
    CEntity* first_owner = first->GetEntity();
    CEntity* second_owner = second->GetEntity();
    const auto path = Session().directory / "duplicate-control.json";
    std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    auto original = LoadJsonFile(path, error);
    CHECK(original != nullptr); if (!original) return;
    for (bool duplicate_control : {true, false})
    {
        CJsonOwner data(json_deep_copy(original.get()));
        json_t* players = json_object_get(json_object_get(json_object_get(data.get(), "sections"), "players"), "data");
        CHECK(json_array_size(players) == 2); if (json_array_size(players) != 2) return;
        json_t* changed = json_array_get(players, 1);
        if (duplicate_control)
            for (const char* key : {"entity_id", "entity_generation", "world_id", "world_instance_generation"})
                json_object_set(changed, key, json_object_get(json_array_get(players, 0), key));
        else
            json_object_set_new(changed, "player_id", json_integer(std::numeric_limits<int>::max()));
        CHECK(WriteJsonAtomically(path, data.get(), error));
        CHECK(!CHotReloadSnapshotService::Restore(fixture.server, path, error));
        CHECK(!error.empty());
        auto* current_first = fixture.server.GetNetworkModule()->FindPlayerById(1);
        auto* current_second = fixture.server.GetNetworkModule()->FindPlayerById(2);
        CHECK(current_first == first && current_second == second);
        CHECK(current_first && current_first->GetEntity() == first_owner);
        CHECK(current_second && current_second->GetEntity() == second_owner);
    }
}

TEST(SnapshotsKeepDeadPlayerFlowersVisibleUntilRemoval)
{
    Session();
    CGameWorld world("data/maps/test.tmj", 118);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    CPlayer player(sf::TcpSocket{}, 1, "dead-owner-snapshot");
    player.Authenticate("dead-owner-snapshot");
    auto* owner = dynamic_cast<CPlayerFlower*>(Spawn(world, EMobType::PlayerFlower));
    auto* other = dynamic_cast<CPlayerFlower*>(Spawn(world, EMobType::PlayerFlower));
    player.SetOwnedEntity(owner);
    owner->EnterDeathState(); other->EnterDeathState();
    CHECK(owner->IsDead() && other->IsDead() && !owner->IsMarkedForDes());
    CSnapshotService service;
    CSnapshotService::SBuildResult result;
    CHECK(service.BuildSnapshot(player, 45, result));
    CHECK(result.message.entities.size() == 2);
    for (const auto& entity : result.message.entities)
        CHECK((entity.flags & static_cast<std::uint16_t>(ServerEntityFlag::Dead)) != 0);
}
