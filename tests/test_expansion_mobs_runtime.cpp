#include "test_framework.h"
#include "Server/Game/entities/expansion_mobs.h"
#include "Server/Game/entities/ghost_flower.h"
#include "Server/Game/controllers/ghost_controller.h"
#include "Server/Game/controllers/expansion_rules.h"
#include "Server/Game/controllers/player_controller.h"
#include "Server/Game/controllers/melee_controller.h"
#include "Server/Game/entities/petals/petal.h"
#include "Server/Game/entities/petals/expansion_petals.h"
#include "Server/Game/entities/petals/petals_behavior.h"
#include "Server/Game/gameworld.h"
#include "Server/Game/states/states.h"
#include "Server/HotReload/snapshot_archive.h"
#include "Shared/wasp_missile_geometry.h"
#include "Server/Game/controllers/ranged_motion.h"
#include "Server/Game/systems/snapshot_service.h"
#include "Server/Game/systems/mob_info.h"
#include "Server/DevTools/dev_entity_snapshot.h"
#include <numbers>

namespace
{
void RegisterExpansionFixtures()
{
    std::string error;
    CHECK(RegisterPetals(error)); CHECK(RegisterMobs(error));
}

CMobBase* ExpansionSpawn(CGameWorld& world, EMobType type, ERarity rarity = ERarity::Common)
{
    auto mob = CreateMob(type, &world, {1000.f, 1000.f}, rarity, false, false);
    CHECK(mob != nullptr); return static_cast<CMobBase*>(world.InsertEntity(std::move(mob)));
}

class CTestMeleeController final : public CMeleeController
{
  public:
    using CMeleeController::ResolveTarget;
    using CMeleeController::SetTarget;
};
}

TEST(NativeRangedAttackInputFiresWithoutAnAITarget)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 724);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    for (const auto type : {EMobType::Hornet, EMobType::Wasp, EMobType::MechaWasp,
                           EMobType::HelWasp, EMobType::Scorpion, EMobType::Mantis, EMobType::Shell})
    {
        auto* mob = ExpansionSpawn(world, type);
        auto control = std::make_unique<CPlayerController>(); auto* input = control.get();
        mob->SetController(std::move(control));
        ClientOperate aim; aim.type = ClientOperate::Type::Input; aim.move_x = 127; aim.move_y = 0;
        input->PushOperate(aim);
        ClientOperate press; press.type = ClientOperate::Type::Chores; press.is_attacking = true;
        input->PushOperate(press);
        mob->Tick(.05f);
        auto* skills = dynamic_cast<ISkillCasterMob*>(mob); CHECK(skills && skills->IsSkillBusy());
        if (auto* expansion = dynamic_cast<CExpansionMob*>(mob)) CHECK(!expansion->CombatTarget());
        for (int tick = 0; tick < 12; ++tick) mob->Tick(.05f);
        int launched = 0;
        world.ForEachEntity([&](CEntity* entity) {
            auto* missile = dynamic_cast<CMissile*>(entity);
            if (!missile || missile->GetOwner() != mob || missile->IsAttachedToOwner()) return;
            ++launched;
            CHECK(missile->m_vel.y > 0.f);
            CHECK(std::abs(missile->m_vel.x) < Length(missile->m_vel) * .06f);
        });
        CHECK(launched > 0);
    }
}

TEST(NativeMechaCrabAttackRequestsControlLaserAndReleaseStopsDamage)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 725);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* crab = dynamic_cast<CExpansionMob*>(ExpansionSpawn(world, EMobType::MechaCrab));
    CHECK(crab); if (!crab) return;
    auto target_owned = CreateMob(EMobType::Beetle, &world, {1000.f, 1080.f}, ERarity::Common, false, false);
    auto* target = static_cast<CMobBase*>(world.InsertEntity(std::move(target_owned)));
    crab->SetTeam(1); target->SetTeam(2); target->SetController(nullptr);
    crab->SetCombatTarget(target);
    const float health = target->Health(); crab->OnTickActions(.05f);
    CHECK_NEAR(target->Health(), health, .0001);
    CHECK(crab->TryAttack(target)); crab->OnTickActions(.05f);
    CHECK(target->Health() < health);
    auto control = std::make_unique<CPlayerController>(); auto* input = control.get(); crab->SetController(std::move(control));
    crab->SetCombatTarget(nullptr);
    ClientOperate aim; aim.type = ClientOperate::Type::Input; aim.move_x = 127; aim.move_y = 0;
    ClientOperate press; press.type = ClientOperate::Type::Chores; press.is_attacking = true;
    input->PushOperate(aim); input->PushOperate(press);
    crab->Tick(.05f); const float before = target->Health(); crab->Tick(.05f);
    CHECK(target->Health() < before);
    CHECK_NEAR(crab->Presentation().aim_angle, std::numbers::pi_v<float> / 2.f, .001);
    press.is_attacking = false; input->PushOperate(press); const float released = target->Health();
    crab->Tick(.05f); crab->Tick(.05f); CHECK_NEAR(target->Health(), released, .0001);
    CHECK(crab->Presentation().action != EEntityAnimation::Attack);
    CHECK(crab->TryAttackInDirection({0, 1})); crab->OnWorldTransferCommitted();
    crab->OnTickActions(.05f); CHECK_NEAR(target->Health(), released, .0001);
    CHECK(crab->TryAttackInDirection({0, 1}));
    CJsonOwner saved = MakeJsonObject(); CSnapshotWriter writer(saved.get()); crab->CaptureRuntimeSnapshot(writer);
    auto* restored = dynamic_cast<CExpansionMob*>(ExpansionSpawn(world, EMobType::MechaCrab));
    std::string error; CHECK(restored->RestoreRuntimeSnapshot(CSnapshotReader(saved.get()), 1, error));
    restored->SetCombatTarget(target); restored->OnTickActions(.05f); CHECK_NEAR(target->Health(), released, .0001);
}

TEST(NativeMobInfoUsesPrototypeStatsWithoutCreatingEntities)
{
    RegisterExpansionFixtures();
    CHECK(!BuildMobInfo(EMobType::None, ERarity::Common));
    CHECK(!BuildMobInfo(EMobType::Beetle, static_cast<ERarity>(255)));
    for (const auto rarity : {ERarity::Common, ERarity::Super, ERarity::Primordial, ERarity::Expensive})
        for (const auto type : {EMobType::Beetle, EMobType::Cactus, EMobType::Bush, EMobType::Sponge, EMobType::Leech, EMobType::Hornet})
        {
            const auto info = BuildMobInfo(type, rarity); CHECK(info); if (!info) continue;
            const auto expected = FindMobPrototype(type)->BuildStats(rarity);
            CHECK(info->stats.max_health == expected.max_health && info->stats.mass == expected.mass);
            CHECK(info->stats.radius == expected.radius && info->stats.damage == expected.damage);
            if (type == EMobType::Cactus) CHECK_NEAR(info->maximum_health_scale, 1.5, .0001);
            if (type == EMobType::Bush) CHECK_NEAR(info->maximum_health_scale, 2, .0001);
            if (type == EMobType::Sponge) { CHECK_NEAR(info->minimum_radius_scale, .7, .0001); CHECK(info->maximum_health_scale == 1.f); }
            if (type == EMobType::Leech) CHECK(info->segment_count == 9);
        }
}

TEST(NativeLightningMobsShareAttackWithPlayerAndKeepCooldownAcrossControl)
{
    RegisterExpansionFixtures();
    for (const auto type : {EMobType::Jellyfish, EMobType::Firefly, EMobType::MagicFirefly})
    {
        CGameWorld world("data/maps/test.tmj", 726); world.SetController(nullptr); world.ClearEntitiesForRestore();
        auto* mob = ExpansionSpawn(world, type, ERarity::Eternal); mob->SetTeam(1);
        auto target_owned = CreateMob(EMobType::Beetle, &world, {1050.f, 1000.f}, ERarity::Eternal, false, false);
        auto* target = static_cast<CMobBase*>(world.InsertEntity(std::move(target_owned)));
        target->SetTeam(2); target->SetController(nullptr);
        auto control = std::make_unique<CPlayerController>(); auto* input = control.get(); mob->SetController(std::move(control));
        const float health = target->Health(); mob->Tick(.05f); CHECK_NEAR(target->Health(), health, .0001);
        ClientOperate press; press.type = ClientOperate::Type::Chores; press.is_attacking = true; input->PushOperate(press);
        mob->Tick(.05f); CHECK(target->Health() < health);
        auto* attackable = dynamic_cast<IAttackableMob*>(mob); CHECK(attackable && !attackable->TryAttack(nullptr));
        mob->SetController(std::make_unique<CPlayerController>()); CHECK(!attackable->TryAttack(nullptr));
        CJsonOwner data = MakeJsonObject(); CSnapshotWriter writer(data.get()); mob->CaptureRuntimeSnapshot(writer);
        auto* restored = ExpansionSpawn(world, type, ERarity::Eternal); std::string error;
        CHECK(restored->RestoreRuntimeSnapshot(CSnapshotReader(data.get()), 1, error));
        CHECK(!dynamic_cast<IAttackableMob*>(restored)->TryAttack(nullptr));
    }
}

TEST(NativeSummonIdentitiesEmergenceAndBoundedSizes)
{
    RegisterExpansionFixtures();CGameWorld world("data/maps/test.tmj",707);
    world.SetController(nullptr);world.ClearEntitiesForRestore();
    auto* owner=ExpansionSpawn(world,EMobType::Beetle);
    auto mummy=CreateDyingBandageBeetle(world,owner->Pos(),ERarity::Common,owner->GetHandle(),true);
    CHECK(mummy&&mummy->GetMobType()==EMobType::SummonedMummy);
    if(!mummy)return;
    CHECK(mummy->HasState<CSummonEmergenceState>());
    CHECK_NEAR(mummy->GetBaseStats()->radius,FindMobPrototype(EMobType::SummonedBeetle)->BuildStats(ERarity::Common).radius,.001);
    for(const auto rarity:{ERarity::Common,ERarity::Ultra,ERarity::Primordial}){
        const auto summon=FindMobPrototype(EMobType::SummonedSandstorm)->BuildStats(rarity);
        const float bounded_beetle=game_config::mob_beetle_radius*(1.f+game_config::mob_summoned_rarity_linear_scale*GetRarityValueLevel(rarity)*game_config::mob_summoned_radius_bonus_multiplier);
        CHECK_NEAR(summon.radius,bounded_beetle*2.f,.001);
        const auto soldier=FindMobPrototype(EMobType::SoldierAnt)->BuildStats(rarity);
        const auto roach=FindMobPrototype(EMobType::Roach)->BuildStats(rarity);
        CHECK_NEAR(roach.max_velocity,soldier.max_velocity*2.5f,.001);
        CHECK_NEAR(roach.acceleration,soldier.acceleration*.75f,.001);
    }
    const auto center=world.NearestUnblockedPosition({500,500},5.f).value_or(florrbt::Vector2f{500,500});
    for(int i=0;i<20;++i)if(const auto point=FindEmergencePosition(world,center,5.f,128.f)){
        CHECK(DistanceSq(*point,center)<=128.f*128.f+.01f);CHECK(!world.CircleBlockedByWall(*point,5.f));}
}

