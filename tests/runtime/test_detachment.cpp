#include "support/server_fixture.h"

using namespace runtime_test;

TEST(CombatFeedbackPreservesSinglePlaneAfterLegacyRestore)
{
    (void)Session();
    CGameWorld world("data/maps/pallid_trial.tmj", 777);
    auto* target = world.InsertEntity(CreateMob(EMobType::Beetle, &world, {2048.f, 2048.f}, ERarity::Common));
    CHECK(target);
    if (!target) return;
    world.RecordCombatDamage(*target, 2.f, EDamageType::True, nullptr);
    target->RestorePlaneState(EWorldPlane::Pallid, {.25f, EDetachmentPhase::Stable, 0.f});
    CHECK(target->Plane() == EWorldPlane::Material);
    world.RecordCombatDamage(*target, 3.f, EDamageType::True, nullptr);
    world.RecordCombatDamage(*target, 4.f, EDamageType::True, nullptr);
    const auto& hits = world.GetCombatFeedback();
    CHECK(hits.size() == 1);
    if (hits.size() != 1) return;
    CHECK(hits[0].world_plane == static_cast<std::uint8_t>(EWorldPlane::Material));
    CHECK(hits[0].amount == 9.f);
    CHECK(hits[0].source_type == 0);
    CHECK(hits[0].target_generation == target->Generation());
    world.ClearCombatFeedback();
    CHECK(hits.empty());
}

TEST(PallidDetachmentProgressionAndBandageLock)
{
    (void)Session();
    SDetachmentState explorer;
    const SDetachmentEnvironment pallid{0.60f, 480.f};
    explorer.Advance(120.f, pallid, 0.50f);
    CHECK(explorer.phase == EDetachmentPhase::Stable);
    CHECK(std::abs(explorer.value - 0.1327f) < 0.001f);

    SDetachmentState ghost{ghost_detachment_value, EDetachmentPhase::Stable, 0.f};
    ghost.CheckThreshold(0.56f);
    ghost.Advance(20.f, {ghost_detachment_value, 8.f}, 0.56f);
    CHECK(ghost.phase == EDetachmentPhase::Stable);
    CHECK(std::abs(ghost.value - ghost_detachment_value) < 0.0001f);

    SDetachmentState collapsing{0.72f, EDetachmentPhase::Collapsing, 3.f};
    collapsing.Advance(2.f, pallid, 0.50f);
    CHECK(std::abs(collapsing.value - 0.72f) < 0.0001f);
    CHECK(std::abs(collapsing.lock_remaining - 1.f) < 0.0001f);
    collapsing.Advance(2.f, pallid, 0.50f);
    CHECK(collapsing.phase == EDetachmentPhase::Collapsing);
    CHECK_NEAR(collapsing.value, .60 + (.72 - .60) * std::exp(-1.0 / 480.0), .000001);

    CGameWorld detachment_world("data/maps/pallid_trial.tmj", 778);
    auto* editable = Spawn(detachment_world, EMobType::Beetle);
    CHECK(editable != nullptr);
    if (editable)
    {
        CHECK(editable->SetDetachmentValue(.75f));
        CHECK(editable->Detachment().phase == EDetachmentPhase::Collapsing);
        CHECK(editable->SetDetachmentValue(.25f));
        CHECK(editable->Detachment().phase == EDetachmentPhase::Stable);
        CHECK_NEAR(editable->Detachment().value, .25f, .0001f);
        CHECK(!editable->SetDetachmentValue(1.01f));
    }
    auto* dead_editable = Spawn(detachment_world, EMobType::Beetle, ERarity::Common, {1200.f, 1000.f});
    CHECK(dead_editable != nullptr);
    if (dead_editable)
    {
        dead_editable->Health() = 0.f;
        CHECK(!dead_editable->SetDetachmentValue(.75f));
    }

    CGameWorld trial("data/maps/pallid_trial.tmj", 777);
    CHECK(trial.GetMap() != nullptr);
    CHECK(trial.PallidEnabled());
    CHECK(trial.GetMap()->warps.size() == 1);
    CHECK(trial.GetMap()->warps.front().goal == "pallid");
    auto player = CreateMob(EMobType::PlayerFlower, &trial, {2048.f, 2048.f}, ERarity::Common);
    CEntity* flower = trial.InsertEntity(std::move(player));
    CHECK(flower != nullptr);
    CHECK(flower && flower->Plane() == EWorldPlane::Material);
    CHECK(flower && !trial.QueuePlaneChange(*flower, EWorldPlane::Pallid));
    CHECK(flower && flower->Plane() == EWorldPlane::Material);
    CHECK(flower && !trial.QueuePlaneChange(*flower, EWorldPlane::Material));
    CHECK(flower && flower->Plane() == EWorldPlane::Material);
    auto adjacent=CreateMob(EMobType::Beetle,&trial,{2048.f,2048.f},ERarity::Common);
    CEntity* other=trial.InsertEntity(std::move(adjacent));
    CHECK(other!=nullptr);
    if(flower&&other)
    {
        flower->RestorePlaneState(EWorldPlane::Pallid,{.25f,EDetachmentPhase::Stable,0.f});
        const float before=other->Health();
        CHECK(flower->IsCollision(*other));
        CHECK(trial.TryRegisterCarriedEntity(*other, *flower));
        trial.UnregisterCarriedEntity(other->GetHandle(), flower->GetHandle());
        other->TakeDamage(1.f,flower,EDamageType::True);
        CHECK(other->Health()<before);
        other->RestorePlaneState(EWorldPlane::Pallid,{.25f,EDetachmentPhase::Stable,0.f});
        CHECK(flower->IsCollision(*other));
        CHECK(trial.TryRegisterCarriedEntity(*other, *flower));
        trial.UnregisterCarriedEntity(other->GetHandle(), flower->GetHandle());
        other->TakeDamage(1.f,flower,EDamageType::True);
        CHECK(other->Health()<before);
    }
    auto* player_flower=dynamic_cast<CFlower*>(flower);
    CHECK(player_flower!=nullptr);
    const auto* bandage=FindPetalPrototype(ToPetalType(EModPetalType::PhantomBandage));
    CHECK(bandage!=nullptr);
    if(player_flower && bandage)
    {
        flower->RestorePlaneState(EWorldPlane::Pallid,{.91f,EDetachmentPhase::Collapsing,0.f});
        player_flower->LoadPetalSlot(0,bandage,ERarity::Common);
        CHECK(std::abs(flower->Detachment().lock_remaining-GetBandageUndeadDuration(ERarity::Common))<.001f);
        CHECK(std::abs(flower->Detachment().value-.91f)<.001f);
        CHECK(flower->Detachment().phase==EDetachmentPhase::Collapsing);
        CHECK(flower->ApplyDetachmentDelta(.2f));
        CHECK(flower->ApplyDetachmentDelta(-.05f));
        CHECK_NEAR(flower->Detachment().value,.91f,.000001f);
        CHECK_NEAR(flower->Detachment().deferred_delta,.15,.000001);
    }
}

