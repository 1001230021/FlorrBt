#include "melee_controller_internal.h"

using namespace melee_controller_detail;

float CCrabController::OrbitDistance(const CEntity* target) const
{
    if (!target) return std::max(0.f, game_config::mob_crab_orbit_distance);

    float reach = std::max(0.f, game_config::mob_crab_orbit_distance);
    if (const auto* flower = dynamic_cast<const CFlower*>(target))
    {
        const SFlowerStats* stats = flower->GetFinalStats();
        if (stats) reach = std::max(reach, std::max(0.f, stats->reach));
    }

    return target->Radius() + game_config::default_petal_neutral_reach + reach;
}

void CCrabController::BeginStrafe(CMobBase* mob, const CEntity* target)
{
    if (!mob || !target) return;

    const florrbt::Vector2f radial = NormalizeOrZero(mob->Pos() - target->Pos());
    m_orbit_angle = LengthSq(radial) > game_config::entity_collision_epsilon * game_config::entity_collision_epsilon
                        ? std::atan2(radial.y, radial.x)
                        : (mob->HasFacing() ? mob->FacingAngle() : GetLimitedRng(-game_config::pi, game_config::pi));
    m_orbit_direction = CheckChance(0.5f) ? -1.f : 1.f;
    m_orbit_distance = OrbitDistance(target);
    const float duration = std::max(game_config::server_fixed_dt, game_config::mob_crab_strafe_time);
    const float duration_variance = std::max(0.f, game_config::mob_crab_strafe_time_variance);
    m_strafe_duration = std::max(game_config::server_fixed_dt,
                                 duration + GetLimitedRng(-duration_variance, duration_variance));

    const float speed_variance = std::clamp(game_config::mob_crab_orbit_speed_variance, 0.f, 0.95f);
    const float radius_variance = std::clamp(game_config::mob_crab_orbit_distance_variance, 0.f, 0.45f);
    m_orbit_speed_scale = GetLimitedRng(1.f - speed_variance, 1.f + speed_variance);
    m_orbit_radius_scale = GetLimitedRng(1.f - radius_variance, 1.f + radius_variance);
    m_orbit_wobble_phase = GetLimitedRng(-game_config::pi, game_config::pi);
    m_orbit_wobble_rate = GetLimitedRng(0.72f, 1.38f);
    m_state = EState::Strafe;
    m_state_timer = 0.f;
    m_low_health_dash_used = false;
}

