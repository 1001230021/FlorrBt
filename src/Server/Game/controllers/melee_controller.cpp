#include "melee_controller_internal.h"

using namespace melee_controller_detail;

void CMeleeController::PickRandomTargetPos(CMobBase* mob, const SMobStats& stats)
{
    if (!mob) return;

    float half_range = stats.horizon / game_config::melee_random_wander_divisor;
    PickRandomTargetPosNear(mob, mob->Pos(), half_range);
}

void CMeleeController::PickRandomTargetPosNear(CMobBase* mob, const florrbt::Vector2f& center, float half_range)
{
    if (!mob) return;
    ResetWanderProgress();
    m_random_idle = false;
    m_random_idle_timer = 0.f;

    if (CheckChance(game_config::melee_random_idle_chance))
    {
        m_target_pos = mob->Pos();
        m_target_radius = 0.f;
        m_has_random_target_pos = true;
        m_random_idle = true;
        return;
    }

    half_range = std::max(0.f, half_range);
    florrbt::Vector2f min_pos = center - florrbt::Vector2f(half_range, half_range);
    CGameWorld* world = mob->GameWorld();
    float collision_radius = std::max(0.f, mob->WallCollisionRadius());
    int attempts = std::max(1, game_config::melee_random_wander_candidate_attempts);
    for (int attempt = 0; attempt < attempts; ++attempt)
    {
        florrbt::Vector2f candidate =
            min_pos + florrbt::Vector2f(GetLimitedRng(0.f, half_range * 2.f), GetLimitedRng(0.f, half_range * 2.f));
        if (world && world->SweptCircleBlockedByWall(mob->Pos(), candidate, collision_radius)) continue;

        m_target_pos = candidate;
        m_target_radius = 0.f;
        m_has_random_target_pos = true;
        return;
    }

    m_target_pos = mob->Pos();
    m_target_radius = 0.f;
    m_has_random_target_pos = true;
    m_random_idle = true;
}

bool CMeleeController::IsRandomIdleDone(float dt)
{
    if (!m_random_idle) return false;
    m_random_idle_timer += dt;
    return m_random_idle_timer >= game_config::melee_random_idle_time;
}

bool CMeleeController::ShouldSwitchRandomWanderTarget(float dt) const
{
    if (!m_has_random_target_pos || m_random_idle || dt <= 0.f) return false;

    const float target_time =
        std::max(game_config::entity_collision_epsilon,
                 std::max(game_config::server_fixed_dt, game_config::melee_target_time));
    if (m_change_target_count >= target_time) return true;

    const float retarget_chance = game_config::melee_retarget_chance_multiplier *
                                  std::max(0.f, m_change_target_count) * dt / (target_time * target_time);
    return CheckChance(std::clamp(retarget_chance, 0.f, 1.f));
}

void CMeleeController::ResetWanderProgress()
{
    m_wander_progress_anchor = { 0.f, 0.f };
    m_wander_progress_timer = 0.f;
    m_wander_progress_initialized = false;
}

bool CMeleeController::ReachedOrStalledRandomTarget(CMobBase* mob, float dt)
{
    if (!mob || !m_has_random_target_pos)
    {
        ResetWanderProgress();
        return false;
    }
    if (m_random_idle)
    {
        ResetWanderProgress();
        return IsRandomIdleDone(dt);
    }
    if (DistanceSq(mob->Pos(), m_target_pos) <= mob->Radius() * mob->Radius())
    {
        ResetWanderProgress();
        return true;
    }

    float stuck_time = game_config::melee_wander_stuck_time;
    if (stuck_time <= 0.f) return false;

    float progress_distance =
        std::max(game_config::entity_collision_epsilon,
                 mob->WallCollisionRadius() * std::max(0.f, game_config::melee_wander_progress_radius_multiplier));
    if (!m_wander_progress_initialized)
    {
        m_wander_progress_anchor = mob->Pos();
        m_wander_progress_timer = 0.f;
        m_wander_progress_initialized = true;
        return false;
    }
    if (DistanceSq(mob->Pos(), m_wander_progress_anchor) >= progress_distance * progress_distance)
    {
        m_wander_progress_anchor = mob->Pos();
        m_wander_progress_timer = 0.f;
        return false;
    }

    m_wander_progress_timer += std::max(0.f, dt);
    if (m_wander_progress_timer < stuck_time) return false;

    ResetWanderProgress();
    return true;
}