TEST(PharaohBandageBeetleStaysUndergroundForOneFullSecond)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 731);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    world.RemoveWallsInRect({-1.e8f, -1.e8f}, {1.e8f, 1.e8f});
    auto* pharaoh = dynamic_cast<CExpansionMob*>(ExpansionSpawn(world, EMobType::PharaohBeetle)); CHECK(pharaoh); if (!pharaoh) return;
    auto* target = ExpansionSpawn(world, EMobType::Beetle); target->SetTeam(1); pharaoh->SetTeam(2);
    pharaoh->SetCombatTarget(target); pharaoh->OnTickActions(0.f);
    CMobBase* child = nullptr;
    world.ForEachEntity([&](CEntity* entity) { if (auto* mob = dynamic_cast<CMobBase*>(entity); mob && mob->GetMobType() == EMobType::BandageBeetle) child = mob; });
    CHECK(child); if (!child) return;
    const auto start = child->Pos();
    auto* digging = child->FindFirstState<CSummonEmergenceState>(); CHECK(digging);
    if (digging) CHECK_NEAR(digging->m_timer, 1.f, .0001);
    for (int frame = 0; frame < 19; ++frame)
    {
        child->Tick(.05f);
        CHECK(child->HasState<CSummonEmergenceState>());
        CHECK(child->Presentation().action == EEntityAnimation::Burrow);
        CHECK_NEAR(DistanceSq(child->Pos(), start), 0.f, .0001);
    }
    child->Tick(.05f); CHECK(child->Presentation().action == EEntityAnimation::Emerge);
    child->Tick(.05f); CHECK(!child->HasState<CSummonEmergenceState>());
    CHECK(!child->IsDead() && !child->IsMarkedForDes());
}

TEST(MechaWaspMissilesDoubleFlightLifetimeForMountedAndRadialShots)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 732);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    for (const auto type : {EMobType::Wasp, EMobType::MechaWasp, EMobType::HelWasp})
    {
        auto* owner = dynamic_cast<CExpansionMob*>(ExpansionSpawn(world, type)); CHECK(owner); if (!owner) continue;
        owner->OnTickActions(0.f); CHECK(owner->TryAttackInDirection({1.f, 0.f}));
        owner->OnTickActions(game_config::mob_hornet_attack_windup + .2f);
        int count = 0;
        world.ForEachEntity([&](CEntity* entity) {
            auto* shot = dynamic_cast<CExpansionMissile*>(entity);
            if (!shot || shot->GetOwner() != owner || shot->IsAttachedToOwner()) return;
            ++count; CHECK_NEAR(shot->m_lifetime, game_config::default_missile_lifetime * (type == EMobType::MechaWasp ? 2.f : 1.f), .0001);
        });
        CHECK(count > 0);
    }
    auto* owner = dynamic_cast<CExpansionMob*>(ExpansionSpawn(world, EMobType::MechaWasp, ERarity::Super)); CHECK(owner); if (!owner) return;
    auto* target = ExpansionSpawn(world, EMobType::Beetle); target->SetTeam(1); owner->SetTeam(2);
    auto saved = MakeJsonObject(); CSnapshotWriter writer(saved.get()); owner->CaptureRuntimeSnapshot(writer);
    writer.Field("special_cooldown", 0.f); std::string error;
    CHECK(owner->RestoreRuntimeSnapshot(CSnapshotReader(saved.get()), 1, error));
    CHECK(owner->TryCastSkill(1, target));
    for (int frame = 0; frame < 50; ++frame) owner->OnTickActions(.1f);
    int radial = 0;
    world.ForEachEntity([&](CEntity* entity) {
        auto* shot = dynamic_cast<CExpansionMissile*>(entity);
        if (!shot || shot->GetOwner() != owner || shot->IsAttachedToOwner()) return;
        ++radial; CHECK_NEAR(shot->m_lifetime, game_config::default_missile_lifetime * 2.f, .0001);
    });
    CHECK(radial == 36);
}

TEST(NativeStarfishRecoveryContinuesWithoutTargetUntilFull)
{
    RegisterExpansionFixtures();CGameWorld world("data/maps/test.tmj",708);
    world.SetController(nullptr);world.ClearEntitiesForRestore();
    auto* starfish=dynamic_cast<CExpansionMob*>(ExpansionSpawn(world,EMobType::Starfish));
    CHECK(starfish);if(!starfish)return;
    const float maximum=starfish->GetFinalStats()->max_health;starfish->Health()=maximum*.4f;
    starfish->SetCombatTarget(nullptr);starfish->OnTickActions(1.f);
    CHECK(starfish->IsRecoveringHealth()&&starfish->Health()>maximum*.4f);
    for(int i=0;i<10;++i)starfish->OnTickActions(1.f);
    CHECK_NEAR(starfish->Health(),maximum,.001);CHECK(!starfish->IsRecoveringHealth());
}

TEST(NativeRangedFireTurnsReleasesAndAppliesOnlySpecifiedRecoil)
{
    RegisterExpansionFixtures();CGameWorld world("data/maps/test.tmj",717);
    world.SetController(nullptr);world.ClearEntitiesForRestore();
    for(const auto type:{EMobType::Wasp,EMobType::MechaWasp,EMobType::HelWasp,EMobType::Scorpion,EMobType::Mantis}){
        auto* mob=dynamic_cast<CExpansionMob*>(ExpansionSpawn(world,type));CHECK(mob);if(!mob)continue;
        mob->FacingAngle()=.6f;mob->OnTickActions(0.f);mob->m_vel={};
        CHECK(mob->TryCastMissileInDirection({1,0}));
        mob->OnTickActions((type==EMobType::HelWasp?.15f:game_config::mob_hornet_attack_windup)+.001f);
        if(type==EMobType::Scorpion)CHECK_NEAR(Length(mob->m_vel),0,.0001);
        else {CHECK(mob->m_vel.x<0);CHECK_NEAR(Length(mob->m_vel),game_config::mob_hornet_recoil_speed*.25f,.001);const auto start=mob->Pos();mob->OnTickMotion(.05f);CHECK(mob->Pos().x<start.x);}
        if(type==EMobType::MechaWasp)CHECK_NEAR(std::abs(std::remainder(mob->FacingAngle(),2.f*std::numbers::pi_v<float>)),3.f*std::numbers::pi_v<float>/4.f,.001);
        int launched=0;world.ForEachEntity([&](CEntity* e){if(auto* shot=dynamic_cast<CExpansionMissile*>(e);shot&&shot->GetOwner()==mob&&!shot->IsAttachedToOwner())++launched;});
        CHECK(launched==(type==EMobType::HelWasp?5:1));
        CJsonOwner saved=MakeJsonObject();CSnapshotWriter writer(saved.get());mob->CaptureRuntimeSnapshot(writer);
        CHECK_NEAR(CSnapshotReader(saved.get()).Float("mount_reload"),type==EMobType::HelWasp?.5f:type==EMobType::Scorpion?5.f:type==EMobType::Mantis?0.f:game_config::mob_hornet_missile_reload,.0001);
    }
}

TEST(NativeMobProfilesAndRangedSpacingMatchTheirReferenceFamilies)
{
    RegisterExpansionFixtures();CGameWorld world("data/maps/test.tmj",718);world.SetController(nullptr);world.ClearEntitiesForRestore();
    for(const auto rarity:{ERarity::Common,ERarity::Super,ERarity::Primordial,ERarity::Expensive}){
        const auto beetle=FindMobPrototype(EMobType::Beetle)->BuildStats(rarity),hornet=FindMobPrototype(EMobType::Hornet)->BuildStats(rarity);
        for(const auto type:{EMobType::PharaohBeetle,EMobType::HelBeetle}){const auto s=FindMobPrototype(type)->BuildStats(rarity);
            CHECK(s.mass==beetle.mass&&s.radius==beetle.radius&&s.max_velocity==beetle.max_velocity&&s.acceleration==beetle.acceleration&&s.turn_speed==beetle.turn_speed);}
        for(const auto type:{EMobType::Wasp,EMobType::HelWasp,EMobType::MechaWasp,EMobType::Scorpion,EMobType::Mantis}){const auto s=FindMobPrototype(type)->BuildStats(rarity);CHECK(s.mass==hornet.mass&&s.radius==hornet.radius);}
    }
    auto* target=ExpansionSpawn(world,EMobType::PlayerFlower);target->Pos()={1100,1000};
    for(const auto type:{EMobType::Wasp,EMobType::HelWasp,EMobType::MechaWasp,EMobType::Hornet,EMobType::MechaCrab}){
        auto* mob=ExpansionSpawn(world,type);mob->Pos()={1000,1000};mob->m_vel={};
        for(int i=0;i<30;i++)MoveRangedKeepingDistance(*mob,*target,.05f,type==EMobType::MechaCrab?1.8f:1.5f);
        CHECK(mob->m_vel.x<0);CHECK_NEAR(mob->m_vel.y,0,.0001);CHECK(Length(mob->m_vel)>mob->GetFinalStats()->max_velocity);
    }
}

TEST(NativeWaspMountsMatchSvgAndSurviveLaunchAndRestore)
{
    RegisterExpansionFixtures();CGameWorld world("data/maps/test.tmj",711);
    world.SetController(nullptr);world.ClearEntitiesForRestore();
    for(const auto type:{EMobType::MechaWasp,EMobType::HelWasp,EMobType::Wasp})
    {
        auto* owner=dynamic_cast<CExpansionMob*>(ExpansionSpawn(world,type));CHECK(owner);if(!owner)continue;
        owner->FacingAngle()=.73f;owner->OnTickActions(0.f);
        const bool hel=type==EMobType::HelWasp;
        const auto model=hel?EWaspMissileModel::Hel:type==EMobType::Wasp?EWaspMissileModel::Normal:EWaspMissileModel::Mecha;
        const auto mounts=WaspMissileMounts(model);
        CJsonOwner data=MakeJsonObject();CSnapshotWriter writer(data.get());owner->CaptureRuntimeSnapshot(writer);
        CSnapshotReader reader(data.get());std::vector<CExpansionMissile*> shots;
        for(size_t slot=0;slot<mounts.size();++slot)
        {
            const auto key="mounted_missile"+std::to_string(slot);
            auto* shot=dynamic_cast<CExpansionMissile*>(world.GetEntity(reader.Int(key+"_id",-1)));
            CHECK(shot);if(!shot)continue;shots.push_back(shot);
            CHECK(shot->IsAttachedToOwner());CHECK(!shot->CanCollide());CHECK(!shot->CollidesWithWalls());
            CHECK(shot->Kind()==(hel?EExpansionMissileKind::HelWasp:type==EMobType::Wasp?EExpansionMissileKind::Wasp:EExpansionMissileKind::MechaWasp));
            CHECK(shot->MountSlot()==static_cast<int>(slot));CHECK_NEAR(shot->Radius(),owner->Radius()*mounts[slot].radius,.0001);
            const auto& m=mounts[slot];const float a=owner->FacingAngle();
            CHECK_NEAR(shot->Pos().x,owner->Pos().x+owner->Radius()*(std::cos(a)*m.forward-std::sin(a)*m.side),.001);
            CHECK_NEAR(shot->Pos().y,owner->Pos().y+owner->Radius()*(std::sin(a)*m.forward+std::cos(a)*m.side),.001);
            CHECK_NEAR(std::remainder(shot->FacingAngle()-a-m.angle,2.f*std::numbers::pi_v<float>),0,.0001);
            CJsonOwner saved=MakeJsonObject();CSnapshotWriter sw(saved.get());shot->CaptureExpansionSnapshot(sw);
            CExpansionMissile restored(&world,owner->Pos(),shot->Radius(),{1,0},0,1,1,5,owner,EExpansionMissileKind::Plain,ERarity::Common);
            std::string error;CHECK(restored.RestoreExpansionSnapshot(CSnapshotReader(saved.get()),error));
            CHECK(restored.Kind()==shot->Kind()&&restored.MountSlot()==shot->MountSlot());
            owner->FacingAngle()+=.2f;restored.OnTickMotion(0.f);owner->FacingAngle()-=.2f;
        }
        CHECK(shots.size()==mounts.size());CHECK(reader.Int("mounted_missile"+std::to_string(mounts.size())+"_id",-1)==-1);
        CHECK(owner->TryCastMissileInDirection({1,0}));
        owner->OnTickActions(.5f);
        for(auto* shot:shots){CHECK(!shot->IsAttachedToOwner());CHECK(Length(shot->m_vel)>0);CHECK(!shot->CollidesWithWalls());}
        owner->OnBeforeRemoved(EEntityRemovalReason::OwnerRemoved);
        for(auto* shot:shots)CHECK(!shot->IsMarkedForDes());
    }
}

