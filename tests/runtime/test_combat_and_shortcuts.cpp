#include "support/server_fixture.h"

using namespace runtime_test;

TEST(CombatStateBarrierKeepsTriggerDamageAndAllowsExplicitProtection)
{
    Session();
    struct CShieldOnHit final : CMob<SMobStats>
    {
        EStateApplyTiming timing = EStateApplyTiming::EventBoundary;
        bool visible_inside = false;
        explicit CShieldOnHit(CGameWorld& world) : CMob(&world, {1000.f, 1000.f}, 10.f, EMobType::Bee, ERarity::Common, {})
        { TickMode() = EEntityTickMode::Always; Health() = m_base_stats.max_health = m_final_stats.max_health = 100.f; }
        void OnTakeDamage(float damage, CEntity* attacker, EDamageType type) override
        {
            AddState(std::make_unique<CInvincibleState>(this, 1.f, ERarity::Common), timing);
            visible_inside = HasState<CInvincibleState>();
            CMob<SMobStats>::OnTakeDamage(damage, attacker, type);
        }
    };
    CGameWorld world("data/maps/test.tmj", 607); world.SetController(nullptr); world.ClearEntitiesForRestore();
    CServerTestAccess::ClearTestWalls(world);
    auto owned = std::make_unique<CShieldOnHit>(world); auto* mob = owned.get(); world.InsertEntity(std::move(owned));
    mob->TakeDamage(20.f, nullptr, EDamageType::Poison);
    CHECK(!mob->visible_inside && mob->HasState<CInvincibleState>()); CHECK_NEAR(mob->Health(), 80.f, 0.001);
    mob->Tick(0.05f); CHECK_NEAR(mob->Health(), 80.f, 0.001);
    for (auto* state : mob->FindStates<CInvincibleState>()) mob->RemoveState(state);
    mob->Health() = 1.f; mob->m_base_stats.damage = mob->m_final_stats.damage = 100.f; mob->SetTeam(1);
    auto peer = std::make_unique<CShieldOnHit>(world); peer->Health() = 1.f;
    peer->m_base_stats.damage = peer->m_final_stats.damage = 100.f; peer->SetTeam(2);
    const auto first_ref = mob->GetHandle(), second_ref = world.InsertEntity(std::move(peer))->GetHandle();
    world.Tick(0.05f);
    CHECK(!world.ResolveEntity(first_ref) && !world.ResolveEntity(second_ref));
    auto protected_actor = std::make_unique<CShieldOnHit>(world); auto* protected_mob = protected_actor.get();
    protected_mob->timing = EStateApplyTiming::DamageProtection; world.InsertEntity(std::move(protected_actor));
    protected_mob->TakeDamage(20.f, nullptr, EDamageType::Poison);
    CHECK(protected_mob->visible_inside); CHECK_NEAR(protected_mob->Health(), 100.f, 0.001);
}

TEST(StateConstructionIsPureAndMergingWaitsForTheEventBarrier)
{
    Session();
    CGameWorld world("data/maps/test.tmj", 608); world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* mob = Spawn(world, EMobType::Bee); mob->Health() = 100.f;
    mob->AddState(std::make_unique<CPoisonState>(mob, 1.f, 10.f, ERarity::Common, nullptr));
    auto* old = mob->FindFirstState<CPoisonState>(); CHECK(old); if (!old) return;
    const auto old_source = old->EffectSourceId();
    { auto discarded = std::make_unique<CPoisonState>(mob, 2.f, 20.f, ERarity::Rare, nullptr); }
    CHECK(mob->FindStateBySource(old_source) == old && old->m_timer == 1.f);
    { auto discarded = std::make_unique<CUndeadState>(mob, 1.f, ERarity::Common, -1); }
    CHECK(mob->Health() == 100.f && !mob->IsMarkedForDes());
    mob->AddState(std::make_unique<CPsionicConnectionState>(mob, 1.f, ERarity::Common));
    auto* psi = mob->FindFirstState<CPsionicConnectionState>(); CHECK(psi); if (!psi) return;
    { auto discarded = std::make_unique<CPsionicConnectionState>(mob, endless, ERarity::Super); }
    CHECK(psi->m_timer == 1.f && psi->m_rarity == ERarity::Common);
    {
        CCombatEventScope event(&world.CombatEvents());
        mob->AddState(std::make_unique<CPoisonState>(mob, 2.f, 20.f, ERarity::Rare, nullptr));
        mob->AddState(std::make_unique<CPsionicConnectionState>(mob, endless, ERarity::Super));
        CHECK(mob->FindStateBySource(old_source) == old && psi->m_timer == 1.f);
    }
    CHECK(!mob->FindStateBySource(old_source));
    CHECK(mob->FindFirstState<CPoisonState>()->GetBasicDmg() == 20.f);
    CHECK(psi->m_timer == endless && psi->m_rarity == ERarity::Super);
    auto prototype = CreateMob(EMobType::PlayerFlower, &world, {2000.f, 2000.f}, ERarity::Common);
    auto* flower = dynamic_cast<CMobBase*>(world.InsertEntity(std::move(prototype))); CHECK(flower); if (!flower) return;
    CHECK(!flower->GetStates().empty());
    for (const auto& state : flower->GetStates()) CHECK(state->ResolveOwner() == flower);
}