void CMeleeController::SetTarget(CEntity* target)
{
    if (target) ResetWanderProgress();
    m_target_ref = target ? target->GetHandle() : SEntityHandle{};
}

void CMeleeController::ClearTarget() { SetTarget(nullptr); }

void CMeleeController::LoseTarget(CMobBase* mob)
{
    ClearTarget();
    m_target_pos = mob ? mob->Pos() : florrbt::Vector2f{};
    m_target_radius = 0.f;
    m_change_target_count = game_config::melee_target_time;
    m_target_los_check_timer = 0.f;
    m_has_random_target_pos = false;
    m_random_idle = false;
    m_random_idle_timer = 0.f;
    ResetWanderProgress();
}

CEntity* CMeleeController::ResolveTarget(CMobBase* mob)
{
    // 空句柄表示正常游走，不能据此每帧重置随机目标，否则生物会原地反复转向。
    if (!m_target_ref.IsValid()) return nullptr;

    CGameWorld* world = mob ? mob->GameWorld() : nullptr;
    CEntity* resolved = world ? world->ResolveEntity(m_target_ref) : nullptr;
    if (!resolved || !mob->SharesPlane(*resolved))
    {
        LoseTarget(mob);
        return nullptr;
    }
    return resolved;
}

CEntity* CMeleeController::FindTargetCandidate(CMobBase* mob, float search_range, SEntityHandle ignored_ref,
                                                SEntityHandle ignored_owner_ref)
{
    return FindClosestMeleeTarget(mob, search_range, ignored_ref, ignored_owner_ref);
}

bool CMeleeController::IsTargetUnavailable(CMobBase* mob, const CEntity* target, float search_range, float dt,
                                            float& los_check_timer, SEntityHandle ignored_ref,
                                            SEntityHandle ignored_owner_ref)
{
    search_range = EffectiveTargetSearchRange(mob, search_range);
    return IsCurrentMeleeTargetUnavailable(mob, target, search_range, dt, los_check_timer, ignored_ref,
                                           ignored_owner_ref);
}

bool CMeleeController::ShouldRunTargetScan(CMobBase* mob)
{
    return ShouldRunEntityTargetScan(m_target_scan_cooldown, mob);
}

bool CMeleeController::TryAcquireWanderTarget(CMobBase* mob, float search_range, SEntityHandle ignored_ref,
                                              SEntityHandle ignored_owner_ref)
{
    if (!ShouldRunTargetScan(mob)) return false;

    search_range = EffectiveTargetSearchRange(mob, search_range);

    CEntity* target = FindTargetCandidate(mob, search_range, ignored_ref, ignored_owner_ref);
    if (!target) return false;

    SetTarget(target);
    target = ResolveTarget(mob);
    if (!target) return false;

    m_target_pos = target->Pos();

    m_target_radius = target->Radius();
    m_change_target_count = 0.f;
    m_target_los_check_timer = 0.f;
    m_has_random_target_pos = true;
    m_random_idle = false;
    m_random_idle_timer = 0.f;
    return true;
}

bool CMeleeController::TryAcquireHoneyTarget(CMobBase* mob, float search_range, SEntityHandle ignored_ref,
                                             SEntityHandle ignored_owner_ref)
{
    if (!ShouldRunEntityTargetScan(m_honey_target_scan_cooldown, mob, game_config::honey_target_scan_interval_ticks))
        return false;

    search_range = std::max(search_range, game_config::default_honey_attract_range);
    CEntity* target = FindClosestHoneyTarget(mob, search_range, ignored_ref, ignored_owner_ref);
    if (!target) return false;

    SetTarget(target);
    target = ResolveTarget(mob);
    if (!target) return false;

    m_target_pos = target->Pos();

    m_target_radius = target->Radius();
    m_change_target_count = 0.f;
    m_target_los_check_timer = 0.f;
    m_has_random_target_pos = true;
    m_random_idle = false;
    m_random_idle_timer = 0.f;
    return true;
}