TEST(NativeLeechSnapshotsCarryRootGenerationAndActualSegmentOrder)
{
    RegisterExpansionFixtures();CGameWorld world("data/maps/test.tmj",712);
    world.SetController(nullptr);world.ClearEntitiesForRestore();
    auto* root=ExpansionSpawn(world,EMobType::Leech);AssembleMultiSegmentMob(*root);
    auto* chain=dynamic_cast<IMultiSegmentRootMob*>(root);CHECK(chain);if(!chain)return;
    CHECK(chain->GetSegmentReferences().size()==9);
    CSnapshotService snapshots;
    for(const auto& ref:chain->GetSegmentReferences())
    {
        auto* body=world.ResolveEntity(ref.entity_ref);CHECK(body);if(!body)continue;
        const auto snap=snapshots.BuildEntitySnap(*body,*root);CHECK(snap.segment.has_value());
        if(snap.segment){CHECK(snap.segment->root_id==root->Id());CHECK(snap.segment->root_generation==root->Generation());CHECK(snap.segment->index==ref.index);}
    }
}

TEST(NativeHelWaspUsesNarrowForwardSpreadAndStraightFlight)
{
    RegisterExpansionFixtures();CGameWorld world("data/maps/test.tmj",719);world.SetController(nullptr);world.ClearEntitiesForRestore();
    auto* owner=dynamic_cast<CExpansionMob*>(ExpansionSpawn(world,EMobType::HelWasp));CHECK(owner);if(!owner)return;
    owner->FacingAngle()=.6f;owner->OnTickActions(0.f);CHECK(owner->TryCastMissileInDirection({1.f,0.f}));owner->OnTickActions(.15f);
    int count=0;world.ForEachEntity([&](CEntity* e){auto* shot=dynamic_cast<CExpansionMissile*>(e);
        if(!shot||shot->GetOwner()!=owner||shot->IsAttachedToOwner())return;++count;
        const auto velocity=shot->m_vel,start=shot->Pos();
        CHECK(std::abs(std::remainder(std::atan2(velocity.y,velocity.x)-.6f,2.f*std::numbers::pi_v<float>))<=2.5f*std::numbers::pi_v<float>/180.f+.00001f);
        for(int i=0;i<8;i++){shot->OnTickMotion(.125f);CHECK_NEAR(shot->m_vel.x,velocity.x,.0001);CHECK_NEAR(shot->m_vel.y,velocity.y,.0001);}
        CHECK_NEAR(shot->Pos().x,start.x+velocity.x,.001);CHECK_NEAR(shot->Pos().y,start.y+velocity.y,.001);
    });CHECK(count==5);
}

TEST(NativeSmallLeechAndDiggerBodyColliderUseTheirOwnGeometry)
{
    RegisterExpansionFixtures();
    for(const auto rarity:{ERarity::Common,ERarity::Super,ERarity::Primordial}){
        const float oldRadius=game_config::mob_beetle_radius*game_config::GetMobRadiusScaleForLevel(GetLevel(rarity));
        CHECK_NEAR(FindMobPrototype(EMobType::Leech)->BuildStats(rarity).radius,oldRadius*.25f,.001);
        CHECK_NEAR(FindMobPrototype(EMobType::Digger)->BuildStats(rarity).radius,oldRadius*30.917f/40.834f,.001);
    }
}

TEST(NativeFireflyLarvaPoisonExceedsTwentyFiveTimesCurrentContactDamage)
{
    RegisterExpansionFixtures();CGameWorld world("data/maps/test.tmj",721);world.SetController(nullptr);world.ClearEntitiesForRestore();
    for(const auto rarity:{ERarity::Common,ERarity::Rare,ERarity::Super,ERarity::Primordial,ERarity::Expensive}){
        auto* larva=ExpansionSpawn(world,EMobType::FireflyLarva,rarity);larva->SetTeam(2);
        auto* target=ExpansionSpawn(world,EMobType::Beetle);target->SetTeam(1);target->Pos()=larva->Pos();
        auto* caster=dynamic_cast<ISkillCasterMob*>(larva);CHECK(caster);if(!caster)continue;
        CHECK(caster->TryCastSkill(0,target));larva->OnTickActions(0.f);
        auto* poison=target->FindFirstState<CPoisonState>();CHECK(poison);
        if(poison)CHECK(poison->GetBasicDmg()>larva->GetFinalStats()->damage*25.f);
        auto increased=*larva->GetBaseStats();increased.damage*=4.f;larva->RestoreBaseStats(increased);larva->OnTickActions(.2f);
        poison=target->FindFirstState<CPoisonState>();CHECK(poison);
        if(poison)CHECK(poison->GetBasicDmg()>larva->GetFinalStats()->damage*25.f);
    }
}

TEST(NativeFireflyLarvaBalancesHealthContactPoisonAndEveryLightningSource)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 727);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    for (const auto rarity : {ERarity::Common, ERarity::Rare, ERarity::Super, ERarity::Eternal, ERarity::Primordial, ERarity::Expensive})
    {
        const auto larva = FindMobPrototype(EMobType::FireflyLarva)->BuildStats(rarity);
        const auto soldier = FindMobPrototype(EMobType::SoldierAnt)->BuildStats(rarity);
        CHECK_NEAR(larva.damage / soldier.damage, 1.25, .0001);
    }
    auto* head = ExpansionSpawn(world, EMobType::FireflyLarva);
    CHECK_NEAR(head->GetBaseStats()->max_health, 500, .0001);
    CHECK_NEAR(head->GetBaseStats()->damage, 12.5, .0001);
    CHECK_NEAR(dynamic_cast<ILightningBoostSource*>(head)->LightningBoostDamage(), 26, .0001);
    AssembleMultiSegmentMob(*head);
    const auto* root = dynamic_cast<IMultiSegmentRootMob*>(head); CHECK(root); if (!root) return;
    const auto& segments = root->GetSegmentReferences(); CHECK(!segments.empty());
    for (const auto& ref : segments)
    {
        auto* segment = dynamic_cast<CMobBase*>(world.ResolveEntity(ref.entity_ref)); CHECK(segment); if (!segment) continue;
        CHECK_NEAR(segment->GetBaseStats()->max_health, 500, .0001);
        CHECK_NEAR(segment->GetBaseStats()->damage, 12.5, .0001);
        auto* source = dynamic_cast<ILightningBoostSource*>(segment); CHECK(source);
        if (source) CHECK_NEAR(source->LightningBoostDamage(), ref.index == segments.back().index ? 50 : 26, .0001);
    }
    auto* target = ExpansionSpawn(world, EMobType::Beetle); head->SetTeam(2); target->SetTeam(1);
    CHECK(dynamic_cast<IAttackableMob*>(head)->TryAttack(target)); head->OnTickActions(0.f);
    const auto* poison = target->FindFirstState<CPoisonState>(); CHECK(poison);
    if (poison) CHECK_NEAR(poison->GetBasicDmg(), 325, .0001);
}

TEST(NativeControlledGhostSeesGhostsAndKeepsAttackPresentationAndPetalTeam)
{
    RegisterExpansionFixtures();CGameWorld world("data/maps/test.tmj",722);world.SetController(nullptr);world.ClearEntitiesForRestore();
    auto* ghost=dynamic_cast<CGhostFlower*>(ExpansionSpawn(world,EMobType::Ghost));CHECK(ghost);if(!ghost)return;
    ghost->SetTeam(2);
    ghost->GetSlots()[0].SpawnCopy(0,ghost);
    auto* petal=ghost->GetSlots()[0].m_p_petals[0];CHECK(petal);if(!petal)return;
    ghost->SetController(std::make_unique<CPlayerController>());ghost->SetTeam(1);
    CHECK(CanSeeGhost(ghost));CHECK(CanPerceiveGhost(ghost,ERarity::Primordial));
    ghost->SetAttacking(true);ghost->SetDefending(false);CHECK(ghost->Presentation().action==EEntityAnimation::Attack);
    const auto sequence=ghost->Presentation().sequence;ghost->SetAttacking(true);CHECK(ghost->Presentation().sequence==sequence);
    ghost->FacingAngle()=.75f;ghost->SetAttacking(true);CHECK_NEAR(ghost->Presentation().aim_angle,.75,.0001);
    ghost->SetAttacking(false);ghost->SetDefending(true);CHECK(ghost->Presentation().action==EEntityAnimation::Guard);
    ghost->SetDefending(false);CHECK(ghost->Presentation().action==EEntityAnimation::Idle);
    petal->OnTickActions(.05f);CHECK(petal->Team()==ghost->Team());
}

TEST(GhostUsesFlowerSlotsRealBasicReloadAndSharedOrbit)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 728);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* ghost = dynamic_cast<CGhostFlower*>(ExpansionSpawn(world, EMobType::Ghost)); CHECK(ghost); if (!ghost) return;
    CHECK(!dynamic_cast<IMultiSegmentRootMob*>(ghost));
    CHECK(ghost->GetSlots().size() == static_cast<size_t>(expansion_rules::GhostBasicCount(ERarity::Common)));
    CHECK(ghost->IsDefending() && !ghost->IsAttacking());
    ghost->SetController(nullptr);
    for (auto& slot : ghost->GetSlots()) { CHECK(slot.m_p_proto && slot.m_p_proto->m_type == EPetalType::Basic); slot.SpawnCopy(0, ghost); }
    auto& slot = ghost->GetSlots()[0]; auto* first = slot.m_p_petals[0]; CHECK(first); if (!first) return;
    const auto old_handle = first->GetHandle();
    const auto step = [&] {
        ghost->Tick(.05f);
        for (const auto& value : ghost->GetSlots()) for (auto* petal : value.m_p_petals) if (petal) petal->Tick(.05f);
    };
    for (int i = 0; i < 60; ++i) step();
    const float defend_distance = Length(slot.m_p_petals[0]->Pos() - ghost->Pos());
    ghost->SetAttacking(true); ghost->SetDefending(false);
    for (int i = 0; i < 60; ++i) step();
    CHECK(Length(slot.m_p_petals[0]->Pos() - ghost->Pos()) > defend_distance);
    slot.KillCopy(0);
    for (int i = 0; i < 100; ++i) step();
    CHECK(slot.m_p_petals[0] && slot.m_p_petals[0]->GetHandle() != old_handle);
    int fake_petals = 0;
    world.ForEachEntity([&](CEntity* e) { if (auto* missile = dynamic_cast<CExpansionMissile*>(e); missile && missile->Kind() == EExpansionMissileKind::GhostPetal) ++fake_petals; });
    CHECK(fake_petals == 0);
}

TEST(NoCollisionPetalPredictionFollowsRotationWithoutCreatingSlotResidual)
{
    RegisterExpansionFixtures();
    CGameWorld world("data/maps/test.tmj", 731); world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* flower = dynamic_cast<CGhostFlower*>(ExpansionSpawn(world, EMobType::Ghost));
    CHECK(flower); if (!flower) return;
    flower->SetController(nullptr);
    auto& slot = flower->GetSlots()[0];
    slot.SpawnCopy(0, flower);
    auto* petal = slot.m_p_petals[0]; CHECK(petal); if (!petal) return;
    const auto start = petal->Pos() - flower->Pos();
    for (int i = 0; i < 80; ++i)
    {
        flower->Tick(.05f); // drives flower rotation and its normal slot controller; no world collisions run
        const auto actual = petal->Pos() - flower->Pos();
        const auto predicted = petal->m_slot_motion_prediction_position - flower->Pos();
        CHECK(Length(actual - predicted) < .05f);
    }
    CHECK(Length((petal->Pos() - flower->Pos()) - start) > 1.f);
}