TEST(IndependentFlowerStatesSurviveLoadoutMaintenanceAndBansPublishAtBarrier)
{
    Session();
    CGameWorld world("data/maps/test.tmj", 609); world.SetController(nullptr); world.ClearEntitiesForRestore();
    SFlowerStats stats{}; stats.max_health = 100.f;
    auto owned = std::make_unique<CFlower>(&world, florrbt::Vector2f{1000.f, 1000.f}, 30.f, EMobType::MechaFlower, ERarity::Common, stats);
    auto* flower = owned.get(); world.InsertEntity(std::move(owned)); flower->SetTeam(5);
    flower->SetPetalSlotCapacity(2); flower->SetPetalSlotCount(2);
    flower->LoadPetalSlot(0, FindPetalPrototype(EPetalType::Nullification), ERarity::Common);
    flower->AddState(std::make_unique<CNullificationState>(flower, 0.1f, ERarity::Super));
    flower->AddState(std::make_unique<CCorruptionState>(flower, 0.1f, ERarity::Common));
    flower->Tick(0.05f);
    CHECK(flower->Team() == 0 && flower->FindStates<CNullificationState>().size() == 2);
    flower->ForceUnequipPetal(0); flower->Tick(0.05f);
    CHECK(flower->FindStates<CNullificationState>().size() == 1 && flower->Team() == 0);
    CHECK(!flower->FindFirstState<CNullificationState>()->IsRuleManaged());
    flower->Tick(0.05f);
    CHECK(!flower->HasState<CNullificationState>() && !flower->HasState<CCorruptionState>() && flower->Team() == 5);
    flower->LoadPetalSlot(0, FindPetalPrototype(EPetalType::Leaf), ERarity::Common);
    auto& slot = flower->GetSlots()[0]; slot.SpawnCopy(0, flower); auto* petal = slot.m_p_petals[0]; CHECK(petal);
    {
        CCombatEventScope event(&world.CombatEvents());
        flower->AddState(std::make_unique<CBanSlotState>(flower, 1.f, 0, ERarity::Common));
        CHECK(!slot.IsBanned() && slot.m_p_petals[0] == petal);
    }
    CHECK(slot.IsBanned() && slot.m_p_petals[0] == nullptr);
    CHECK(petal && petal->IsMarkedForDes() && petal->RemovalReason() == EEntityRemovalReason::OwnerRemoved);
}

