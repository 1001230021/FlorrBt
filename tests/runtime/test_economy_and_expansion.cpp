#include "support/server_fixture.h"

using namespace runtime_test;

TEST(EconomyForgeTransfersEquippedUniqueOnceAndPublishesAfterSave)
{
    CServerTestAccess fixture;
    auto& world = fixture.World(); auto* player = fixture.Player(world);
    const auto type = static_cast<uint8_t>(EPetalType::Basic);
    const auto super = static_cast<uint8_t>(ERarity::Super), unique = static_cast<uint8_t>(ERarity::Unique);
    std::string error;
    CHECK(CAccountDataStore::InitializeUniqueOwnership(Session().directory / "forge-legacy-absent.json", &error));
    CHECK(CAccountDataStore::CommitRegistration("forge-old-owner", "offline-fixture-hash", "", "", &error));
    CAccountDataStore::AddItem("forge-old-owner", type, super, 5);
    CHECK(CAccountDataStore::ExchangeUniquePetal("forge-old-owner", 5, type));
    CHECK(CAccountDataStore::TakeItem("forge-old-owner", type, unique, 1));
    CAccountDataStore::SetSlot("forge-old-owner", 0, type, unique);
    auto previous = std::make_unique<CPlayer>(sf::TcpSocket{}, 2, "forge-old-owner");
    previous->Authenticate("forge-old-owner");
    auto* previous_flower = dynamic_cast<CFlower*>(Spawn(world, EMobType::PlayerFlower));
    previous->SetOwnedEntity(previous_flower);
    previous->LoadSavedSlots();
    CHECK(fixture.server.GetNetworkModule()->InsertRestoredPlayer(std::move(previous)));
    CHECK(previous_flower->GetSlots()[0].m_p_proto != nullptr);
    CHECK(Spawn(world, EMobType::Titan, ERarity::Common, player->GetEntity()->Pos()) != nullptr);
    CAccountDataStore::AddItem(player->GetAccountName(), type, super, 5);
    CHECK(CAccountDataStore::Flush());
    auto request = CServerTestAccess::EconomyRequest(fixture, *player, EEconomyOperation::Forge);
    request.petal_type = type; request.rarity = super; request.count = 5;
    auto* chat = fixture.server.Extensions().Globals().Find<IChatService>();
    CHECK(chat != nullptr); if (!chat) return;
    const auto history_size = chat->History().size();
    {
        CAccountDataStore::CSaveBatch hold;
        CServerTestAccess::SendEconomy(fixture, *player, request, false);
        fixture.server.PublishCommittedPetalReports();
        CHECK(chat->History().size() == history_size);
    }
    CHECK(!previous_flower->GetSlots()[0].m_p_proto);
    CHECK(CAccountDataStore::GetSlots("forge-old-owner")[0].petal_type == 0);
    CHECK(CAccountDataStore::HasItem("forge-old-owner", type, super, 4));
    const auto* owner = CAccountDataStore::FindUniqueOwner(EPetalType::Basic);
    CHECK(owner && owner->owner == player->GetAccountName());
    const auto inventory = CAccountDataStore::GetInventory(player->GetAccountName());
    const auto previous_inventory = CAccountDataStore::GetInventory("forge-old-owner");
    const auto cooldown = fixture.server.GetTitanForgeCooldowns();
    CHECK(CAccountDataStore::Flush());
    fixture.server.PublishCommittedPetalReports();
    CHECK(chat->History().size() == history_size + 1);
    CServerTestAccess::SendEconomy(fixture, *player, request);
    CServerTestAccess::SendEconomy(fixture, *player, request);
    fixture.server.PublishCommittedPetalReports();
    CHECK(CAccountDataStore::GetInventory(player->GetAccountName()) == inventory);
    CHECK(CAccountDataStore::GetInventory("forge-old-owner") == previous_inventory);
    CHECK(fixture.server.GetTitanForgeCooldowns() == cooldown);
    CHECK(chat->History().size() == history_size + 1);

    // Even a preset Unique on a possessed NPC belongs exclusively to that
    // temporary bag. It cannot transfer or forge the formal ledger entry.
    auto* npc = dynamic_cast<CFlower*>(Spawn(world, EMobType::MechaFlower));
    CHECK(npc); if (!npc) return;
    npc->LoadPetalSlot(0, FindPetalPrototype(EPetalType::Basic), ERarity::Unique);
    CHECK(fixture.server.GetNetworkModule()->AssignPlayerEntity(player->GetId(), world, npc->Id()));
    const auto temporary_scope = player->GetInventoryAccountName();
    CHECK(player->TryUnequipPetal(0));
    CHECK(CAccountDataStore::HasItem(temporary_scope, type, unique, 1));
    CHECK(CAccountDataStore::GetInventory(player->GetAccountName()) == inventory);
    auto forbidden = CServerTestAccess::EconomyRequest(fixture, *player, EEconomyOperation::Forge);
    forbidden.petal_type = type; forbidden.rarity = super; forbidden.count = 5;
    CServerTestAccess::SendEconomy(fixture, *player, forbidden);
    SEconomyReceipt rejected;
    CHECK(CAccountDataStore::FindEconomyReceipt(temporary_scope, forbidden.context.request_id, rejected));
    CHECK(rejected.outcome == EEconomyOutcome::Forbidden);
    owner = CAccountDataStore::FindUniqueOwner(EPetalType::Basic);
    CHECK(owner && owner->owner == player->GetAccountName());
    auto* next = Spawn(world, EMobType::Bee);
    CHECK(fixture.server.GetNetworkModule()->AssignPlayerEntity(player->GetId(), world, next->Id()));
    CHECK(npc->GetSlots()[0].m_p_proto && npc->GetSlots()[0].m_stored_rarity == ERarity::Unique);
    SPlayerAccount discarded; CHECK(!CAccountDataStore::CaptureSandboxAccount(temporary_scope, discarded));
    CHECK(CAccountDataStore::GetInventory(player->GetAccountName()) == inventory);
}

