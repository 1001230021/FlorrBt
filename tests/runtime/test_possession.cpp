#include "support/server_fixture.h"

using namespace runtime_test;

TEST(PossessionRejectsOtherPlayersAndKeepsSameWorldMembership)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    auto* network = fixture.server.GetNetworkModule();
    auto* first = fixture.Player(world, 1);
    auto* second = fixture.Player(world, 2);
    CEntity* original = first->GetEntity();
    auto* occupied = dynamic_cast<CMobBase*>(second->GetEntity());
    IController* occupied_controller = occupied->GetController();
    CHECK(!network->AssignPlayerEntity(first->GetId(), world, occupied->Id()));
    CHECK(first->GetEntity() == original && second->GetEntity() == occupied);
    CHECK(occupied->GetController() == occupied_controller);
    // Keep the remainder independent if an old implementation stole control.
    first->SetOwnedEntity(original);
    auto* removed = Spawn(world, EMobType::Bee);
    removed->MarkForDestroy();
    CHECK(!network->AssignPlayerEntity(first->GetId(), world, removed->Id()));
    first->SetOwnedEntity(original);

    world.SetController(CreateWorldController(world_controller_keys::pvp));
    auto* pvp = dynamic_cast<CAntHelPvpController*>(world.GetController());
    pvp->OnPlayerArrivalCommitted(world, *first);
    const int team = pvp->PlayerTeam(first->GetId());
    first->m_cp_stack.push_back({123, 1, 2});
    auto* target = Spawn(world, EMobType::Bee);
    CHECK(network->AssignPlayerEntity(first->GetId(), world, target->Id()));
    CHECK(first->GetEntity() == target);
    CHECK(pvp->PlayerTeam(first->GetId()) == team && target->Team() == team);
    CHECK(first->m_cp_stack.size() == 1);
    IController* controller = target->GetController();
    CHECK(network->AssignPlayerEntity(first->GetId(), world, target->Id()));
    CHECK(target->GetController() == controller);
}

TEST(PossessionSameWorldKeepsSceneAndControlThroughCleanupAndTicks)
{
    CServerTestAccess fixture; auto& world = fixture.World(); auto* player = fixture.Player(world);
    auto* network = fixture.server.GetNetworkModule();
    CServerTestAccess::ClearTestWalls(world);
    auto* target = Spawn(world, EMobType::Bee, ERarity::Super, {1500.f, 1000.f});
    const auto handle = target->GetHandle();
    CHECK(network->AssignPlayerEntity(player->GetId(), world, target->Id()));
    auto messages = CServerTestAccess::QueuedMessages(*player);
    CHECK(std::any_of(messages.begin(), messages.end(), [](const auto& msg) { return msg.type == ServerMessage::Type::Inventory; }));
    CHECK(std::any_of(messages.begin(), messages.end(), [](const auto& msg) { return msg.type == ServerMessage::Type::OwnerState; }));
    CHECK(std::none_of(messages.begin(), messages.end(), [](const auto& msg) {
        return msg.type == ServerMessage::Type::Welcome || msg.type == ServerMessage::Type::TerrainDelta || msg.type == ServerMessage::Type::TerrainWallRemove;
    }));
    world.FlushEntityRemovals();
    for (int i = 0; i < 40; ++i)
    {
        target->Tick(0.05f);
        CPlayerLifecycleService{}.RespawnDeadControlledEntities(network->GetPlayers(), world, *network);
        CHECK(player->GetEntity() == world.ResolveEntity(handle));
    }
    CHECK(player->IsConnected() && target->IsPlayerControlled() && player->HasNpcInventory());
    player->m_send_buffer.clear(); player->m_send_offset = 0;
    CHECK(world.TransferPlayerEntityToWorld(*player, world, florrbt::Vector2f{1600.f, 1000.f}));
    messages = CServerTestAccess::QueuedMessages(*player);
    CHECK(std::none_of(messages.begin(), messages.end(), [](const auto& msg) { return msg.type == ServerMessage::Type::Welcome; }));
    CHECK(player->GetEntity() == target);
}