TEST(BodyGeometryPublishesShortcutRestrictionsBeforeActionsAndDamagesOnce)
{
    Session();
    struct SRestoreFloat { float& value; float old; ~SRestoreFloat() { value = old; } } push{
        game_config::nonflower_mob_overlap_push_multiplier, game_config::nonflower_mob_overlap_push_multiplier};
    struct SRestoreInt { int& value; int old; ~SRestoreInt() { value = old; } } max_hits{
        game_config::entity_max_physical_hits_per_tick, game_config::entity_max_physical_hits_per_tick}, min_hits{
        game_config::entity_mob_mob_hits_per_tick, game_config::entity_mob_mob_hits_per_tick};
    game_config::nonflower_mob_overlap_push_multiplier = 1.f;
    game_config::entity_max_physical_hits_per_tick = game_config::entity_mob_mob_hits_per_tick = 1;
    struct CActor : CMob<SMobStats>
    {
        CActor(CGameWorld& world, florrbt::Vector2f pos, float radius) : CMob(&world, pos, radius, EMobType::Bee, ERarity::Common, {})
        {
            TickMode() = EEntityTickMode::Always;
            Health() = m_base_stats.max_health = m_final_stats.max_health = 1000.f;
            Mass() = m_base_stats.mass = m_final_stats.mass = 1.f;
        }
    };
    struct CPusher final : CActor
    {
        using CActor::CActor;
        bool IsCollisionPositionLocked() const override { return true; }
        bool CollidesWithWalls() const override { return false; }
    };
    struct CObserve final : IController
    {
        const CEntity* other = nullptr;
        bool shortcut = false;
        float damage = 0.f, other_health = 0.f;
        bool IsPlayerControlled() const override { return true; }
        void OnTick(CMobBase*, float) override {}
        void OnActions(CMobBase* mob, float) override
        { shortcut = mob->IsInShortcut(); damage = mob->GetFinalStats()->damage; other_health = other->Health(); }
        std::string_view SnapshotKey() const override { return "test.geometry_view"; }
    };
    for (bool reversed : {false, true})
    {
        CGameWorld world("data/maps/test.tmj", 606); world.SetController(nullptr); world.ClearEntitiesForRestore();
        CServerTestAccess::SetShortcutTestTerrain(world);
        auto owned = std::make_unique<CActor>(world, florrbt::Vector2f{1900.f, 1000.f}, 30.f);
        owned->m_base_stats.damage = 1.f; owned->m_final_stats.damage = 99.f; owned->SetTeam(1);
        auto pusher = std::make_unique<CPusher>(world, florrbt::Vector2f{1800.f, 1000.f}, 250.f); pusher->SetTeam(2);
        auto* actor = owned.get(); auto* obstacle = pusher.get();
        auto control = std::make_unique<CObserve>(); auto* observation = control.get(); control->other = obstacle;
        actor->SetController(std::move(control));
        if (reversed) { world.InsertEntity(std::move(pusher)); world.InsertEntity(std::move(owned)); }
        else { world.InsertEntity(std::move(owned)); world.InsertEntity(std::move(pusher)); }
        world.Tick(0.05f);
        CHECK(actor->IsInShortcut() && observation->shortcut);
        CHECK_NEAR(observation->damage, 1.f, 0.0001);
        CHECK_NEAR(observation->other_health, 1000.f, 0.0001);
        CHECK_NEAR(obstacle->Health(), 999.f, 0.0001);
        CHECK(world.GetLastActiveEntityCount() >= 2);
    }
}

TEST(NewbornEntitiesWaitUntilNextFrameForMovementAndContact)
{
    Session();
    struct CActor final : CMob<SMobStats>
    {
        int ticks = 0;
        CActor(CGameWorld& world, float damage) : CMob(&world, {1000.f, 1000.f}, 10.f, EMobType::Bee, ERarity::Common, {})
        {
            TickMode() = EEntityTickMode::Always;
            Health() = m_base_stats.max_health = m_final_stats.max_health = 100.f;
            m_base_stats.damage = m_final_stats.damage = damage;
        }
        void OnTickActions(float) override { ++ticks; }
    };
    struct CSpawner final : CEntity
    {
        SEntityHandle spawned;
        explicit CSpawner(CGameWorld& world) : CEntity(&world, 0, 0, 0, MakeEntityType(EEntityType::Effect, 0))
        { TickMode() = EEntityTickMode::Always; }
        bool CanCollide() const override { return false; }
        void OnTickActions(float) override
        {
            if (spawned.IsValid()) return;
            auto actor = std::make_unique<CActor>(*GameWorld(), 200.f); actor->SetTeam(2);
            spawned = GameWorld()->InsertEntity(std::move(actor))->GetHandle();
        }
    };
    CGameWorld world("data/maps/test.tmj", 603); world.SetController(nullptr); world.ClearEntitiesForRestore();
    CServerTestAccess::ClearTestWalls(world);
    auto target = std::make_unique<CActor>(world, 0.f); target->SetTeam(1);
    const auto victim = world.InsertEntity(std::move(target))->GetHandle();
    auto spawner = std::make_unique<CSpawner>(world); auto* source = spawner.get(); world.InsertEntity(std::move(spawner));
    world.Tick(0.05f);
    CHECK(world.ResolveEntity(victim) && world.ResolveEntity(victim)->Health() == 100.f);
    const auto* born = dynamic_cast<CActor*>(world.ResolveEntity(source->spawned));
    CHECK(born && born->ticks == 0);
    world.Tick(0.05f);
    CHECK(world.ResolveEntity(victim) == nullptr);
    born = dynamic_cast<CActor*>(world.ResolveEntity(source->spawned)); CHECK(born && born->ticks == 1);
}

