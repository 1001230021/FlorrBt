#include "support/server_fixture.h"
#include "Engine/map_tools.h"

using namespace runtime_test;

TEST(GardenDeltaLilyRiverAndContours)
{
    const auto map = LoadMapFromTmj("data/maps/garden_delta.tmj");
    CHECK(map);
    if (!map) return;
    using S = FlorrBtMap::Surface;
    const auto at = [&](float x, float y) { return map->SurfaceAt(512*x,512*y); };
    CHECK(at(27.1f,14.3f).type == S::Bridge);
    CHECK(at(30.5f,17.2f).type == S::Bridge);
    CHECK(at(28.2f,13.7f).type == S::Water);
    CHECK(at(29.5f,14.5f).type == S::Water);
    CHECK(at(29.5f,14.5f).current.y == 0.f);
    CHECK(at(17.5f,5.5f).type == S::Bridge);
    CHECK(at(16.5f,16.5f).type == S::Bridge);
    CHECK(at(19.1f,8.5f).current.y > 0.f);
    CHECK(std::any_of(map->walls.begin(),map->walls.end(),[](const auto& w){ return !w.closed; }));
    CHECK(std::any_of(map->walls.begin(),map->walls.end(),[](const auto& w){ return w.closed; }));
}

TEST(RiverSurfaceBridgeAndLedge)
{
    CServerTestAccess fixture;
    auto* world = fixture.server.GetWorldModule()->CreateWorld("data/maps/river_demo.tmj", "world_controller.deathmatch");
    CHECK(world && world->GetMap());
    if (!world || !world->GetMap()) return;
    const auto& map = *world->GetMap();
    using S = FlorrBtMap::Surface;
    auto at = [&](float x, float y) { return map.SurfaceAt(512*x,512*y); };
    CHECK(at(4.05f,2.5f).type == S::Land);
    CHECK(at(4.95f,2.5f).type == S::Shallow);
    CHECK(at(5.5f,2.5f).type == S::Water);
    CHECK(at(5.5f,4.5f).type == S::Bridge && at(5.5f,4.5f).current.y == 0);
    CHECK(at(11.5f,4.5f).type == S::Sand);
    CHECK(at(15.5f,4.5f).type == S::Deep);
    CHECK(!map.walls.empty());
    for (const auto& wall : map.walls) CHECK(!wall.closed);
    auto* player = fixture.Player(*world);
    auto* mob = dynamic_cast<CMobBase*>(player->GetEntity());
    CHECK(mob && mob->IsPlayerControlled());
    if (!mob) return;
    auto speed = [&](float x, float y) {
        mob->Pos() = {512*x,512*y};
        mob->m_vel = {};
        mob->MoveTowards(mob->Pos() + florrbt::Vector2f{2000,0}, 10.f, -1.f, 512.f);
        return Length(mob->m_vel);
    };
    const float land = speed(2.5f,4.5f);
    CHECK(land > 0.f);
    CHECK_NEAR(speed(5.5f,4.5f), land, .01f);
    CHECK_NEAR(speed(15.5f,4.5f), land*.45f, .01f);
    CHECK_NEAR(speed(5.5f,2.5f), land*.65f, .01f);
    mob->m_vel = {};
    mob->IntegrateMovement(.25f);
    CHECK_NEAR(mob->Pos().y, 1280.f+24.f, .01f);
    CHECK_NEAR(mob->m_vel.y, 0.f, .01f);
    for (float side : {-1.f, 1.f})
    {
        const florrbt::Vector2f start{4352.f + side*180.f, 1280.f};
        mob->Pos() = {4352.f + side, start.y};
        world->ConstrainControlledMotion(*mob, start);
        CHECK((mob->Pos().x - 4352.f)*side > 0.f);
        CHECK(Length(mob->Pos() - florrbt::Vector2f{4352.f,1280.f}) >= mob->WallCollisionRadius() - .01f);
    }
}