TEST(PossessionCrossWorldStillInitializesDestinationScene)
{
    CServerTestAccess fixture; auto* player = fixture.Player(fixture.World());
    auto* destination = fixture.server.GetWorldModule()->CreateWorld("data/maps/test.tmj", world_controller_keys::open);
    CHECK(destination); if (!destination) return;
    auto* target = Spawn(*destination, EMobType::MechaFlower, ERarity::Super);
    CHECK(fixture.server.GetNetworkModule()->AssignPlayerEntity(player->GetId(), *destination, target->Id()));
    const auto messages = CServerTestAccess::QueuedMessages(*player);
    const auto welcome = std::find_if(messages.begin(), messages.end(), [](const auto& msg) { return msg.type == ServerMessage::Type::Welcome; });
    CHECK(welcome != messages.end());
    if (welcome != messages.end())
        CHECK(welcome->world_id == destination->GetId() && welcome->owner_entity_id == target->Id());
    CHECK(player->GetEntity() == target && target->IsPlayerControlled() && player->HasNpcInventory());
}

TEST(LarvaControlUsesTheHeadForEverySegmentAndPreservesInventory)
{
    CServerTestAccess fixture; auto& world = fixture.World(); auto* player = fixture.Player(world);
    auto* network = fixture.server.GetNetworkModule();
    CServerTestAccess::ClearTestWalls(world);
    auto* root = Spawn(world, EMobType::FireflyLarva, ERarity::Super, {2000.f, 1000.f});
    auto* assembly = dynamic_cast<IMultiSegmentRootMob*>(root);
    CHECK(assembly && assembly->GetSegmentReferences().size() == 5); if (!assembly) return;
    const auto parts = assembly->GetSegmentReferences();
    const auto root_ref = root->GetHandle();
    const auto* original_ai = root->GetController();
    CHECK(network->AssignPlayerEntity(player->GetId(), world, parts.front().entity_ref.id));
    CHECK(player->GetEntity() == root && root->IsPlayerControlled());
    CHECK(root->SuspendedController() == original_ai);
    const auto scope = player->GetInventoryAccountName();
    const auto* player_controller = root->GetController();
    for (const auto& part : parts)
    {
        CHECK(network->AssignPlayerEntity(player->GetId(), world, part.entity_ref.id));
        CHECK(player->GetEntity() == root && root->GetController() == player_controller);
        CHECK(player->GetInventoryAccountName() == scope);
        auto* body = dynamic_cast<CMobBase*>(world.ResolveEntity(part.entity_ref));
        CHECK(body && !body->IsPlayerControlled() && !body->HasPlayerControlLease());
    }
    CHECK(network->AssignPlayerEntity(player->GetId(), world, root->Id()));
    ClientOperate move; move.type = ClientOperate::Type::Input; move.move_y = 127; move.move_x = 0;
    CHECK(player->HandleOperate(move));
    const auto before = root->Pos();
    for (int i = 0; i < 40; ++i)
    {
        world.Tick(0.05f);
        CPlayerLifecycleService{}.RespawnDeadControlledEntities(network->GetPlayers(), world, *network);
        CHECK(player->GetEntity() == world.ResolveEntity(root_ref));
    }
    CHECK(DistanceSq(before, root->Pos()) > 100.f);
    CHECK(assembly->GetSegmentReferences().size() == parts.size());
    for (const auto& part : parts) CHECK(world.ResolveEntity(part.entity_ref) != nullptr);
    const auto* skills = dynamic_cast<ISkillCasterMob*>(root); CHECK(skills && skills->GetSkillCount() == 1);
    CHECK(network->KickPlayer(player->GetId(), "offline larva release"));
    world.FlushEntityRemovals();
    CHECK(world.ResolveEntity(root_ref) == root && root->GetController() == original_ai);
    for (const auto& part : parts) CHECK(world.ResolveEntity(part.entity_ref) != nullptr);
}