TEST(InformationChainSignedTransferUsesCapacityAndFangRarity)
{
    CHECK_NEAR(information_chain::TransferAmount(0.8, 0.9f, 0), 0.1, 0.000001);
    CHECK_NEAR(information_chain::TransferAmount(-0.8, 0.01f, 0), -0.01, 0.000001);
    CHECK_NEAR(information_chain::TransferAmount(0.8, 0.f, 2), 0.1, 0.000001);
    CHECK_NEAR(information_chain::TransferAmount(-0.8, 1.f, 2), -0.1, 0.000001);
}

TEST(DetachmentEnvironmentReachesEndpointsAndPreservesPendingConversion)
{
    (void)Session();
    SDetachmentState polluted;
    polluted.Advance(480.f * 8.f, {1.f, 480.f}, .5f);
    CHECK(polluted.value == 1.f);
    CHECK(polluted.ReadyToTransform());
    CHECK(!polluted.Apply(-.01f, .5f));
    SDetachmentState cleared{.8f, EDetachmentPhase::Collapsing};
    cleared.Advance(80.f, {0.f, 8.f}, .5f);
    CHECK(cleared.value == 0.f);

    CGameWorld world("data/maps/test.tmj", 897);
    world.SetController(nullptr);
    world.ClearEntitiesForRestore();
    auto* flower = dynamic_cast<CPlayerFlower*>(Spawn(world, EMobType::PlayerFlower));
    const auto* bandage = FindPetalPrototype(ToPetalType(EModPetalType::PhantomBandage));
    CHECK(flower && bandage);
    if (!flower || !bandage) return;
    flower->RestorePlaneState(EWorldPlane::Material, {.9f, EDetachmentPhase::Collapsing});
    flower->LoadPetalSlot(0, bandage, ERarity::Common);
    CHECK(flower->ApplyDetachmentDelta(.3f));
    SDetachmentState lock = flower->Detachment();
    lock.lock_remaining = .01f;
    flower->RestorePlaneState(flower->Plane(), lock);
    world.Tick(.05f);
    CHECK(flower->IsDead());
    CHECK(flower->Detachment().value == 1.f);
    bool found_aggregate = false;
    for (CEntity* entity : world.GetAllEntities())
        found_aggregate |= dynamic_cast<CPallidAggregateMob*>(entity) != nullptr;
    CHECK(found_aggregate);
}

TEST(InformationAggregateRadiusUsesNormalMobRarityScale)
{
    (void)Session();
    CGameWorld world("data/maps/test.tmj", 898);
    for (const auto rarity : {ERarity::Common, ERarity::Rare, ERarity::Eternal, ERarity::Primordial})
    {
        const auto aggregate = CreatePallidAggregate(world, {1000.f, 1000.f}, rarity);
        CHECK(aggregate != nullptr);
        if (aggregate) CHECK_NEAR(aggregate->Radius(), game_config::WorldUnits(19.f) *
            game_config::GetMobRadiusScaleForLevel(GetLevel(rarity)), .0001);
    }
}