TEST(ConsoleEquipKeepsPlayerLoadoutEditableAndReturnsReplacedCard)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    CPlayer* player = fixture.Player(world);
    auto* flower = dynamic_cast<CPlayerFlower*>(player->GetEntity());
    CHECK(flower != nullptr);
    if (!flower) return;
    player->RestoreSavedLoadout(flower);
    const std::string account = player->GetInventoryAccountName();
    const auto leaf = static_cast<uint8_t>(EPetalType::Leaf);
    const auto basic = static_cast<uint8_t>(EPetalType::Basic);
    const auto rock = static_cast<uint8_t>(EPetalType::Rock);
    const auto rarity = static_cast<uint8_t>(ERarity::Rare);
    const auto inventory_count = [&](uint8_t type) {
        uint32_t count = 0;
        for (const auto& item : CAccountDataStore::GetInventory(account))
            if (item.petal_type == type && item.rarity == rarity) count += item.count;
        return count;
    };
    CAccountDataStore::AddItem(account, leaf, rarity, 1);
    CHECK(player->TryEquipPetal(0, leaf, rarity));
    const auto leaf_before = inventory_count(leaf);
    const auto basic_before = inventory_count(basic);
    fixture.server.GetConsole().InstallCommands();
    fixture.server.GetConsole().ExecuteLine("equip runtime-player 0 Basic Rare");
    CHECK(flower->GetSlots()[0].m_p_proto->m_type == EPetalType::Basic);
    CHECK(CAccountDataStore::GetSlots(account)[0] == (SInventoryItem{basic, rarity, 1}));
    CHECK(inventory_count(leaf) == leaf_before + 1);

    fixture.server.GetConsole().ExecuteLine("equip " + std::to_string(world.GetId()) + ":" +
        std::to_string(flower->Id()) + " 0 Rock Rare");
    CHECK(flower->GetSlots()[0].m_p_proto->m_type == EPetalType::Rock);
    CHECK(CAccountDataStore::GetSlots(account)[0] == (SInventoryItem{rock, rarity, 1}));
    CHECK(inventory_count(basic) == basic_before + 1);

    auto primary = CAccountDataStore::GetSlots(account);
    auto secondary = CAccountDataStore::GetSecondarySlots(account);
    primary.resize(flower->GetSlots().size());
    secondary.resize(flower->GetSlots().size());
    primary[0] = {};
    CHECK(player->TryApplyLoadout(primary, secondary) == EEconomyOutcome::Completed);
    CHECK(!flower->GetSlots()[0].m_p_proto);
    primary[0] = {rock, rarity, 1};
    CHECK(player->TryApplyLoadout(primary, secondary) == EEconomyOutcome::Completed);
    CHECK(flower->GetSlots()[0].m_p_proto && flower->GetSlots()[0].m_p_proto->m_type == EPetalType::Rock);
}

TEST(PhantomBandageDeathReturnsCardOnceAndRespawnStartsUnlocked)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    world.SetPallidEnabled(true);
    auto* player = fixture.Player(world);
    auto* corpse = dynamic_cast<CPlayerFlower*>(player->GetEntity());
    const auto* bandage = FindPetalPrototype(ToPetalType(EModPetalType::PhantomBandage));
    CHECK(corpse && bandage);
    if (!corpse || !bandage) return;
    player->RestoreSavedLoadout(corpse);
    const auto type = static_cast<std::uint8_t>(bandage->m_type);
    const auto rarity = static_cast<std::uint8_t>(ERarity::Rare);
    CAccountDataStore::AddItem(player->GetInventoryAccountName(), type, rarity, 1);
    corpse->RestorePlaneState(EWorldPlane::Material, {.3f, EDetachmentPhase::Stable, 0.f});
    CHECK(player->TryEquipPetal(0, type, rarity));
    CHECK(corpse->ApplyDetachmentDelta(.1f));
    corpse->EnterDeathState();
    CHECK(!corpse->Detachment().HasDeferredLock());
    CHECK_NEAR(corpse->Detachment().value, .4, .000001);
    CHECK(!corpse->GetSlots()[0].m_p_proto);
    CHECK(CPlayerLifecycleService{}.RespawnPlayer(*player, world, *fixture.server.GetNetworkModule()));
    auto* revived = dynamic_cast<CPlayerFlower*>(player->GetEntity());
    CHECK(revived && revived != corpse);
    if (!revived) return;
    CHECK(!revived->Detachment().HasDeferredLock());
    CHECK_NEAR(revived->Detachment().deferred_delta, 0., .000001);
    const auto before = revived->Detachment().value;
    revived->ResolveExpiredPhantomBandage();
    CHECK(!revived->GetSlots()[0].m_p_proto);
    CHECK(revived->Detachment().value == before);
    CHECK(!CAccountDataStore::GetSlots(player->GetInventoryAccountName())[0].petal_type);
    std::uint32_t restored = 0;
    for (const auto& item : CAccountDataStore::GetInventory(player->GetInventoryAccountName()))
        if (item.petal_type == type && item.rarity == rarity) restored += item.count;
    CHECK(restored == 1);
}