TEST(LarvaControlCannotStealAnotherPlayersHeadOrLegacyBody)
{
    CServerTestAccess fixture; auto& world = fixture.World();
    auto* first = fixture.Player(world, 1); auto* second = fixture.Player(world, 2);
    auto* network = fixture.server.GetNetworkModule();
    auto* root = Spawn(world, EMobType::FireflyLarva);
    auto* assembly = dynamic_cast<IMultiSegmentRootMob*>(root); CHECK(assembly); if (!assembly) return;
    const auto parts = assembly->GetSegmentReferences();
    CHECK(network->AssignPlayerEntity(first->GetId(), world, root->Id()));
    auto* second_original = second->GetEntity();
    for (const auto& part : parts) CHECK(!network->AssignPlayerEntity(second->GetId(), world, part.entity_ref.id));
    CHECK(second->GetEntity() == second_original && !second_original->IsMarkedForDes());
    // 兼容旧会话已经单独持有体节的情况，不能从另一部位抢占整条生物。
    first->SetOwnedEntity(world.ResolveEntity(parts.front().entity_ref));
    CHECK(!network->AssignPlayerEntity(second->GetId(), world, root->Id()));
    CHECK(!network->AssignPlayerEntity(second->GetId(), world, parts.back().entity_ref.id));
    CHECK(second->GetEntity() == second_original);
}

TEST(LarvaLegacyBodyControlSurvivesReloadNormalizationAndLogout)
{
    CServerTestAccess fixture; auto& world = fixture.World(); auto* player = fixture.Player(world);
    auto* network = fixture.server.GetNetworkModule();
    auto* root = Spawn(world, EMobType::FireflyLarva);
    const auto root_ref = root->GetHandle();
    auto* assembly = dynamic_cast<IMultiSegmentRootMob*>(root); CHECK(assembly); if (!assembly) return;
    const auto parts = assembly->GetSegmentReferences();
    auto* body = dynamic_cast<CMobBase*>(world.ResolveEntity(parts.front().entity_ref)); CHECK(body); if (!body) return;
    auto* old_flower = player->GetEntity();
    player->SetOwnedEntity(body); body->AcquirePlayerControl(std::make_unique<CPlayerController>(), {});
    old_flower->MarkForDestroy(EEntityRemovalReason::Replaced); world.FlushEntityRemovals();
    const auto path = Session().directory / "legacy-larva-control.json"; std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    player = network->FindPlayerById(1);
    root = dynamic_cast<CMobBase*>(world.ResolveEntity(root_ref));
    body = dynamic_cast<CMobBase*>(world.ResolveEntity(parts.front().entity_ref));
    CHECK(player && root && body); if (!player || !root || !body) return;
    CHECK(player->GetEntity() == body && body->IsPlayerControlled());
    CHECK(network->AssignPlayerEntity(player->GetId(), world, parts.back().entity_ref.id));
    world.FlushEntityRemovals();
    CHECK(player->GetEntity() == root && root->IsPlayerControlled());
    CHECK(!body->IsPlayerControlled() && !body->HasPlayerControlLease());
    for (const auto& part : parts) CHECK(world.ResolveEntity(part.entity_ref) != nullptr);
    // 旧体节会话直接登出也必须只撤销控制，不能触发整个多节体的级联删除。
    root->ReleasePlayerControl(FindMobPrototype(EMobType::FireflyLarva)->m_controller_factory(root->GetRarity()));
    player->SetOwnedEntity(body); body->AcquirePlayerControl(std::make_unique<CPlayerController>(), {});
    CHECK(network->KickPlayer(player->GetId(), "offline legacy larva logout"));
    world.FlushEntityRemovals();
    CHECK(world.ResolveEntity(root_ref) == root && !root->IsMarkedForDes());
    for (const auto& part : parts) CHECK(world.ResolveEntity(part.entity_ref) != nullptr);
}