TEST(PallidAggregateTransferAndFusionThreshold)
{
    (void)Session();
    CGameWorld world("data/maps/pallid_trial.tmj", 907);
    world.SetController(nullptr);
    world.ClearEntitiesForRestore();
    auto* receiver = Spawn(world, EMobType::Beetle);
    std::vector<CPallidAggregateMob*> group;
    for (int i = 0; i < 5; ++i)
    {
        auto* mob = dynamic_cast<CPallidAggregateMob*>(world.InsertEntity(
            CreatePallidAggregate(world, {1000.f + i * 8.f, 1000.f}, ERarity::Common)));
        CHECK(mob);
        if (!mob) return;
        group.push_back(mob);
    }
    auto* donor = group.front();
    const auto hp = donor->Health();
    donor->OnTakeDamage(hp * 2.f, nullptr, EDamageType::Normal);
    CHECK(donor->Health() == hp);
    CHECK(receiver && receiver->SetDetachmentValue(.75f));
    if (!receiver) return;
    donor->TransferTo(*receiver, .5f);
    CHECK(donor->AggregateIntegrity() == .75f);
    CHECK(donor->Health() == hp * .75f);
    for (int i = 1; i < 5; ++i)
    {
        CHECK(world.TryConnectPallidAggregates(*group[i-1], *group[i]));
        for (auto* entity : world.GetAllEntities())
            if (auto* edge = dynamic_cast<CChainEntity*>(entity); edge && edge->IsPallidNetworkEdge())
                edge->RestoreNetworkState(i == 4 ? 6.f : 9.f, edge->NetworkWidth());
        world.UpdatePallidAggregateNetworks(.01f);
        CHECK(donor->fusion_progress == (i == 4 ? .5f : 0.f));
        CHECK(donor->CanPhysicallyCollideWith(group[1]) == (i < 4));
    }
}

TEST(PallidAggregateParallelFusionRespectsRarityAndIntegrity)
{
    (void)Session();
    for (auto rarity : {ERarity::Super, ERarity::Eternal, ERarity::Unique, ERarity::Primordial})
    {
        CGameWorld world("data/maps/pallid_trial.tmj", 908);
        world.SetController(nullptr);
        world.ClearEntitiesForRestore();
        CPallidAggregateMob* last = nullptr;
        for (int i = 0; i < 10; ++i)
        {
            auto* mob = dynamic_cast<CPallidAggregateMob*>(world.InsertEntity(
                CreatePallidAggregate(world, {1000.f + i * 4.f, 1000.f}, rarity)));
            CHECK(mob);
            if (!mob) return;
            mob->RestoreAggregateIntegrity(.5f);
            if (last) CHECK(world.TryConnectPallidAggregates(*last, *mob));
            last = mob;
        }
        for (auto* entity : world.GetAllEntities())
        {
            entity->Pos() = {1000.f, 1000.f};
            if (auto* edge = dynamic_cast<CChainEntity*>(entity); edge && edge->IsPallidNetworkEdge())
                edge->RestoreNetworkState(7.1f, edge->NetworkWidth());
        }
        world.ProcessPallidAggregateFusions(0.f);
        int count = 0;
        for (auto* entity : world.GetAllEntities())
            if (auto* mob = dynamic_cast<CPallidAggregateMob*>(entity); mob && !mob->IsMarkedForDes())
            {
                ++count;
                CHECK(mob->GetRarity() == (rarity == ERarity::Super ? ERarity::Eternal : ERarity::Primordial));
                CHECK_NEAR(mob->AggregateIntegrity(), .5, .000001);
            }
        CHECK(count == (rarity == ERarity::Primordial ? 10 : 2));
    }
}

TEST(PallidAggregateConvergesDuringWorldTicks)
{
    (void)Session();
    CGameWorld world("data/maps/pallid_trial.tmj", 909);
    world.SetController(nullptr);
    world.ClearEntitiesForRestore();
    CPallidAggregateMob* previous = nullptr;
    for (int i = 0; i < 5; ++i)
    {
        auto* mob = dynamic_cast<CPallidAggregateMob*>(world.InsertEntity(
            CreatePallidAggregate(world, {1000.f + i * 40.f, 1000.f}, ERarity::Common)));
        CHECK(mob);
        if (!mob) return;
        if (previous) CHECK(world.TryConnectPallidAggregates(*previous, *mob));
        previous = mob;
    }
    auto count = [&](ERarity rarity) {
        int n = 0;
        for (auto* entity : world.GetAllEntities())
            if (auto* mob = dynamic_cast<CPallidAggregateMob*>(entity); mob && !mob->IsMarkedForDes())
            {
                CHECK(std::isfinite(mob->Pos().x) && std::isfinite(mob->Pos().y));
                if (mob->GetRarity() == rarity) ++n;
            }
        return n;
    };
    for (int i = 0; i < 100; ++i) world.Tick(.05f);
    CHECK(count(ERarity::Common) == 5);
    for (int i = 0; i < 200 && count(ERarity::Unusual) == 0; ++i) world.Tick(.05f);
    CHECK(count(ERarity::Unusual) == 1);
    CHECK(count(ERarity::Common) == 0);
}