TEST(PhantomBandageScopeTransferRebindsSourceSlot)
{
    CServerTestAccess fixture;
    auto& source = fixture.World();
    auto* sandbox = fixture.server.GetWorldModule()->CreateWorld("data/maps/test.tmj", world_controller_keys::sandbox);
    CHECK(sandbox != nullptr);
    if (!sandbox) return;
    auto* player = fixture.Player(source);
    auto* flower = dynamic_cast<CPlayerFlower*>(player->GetEntity());
    const auto* bandage = FindPetalPrototype(ToPetalType(EModPetalType::PhantomBandage));
    CHECK(flower && bandage);
    if (!flower || !bandage) return;
    player->RestoreSavedLoadout(flower);
    const auto type = static_cast<std::uint8_t>(bandage->m_type);
    const auto rarity = static_cast<std::uint8_t>(ERarity::Rare);
    CAccountDataStore::AddItem(player->GetInventoryAccountName(), type, rarity, 1);
    CHECK(player->TryEquipPetal(0, type, rarity));
    CHECK(flower->ApplyDetachmentDelta(.1f));
    const auto previous_epoch = flower->Detachment().lock_slot_epoch;
    CHECK(source.TransferPlayerEntityToWorld(*player, *sandbox, florrbt::Vector2f{1000.f, 1000.f}));
    CHECK(flower->Detachment().HasDeferredLock());
    CHECK_NEAR(flower->Detachment().deferred_delta, .1, .000001);
    CHECK(flower->Detachment().lock_slot_epoch == flower->GetSlots()[0].GetLifecycleEpoch());
    CHECK(flower->Detachment().lock_slot_epoch != previous_epoch);
    auto expired = flower->Detachment();
    expired.lock_remaining = 0.f;
    flower->RestorePlaneState(flower->Plane(), expired);
    flower->ResolveExpiredPhantomBandage();
    CHECK(!flower->GetSlots()[0].m_p_proto);
    CHECK(!CAccountDataStore::GetSlots(player->GetInventoryAccountName())[0].petal_type);
}