bool CCrabController::TryStartDashSkill(CMobBase* mob, const CEntity* target)
{
    if (!mob) return false;
    auto* skill_caster = dynamic_cast<ISkillCasterMob*>(mob);
    if (!skill_caster || !skill_caster->CanCastSkill(0)) return false;

    // 冲刺只需要方向；先调整朝向再请求技能，避免为只读目标制造可修改指针。
    if (!target) return false;
    const florrbt::Vector2f dash_direction = NormalizeOrZero(target->Pos() - mob->Pos());
    if (LengthSq(dash_direction) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        return false;
    mob->FacingAngle() = std::atan2(dash_direction.y, dash_direction.x);
    mob->HasFacing() = true;
    if (!skill_caster->TryCastSkill(0, nullptr)) return false;
    // 冲刺和恢复状态仅由生物技能持有；控制器只记录低血量冲刺是否已用，防止出现两套状态机。
    m_low_health_dash_used = true;
    return true;
}

bool CCrabController::TryAcquireCrabTarget(CMobBase* mob, float search_range)
{
    if (!mob) return false;
    CEntity* target = ResolveTarget(mob);
    if (target) return true;

    if (!TryAcquireWanderTarget(mob, search_range)) return false;
    return ResolveTarget(mob) != nullptr;
}

void CCrabController::OnTick(CMobBase* mob, float dt)
{
    if (!mob || !mob->GameWorld()) return;
    const SMobStats* stats = mob->GetFinalStats();
    if (!stats) return;

    dt = std::max(0.f, dt);
    m_change_target_count += dt;

    if (auto* crab_skill = dynamic_cast<ICrabDashMob*>(mob))
    {
        if (crab_skill->IsDashActive() || crab_skill->IsDashRecovering()) return;
    }

    CEntity* target = ResolveTarget(mob);
    if (target && IsTargetUnavailable(mob, target, stats->horizon, dt, m_target_los_check_timer))
    {
        LoseTarget(mob);
        target = nullptr;
        m_state = EState::Search;
    }

    // Honey 扫描发现有效目标后可立即覆盖当前目标。
    if (TryAcquireHoneyTarget(mob, stats->horizon)) target = ResolveTarget(mob);
    if (!target && TryAcquireCrabTarget(mob, stats->horizon)) target = ResolveTarget(mob);

    if (!target)
    {
        const bool reached = ReachedOrStalledRandomTarget(mob, dt);
        if (!m_has_random_target_pos || reached || ShouldSwitchRandomWanderTarget(dt))
        {
            m_change_target_count = 0.f;
            PickRandomTargetPos(mob, *stats);
        }
        MoveTowardsWanderTarget(mob, dt);
        return;
    }

    if (m_state == EState::Search) BeginStrafe(mob, target);
    m_target_pos = target->Pos();
    m_target_radius = target->Radius();

    m_state_timer += dt;
    m_orbit_distance = OrbitDistance(target);
    const float orbit_speed = std::max(0.f, game_config::mob_crab_orbit_speed) * m_orbit_speed_scale;
    m_orbit_angle += m_orbit_direction * orbit_speed / std::max(m_orbit_distance, mob->Radius()) * dt;
    const float wobble_time = m_state_timer * m_orbit_wobble_rate;
    const float primary_wobble = std::sin(wobble_time * 2.35f + m_orbit_wobble_phase) *
                                 std::min(game_config::WorldUnits(40.f), m_orbit_distance * 0.11f);
    const float secondary_wobble = std::sin(wobble_time * 0.91f - m_orbit_wobble_phase * 1.7f) *
                                   std::min(game_config::WorldUnits(24.f), m_orbit_distance * 0.06f);
    const float orbit_radius = std::max(mob->Radius() + target->Radius(),
                                        m_orbit_distance * m_orbit_radius_scale + primary_wobble + secondary_wobble);
    const florrbt::Vector2f orbit_target =
        target->Pos() + florrbt::Vector2f{ std::cos(m_orbit_angle), std::sin(m_orbit_angle) } * orbit_radius;
    mob->MoveTowards(orbit_target, dt, -1.f);

    // 侧移只改变速度目标，身体仍朝向锁定对象。
    const florrbt::Vector2f look = target->Pos() - mob->Pos();
    if (LengthSq(look) > game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
    {
        mob->FacingAngle() = std::atan2(look.y, look.x);
        mob->HasFacing() = true;
    }
}

void CCrabController::OnActions(CMobBase* mob, float)
{
    if (!mob || !mob->GameWorld() || mob->IsDead() || mob->IsMarkedForDes()) return;
    const auto* crab = dynamic_cast<const ICrabDashMob*>(mob);
    if (crab && (crab->IsDashActive() || crab->IsDashRecovering())) return;
    CEntity* target = ResolveTarget(mob);
    const SMobStats* stats = mob->GetFinalStats();
    if (!target || target->IsDead() || target->IsMarkedForDes() || !stats) return;
    const float health_fraction = stats->max_health > game_config::entity_collision_epsilon
                                      ? mob->Health() / stats->max_health
                                      : 1.f;
    const bool low_health = health_fraction <= std::clamp(game_config::mob_crab_dash_low_health_fraction, 0.f, 1.f);
    auto* skill_caster = dynamic_cast<ISkillCasterMob*>(mob);
    const bool dash_ready = skill_caster && skill_caster->CanCastSkill(0);
    if (m_state == EState::Strafe && dash_ready &&
        (m_state_timer >= m_strafe_duration || (low_health && !m_low_health_dash_used)))
    {
        TryStartDashSkill(mob, target);
        return;
    }

}

void CCrabController::CaptureSnapshot(CSnapshotWriter& writer) const
{
    CMeleeController::CaptureSnapshot(writer);
    writer.Field("state", static_cast<int>(m_state));
    writer.Field("state_timer", m_state_timer);
    writer.Field("orbit_angle", m_orbit_angle);
    writer.Field("orbit_direction", m_orbit_direction);
    writer.Field("orbit_distance", m_orbit_distance);
    writer.Field("strafe_duration", m_strafe_duration);
    writer.Field("orbit_speed_scale", m_orbit_speed_scale);
    writer.Field("orbit_radius_scale", m_orbit_radius_scale);
    writer.Field("orbit_wobble_phase", m_orbit_wobble_phase);
    writer.Field("orbit_wobble_rate", m_orbit_wobble_rate);
    writer.Field("low_health_dash_used", m_low_health_dash_used);
}

bool CCrabController::RestoreSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error)
{
    if (!CMeleeController::RestoreSnapshot(reader, version, error)) return false;
    const int state = reader.Int("state", static_cast<int>(EState::Search));
    // 旧快照中的 Dash/Recovery 编号 2/3 已迁入实体技能；控制器将它们恢复为 Search。
    m_state = state == static_cast<int>(EState::Strafe) ? EState::Strafe : EState::Search;
    m_state_timer = FiniteNonNegative(reader.Float("state_timer"));
    m_orbit_angle = FiniteOr(reader.Float("orbit_angle"), 0.f);
    m_orbit_direction = reader.Float("orbit_direction", 1.f) < 0.f ? -1.f : 1.f;
    m_orbit_distance = FiniteNonNegative(reader.Float("orbit_distance"));
    m_strafe_duration = FiniteNonNegative(reader.Float("strafe_duration", std::max(game_config::server_fixed_dt,
                                                                                     game_config::mob_crab_strafe_time)));
    m_orbit_speed_scale = FiniteNonNegative(reader.Float("orbit_speed_scale", 1.f), 1.f);
    m_orbit_radius_scale = FiniteNonNegative(reader.Float("orbit_radius_scale", 1.f), 1.f);
    m_orbit_wobble_phase = FiniteOr(reader.Float("orbit_wobble_phase"), 0.f);
    m_orbit_wobble_rate = FiniteNonNegative(reader.Float("orbit_wobble_rate", 1.f), 1.f);
    if (!std::isfinite(m_strafe_duration) || m_strafe_duration < game_config::server_fixed_dt)
        m_strafe_duration = std::max(game_config::server_fixed_dt, game_config::mob_crab_strafe_time);
    if (!std::isfinite(m_orbit_speed_scale) || m_orbit_speed_scale <= 0.f) m_orbit_speed_scale = 1.f;
    if (!std::isfinite(m_orbit_radius_scale) || m_orbit_radius_scale <= 0.f) m_orbit_radius_scale = 1.f;
    if (!std::isfinite(m_orbit_wobble_phase)) m_orbit_wobble_phase = 0.f;
    if (!std::isfinite(m_orbit_wobble_rate) || m_orbit_wobble_rate <= 0.f) m_orbit_wobble_rate = 1.f;
    m_low_health_dash_used = reader.Bool("low_health_dash_used");
    return true;
}

void CHornetRangedController::OnTick(CMobBase* mob, float dt)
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

void CHornetRangedController::OnActions(CMobBase* mob, float)
{
    if (!mob || !mob->GameWorld() || mob->IsDead() || mob->IsMarkedForDes()) return;
    CEntity* target = ResolveTarget(mob);
    if (!target || target->IsDead() || target->IsMarkedForDes()) return;
    float missile_range = HornetMissileSpeed(mob->GetRarity()) * game_config::default_missile_lifetime;
    if (TargetEdgeDistanceSq(mob, target) <=
        missile_range * missile_range * game_config::mob_hornet_missile_close_range_squared_multiplier)
    {
        if (auto* attackable = dynamic_cast<IAttackableMob*>(mob)) attackable->TryAttack(target);
    }
}

void CJellyfishController::OnActions(CMobBase* mob, float dt)
{
    // 旧快照中的控制器冷却耗尽后，由生物统一维护放电冷却。
    if (!mob || !mob->GameWorld() || mob->IsDead() || mob->IsMarkedForDes()) return;

    m_lightning_timer = std::max(0.f, m_lightning_timer - std::max(0.f, dt));
    if (m_lightning_timer > 0.f) return;
    if (auto* attackable = dynamic_cast<IAttackableMob*>(mob)) attackable->TryAttack(nullptr);
}

void CJellyfishController::CaptureSnapshot(CSnapshotWriter& writer) const
{
    CMeleeController::CaptureSnapshot(writer);
    writer.Field("lightning_timer", m_lightning_timer);
}

bool CJellyfishController::RestoreSnapshot(const CSnapshotReader& reader, std::uint32_t version,
                                           std::string& error)
{
    if (!CMeleeController::RestoreSnapshot(reader, version, error)) return false;
    m_lightning_timer = FiniteNonNegative(reader.Float("lightning_timer"));
    return true;
}

void CMechaFlowerRangedController::OnTick(CMobBase* mob, float dt)
{
    auto* flower = dynamic_cast<CFlower*>(mob);
    if (!flower || !mob->GameWorld()) return;

    const SFlowerStats* stats = flower->GetFinalStats();
    if (!stats) return;

    m_change_target_count += dt;
    CEntity* target = ResolveTarget(mob);

    bool target_invalid =
        target && IsCurrentMeleeTargetUnavailable(mob, target, stats->horizon, dt, m_target_los_check_timer);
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

    target = ResolveTarget(mob);
    if (!target)
    {
        flower->SetAttacking(false);
        flower->SetDefending(false);
        ClearOrbitTarget();
        MoveTowardsWanderTarget(mob, dt);
        return;
    }

    m_target_pos = target->Pos();

    m_target_radius = target->Radius();
    if (IsValidHoneyTarget(mob, target))
    {
        flower->SetAttacking(false);
        flower->SetDefending(false);
        ClearOrbitTarget();
        mob->MoveTowards(m_target_pos, dt, m_target_radius);
        return;
    }

    flower->SetAttacking(true);
    flower->SetDefending(false);
    SyncOrbitTarget(target);

    const float stop_distance = mob->Radius() + game_config::default_petal_neutral_reach +
                                std::max(0.f, stats->reach);
    const float target_distance = Distance(mob->Pos(), target->Pos());
    if (!m_orbiting)
    {
        if (target_distance > stop_distance)
        {
            mob->MoveTowards(m_target_pos, dt, m_target_radius);
            return;
        }
        m_orbiting = true;
        if (m_orbit_direction == 0.f) m_orbit_direction = CheckChance(0.5) ? 1.f : -1.f;
    } else
    {
        const float exit_distance = stop_distance + std::max(0.f, mob->Radius()) *
                                                        mecha_flower_orbit_exit_hysteresis_radius_multiplier;
        if (target_distance > exit_distance)
        {
            m_orbiting = false;
            mob->MoveTowards(m_target_pos, dt, m_target_radius);
            return;
        }
    }

    MoveAroundTarget(mob, target, stop_distance, dt);
}

void CMechaFlowerRangedController::ClearOrbitTarget()
{
    m_orbiting = false;
    m_orbit_direction = 0.f;
    m_orbit_target_ref = {};
}

void CMechaFlowerRangedController::SyncOrbitTarget(const CEntity* target)
{
    const SEntityHandle target_ref = target ? target->GetHandle() : SEntityHandle{};
    if (target_ref.RefersTo(m_orbit_target_ref) ||
        (!target_ref.IsValid() && !m_orbit_target_ref.IsValid()))
        return;

    m_orbiting = false;
    m_orbit_direction = 0.f;
    m_orbit_target_ref = target_ref;
}

void CMechaFlowerRangedController::MoveAroundTarget(CMobBase* mob, const CEntity* target, float stop_distance,
                                                    float dt) const
{
    if (!mob || !target) return;

    florrbt::Vector2f outward = mob->Pos() - target->Pos();
    const float distance = Length(outward);
    if (distance > game_config::entity_collision_epsilon) outward /= distance;
    else outward = { 1.f, 0.f };

    const florrbt::Vector2f tangent = { -outward.y * m_orbit_direction, outward.x * m_orbit_direction };
    const float safe_stop_distance = std::max(stop_distance, game_config::entity_collision_epsilon);
    const float radial_error = std::clamp((distance - stop_distance) / safe_stop_distance, -1.f, 1.f);
    florrbt::Vector2f move_direction = tangent - outward * radial_error;
    const float move_length = Length(move_direction);
    if (move_length <= game_config::entity_collision_epsilon) return;
    move_direction /= move_length;

    const float lookahead = std::max(stop_distance, std::max(0.f, mob->Radius()) * 2.f);
    mob->MoveTowards(mob->Pos() + move_direction * lookahead, dt);
}

void CMechaFlowerRangedController::CaptureSnapshot(CSnapshotWriter& writer) const
{
    CMeleeController::CaptureSnapshot(writer);
    writer.Field("orbiting", m_orbiting);
    writer.Field("orbit_direction", m_orbit_direction);
    writer.Field("orbit_target_world_id", m_orbit_target_ref.world_id);
    writer.Field("orbit_target_id", m_orbit_target_ref.id);
    writer.UInt64("orbit_target_generation", m_orbit_target_ref.generation);
    writer.UInt64("orbit_target_world_instance_generation", m_orbit_target_ref.world_instance_generation);
}

bool CMechaFlowerRangedController::RestoreSnapshot(const CSnapshotReader& reader, std::uint32_t version,
                                                   std::string& error)
{
    if (!CMeleeController::RestoreSnapshot(reader, version, error)) return false;

    m_orbiting = reader.Bool("orbiting");
    const float direction = FiniteOr(reader.Float("orbit_direction"), 1.f);
    m_orbit_direction = std::isfinite(direction) && direction != 0.f ? (direction > 0.f ? 1.f : -1.f) : 0.f;
    m_orbit_target_ref.world_id = reader.UInt32("orbit_target_world_id");
    m_orbit_target_ref.id = reader.Int("orbit_target_id", -1);
    m_orbit_target_ref.generation = reader.UInt64("orbit_target_generation");
    m_orbit_target_ref.world_instance_generation = reader.UInt64("orbit_target_world_instance_generation");
    if (!m_orbit_target_ref.IsValid())
        ClearOrbitTarget();
    else if (m_orbit_direction == 0.f)
        m_orbiting = false;
    return true;
}