TEST(PallidAggregateNetworkRejectsCyclesAndFusesFiveWithBoundary)
{
    (void)Session();
    CGameWorld world("data/maps/pallid_trial.tmj", 901);
    world.SetController(nullptr);
    world.ClearEntitiesForRestore();
    std::vector<CPallidAggregateMob*> aggregates;
    for (int index = 0; index < 6; ++index)
        aggregates.push_back(dynamic_cast<CPallidAggregateMob*>(world.InsertEntity(
            CreatePallidAggregate(world, {1000.f + index * 8.f, 1000.f}, ERarity::Common))));
    CHECK(std::all_of(aggregates.begin(), aggregates.end(), [](auto* mob) { return mob != nullptr; }));
    if (std::any_of(aggregates.begin(), aggregates.end(), [](auto* mob) { return mob == nullptr; })) return;

    for (std::size_t index = 1; index < aggregates.size(); ++index)
        CHECK(world.TryConnectPallidAggregates(*aggregates[index - 1], *aggregates[index]));
    CHECK(!world.TryConnectPallidAggregates(*aggregates.front(), *aggregates.back()));

    for (auto* aggregate : aggregates) aggregate->Pos() = {1000.f, 1000.f};
    std::size_t active_edges = 0;
    for (CEntity* entity : world.GetAllEntities())
        if (auto* edge = dynamic_cast<CChainEntity*>(entity); edge && edge->IsPallidNetworkEdge())
        {
            edge->RestoreNetworkState(7.1f, edge->NetworkWidth());
            ++active_edges;
        }
    CHECK(active_edges == 5);

    world.ProcessPallidAggregateFusions(0.f);
    unsigned common_count = 0, unusual_count = 0;
    std::size_t remaining_edges = 0;
    for (CEntity* entity : world.GetAllEntities())
    {
        if (auto* aggregate = dynamic_cast<CPallidAggregateMob*>(entity);
            aggregate && !aggregate->IsDead() && !aggregate->IsMarkedForDes())
        {
            common_count += aggregate->GetRarity() == ERarity::Common;
            unusual_count += aggregate->GetRarity() == ERarity::Unusual;
        }
        if (auto* edge = dynamic_cast<CChainEntity*>(entity);
            edge && edge->IsPallidNetworkEdge() && !edge->IsMarkedForDes())
        {
            ++remaining_edges;
            const auto* parent = dynamic_cast<const CPallidAggregateMob*>(world.ResolveEntity(edge->FirstRef()));
            const auto* child = dynamic_cast<const CPallidAggregateMob*>(world.ResolveEntity(edge->SecondRef()));
            CHECK(parent && child);
            if (parent && child)
            {
                CHECK(parent->GetRarity() == ERarity::Unusual);
                CHECK(child->GetRarity() == ERarity::Common);
                CHECK_NEAR(edge->NetworkWidth(), 2.f * game_config::WorldUnits(19.f) *
                    game_config::GetMobRadiusScaleForLevel(GetLevel(ERarity::Epic)), .001);
            }
        }
    }
    CHECK(common_count == 1);
    CHECK(unusual_count == 1);
    CHECK(remaining_edges == 1);
}

TEST(InformationAggregateContactReachesFullDetachmentInCleanWorld)
{
    (void)Session();
    CGameWorld world("data/maps/pallid_trial.tmj", 899);
    world.SetController(nullptr);
    world.ClearEntitiesForRestore();
    CHECK(world.ConfigureDetachmentEnvironment(EWorldPlane::Material, {0.f, 8.f}));
    auto* flower = dynamic_cast<CPlayerFlower*>(Spawn(world, EMobType::PlayerFlower));
    auto* aggregate = world.InsertEntity(CreatePallidAggregate(world, {1000.f, 1000.f}, ERarity::Common));
    CHECK(flower && aggregate);
    if (!flower || !aggregate) return;
    // Keep the receiver alive through ordinary Flower body damage so this
    // fixture measures sustained detachment contact rather than killing it.
    aggregate->Health() = 1.e9f;
    CHECK(flower->SetDetachmentValue(.98f));
    for (unsigned tick = 0; tick < 1000 && !flower->IsDead(); ++tick)
    {
        flower->Pos() = aggregate->Pos() = {1000.f, 1000.f};
        world.Tick(.05f);
    }
    CHECK(flower->IsDead());
    CHECK(flower->Detachment().value == 1.f);
}

