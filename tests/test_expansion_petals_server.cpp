#include "test_framework.h"
#include "Server/Game/entities/petals/expansion_petals.h"
#include "Server/Game/entities/petals/petals_behavior.h"
#include "Server/Game/entities/expansion_mobs.h"
#include "Server/Game/controllers/melee_controller.h"
#include "Server/Game/states/states.h"
#include "Server/Game/gameworld.h"
#include "Server/HotReload/snapshot_archive.h"

bool RegisterPetals(std::string& error);

TEST(PlankDefenseUsesOneFixedReachReduction)
{
    std::string error; CHECK(RegisterPetals(error)); CHECK(RegisterMobs(error));
    CGameWorld world("data/maps/test.tmj", 913); world.SetController(nullptr); world.ClearEntitiesForRestore();
    SFlowerStats stats; stats.max_health = 100.f; stats.radius = 20.f;
    auto owned = std::make_unique<CNormalFlower>(&world, florrbt::Vector2f{400.f, 400.f}, 20.f,
                                                EMobType::NormalFlower, ERarity::Common, stats);
    auto* flower = dynamic_cast<CFlower*>(world.InsertEntity(std::move(owned)));
    CHECK(flower); if (!flower) return;
    flower->SetDefending(true);
    const auto* prototype = FindPetalPrototype(EPetalType::Plank);
    CHECK(prototype); if (!prototype) return;
    flower->LoadPetalSlot(0, prototype, ERarity::Common);
    auto& slot = flower->GetSlots()[0];
    slot.SpawnCopy(0, flower);
    flower->Tick(.05f); // establishes layout copy indices and runs one normal, collision-free slot tick
    CPetal* plank = slot.m_p_petals[0];
    CHECK(plank); if (!plank) return;
    plank->RefreshOrbitAnchor(flower);
    prototype->m_p_behavior->OnTick(plank, ERarity::Common, flower, .05f);

    const float effective_follow = game_config::default_petal_orbit_k *
        game_config::default_petal_follow_k_multiplier * game_config::default_petal_follow_multiplier;
    const float one_reduction = flower->GetBaseStats()->radius + game_config::default_petal_orbit_radius +
        game_config::default_petal_neutral_reach + game_config::default_petal_defend_offset;
    CHECK_NEAR(std::hypot(plank->m_vel.x, plank->m_vel.y) / effective_follow, one_reduction, .01f);
}

TEST(NativeDominoAndDiceUseStoredFacesForActualDamage)
{
    std::string error; CHECK(RegisterPetals(error)); CHECK(RegisterMobs(error));
    CGameWorld world("data/maps/test.tmj",914);world.SetController(nullptr);world.ClearEntitiesForRestore();
    SFlowerStats stats;stats.max_health=10000;stats.max_mana=10000;stats.armor=0;
    auto owner=std::make_unique<CNormalFlower>(&world,florrbt::Vector2f{400,400},20,EMobType::NormalFlower,ERarity::Common,stats);
    auto* flower=static_cast<CFlower*>(world.InsertEntity(std::move(owner)));flower->SetTeam(1);
    auto target=std::make_unique<CNormalFlower>(&world,florrbt::Vector2f{600,600},20,EMobType::NormalFlower,ERarity::Common,stats);
    target->SetTeam(2);auto* enemy=world.InsertEntity(std::move(target));
    auto make=[&](EPetalType type){auto p=FindPetalPrototype(type)->m_factory(flower,0,ERarity::Common);return static_cast<CExpansionPetal*>(world.InsertEntity(std::move(p)));};
    auto* domino=make(EPetalType::Domino);auto& domino_behavior=*FindPetalPrototype(EPetalType::Domino)->m_p_behavior;
    domino_behavior.OnPetalSpawned(domino,ERarity::Common,flower);
    const float health=domino->Health();
    for(int a=1;a<=6;++a)for(int b=1;b<=6;++b){domino->roll_a=a;domino->roll_b=b;domino->runtime_damage_multiplier=float(a*b);
        float damage=1;domino_behavior.OnPetalHit(domino,ERarity::Common,enemy,damage);
        CHECK_NEAR(damage,a*b,.0001);CHECK(domino->Health()==health);
        CHECK(domino->GetRuntimeVisual().variant==(a-1)*6+b-1);}
    auto* dice=make(EPetalType::Dice);auto& dice_behavior=*FindPetalPrototype(EPetalType::Dice)->m_p_behavior;
    dice_behavior.OnPetalSpawned(dice,ERarity::Common,flower);
    for(int i=0;i<50;++i){dice_behavior.OnTick(dice,ERarity::Common,flower,1.f);
        CHECK(dice->roll_a>=1&&dice->roll_a<=6);if(dice->runtime_damage_multiplier==35.f)CHECK(dice->roll_a==6);
        const auto seed=dice->random_state;float first=1,second=1;
        dice_behavior.OnPetalHit(dice,ERarity::Common,enemy,first);dice_behavior.OnPetalHit(dice,ERarity::Common,enemy,second);
        CHECK(first==second&&dice->random_state==seed);}
    CHECK(FindPetalPrototype(EPetalType::Fang)->m_p_behavior->GetPetalStats(ERarity::Unique).health==1.f);
    CHECK_NEAR(expansion_logic::LuckyProbability(.9f,1e9f),.95f,.0001);
}