TEST(ServerCommandRegistrationSurvivesStaticLibraryLinking)
{
    CConsole console;
    console.InstallCommands();
    CHECK(console.CommandUsage("set").has_value());
    CHECK(console.CommandUsage("quit").has_value());
    CHECK(console.CommandUsage("world_controller").has_value());
    CHECK(console.CommandUsage("tele").has_value());
}

TEST(ExpansionHotReloadPreservesDerivedPetalsDebtsChargesAndDamageAttribution)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    auto* player = fixture.Player(world);
    auto* flower = dynamic_cast<CFlower*>(player->GetEntity());
    CHECK(flower); if (!flower) return;
    flower->LoadPetalSlot(0, FindPetalPrototype(EPetalType::Sponge), ERarity::Rare);
    flower->GetSlots()[0].RestoreLifecycleEpoch(123);
    auto petal = FindPetalPrototype(EPetalType::Sponge)->m_factory(flower, 0, ERarity::Rare);
    auto* expansion = dynamic_cast<CExpansionPetal*>(petal.get());
    CHECK(expansion); if (!expansion) return;
    expansion->InitializeRarity(ERarity::Rare); expansion->m_copy_index = 0;
    expansion->slot_epoch = 123; expansion->initialized = true;
    expansion->debts.push_back({12.f, 2.f, EDamageType::Lighting, flower->GetHandle(), false});
    const auto petal_ref = world.InsertEntity(std::move(petal))->GetHandle();
    flower->GetSlots()[0].m_p_petals.assign(1, expansion);
    auto bonus = std::make_unique<CExpansionPetal>(10.f, flower, -1,
        FindPetalPrototype(EPetalType::Basic)->m_p_behavior->GetPetalStats(ERarity::Common), EPetalType::Basic);
    bonus->InitializeRarity(ERarity::Common); bonus->damage_owner_ref = flower->GetHandle();
    const auto bonus_ref = world.InsertEntity(std::move(bonus))->GetHandle();
    auto* target = Spawn(world, EMobType::Beetle);
    auto* expensive_target = Spawn(world, EMobType::Beetle, ERarity::Expensive);
    const auto expensive_ref = expensive_target->GetHandle();
    CHECK(expensive_target->GetRarity() == ERarity::Common && expensive_target->IsExpensive());
    target->AddState(std::make_unique<CBurArmorState>(target, 6.f, ERarity::Rare, 2.f));
    target->ApplyArmorBreak(4.f, 7.f);
    target->RestoreDamageAttribution(flower->GetHandle(), false);
    flower->AddState(std::make_unique<CSpongeDebtState>(flower, ERarity::Rare,
        std::vector<SPetalDamageDebt>{{3.f, 1.f, EDamageType::Normal, target->GetHandle(), false, 100.f}}));
    const auto target_ref = target->GetHandle();
    auto missile = std::make_unique<CExpansionMissile>(&world, flower->Pos(), 5.f, florrbt::Vector2f{1.f, 0.f},
        40.f, 10.f, 10.f, 8.f, flower, EExpansionMissileKind::Homing, ERarity::Rare);
    const auto missile_ref = world.InsertEntity(std::move(missile))->GetHandle();
    std::string error; const auto path = Session().directory / "expansion-runtime.json";
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    auto* restored_world = fixture.server.FindWorldById(petal_ref.world_id);
    CHECK(restored_world); if (!restored_world) return;
    auto* restored = dynamic_cast<CExpansionPetal*>(restored_world->ResolveEntity(petal_ref));
    CHECK(restored); if (!restored) return;
    CHECK(restored->debts.size() == 1); CHECK(restored->slot_epoch == 123);
    if (restored->debts.empty()) return;
    CHECK(restored->debts[0].amount == 12.f && restored->debts[0].type == EDamageType::Lighting);
    auto* restored_flower = dynamic_cast<CFlower*>(restored->GetOwner());
    CHECK(restored_flower && restored_flower->GetSlots()[0].GetLifecycleEpoch() == 123);
    CHECK(restored_flower && restored_flower->HasState<CSpongeDebtState>());
    if (restored_flower)
        for (const auto* state : restored_flower->FindStates<CSpongeDebtState>())
            CHECK(state->Debts().size() == 1 && state->Debts()[0].amount == 3.f);
    CHECK(dynamic_cast<CExpansionPetal*>(restored_world->ResolveEntity(bonus_ref)) != nullptr);
    auto* restored_target = dynamic_cast<CMobBase*>(restored_world->ResolveEntity(target_ref));
    CHECK(restored_target && restored_target->CombatArmor(1.f) == -9.f);
    if (!restored_target || !restored_flower) return;
    CHECK(restored_target->LastDamageSource() == restored_flower->GetHandle());
    auto* restored_missile = dynamic_cast<CExpansionMissile*>(restored_world->ResolveEntity(missile_ref));
    CHECK(restored_missile && restored_missile->Kind() == EExpansionMissileKind::Homing);
    auto* restored_expensive = dynamic_cast<CMobBase*>(restored_world->ResolveEntity(expensive_ref));
    CHECK(restored_expensive && restored_expensive->GetRarity() == ERarity::Common && restored_expensive->IsExpensive());
}