TEST(PetalFrameDriverDoesNotDoubleAdvanceAfterDetachingAndNewCopiesWait)
{
    Session();
    struct CDetachingPetal final : CPetal
    {
        int ticks = 0;
        CDetachingPetal(CFlower& owner, const SPetalStats& stats) : CPetal(stats.radius, &owner, 0, stats, EPetalType::Basic)
        { InitializeRarity(ERarity::Common); }
        void OnTickActions(float dt) override
        {
            ++ticks; CPetal::OnTickActions(dt);
            SkipWorldTick() = false; m_detach_from_slot = true;
        }
    };
    CGameWorld world("data/maps/test.tmj", 604); world.SetController(nullptr); world.ClearEntitiesForRestore();
    CServerTestAccess::ClearTestWalls(world);
    SFlowerStats stats{}; stats.max_health = 100.f;
    auto owned = std::make_unique<CFlower>(&world, florrbt::Vector2f{1000.f, 1000.f}, 30.f, EMobType::MechaFlower, ERarity::Common, stats);
    owned->AllowSkipTick() = false; owned->SetPetalSlotCapacity(2); owned->SetPetalSlotCount(2);
    auto* flower = owned.get(); world.InsertEntity(std::move(owned));
    const auto* proto = FindPetalPrototype(EPetalType::Basic); CHECK(proto); if (!proto) return;
    flower->LoadPetalSlot(0, proto, ERarity::Common); flower->LoadPetalSlot(1, proto, ERarity::Common);
    auto custom = std::make_unique<CDetachingPetal>(*flower, proto->m_p_behavior->GetPetalStats(ERarity::Common));
    auto* detached = custom.get(); world.InsertEntity(std::move(custom));
    auto& slots = flower->GetSlots();
    CHECK(slots.size() >= 2 && !slots[0].m_p_petals.empty() && !slots[1].m_p_petals.empty());
    slots[0].m_p_petals[0] = detached; slots[0].m_reload_timers[0] = 0.f; slots[1].m_reload_timers[0] = 0.f;
    world.Tick(0.05f);
    CHECK(detached->ticks == 1 && slots[0].m_p_petals[0] == nullptr);
    auto* born = slots[1].m_p_petals[0]; CHECK(born); if (!born) return;
    CHECK_NEAR(born->m_lifetime, 0.f, 0.00001);
    world.Tick(0.05f);
    CHECK(detached->ticks == 2); CHECK_NEAR(born->m_lifetime, 0.05f, 0.00001);
}

TEST(ManualAttackInputSurvivesMobAnimationFlagsAndResetsExplicitly)
{
    Session();
    struct CActor final : CAttackableMob<SMobStats>
    {
        int attacks = 0;
        explicit CActor(CGameWorld& world) : CAttackableMob(&world, {1000.f, 1000.f}, 10.f, EMobType::Bee, ERarity::Common, {})
        { Health() = m_base_stats.max_health = m_final_stats.max_health = 100.f; }
        void OnTickActions(float) override { SetAttacking(false); }
        bool TryAttack(CEntity*) override { ++attacks; return true; }
    };
    CGameWorld world("data/maps/test.tmj", 605); world.SetController(nullptr); world.ClearEntitiesForRestore();
    CServerTestAccess::ClearTestWalls(world);
    auto actor = std::make_unique<CActor>(world); auto* mob = actor.get(); world.InsertEntity(std::move(actor));
    auto control = std::make_unique<CPlayerController>(); auto* input = control.get(); mob->SetController(std::move(control));
    ClientOperate press; press.type = ClientOperate::Type::Chores; press.is_attacking = true;
    input->PushOperate(press); mob->Tick(0.05f); CHECK(mob->attacks == 1);
    mob->Tick(0.05f); CHECK(mob->attacks == 2);
    input->ResetOperate(); mob->Tick(0.05f); CHECK(mob->attacks == 2);
}

TEST(AiActionEmissionUsesPostMovementPosition)
{
    Session();
    struct SRestoreInterval { float& value; float old; ~SRestoreInterval() { value = old; } };
    SRestoreInterval spider{game_config::mob_spider_web_interval, game_config::mob_spider_web_interval};
    SRestoreInterval bumble{game_config::mob_bumblebee_pollen_interval, game_config::mob_bumblebee_pollen_interval};
    game_config::mob_spider_web_interval = game_config::server_fixed_dt;
    game_config::mob_bumblebee_pollen_interval = game_config::server_fixed_dt;
    for (const auto type : {EMobType::Spider, EMobType::BumbleBee})
    {
        CGameWorld world("data/maps/test.tmj", 599); world.SetController(nullptr); world.ClearEntitiesForRestore();
        CServerTestAccess::ClearTestWalls(world);
        auto* mob = Spawn(world, type, ERarity::Legendary, {1000.f, 1000.f});
        auto* target = Spawn(world, EMobType::Bee, ERarity::Common, {1600.f, 1000.f});
        mob->SetTeam(1); target->SetTeam(2);
        const auto before = mob->Pos(); const auto count = world.GetEntityCount();
        mob->Tick(game_config::server_fixed_dt);
        CHECK(mob->Pos() != before);
        CHECK(world.GetEntityCount() == count + 1);
        world.ForEachEntity([&](const CEntity* entity) {
            if (entity != mob && entity != target) CHECK(entity->Pos() == mob->Pos());
        });
    }
}