TEST(WingSlotPredictionIncludesItsAttackWaveWithoutCollisionResidual)
{
    RegisterExpansionFixtures();
    CGameWorld world("data/maps/test.tmj", 732); world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* flower = dynamic_cast<CFlower*>(ExpansionSpawn(world, EMobType::NormalFlower));
    CHECK(flower); if (!flower) return;
    flower->SetController(nullptr);
    const auto* wing = FindPetalPrototype(EPetalType::Wing); CHECK(wing); if (!wing) return;
    flower->LoadPetalSlot(0, wing, ERarity::Common);
    flower->GetSlots()[0].SpawnCopy(0, flower);
    auto* petal = flower->GetSlots()[0].m_p_petals[0]; CHECK(petal); if (!petal) return;
    flower->SetAttacking(true);
    for (int i = 0; i < 80; ++i)
    {
        flower->Tick(.05f);
        const auto actual = petal->Pos() - flower->Pos();
        const auto predicted = petal->m_slot_motion_prediction_position - flower->Pos();
        CHECK(Length(actual - predicted) < .08f);
    }
}

TEST(GhostFlowerKeepsNeutralAvoidanceAndEpicRetaliation)
{
    RegisterExpansionFixtures();
    for (const auto rarity : {ERarity::Common, ERarity::Epic})
    {
        CGameWorld world("data/maps/test.tmj", 729); world.SetController(nullptr); world.ClearEntitiesForRestore();
        auto* ghost = dynamic_cast<CGhostFlower*>(ExpansionSpawn(world, EMobType::Ghost, rarity)); CHECK(ghost); if (!ghost) continue;
        auto* observer = dynamic_cast<CFlower*>(ExpansionSpawn(world, EMobType::PlayerFlower));
        observer->SetTeam(1); ghost->SetTeam(2);
        observer->LoadPetalSlot(0, FindPetalPrototype(EPetalType::ParanormalGoggles), rarity);
        observer->GetSlots()[0].SpawnCopy(0, observer); observer->RebuildFinalStats();
        auto* ai = ghost->GetController(); CHECK(ai->SnapshotKey() == "controller.ghost");
        ai->OnTick(ghost, .05f); CHECK(!ghost->IsAttacking() && ghost->IsDefending());
        ai->OnDamaged(ghost, observer); ai->OnTick(ghost, .05f);
        CHECK(ghost->IsAttacking() == (rarity == ERarity::Epic));
        CHECK(ghost->IsDefending() == (rarity != ERarity::Epic));
        ai->OnWorldChanged(ghost); CHECK(!ghost->IsAttacking() && ghost->IsDefending());
    }
}

TEST(GhostRealBasicKeepsPerceptionRulesInBothDamageDirections)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 730);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* ghost = dynamic_cast<CGhostFlower*>(ExpansionSpawn(world, EMobType::Ghost)); CHECK(ghost); if (!ghost) return;
    auto* observer = dynamic_cast<CFlower*>(ExpansionSpawn(world, EMobType::NormalFlower)); CHECK(observer); if (!observer) return;
    ghost->SetTeam(2); observer->SetTeam(1);
    ghost->GetSlots()[0].SpawnCopy(0, ghost); auto* basic = ghost->GetSlots()[0].m_p_petals[0]; CHECK(basic); if (!basic) return;
    const float before = observer->Health(), ghost_before = ghost->Health();
    observer->TakeDamage(5.f, basic, EDamageType::True); ghost->TakeDamage(5.f, observer, EDamageType::True);
    CHECK_NEAR(observer->Health(), before, .0001); CHECK_NEAR(ghost->Health(), ghost_before, .0001);
    observer->LoadPetalSlot(0, FindPetalPrototype(EPetalType::ParanormalGoggles), ERarity::Common);
    observer->GetSlots()[0].SpawnCopy(0, observer); observer->RebuildFinalStats();
    observer->TakeDamage(5.f, basic, EDamageType::True); ghost->TakeDamage(5.f, observer, EDamageType::True);
    CHECK(observer->Health() < before && ghost->Health() < ghost_before);
}

TEST(NativeDebugSnapshotCarriesTheSameVisualStateAsGameplay)
{
    RegisterExpansionFixtures();CGameWorld world("data/maps/test.tmj",720);world.SetController(nullptr);world.ClearEntitiesForRestore();
    auto* owner=ExpansionSpawn(world,EMobType::Leech);AssembleMultiSegmentMob(*owner);CSnapshotService snapshots;
    for(const auto& ref:dynamic_cast<IMultiSegmentRootMob*>(owner)->GetSegmentReferences()){
        auto* body=world.ResolveEntity(ref.entity_ref);CHECK(body);if(!body)continue;
        CJsonOwner data(BuildDebugEntitySnapshot(*body,snapshots));CSnapshotReader reader(data.get());
        CHECK(reader.Has("segment"));CSnapshotReader segment(reader.Node("segment"));
        CHECK(segment.Int("rootId")==owner->Id());CHECK(segment.String("rootGeneration")==std::to_string(owner->Generation()));
        CHECK(segment.Int("index")==ref.index);
    }
    CExpansionMissile shot(&world,owner->Pos(),3.f,{1,0},10,1,1,5,owner,EExpansionMissileKind::HelWasp,ERarity::Common);shot.SetMountSlot(4);
    const auto expected=snapshots.BuildEntitySnap(shot,shot);CJsonOwner data(BuildDebugEntitySnapshot(shot,snapshots));CSnapshotReader reader(data.get());
    CHECK(reader.Has("presentation")&&reader.Has("runtimeValue")&&reader.Has("velocity"));
    CHECK_NEAR(reader.Float("runtimeValue"),4.f,.001);
    CHECK(CSnapshotReader(reader.Node("presentation")).Int("variant")==static_cast<int>(expected.presentation.variant));
    SFlowerStats stats;stats.max_health=1000;
    auto flowerEntity=std::make_unique<CNormalFlower>(&world,florrbt::Vector2f{1000,1000},20.f,EMobType::NormalFlower,ERarity::Common,stats);
    auto* flower=static_cast<CFlower*>(world.InsertEntity(std::move(flowerEntity)));
    flower->LoadPetalSlot(0,FindPetalPrototype(EPetalType::Sponge),ERarity::Common);flower->GetSlots()[0].SpawnCopy(0,flower);
    auto* sponge=dynamic_cast<CExpansionPetal*>(flower->GetSlots()[0].m_p_petals[0]);CHECK(sponge);
    if(sponge){SPetalDamageDebt debt;debt.amount=1e8f;debt.seconds=1.f;sponge->debts.push_back(debt);}
    CJsonOwner flowerData(BuildDebugEntitySnapshot(*flower,snapshots));
    auto* slot=json_array_get(json_object_get(flowerData.get(),"primarySlots"),0);
    CHECK(json_integer_value(json_object_get(slot,"visualType"))==4);
    auto* copy=json_array_get(json_object_get(slot,"copies"),0);CHECK_NEAR(json_number_value(json_object_get(copy,"visual")),1e8,.01);
    flower->LoadPetalSlot(1,FindPetalPrototype(EPetalType::Monstera),ERarity::Common);flower->GetSlots()[1].SpawnCopy(0,flower);
    auto* monstera=flower->GetSlots()[1].m_p_petals[0];CHECK(monstera);
    if(monstera){CJsonOwner monsterData(BuildDebugEntitySnapshot(*monstera,snapshots));
        CHECK_NEAR(json_number_value(json_object_get(monsterData.get(),"renderRadius")),snapshots.BuildEntitySnap(*monstera,*flower).radius,.001);}
}

TEST(ExpansionAllNativeFactoriesRegisterRealControllers)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 700);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    constexpr EMobType types[]{EMobType::Cactus, EMobType::Centipede, EMobType::EvilCentipede,
        EMobType::DesertCentipede, EMobType::Square, EMobType::DarkLadybug, EMobType::YellowLadybug,
        EMobType::Scorpion, EMobType::FireAntBurrow, EMobType::Shell, EMobType::Starfish, EMobType::Digger,
        EMobType::Sponge, EMobType::Leech, EMobType::Fly, EMobType::Leafbug, EMobType::Mantis,
        EMobType::TermiteMound, EMobType::Bush, EMobType::Roach, EMobType::Moth, EMobType::HelBeetle,
        EMobType::Wasp, EMobType::HelSpider, EMobType::HelCentipede, EMobType::HelWasp,
        EMobType::NazarBeetle, EMobType::MechaWasp, EMobType::MechaSpider, EMobType::GoldenLeafbug,
        EMobType::MechaCrab, EMobType::PharaohBeetle, EMobType::Tomb, EMobType::Silverfish,
        EMobType::Garbage, EMobType::DiverAnt, EMobType::Ghost};
    static_assert(std::size(types) == 37);
    for (const auto type : types)
    {
        auto mob = CreateMob(type, &world, {1000.f,1000.f}, ERarity::Common, false, false);
        CHECK(mob && mob->GetController());
        if (!mob) continue;
        CHECK(mob->GetBaseStats()->max_health > 0.f);
        CHECK(mob->GetController()->SnapshotKey() == (type == EMobType::Ghost ? "controller.ghost" : "controller.expansion"));
    }
}

TEST(ExpansionCentipedeMiddleDeathPreservesSurvivorHealthAndCreatesTailHead)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 701);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* root = ExpansionSpawn(world, EMobType::EvilCentipede);
    auto* chain = dynamic_cast<IMultiSegmentRootMob*>(root); CHECK(chain != nullptr);
    const auto refs = chain->GetSegmentReferences(); CHECK(refs.size() >= 3);
    if (refs.size() < 3) return;
    auto* middle = dynamic_cast<CMobBase*>(world.ResolveEntity(refs[1].entity_ref));
    auto* next = dynamic_cast<CMobBase*>(world.ResolveEntity(refs[2].entity_ref));
    next->Health() = 11.f;
    next->AddState(std::make_unique<CAntiHealState>(next, 10.f, ERarity::Common, 0.f));
    next->ApplyArmorBreak(4.f, 10.f);
    const float root_health = root->Health();
    middle->TakeDamage(10000.f, nullptr, EDamageType::True);
    CHECK(!root->IsMarkedForDes()); CHECK(root->Health() == root_health);
    CHECK(next->IsMarkedForDes()); CHECK(next->RemovalReason() == EEntityRemovalReason::Transformed);
    int heads = 0; bool preserved = false;
    world.ForEachEntity([&](CEntity* e) {
        auto* mob = dynamic_cast<CMobBase*>(e);
        if (!mob || mob->IsMarkedForDes() || mob->GetMobType() != EMobType::EvilCentipede) return;
        ++heads; if (mob != root)
        {
            preserved = mob->Health() == 11.f; CHECK(!mob->IsNaturallySpawned());
            CHECK(mob->HasState<CAntiHealState>()); CHECK(mob->CombatArmor(1.f) == -3.f);
            if (auto* state = mob->FindFirstState<CAntiHealState>()) CHECK(state->ResolveOwner() == mob);
        }
    });
    CHECK(heads == 2); CHECK(preserved);
}

TEST(ExpansionLeechCanFoldThroughAllAnglesWithoutChangingOtherSegmentLimits)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 721);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    for (const auto type : {EMobType::Leech, EMobType::Centipede})
    {
        auto* root = ExpansionSpawn(world, type);
        auto* chain = dynamic_cast<IMultiSegmentRootMob*>(root); CHECK(chain);
        if (!chain || chain->GetSegmentReferences().empty()) continue;
        auto* first = dynamic_cast<CMobBase*>(world.ResolveEntity(chain->GetSegmentReferences().front().entity_ref));
        CHECK(first); if (!first) continue;
        for (const float angle : {-3.0f, -2.f, -1.f, 0.f, 1.f, 2.f, 3.0f})
        {
            root->FacingAngle() = .35f; root->HasFacing() = true;
            const float desired = root->FacingAngle() + angle;
            first->Pos() = root->Pos() - florrbt::Vector2f{std::cos(desired), std::sin(desired)} * 100.f;
            ConstrainMultiSegmentChain(*root, .05f);
            const float actual = std::remainder(first->FacingAngle() - root->FacingAngle(), 2.f * std::numbers::pi_v<float>);
            CHECK_NEAR(actual, type == EMobType::Leech ? angle : std::clamp(angle, -.8f, .8f), .0001);
            const float spacing = std::min(root->Radius(), first->Radius()) * 1.7f;
            CHECK_NEAR(Length(root->Pos() - first->Pos()), spacing, .001);
            CHECK(std::isfinite(first->Pos().x) && std::isfinite(first->Pos().y));
        }
    }
}