TEST(InformationChainJumpsBetweenMobsAndDepositsSignedRemainder)
{
    (void)Session();
    CGameWorld world("data/maps/test.tmj", 795);
    world.SetController(nullptr);
    world.ClearEntitiesForRestore();
    auto* origin = Spawn(world, EMobType::PlayerFlower, ERarity::Common, {600.f, 600.f});
    auto* near_mob = Spawn(world, EMobType::Beetle, ERarity::Common, {660.f, 600.f});
    auto* far_mob = Spawn(world, EMobType::Beetle, ERarity::Common, {720.f, 600.f});
    auto* other_plane = Spawn(world, EMobType::Beetle, ERarity::Common, {3500.f, 600.f});
    CHECK(origin && near_mob && far_mob && other_plane);
    if (!origin || !near_mob || !far_mob || !other_plane) return;
    other_plane->RestorePlaneState(EWorldPlane::Pallid, {.3f, EDetachmentPhase::Stable, 0.f});

    CHECK(near_mob->SetDetachmentValue(.99f));
    const auto revision = world.FieldRevision();
    EmitInformationChain(*origin, .4, ERarity::Common);
    CHECK_NEAR(near_mob->Detachment().value, 1.f, .000001);
    CHECK_NEAR(far_mob->Detachment().value, .195f, .000001);
    CHECK_NEAR(other_plane->Detachment().value, .3f, .000001);
    CHECK(world.FieldRevision() > revision);

    CHECK(near_mob->SetDetachmentValue(.01f));
    CHECK(far_mob->SetDetachmentValue(.8f));
    EmitInformationChain(*origin, -.4, ERarity::Common);
    CHECK_NEAR(near_mob->Detachment().value, 0.f, .000001);
    CHECK_NEAR(far_mob->Detachment().value, .605f, .000001);
    CHECK_NEAR(other_plane->Detachment().value, .3f, .000001);
    CHECK_NEAR(origin->Detachment().value, 0.f, .000001);

    // A locked, higher-rarity receiver accepts into signed debt without moving
    // its displayed detachment. Unused budget still reaches the sparse field.
    auto* locked = dynamic_cast<CFlower*>(Spawn(world, EMobType::PlayerFlower,
        ERarity::Rare, {1600.f, 1600.f}));
    const auto* bandage = FindPetalPrototype(ToPetalType(EModPetalType::PhantomBandage));
    CHECK(locked && bandage);
    if (!locked || !bandage) return;
    locked->RestorePlaneState(EWorldPlane::Material, {.25f, EDetachmentPhase::Stable, 0.f});
    locked->LoadPetalSlot(0, bandage, ERarity::Rare);
    origin->Pos() = {1540.f, 1600.f};
    const double expected = information_chain::TransferAmount(.8, .25,
        GetLevel(ERarity::Rare) - GetLevel(ERarity::Common));
    EmitInformationChain(*origin, .8, ERarity::Common);
    CHECK_NEAR(locked->Detachment().value, .25f, .000001);
    CHECK_NEAR(locked->Detachment().DeferredDelta(), expected, .000001);
}

TEST(PhantomBandageAccumulatesEnvironmentAndSpendInOrdinaryWorld)
{
    (void)Session();
    CGameWorld world("data/maps/test.tmj", 793);
    world.SetController(nullptr);
    world.ClearEntitiesForRestore();
    auto* flower = dynamic_cast<CFlower*>(Spawn(world, EMobType::PlayerFlower));
    const auto* bandage = FindPetalPrototype(ToPetalType(EModPetalType::PhantomBandage));
    CHECK(flower && bandage);
    if (!flower || !bandage) return;
    CHECK(world.PallidEnabled());
    flower->RestorePlaneState(EWorldPlane::Material, {.3f, EDetachmentPhase::Stable, 0.f});
    flower->LoadPetalSlot(0, bandage, ERarity::Common);
    CHECK(flower->Detachment().Locked());
    CHECK(flower->TrySpendDetachment(.05f));
    CHECK_NEAR(flower->Detachment().value, .3f, .000001);
    CHECK_NEAR(flower->Detachment().deferred_delta, -.05, .000001);
    world.Tick(.25f);
    CHECK_NEAR(flower->Detachment().value, .3f, .000001);
    CHECK_NEAR(flower->Detachment().deferred_delta, -.05 - .3 * .25 / 8.0, .000001);
    world.Tick(GetBandageUndeadDuration(ERarity::Common));
    CHECK(!flower->Detachment().HasDeferredLock());
    CHECK(!flower->GetSlots()[0].m_p_proto);
    CHECK(flower->Detachment().value < .3f);
}

TEST(PhantomBandageExpiryPreservesUnlockedRemainderOfTick)
{
    (void)Session();
    CGameWorld world("data/maps/test.tmj", 794);
    world.SetController(nullptr);
    world.ClearEntitiesForRestore();
    world.SetPallidEnabled(true);
    CHECK(world.ConfigureDetachmentEnvironment(EWorldPlane::Material, {0.f, 8.f}));
    auto* flower = dynamic_cast<CFlower*>(Spawn(world, EMobType::PlayerFlower));
    const auto* bandage = FindPetalPrototype(ToPetalType(EModPetalType::PhantomBandage));
    CHECK(flower && bandage);
    if (!flower || !bandage) return;
    flower->RestorePlaneState(EWorldPlane::Material, {.3f, EDetachmentPhase::Stable, 0.f});
    flower->LoadPetalSlot(0, bandage, ERarity::Common);
    SDetachmentState lock = flower->Detachment();
    lock.lock_remaining = .1f;
    flower->RestorePlaneState(flower->Plane(), lock);
    world.Tick(.25f);
    const double expected = (.3 - .3 * .1 / 8.0) * std::exp(-.15 / 8.0);
    CHECK_NEAR(flower->Detachment().value, expected, .000001);
    CHECK(!flower->GetSlots()[0].m_p_proto);
}

