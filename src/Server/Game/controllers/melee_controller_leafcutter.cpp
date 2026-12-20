#include "melee_controller_internal.h"

using namespace melee_controller_detail;

void CFireflyLarvaController::CaptureSnapshot(CSnapshotWriter& writer) const
{
    CMeleeController::CaptureSnapshot(writer);
    writer.Field("crowd_check_timer", m_crowd_check_timer);
    writer.Field("spin_remaining", m_spin_remaining);
}

bool CFireflyLarvaController::RestoreSnapshot(const CSnapshotReader& reader, std::uint32_t version,
                                             std::string& error)
{
    if (!CMeleeController::RestoreSnapshot(reader, version, error)) return false;
    m_crowd_check_timer = std::clamp(FiniteNonNegative(reader.Float("crowd_check_timer", 5.f), 5.f), 0.f, 5.f);
    m_spin_remaining = std::clamp(FiniteNonNegative(reader.Float("spin_remaining")), 0.f, 2.f * game_config::pi);
    return true;
}

CEntity* CLeafcutterSoldierController::ResolveLeafPieceReference(const CMobBase* mob,
                                                                 const SEntityHandle& handle) const
{
    if (!mob || !mob->GameWorld() || mob->IsMarkedForDes() || mob->IsDead() || !handle.IsValid())
        return nullptr;

    CGameWorld* world = mob->GameWorld();
    CEntity* entity = world->ResolveEntity(handle);
    const auto* leaf_piece = dynamic_cast<const CMobBase*>(entity);
    if (!leaf_piece || leaf_piece->GetMobType() != EMobType::LeafPiece || leaf_piece->IsMarkedForDes() ||
        leaf_piece->IsDead())
        return nullptr;
    return entity;
}

CEntity* CLeafcutterSoldierController::ResolveLeafPieceTarget(const CMobBase* mob) const
{
    CEntity* target = ResolveLeafPieceReference(mob, m_leaf_piece_target_ref);
    return IsEligibleLeafPiece(mob, target) ? target : nullptr;
}

CEntity* CLeafcutterSoldierController::FindTargetCandidate(CMobBase* mob, float search_range,
                                                            SEntityHandle ignored_ref,
                                                            SEntityHandle ignored_owner_ref)
{
    if (!mob || !mob->GameWorld() || search_range <= 0.f) return nullptr;

    const SEntityHandle carried_ref = m_carried_ref;
    return FindClosestMeleeTarget(
        mob, search_range, ignored_ref, ignored_owner_ref,
        [this, mob, ignored_ref, ignored_owner_ref, carried_ref](const CEntity* entity) {
            if (!IsEligibleLeafPiece(mob, entity, false)) return false;
            if (ignored_ref.RefersTo(entity->GetHandle()) || ignored_owner_ref.RefersTo(entity->GetHandle()))
                return false;
            if (entity->GetHandle() == carried_ref) return false;
            return !mob->GameWorld()->IsCarriedEntity(*entity);
        });
}

bool CLeafcutterSoldierController::IsTargetUnavailable(CMobBase* mob, const CEntity* target, float search_range,
                                                        float dt, float& los_check_timer, SEntityHandle ignored_ref,
                                                        SEntityHandle ignored_owner_ref)
{
    const auto* target_mob = dynamic_cast<const CMobBase*>(target);
    if (!target_mob || target_mob->GetMobType() != EMobType::LeafPiece)
        return CMeleeController::IsTargetUnavailable(mob, target, search_range, dt, los_check_timer, ignored_ref,
                                                     ignored_owner_ref);

    if (!IsEligibleLeafPiece(mob, target)) return true;
    const float retention_range = std::max(0.f, search_range);
    if (TargetEdgeDistanceSq(mob, target) > retention_range * retention_range) return true;

    los_check_timer += dt;
    if (los_check_timer < game_config::melee_target_los_recheck_interval) return false;
    los_check_timer = 0.f;
    return IsMeleeTargetBlockedByWall(mob, target);
}