TEST(ExpansionLeechHeadTurnsTowardDrainTargetWithoutTurningTheBodyChain)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 766);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* source = dynamic_cast<CExpansionMob*>(ExpansionSpawn(world, EMobType::Leech));
    auto* target = ExpansionSpawn(world, EMobType::Beetle); target->SetTeam(1);
    source->FacingAngle() = 0.f; source->HasFacing() = true;
    ConstrainMultiSegmentChain(*source, 0.f);
    const auto& references = dynamic_cast<IMultiSegmentRootMob*>(source)->GetSegmentReferences(); CHECK(!references.empty());
    std::vector<florrbt::Vector2f> positions;
    for (const auto& ref : references) positions.push_back(world.ResolveEntity(ref.entity_ref)->Pos());
    const auto origin = source->Pos();
    const float distance = source->Radius() + target->Radius();
    target->Pos() = origin + florrbt::Vector2f{distance, 0.f}; CHECK(source->TryAttack(target));
    for (const float angle : {1.5f, -2.7f, 3.f, -.7f})
    {
        target->Pos() = origin + florrbt::Vector2f{std::cos(angle), std::sin(angle)} * distance;
        source->OnTickActions(0.f); source->OnTickConstraints(0.f);
        CHECK(source->IsSkillBusy());
        CHECK_NEAR(std::remainder(source->Presentation().aim_angle - angle, 2.f * std::numbers::pi_v<float>), 0.f, .0001);
        CHECK_NEAR(source->FacingAngle(), 0.f, .0001);
        CHECK_NEAR(Length(source->Pos() - origin), 0.f, .001);
        for (std::size_t i = 0; i < references.size(); ++i)
            CHECK_NEAR(Length(world.ResolveEntity(references[i].entity_ref)->Pos() - positions[i]), 0.f, .001);
    }
    target->Pos() = origin + florrbt::Vector2f{0.f, distance};
    source->MoveTowards(origin + florrbt::Vector2f{200.f, 0.f}, .05f, -1.f, 10.f);
    CHECK(source->m_vel.x > 0.f); CHECK_NEAR(source->m_vel.y, 0.f, .0001);
    const auto before = target->Pos(); source->OnTickConstraints(.05f);
    CHECK_NEAR(source->Presentation().aim_angle, std::numbers::pi_v<float> * .5f, .0001);
    CHECK_NEAR(target->Pos().x, before.x, .001);
    CHECK_NEAR(target->Pos().y, before.y, .001);
    CHECK(source->Pos().y > origin.y);
}

TEST(ExpansionLeechGrabUsesAttackHalfContactDpsNormalArmorAndActualLifesteal)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 740);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* leech = dynamic_cast<CExpansionMob*>(ExpansionSpawn(world, EMobType::Leech));
    auto* target = ExpansionSpawn(world, EMobType::Beetle); target->SetTeam(1);
    auto source_stats = *leech->GetBaseStats(); source_stats.damage = 12.f; source_stats.max_health = 10000.f;
    leech->RestoreBaseStats(source_stats); leech->Health() = 1000.f;
    auto target_stats = *target->GetBaseStats(); target_stats.max_health = 10000.f; target_stats.armor = 3.f;
    target->RestoreBaseStats(target_stats); target->Health() = 10000.f;
    leech->SetCombatTarget(target); leech->OnTickActions(.1f);
    CHECK_NEAR(target->Health(), 10000.f, .0001); // 接触本身不绕过 attack 自动开启吸血。
    CHECK(leech->GetSkillCount() == 1); CHECK(!leech->TryCastSkill(1, target));
    CHECK(leech->TryAttack(target)); CHECK(leech->IsSkillBusy()); CHECK(!leech->TryAttack(target));
    CHECK(leech->Presentation().action == EEntityAnimation::Drain);
    std::vector<SEntityHandle> dependencies; leech->CollectTickDependencies(dependencies);
    CHECK(std::any_of(dependencies.begin(), dependencies.end(), [&](const auto& ref) { return ref.RefersTo(target->GetHandle()); }));
    const float pulse_damage = 12.f * std::max(1, game_config::entity_mob_mob_hits_per_tick) * .5f - 3.f;
    const int pulses = static_cast<int>(std::round(1.f / game_config::server_fixed_dt));
    leech->OnTickActions(1.f);
    CHECK_NEAR(target->Health(), 10000.f - pulse_damage * pulses, .001);
    CHECK_NEAR(leech->Health(), 1000.f + pulse_damage * pulses, .001);
    CHECK(!target->HasState<CPoisonState>());
    source_stats.damage *= 2.f; leech->RestoreBaseStats(source_stats);
    const float before = target->Health(); leech->OnTickActions(game_config::server_fixed_dt);
    CHECK_NEAR(before - target->Health(), 24.f * std::max(1, game_config::entity_mob_mob_hits_per_tick) * .5f - 3.f, .001);
}

TEST(ExpansionLeechGrabUsesOneWorldAfterLegacyPlaneRestore)
{
    RegisterExpansionFixtures();
    CGameWorld world("data/maps/test.tmj", 781);
    world.SetController(nullptr);
    world.ClearEntitiesForRestore();
    auto* leech = dynamic_cast<CExpansionMob*>(ExpansionSpawn(world, EMobType::Leech));
    auto* target = ExpansionSpawn(world, EMobType::Beetle);
    auto* larva = ExpansionSpawn(world, EMobType::FireflyLarva);
    auto* larva_target = ExpansionSpawn(world, EMobType::Beetle);
    CHECK(leech && target && larva && larva_target);
    if (!leech || !target || !larva || !larva_target) return;
    target->SetTeam(1);
    target->RestorePlaneState(EWorldPlane::Pallid, {});
    leech->SetCombatTarget(target);
    CHECK(leech->CombatTarget() == target);
    CHECK(leech->TryAttack(target));
    CHECK(leech->IsSkillBusy());

    larva_target->SetTeam(1);
    larva_target->RestorePlaneState(EWorldPlane::Pallid, {});
    auto* larva_skill = dynamic_cast<ISkillCasterMob*>(larva);
    CHECK(larva_skill != nullptr);
    if (!larva_skill) return;
    CHECK(larva_skill->TryCastSkill(0, larva_target));
    CHECK(larva_skill->IsSkillBusy());

    target->RestorePlaneState(EWorldPlane::Material, {});
    leech->SetCombatTarget(target);
    CHECK(leech->CombatTarget() == target);
    CHECK(leech->IsSkillBusy());
    target->RestorePlaneState(EWorldPlane::Pallid, {});
    CHECK(leech->IsSkillBusy());

    larva_target->RestorePlaneState(EWorldPlane::Material, {});
    CHECK(larva_skill->IsSkillBusy());
    larva_target->RestorePlaneState(EWorldPlane::Pallid, {});
    CHECK(larva_skill->IsSkillBusy());
}

TEST(MeleeControllerRetainsTargetsAfterLegacyPlaneRestore)
{
    RegisterExpansionFixtures();
    CGameWorld world("data/maps/test.tmj", 782);
    world.SetController(nullptr);
    world.ClearEntitiesForRestore();
    auto* hunter = ExpansionSpawn(world, EMobType::Beetle);
    auto* target = ExpansionSpawn(world, EMobType::FireflyLarva);
    CHECK(hunter && target);
    if (!hunter || !target) return;

    CTestMeleeController controller;
    target->RestorePlaneState(EWorldPlane::Pallid, {});
    controller.SetTarget(target);
    CHECK(controller.ResolveTarget(hunter) == target);

    target->RestorePlaneState(EWorldPlane::Material, {});
    controller.SetTarget(target);
    CHECK(controller.ResolveTarget(hunter) == target);
    target->RestorePlaneState(EWorldPlane::Pallid, {});
    CHECK(controller.ResolveTarget(hunter) == target);
}

TEST(ExpansionLeechClingsWithoutPullingOrSlowingTargetAndBreaksBeforeLarva)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 741);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* leech = dynamic_cast<CExpansionMob*>(ExpansionSpawn(world, EMobType::Leech));
    auto* larva = ExpansionSpawn(world, EMobType::FireflyLarva); larva->Radius() = leech->Radius();
    auto* target = ExpansionSpawn(world, EMobType::Beetle); target->SetTeam(1);
    const auto initial = leech->Pos() + florrbt::Vector2f{leech->Radius() * 1.1f + target->Radius(), 0.f};
    target->Pos() = initial; target->m_vel = {300.f, 0.f};
    const auto source_before = leech->Pos();
    CHECK(leech->TryAttack(target)); leech->OnTickConstraints(.05f);
    CHECK_NEAR(Length(target->Pos() - initial), 0.f, .0001);
    CHECK_NEAR(target->m_vel.x, 300.f, .0001); CHECK_NEAR(target->m_vel.y, 0.f, .0001);
    CHECK(leech->Pos().x > source_before.x); CHECK(leech->m_vel.x > 0.f);
    const auto& parts = dynamic_cast<IMultiSegmentRootMob*>(leech)->GetSegmentReferences(); CHECK(!parts.empty());
    if (!parts.empty()) {
        const auto* first = world.ResolveEntity(parts.front().entity_ref);
        CHECK_NEAR(Length(leech->Pos() - first->Pos()), std::min(leech->Radius(), first->Radius()) * 1.7f, .001);
    }
    target->Pos() = initial; target->m_vel = {300.f, 0.f};
    auto* caster = dynamic_cast<ISkillCasterMob*>(larva); CHECK(caster); if (!caster) return;
    CHECK(caster->TryCastSkill(0, target)); larva->OnTickConstraints(.05f);
    CHECK(Length(target->Pos() - initial) > 0.f);
    CHECK(target->m_vel.x < 300.f);
    const auto source_pos = leech->Pos();
    target->Pos() = source_pos + florrbt::Vector2f{target->Radius() + leech->Radius() * 3.f, 0.f};
    CHECK(caster->IsSkillBusy()); CHECK(!leech->IsSkillBusy());
    const float before = target->Health(); leech->OnTickActions(.1f); leech->OnTickConstraints(.05f);
    CHECK_NEAR(Length(leech->Pos() - source_pos), 0.f, .0001);
    CHECK_NEAR(target->Health(), before, .0001); CHECK(!leech->IsAttacking());
    CHECK(leech->Presentation().action == EEntityAnimation::Idle);
}

TEST(ExpansionLeechClingingHeadAndBodyDoNotPushHostAndRestoreCollisionAfterEscape)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 767);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* source = dynamic_cast<CExpansionMob*>(ExpansionSpawn(world, EMobType::Leech));
    auto* target = ExpansionSpawn(world, EMobType::Beetle); target->SetTeam(1);
    auto* other = ExpansionSpawn(world, EMobType::Beetle); other->SetTeam(1);
    CHECK(source->TryAttack(target)); CHECK(!source->CanPhysicallyCollideWith(target));
    CHECK(source->CanPhysicallyCollideWith(other));
    const auto& references = dynamic_cast<IMultiSegmentRootMob*>(source)->GetSegmentReferences();
    for (const auto& reference : references)
    {
        const auto* body = world.ResolveEntity(reference.entity_ref);
        CHECK(!body->CanPhysicallyCollideWith(target)); CHECK(body->CanPhysicallyCollideWith(other));
    }
    const auto stationary = target->Pos(); source->OnTickConstraints(.05f);
    CHECK_NEAR(Length(target->Pos() - stationary), 0.f, .0001);
    target->Pos() = source->Pos() + florrbt::Vector2f{target->Radius() + source->Radius() * 4.f, 0.f};
    source->OnTickConstraints(.05f); CHECK(!source->IsSkillBusy());
    CHECK(source->CanPhysicallyCollideWith(target));
    for (const auto& reference : references) CHECK(world.ResolveEntity(reference.entity_ref)->CanPhysicallyCollideWith(target));
}