TEST(PossessionReleaseRestoresOriginalAiAndRemovesPlayerBodyWithoutDefeat)
{
    struct CRemovalProbe final : IGameController
    {
        int defeated = 0;
        std::vector<EEntityRemovalReason> removed;
        std::string_view SnapshotKey() const override { return "test.control_release"; }
        void OnTick(CGameWorld&, float) override {}
        void OnMobDefeated(CGameWorld&, CMobBase&) override { ++defeated; }
        void OnEntityRemoved(CGameWorld&, CEntity&, EEntityRemovalReason reason) override { removed.push_back(reason); }
    };
    CServerTestAccess fixture;
    auto& world = fixture.World();
    auto* player = fixture.Player(world);
    auto probe = std::make_unique<CRemovalProbe>(); auto* observer = probe.get();
    world.SetController(std::move(probe), false);
    auto* original = player->GetEntity(); const auto original_ref = original->GetHandle();
    const auto inventory = CAccountDataStore::GetInventory(player->GetProgressAccountName());
    auto* bee = Spawn(world, EMobType::Bee); bee->SetTeam(27);
    auto* original_ai = bee->GetController();
    CHECK(original_ai && !original_ai->IsPlayerControlled());
    auto* network = fixture.server.GetNetworkModule();
    CHECK(network->AssignPlayerEntity(player->GetId(), world, bee->Id()));
    CHECK(bee->IsPlayerControlled() && bee->HasPlayerControlLease());
    CHECK(bee->SuspendedController() == original_ai);
    CHECK(original->IsMarkedForDes() && original->RemovalReason() == EEntityRemovalReason::Replaced);
    world.FlushEntityRemovals();
    CHECK(world.ResolveEntity(original_ref) == nullptr && observer->defeated == 0);
    CHECK(CAccountDataStore::GetInventory(player->GetProgressAccountName()) == inventory);
    bee->SetTeam(99);
    auto* next = Spawn(world, EMobType::Bee);
    CHECK(network->AssignPlayerEntity(player->GetId(), world, next->Id()));
    CHECK(!bee->IsMarkedForDes() && !bee->IsPlayerControlled() && !bee->HasPlayerControlLease());
    CHECK(bee->GetController() == original_ai && bee->Team() == 27);
    CHECK(observer->defeated == 0 && player->GetEntity() == next);
}

TEST(PossessionReleaseWithoutDefaultAiIsNotAKill)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    auto* player = fixture.Player(world);
    auto* egg = Spawn(world, EMobType::AntEgg);
    CHECK(egg->GetController() == nullptr);
    auto* network = fixture.server.GetNetworkModule();
    CHECK(network->AssignPlayerEntity(player->GetId(), world, egg->Id()));
    const auto egg_ref = egg->GetHandle(); const float health = egg->Health();
    const auto inventory = CAccountDataStore::GetInventory(player->GetProgressAccountName());
    auto* next = Spawn(world, EMobType::Bee);
    CHECK(network->AssignPlayerEntity(player->GetId(), world, next->Id()));
    CHECK(egg->IsMarkedForDes() && egg->RemovalReason() == EEntityRemovalReason::Replaced);
    CHECK(egg->Health() == health && egg->HasTag(EEntityTag::NoDefeatRewards));
    world.FlushEntityRemovals();
    CHECK(world.ResolveEntity(egg_ref) == nullptr);
    CHECK(CAccountDataStore::GetInventory(player->GetProgressAccountName()) == inventory);
    CHECK(player->GetEntity() == next);
}