TEST(PlayerSkillRequestsUsePostMovementPositionAndKeepTheirFullNewWindup)
{
    Session();
    class CSkillProbe final : public CSkillCasterMob<SMobStats>
    {
      public:
        int casts = 0;
        float windup = 0.f;
        bool die_during_actions = false;
        florrbt::Vector2f cast_position;
        explicit CSkillProbe(CGameWorld& world) : CSkillCasterMob(&world, {1000.f, 1000.f}, 10.f, EMobType::Bee, ERarity::Common, {})
        {
            Health() = m_base_stats.max_health = m_final_stats.max_health = 100.f;
            m_base_stats.max_velocity = m_final_stats.max_velocity = 100.f;
            m_base_stats.acceleration = m_final_stats.acceleration = 1000.f;
        }
        int GetSkillCount() const override { return 1; }
        bool CanCastSkill(int index) const override { return index == 0 && windup <= 0.f; }
        bool TryCastSkill(int index, CEntity*) override
        {
            if (!CanCastSkill(index)) return false;
            ++casts; cast_position = Pos(); windup = 0.5f; return true;
        }
        void OnTickActions(float dt) override
        {
            CSkillCasterMob<SMobStats>::OnTickActions(dt);
            windup = std::max(0.f, windup - dt);
            if (die_during_actions) Health() = 0.f;
        }
    };
    CGameWorld world("data/maps/test.tmj", 600); world.SetController(nullptr); world.ClearEntitiesForRestore();
    CServerTestAccess::ClearTestWalls(world);
    auto owned = std::make_unique<CSkillProbe>(world); auto* mob = owned.get(); world.InsertEntity(std::move(owned));
    auto controller = std::make_unique<CPlayerController>(); auto* input = controller.get(); mob->SetController(std::move(controller));
    ClientOperate movement; movement.type = ClientOperate::Type::Input;
    movement.move_y = static_cast<std::int8_t>(game_config::player_input_axis_max);
    ClientOperate skill; skill.type = ClientOperate::Type::Skill; skill.skill_index = 0;
    input->PushOperate(movement); input->PushOperate(skill);
    const auto before = mob->Pos(); mob->Tick(0.05f);
    CHECK(mob->casts == 1 && mob->cast_position == mob->Pos() && mob->Pos() != before);
    CHECK_NEAR(mob->windup, 0.5f, 0.00001);
    mob->Tick(0.05f); CHECK(mob->casts == 1); CHECK_NEAR(mob->windup, 0.45f, 0.00001);
    CServerTestAccess::SetShortcutTestTerrain(world);
    mob->Pos() = {2050.f, 1000.f}; mob->SynchronizeEnvironment();
    CHECK(mob->IsInShortcut()); mob->windup = 0.f; input->PushOperate(skill); mob->Tick(0.05f);
    CHECK(mob->casts == 2 && mob->IsInShortcut());
    mob->windup = 0.f; input->PushOperate(skill); input->ResetOperate(); mob->Tick(0.05f);
    CHECK(mob->casts == 2);
    mob->die_during_actions = true; input->PushOperate(skill); mob->Tick(0.05f);
    CHECK(mob->IsDead() && mob->casts == 2);
    mob->die_during_actions = false; mob->Health() = 100.f; mob->Tick(0.05f);
    CHECK(mob->casts == 2);
}