TEST(PhantomBandageFlowerDeathImmediatelySettlesAndEmitsStoredBurst)
{
    (void)Session();
    CGameWorld world("data/maps/pallid_trial.tmj", 894);
    world.SetController(nullptr);
    world.ClearEntitiesForRestore();
    auto* flower = dynamic_cast<CPlayerFlower*>(Spawn(world, EMobType::PlayerFlower));
    const auto* bandage = FindPetalPrototype(ToPetalType(EModPetalType::PhantomBandage));
    CHECK(flower && bandage);
    if (!flower || !bandage) return;

    flower->RestorePlaneState(EWorldPlane::Pallid, {.4f, EDetachmentPhase::Stable});
    flower->LoadPetalSlot(0, bandage, ERarity::Common);
    CHECK(flower->Detachment().Locked());
    CHECK(flower->ApplyDetachmentDelta(.2f));
    const auto revision = world.FieldRevision();
    flower->EnterDeathState();

    CHECK(flower->IsDead());
    CHECK(!flower->Detachment().HasDeferredLock());
    CHECK(!flower->GetSlots()[0].m_p_proto);
    CHECK_NEAR(flower->Detachment().value, .6f, .000001);
    CHECK(world.FieldRevision() > revision);
}

TEST(PhantomBandageSettlesSignedDebtAndForceUnequips)
{
    (void)Session();
    const auto* bandage = FindPetalPrototype(ToPetalType(EModPetalType::PhantomBandage));
    CHECK(bandage != nullptr);
    if (!bandage) return;

    CGameWorld positive_world("data/maps/test.tmj", 791);
    positive_world.SetController(nullptr);
    positive_world.ClearEntitiesForRestore();
    positive_world.SetPallidEnabled(true);
    auto* positive = dynamic_cast<CFlower*>(Spawn(positive_world, EMobType::PlayerFlower));
    CHECK(positive != nullptr);
    if (positive)
    {
        positive->RestorePlaneState(EWorldPlane::Material, {.8f, EDetachmentPhase::Collapsing, 0.f});
        positive->LoadPetalSlot(0, bandage, ERarity::Common);
        CHECK(positive->Detachment().Locked());
        CHECK(positive->ApplyDetachmentDelta(.5f));
        auto state = positive->Detachment();
        state.lock_remaining = 0.f;
        positive->RestorePlaneState(positive->Plane(), state);
        const auto revision = positive_world.FieldRevision();
        positive->ResolveExpiredPhantomBandage();
        CHECK_NEAR(positive->Detachment().value, 1.f, .000001);
        CHECK(!positive->Detachment().HasDeferredLock());
        CHECK(!positive->GetSlots()[0].m_p_proto);
        CHECK(positive_world.FieldRevision() > revision);
    }

    CGameWorld inverse_world("data/maps/test.tmj", 792);
    inverse_world.SetController(nullptr);
    inverse_world.ClearEntitiesForRestore();
    inverse_world.SetPallidEnabled(true);
    auto* inverse = dynamic_cast<CFlower*>(Spawn(inverse_world, EMobType::PlayerFlower));
    CHECK(inverse != nullptr);
    if (inverse)
    {
        inverse->RestorePlaneState(EWorldPlane::Material, {.2f, EDetachmentPhase::Stable, 0.f});
        inverse->LoadPetalSlot(0, bandage, ERarity::Rare);
        CHECK(inverse->ApplyDetachmentDelta(-.5f));
        inverse_world.Tick(GetBandageUndeadDuration(ERarity::Rare) + .05f);
        CHECK_NEAR(inverse->Detachment().value, 0.f, .000001);
        CHECK(!inverse->Detachment().HasDeferredLock());
        CHECK(!inverse->GetSlots()[0].m_p_proto);
    }
}