TEST(PossessionSuspendedAiSurvivesHotReload)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    auto* player = fixture.Player(world);
    auto* bee = Spawn(world, EMobType::Bee);
    bee->Tick(0.01f); bee->SetTeam(23);
    const auto reference = bee->GetHandle();
    const std::string original_key(bee->GetController()->SnapshotKey());
    CJsonOwner before = MakeJsonObject(); CSnapshotWriter before_writer(before.get());
    bee->GetController()->CaptureSnapshot(before_writer);
    CHECK(fixture.server.GetNetworkModule()->AssignPlayerEntity(player->GetId(), world, bee->Id()));
    const auto path = Session().directory / "control-lease.json";
    std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    bee = dynamic_cast<CMobBase*>(world.ResolveEntity(reference));
    CHECK(bee && bee->HasPlayerControlLease() && bee->SuspendedController());
    if (!bee || !bee->SuspendedController()) return;
    CJsonOwner after = MakeJsonObject(); CSnapshotWriter after_writer(after.get());
    bee->SuspendedController()->CaptureSnapshot(after_writer);
    CHECK(json_equal(before.get(), after.get()) && bee->ControlReturnTeam() == 23);
    player = nullptr;
    for (const auto& candidate : fixture.server.GetNetworkModule()->GetPlayers())
        if (candidate && candidate->GetId() == 1) player = candidate.get();
    auto* next = Spawn(world, EMobType::Bee);
    CHECK(player && fixture.server.GetNetworkModule()->AssignPlayerEntity(player->GetId(), world, next->Id()));
    CHECK(!bee->IsMarkedForDes() && !bee->IsPlayerControlled() && bee->GetController()->SnapshotKey() == original_key);
    CHECK(bee->Team() == 23);
}

TEST(NpcInventorySeparatesPresetCardsAndLootFromFormalAccount)
{
    CServerTestAccess fixture;
    auto& world = fixture.World(); auto* player = fixture.Player(world);
    auto* npc = dynamic_cast<CFlower*>(Spawn(world, EMobType::MechaFlower));
    CHECK(npc != nullptr); if (!npc) return;
    npc->LoadPetalSlot(0, FindPetalPrototype(EPetalType::Basic), ERarity::Common);
    CAccountDataStore::AddItem(player->GetAccountName(), static_cast<uint8_t>(EPetalType::Leaf), static_cast<uint8_t>(ERarity::Super), 1);
    const auto formal_inventory = CAccountDataStore::GetInventory(player->GetAccountName());
    const auto formal_slots = CAccountDataStore::GetSlots(player->GetAccountName());
    CHECK(fixture.server.GetNetworkModule()->AssignPlayerEntity(player->GetId(), world, npc->Id()));
    CHECK(player->HasNpcInventory() && player->HasIsolatedInventory() && !player->HasIsolatedProgress());
    const auto temporary = player->GetInventoryAccountName();
    CHECK(temporary != player->GetAccountName() && CAccountDataStore::GetInventory(temporary).empty());
    CHECK(!player->TryEquipPetal(0, static_cast<uint8_t>(EPetalType::Leaf), static_cast<uint8_t>(ERarity::Super)));
    CHECK(player->TryUnequipPetal(0));
    CHECK(CAccountDataStore::HasItem(temporary, static_cast<uint8_t>(EPetalType::Basic), static_cast<uint8_t>(ERarity::Common)));
    auto drop = std::make_unique<CDrop>(&world, npc->Pos(), EPetalType::Rose, ERarity::Common);
    drop->RestoreRuntime(0.f, 0.f, 30.f);
    auto* loot = static_cast<CDrop*>(world.InsertEntity(std::move(drop)));
    CHECK(loot->PickUpTo(*player));
    CHECK(CAccountDataStore::HasItem(temporary, static_cast<uint8_t>(EPetalType::Rose), static_cast<uint8_t>(ERarity::Common)));
    auto* next = Spawn(world, EMobType::Bee);
    CHECK(fixture.server.GetNetworkModule()->AssignPlayerEntity(player->GetId(), world, next->Id()));
    SPlayerAccount discarded; CHECK(!CAccountDataStore::CaptureSandboxAccount(temporary, discarded));
    CHECK(npc->GetSlots()[0].m_p_proto && npc->GetSlots()[0].m_p_proto->m_type == EPetalType::Basic);
    CHECK(!npc->IsPlayerControlled() && !npc->IsMarkedForDes());
    CHECK(CAccountDataStore::GetInventory(player->GetAccountName()) == formal_inventory);
    CHECK(CAccountDataStore::GetSlots(player->GetAccountName()) == formal_slots);
    CAccountDataStore::TakeItem(player->GetAccountName(), static_cast<uint8_t>(EPetalType::Leaf), static_cast<uint8_t>(ERarity::Super), 1);
}