TEST(PoisonReplacementKeepsTheAlreadyScheduledContinuousDamage)
{
    Session();
    struct CAlwaysMob final : CMob<SMobStats>
    {
        CAlwaysMob(CGameWorld& world, florrbt::Vector2f position) : CMob(&world, position, 10.f, EMobType::Bee, ERarity::Common, {})
        { TickMode() = EEntityTickMode::Always; Health() = m_base_stats.max_health = m_final_stats.max_health = 100.f; }
    };
    struct CRefresh final : IController
    {
        SEntityHandle target;
        void OnTick(CMobBase*, float) override {}
        std::string_view SnapshotKey() const override { return "test.poison_refresh"; }
        void OnActions(CMobBase* owner, float) override
        {
            auto* victim = dynamic_cast<CMobBase*>(owner->GameWorld()->ResolveEntity(target));
            if (!victim) return;
            auto poison = std::make_unique<CPoisonState>(victim, 1.f, 20.f, ERarity::Common, owner);
            if (poison->IsValid()) victim->AddState(std::move(poison));
        }
    };
    for (bool reversed : {false, true})
    {
        CGameWorld world("data/maps/test.tmj", 602); world.SetController(nullptr); world.ClearEntitiesForRestore();
        CServerTestAccess::ClearTestWalls(world);
        auto a = std::make_unique<CAlwaysMob>(world, florrbt::Vector2f{500.f, 500.f});
        auto b = std::make_unique<CAlwaysMob>(world, florrbt::Vector2f{1000.f, 1000.f});
        auto* source = a.get(); auto* target = b.get();
        if (reversed) { world.InsertEntity(std::move(b)); world.InsertEntity(std::move(a)); }
        else { world.InsertEntity(std::move(a)); world.InsertEntity(std::move(b)); }
        auto refresh = std::make_unique<CRefresh>(); refresh->target = target->GetHandle(); source->SetController(std::move(refresh));
        target->AddState(std::make_unique<CPoisonState>(target, 1.f, 10.f, ERarity::Common, source));
        world.Tick(0.05f); CHECK_NEAR(target->Health(), 99.5f, 0.0001);
        world.Tick(0.05f); CHECK_NEAR(target->Health(), 98.5f, 0.0001);
        world.Tick(0.05f); CHECK_NEAR(target->Health(), 97.5f, 0.0001);
    }
}

TEST(StateFrameExpiresBeforeIntentAndDoesNotAgeNewEffectsByEntityOrder)
{
    Session();
    struct CAlwaysMob final : CMob<SMobStats>
    {
        CAlwaysMob(CGameWorld& world, florrbt::Vector2f position)
            : CMob(&world, position, 10.f, EMobType::Bee, ERarity::Common, {})
        {
            TickMode() = EEntityTickMode::Always;
            m_base_stats.max_health = m_final_stats.max_health = Health() = 100.f;
            m_base_stats.damage = m_final_stats.damage = 0.f;
        }
    };
    struct CProbeController final : IController
    {
        std::function<void(CMobBase*)> action;
        void OnTick(CMobBase* mob, float) override { action(mob); }
        std::string_view SnapshotKey() const override { return "test.state_frame"; }
    };
    for (bool reversed : {false, true})
    {
        CGameWorld world("data/maps/test.tmj", 601); world.SetController(nullptr); world.ClearEntitiesForRestore();
        CServerTestAccess::ClearTestWalls(world);
        auto first = std::make_unique<CAlwaysMob>(world, florrbt::Vector2f{500.f, 500.f});
        auto second = std::make_unique<CAlwaysMob>(world, florrbt::Vector2f{1000.f, 1000.f});
        auto* source = first.get(); auto* target = second.get();
        if (reversed) { world.InsertEntity(std::move(second)); world.InsertEntity(std::move(first)); }
        else { world.InsertEntity(std::move(first)); world.InsertEntity(std::move(second)); }
        source->AddState(std::make_unique<CInvincibleState>(source, 0.f, ERarity::Common));
        target->AddState(std::make_unique<CInvincibleState>(target, 0.01f, ERarity::Common));
        bool emitted = false;
        auto controller = std::make_unique<CProbeController>();
        controller->action = [&](CMobBase* mob) {
            CHECK(!mob->HasState<CInvincibleState>());
            if (emitted) return;
            emitted = true;
            target->AddState(std::make_unique<CPoisonState>(target, 0.02f, 20.f, ERarity::Common, source));
        };
        source->SetController(std::move(controller));
        world.Tick(0.05f);
        CHECK(emitted && target->HasState<CInvincibleState>());
        const auto* poison = target->FindFirstState<CPoisonState>();
        CHECK(poison); if (!poison) continue;
        CHECK_NEAR(poison->m_timer, 0.02, 0.00001);
        CHECK_NEAR(target->Health(), 100.f, 0.0001);
        world.Tick(0.05f);
        CHECK(!target->HasState<CInvincibleState>());
        CHECK_NEAR(target->Health(), 99.6f, 0.0001);
        poison = target->FindFirstState<CPoisonState>();
        CHECK(poison && poison->m_timer == 0.f);
        world.Tick(0.05f);
        CHECK(!target->HasState<CPoisonState>());
        CHECK_NEAR(target->Health(), 99.6f, 0.0001);
    }
}