bool CLeafcutterSoldierController::IsEligibleLeafPiece(const CMobBase* mob, const CEntity* entity,
                                                       bool reject_carried) const
{
    if (!mob || !entity || entity == mob || !mob->SharesPlane(*entity) || entity->IsMarkedForDes() ||
        entity->IsDead())
        return false;

    const auto* leaf_piece = dynamic_cast<const CMobBase*>(entity);
    if (!leaf_piece || leaf_piece->GetMobType() != EMobType::LeafPiece) return false;
    if (reject_carried && mob->GameWorld()->IsCarriedEntity(*leaf_piece)) return false;

    const int common_level = GetLevel(ERarity::Common);
    const int soldier_level = std::max(common_level, GetLevel(mob->GetRarity()));
    const int minimum_leaf_level = std::max(common_level, soldier_level - 1);
    const int leaf_level = GetLevel(leaf_piece->GetRarity());
    return leaf_level >= minimum_leaf_level && leaf_level <= soldier_level;
}

void CLeafcutterSoldierController::ClearLeafPieceTarget()
{
    m_leaf_piece_target_ref = {};
}

void CLeafcutterSoldierController::SetLeafPieceTarget(CEntity* leaf_piece)
{
    if (!leaf_piece || !leaf_piece->GameWorld())
    {
        ClearLeafPieceTarget();
        return;
    }

    m_leaf_piece_target_ref = leaf_piece->GetHandle();
}

bool CLeafcutterSoldierController::CanCarry(const CMobBase* mob, const CEntity* carried) const
{
    return IsEligibleLeafPiece(mob, carried, true);
}

float CLeafcutterSoldierController::CarryContactRadius(const CMobBase* mob, const CEntity* carried) const
{
    (void)carried;
    return std::max(0.f, mob->Radius() * game_config::mob_leafcutter_soldier_leaf_piece_attack_radius_multiplier);
}

float CLeafcutterSoldierController::CarryPickupCooldown() const
{
    return std::max(0.f, game_config::mob_leafcutter_soldier_leaf_piece_attack_interval);
}

void CLeafcutterSoldierController::OnCarryChanged(CMobBase* mob, CEntity* carried, bool now_carrying)
{
    (void)mob;
    (void)carried;
    if (!now_carrying) return;
    ClearTarget();
    ClearLeafPieceTarget();
    m_has_random_target_pos = false;
    m_random_idle = false;
    m_random_idle_timer = 0.f;
}

void CLeafcutterSoldierController::OnTick(CMobBase* mob, float dt)
{
    if (!mob || !mob->GameWorld()) return;

    TickCarried(mob, dt);
    CEntity* carried = GetCarried(mob);

    CEntity* target = ResolveTarget(mob);
    CEntity* leaf_piece_target = ResolveLeafPieceTarget(mob);
    if (!carried && !target && leaf_piece_target)
    {
        SetTarget(leaf_piece_target);
        target = ResolveTarget(mob);
    }
    if (carried || !leaf_piece_target) ClearLeafPieceTarget();

    const bool was_carrying = carried != nullptr;
    const float previous_angle = mob->FacingAngle();
    const bool had_facing = mob->HasFacing();
    CMeleeController::OnTick(mob, dt);
    if (was_carrying) ApplyCarryingTurn(mob, previous_angle, had_facing, dt);

    target = ResolveTarget(mob);
    const auto* target_mob = dynamic_cast<const CMobBase*>(target);
    const bool targeting_leaf_piece = target_mob && target_mob->GetMobType() == EMobType::LeafPiece;
    if (targeting_leaf_piece) SetLeafPieceTarget(target);
    else ClearLeafPieceTarget();

}

void CLeafcutterSoldierController::OnActions(CMobBase* mob, float)
{
    if (!mob || mob->IsDead() || mob->IsMarkedForDes() || GetCarried(mob)) return;
    if (auto* target = ResolveLeafPieceTarget(mob)) TryPickup(mob, target);
}

void CMeleeController::OnWorldChanged(CMobBase* mob)
{
    ClearTarget(); ResetWanderProgress();
    m_target_pos = mob ? mob->Pos() : florrbt::Vector2f{};
    m_has_random_target_pos = false; m_random_idle = false; m_random_idle_timer = 0.f;
    m_target_scan_cooldown = m_honey_target_scan_cooldown = -1;
}