TEST(NpcInventorySurvivesRetainedSessionAndReloadThenEndsOnLogout)
{
    CServerTestAccess fixture;
    auto& world = fixture.World(); auto* player = fixture.Player(world);
    auto* npc = dynamic_cast<CFlower*>(Spawn(world, EMobType::MechaFlower));
    CHECK(npc != nullptr); if (!npc) return;
    npc->LoadPetalSlot(0, FindPetalPrototype(EPetalType::Basic), ERarity::Common);
    CHECK(fixture.server.GetNetworkModule()->AssignPlayerEntity(player->GetId(), world, npc->Id()));
    const auto npc_ref = npc->GetHandle(); const auto scope = player->GetInventoryAccountName();
    CHECK(player->TryUnequipPetal(0));
    CAccountDataStore::AddItem(scope, static_cast<uint8_t>(EPetalType::Rose), static_cast<uint8_t>(ERarity::Rare), 3);
    std::uint64_t revision = 0, last = 0; CHECK(CAccountDataStore::GetEconomyCounters(scope, revision, last));
    const auto receipt = CAccountDataStore::ExecuteEconomyRequest(scope, {1, revision, scope}, EEconomyOperation::Loadout, "00",
        [](SCraftResult&) { return EEconomyOutcome::Completed; });
    CHECK(receipt.has_receipt);
    const auto inventory = CAccountDataStore::GetInventory(scope);
    player->DetachSocket(); CHECK(player->GetInventoryAccountName() == scope);
    const auto path = Session().directory / "npc-inventory.json"; std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    player = fixture.server.GetNetworkModule()->FindPlayerById(1);
    npc = dynamic_cast<CFlower*>(world.ResolveEntity(npc_ref));
    CHECK(player && npc); if (!player || !npc) return;
    CHECK(player->HasNpcInventory() && player->GetInventoryAccountName() == scope);
    CHECK(CAccountDataStore::GetInventory(scope) == inventory);
    SEconomyReceipt restored; CHECK(CAccountDataStore::FindEconomyReceipt(scope, 1, restored));
    CHECK(CAccountDataStore::EconomyReceiptCommitted(restored));
    CHECK(!npc->GetSlots()[0].m_p_proto && npc->ControlReturnEquipment());
    CHECK(fixture.server.GetNetworkModule()->KickPlayer(1, "offline NPC cleanup test"));
    CHECK(world.ResolveEntity(npc_ref) == npc && !npc->IsPlayerControlled());
    CHECK(npc->GetSlots()[0].m_p_proto && npc->GetSlots()[0].m_p_proto->m_type == EPetalType::Basic);
    SPlayerAccount expired; CHECK(!CAccountDataStore::CaptureSandboxAccount(scope, expired));
}

TEST(NpcInventoryRejectsOldDropsAndOldDamageScopeAfterControlChanges)
{
    CServerTestAccess fixture;
    auto& world = fixture.World(); auto* player = fixture.Player(world);
    auto owned = std::make_unique<CDrop>(&world, player->GetEntity()->Pos(), EPetalType::Basic, ERarity::Common, player->GetId());
    auto* formal_drop = static_cast<CDrop*>(world.InsertEntity(std::move(owned)));
    CHECK(formal_drop->IsOwnedBy(*player));
    auto* npc = Spawn(world, EMobType::Bee);
    CHECK(fixture.server.GetNetworkModule()->AssignPlayerEntity(player->GetId(), world, npc->Id()));
    CHECK(!formal_drop->IsOwnedBy(*player));
    CDamageData credit{player->GetAccountName(), 10.f, 120.f, player->GetProgressAccountName(), player->GetInventoryAccountName()};
    CHECK(credit.MatchesInventoryScope(*player));
    auto local = std::make_unique<CDrop>(&world, npc->Pos(), EPetalType::Basic, ERarity::Common, player->GetId());
    auto* npc_drop = static_cast<CDrop*>(world.InsertEntity(std::move(local)));
    CHECK(npc_drop->IsOwnedBy(*player));
    auto* native = Spawn(world, EMobType::PlayerFlower);
    CHECK(fixture.server.GetNetworkModule()->AssignPlayerEntity(player->GetId(), world, native->Id()));
    CHECK(!player->HasNpcInventory() && player->GetInventoryAccountName() == player->GetAccountName());
    CHECK(formal_drop->IsOwnedBy(*player) && !npc_drop->IsOwnedBy(*player));
    CHECK(!credit.MatchesInventoryScope(*player));
}