TEST(ShortcutDiggingOverlapAndSweptCrossingReloadOnlyAfterLastRestriction)
{
    CServerTestAccess fixture;
    auto& world = fixture.World(); CServerTestAccess::SetShortcutTestTerrain(world);
    auto* flower = dynamic_cast<CFlower*>(fixture.Player(world)->GetEntity());
    flower->LoadPetalSlot(0, FindPetalPrototype(EPetalType::Leaf), ERarity::Common);
    auto& slot = flower->GetSlots()[0]; slot.SpawnCopy(0, flower);
    flower->Pos() = {2050, 1000}; flower->SynchronizeEnvironment();
    flower->AddState(std::make_unique<CDiggingState>(flower, 0.2f, ERarity::Common));
    flower->RefreshPetalSuppression();
    const auto timers = slot.m_reload_timers;
    flower->TickStates(0.3f);
    CHECK(flower->HasState<CDiggingState>());
    flower->BeginStateTick();
    CHECK(!flower->HasState<CDiggingState>() && flower->ArePetalsSuppressed());
    CHECK(slot.m_reload_timers == timers);
    flower->Pos() = {2200, 1000}; flower->SynchronizeEnvironment();
    CHECK(!flower->ArePetalsSuppressed() && slot.m_reload_timers[0] > 0.f);
    slot.SpawnCopy(0, flower);
    CHECK(slot.m_p_petals[0] != nullptr);
    flower->SynchronizeEnvironment(florrbt::Vector2f{1900, 1000});
    CHECK(!flower->IsInShortcut() && slot.m_p_petals[0] == nullptr);
    CHECK(slot.m_reload_timers[0] == slot.m_reload_durations[0]);
    flower->Pos() = {2050, 1000}; flower->SynchronizeEnvironment();
    flower->AddState(std::make_unique<CDiggingState>(flower, 0.2f, ERarity::Common));
    flower->RefreshPetalSuppression();
    flower->Pos() = {2200, 1000}; flower->SynchronizeEnvironment();
    CHECK(flower->ArePetalsSuppressed());
    flower->BeginStateTick();
    flower->TickStates(0.3f);
    CHECK(flower->ArePetalsSuppressed());
    flower->BeginStateTick();
    CHECK(!flower->ArePetalsSuppressed() && slot.m_reload_timers[0] > 0.f);
}

TEST(ShortcutKeepsPlayerControlledMobSkillsAvailable)
{
    CServerTestAccess fixture;
    auto& world = fixture.World(); CServerTestAccess::SetShortcutTestTerrain(world);
    auto* hornet = Spawn(world, EMobType::Hornet, ERarity::Common, {2050, 1000});
    hornet->SetController(std::make_unique<CPlayerController>());
    hornet->Tick(0.f);
    CHECK(hornet->IsInShortcut());
    auto* skills = dynamic_cast<ISkillCasterMob*>(hornet);
    CHECK(skills != nullptr); if (!skills) return;
    CHECK(skills->TryCastSkill(2, nullptr));
    CHECK(skills->IsSkillBusy());
}

TEST(ShortcutFootprintDoesNotOscillateAndControlLossEvacuatesTheBody)
{
    CServerTestAccess fixture;
    auto& world = fixture.World(); CServerTestAccess::SetShortcutTestTerrain(world);
    auto* flower = dynamic_cast<CPlayerFlower*>(fixture.Player(world)->GetEntity());
    flower->Radius() = 80.f; flower->Pos() = {1950, 1000}; flower->SynchronizeEnvironment();
    CHECK(flower->IsInShortcut());
    flower->Radius() = 18.f; flower->SynchronizeEnvironment();
    CHECK(flower->IsInShortcut() && flower->ShortcutProbeRadius() == 80.f);
    flower->Pos() = {1890, 1000}; flower->SynchronizeEnvironment();
    CHECK(!flower->IsInShortcut() && flower->ShortcutProbeRadius() == 0.f);
    flower->Pos() = {2050, 1000}; flower->SynchronizeEnvironment();
    flower->SetController(nullptr);
    CHECK(!flower->IsInShortcut());
    CHECK(!world.CircleBlockedByWall(flower->Pos(), flower->WallCollisionRadius()));
}