TEST(ExpansionLeechFollowsMovingAndStationaryHostsWithoutChangingTheirMotion)
{
    RegisterExpansionFixtures();
    for (const auto type : {EMobType::Beetle, EMobType::Cactus})
    {
        CGameWorld world("data/maps/test.tmj", type == EMobType::Beetle ? 768 : 769);
        world.SetController(nullptr); world.ClearEntitiesForRestore();
        auto* source = dynamic_cast<CExpansionMob*>(ExpansionSpawn(world, EMobType::Leech));
        auto* target = ExpansionSpawn(world, type); target->SetTeam(1);
        target->Pos() = source->Pos() + florrbt::Vector2f{target->Radius() + source->Radius() * 1.1f, 0.f};
        target->m_vel = type == EMobType::Beetle ? florrbt::Vector2f{40.f, 8.f} : florrbt::Vector2f{};
        CHECK(source->TryAttack(target)); const auto initial = source->Pos();
        for (int step = 0; step < 10; ++step)
        {
            if (type == EMobType::Beetle) target->Pos() += target->m_vel * .05f;
            const auto host_position = target->Pos(), host_velocity = target->m_vel;
            const float before = Length(source->Pos() - target->Pos());
            source->OnTickConstraints(.05f);
            CHECK(source->IsSkillBusy()); CHECK(Length(source->Pos() - target->Pos()) < before);
            CHECK_NEAR(Length(target->Pos() - host_position), 0.f, .0001);
            CHECK_NEAR(Length(target->m_vel - host_velocity), 0.f, .0001);
        }
        CHECK(Length(source->Pos() - initial) > .1f);
    }
}

TEST(ExpansionLeechDrainPreservesFixedPulseTimingAcrossStepsAndRuntimeRestore)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 742);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* source = dynamic_cast<CExpansionMob*>(ExpansionSpawn(world, EMobType::Leech));
    auto* target = ExpansionSpawn(world, EMobType::Beetle); target->SetTeam(1); target->Health() = 10000.f;
    CHECK(source->TryCastSkill(0, target)); source->OnTickActions(game_config::server_fixed_dt * .5f);
    CHECK_NEAR(target->Health(), 10000.f, .0001);
    CJsonOwner data = MakeJsonObject(); CSnapshotWriter writer(data.get()); source->CaptureRuntimeSnapshot(writer);
    auto* restored = dynamic_cast<CExpansionMob*>(ExpansionSpawn(world, EMobType::Leech));
    std::string error; CHECK(restored->RestoreRuntimeSnapshot(CSnapshotReader(data.get()), 1, error));
    CHECK(restored->IsSkillBusy());
    restored->OnTickActions(game_config::server_fixed_dt * .5f);
    const float pulse_damage = source->GetFinalStats()->damage * std::max(1, game_config::entity_mob_mob_hits_per_tick) * .5f - target->CombatArmor(target->GetBaseStats()->armor);
    CHECK_NEAR(target->Health(), 10000.f - pulse_damage, .001);
    restored->OnWorldTransferCommitted(); CHECK(!restored->IsSkillBusy());
    const float before = target->Health(); restored->OnTickActions(1.f);
    CHECK_NEAR(target->Health(), before, .001);
}

TEST(ExpansionLeechPlayerControllerAttackStartsAndMaintainsTheGrab)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 739);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* source = dynamic_cast<CExpansionMob*>(ExpansionSpawn(world, EMobType::Leech));
    auto* target = ExpansionSpawn(world, EMobType::Beetle); target->SetTeam(1);
    auto control = std::make_unique<CPlayerController>(); auto* input = control.get();
    source->SetController(std::move(control));
    ClientOperate press; press.type = ClientOperate::Type::Chores; press.is_attacking = true;
    input->PushOperate(press); source->Tick(game_config::server_fixed_dt);
    CHECK(source->IsSkillBusy()); CHECK(source->IsAttacking()); CHECK(!source->IsMovementControlledBySkill());
    const float before = target->Health(); source->Tick(game_config::server_fixed_dt);
    CHECK(target->Health() < before);
    target->Pos() = source->Pos() + florrbt::Vector2f{target->Radius() + source->Radius() * 4.f, 0.f};
    const auto location = source->Pos(); source->Tick(game_config::server_fixed_dt);
    CHECK(!source->IsSkillBusy()); CHECK(!source->IsAttacking());
    CHECK_NEAR(Length(source->Pos() - location), 0.f, .001);
}

TEST(ExpansionLeechManualAttackGrabsEnemiesAndReleasesInvalidTargets)
{
    RegisterExpansionFixtures();
    for (int interruption = 0; interruption < 5; ++interruption)
    {
        CGameWorld world("data/maps/test.tmj", 743 + interruption), other("data/maps/test.tmj", 750 + interruption);
        world.SetController(nullptr); world.ClearEntitiesForRestore(); other.SetController(nullptr); other.ClearEntitiesForRestore();
        auto* source = dynamic_cast<CExpansionMob*>(ExpansionSpawn(world, EMobType::Leech)); source->SetController(nullptr);
        auto* target = ExpansionSpawn(world, EMobType::Beetle); target->SetTeam(1);
        auto* foreign = ExpansionSpawn(other, EMobType::Beetle); foreign->SetTeam(1);
        target->SetTeam(source->Team()); CHECK(!source->TryCastSkill(0, foreign));
        target->SetTeam(1); CHECK(source->TryAttackInDirection({1.f, 0.f}));
        CHECK(source->IsSkillBusy());
        switch (interruption)
        {
        case 0: target->SetTeam(source->Team()); break;
        case 1: target->MarkForDestroy(); break;
        case 2: target->AddState(std::make_unique<CDiggingState>(target, 10.f, ERarity::Common)); break;
        case 3: source->AddState(std::make_unique<CNullificationState>(source, 10.f, ERarity::Common)); break;
        case 4: source->Health() = 0.f; break;
        }
        const float before = target->Health(); source->OnTickActions(1.f); source->OnTickConstraints(.05f);
        CHECK(!source->IsSkillBusy()); CHECK(!source->IsAttacking()); CHECK_NEAR(target->Health(), before, .0001);
    }
}

TEST(ExpansionLeechLifestealRespectsArmorInvincibilityAntiHealAndOverkill)
{
    RegisterExpansionFixtures();
    for (int protection = 0; protection < 4; ++protection)
    {
        CGameWorld world("data/maps/test.tmj", 760 + protection); world.SetController(nullptr); world.ClearEntitiesForRestore();
        auto* source = dynamic_cast<CExpansionMob*>(ExpansionSpawn(world, EMobType::Leech)); source->Health() = 10.f;
        auto* target = ExpansionSpawn(world, EMobType::Beetle); target->SetTeam(1);
        const float pulse_damage = source->GetFinalStats()->damage * std::max(1, game_config::entity_mob_mob_hits_per_tick) * .5f - target->CombatArmor(target->GetBaseStats()->armor);
        if (protection == 0) target->AddState(std::make_unique<CInvincibleState>(target, 10.f, ERarity::Common));
        if (protection == 1) { auto stats = *target->GetBaseStats(); stats.armor = 100000.f; target->RestoreBaseStats(stats); }
        if (protection == 2) source->AddState(std::make_unique<CAntiHealState>(source, 10.f, ERarity::Common, 0.f));
        if (protection == 3) target->Health() = 5.f;
        const float before = target->Health(); CHECK(source->TryAttack(target)); source->OnTickActions(game_config::server_fixed_dt);
        CHECK_NEAR(target->Health(), before - (protection < 2 ? 0.f : protection == 2 ? pulse_damage : 5.f), .001);
        CHECK_NEAR(source->Health(), protection == 3 ? 15.f : 10.f, .001);
    }
}

TEST(ExpansionLeechDrainsSharedRootHealthAndHealsWhenBitingABodySegment)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 765);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* source = dynamic_cast<CExpansionMob*>(ExpansionSpawn(world, EMobType::Leech)); source->Health() = 10.f;
    auto* victim = ExpansionSpawn(world, EMobType::FireflyLarva); victim->SetTeam(1);
    const auto& references = dynamic_cast<IMultiSegmentRootMob*>(victim)->GetSegmentReferences(); CHECK(!references.empty()); if (references.empty()) return;
    auto* body = dynamic_cast<CMobBase*>(world.ResolveEntity(references.front().entity_ref)); CHECK(body); if (!body) return;
    body->SetTeam(1); body->Pos() = source->Pos();
    CHECK(source->TryAttack(body)); const float before = victim->Health(); source->OnTickActions(game_config::server_fixed_dt);
    CHECK(victim->Health() < before); CHECK_NEAR(source->Health() - 10.f, before - victim->Health(), .001);
}

TEST(ExpansionLeechBodyForwardsDamageExactlyOnceAndDoesNotDrop)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 702);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* root = ExpansionSpawn(world, EMobType::Leech);
    const auto& refs = dynamic_cast<IMultiSegmentRootMob*>(root)->GetSegmentReferences();
    CHECK(!refs.empty()); if (refs.empty()) return;
    auto* body = dynamic_cast<CMobBase*>(world.ResolveEntity(refs.front().entity_ref));
    const float before = root->Health(); body->TakeDamage(7.f, nullptr, EDamageType::True);
    CHECK_NEAR(root->Health(), before - 7.f, .0001f);
    CHECK(body->HasTag(EEntityTag::NoDefeatRewards)); CHECK(SharesMultiSegmentRootHealth(*body));
}

TEST(ExpansionNazarRuntimeSnapshotPreservesChargeLockAndExpensiveDisablesIt)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 703);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* mob = dynamic_cast<CExpansionMob*>(ExpansionSpawn(world, EMobType::NazarBeetle, ERarity::Super));
    mob->TakeDamage(100.f, nullptr, EDamageType::True);
    CHECK(mob->NazarCharges() == 2); CHECK(mob->NazarGuardRemaining() == .5f);
    CJsonOwner data = MakeJsonObject(); CSnapshotWriter writer(data.get()); mob->CaptureRuntimeSnapshot(writer);
    auto* restored = dynamic_cast<CExpansionMob*>(ExpansionSpawn(world, EMobType::NazarBeetle, ERarity::Super));
    std::string error; CHECK(restored->RestoreRuntimeSnapshot(CSnapshotReader(data.get()), 1, error));
    restored->TakeDamage(100.f, nullptr, EDamageType::True); CHECK(restored->NazarCharges() == 2);
    auto* expensive = dynamic_cast<CExpansionMob*>(ExpansionSpawn(world, EMobType::NazarBeetle, ERarity::Expensive));
    const float before = expensive->Health(); expensive->TakeDamage(10.f, nullptr, EDamageType::True);
    CHECK(expensive->Health() == before - 10.f); CHECK(expensive->NazarCharges() == 3); CHECK(expensive->NazarGuardRemaining() == 0.f);
}