namespace
{
struct ExpansionFixture
{
    static const char* Map()
    {
        std::string error;
        CHECK(RegisterPetals(error));
        CHECK(RegisterMobs(error));
        return "data/maps/test.tmj";
    }
    CGameWorld world;
    CFlower* flower = nullptr;
    ExpansionFixture() : world(Map(),913)
    {
        world.SetController(nullptr);
        world.ClearEntitiesForRestore();
        SFlowerStats stats;
        stats.max_health = 10000; stats.max_mana = 10000; stats.armor = 0;
        const auto position=world.NearestUnblockedPosition({2000,2000},20.f).value_or(florrbt::Vector2f{2000,2000});
        auto owner=std::make_unique<CNormalFlower>(&world,position,20.f,EMobType::NormalFlower,ERarity::Common,stats);
        owner->SetTeam(1);
        flower=static_cast<CFlower*>(world.InsertEntity(std::move(owner)));
        flower->Mana()=10000;
    }
    CExpansionPetal* Equip(EPetalType type,int slot=0,ERarity rarity=ERarity::Common)
    {
        flower->LoadPetalSlot(slot,FindPetalPrototype(type),rarity);
        auto& target=flower->GetSlots()[slot];
        target.SpawnCopy(0,flower);
        auto* petal=dynamic_cast<CExpansionPetal*>(target.m_p_petals[0]);
        CHECK(petal!=nullptr);
        return petal;
    }
    CPetalBehavior& Behavior(EPetalType type)
    { return *FindPetalPrototype(type)->m_p_behavior; }
};
}

TEST(ExpansionAllApprovedTypesHaveConcreteFactoriesAndFiniteStats)
{
    ExpansionFixture fixture;
    for(int id=81;id<=128;++id)
    {
        const auto* proto=FindPetalPrototype(static_cast<EPetalType>(id));
        CHECK(proto && proto->m_factory && proto->m_p_behavior);
        if(!proto) continue;
        for(ERarity rarity:{ERarity::Common,ERarity::Mythic,ERarity::Ultra,ERarity::Super,ERarity::Unique,ERarity::Primordial})
        {
            const auto stats=proto->m_p_behavior->GetPetalStats(rarity);
            CHECK(std::isfinite(stats.damage) && stats.damage>=0);
            CHECK(std::isfinite(stats.health) && stats.health>=0);
            CHECK(std::isfinite(stats.reload) && stats.reload>=0);
            CHECK(dynamic_cast<CExpansionPetal*>(proto->m_factory(fixture.flower,0,rarity).get())!=nullptr);
        }
    }
}
TEST(ExpansionUserOverridesAndDamagePhasesAreRegistered)
{
    ExpansionFixture fixture;
    auto* lotus=fixture.Equip(EPetalType::Lotus);
    CHECK(lotus && !lotus->IsDead() && !lotus->CanCollide());
    CHECK(lotus->Health()==0 && lotus->m_final_petal_stats.damage==0);
    CHECK_NEAR(fixture.Behavior(EPetalType::Fang).GetPetalStats(ERarity::Common).health,1.f,.0001f);
    CHECK(!fixture.Behavior(EPetalType::Salt).GetPetalStats(ERarity::Common).stack);
    CHECK(fixture.Behavior(EPetalType::Sponge).GetFlowerDamageStage()==EPetalDamageStage::Defer);
    CHECK(fixture.Behavior(EPetalType::Cotton).GetFlowerDamageStage()==EPetalDamageStage::Absorb);
    CHECK(fixture.Behavior(EPetalType::Rubber).GetFlowerDamageStage()==EPetalDamageStage::Absorb);
    CHECK(fixture.Behavior(EPetalType::TalismanOfEvasion).GetFlowerDamagePriority()<fixture.Behavior(EPetalType::NazarAmulet).GetFlowerDamagePriority());
    auto* pearl=fixture.Equip(EPetalType::Pearl,1);
    CHECK(pearl->CollidesWithWalls());
    auto mjolnir=FindPetalPrototype(EPetalType::Fragment)->m_factory(fixture.flower,2,ERarity::Unique);
    CHECK(FindPetalPrototype(EPetalType::Fragment)->m_p_behavior->GetPetalDamageType(mjolnir.get())==EDamageType::Lighting);
    CHECK_NEAR(mjolnir->m_base_petal_stats.damage,328050,1);
}

TEST(NativeCrownCreatesEmergingMummyAtRandomTilePosition)
{
    ExpansionFixture fixture;auto* crown=fixture.Equip(EPetalType::PharaohCrown);CHECK(crown);if(!crown)return;
    fixture.Behavior(EPetalType::PharaohCrown).OnTick(crown,ERarity::Common,fixture.flower,1.f);
    int count=0;fixture.world.ForEachEntity([&](CEntity* entity){
        auto* mob=dynamic_cast<CMobBase*>(entity);if(!mob||mob->GetMobType()!=EMobType::SummonedMummy)return;
        ++count;const float distance=DistanceSq(mob->Pos(),fixture.flower->Pos());
        const float tile=fixture.world.GetMap()->tile_width;
        CHECK(distance>0.f&&distance<=tile*tile+.01f);CHECK(mob->HasState<CSummonEmergenceState>());
        CHECK_NEAR(mob->Radius(),FindMobPrototype(EMobType::SummonedBeetle)->BuildStats(ERarity::Common).radius,.001);
        // 出土期间必须按潜地处理，否则会和普通生物发生物理碰撞。
        CHECK(IsDiggingEntity(mob));
        const auto* controller=dynamic_cast<const CSummonedMeleeController*>(mob->GetController());
        CHECK(controller&&!controller->LeashEnabled());
    });CHECK(count==1);
}