CEntity* CSummonedMeleeController::GetOwner(CGameWorld* world) const
{
    if (!world || !m_owner_ref.IsValid()) return nullptr;
    return world->ResolveEntity(m_owner_ref);
}

bool CSummonedMeleeController::IsOwnedBy(const CEntity* entity) const
{
    return entity && m_owner_ref.RefersTo(entity->GetHandle());
}

void CSummonedMeleeController::OnTick(CMobBase* mob, float dt)
{
    if (!mob || !mob->GameWorld())
    {
        return;
    }

    if (m_owner_lost)
    {
        CMeleeController::OnTick(mob, dt);
        return;
    }

    CEntity* owner = GetOwner(mob->GameWorld());
    if (!owner || owner->IsMarkedForDes() || owner->IsDead())
    {
        if (m_persist_after_owner_death)
        {
            m_owner_lost = true;
            LoseTarget(mob);
            CMeleeController::OnTick(mob, dt);
            return;
        }
        mob->MarkForDestroy(EEntityRemovalReason::OwnerRemoved);
        return;
    }

    float owner_dist_sq = DistanceSq(mob->Pos(), owner->Pos());
    float range_scale = std::max(1.f, mob->Radius() / std::max(1.f, game_config::mob_summoned_beetle_radius));
    float hard_range = game_config::mob_summoned_beetle_hard_range * range_scale;
    if (m_leash && owner_dist_sq > hard_range * hard_range)
    {
        mob->MarkForDestroy(EEntityRemovalReason::Despawned);
        return;
    }

    float follow_range = game_config::mob_summoned_beetle_follow_range * range_scale;
    if (m_leash && owner_dist_sq > follow_range * follow_range)
    {
        SetTarget(owner);
        m_target_pos = owner->Pos();
        m_target_radius = owner->Radius();
        m_has_random_target_pos = true;
        m_random_idle = false;
        m_random_idle_timer = 0.f;
        m_change_target_count = 0.f;
        mob->MoveTowards(owner->Pos(), dt, m_target_radius);
        return;
    }

    const SMobStats* stats = mob->GetFinalStats();
    if (!stats) return;

    m_change_target_count += dt;
    CEntity* target = ResolveTarget(mob);

    SEntityHandle owner_owner_ref;
    if (auto* owner_projectile = dynamic_cast<CProjectile*>(owner))
    {
        CEntity* root_owner = owner_projectile->GetOwner();
        owner_owner_ref = root_owner ? root_owner->GetHandle() : SEntityHandle{};
    }

    float search_range = stats->horizon * game_config::mob_summoned_search_range_multiplier;
    bool target_invalid =
        target && IsCurrentMeleeTargetUnavailable(mob, target, search_range, dt, m_target_los_check_timer,
                                                   GetOwnerRef(), owner_owner_ref, false);
    if (target_invalid)
    {
        LoseTarget(mob);
        target = nullptr;
    }
    if (TryAcquireHoneyTarget(mob, search_range, owner->GetHandle(), owner_owner_ref))
    {
        target = ResolveTarget(mob);
        target_invalid = false;
    }
    bool reached_random_target = !target && ReachedOrStalledRandomTarget(mob, dt);
    if (!target && m_has_random_target_pos && !reached_random_target &&
        TryAcquireWanderTarget(mob, search_range, owner->GetHandle(), owner_owner_ref))
        target = ResolveTarget(mob);

    const bool switch_random_target =
        !target && !reached_random_target && ShouldSwitchRandomWanderTarget(dt);

    if (target_invalid || !m_has_random_target_pos || reached_random_target ||
        switch_random_target)
    {
        m_change_target_count = 0.f;
        m_target_los_check_timer = 0.f;
        m_has_random_target_pos = false;
        m_random_idle = false;
        m_random_idle_timer = 0.f;

        if (TryAcquireWanderTarget(mob, search_range, owner->GetHandle(), owner_owner_ref))
            target = ResolveTarget(mob);
        else
        {
            float wander_half_range = std::max(mob->Radius() * game_config::mob_summoned_wander_radius_multiplier,
                                               follow_range * game_config::mob_summoned_wander_follow_range_multiplier);
            PickRandomTargetPosNear(mob, owner->Pos(), wander_half_range);
        }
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