TEST(ExpensiveHotReloadWritesCanonicalFlagsAndReadsLegacyEntityRecords)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    auto* player = fixture.Player(world);
    auto* flower = dynamic_cast<CFlower*>(player->GetEntity());
    CHECK(flower); if (!flower) return;

    auto* mob = Spawn(world, EMobType::Beetle, ERarity::Super);
    mob->MarkExpensive(true);
    const auto stats = FindPetalPrototype(EPetalType::Basic)->m_p_behavior->GetPetalStats(ERarity::Super);
    auto petal = std::make_unique<CExpansionPetal>(stats.radius, flower, -1, stats, EPetalType::Basic);
    petal->InitializeRarity(ERarity::Super);
    petal->MarkExpensive(true);
    auto missile = std::make_unique<CExpansionMissile>(&world, flower->Pos(), 5.f,
        florrbt::Vector2f{1.f, 0.f}, 40.f, 10.f, 10.f, 8.f, flower,
        EExpansionMissileKind::Homing, ERarity::Super);
    missile->MarkExpensive(true);
    const std::array<SEntityHandle, 3> handles{mob->GetHandle(),
        world.InsertEntity(std::move(petal))->GetHandle(), world.InsertEntity(std::move(missile))->GetHandle()};
    const std::array<const char*, 3> rarity_keys{"rarity", "rarity", "expansion_rarity"};
    std::string error;
    const auto path = Session().directory / "expensive-legacy-entity-records.json";
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    auto saved = LoadJsonFile(path, error);
    CHECK(saved); if (!saved) return;
    std::array<json_t*, 3> records{};
    auto* worlds = SavedWorlds(saved.get());
    for (size_t w = 0; w < json_array_size(worlds); ++w)
    {
        auto* record = json_array_get(worlds, w);
        if (json_integer_value(json_object_get(record, "world_id")) != handles[0].world_id) continue;
        auto* entities = json_object_get(record, "entities");
        for (size_t e = 0; e < json_array_size(entities); ++e)
        {
            auto* entity = json_array_get(entities, e);
            const auto id = json_integer_value(json_object_get(json_object_get(entity, "common"), "id"));
            for (size_t i = 0; i < handles.size(); ++i)
                if (id == handles[i].id) records[i] = json_object_get(entity, "data");
        }
    }
    for (size_t i = 0; i < records.size(); ++i)
    {
        CHECK(records[i]); if (!records[i]) return;
        CHECK(json_is_true(json_object_get(records[i], "expensive")));
        CHECK(!json_object_get(records[i], "exotic")); // The old name is read only for saved-data compatibility.
        CHECK(json_integer_value(json_object_get(records[i], rarity_keys[i])) == static_cast<int>(ERarity::Super));
    }
    auto check_restored = [&](ERarity actual_rarity, bool expensive)
    {
        auto* restored_world = fixture.server.FindWorldById(handles[0].world_id);
        CHECK(restored_world); if (!restored_world) return;
        for (const auto& handle : handles)
        {
            auto* entity = restored_world->ResolveEntity(handle);
            CHECK(entity); if (!entity) continue;
            CHECK(entity->GetRarity() == actual_rarity);
            CHECK(entity->IsExpensive() == expensive);
            CHECK(entity->NetworkRarity() == (expensive ? ERarity::Expensive : actual_rarity));
        }
        CHECK(dynamic_cast<CMobBase*>(restored_world->ResolveEntity(handles[0])));
        CHECK(dynamic_cast<CExpansionPetal*>(restored_world->ResolveEntity(handles[1])));
        CHECK(dynamic_cast<CExpansionMissile*>(restored_world->ResolveEntity(handles[2])));
    };
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    check_restored(ERarity::Super, true);

    // Legacy flag spelling retains each entity's actual Super rarity.
    for (auto* data : records)
    {
        json_object_del(data, "expensive");
        json_object_set_new(data, "exotic", json_true());
    }
    CHECK(WriteJsonAtomically(path, saved.get(), error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    check_restored(ERarity::Super, true);

    // Transitional snapshots can carry both spellings when their values agree.
    for (const bool expensive : {false, true})
    {
        for (auto* data : records)
        {
            json_object_set_new(data, "expensive", json_boolean(expensive));
            json_object_set_new(data, "exotic", json_boolean(expensive));
        }
        CHECK(WriteJsonAtomically(path, saved.get(), error));
        CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
        check_restored(ERarity::Super, expensive);
    }

    // Earlier records represented the marker using rarity 12 without a flag.
    for (size_t i = 0; i < records.size(); ++i)
    {
        json_object_del(records[i], "expensive");
        json_object_del(records[i], "exotic");
        json_object_set_new(records[i], rarity_keys[i], json_integer(12));
    }
    CHECK(WriteJsonAtomically(path, saved.get(), error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    check_restored(ERarity::Common, true);

    // Invalid marker records must fail validation without replacing live entities.
    for (size_t i = 0; i < records.size(); ++i)
        json_object_set_new(records[i], rarity_keys[i], json_integer(static_cast<int>(ERarity::Super)));
    for (auto* data : records)
        json_object_set_new(data, "expensive", json_true());
    for (auto* data : records)
    {
        for (int invalid = 0; invalid < 3; ++invalid)
        {
            json_object_set_new(data, "expensive", invalid == 1 ? json_string("true") : json_true());
            json_object_set_new(data, "exotic", invalid == 0 ? json_false() :
                invalid == 2 ? json_integer(1) : json_true());
            CHECK(WriteJsonAtomically(path, saved.get(), error));
            error.clear();
            CHECK(!CHotReloadSnapshotService::Restore(fixture.server, path, error));
            CHECK(!error.empty());
            check_restored(ERarity::Common, true);
        }
        json_object_set_new(data, "expensive", json_true());
        json_object_del(data, "exotic");
    }
}

TEST(TermiteMoundMountPreservesAffiliationInventoryAndHotReloadThenReturnsPlayers)
{
    CServerTestAccess fixture; auto& parent = fixture.World();
    auto* player = fixture.Player(parent);
    parent.SetController(CreateWorldController(world_controller_keys::sandbox));
    CHECK(player->HasIsolatedProgress());
    auto* entrance = Spawn(parent, EMobType::TermiteMound, ERarity::Common, player->GetEntity()->Pos());
    const auto entrance_ref = entrance->GetHandle(); const auto account = player->GetInventoryAccountName();
    const auto player_id = player->GetId(); const auto parent_id = parent.GetId();
    auto* worlds = fixture.server.GetWorldModule();
    CHECK(worlds->EnterMountedWorld(*player, entrance_ref));
    worlds->Tick(0.f);
    CHECK(player->GetWorld() != &parent);
    if (!player->GetWorld() || player->GetWorld() == &parent) return;
    CHECK(player->GetAffiliationWorld() == &parent);
    CHECK(player->GetInventoryAccountName() == account);
    const auto child_id = player->GetWorld()->GetId();
    const auto child_generation = player->GetWorld()->GetInstanceGeneration();
    auto topology = worlds->CaptureTopology(); CHECK(topology.mounts.size() == 1);
    std::string error; const auto path = Session().directory / "mounted-world.json";
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    player = fixture.server.GetNetworkModule()->FindPlayerById(player_id);
    worlds = fixture.server.GetWorldModule();
    CHECK(player && player->GetWorld()->GetId() == child_id);
    if (!player || !player->GetWorld() || !player->GetAffiliationWorld()) return;
    CHECK(player->GetAffiliationWorld()->GetId() == parent_id);
    CHECK(worlds->RequestCloseMountedWorld({child_id, child_generation}, false));
    worlds->Tick(0.f);
    CHECK(player->GetWorld() && player->GetWorld()->GetId() == parent_id);
    CHECK(worlds->FindWorldById(child_id) == nullptr);
    CHECK(player->GetInventoryAccountName() == account);
}

TEST(GhostSnapshotsRequireGogglesAndDoNotLeakTheirProjectiles)
{
    CServerTestAccess fixture; auto& world = fixture.World();
    auto* player = fixture.Player(world);
    auto* flower = dynamic_cast<CFlower*>(player->GetEntity());
    auto* ghost = Spawn(world, EMobType::Ghost, ERarity::Common, flower->Pos());
    auto* higherGhost=Spawn(world,EMobType::Ghost,ERarity::Super,flower->Pos());
    auto* ghostFlower = dynamic_cast<CGhostFlower*>(ghost); CHECK(ghostFlower); if (!ghostFlower) return;
    ghostFlower->GetSlots()[0].SpawnCopy(0, ghostFlower);
    auto* basic = ghostFlower->GetSlots()[0].m_p_petals[0]; CHECK(basic); if (!basic) return;
    const auto shot_id = basic->Id();
    CSnapshotService snapshots; CSnapshotService::SBuildResult result;
    CHECK(snapshots.BuildSnapshot(*player, 1, result));
    auto contains = [&](int id) { return std::any_of(result.message.entities.begin(), result.message.entities.end(),
        [&](const auto& snap) { return snap.entity_id == id; }); };
    CHECK(!contains(ghost->Id()) && !contains(higherGhost->Id()) && !contains(shot_id));
    flower->LoadPetalSlot(0, FindPetalPrototype(EPetalType::ParanormalGoggles), ERarity::Common);
    flower->GetSlots()[0].SpawnCopy(0, flower); flower->RebuildFinalStats();
    CHECK(snapshots.BuildSnapshot(*player, 2, result));
    CHECK(contains(ghost->Id())); CHECK(contains(higherGhost->Id())); CHECK(contains(shot_id));
    CHECK(!CanPerceiveGhost(flower,ERarity::Super));
    CHECK(fixture.server.GetNetworkModule()->AssignPlayerEntity(player->GetId(),world,ghost->Id()));
    CHECK(player->GetEntity()==ghost);CHECK(CanSeeGhost(ghost));
    CHECK(snapshots.BuildSnapshot(*player,3,result));
    CHECK(contains(ghost->Id())); CHECK(contains(higherGhost->Id()));
    ghostFlower = static_cast<CGhostFlower*>(player->GetEntity());
    if (!ghostFlower->GetSlots()[0].m_p_petals[0]) ghostFlower->GetSlots()[0].SpawnCopy(0, ghostFlower);
    CHECK(ghostFlower->GetSlots()[0].m_p_petals[0]);
}

TEST(GhostLegacyMissilesRestoreAsRealBasicWithHealthAndIdentity)
{
    CServerTestAccess fixture; auto& world = fixture.World();
    auto* ghost = dynamic_cast<CGhostFlower*>(Spawn(world, EMobType::Ghost)); CHECK(ghost); if (!ghost) return;
    ghost->GetSlots()[0].SpawnCopy(0, ghost);
    auto* basic = ghost->GetSlots()[0].m_p_petals[0]; CHECK(basic); if (!basic) return;
    const auto ghost_ref = ghost->GetHandle(), basic_ref = basic->GetHandle();
    const auto path = Session().directory / "legacy-ghost-flower.json"; std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    auto saved = LoadJsonFile(path, error); CHECK(saved); if (!saved) return;
    json_t* ghost_record = nullptr; json_t* petal_record = nullptr;
    auto* worlds = SavedWorlds(saved.get());
    for (size_t w = 0; w < json_array_size(worlds); ++w)
    {
        auto* record = json_array_get(worlds, w);
        if (json_integer_value(json_object_get(record, "world_id")) != world.GetId()) continue;
        auto* entities = json_object_get(record, "entities");
        for (size_t i = 0; i < json_array_size(entities); ++i)
        {
            auto* entity = json_array_get(entities, i);
            const auto id = json_integer_value(json_object_get(json_object_get(entity, "common"), "id"));
            if (id == ghost_ref.id) ghost_record = entity;
            if (id == basic_ref.id) petal_record = entity;
        }
    }
    CHECK(ghost_record && petal_record); if (!ghost_record || !petal_record) return;
    auto* ghost_data = json_object_get(ghost_record, "data"); json_object_del(ghost_data, "flower");
    json_object_set_new(ghost_data, "runtime_version", json_integer(1));
    json_object_set_new(ghost_data, "runtime", json_pack("{s:i,s:[]}", "phase", 0, "pearls"));
    json_object_set_new(json_object_get(ghost_data, "controller"), "type", json_string("controller.expansion"));
    json_object_set_new(petal_record, "kind", json_string("missile"));
    auto* data = json_object_get(petal_record, "data");
    json_object_set_new(data, "expansion_kind", json_integer(static_cast<int>(EExpansionMissileKind::GhostPetal)));
    json_object_set_new(data, "expansion_rarity", json_integer(static_cast<int>(ERarity::Common)));
    json_object_set_new(data, "orbit_index", json_integer(0));
    json_object_set_new(data, "decay_base_health", json_real(0));
    json_object_set_new(json_object_get(petal_record, "common"), "health", json_real(2.5));
    CHECK(WriteJsonAtomically(path, saved.get(), error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    auto* restored_world = fixture.server.GetWorldModule()->FindWorldById(ghost_ref.world_id);
    CHECK(restored_world); if (!restored_world) return;
    ghost = dynamic_cast<CGhostFlower*>(restored_world->ResolveEntity(ghost_ref)); CHECK(ghost); if (!ghost) return;
    CHECK(ghost->GetController()->SnapshotKey() == "controller.ghost");
    basic = dynamic_cast<CPetal*>(restored_world->ResolveEntity(basic_ref)); CHECK(basic); if (!basic) return;
    CHECK(basic->GetOwner() == ghost && basic->GetPetalType() == EPetalType::Basic);
    CHECK(ghost->GetSlots()[0].m_p_petals[0] == basic);
    CHECK_NEAR(basic->Health(), basic->m_final_petal_stats.health * .5f, .001);
    CHECK_NEAR(basic->Radius(), basic->m_final_petal_stats.radius, .001);
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    restored_world = fixture.server.GetWorldModule()->FindWorldById(ghost_ref.world_id);
    ghost = dynamic_cast<CGhostFlower*>(restored_world->ResolveEntity(ghost_ref)); CHECK(ghost);
    if (ghost) CHECK(ghost->GetSlots()[0].m_p_petals[0] && ghost->GetSlots()[0].m_p_petals[0]->GetHandle() == basic_ref);
}

TEST(GhostControlTransferAndReloadKeepRealPetalsAndSeparateInventory)
{
    CServerTestAccess fixture; auto* player = fixture.Player(fixture.World());
    auto* ghost = dynamic_cast<CGhostFlower*>(Spawn(fixture.World(), EMobType::Ghost)); CHECK(ghost); if (!ghost) return;
    const auto account = player->GetAccountName();
    CHECK(fixture.server.GetNetworkModule()->AssignPlayerEntity(player->GetId(), fixture.World(), ghost->Id()));
    CHECK(player->HasNpcInventory() && player->GetAccountName() == account);
    ghost->GetSlots()[0].SpawnCopy(0, ghost); auto* basic = ghost->GetSlots()[0].m_p_petals[0]; CHECK(basic); if (!basic) return;
    auto* destination = fixture.server.GetWorldModule()->CreateWorld("data/maps/test.tmj", "world_controller.deathmatch");
    CHECK(destination); if (!destination) return;
    CHECK(CWorldTransfer::Move(*player, fixture.World(), *destination, {1000.f,1000.f}));
    CHECK(player->GetEntity() == ghost && ghost->GameWorld() == destination && basic->GameWorld() == destination);
    CHECK(ghost->GetSlots()[0].m_p_petals[0] == nullptr);
    ghost->GetSlots()[0].SpawnCopy(0, ghost); basic = ghost->GetSlots()[0].m_p_petals[0];
    CHECK(basic && basic->GetOwner() == ghost && basic->GameWorld() == destination); if (!basic) return;
    const auto player_id = player->GetId(), world_id = destination->GetId(); const auto ghost_ref = ghost->GetHandle();
    const auto path = Session().directory / "controlled-ghost-flower.json"; std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    player = fixture.server.GetNetworkModule()->FindPlayerById(player_id);
    CHECK(player && player->GetWorld()->GetId() == world_id); if (!player) return;
    ghost = dynamic_cast<CGhostFlower*>(player->GetEntity()); CHECK(ghost); if (!ghost) return;
    CHECK(ghost->GetHandle() == ghost_ref && ghost->IsPlayerControlled());
    CHECK(player->HasNpcInventory() && player->GetAccountName() == account);
    CHECK(ghost->GetSlots()[0].m_p_petals[0] && ghost->GetSlots()[0].m_p_petals[0]->GetOwner() == ghost);
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    auto saved = LoadJsonFile(path, error); CHECK(saved); if (!saved) return;
    auto* worlds = SavedWorlds(saved.get());
    for (size_t w = 0; w < json_array_size(worlds); ++w)
    {
        auto* record = json_array_get(worlds, w);
        if (json_integer_value(json_object_get(record, "world_id")) != world_id) continue;
        auto* entities = json_object_get(record, "entities");
        for (size_t i = 0; i < json_array_size(entities); ++i)
        {
            auto* entity = json_array_get(entities, i);
            if (json_integer_value(json_object_get(json_object_get(entity, "common"), "id")) != ghost_ref.id) continue;
            auto* data = json_object_get(entity, "data");
            json_object_del(data, "flower"); json_object_del(data, "control_return_equipment");
            json_object_set_new(data, "runtime_version", json_integer(1));
            json_object_set_new(data, "runtime", json_pack("{s:i,s:[]}", "phase", 0, "pearls"));
            auto* suspended = json_object_get(data, "suspended_controller");
            json_object_set_new(suspended, "type", json_string("controller.expansion"));
        }
    }
    auto* players = json_object_get(json_object_get(json_object_get(saved.get(), "sections"), "players"), "data");
    for (size_t i = 0; i < json_array_size(players); ++i)
    {
        auto* record = json_array_get(players, i);
        if (json_integer_value(json_object_get(record, "player_id")) != player_id) continue;
        auto* inventory = json_object_get(record, "npc_inventory");
        json_object_set_new(inventory, "slots", json_array());
    }
    CHECK(WriteJsonAtomically(path, saved.get(), error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    player = fixture.server.GetNetworkModule()->FindPlayerById(player_id); CHECK(player); if (!player) return;
    ghost = dynamic_cast<CGhostFlower*>(player->GetEntity()); CHECK(ghost); if (!ghost) return;
    CHECK(ghost->SuspendedController() && ghost->SuspendedController()->SnapshotKey() == "controller.ghost");
    const auto slots = CAccountDataStore::GetSlots(player->GetInventoryAccountName());
    CHECK(slots.size() == ghost->GetSlots().size());
    CHECK(std::all_of(slots.begin(), slots.end(), [](const auto& item) { return item.petal_type == static_cast<uint8_t>(EPetalType::Basic); }));
}

TEST(DarkMarkFallsBackToCurrentWorldAndWorldStaySurvivesReload)
{
    CServerTestAccess fixture; auto& world = fixture.World();
    auto* caster = fixture.Player(world, 1);
    auto* target = fixture.Player(world, 2);
    auto* corpse = dynamic_cast<CPlayerFlower*>(target->GetEntity());
    auto* flower = dynamic_cast<CFlower*>(caster->GetEntity());
    CHECK(corpse && flower); if (!corpse || !flower) return;
    // ant_hel 是现有独立玩法，不将其误当作名为 Hel 的目的世界。
    corpse->EnterDeathState();
    CHECK(flower->TryCompleteDarkMark(*corpse, ERarity::Ultra));
    CHECK(!corpse->m_is_dead && target->GetWorld() == &world);
    auto* other = fixture.server.GetWorldModule()->CreateWorld("data/maps/test.tmj", "world_controller.deathmatch");
    CHECK(other); if (!other) return;
    const auto started = std::chrono::steady_clock::now();
    target->RestrictWorldStay({world.GetId(), world.GetInstanceGeneration()}, 300.f);
    CHECK(!CWorldTransfer::Move(*target, world, *other, {1000.f, 1000.f}));
    const auto id = target->GetId();
    std::string error; const auto path = Session().directory / "dark-mark-world-stay.json";
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    target = fixture.server.GetNetworkModule()->FindPlayerById(id);
    const auto elapsed = std::chrono::duration<float>(std::chrono::steady_clock::now() - started).count();
    CHECK(target && target->WorldStayRemaining() > 0.f && target->WorldStayRemaining() <= 300.f &&
          target->WorldStayRemaining() >= 300.f - elapsed - 0.01f);
    if (!target) return;
    target->TickTimeout(301.f); CHECK(target->WorldStayRemaining() == 0.f);
}

TEST(ExpansionTopologyMigratesLegacySnapshotWithoutMountedWorlds)
{
    CServerTestAccess fixture; fixture.Player(fixture.World());
    const auto path = Session().directory / "legacy-topology-before-mounts.json";
    std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    auto saved = LoadJsonFile(path, error); CHECK(saved); if (!saved) return;
    auto* topology = json_object_get(json_object_get(saved.get(), "sections"), "world_topology");
    json_object_set_new(topology, "version", json_integer(1));
    json_object_del(json_object_get(topology, "data"), "mounts");
    CHECK(WriteJsonAtomically(path, saved.get(), error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    CHECK(fixture.server.GetWorldModule()->CaptureTopology().mounts.empty());
    CHECK(fixture.server.GetNetworkModule()->FindPlayerById(1)->GetEntity() != nullptr);
}

TEST(MountedWorldParentDeletionReturnsPlayersAndDiscardsOnlySandboxProgress)
{
    CServerTestAccess fixture; auto& main = fixture.World(); auto* player = fixture.Player(main);
    auto* worlds = fixture.server.GetWorldModule();
    auto* parent = worlds->CreateWorld("data/maps/termite_mound.tmj", world_controller_keys::sandbox);
    CHECK(parent); if (!parent) return;
    const auto parent_id = parent->GetId();
    CHECK(main.TransferPlayerEntityToWorld(*player, *parent, florrbt::Vector2f{4096.f,4096.f}));
    CHECK(player->HasIsolatedProgress());
    auto* entry = Spawn(*parent, EMobType::TermiteMound, ERarity::Common, player->GetEntity()->Pos());
    CHECK(worlds->EnterMountedWorld(*player, entry->GetHandle()));
    worlds->Tick(0.f);
    CHECK(player->GetWorld() != parent); if (player->GetWorld() == parent) return;
    const auto child_id = player->GetWorld()->GetId();
    CHECK(worlds->DestroyWorldById(parent_id));
    CHECK(worlds->FindWorldById(parent_id) == nullptr && worlds->FindWorldById(child_id) == nullptr);
    CHECK(player->GetWorld() == &main && player->GetEntity() != nullptr);
    CHECK(!player->HasIsolatedProgress());
    CHECK(player->GetInventoryAccountName() == player->GetAccountName());
}