TEST(PallidDetachmentValuesAndSnapshotsSupportEveryEntityFamily)
{
    (void)Session();
    CGameWorld world("data/maps/test.tmj", 779);
    world.SetController(nullptr);
    world.ClearEntitiesForRestore();
    world.SetPallidEnabled(true);
    auto* flower = dynamic_cast<CFlower*>(Spawn(world, EMobType::PlayerFlower));
    CHECK(flower != nullptr);
    if (!flower) return;
    flower->LoadPetalSlot(0, FindPetalPrototype(EPetalType::Basic), ERarity::Common);
    flower->GetSlots()[0].SpawnCopy(0, flower);
    CEntity* petal = flower->GetSlots()[0].m_p_petals[0];
    CHECK(petal != nullptr);
    if (!petal) return;
    auto* missile = world.InsertEntity(std::make_unique<CMissile>(
        &world, florrbt::Vector2f{1500.f, 1500.f}, 4.f, florrbt::Vector2f{1.f, 0.f},
        0.f, 0.f, 10.f, 120.f, flower));
    auto* drop = world.InsertEntity(std::make_unique<CDrop>(
        &world, florrbt::Vector2f{1800.f, 1500.f}, EPetalType::Basic, ERarity::Common));
    auto* portal = world.InsertEntity(std::make_unique<CPortal>(
        &world, florrbt::Vector2f{2100.f, 1500.f}, 20.f, "test"));
    auto* zone = world.InsertEntity(std::make_unique<CSpiderWebZone>(
        &world, florrbt::Vector2f{2400.f, 1500.f}, 50.f, flower, 120.f, .8f));
    CHECK(missile && drop && portal && zone);
    if (!missile || !drop || !portal || !zone) return;

    CSnapshotService snapshots;
    const std::array<CEntity*, 5> entities{petal, missile, drop, portal, zone};
    std::array<SEntityHandle, 5> identities;
    for (std::size_t i = 0; i < entities.size(); ++i)
    {
        auto* entity = entities[i];
        identities[i] = entity->GetHandle();
        CHECK(entity->SetDetachmentValue(.75f));
        CHECK(entity->Detachment().phase == EDetachmentPhase::Stable);
        CHECK(entity->ApplyDetachmentDelta(.25f));
        CHECK_NEAR(entity->Detachment().value, 1.f, .0001);
        CHECK(!entity->Detachment().ReadyToTransform());
        CHECK(!entity->SetDetachmentValue(-.01f));
        CHECK(!entity->SetDetachmentValue(std::numeric_limits<float>::quiet_NaN()));

        const auto snap = snapshots.BuildEntitySnap(*entity, *flower);
        CHECK(snap.pallid.has_value());
        if (snap.pallid)
        {
            CHECK(snap.pallid->detachment == 255);
            CHECK(snap.pallid->phase == static_cast<std::uint8_t>(EDetachmentPhase::Stable));
        }
        CJsonOwner debug(BuildDebugEntitySnapshot(*entity, snapshots));
        CSnapshotReader debug_state(json_object_get(debug.get(), "pallid"));
        CHECK_NEAR(debug_state.Float("detachment"), 1.f, .0001);
    }
    world.Tick(.05f);
    for (const auto& identity : identities)
    {
        const auto* entity = world.ResolveEntity(identity);
        CHECK(entity != nullptr);
        if (entity)
        {
            CHECK_NEAR(entity->Detachment().value, std::exp(-.05 / 8.0), .0001);
            CHECK(!entity->Detachment().ReadyToTransform());
        }
    }

    auto* ghost = Spawn(world, EMobType::Ghost, ERarity::Common, {3000.f, 3000.f});
    CHECK(ghost != nullptr);
    if (!ghost) return;
    CHECK(ghost->Plane() == EWorldPlane::Material);
    CHECK_NEAR(ghost->Detachment().value, ghost_detachment_value, .0001);
    world.Tick(.05f);
    CHECK_NEAR(ghost->Detachment().value, ghost_detachment_value * std::exp(-.05 / 8.0), .0001);
    CHECK(ghost->Detachment().phase == EDetachmentPhase::Stable);
}