TEST(ExpansionMantisArmorBreakAndMissileStateSurviveSnapshots)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 704);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* owner = ExpansionSpawn(world, EMobType::Mantis); owner->SetTeam(2);
    auto* target = ExpansionSpawn(world, EMobType::Beetle); target->SetTeam(1);
    CExpansionMissile shot(&world, owner->Pos(), 3.f, {1.f,0.f}, 50.f, 2.f, 2.5f, 5.f, owner, EExpansionMissileKind::Mantis, ERarity::Common);
    CMissile& base = shot; CHECK(base.ApplyHit(target)); CHECK_NEAR(target->CombatArmor(1.f), -3.f, .0001f);
    CJsonOwner data = MakeJsonObject(); CSnapshotWriter writer(data.get()); target->CaptureExpansionCombatSnapshot(writer);
    auto* restored = ExpansionSpawn(world, EMobType::Beetle); restored->RestoreExpansionCombatSnapshot(CSnapshotReader(data.get()));
    CHECK(restored->CombatArmor(1.f) == -3.f);
    restored->OnTickBegin(10.f); CHECK(restored->CombatArmor(1.f) == 1.f);
    CJsonOwner missile_data = MakeJsonObject(); CSnapshotWriter mw(missile_data.get()); shot.CaptureExpansionSnapshot(mw);
    CExpansionMissile other(&world, owner->Pos(), 3.f, {1.f,0.f}, 1.f, 1.f, 1.f, 5.f, owner, EExpansionMissileKind::Plain, ERarity::Common);
    std::string error; CHECK(other.RestoreExpansionSnapshot(CSnapshotReader(missile_data.get()), error));
    CHECK(other.Kind() == EExpansionMissileKind::Mantis);
}

TEST(ExpansionPharaohAndCrownUseSameBandageDeathLockDuration)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 705);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    for (auto rarity : {ERarity::Common, ERarity::Super, ERarity::Expensive})
    {
        auto* normal = ExpansionSpawn(world, EMobType::BandageBeetle, rarity);
        auto* pharaoh = ExpansionSpawn(world, EMobType::PharaohBeetle, rarity);
        normal->TakeDamage(normal->Health() * 2.f, nullptr, EDamageType::True);
        pharaoh->TakeDamage(pharaoh->Health() * 2.f, nullptr, EDamageType::True);
        const auto* a = normal->FindFirstState<CUndeadState>(); const auto* b = pharaoh->FindFirstState<CUndeadState>();
        CHECK(a && b); if (a && b) CHECK(a->m_timer == b->m_timer);
        auto summon = CreateDyingBandageBeetle(world, {1000.f,1000.f}, rarity, pharaoh->GetHandle());
        auto* inserted = static_cast<CMobBase*>(world.InsertEntity(std::move(summon)));
        CHECK(inserted->Health() == 1.f); CHECK(inserted->HasTag(EEntityTag::NoDefeatRewards));
        CHECK(inserted->HasState<CUndeadState>());
    }
}

TEST(ExpansionNativeStatsAndExpensiveHornetEligibilityStaySeparate)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 706);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* scorpion = ExpansionSpawn(world, EMobType::Scorpion);
    CHECK(scorpion->Health() == 100.f); CHECK(scorpion->GetBaseStats()->damage == 15.f);
    auto* expensive = ExpansionSpawn(world, EMobType::Scorpion, ERarity::Expensive);
    CHECK(expensive->GetRarity() == ERarity::Common);
    CHECK(expensive->IsExpensive());
    CHECK(expensive->NetworkRarity() == ERarity::Expensive);
    CHECK(expensive->GetBaseStats()->max_health == scorpion->GetBaseStats()->max_health);
    CHECK(expensive->GetBaseStats()->damage == scorpion->GetBaseStats()->damage);
    // 生命周期中修改：Expensive 标记清除，属性按新实际品质重建。
    expensive->SetRarity(ERarity::Super);
    CHECK(expensive->GetRarity() == ERarity::Super);
    CHECK(!expensive->IsExpensive());
    CHECK(expensive->GetBaseStats()->max_health > scorpion->GetBaseStats()->max_health);
    expensive->SetExpensiveRarity(ERarity::Eternal);
    CHECK(expensive->GetRarity() == ERarity::Eternal && expensive->IsExpensive());
    auto* flower = dynamic_cast<CFlower*>(ExpansionSpawn(world, EMobType::NormalFlower));
    auto expensive_petal = FindPetalPrototype(EPetalType::Basic)->m_factory(flower, 0, ERarity::Expensive);
    CHECK(expensive_petal && expensive_petal->GetRarity() == ERarity::Common && expensive_petal->IsExpensive());
    CHECK(expensive_petal && expensive_petal->NetworkRarity() == ERarity::Expensive);
    if (expensive_petal)
    {
        expensive_petal->SetRarity(ERarity::Rare);
        CHECK(expensive_petal->GetRarity() == ERarity::Rare && !expensive_petal->IsExpensive());
    }
    auto* cactus = ExpansionSpawn(world, EMobType::Cactus);
    CHECK(cactus->Health() >= 35.f && cactus->Health() <= 52.5f); CHECK(cactus->GetBaseStats()->damage == 35.f);
    auto* common_hornet = ExpansionSpawn(world, EMobType::Hornet);
    auto* expensive_hornet = ExpansionSpawn(world, EMobType::Hornet, ERarity::Expensive);
    CHECK(dynamic_cast<ISkillCasterMob*>(common_hornet)->GetSkillCount() == 1);
    CHECK(!dynamic_cast<ISkillCasterMob*>(common_hornet)->CanCastSkill(2));
    CHECK(dynamic_cast<ISkillCasterMob*>(expensive_hornet)->GetSkillCount() == 4);
    CHECK(dynamic_cast<ISkillCasterMob*>(expensive_hornet)->CanCastSkill(2));
}

TEST(ExpansionDiggerRemainsFriendlyAcrossPlayerTeamIds)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 707);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* digger = ExpansionSpawn(world, EMobType::Digger);
    auto* player = ExpansionSpawn(world, EMobType::PlayerFlower); player->SetTeam(99);
    CHECK(ShouldBlockDiggingDamage(digger, player, EDamageType::Normal));
    CHECK(ShouldBlockDiggingDamage(player, digger, EDamageType::Normal));
    player->SetTeam(0);
    CHECK(!ShouldBlockDiggingDamage(player, digger, EDamageType::Normal));
}

TEST(ExpansionPlayerHornetKeepsLegacyManualSkillsWithoutUnlockingCommonAI)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 710);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* npc = ExpansionSpawn(world, EMobType::Hornet);
    auto* npc_skills = dynamic_cast<ISkillCasterMob*>(npc);
    CHECK(npc_skills->GetSkillCount() == 1);
    CHECK(!npc_skills->TryCastSkill(2, nullptr));
    CHornetSkillActions npc_actions;
    CHECK(!npc_actions.TryStart(npc, 2, nullptr));

    auto* controlled = ExpansionSpawn(world, EMobType::Hornet);
    const float base_damage = controlled->GetBaseStats()->damage;
    controlled->SetController(std::make_unique<CPlayerController>());
    auto* skills = dynamic_cast<ISkillCasterMob*>(controlled);
    CHECK(skills->GetSkillCount() == 4);
    CHECK(skills->CanCastSkill(1)); CHECK(skills->CanCastSkill(2));
    CHECK(skills->TryCastSkill(2, nullptr)); CHECK(skills->IsSkillBusy());
    CHECK(controlled->GetRarity() == ERarity::Common);
    CHECK(controlled->GetBaseStats()->damage == base_damage);

    auto* summoner = ExpansionSpawn(world, EMobType::Hornet);
    summoner->SetController(std::make_unique<CPlayerController>());
    ExpansionSpawn(world, EMobType::PlayerFlower);
    const auto minimum = game_config::mob_hornet_skill1_min_nearby_players;
    game_config::mob_hornet_skill1_min_nearby_players = 0;
    CHECK(dynamic_cast<ISkillCasterMob*>(summoner)->TryCastSkill(1, nullptr));
    game_config::mob_hornet_skill1_min_nearby_players = minimum;
    CHECK(dynamic_cast<ISkillCasterMob*>(summoner)->IsSkillBusy());
}

TEST(ExpansionDeathLockCannotRestartAfterExpirationOrSnapshotRestore)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 708);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    for (const auto type : {EMobType::BandageBeetle, EMobType::PharaohBeetle})
    {
        auto* mob = ExpansionSpawn(world, type);
        mob->TakeDamage(mob->Health() * 2.f, nullptr, EDamageType::True);
        mob->OnTickBegin(0.f);
        auto* state = mob->FindFirstState<CUndeadState>(); CHECK(state != nullptr);
        if (!state) continue;
        state->m_timer = 0.f; mob->RemoveState(state, EStateApplyTiming::DamageProtection);
        CHECK(mob->IsMarkedForDes());
        mob->TakeDamage(1.f, nullptr, EDamageType::True);
        CHECK(mob->IsMarkedForDes()); CHECK(!mob->HasState<CUndeadState>());

        CJsonOwner data = MakeJsonObject(); CSnapshotWriter writer(data.get()); mob->CaptureRuntimeSnapshot(writer);
        auto* restored = ExpansionSpawn(world, type); std::string error;
        CHECK(restored->RestoreRuntimeSnapshot(CSnapshotReader(data.get()), 1, error));
        restored->TakeDamage(restored->Health() * 2.f, nullptr, EDamageType::True);
        CHECK(restored->IsMarkedForDes()); CHECK(!restored->HasState<CUndeadState>());
    }
    auto summon = CreateDyingBandageBeetle(world, {1000.f,1000.f}, ERarity::Common, {});
    auto* summoned = static_cast<CMobBase*>(world.InsertEntity(std::move(summon)));
    summoned->OnTickBegin(0.f);
    auto* state = summoned->FindFirstState<CUndeadState>(); CHECK(state != nullptr);
    if (state) { state->m_timer = 0.f; summoned->RemoveState(state, EStateApplyTiming::DamageProtection); }
    summoned->TakeDamage(1.f, nullptr, EDamageType::True);
    CHECK(summoned->IsMarkedForDes()); CHECK(!summoned->HasState<CUndeadState>());
}

TEST(ExpansionMeleeRejectsUnperceivableGhostCandidatesAndCurrentTargets)
{
    struct CProbe : CMeleeController
    { using CMeleeController::FindTargetCandidate; using CMeleeController::IsTargetUnavailable; };
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 709);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* attacker = ExpansionSpawn(world, EMobType::Beetle); attacker->SetTeam(2);
    auto* ghost = ExpansionSpawn(world, EMobType::Ghost); ghost->SetTeam(1);
    CProbe probe; float los_timer = 0.f;
    CHECK(!CanPerceiveGhost(attacker, ghost->GetRarity()));
    CHECK(probe.IsTargetUnavailable(attacker, ghost, 10000.f, 0.f, los_timer));
    CHECK(probe.FindTargetCandidate(attacker, 10000.f) == nullptr);
}