bool CMeleeController::TryAcquireBulbTarget(CMobBase* mob, float search_range, SEntityHandle ignored_ref,
                                            SEntityHandle ignored_owner_ref)
{
    if (!mob || !mob->GameWorld() || search_range <= 0.f) return false;
    if (!ShouldRunEntityTargetScan(m_target_scan_cooldown, mob)) return false;

    CEntity* target = FindClosestBulbTarget(mob, search_range, ignored_ref, ignored_owner_ref);
    if (!target) return false;

    SetTarget(target);
    target = ResolveTarget(mob);
    if (!target) return false;

    m_target_pos = target->Pos();

    m_target_radius = target->Radius();
    m_change_target_count = 0.f;
    m_target_los_check_timer = 0.f;
    m_has_random_target_pos = true;
    m_random_idle = false;
    m_random_idle_timer = 0.f;
    return true;
}

void CMeleeController::OnTick(CMobBase* mob, float dt)
{
    if (!mob || !mob->GameWorld()) return;

    const SMobStats* stats = mob->GetFinalStats();
    if (!stats) return;

    m_change_target_count += dt;
    CEntity* target = ResolveTarget(mob);

    bool target_invalid = target && IsTargetUnavailable(mob, target, stats->horizon, dt, m_target_los_check_timer);
    if (target_invalid)
    {
        LoseTarget(mob);
        target = nullptr;
    }
    if (TryAcquireHoneyTarget(mob, stats->horizon))
    {
        target = ResolveTarget(mob);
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

    if ((target = ResolveTarget(mob)))
    {
        m_target_pos = target->Pos();
        m_target_radius = target->Radius();
        mob->MoveTowards(m_target_pos, dt, m_target_radius);
    } else
    {
        MoveTowardsWanderTarget(mob, dt);
    }
}

void CMeleeController::MoveTowardsWanderTarget(CMobBase* mob, float dt)
{
    if (!mob) return;

    // 静止游走时以当前位置制动，避免碰撞位移后追逐旧坐标产生来回抖动。
    if (m_random_idle)
    {
        m_target_pos = mob->Pos();
        m_target_radius = 0.f;
        ResetWanderProgress();
    }

    mob->MoveTowards(m_target_pos, dt, m_target_radius);
}

void CFireflyLarvaController::OnWorldChanged(CMobBase* mob)
{
    CMeleeController::OnWorldChanged(mob);
    m_crowd_check_timer = 5.f;
    m_spin_remaining = 0.f;
}

void CFireflyLarvaController::OnTick(CMobBase* mob, float dt)
{
    if (!mob || !mob->GameWorld() || mob->IsDead() || mob->IsMarkedForDes() ||
        !std::isfinite(dt) || dt < 0.f) return;
    if (!mob->CanUseSkillTier(ERarity::Eternal)) m_spin_remaining = 0.f;
    if (m_spin_remaining > 0.f)
    {
        // Stop chasing; the existing chain constraint and contact damage do the rest.
        const float spin_speed = 2.f * game_config::pi / 1.25f;
        const float step = std::min(m_spin_remaining, spin_speed * dt);
        mob->m_vel = {};
        mob->FacingAngle() += step;
        mob->HasFacing() = true;
        m_spin_remaining = std::max(0.f, m_spin_remaining - step);
        return;
    }
    CMeleeController::OnTick(mob, dt);
}

void CFireflyLarvaController::OnActions(CMobBase* mob, float dt)
{
    if (!mob || !mob->GameWorld() || mob->IsDead() || mob->IsMarkedForDes()) return;

    if (mob->CanUseSkillTier(ERarity::Eternal) && std::isfinite(dt))
    {
        m_crowd_check_timer -= std::max(0.f, dt);
        if (m_crowd_check_timer <= game_config::entity_collision_epsilon)
        {
            m_crowd_check_timer = 5.f - std::fmod(std::max(0.f, -m_crowd_check_timer), 5.f);
            const float close_range = std::max(0.f, mob->Radius()) * 4.f;
            const float search_range = std::max(0.f, mob->GetFinalStats()->horizon);
            int total = 0, close = 0;
            // Count player avatars (including controlled mobs), never petals or NPCs.
            mob->GameWorld()->GetSpatialGrid().ForEachInRange(mob->Pos(), search_range, [&](CEntity* entity) {
                auto* player = dynamic_cast<CMobBase*>(entity);
                if (!player || !player->IsPlayerControlled() || player == mob || player->IsDead() ||
                    player->IsMarkedForDes() || !mob->SharesPlane(*player) ||
                    CheckTeam(mob->Team(), player->Team())) return;
                const float distance_sq = DistanceSq(mob->Pos(), player->Pos());
                if (!std::isfinite(distance_sq) || distance_sq > search_range * search_range) return;
                ++total;
                if (distance_sq <= close_range * close_range) ++close;
            });
            if (total > 0 && close * 4 > total * 3 && m_spin_remaining <= 0.f)
            {
                m_spin_remaining = 2.f * game_config::pi;
                mob->m_vel = {};
            }
        }
    }

    if (m_spin_remaining > 0.f) return;

    // 控制器只提交意图，技能统一判断接触、阵营、冷却与当前状态。
    if (auto* attackable = dynamic_cast<IAttackableMob*>(mob))
        attackable->TryAttack(ResolveTarget(mob));
}

void CNeutralMeleeController::OnTick(CMobBase* mob, float dt)
{
    if (!mob || !mob->GameWorld()) return;

    const SMobStats* stats = mob->GetFinalStats();
    if (!stats) return;

    const auto set_attack_state = [mob](CEntity* target) {
        auto* attackable = dynamic_cast<IAttackableMob*>(mob);
        if (!attackable) return;
        attackable->SetAttacking(target && !IsValidHoneyTarget(mob, target));
        attackable->SetDefending(false);
    };

    m_change_target_count += dt;
    CEntity* target = ResolveTarget(mob);

    if (target && IsCurrentMeleeTargetUnavailable(mob, target, stats->horizon, dt, m_target_los_check_timer))
    {
        LoseTarget(mob);
        target = nullptr;
        m_target_los_check_timer = 0.f;
        m_has_random_target_pos = false;
        m_random_idle = false;
        m_random_idle_timer = 0.f;
    }
    if (TryAcquireHoneyTarget(mob, stats->horizon))
    {
        target = ResolveTarget(mob);
    }
    if (!target && TryAcquireBulbTarget(mob, stats->horizon))
    {
        target = ResolveTarget(mob);
    }

    if (target)
    {
        set_attack_state(target);
        m_target_pos = target->Pos();
        m_target_radius = target->Radius();
        mob->MoveTowards(m_target_pos, dt, m_target_radius);
        return;
    }

    set_attack_state(nullptr);

    bool reached_random_target = ReachedOrStalledRandomTarget(mob, dt);
    const bool switch_random_target =
        !reached_random_target &&
        (m_change_target_count >= game_config::melee_target_time || ShouldSwitchRandomWanderTarget(dt));

    if (!m_has_random_target_pos || reached_random_target || switch_random_target)
    {
        m_change_target_count = 0.f;
        PickRandomTargetPos(mob, *stats);
    }
    MoveTowardsWanderTarget(mob, dt);
}

void CNeutralMeleeController::OnDamaged(CMobBase* mob, CEntity* attacker)
{
    if (!mob || !attacker) return;
    if (IsUnavailableMeleeTarget(mob, attacker)) return;

    // 受击时保留仍有效的目标；Honey 才是明确的高优先级覆盖来源。
    if (CEntity* current = ResolveTarget(mob))
    {
        if (current != attacker && !IsUnavailableMeleeTarget(mob, current)) return;
        if (current == attacker)
        {
            m_change_target_count = 0.f;
            return;
        }
    }

    SetTarget(attacker);
    m_target_pos = attacker->Pos();
    m_target_radius = attacker->Radius();
    m_has_random_target_pos = true;
    m_random_idle = false;
    m_random_idle_timer = 0.f;
    m_change_target_count = 0.f;
}