TEST(ShortcutBlockedMovementDoesNotTriggerAndLateDisplacementsDoNotDoubleReload)
{
    class CMotionController final : public IController
    {
      public:
        void OnTick(CMobBase*, float) override {}
        bool IsPlayerControlled() const override { return true; }
        std::string_view SnapshotKey() const override { return "test.motion"; }
    };
    CServerTestAccess fixture;
    auto& world = fixture.World(); CServerTestAccess::SetShortcutTestTerrain(world);
    auto* flower = dynamic_cast<CFlower*>(fixture.Player(world)->GetEntity());
    flower->SetController(std::make_unique<CMotionController>());
    flower->LoadPetalSlot(0, FindPetalPrototype(EPetalType::Leaf), ERarity::Common);
    auto& slot = flower->GetSlots()[0]; slot.SpawnCopy(0, flower);
    flower->Pos() = {2550, 1000}; flower->m_vel = {-1000, 0};
    world.Tick(0.5f);
    CHECK(flower->Pos().x > 2500.f && !flower->IsInShortcut());
    CHECK(slot.m_p_petals[0] != nullptr && !flower->HasPendingPetalReload());
    flower->Pos() = {1900, 1000}; flower->SynchronizeEnvironment();
    flower->Pos() = {2200, 1000}; flower->SynchronizeEnvironmentAfterDisplacement();
    CHECK(!flower->IsInShortcut() && slot.m_p_petals[0] == nullptr && slot.m_reload_timers[0] > 0.f);
    slot.Tick(0.1f, flower); const auto timers = slot.m_reload_timers;
    flower->SynchronizeEnvironmentAfterDisplacement();
    CHECK(slot.m_reload_timers == timers);
}

TEST(ShortcutTransferRollbackKeepsRestrictionsAndCommitResumesOnce)
{
    CServerTestAccess fixture;
    auto& source = fixture.World(); CServerTestAccess::SetShortcutTestTerrain(source);
    auto* target = fixture.server.GetWorldModule()->CreateWorld("data/maps/test.tmj", world_controller_keys::open);
    CHECK(target != nullptr); if (!target) return;
    auto* player = fixture.Player(source);
    auto* flower = dynamic_cast<CFlower*>(player->GetEntity());
    flower->LoadPetalSlot(0, FindPetalPrototype(EPetalType::Leaf), ERarity::Common);
    flower->Pos() = {2050, 1000}; flower->SynchronizeEnvironment();
    const auto timers = flower->GetSlots()[0].m_reload_timers;
    CServerTestAccess::FailTransferAfter(source, 1);
    CHECK(!source.TransferPlayerEntityToWorld(*player, *target, florrbt::Vector2f{1000, 1000}));
    CHECK(flower->GameWorld() == &source && flower->IsInShortcut());
    CHECK(flower->GetSlots()[0].m_reload_timers == timers);
    CServerTestAccess::FailTransferAfter(source, -1);
    CHECK(source.TransferPlayerEntityToWorld(*player, *target, florrbt::Vector2f{1000, 1000}));
    CHECK(flower->GameWorld() == target && !flower->IsInShortcut() && !flower->ArePetalsSuppressed());
    const auto& slot = flower->GetSlots()[0];
    CHECK(slot.m_reload_timers[0] > 0.f && slot.m_reload_timers[0] == slot.m_reload_durations[0]);
}

TEST(ShortcutSnapshotRestoresSuspensionWithoutReloadingOrLosingPoison)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    auto* player = fixture.Player(world);
    auto* flower = dynamic_cast<CFlower*>(player->GetEntity());
    const auto& walls = world.GetMap()->walls;
    const auto found = std::find_if(walls.begin(), walls.end(), [&](const auto& wall) {
        return wall.category == EWallQuery::Shortcut &&
            world.CircleBlockedByWall({wall.center.x, wall.center.y}, 0.f, EWallQuery::Shortcut);
    });
    CHECK(found != walls.end()); if (found == walls.end()) return;
    flower->LoadPetalSlot(0, FindPetalPrototype(EPetalType::Leaf), ERarity::Common);
    flower->Pos() = {found->center.x, found->center.y}; flower->SynchronizeEnvironment();
    flower->AddState(std::make_unique<CPoisonState>(flower, 8.f, 1.f, ERarity::Common, nullptr));
    const auto reference = flower->GetHandle();
    const auto timers = flower->GetSlots()[0].m_reload_timers;
    const auto path = Session().directory / "shortcut.json";
    std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    flower = dynamic_cast<CFlower*>(world.ResolveEntity(reference));
    CHECK(flower != nullptr); if (!flower) return;
    CHECK(flower->IsInShortcut() && flower->ArePetalsSuppressed() && flower->HasPendingPetalReload());
    CHECK(flower->GetSlots()[0].m_reload_timers == timers);
    CHECK(flower->FindFirstState<CPoisonState>() && flower->FindFirstState<CPoisonState>()->m_timer == 8.f);
    flower->Tick(0.1f);
    CHECK(flower->GetSlots()[0].m_reload_timers == timers);
}