TEST(StandaloneSnapshotBuildDoesNotRetainPreviousWorldState)
{
    Session();
    CGameWorld world("data/maps/test.tmj", 113);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    CPlayer player(sf::TcpSocket{}, 1, "snapshot-cache");
    player.Authenticate("snapshot-cache");
    auto* owner = Spawn(world, EMobType::Bee);
    player.SetOwnedEntity(owner);
    CSnapshotService service;
    CSnapshotService::SBuildResult first, second;
    CHECK(service.BuildSnapshot(player, 42, first));
    owner->Pos().x += 100.f;
    CHECK(service.BuildSnapshot(player, 42, second));
    CHECK(second.message.entities.front().pos == owner->Pos());
    CHECK(second.message.entities.front().pos != first.message.entities.front().pos);
}

TEST(SnapshotMandatoryOwnerIsUniqueAndRemovedOwnersAreRejected)
{
    Session();
    CGameWorld world("data/maps/test.tmj", 114);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    CPlayer player(sf::TcpSocket{}, 1, "snapshot-titan");
    player.Authenticate("snapshot-titan");
    auto* owner = Spawn(world, EMobType::Titan);
    player.SetOwnedEntity(owner);
    CSnapshotService service;
    CSnapshotService::SBuildResult result;
    CHECK(service.BuildSnapshot(player, 43, result));
    CHECK(result.message.entities.size() == 1);
    CHECK(result.visible_count == 1);
    owner->MarkForDestroy();
    CHECK(!service.BuildSnapshot(player, 44, result));
}

TEST(SnapshotVisibilityAuthorizationPrecedesSquadAndTitanPriority)
{
    struct CVisibilityProbe final : IGameController
    {
        bool allow = false;
        void OnTick(CGameWorld&, float) override {}
        std::string_view SnapshotKey() const override { return "test.visibility"; }
        bool SnapshotEntityVisibleToPlayer(CGameWorld&, const CPlayer&, const CEntity&) const override { return allow; }
    };
    CServerTestAccess fixture;
    auto& world = fixture.World(); world.ConfigureExtensions({true, false, false});
    auto* player = fixture.Player(world, 1); auto* teammate = fixture.Player(world, 2);
    auto* squads = fixture.server.Extensions().Globals().Find<CPartyExtension>();
    CHECK(squads && squads->Invite(*player, *teammate) && squads->Accept(*teammate, *player));
    auto* titan = Spawn(world, EMobType::Titan, ERarity::Common, player->GetEntity()->Pos());
    auto policy = std::make_unique<CVisibilityProbe>(); auto* visibility = policy.get();
    world.SetController(std::move(policy), false);
    CSnapshotService service; CSnapshotService::SBuildResult result;
    CHECK(service.BuildSnapshot(*player, 1, result));
    CHECK(result.message.entities.size() == 1 && result.visible_count == 1);
    CHECK(result.message.entities.front().entity_id == static_cast<net_entity_id>(player->GetEntity()->Id()));
    visibility->allow = true;
    CHECK(service.BuildSnapshot(*player, 2, result));
    const auto present = [&](int id) {
        return std::any_of(result.message.entities.begin(), result.message.entities.end(),
                           [&](const auto& entity) { return entity.entity_id == static_cast<net_entity_id>(id); });
    };
    CHECK(present(teammate->GetEntity()->Id()) && present(titan->Id()));
}