TEST(PallidHotReloadPreservesWorldAndEntityDetachment)
{
    CServerTestAccess fixture;
    CGameWorld* world = fixture.server.GetWorldModule()->CreateWorld(
        "data/maps/pallid_trial.tmj", world_controller_keys::open);
    CHECK(world != nullptr);
    if (!world) return;
    const auto world_id = world->GetId();
    CHECK(world->PallidEnabled());
    CHECK(world->ConfigureDetachmentEnvironment(EWorldPlane::Pallid, {.72f, 390.f}));
    auto* beetle = Spawn(*world, EMobType::Beetle);
    CHECK(beetle != nullptr);
    if (!beetle) return;
    beetle->RestorePlaneState(EWorldPlane::Pallid, {.63f, EDetachmentPhase::Collapsing, .8f});
    const auto beetle_id = beetle->GetHandle();

    auto source = CreateMob(EMobType::PlayerFlower, world, {2048.f, 2048.f}, ERarity::Common);
    const auto* bandage = FindPetalPrototype(ToPetalType(EModPetalType::PhantomBandage));
    auto* aggregate = dynamic_cast<CPallidAggregateMob*>(world->InsertEntity(
        CreatePallidAggregate(*world, {2250.f, 2048.f}, ERarity::Common)));
    auto* flower = dynamic_cast<CPlayerFlower*>(world->InsertEntity(std::move(source)));
    CHECK(flower && bandage && aggregate);
    if (!flower || !bandage || !aggregate) return;
    flower->m_name = "Pallid explorer";
    flower->RestorePlaneState(EWorldPlane::Pallid, {.4f, EDetachmentPhase::Stable, 0.f});
    flower->LoadPetalSlot(0, bandage, ERarity::Common);
    CHECK(flower->ApplyDetachmentDelta(.2f));
    const auto flower_id = flower->GetHandle();
    aggregate->CaptureEcho(*flower);
    CHECK(!aggregate->SetDetachmentValue(.5f));
    const auto aggregate_id = aggregate->GetHandle();

    auto* drop = world->InsertEntity(std::make_unique<CDrop>(
        world, florrbt::Vector2f{2300.f, 2300.f}, EPetalType::Basic, ERarity::Common));
    auto* missile = world->InsertEntity(std::make_unique<CMissile>(
        world, florrbt::Vector2f{2500.f, 2300.f}, 4.f, florrbt::Vector2f{1.f, 0.f},
        0.f, 0.f, 10.f, 120.f, beetle));
    CHECK(drop && missile);
    if (!drop || !missile) return;
    CHECK(drop->SetDetachmentValue(.75f));
    CHECK(missile->SetDetachmentValue(1.f));
    const auto drop_id = drop->GetHandle(), missile_id = missile->GetHandle();

    const auto path = Session().directory / "pallid-hot-reload.json";
    std::string error;
    if (!CHotReloadSnapshotService::Capture(fixture.server, path, error))
    {
        test::ReportFailure(__FILE__, __LINE__, "Pallid capture failed: " + error);
        return;
    }
    if (!CHotReloadSnapshotService::Restore(fixture.server, path, error))
    {
        test::ReportFailure(__FILE__, __LINE__, "Pallid restore failed: " + error);
        return;
    }
    world = fixture.server.FindWorldById(world_id);
    CHECK(world != nullptr);
    if (!world) return;
    CHECK(world->PallidEnabled());
    CHECK_NEAR(world->DetachmentEnvironment(EWorldPlane::Pallid).equilibrium, .72f, .0001f);
    CHECK_NEAR(world->DetachmentEnvironment(EWorldPlane::Pallid).time_constant, 390.f, .0001f);
    const auto* restored_drop = world->ResolveEntity(drop_id);
    const auto* restored_missile = world->ResolveEntity(missile_id);
    CHECK(restored_drop && restored_missile);
    if (restored_drop && restored_missile)
    {
        CHECK_NEAR(restored_drop->Detachment().value, .75f, .0001);
        CHECK_NEAR(restored_missile->Detachment().value, 1.f, .0001);
        CHECK(restored_drop->Detachment().phase == EDetachmentPhase::Stable);
        CHECK(restored_missile->Detachment().phase == EDetachmentPhase::Stable);
    }
    const auto* restored = world->ResolveEntity(beetle_id);
    CHECK(restored != nullptr);
    if (restored)
    {
        CHECK(restored->Plane() == EWorldPlane::Material);
        CHECK(restored->Detachment().phase == EDetachmentPhase::Collapsing);
        CHECK_NEAR(restored->Detachment().value, .63f, .0001f);
        CHECK_NEAR(restored->Detachment().lock_remaining, .8f, .0001f);
    }
    const auto* restored_flower = dynamic_cast<const CPlayerFlower*>(world->ResolveEntity(flower_id));
    CHECK(restored_flower != nullptr);
    if (restored_flower)
    {
        CHECK(restored_flower->Detachment().HasDeferredLock());
        CHECK_NEAR(restored_flower->Detachment().value, .4f, .0001f);
        CHECK_NEAR(restored_flower->Detachment().deferred_delta, .2, .000001);
        CHECK(restored_flower->Detachment().lock_slot == 0);
        CHECK(restored_flower->Detachment().lock_slot_epoch ==
              restored_flower->GetSlots()[0].GetLifecycleEpoch());
        CHECK(restored_flower->Detachment().lock_rarity == static_cast<std::uint8_t>(ERarity::Common));
    }
    aggregate = dynamic_cast<CPallidAggregateMob*>(world->ResolveEntity(aggregate_id));
    CHECK(aggregate != nullptr);
    if (aggregate)
    {
        CHECK(aggregate->Plane() == EWorldPlane::Material);
        CHECK(aggregate->Detachment().phase == EDetachmentPhase::Aggregate);
        CHECK(aggregate->EchoName() == "Pallid explorer");
        const auto loadout = aggregate->EchoLoadout();
        CHECK(loadout.size() == 1);
        if (loadout.size() == 1)
        {
            CHECK(loadout.front().type == bandage->m_type);
            CHECK(loadout.front().rarity == ERarity::Common);
            CHECK(loadout.front().slot == 0);
        }
    }
}
