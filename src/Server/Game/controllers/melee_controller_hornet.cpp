#include "melee_controller_internal.h"

using namespace melee_controller_detail;

void CHornetSkillActions::BeginTick(CMobBase* mob, float dt)
{
    TickCarried(mob, dt);
    if (!mob || mob->IsDead() || mob->IsMarkedForDes()) FinishCurrentAction(mob);
    if (m_state == EState::Skill3Charge && !GetCarried(mob)) FinishCurrentAction(mob);
}

bool CHornetSkillActions::TickMotion(CMobBase* mob, float dt)
{
    if (!mob || !mob->GameWorld() || mob->IsDead() || mob->IsMarkedForDes()) return false;
    switch (m_state)
    {
    case EState::Skill1Windup:
    case EState::Skill2Windup:
        mob->m_vel *= game_config::mob_stop_damping;
        return true;
    case EState::Skill2Dash: {
        // 按当前半径重建轨道，并消除外部位移造成的中心漂移。
        m_skill2_orbit_radius = ComputeHornetSkill2OrbitRadius(*mob);
        const SMobStats* stats = mob->GetFinalStats();
        float speed = stats
                          ? stats->max_velocity * game_config::mob_hornet_skill2_move_speed_multiplier
                          : game_config::mob_hornet_max_velocity * game_config::mob_hornet_skill2_move_speed_multiplier;
        speed *= GetMobMovementSpeedMultiplier(mob);
        float angular_speed = HornetSkill2AngularSpeed(speed, m_skill2_orbit_radius);
        float step = std::min(m_skill2_remaining_angle, angular_speed * dt);
        florrbt::Vector2f current_radial = { std::cos(m_skill2_orbit_angle), std::sin(m_skill2_orbit_angle) };
        florrbt::Vector2f expected_pos = m_skill2_orbit_center + current_radial * m_skill2_orbit_radius;
        florrbt::Vector2f drift = mob->Pos() - expected_pos;
        if (LengthSq(drift) > game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
            m_skill2_orbit_center += drift;

        m_skill2_orbit_angle += m_skill2_orbit_dir * step;
        m_skill2_remaining_angle = std::max(0.f, m_skill2_remaining_angle - step);

        florrbt::Vector2f radial = { std::cos(m_skill2_orbit_angle), std::sin(m_skill2_orbit_angle) };
        m_skill2_tangent_dir = { -radial.y * m_skill2_orbit_dir, radial.x * m_skill2_orbit_dir };
        florrbt::Vector2f target_pos = m_skill2_orbit_center + radial * m_skill2_orbit_radius;
        float safe_dt = std::max(game_config::entity_collision_epsilon, dt);
        mob->m_vel = (target_pos - mob->Pos()) / safe_dt;
        mob->FacingAngle() = std::atan2(m_skill2_tangent_dir.y, m_skill2_tangent_dir.x);
        mob->HasFacing() = true;

        return true;
    }
    case EState::Skill2Pause:
        mob->m_vel = {};
        return true;
    case EState::Skill3Charge: return true;
    default: return false;
    }
}

void CHornetSkillActions::Constrain(CMobBase* mob)
{
    if (!mob || m_state != EState::Skill3Charge || mob->IsDead() || mob->IsMarkedForDes()) return;
    auto* captured = dynamic_cast<CMobBase*>(GetCarried(mob));
    if (!captured || captured->IsDead() || captured->IsMarkedForDes()) return;
    florrbt::Vector2f mount_dir = { std::cos(mob->FacingAngle()), std::sin(mob->FacingAngle()) };
    if (LengthSq(mount_dir) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        mount_dir = { -m_skill3_launch_direction.x, -m_skill3_launch_direction.y };
    else
        mount_dir = NormalizeOrZero(mount_dir);
    if (LengthSq(mount_dir) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        mount_dir = { 1.f, 0.f };

    // 施法者背对目标，将捕获者固定在背部。
    const florrbt::Vector2f back_dir = -mount_dir;
    m_skill3_launch_pos = mob->Pos() + back_dir * (mob->Radius() * game_config::mob_hornet_missile_attach_offset);
    captured->Pos() = m_skill3_launch_pos;
    captured->PrevPos() = m_skill3_launch_pos;
    captured->m_vel = { 0.f, 0.f };
    captured->FacingAngle() = std::atan2(mount_dir.y, mount_dir.x);
    captured->HasFacing() = true;
}

void CHornetSkillActions::TickActions(CMobBase* mob, float dt)
{
    if (!mob || !mob->GameWorld()) return;
    if (mob->IsDead() || mob->IsMarkedForDes()) { FinishCurrentAction(mob); return; }
    switch (m_state)
    {
    case EState::Skill1Windup:
        m_state_timer = std::max(0.f, m_state_timer - dt);
        if (m_state_timer <= 0.f)
        {
            PerformSkill1(mob);
            mob->BeginPresentation(EEntityAnimation::Summon, .5f, mob->FacingAngle());
            FinishCurrentAction(mob);
        }
        return;
    case EState::Skill2Windup:
        m_state_timer = std::max(0.f, m_state_timer - dt);
        if (m_state_timer <= 0.f)
        {
            const SMobStats* stats = mob->GetFinalStats();
            float speed =
                stats ? stats->max_velocity * game_config::mob_hornet_skill2_move_speed_multiplier
                      : game_config::mob_hornet_max_velocity * game_config::mob_hornet_skill2_move_speed_multiplier;
            speed *= GetMobMovementSpeedMultiplier(mob);
            float base_angle = mob->HasFacing() ? mob->FacingAngle() : 0.f;
            florrbt::Vector2f forward = { std::cos(base_angle), std::sin(base_angle) };
            if (LengthSq(forward) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
                forward = { 1.f, 0.f };
            florrbt::Vector2f left = { -forward.y, forward.x };
            float side = CheckChance(0.5) ? -1.f : 1.f;
            m_skill2_orbit_radius = ComputeHornetSkill2OrbitRadius(*mob);
            m_skill2_orbit_center = mob->Pos() + left * (side * m_skill2_orbit_radius);
            m_skill2_orbit_angle =
                std::atan2(mob->Pos().y - m_skill2_orbit_center.y, mob->Pos().x - m_skill2_orbit_center.x);
            m_skill2_orbit_dir = side;
            m_skill2_remaining_angle = game_config::pi * game_config::mob_hornet_skill2_arc_pi_multiplier;
            m_skill2_tangent_dir = { -std::sin(m_skill2_orbit_angle) * m_skill2_orbit_dir,
                                     std::cos(m_skill2_orbit_angle) * m_skill2_orbit_dir };
            mob->m_vel = { 0.f, 0.f };
            mob->FacingAngle() = std::atan2(m_skill2_tangent_dir.y, m_skill2_tangent_dir.x);
            mob->HasFacing() = true;
            m_state = EState::Skill2Dash;
            float angular_speed = HornetSkill2AngularSpeed(speed, m_skill2_orbit_radius);
            m_state_timer = m_skill2_remaining_angle / std::max(game_config::entity_collision_epsilon, angular_speed);
            m_action_timer = m_state_timer;
            mob->BeginPresentation(EEntityAnimation::Attack, m_state_timer, mob->FacingAngle(), 2);
            m_fire_timer = 0.f;
        }
        return;
    case EState::Skill2Dash: {
        m_fire_timer -= dt;
        while (m_fire_timer <= 0.f && m_skill2_remaining_angle > 0.f)
        {
            FireSkill2Missile(mob, mob->Pos());
            m_fire_timer += std::max(game_config::server_fixed_dt, game_config::mob_hornet_skill2_missile_interval);
        }

        if (m_skill2_remaining_angle <= 0.f)
        {
            m_state = EState::Skill2Pause;
            m_state_timer = std::max(0.f, game_config::mob_hornet_skill2_pause_time);
            mob->BeginPresentation(EEntityAnimation::Recover, m_state_timer, mob->FacingAngle());
        } else
        {
            m_state_timer = std::max(0.f, m_state_timer - dt);
        }
    }
        return;
    case EState::Skill2Pause:
        m_state_timer = std::max(0.f, m_state_timer - dt);
        if (m_state_timer <= 0.f) FinishCurrentAction(mob);
        return;
    case EState::Skill3Charge: {
        CGameWorld* world = mob->GameWorld();
        CEntity* target = world ? world->ResolveEntity(m_skill3_target_ref) : nullptr;
        auto* captured = dynamic_cast<CMobBase*>(GetCarried(mob));
        if (!target || target->IsMarkedForDes() || target->IsDead())
        {
            FinishCurrentAction(mob);
            return;
        }
        if (!captured || captured->IsMarkedForDes() || captured->IsDead())
        {
            FinishCurrentAction(mob);
            return;
        }
        const SMobStats* mob_stats = mob->GetFinalStats();
        if (!mob_stats ||
            IsCurrentMeleeTargetUnavailable(mob, target, unlimited_target_search_range, dt, m_target_los_check_timer))
        {
            FinishCurrentAction(mob);
            return;
        }

        const florrbt::Vector2f back_dir{-std::cos(mob->FacingAngle()), -std::sin(mob->FacingAngle())};

        m_state_timer = std::max(0.f, m_state_timer - dt);
        if (m_state_timer <= 0.f)
        {
            florrbt::Vector2f direction = NormalizeOrZero(m_skill3_launch_direction);
            if (LengthSq(direction) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
                direction = back_dir;

            const SMobStats* stats = captured->GetFinalStats();
            float launch_speed = (stats ? stats->max_velocity : game_config::mob_hornet_max_velocity) *
                                 game_config::mob_hornet_skill3_launch_speed_multiplier;
            captured->m_vel = direction * launch_speed;
            captured->FacingAngle() = std::atan2(direction.y, direction.x);
            captured->HasFacing() = true;
            FinishCurrentAction(mob);
        }
    }
        return;
    case EState::Idle:
    default:
        break;
    }

    return;
}

void CSpecialHornetController::OnTick(CMobBase* mob, float dt)
{
    if (!mob || !mob->GameWorld() || mob->IsMovementControlledBySkill()) return;
    TickMovementAndTarget(mob, dt);
}

void CSpecialHornetController::OnActions(CMobBase* mob, float)
{
    if (!mob || !mob->GameWorld() || mob->IsDead() || mob->IsMarkedForDes() || mob->IsMovementControlledBySkill()) return;
    if (auto* caster = dynamic_cast<ISkillCasterMob*>(mob); caster && caster->IsSkillBusy()) return;

    CEntity* target = ResolveTarget(mob);
    if (!target || target->IsMarkedForDes() || target->IsDead()) return;

    float missile_range = HornetMissileSpeed(mob->GetRarity()) * game_config::default_missile_lifetime;
    if (TargetEdgeDistanceSq(mob, target) >
        missile_range * missile_range * game_config::mob_hornet_missile_close_range_squared_multiplier)
        return;

    auto* skill_caster = dynamic_cast<ISkillCasterMob*>(mob);
    if (!skill_caster) return;
    if (!skill_caster->CanCastSkill(0)) return;

    const int phase_skill = m_cycle_phase == 0 ? 1 : 2;
    bool phase_skill_attempted = false;
    if (m_cycle_attack_count >= std::max(1, game_config::mob_hornet_skill_cycle_attacks))
    {
        phase_skill_attempted = true;
        bool started = skill_caster->TryCastSkill(phase_skill, target);
        if (started)
        {
            m_cycle_attack_count = 0;
            m_cycle_phase = 1 - m_cycle_phase;
            return;
        }
    }

    if (!phase_skill_attempted && CheckChance(game_config::mob_hornet_skill3_cast_chance) && skill_caster->TryCastSkill(3, target))
    {
        ++m_cycle_attack_count;
        return;
    }

    bool fired = false;
    if (mob->CanUseSkillTier(ERarity::Eternal))
    {
        auto* hornet = dynamic_cast<IHornetMob*>(mob);
        if (hornet)
        {
            florrbt::Vector2f aim_direction = { 0.f, 0.f };
            const float missile_speed = HornetMissileSpeed(mob->GetRarity());
            const float missile_radius =
                game_config::mob_hornet_missile_radius *
                (mob->Radius() / std::max(game_config::entity_collision_epsilon, game_config::mob_hornet_radius));
            if (FindBestHornetAimDirection(mob, missile_radius, missile_speed, game_config::default_missile_lifetime,
                                            aim_direction))
                fired = hornet->TryCastMissileInDirection(aim_direction);
        }
    }
    if (!fired) if(auto* attackable=dynamic_cast<IAttackableMob*>(mob))fired=attackable->TryAttack(target);
    if (fired)
    {
        if (phase_skill_attempted)
        {
            m_cycle_attack_count = 0;
            m_cycle_phase = 1 - m_cycle_phase;
        } else
        {
            ++m_cycle_attack_count;
        }
    }
}

void CSpecialHornetController::TickMovementAndTarget(CMobBase* mob, float dt)
{
    if (!mob || !mob->GameWorld()) return;

    const SMobStats* stats = mob->GetFinalStats();
    if (!stats) return;

    m_change_target_count += dt;
    CEntity* target = ResolveTarget(mob);

    const float target_search_range = EffectiveTargetSearchRange(mob, stats->horizon);
    bool target_invalid =
        target && IsCurrentMeleeTargetUnavailable(mob, target, target_search_range, dt, m_target_los_check_timer);
    if (target_invalid)
    {
        LoseTarget(mob);
        target = nullptr;
    }
    if (TryAcquireHoneyTarget(mob, stats->horizon))
    {
        target = ResolveTarget(mob);
        target_invalid = false;
    }
    bool reached_random_target = !target && ReachedOrStalledRandomTarget(mob, dt);
    if (!target && m_has_random_target_pos && !reached_random_target && TryAcquireWanderTarget(mob, stats->horizon))
        target = ResolveTarget(mob);

    const bool switch_random_target =
        !target && !reached_random_target && ShouldSwitchRandomWanderTarget(dt);

    bool should_retarget = target_invalid || !m_has_random_target_pos || reached_random_target ||
                           switch_random_target;
    if (should_retarget)
    {
        m_change_target_count = 0.f;
        m_target_los_check_timer = 0.f;
        m_has_random_target_pos = false;
        m_random_idle = false;
        m_random_idle_timer = 0.f;

        if (TryAcquireWanderTarget(mob, stats->horizon)) target = ResolveTarget(mob);
        else PickRandomTargetPos(mob, *stats);
    }

    if (!(target = ResolveTarget(mob)))
    {
        MoveTowardsWanderTarget(mob, dt);
        return;
    }

    m_target_pos = target->Pos();

    m_target_radius = target->Radius();
    FaceTarget(mob, target);

    MoveRangedKeepingDistance(*mob,*target,dt);
}

bool CHornetSkillActions::TryStart(CMobBase* mob, int skill_index, CEntity* target)
{
    if (!mob || !mob->GameWorld() || mob->IsDead() || mob->IsMarkedForDes() || IsActive()) return false;
    if (skill_index == 1) return TryStartSkill1(mob);
    if (skill_index == 2) return TryStartSkill2(mob);
    if (skill_index != 3) return false;
    if (!target) target = FindClosestMeleeTarget(mob, unlimited_target_search_range);
    if (IsInvalidMeleeTarget(mob, target)) return false;
    return TryStartSkill3(mob, target);
}

bool CHornetSkillActions::TryStartSkill1(CMobBase* mob)
{
    if (!mob || !mob->GameWorld()) return false;
    if (!mob->IsPlayerControlled() && !mob->CanUseSkillTier(ERarity::Super)) return false;
    if (CountNearbyPlayers(mob, game_config::mob_hornet_skill1_view_range) <=
        game_config::mob_hornet_skill1_min_nearby_players)
        return false;

    m_state = EState::Skill1Windup;
    m_state_timer = game_config::mob_hornet_skill_windup_time;
    mob->BeginPresentation(EEntityAnimation::Windup, m_state_timer, mob->FacingAngle(), 1);
    return true;
}

void CHornetSkillActions::PerformSkill1(CMobBase* mob)
{
    if (!mob || !mob->GameWorld()) return;

    int nearby = CountNearbyPlayers(mob, game_config::mob_hornet_skill1_view_range);
    int summon_count =
        std::max(1, static_cast<int>(std::floor(static_cast<float>(nearby) /
                                                    std::max(game_config::entity_collision_epsilon,
                                                             game_config::mob_hornet_skill1_players_per_summon) +
                                                game_config::mob_hornet_skill1_summon_rounding_offset)));
    int summon_cap = game_config::mob_hornet_skill1_summon_cap_super;
    if (mob->GetRarity() == ERarity::Primordial) summon_cap = game_config::mob_hornet_skill1_summon_cap_primordial;
    else if (mob->GetRarity() == ERarity::Eternal || mob->GetRarity() == ERarity::Unique)
        summon_cap = game_config::mob_hornet_skill1_summon_cap_eternal;
    summon_count = std::min(summon_count, std::max(0, summon_cap));
    int et_limit = mob->GetRarity() == ERarity::Primordial
                       ? std::max(0, game_config::mob_hornet_skill1_et_cap -
                                         CountExistingHornets(mob->GameWorld(), ERarity::Eternal))
                       : 0;
    int s_cap = mob->GetRarity() == ERarity::Primordial ? game_config::mob_hornet_skill1_super_cap : 1;
    int s_limit = std::max(0, s_cap - CountExistingHornets(mob->GameWorld(), ERarity::Super));

    for (int i = 0; i < summon_count; ++i)
    {
        ERarity rarity = PickSkill1SummonRarity(mob->GetRarity(), et_limit, s_limit);
        for (int attempt = 0; attempt < std::max(1, game_config::mob_hornet_skill1_spawn_position_attempts); ++attempt)
        {
            float angle = GetLimitedRng(-game_config::pi, game_config::pi);
            float distance = GetLimitedRng(
                mob->Radius() * game_config::mob_hornet_skill1_spawn_distance_min_radius_multiplier,
                std::max(mob->Radius() * game_config::mob_hornet_skill1_spawn_distance_safe_radius_multiplier,
                         mob->Radius() * game_config::mob_hornet_skill1_spawn_distance_max_radius_multiplier));
            florrbt::Vector2f pos = mob->Pos() + florrbt::Vector2f(std::cos(angle), std::sin(angle)) * distance;
            auto hornet = CreateMob(EMobType::Hornet, mob->GameWorld(), pos, rarity);
            if (!hornet) continue;
            hornet->SetTeam(mob->Team());
            if (mob->GameWorld()->CircleBlockedByWall(pos, hornet->WallCollisionRadius())) continue;
            mob->GameWorld()->InsertEntity(std::move(hornet));
            break;
        }
    }
}

bool CHornetSkillActions::TryStartSkill2(CMobBase* mob)
{
    if (!mob || !mob->GameWorld()) return false;
    if (!mob->IsPlayerControlled() && !mob->CanUseSkillTier(ERarity::Super)) return false;

    m_state = EState::Skill2Windup;
    m_state_timer = game_config::mob_hornet_skill_windup_time;
    mob->BeginPresentation(EEntityAnimation::Windup, m_state_timer, mob->FacingAngle(), 2);
    return true;
}

bool CHornetSkillActions::TryStartSkill3(CMobBase* mob, CEntity* target)
{
    if (!mob || !mob->GameWorld()) return false;
    if (!mob->CanUseSkillTier(ERarity::Eternal)) return false;

    if (!target || target->IsMarkedForDes() || target->IsDead()) return false;

CEntity* captured =
        FindHighestHornetInRange(mob, mob->Radius() * game_config::mob_hornet_skill3_grab_range_radius_multiplier);
    if (!captured) return false;

    auto* hornet = dynamic_cast<IHornetMob*>(mob);
    if (!hornet) return false;
    if (!TryPickup(mob, captured)) return false;

    florrbt::Vector2f launch_direction = NormalizeOrZero(target->Pos() - mob->Pos());
    if (LengthSq(launch_direction) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        launch_direction = { 1.f, 0.f };
    m_skill3_launch_direction = launch_direction;
    mob->FacingAngle() = std::atan2(-launch_direction.y, -launch_direction.x);
    mob->HasFacing() = true;

    m_skill3_target_ref = target->GetHandle();
    m_state = EState::Skill3Charge;
    m_state_timer = game_config::mob_hornet_skill3_charge_time;
    mob->BeginPresentation(EEntityAnimation::Windup, m_state_timer, std::atan2(launch_direction.y, launch_direction.x), 3);
    return true;
}

bool CHornetSkillActions::FireSkill2Missile(CMobBase* mob, const florrbt::Vector2f& origin)
{
    if (!mob || !mob->GameWorld()) return false;

    ERarity missile_rarity = PrevHornetRarity(mob->GetRarity());
    float radius = HornetMissileRadius(mob, missile_rarity);
    float damage = HornetMissileDamage(missile_rarity);
    float health = HornetMissileHealth(missile_rarity);
    florrbt::Vector2f direction = m_skill2_tangent_dir;
    if (LengthSq(direction) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        direction = { 1.f, 0.f };

    florrbt::Vector2f rear_direction = -direction;
    florrbt::Vector2f pos = origin + rear_direction * (mob->Radius() * game_config::mob_hornet_rear_spawn_radius_multiplier);
    auto missile =
        std::make_unique<CMissile>(mob->GameWorld(), pos, radius, rear_direction, HornetMissileSpeed(missile_rarity),
                                   damage, health, game_config::mob_hornet_skill2_missile_lifetime, mob);
    missile->SetTeam(mob->Team());
    missile->Mass() = game_config::GetMobProjectileMassForLevel(GetLevel(missile_rarity));
    return mob->GameWorld()->InsertEntity(std::move(missile)) != nullptr;
}

void CHornetSkillActions::FinishCurrentAction(CMobBase* mob)
{
    DropCarried(mob);
    m_state = EState::Idle;
    m_state_timer = 0.f;
    m_action_timer = 0.f;
    m_fire_timer = 0.f;
    m_skill2_orbit_center = { 0.f, 0.f };
    m_skill2_orbit_radius = 0.f;
    m_skill2_orbit_angle = 0.f;
    m_skill2_orbit_dir = 1.f;
    m_skill2_remaining_angle = 0.f;
    m_skill2_tangent_dir = { 1.f, 0.f };
    m_skill3_target_ref = {};
    m_skill3_captured_prev_skip_tick = false;
    m_skill3_has_captured_prev_skip_tick = false;
    m_skill3_launch_direction = { 1.f, 0.f };
    if (mob) mob->m_vel *= game_config::mob_stop_damping;
}

bool CHornetSkillActions::CanCarry(const CMobBase* mob, const CEntity* carried) const
{
    if (!mob || !carried || carried == mob || carried->GameWorld() != mob->GameWorld() || carried->IsMarkedForDes() ||
        carried->IsDead())
        return false;

    const auto* hornet = dynamic_cast<const CMobBase*>(carried);
    if (!hornet || hornet->GetMobType() != EMobType::Hornet) return false;
    const int caster_rank = GetRarityValueRank(mob->GetRarity());
    const int carried_rank = GetRarityValueRank(hornet->GetRarity());
    if (carried_rank == caster_rank) return false;
    return carried_rank >= GetRarityValueRank(ERarity::Ultra);
}

float CHornetSkillActions::CarryContactRadius(const CMobBase* mob, const CEntity* carried) const
{
    (void)carried;
    return std::max(0.f, mob->Radius()) * game_config::mob_hornet_skill3_grab_range_radius_multiplier;
}

void CHornetSkillActions::OnCarryChanged(CMobBase* mob, CEntity* carried, bool now_carrying)
{
    if (now_carrying)
    {
        if (auto* hornet_mob = dynamic_cast<IHornetMob*>(mob))
            hornet_mob->SetMissileGenerationSuppressed(true, true);
        m_skill3_missile_suppressed = true;
        m_skill3_captured_prev_skip_tick = carried->SkipWorldTick();
        m_skill3_has_captured_prev_skip_tick = true;
        carried->SkipWorldTick() = true;
        return;
    }

    if (carried && m_skill3_has_captured_prev_skip_tick)
        carried->SkipWorldTick() = m_skill3_captured_prev_skip_tick;
    m_skill3_has_captured_prev_skip_tick = false;
    if (m_skill3_missile_suppressed)
    {
        if (auto* hornet_mob = dynamic_cast<IHornetMob*>(mob))
            hornet_mob->SetMissileGenerationSuppressed(false, false);
        m_skill3_missile_suppressed = false;
    }
}

void CHornetSkillActions::ResolveCarriedConstraint(CMobBase* mob)
{
    (void)mob;
}

CEntity* CHornetSkillActions::FindHighestHornetInRange(CMobBase* mob, float range)
{
    if (!mob || !mob->GameWorld() || range <= 0.f) return nullptr;

    CEntity* best = nullptr;
    int best_rank = 0;
    float best_dist_sq = std::numeric_limits<float>::max();
    float range_sq = range * range;
    int caster_rank = GetRarityValueRank(mob->GetRarity());
    mob->GameWorld()->GetSpatialGrid().ForEachInRange(mob->Pos(), range, [&](CEntity* candidate) {
        if (!mob->SharesPlane(*candidate)) return;
        auto* hornet = dynamic_cast<CMobBase*>(candidate);
        if (!hornet || hornet == mob || hornet->GetMobType() != EMobType::Hornet) return;
        if (hornet->IsMarkedForDes() || hornet->IsDead()) return;
        int rank = GetRarityValueRank(hornet->GetRarity());
        if (rank == caster_rank) return;
        if (rank < GetRarityValueRank(ERarity::Ultra)) return;
        float dist_sq = DistanceSq(mob->Pos(), hornet->Pos());
        if (dist_sq > range_sq) return;
        if (rank > best_rank || (rank == best_rank && dist_sq < best_dist_sq))
        {
            best = hornet;
            best_rank = rank;
            best_dist_sq = dist_sq;
        }
    });
    return best;
}

int CHornetSkillActions::CountNearbyPlayers(CMobBase* mob, float range) const
{
    if (!mob || !mob->GameWorld() || range <= 0.f) return 0;

    int count = 0;
    float range_sq = range * range;
    mob->GameWorld()->GetSpatialGrid().ForEachInRange(mob->Pos(), range, [&](CEntity* candidate) {
        if (!mob->SharesPlane(*candidate)) return;
        const auto* player = dynamic_cast<const CPlayerFlower*>(candidate);
        if (!player || player->IsMarkedForDes() || player->IsDead()) return;
        if (DistanceSq(mob->Pos(), player->Pos()) <= range_sq) ++count;
    });
    return count;
}

int CHornetSkillActions::CountExistingHornets(CGameWorld* world, ERarity rarity) const
{
    if (!world) return 0;

    int count = 0;
    world->ForEachEntity([&](CEntity* entity) {
        const auto* hornet = dynamic_cast<const CMobBase*>(entity);
        if (!hornet || hornet->GetMobType() != EMobType::Hornet) return;
        if (hornet->IsMarkedForDes() || hornet->IsDead()) return;
        if (hornet->GetRarity() == rarity) ++count;
    });
    return count;
}

ERarity CHornetSkillActions::PrevHornetRarity(ERarity rarity)
{
    if (rarity == ERarity::Primordial) return ERarity::Eternal;
    if (rarity == ERarity::Unique || rarity == ERarity::Eternal) return ERarity::Super;
    if (rarity == ERarity::Expensive) return ERarity::Common;
    if (rarity == ERarity::Super) return ERarity::Ultra;
    if (rarity == ERarity::Ultra) return ERarity::Mythic;
    if (rarity == ERarity::Mythic) return ERarity::Legendary;
    if (rarity == ERarity::Legendary) return ERarity::Epic;
    if (rarity == ERarity::Epic) return ERarity::Rare;
    if (rarity == ERarity::Rare) return ERarity::Unusual;
    return ERarity::Common;
}

ERarity CHornetSkillActions::PickSkill1SummonRarity(ERarity caster_rarity, int& et_limit, int& s_limit)
{
    ERarity rarity = ERarity::Ultra;
    if (caster_rarity == ERarity::Primordial)
    {
        if (CheckChance(game_config::mob_hornet_skill1_eternal_chance)) rarity = ERarity::Eternal;
        else if (CheckChance(game_config::mob_hornet_skill1_super_chance_after_eternal)) rarity = ERarity::Super;
    } else if (caster_rarity == ERarity::Eternal || caster_rarity == ERarity::Unique)
    {
        if (CheckChance(game_config::mob_hornet_skill1_super_chance)) rarity = ERarity::Super;
    }

    if (rarity == ERarity::Eternal && et_limit <= 0) rarity = ERarity::Super;
    if (rarity == ERarity::Super && s_limit <= 0) rarity = ERarity::Ultra;
    if (rarity == ERarity::Eternal) --et_limit;
    if (rarity == ERarity::Super) --s_limit;
    return rarity;
}

float CHornetSkillActions::HornetMissileRadius(CMobBase* mob, ERarity)
{
    if (!mob) return game_config::mob_hornet_missile_radius;
    int level = std::max(1, GetLevel(mob->GetRarity()) - 1);
    float radius_scale = game_config::GetMobRadiusScaleForLevel(level);
    return game_config::mob_hornet_missile_radius * radius_scale;
}

float CHornetSkillActions::HornetMissileDamage(ERarity rarity)
{
    return game_config::mob_hornet_missile_base_damage *
           std::pow(game_config::mob_damage_scale_base, static_cast<float>(GetLevel(rarity) - 1));
}

float CHornetSkillActions::HornetMissileHealth(ERarity rarity)
{
    return game_config::mob_hornet_missile_base_health *
           game_config::GetMobHealthScaleForLevel(GetLevel(rarity));
}

void CBumbleBeeController::PickTurnTimer()
{
    float min_time = std::max(0.f, game_config::mob_bumblebee_turn_interval_min);
    float max_time = std::max(min_time, game_config::mob_bumblebee_turn_interval_max);
    m_turn_timer = GetLimitedRng(min_time, max_time);
}