TEST(PhantomFangRefundAndGlassDetachmentScaling)
{
    (void)Session();
    CHECK(std::abs(PhantomFangDetachmentCost(ERarity::Common)) < .000001f);
    CHECK(std::abs(PhantomFangDetachmentCost(ERarity::Unusual) - .0025f) < .000001f);
    CHECK(std::abs(PhantomFangDetachmentCost(ERarity::Primordial) - .025f) < .000001f);
    CHECK(std::abs(PhantomFangDetachmentCost(ERarity::Expensive)) < .000001f);

    CGameWorld world("data/maps/pallid_trial.tmj", 781);
    world.SetController(nullptr);
    world.SetPallidEnabled(true);
    auto* owner = dynamic_cast<CFlower*>(Spawn(world, EMobType::PlayerFlower, ERarity::Common, {1800.f, 1800.f}));
    auto* target = Spawn(world, EMobType::Beetle, ERarity::Common, {2400.f, 1800.f});
    CHECK(owner != nullptr && target != nullptr);
    if (!owner || !target) return;
    owner->SetTeam(1);
    target->SetTeam(2);
    owner->RestorePlaneState(EWorldPlane::Pallid, {.75f, EDetachmentPhase::Stable, 0.f});
    target->RestorePlaneState(EWorldPlane::Pallid, {.25f, EDetachmentPhase::Stable, 0.f});

    CPhantomGlassBehavior glass_behavior;
    const SPetalStats glass_stats = glass_behavior.GetPetalStats(ERarity::Common);
    CHECK(std::abs(glass_stats.damage - 15.f * game_config::default_glass_base_damage) < .001f);
    CHECK(std::abs(glass_stats.health - 1.2f * game_config::default_basic_base_health) < .001f);
    const auto* glass_proto = FindPetalPrototype(ToPetalType(EModPetalType::PhantomGlass));
    CHECK(glass_proto != nullptr);
    if (!glass_proto) return;
    owner->LoadPetalSlot(0, glass_proto, ERarity::Common);
    owner->GetSlots()[0].RefreshPetalState(owner);
    owner->GetSlots()[0].SpawnCopy(0, owner);
    CPetal* glass = owner->GetSlots()[0].m_p_petals[0];
    CHECK(glass != nullptr);
    CHECK(dynamic_cast<CPhantomGlassPetal*>(glass) != nullptr);
    if (!glass) return;
    float first_hit = 100.f, second_hit = 100.f;
    glass_behavior.OnPetalHit(glass, ERarity::Common, target, first_hit);
    glass_behavior.OnPetalHit(glass, ERarity::Common, target, second_hit);
    CHECK(std::abs(first_hit - glass->m_final_petal_stats.damage * .5f) < .001f);
    CHECK(std::abs(second_hit - first_hit) < .001f); // No per-target hit cooldown.
    glass->Health() = glass->m_final_petal_stats.health;
    glass->OnTakeDamage(10.f, target, EDamageType::True);
    CHECK(std::abs(glass->Health() - (glass->m_final_petal_stats.health - 5.f)) < .001f);
    glass->Health() = glass->m_final_petal_stats.health;
    target->RestorePlaneState(EWorldPlane::Pallid, {.9f, EDetachmentPhase::Collapsing, 0.f});
    glass->OnTakeDamage(10.f, target, EDamageType::True);
    CHECK(std::abs(glass->Health() - glass->m_final_petal_stats.health) < .001f);
    target->RestorePlaneState(EWorldPlane::Pallid, {.25f, EDetachmentPhase::Stable, 0.f});

    const auto* fang_proto = FindPetalPrototype(ToPetalType(EModPetalType::PhantomFang));
    CHECK(fang_proto != nullptr);
    if (!fang_proto) return;
    auto* fang_owner = dynamic_cast<CFlower*>(Spawn(world, EMobType::PlayerFlower, ERarity::Common, {3000.f, 1800.f}));
    CHECK(fang_owner != nullptr);
    if (!fang_owner) return;
    fang_owner->SetTeam(1);
    fang_owner->RestorePlaneState(EWorldPlane::Pallid, {.2f, EDetachmentPhase::Stable, 0.f});
    fang_owner->LoadPetalSlot(0, fang_proto, ERarity::Primordial);
    fang_owner->GetSlots()[0].RefreshPetalState(fang_owner);
    fang_owner->GetSlots()[0].SpawnCopy(0, fang_owner);
    CPetal* fang = fang_owner->GetSlots()[0].m_p_petals[0];
    CHECK(fang != nullptr);
    if (!fang) return;
    CHECK(std::abs(fang_owner->Detachment().value - .175f) < .001f);
    target->RestorePlaneState(EWorldPlane::Pallid, {.99f, EDetachmentPhase::Stable, 0.f});
    CHECK(ResolvePhantomFangContact(*fang, *target)); // Only .01 fits under the target's cap.
    fang->OnBeforeRemoved(EEntityRemovalReason::Expired);
    CHECK(std::abs(fang_owner->Detachment().value - .19f) < .001f); // .025 cost minus .01 transferred.

    auto* refund_owner = dynamic_cast<CFlower*>(Spawn(world, EMobType::PlayerFlower, ERarity::Common, {3600.f, 1800.f}));
    CHECK(refund_owner != nullptr);
    if (!refund_owner) return;
    refund_owner->SetTeam(1);
    refund_owner->RestorePlaneState(EWorldPlane::Pallid, {.2f, EDetachmentPhase::Stable, 0.f});
    refund_owner->LoadPetalSlot(0, fang_proto, ERarity::Primordial);
    refund_owner->GetSlots()[0].RefreshPetalState(refund_owner);
    refund_owner->GetSlots()[0].SpawnCopy(0, refund_owner);
    CPetal* unequipped_fang = refund_owner->GetSlots()[0].m_p_petals[0];
    CHECK(unequipped_fang != nullptr);
    if (!unequipped_fang) return;
    unequipped_fang->MarkForDestroy(EEntityRemovalReason::Replaced);
    unequipped_fang->OnBeforeRemoved(EEntityRemovalReason::Replaced);
    CHECK(std::abs(refund_owner->Detachment().value - .225f) < .001f); // Double refund on non-contact removal.
    unequipped_fang->OnBeforeRemoved(EEntityRemovalReason::Replaced);
    CHECK(std::abs(refund_owner->Detachment().value - .225f) < .001f); // Refund is idempotent.
}