TEST(NativeStickSummonsUseLowerRarityAndNoPlayerLeash)
{
    ExpansionFixture fixture;auto* stick=fixture.Equip(EPetalType::MysteriousStick,0,ERarity::Epic);CHECK(stick);if(!stick)return;
    fixture.Behavior(EPetalType::MysteriousStick).OnTick(stick,ERarity::Epic,fixture.flower,4.f);
    int sandstorms=0;fixture.world.ForEachEntity([&](CEntity* entity){
        auto* mob=dynamic_cast<CMobBase*>(entity);if(!mob||mob->GetMobType()!=EMobType::SummonedSandstorm)return;
        ++sandstorms;
        CHECK(mob->GetRarity()==ERarity::Rare);
        const auto* controller=dynamic_cast<const CSummonedMeleeController*>(mob->GetController());
        CHECK(controller&&!controller->LeashEnabled());
    });CHECK(sandstorms==4);
}

TEST(NativeAnkhOrbitsUntilAttackAndOnlyReturnsOnDestruction)
{
    ExpansionFixture fixture;auto* ankh=fixture.Equip(EPetalType::Ankh);CHECK(ankh);if(!ankh)return;
    CHECK(ankh->phase==0);CHECK(!ankh->m_thrown);
    fixture.flower->m_attacking=false;
    fixture.Behavior(EPetalType::Ankh).OnTick(ankh,ERarity::Common,fixture.flower,.1f);
    CHECK(ankh->phase==0);
    fixture.flower->m_attacking=true;
    fixture.Behavior(EPetalType::Ankh).OnTick(ankh,ERarity::Common,fixture.flower,.1f);
    CHECK(ankh->phase==1);CHECK(ankh->m_thrown);const auto anchor=ankh->placed_pos;
    fixture.flower->Pos()=anchor+florrbt::Vector2f{80,0};const auto moved=fixture.flower->Pos();
    for(const bool attack:{true,false,true,false}){fixture.flower->m_attacking=attack;
        fixture.Behavior(EPetalType::Ankh).OnTick(ankh,ERarity::Common,fixture.flower,.1f);
        CHECK(fixture.flower->Pos()==moved);CHECK(ankh->phase==1);}
    fixture.Behavior(EPetalType::Ankh).OnPetalDestroyed(ankh,ERarity::Common,fixture.flower);
    CHECK(ankh->completed);CHECK(DistanceSq(fixture.flower->Pos(),anchor)<1.f);
}

TEST(NativeAnkhLoadingAndLaserReachFollowTheirSeparateContracts)
{
    ExpansionFixture fixture;
    const auto& behavior=fixture.Behavior(EPetalType::Ankh);
    CHECK_NEAR(behavior.GetPetalStats(ERarity::Common).preload,256.f,.0001);
    CHECK_NEAR(behavior.GetPetalStats(ERarity::Common).reload,.5f,.0001);
    CHECK_NEAR(behavior.GetPetalStats(ERarity::Super).preload,2.f,.0001);
    auto* laser=fixture.Equip(EPetalType::Laser);
    fixture.flower->m_attacking=false;
    const float neutral=GetOrbitDistance(laser,fixture.flower);
    fixture.flower->m_attacking=true;
    CHECK_NEAR(GetOrbitDistance(laser,fixture.flower),neutral,.0001);
}