namespace
{
CMobBase* SpawnFireflySpinFixture(CGameWorld& world, ERarity rarity = ERarity::Eternal)
{
    auto* larva = ExpansionSpawn(world, EMobType::FireflyLarva, rarity);
    larva->SetTeam(2); larva->FacingAngle() = 0.f; larva->HasFacing() = true;
    auto stats = *larva->GetBaseStats();
    stats.horizon = larva->Radius() * 8.f; stats.max_velocity = 0.f; stats.acceleration = 0.f;
    larva->RestoreBaseStats(stats);
    AssembleMultiSegmentMob(*larva);
    const auto* root = dynamic_cast<IMultiSegmentRootMob*>(larva);
    CHECK(root && root->SegmentAssemblyState() == EMultiSegmentAssemblyState::Complete);
    if (root) for (const auto& reference : root->GetSegmentReferences())
    {
        auto* body = dynamic_cast<CMobBase*>(world.ResolveEntity(reference.entity_ref));
        CHECK(body); if (!body) continue;
        const float spacing = std::min(larva->Radius(), body->Radius()) *
                              game_config::mob_firefly_larva_segment_distance_radius_scale;
        body->Pos() = larva->Pos() - florrbt::Vector2f{spacing * reference.index, 0.f};
        body->PrevPos() = body->Pos(); body->FacingAngle() = 0.f; body->HasFacing() = true;
    }
    return larva;
}

CMobBase* SpawnFireflySpinTarget(CGameWorld& world, const CMobBase& larva,
                               florrbt::Vector2f offset, bool controlled = true, int team = 1)
{
    auto owned = CreateMob(EMobType::Beetle, &world, larva.Pos() + offset, ERarity::Common, false, false);
    CHECK(owned); if (!owned) return nullptr;
    owned->SetTeam(team); owned->Radius() = larva.Radius() * .1f;
    auto stats = *owned->GetBaseStats(); stats.max_health = 1.e8f;
    owned->RestoreBaseStats(stats); owned->Health() = stats.max_health;
    if (controlled) owned->SetController(std::make_unique<CPlayerController>());
    else owned->SetController(nullptr);
    return static_cast<CMobBase*>(world.InsertEntity(std::move(owned)));
}

std::vector<CMobBase*> FireflySpinBodies(CGameWorld& world, const CMobBase& larva)
{
    std::vector<CMobBase*> bodies;
    const auto* root = dynamic_cast<const IMultiSegmentRootMob*>(&larva);
    CHECK(root); if (!root) return bodies;
    for (const auto& reference : root->GetSegmentReferences())
    {
        auto* body = dynamic_cast<CMobBase*>(world.ResolveEntity(reference.entity_ref));
        CHECK(body); if (body) bodies.push_back(body);
    }
    return bodies;
}

float FireflyControllerSnapshotField(const IController& controller, std::string_view field)
{
    auto saved = MakeJsonObject(); CSnapshotWriter writer(saved.get());
    controller.CaptureSnapshot(writer);
    return CSnapshotReader(saved.get()).Float(field);
}

bool FireflyControllerIsSpinning(const IController& controller)
{
    return FireflyControllerSnapshotField(controller, "spin_remaining") > 0.f;
}
}

TEST(NativeFireflyLarvaSpinChecksEveryFiveSecondsAndRequiresStrictlyMoreThanThreeQuarters)
{
    RegisterExpansionFixtures();
    for (const int near_count : {3, 4})
    {
        CGameWorld world("data/maps/test.tmj", 740 + near_count);
        world.SetController(nullptr); world.ClearEntitiesForRestore();
        auto* larva = SpawnFireflySpinFixture(world);
        for (int player = 0; player < near_count; ++player)
            SpawnFireflySpinTarget(world, *larva, {larva->Radius() * 3.f, player * larva->Radius() * .1f});
        SpawnFireflySpinTarget(world, *larva, {larva->Radius() * 6.f, 0.f});
        auto* controller = larva->GetController();
        controller->OnActions(larva, 4.9f);
        CHECK(!FireflyControllerIsSpinning(*controller));
        controller->OnActions(larva, .1f);
        CHECK(FireflyControllerIsSpinning(*controller) == (near_count == 4));
        if (near_count == 4)
        {
            controller->OnTick(larva, 1.25f);
            CHECK(!FireflyControllerIsSpinning(*controller));
            controller->OnActions(larva, 4.9f);
            CHECK(!FireflyControllerIsSpinning(*controller));
            controller->OnActions(larva, .1f);
            CHECK(FireflyControllerIsSpinning(*controller));
        }
    }
}

TEST(NativeFireflyLarvaSpinIncludesTheFourRadiusBoundaryAndUsesExactlyItsHorizon)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 745);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* larva = SpawnFireflySpinFixture(world);
    SpawnFireflySpinTarget(world, *larva, {larva->Radius() * 4.f, 0.f});
    for (int player = 0; player < 4; ++player)
        SpawnFireflySpinTarget(world, *larva, {larva->Radius() * 12.f, player * larva->Radius()});
    auto* controller = larva->GetController();
    controller->OnActions(larva, 0.f);
    CHECK(!FireflyControllerIsSpinning(*controller));
    auto stats = *larva->GetBaseStats(); stats.horizon = larva->Radius() * 2.f;
    larva->RestoreBaseStats(stats);
    controller->OnActions(larva, 5.f);
    CHECK(!FireflyControllerIsSpinning(*controller));
    stats.horizon = larva->Radius() * 8.f; larva->RestoreBaseStats(stats);
    controller->OnActions(larva, 4.9f);
    CHECK(!FireflyControllerIsSpinning(*controller));
    controller->OnActions(larva, .1f);
    CHECK(FireflyControllerIsSpinning(*controller));
}

TEST(NativeFireflyLarvaSpinCountsLivingHostilePlayersInUnifiedWorld)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 746);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* larva = SpawnFireflySpinFixture(world);
    const florrbt::Vector2f near_offset{larva->Radius() * 3.f, 0.f};
    const florrbt::Vector2f far_offset{larva->Radius() * 6.f, 0.f};
    SpawnFireflySpinTarget(world, *larva, near_offset, false);
    SpawnFireflySpinTarget(world, *larva, near_offset, true, larva->Team());
    auto* dead = SpawnFireflySpinTarget(world, *larva, near_offset); dead->Health() = 0.f;
    auto* pallid = SpawnFireflySpinTarget(world, *larva, near_offset);
    pallid->RestorePlaneState(EWorldPlane::Pallid, {});
    CHECK(pallid->Plane() == larva->Plane());
    auto* removed = SpawnFireflySpinTarget(world, *larva, near_offset); removed->MarkForDestroy();
    auto* valid = SpawnFireflySpinTarget(world, *larva, far_offset);
    auto* controller = larva->GetController();
    controller->OnActions(larva, 5.f);
    CHECK(!FireflyControllerIsSpinning(*controller));
    SpawnFireflySpinTarget(world, *larva, near_offset);
    SpawnFireflySpinTarget(world, *larva, near_offset);
    controller->OnActions(larva, 5.f);
    CHECK(!FireflyControllerIsSpinning(*controller));
    SpawnFireflySpinTarget(world, *larva, near_offset);
    SpawnFireflySpinTarget(world, *larva, far_offset, false);
    SpawnFireflySpinTarget(world, *larva, far_offset, true, larva->Team());
    auto* far_dead = SpawnFireflySpinTarget(world, *larva, far_offset); far_dead->Health() = 0.f;
    auto* far_removed = SpawnFireflySpinTarget(world, *larva, far_offset); far_removed->MarkForDestroy();
    controller->OnActions(larva, 5.f);
    CHECK(FireflyControllerIsSpinning(*controller));
}

TEST(NativeFireflyLarvaControllerSpinStartsAtEternal)
{
    RegisterExpansionFixtures();
    for (const auto rarity : {ERarity::Super, ERarity::Eternal, ERarity::Primordial})
    {
        CGameWorld world("data/maps/test.tmj", 747);
        world.SetController(nullptr); world.ClearEntitiesForRestore();
        auto* larva = SpawnFireflySpinFixture(world, rarity);
        SpawnFireflySpinTarget(world, *larva, {larva->Radius() * 3.f, 0.f});
        larva->GetController()->OnActions(larva, 5.f);
        CHECK(FireflyControllerIsSpinning(*larva->GetController()) == (rarity != ERarity::Super));
    }
}

TEST(NativeFireflyLarvaControllerStopsChasingForOneRevolutionAndTheTailFollowsItsHead)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 749);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* larva = SpawnFireflySpinFixture(world);
    SpawnFireflySpinTarget(world, *larva, {larva->Radius() * 3.f, 0.f});
    auto bodies = FireflySpinBodies(world, *larva); CHECK(!bodies.empty()); if (bodies.empty()) return;
    const auto anchor = larva->Pos(); const auto tail_start = bodies.back()->Pos();
    auto* controller = larva->GetController();
    larva->m_vel = {larva->Radius() * 10.f, larva->Radius() * 5.f};
    controller->OnActions(larva, 5.f);
    CHECK(FireflyControllerIsSpinning(*controller)); CHECK_NEAR(LengthSq(larva->m_vel), 0.f, .001);
    for (int frame = 0; frame < 12; ++frame)
    {
        larva->m_vel = {larva->Radius() * 10.f, larva->Radius() * 5.f};
        larva->Tick(.05f);
        CHECK_NEAR(DistanceSq(larva->Pos(), anchor), 0.f, .001);
        CHECK_NEAR(LengthSq(larva->m_vel), 0.f, .001);
    }
    CHECK(FireflyControllerIsSpinning(*controller));
    CHECK(DistanceSq(bodies.back()->Pos(), tail_start) > larva->Radius() * larva->Radius() * .01f);
    const float angle = std::numbers::pi_v<float> * 2.f * .6f / 1.25f;
    CHECK_NEAR(larva->FacingAngle(), angle, .001);
    larva->Tick(.65f);
    CHECK(!FireflyControllerIsSpinning(*controller));
    CHECK_NEAR(DistanceSq(larva->Pos(), anchor), 0.f, .001);
    CHECK_NEAR(larva->FacingAngle(), std::numbers::pi_v<float> * 2.f, .001);
}

TEST(NativeFireflyLarvaControllerSnapshotPreservesItsTimerAndRemainingSpin)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 751);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* larva = SpawnFireflySpinFixture(world);
    SpawnFireflySpinTarget(world, *larva, {larva->Radius() * 3.f, 0.f});
    larva->GetController()->OnActions(larva, 4.f);
    auto saved = MakeJsonObject(); CSnapshotWriter writer(saved.get());
    larva->GetController()->CaptureSnapshot(writer);
    CFireflyLarvaController restored; std::string error;
    CHECK(restored.RestoreSnapshot(CSnapshotReader(saved.get()), larva->GetController()->SnapshotVersion(), error));
    restored.OnActions(larva, .9f); CHECK(!FireflyControllerIsSpinning(restored));
    restored.OnActions(larva, .1f); CHECK(FireflyControllerIsSpinning(restored));
    restored.OnTick(larva, .5f);
    auto spinning = MakeJsonObject(); CSnapshotWriter spinning_writer(spinning.get());
    restored.CaptureSnapshot(spinning_writer);
    CFireflyLarvaController resumed;
    CHECK(resumed.RestoreSnapshot(CSnapshotReader(spinning.get()), restored.SnapshotVersion(), error));
    CHECK(FireflyControllerIsSpinning(resumed));
    resumed.OnTick(larva, .75f);
    CHECK(!FireflyControllerIsSpinning(resumed));
    CHECK_NEAR(larva->FacingAngle(), std::numbers::pi_v<float> * 2.f, .001);
}

TEST(NativeFireflyLarvaControllerLegacySnapshotAndWorldChangeStartWithAFullCheckDelay)
{
    RegisterExpansionFixtures(); CGameWorld world("data/maps/test.tmj", 752);
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* larva = SpawnFireflySpinFixture(world);
    SpawnFireflySpinTarget(world, *larva, {larva->Radius() * 3.f, 0.f});
    auto legacy_data = MakeJsonObject(); CSnapshotWriter writer(legacy_data.get());
    CTestMeleeController legacy; legacy.CaptureSnapshot(writer);
    CFireflyLarvaController upgraded; std::string error;
    CHECK(upgraded.RestoreSnapshot(CSnapshotReader(legacy_data.get()), 1, error));
    CHECK(!FireflyControllerIsSpinning(upgraded));
    upgraded.OnActions(larva, 4.9f); CHECK(!FireflyControllerIsSpinning(upgraded));
    upgraded.OnActions(larva, .1f); CHECK(FireflyControllerIsSpinning(upgraded));
    upgraded.OnWorldChanged(larva);
    CHECK(!FireflyControllerIsSpinning(upgraded));
    upgraded.OnActions(larva, 4.9f); CHECK(!FireflyControllerIsSpinning(upgraded));
    upgraded.OnActions(larva, .1f); CHECK(FireflyControllerIsSpinning(upgraded));
}