TEST(NativeAnchoredAnkhKeepsItsSlotUntilDestroyed)
{
    ExpansionFixture fixture;auto* ankh=fixture.Equip(EPetalType::Ankh);CHECK(ankh);if(!ankh)return;
    auto& slot=fixture.flower->GetSlots()[0];slot.m_reload_timers[0]=0.f;fixture.flower->m_attacking=true;
    for(int i=0;i<30;i++){
        slot.Tick(.1f,fixture.flower);ankh->OnTickActions(.1f);
        CHECK(slot.m_p_petals.size()==1&&slot.m_p_petals[0]==ankh);CHECK(slot.m_reload_timers[0]==0.f);
    }
    int alive=0;fixture.world.ForEachEntity([&](CEntity* e){if(auto* p=dynamic_cast<CPetal*>(e);p&&p->GetPetalType()==EPetalType::Ankh&&!p->IsMarkedForDes())++alive;});
    CHECK(alive==1);CHECK(ankh->phase==1);
    ankh->MarkForDestroy(EEntityRemovalReason::Defeated);ankh->OnBeforeRemoved(EEntityRemovalReason::Defeated);
    CHECK(slot.m_p_petals[0]==nullptr);CHECK_NEAR(slot.m_reload_timers[0],.5f,.0001);
    fixture.flower->m_attacking=false;slot.Tick(.5f,fixture.flower);
    CHECK(slot.m_p_petals[0]&&slot.m_p_petals[0]!=ankh);
}
TEST(NativeLegacyDetachedAnkhIsReattachedWithoutDuplicatingOrTeleporting)
{
    ExpansionFixture fixture;auto* anchor=fixture.Equip(EPetalType::Ankh);CHECK(anchor);if(!anchor)return;
    auto& slot=fixture.flower->GetSlots()[0];fixture.flower->m_attacking=true;
    fixture.Behavior(EPetalType::Ankh).OnTick(anchor,ERarity::Common,fixture.flower,.1f);
    slot.m_p_petals[0]=nullptr;slot.StartReload(0,.5f);anchor->OnTickActions(.1f);
    CHECK(slot.m_p_petals[0]==anchor);CHECK(slot.m_reload_timers[0]==0.f);
    auto duplicate=slot.m_p_proto->m_factory(fixture.flower,0,ERarity::Common);
    auto* old=dynamic_cast<CExpansionPetal*>(fixture.world.InsertEntity(std::move(duplicate)));CHECK(old);if(!old)return;
    fixture.Behavior(EPetalType::Ankh).OnPetalSpawned(old,ERarity::Common,fixture.flower);
    old->slot_epoch=slot.GetLifecycleEpoch();old->phase=1;old->BeginThrow({1,0},0,.4f,false,true,false);
    const auto before=fixture.flower->Pos();old->OnTickActions(.1f);
    CHECK(old->IsMarkedForDes());CHECK(old->RemovalReason()==EEntityRemovalReason::Transformed);
    CHECK(slot.m_p_petals[0]==anchor);CHECK(fixture.flower->Pos()==before);CHECK(!old->completed);
}
TEST(ExpansionSpongeReplayUsesCottonAndDoesNotDeferAgain)
{
    ExpansionFixture fixture;
    auto* sponge=fixture.Equip(EPetalType::Sponge);
    auto* cotton=fixture.Equip(EPetalType::Cotton,1);
    fixture.flower->CommitActionView();
    CHECK_NEAR(fixture.flower->GetFinalStats()->max_health,5000.f,.001);
    fixture.flower->Health()=100;
    fixture.flower->TakeDamage(10.f,nullptr,EDamageType::Normal);
    CHECK_NEAR(fixture.flower->Health(),100,.001);
    CHECK_NEAR(cotton->Health(),2,.001);
    CHECK(sponge->debts.size()==1);
    if(sponge->debts.empty()) return;
    CHECK_NEAR(sponge->debts[0].max_health_reference,5000.f,.001);
    fixture.Behavior(EPetalType::Sponge).OnTick(sponge,ERarity::Common,fixture.flower,.6f);
    CHECK_NEAR(fixture.flower->Health(),100,.001);
    CHECK(cotton->Health()<=.001f);
    CHECK(sponge->debts.size()==1);
    if(!sponge->debts.empty()) CHECK_NEAR(sponge->debts[0].amount,8,.001);
    fixture.Behavior(EPetalType::Sponge).OnTick(sponge,ERarity::Common,fixture.flower,2.4f);
    CHECK_NEAR(fixture.flower->Health(),92,.001);
    CHECK(sponge->debts.empty());
    fixture.Behavior(EPetalType::Sponge).OnTick(sponge,ERarity::Common,fixture.flower,3.f);
    CHECK_NEAR(fixture.flower->Health(),92,.001);
}
TEST(ExpansionCardAndDominoKeepTheirRollsAcrossRuntimeRestore)
{
    ExpansionFixture fixture;
    for(EPetalType type:{EPetalType::Card,EPetalType::Domino})
    {
        auto* original=fixture.Equip(type);
        auto value=MakeJsonObject(); CSnapshotWriter writer(value.get()); original->CaptureExpansionRuntime(writer);
        auto restored=FindPetalPrototype(type)->m_factory(fixture.flower,0,ERarity::Common);
        auto* copy=dynamic_cast<CExpansionPetal*>(restored.get()); std::string error;
        CHECK(copy->RestoreExpansionRuntime(CSnapshotReader(value.get()),error));
        CHECK(copy->roll_a==original->roll_a && copy->roll_b==original->roll_b);
        CHECK(copy->random_state==original->random_state);
        CHECK(copy->runtime_damage_multiplier==original->runtime_damage_multiplier);
        CHECK(copy->runtime_health_multiplier==original->runtime_health_multiplier);
    }
}
TEST(ExpansionDebtSnapshotKeepsWorldIdentityAndNonlethalFlag)
{
    ExpansionFixture fixture;
    auto* p=fixture.Equip(EPetalType::Sponge);
    p->debts.push_back({123,18,EDamageType::Lighting,fixture.flower->GetHandle(),true});
    p->healing_stacks={1,3,10};
    auto value=MakeJsonObject(); CSnapshotWriter writer(value.get()); p->CaptureExpansionRuntime(writer);
    auto restored=FindPetalPrototype(EPetalType::Sponge)->m_factory(fixture.flower,0,ERarity::Common);
    auto* copy=dynamic_cast<CExpansionPetal*>(restored.get()); std::string error;
    CHECK(copy->RestoreExpansionRuntime(CSnapshotReader(value.get()),error));
    CHECK(copy->debts.size()==1);
    CHECK(copy->debts[0].attacker==fixture.flower->GetHandle());
    CHECK(copy->debts[0].type==EDamageType::Lighting && copy->debts[0].nonlethal);
    CHECK(copy->healing_stacks==p->healing_stacks);
    CHECK(copy->slot_epoch==p->slot_epoch);
    float incoming=7.f;
    fixture.Behavior(EPetalType::Sponge).OnFlowerTakeDamage(p,ERarity::Common,fixture.flower,incoming,EDamageType::SharedLighting,nullptr);
    CHECK(incoming==0.f);
    CHECK(p->debts.back().type==EDamageType::SharedLighting);
}
TEST(ExpansionAnkhUnequipReturnsOnceAndOwnerRemovalDoesNotReturn)
{
    ExpansionFixture fixture;
    auto* ankh=fixture.Equip(EPetalType::Ankh);
    ankh->phase=1; ankh->placed_pos=fixture.flower->Pos();
    const auto destination=ankh->placed_pos;
    fixture.flower->Pos().x+=100;
    fixture.flower->UnequipPetal(0);
    CHECK(ankh->completed);
    CHECK_NEAR(fixture.flower->Pos().x,destination.x,.001);
    fixture.flower->Pos().x+=25;
    ankh->NotifyCleared();
    CHECK_NEAR(fixture.flower->Pos().x,destination.x+25,.001);
    ankh=fixture.Equip(EPetalType::Ankh);
    ankh->phase=1; ankh->placed_pos=destination;
    ankh->MarkForDestroy(EEntityRemovalReason::OwnerRemoved); ankh->NotifyCleared();
    CHECK_NEAR(fixture.flower->Pos().x,destination.x+25,.001);
}
TEST(ExpansionDetachedPetalsAreRevokedBySlotReplacement)
{
    ExpansionFixture fixture;
    auto* peas=fixture.Equip(EPetalType::Peas);
    auto& slot=fixture.flower->GetSlots()[0];
    const auto old_epoch=slot.GetLifecycleEpoch();
    slot.m_p_petals[0]=nullptr;
    peas->SkipWorldTick()=false;
    fixture.flower->UnequipPetal(0);
    CHECK(slot.GetLifecycleEpoch()!=old_epoch);
    peas->OnTickActions(.05f);
    CHECK(peas->IsMarkedForDes());
}
TEST(ExpansionCoralSplitsOnlyOncePerGenerationAndKeepsSlotLease)
{
    ExpansionFixture fixture;
    auto* coral=fixture.Equip(EPetalType::Coral);
    coral->OnTakeDamage(10,nullptr,EDamageType::Normal);
    coral->OnTakeDamage(10,nullptr,EDamageType::Normal);
    std::vector<CExpansionPetal*> children;
    fixture.world.ForEachEntity([&](CEntity* entity){
        if(auto* p=dynamic_cast<CExpansionPetal*>(entity); p && p->generation==1) children.push_back(p);
    });
    CHECK(children.size()==2);
    for(auto* child:children)
    {
        CHECK_NEAR(child->runtime_damage_multiplier,.5,.00001);
        CHECK(child->slot_epoch==coral->slot_epoch);
        child->OnTakeDamage(10,nullptr,EDamageType::Normal);
    }
    int grandchildren=0;
    fixture.world.ForEachEntity([&](CEntity* entity){
        if(auto* p=dynamic_cast<CExpansionPetal*>(entity); p && p->generation==2)
        { ++grandchildren; CHECK_NEAR(p->runtime_damage_multiplier,.25,.00001); }
    });
    CHECK(grandchildren==4);
}
TEST(ExpansionElectricWebStartsTenSecondFieldAtLanding)
{
    ExpansionFixture fixture;
    auto* web=fixture.Equip(EPetalType::ElectricWeb);
    CHECK(web->CanCollide());
    web->BeginThrow({1.f,0.f},100.f,.5f,false,true);
    web->OnThrowStopped();
    CHECK(!web->IsDead() && !web->CanCollide() && !web->CollidesWithWalls());
    CHECK_NEAR(web->m_timer,10,.00001);
    web->OnTakeDamage(100000,nullptr,EDamageType::Lighting);
    CHECK(!web->IsDead()); CHECK_NEAR(web->m_timer,10,.00001);
}
TEST(ExpansionRootHasTenTimedArmorStacksAndNoPermanentBaseMutation)
{
    ExpansionFixture fixture;
    auto* root=fixture.Equip(EPetalType::Root);
    const float armor=fixture.flower->GetBaseStats()->armor;
    fixture.Behavior(EPetalType::Root).OnTick(root,ERarity::Common,fixture.flower,20.f);
    CHECK(root->charges==10);
    const auto stats=fixture.Behavior(EPetalType::Root).GetStatsForSlot(ERarity::Common,&fixture.flower->GetSlots()[0],fixture.flower);
    CHECK_NEAR(stats.armor,25,.001);
    CHECK(fixture.flower->GetBaseStats()->armor==armor);
}
TEST(ExpansionBeanSamplesFriendlyPlayersWithinEightTilesOnlyAtSpawn)
{
    ExpansionFixture fixture;
    auto player=std::make_unique<CPlayerFlower>(&fixture.world,fixture.flower->Pos()+florrbt::Vector2f{4095.f,0.f},20.f,
        EMobType::PlayerFlower,ERarity::Common,SFlowerStats{});
    player->SetTeam(fixture.flower->Team());
    auto* friend_flower=fixture.world.InsertEntity(std::move(player));
    auto* first=fixture.Equip(EPetalType::Bean);
    CHECK_NEAR(first->runtime_damage_multiplier,1,.00001);
    friend_flower->Pos().x+=2;
    auto* second=fixture.Equip(EPetalType::Bean,1);
    CHECK_NEAR(second->runtime_damage_multiplier,1.5,.00001);
    CHECK_NEAR(first->runtime_damage_multiplier,1,.00001);
    friend_flower->Pos()=fixture.flower->Pos();
    CHECK_NEAR(second->runtime_damage_multiplier,1.5,.00001);
}
TEST(ExpansionRubberAmplifiesOnlyContactVelocityChange)
{
    ExpansionFixture fixture;
    fixture.Equip(EPetalType::Rubber);
    fixture.flower->m_vel={10.f,20.f};
    AmplifyExpansionFlowerKnockback(*fixture.flower,{10.f,20.f});
    CHECK_NEAR(fixture.flower->m_vel.x,10,.00001);
    fixture.flower->m_vel={20.f,40.f};
    AmplifyExpansionFlowerKnockback(*fixture.flower,{10.f,20.f});
    CHECK_NEAR(fixture.flower->m_vel.x,23,.00001);
    CHECK_NEAR(fixture.flower->m_vel.y,46,.00001);
    fixture.flower->UnequipPetal(0);
    fixture.flower->m_vel={20.f,40.f};
    AmplifyExpansionFlowerKnockback(*fixture.flower,{10.f,20.f});
    CHECK_NEAR(fixture.flower->m_vel.x,20,.00001);
}
TEST(ExpansionRubberWorldBodyContactsAmplifyOnceAfterAllPressurePasses)
{
    struct RestorePasses
    {
        int previous=game_config::mob_contact_velocity_passes;
        ~RestorePasses() { game_config::mob_contact_velocity_passes=previous; }
    } restore;
    struct ContactFlower final : CNormalFlower
    {
        using CNormalFlower::CNormalFlower;
        florrbt::Vector2f before{},after{};
        bool observed_motion=false,observed_actions=false;
        bool CollidesWithWalls() const override { return false; }
        void OnTickMotion(float dt) override
        {
            CNormalFlower::OnTickMotion(dt);
            before=m_vel; observed_motion=true;
        }
        void OnTickActions(float dt) override
        {
            after=m_vel; observed_actions=true;
            CNormalFlower::OnTickActions(dt);
        }
    };
    struct ContactBody final : CMob<SMobStats>
    {
        using CMob<SMobStats>::CMob;
        bool CollidesWithWalls() const override { return false; }
    };
    struct Observation
    {
        florrbt::Vector2f before,after,pusher_velocity,blocker_velocity;
    };
    const auto collide=[](ERarity rubber_rarity,bool unequip) -> Observation {
        CGameWorld world(ExpansionFixture::Map(),914);
        world.SetController(nullptr); world.ClearEntitiesForRestore();
        SFlowerStats flower_stats;
        flower_stats.max_health=10000.f; flower_stats.damage=0.f;
        flower_stats.radius=20.f; flower_stats.mass=1.f;
        flower_stats.acceleration=0.f; flower_stats.max_velocity=1000.f;
        const florrbt::Vector2f center{1000.f,1000.f};
        auto owned=std::make_unique<ContactFlower>(&world,center,20.f,EMobType::NormalFlower,ERarity::Common,flower_stats);
        auto* flower=owned.get();
        flower->SetTeam(1); flower->TickMode()=EEntityTickMode::Always;
        flower->m_vel={10.f,7.f};
        world.InsertEntity(std::move(owned));
        SMobStats body_stats=flower_stats;
        const auto body=[&](float x,float speed) {
            auto owned_body=std::make_unique<ContactBody>(&world,center+florrbt::Vector2f{x,0.f},20.f,
                EMobType::Bee,ERarity::Common,body_stats);
            owned_body->SetTeam(2); owned_body->TickMode()=EEntityTickMode::Always;
            owned_body->m_vel={speed,7.f};
            return static_cast<ContactBody*>(world.InsertEntity(std::move(owned_body)));
        };
        auto* pusher=body(-25.f,100.f);
        auto* blocker=body(25.f,0.f);
        if(rubber_rarity!=ERarity::Null)
        {
            flower->LoadPetalSlot(0,FindPetalPrototype(EPetalType::Rubber),rubber_rarity);
            auto& slot=flower->GetSlots()[0]; slot.SpawnCopy(0,flower);
            auto* petal=slot.m_p_petals[0]; CHECK(petal!=nullptr);
            if(petal)
            {
                // 本帧只验证身体接触，花瓣自身置于远处，保留正常装备和生命状态。
                petal->Pos()=petal->PrevPos()=center+florrbt::Vector2f{0.f,1000.f};
                petal->m_vel={};
            }
            if(unequip) flower->UnequipPetal(0);
        }
        world.Tick(.05f);
        CHECK(flower->observed_motion && flower->observed_actions);
        CHECK(world.GetLastActiveEntityCount()>=3);
        CHECK(!flower->ArePetalsSuppressed());
        CHECK_NEAR(flower->Health(),10000.f,.001);
        CHECK_NEAR(flower->m_vel.x,flower->after.x,.001);
        CHECK_NEAR(flower->m_vel.y,flower->after.y,.001);
        return {flower->before,flower->after,pusher->m_vel,blocker->m_vel};
    };
    for(int passes:{1,3,8})
    {
        game_config::mob_contact_velocity_passes=passes;
        const auto plain=collide(ERarity::Null,false);
        CHECK(Length(plain.after-plain.before)>1.f);
        for(ERarity rarity:{ERarity::Common,ERarity::Rare})
        {
            const auto rubber=collide(rarity,false);
            const float multiplier=rarity==ERarity::Common ? 1.3f : 1.9f;
            const auto expected=plain.before+(plain.after-plain.before)*multiplier;
            CHECK_NEAR(rubber.before.x,plain.before.x,.001);
            CHECK_NEAR(rubber.before.y,plain.before.y,.001);
            CHECK_NEAR(rubber.after.x,expected.x,.001);
            CHECK_NEAR(rubber.after.y,expected.y,.001);
            // 放大不能反馈进压力迭代，旁边两个生物的解算结果必须保持一致。
            CHECK_NEAR(rubber.pusher_velocity.x,plain.pusher_velocity.x,.001);
            CHECK_NEAR(rubber.blocker_velocity.x,plain.blocker_velocity.x,.001);
        }
        const auto removed=collide(ERarity::Common,true);
        CHECK_NEAR(removed.after.x,plain.after.x,.001);
        CHECK_NEAR(removed.after.y,plain.after.y,.001);
    }
}
TEST(ExpansionSpongePreservesDebtFractionWhenMaximumHealthChanges)
{
    ExpansionFixture fixture;
    auto* sponge=fixture.Equip(EPetalType::Sponge);
    fixture.flower->CommitActionView();
    const float old_max=fixture.flower->GetFinalStats()->max_health;
    CHECK_NEAR(old_max,5000.f,.001);
    fixture.flower->Health()=500.f;
    fixture.flower->TakeDamage(100.f,nullptr,EDamageType::Normal);
    CHECK_NEAR(fixture.flower->Health(),500.f,.001);
    CHECK(sponge->debts.size()==1);
    if(sponge->debts.empty()) return;
    CHECK_NEAR(sponge->debts[0].amount,100.f,.001);
    CHECK_NEAR(sponge->debts[0].max_health_reference,old_max,.001);
    fixture.flower->m_base_stats.max_health*=2.f;
    fixture.flower->MarkFinalStatsDirty();
    fixture.flower->CommitActionView();
    CHECK_NEAR(fixture.flower->GetFinalStats()->max_health,old_max*2.f,.001);
    CHECK_NEAR(fixture.flower->Health(),1000.f,.001);
    fixture.Behavior(EPetalType::Sponge).OnTick(sponge,ERarity::Common,fixture.flower,3.f);
    CHECK_NEAR(fixture.flower->Health(),800,.001);
    CHECK(sponge->debts.empty());
}
TEST(ExpansionSpongePublishesHealthPenaltyBeforeItsFirstDamageEvent)
{
    ExpansionFixture fixture;
    fixture.flower->CommitActionView();
    const float old_max=fixture.flower->GetFinalStats()->max_health;
    fixture.flower->Health()=1000.f;
    // 不补调 CommitActionView：直接检查实际加载入口是否发布了 Sponge 的加成。
    auto* sponge=fixture.Equip(EPetalType::Sponge);
    CHECK_NEAR(fixture.flower->GetFinalStats()->max_health,old_max*.5f,.001);
    CHECK_NEAR(fixture.flower->Health(),500.f,.001);
    fixture.flower->TakeDamage(30.f,nullptr,EDamageType::Normal);
    CHECK_NEAR(fixture.flower->Health(),500.f,.001);
    CHECK(sponge->debts.size()==1);
    if(sponge->debts.empty()) return;
    CHECK_NEAR(sponge->debts[0].max_health_reference,old_max*.5f,.001);
    fixture.Behavior(EPetalType::Sponge).OnTick(sponge,ERarity::Common,fixture.flower,3.f);
    CHECK_NEAR(fixture.flower->Health(),470.f,.001);
    CHECK(sponge->debts.empty());
}
TEST(ExpansionSpongeLightningReplayConsumesRubberThenShield)
{
    ExpansionFixture fixture;
    auto* sponge=fixture.Equip(EPetalType::Sponge);
    auto* rubber=fixture.Equip(EPetalType::Rubber,1);
    fixture.flower->CommitActionView();
    fixture.flower->Health()=100.f;
    fixture.flower->GrantShield(5.f);
    fixture.flower->TakeDamage(40.f,nullptr,EDamageType::Lighting);
    CHECK_NEAR(fixture.flower->Health(),100.f,.001);
    CHECK_NEAR(rubber->Health(),30.f,.001);
    CHECK_NEAR(fixture.flower->GetShield(),5.f,.001);
    CHECK(sponge->debts.size()==1);
    fixture.Behavior(EPetalType::Sponge).OnTick(sponge,ERarity::Common,fixture.flower,3.f);
    CHECK_NEAR(rubber->Health(),0.f,.001);
    CHECK_NEAR(fixture.flower->GetShield(),0.f,.001);
    CHECK_NEAR(fixture.flower->Health(),95.f,.001);
    CHECK(sponge->debts.empty());
}
TEST(ExpansionSpongeOwnerRemovedHandsOffDebtExactlyOnceAndKeepsAbsorbers)
{
    ExpansionFixture fixture;
    auto* old_sponge=fixture.Equip(EPetalType::Sponge);
    fixture.flower->Health()=100.f;
    fixture.flower->TakeDamage(40.f,nullptr,EDamageType::Lighting);
    fixture.flower->DestroyPetalEntities();
    auto* state=fixture.flower->FindFirstState<CSpongeDebtState>();
    CHECK(state!=nullptr); if(!state) return;
    CHECK(old_sponge->debts.empty());
    CHECK(state->Debts().size()==1);
    if(state->Debts().empty()) return;
    CHECK_NEAR(state->Debts()[0].amount,40.f,.001);
    CHECK_NEAR(state->Debts()[0].seconds,3.f,.001);
    CHECK(state->Debts()[0].type==EDamageType::Lighting);
    old_sponge->NotifyCleared();
    CHECK(fixture.flower->FindStates<CSpongeDebtState>().size()==1);
    auto* new_sponge=fixture.Equip(EPetalType::Sponge);
    auto* rubber=fixture.Equip(EPetalType::Rubber,1);
    fixture.flower->CommitActionView();
    CHECK_NEAR(fixture.flower->Health(),100.f,.001);
    fixture.flower->GrantShield(5.f);
    fixture.flower->BeginStateTick(); fixture.flower->TickStates(3.f);
    CHECK_NEAR(fixture.flower->Health(),95.f,.001);
    CHECK_NEAR(rubber->Health(),0.f,.001);
    CHECK_NEAR(fixture.flower->GetShield(),0.f,.001);
    CHECK(new_sponge->debts.empty());
    CHECK(state->Debts().empty());
    fixture.flower->BeginStateTick();
    CHECK(fixture.flower->FindFirstState<CSpongeDebtState>()==nullptr);
}
TEST(ExpansionSpongeShortcutSuppressionCannotEraseOutstandingDebt)
{
    ExpansionFixture fixture;
    auto* sponge=fixture.Equip(EPetalType::Sponge);
    fixture.flower->Health()=100.f;
    fixture.flower->TakeDamage(10.f,nullptr,EDamageType::Normal);
    fixture.flower->SetShortcutContact(true);
    CHECK(fixture.flower->ArePetalsSuppressed());
    CHECK(sponge->IsMarkedForDes() && sponge->debts.empty());
    auto* state=fixture.flower->FindFirstState<CSpongeDebtState>();
    CHECK(state!=nullptr); if(!state) return;
    CHECK(state->Debts().size()==1);
    CHECK_NEAR(fixture.flower->GetFinalStats()->max_health,10000.f,.001);
    CHECK_NEAR(fixture.flower->Health(),200.f,.001);
    fixture.flower->BeginStateTick(); fixture.flower->TickStates(3.f);
    CHECK_NEAR(fixture.flower->Health(),180.f,.001);
    CHECK(state->Debts().empty());
}
TEST(ExpansionSpongeDoesNotCreateDebtStateForDeadOrRemovedOwner)
{
    for(bool dead:{false,true})
    {
        ExpansionFixture fixture;
        auto* sponge=fixture.Equip(EPetalType::Sponge);
        fixture.flower->TakeDamage(10.f,nullptr,EDamageType::Normal);
        if(dead) fixture.flower->Health()=0.f;
        else fixture.flower->MarkForDestroy(EEntityRemovalReason::OwnerRemoved);
        fixture.flower->DestroyPetalEntities();
        CHECK(fixture.flower->FindFirstState<CSpongeDebtState>()==nullptr);
        CHECK(sponge->debts.empty());
    }
}
TEST(ExpansionSpongeDebtStateSnapshotRemapsWorldIdentityAndKeepsNonlethalDamage)
{
    ExpansionFixture source,destination;
    CSpongeDebtState original(source.flower,ERarity::Rare,
        {{100.f,3.f,EDamageType::SharedLighting,source.flower->GetHandle(),true,5000.f}});
    auto data=MakeJsonObject(); CSnapshotWriter writer(data.get()); original.CaptureSnapshot(writer);
    CSpongeDebtState restored(destination.flower,ERarity::Rare);
    std::string error;
    CHECK(restored.RestoreSnapshot(CSnapshotReader(data.get()),error));
    CHECK(restored.Debts().size()==1); if(restored.Debts().empty()) return;
    CHECK(restored.Debts()[0].attacker==source.flower->GetHandle());
    CHECK(restored.Debts()[0].nonlethal);
    CHECK_NEAR(restored.Debts()[0].max_health_reference,5000.f,.001);
    CHECK(restored.Debts()[0].type==EDamageType::SharedLighting);
    const std::vector<std::pair<SEntityHandle,SEntityHandle>> mapping{
        {source.flower->GetHandle(),destination.flower->GetHandle()}};
    restored.RemapTransferredReferences(mapping);
    CHECK(restored.Debts()[0].attacker==destination.flower->GetHandle());
    destination.flower->CommitActionView(); destination.flower->Health()=5.f;
    restored.Tick(3.f);
    CHECK_NEAR(destination.flower->Health(),1.f,.001);
    CHECK(restored.Debts().empty()); CHECK_NEAR(restored.m_timer,0.f,.001);
}
