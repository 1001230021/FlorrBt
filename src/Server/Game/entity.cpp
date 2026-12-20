#include "entity.h"
#include "../../Shared/config/mob_config.h"
#include "../../Shared/config/world_config.h"
#include "../../Shared/circle_contact.h"
#include "gameworld.h"
#include "entities/flower.h"
#include "entities/projectile.h"
#include "gamecontext.h"
#include "player.h"
#include "states/states.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

CGameContext* CEntity::GameContext() { return m_p_game_world ? m_p_game_world->GameContext() : nullptr; }

float CEntity::DetachmentThreshold() const
{
    if (!IsEntityType(EEntityType::Mob)) return std::numeric_limits<float>::infinity();
    const auto* mob = dynamic_cast<const CMobBase*>(this);
    return mob && mob->GetMobType() == EMobType::Ghost ? 0.56f : ghost_detachment_value;
}

void CEntity::RestorePlaneState(EWorldPlane plane, SDetachmentState state)
{
    (void)plane;
    state.value = std::isfinite(state.value) ? std::clamp(state.value, 0.f, 1.f) : 0.f;
    state.lock_remaining = std::isfinite(state.lock_remaining) ? std::max(0.f, state.lock_remaining) : 0.f;
    state.deferred_delta = std::isfinite(state.deferred_delta)
        ? std::clamp(state.deferred_delta, -1.0e9, 1.0e9) : 0.0;
    if (state.lock_slot < -1 || state.lock_slot > 255 ||
        (state.lock_slot >= 0 && (!state.lock_slot_epoch ||
         !IsKnownRarity(static_cast<ERarity>(state.lock_rarity)))))
        state.lock_slot = -1;
    if (state.lock_slot < 0)
    {
        state.deferred_delta = 0.0;
        state.lock_slot_epoch = 0;
        state.lock_rarity = 0;
    }
    if (state.phase == EDetachmentPhase::Aggregate)
    {
        state.value = std::clamp(state.value, 0.f, 1.f);
        state.ClearDeferredLock();
    }
    m_detachment = state;
}

bool CEntity::SetDetachmentValue(float value)
{
    if (!std::isfinite(value) || value < 0.f || value > 1.f || IsDead() || IsMarkedForDes() ||
        m_detachment.phase == EDetachmentPhase::Aggregate)
        return false;
    if (m_detachment.Locked())
        return m_detachment.HasDeferredLock() &&
               m_detachment.RecordDeferredDelta(static_cast<double>(value) - m_detachment.value) != 0.0;
    const float threshold = DetachmentThreshold();
    m_detachment.value = value;
    m_detachment.phase = value >= threshold ? EDetachmentPhase::Collapsing : EDetachmentPhase::Stable;
    return true;
}

bool CEntity::ApplyDetachmentDelta(float delta)
{
    return !IsDead() && !IsMarkedForDes() && m_detachment.Apply(delta, DetachmentThreshold());
}

double CEntity::TransferDetachment(double delta)
{
    if (!std::isfinite(delta) || delta == 0.0 || IsDead() || IsMarkedForDes() ||
        !IsEntityType(EEntityType::Mob) || m_detachment.phase == EDetachmentPhase::Aggregate ||
        m_detachment.ReadyToTransform())
        return 0.0;
    if (m_detachment.Locked())
        return m_detachment.HasDeferredLock() ? m_detachment.RecordDeferredDelta(delta) : 0.0;

    const float previous = m_detachment.value;
    const double bounded = std::clamp(static_cast<double>(previous) + delta, 0.0, 1.0);
    float next = static_cast<float>(bounded);
    if ((delta > 0.0 && static_cast<double>(next) > bounded) ||
        (delta < 0.0 && static_cast<double>(next) < bounded))
        next = std::nextafter(next, previous);
    m_detachment.value = next;
    m_detachment.phase = m_detachment.value >= DetachmentThreshold()
        ? EDetachmentPhase::Collapsing : EDetachmentPhase::Stable;
    return static_cast<double>(m_detachment.value) - previous;
}

float CEntity::RefundDetachment(float amount)
{
    if (!std::isfinite(amount) || amount <= 0.f || IsDead() || IsMarkedForDes() ||
        !IsEntityType(EEntityType::Mob) || m_detachment.phase == EDetachmentPhase::Aggregate)
        return 0.f;
    if (m_detachment.Locked())
        return m_detachment.HasDeferredLock()
            ? static_cast<float>(m_detachment.RecordDeferredDelta(amount)) : 0.f;
    const float previous = m_detachment.value;
    m_detachment.value = std::clamp(previous + amount, 0.f, 1.f);
    // Restoring spent resource does not reverse an already-started collapse.
    m_detachment.CheckThreshold(DetachmentThreshold());
    return m_detachment.value - previous;
}

bool CEntity::TrySpendDetachment(float amount)
{
    return CanSpendDetachment(amount) && ApplyDetachmentDelta(-amount);
}

bool CEntity::CanSpendDetachment(float amount) const
{
    const double available = std::clamp(static_cast<double>(m_detachment.value) +
        m_detachment.DeferredDelta(), 0.0, 1.0);
    return std::isfinite(amount) && amount > 0.f && available >= amount &&
           (!m_detachment.Locked() || m_detachment.HasDeferredLock()) &&
           (m_detachment.phase == EDetachmentPhase::Stable || m_detachment.HasDeferredLock()) &&
           !IsDead() && !IsMarkedForDes() && IsEntityType(EEntityType::Mob);
}

bool CEntity::TryLockDetachment(float seconds, int slot, std::uint64_t slot_epoch, ERarity rarity)
{
    if (!std::isfinite(seconds) || seconds <= 0.f || IsDead() || IsMarkedForDes() ||
        !IsEntityType(EEntityType::Mob) || m_detachment.Locked() || m_detachment.HasDeferredLock() ||
        m_detachment.phase == EDetachmentPhase::Aggregate)
        return false;
    m_detachment.lock_remaining = seconds;
    if (slot >= 0 && slot <= 255 && IsKnownRarity(rarity))
    {
        m_detachment.deferred_delta = 0.0;
        m_detachment.lock_slot = slot;
        m_detachment.lock_slot_epoch = slot_epoch;
        m_detachment.lock_rarity = static_cast<std::uint8_t>(rarity);
    }
    else
    {
        m_detachment.deferred_delta = 0.0;
        m_detachment.lock_slot = -1;
        m_detachment.lock_slot_epoch = 0;
        m_detachment.lock_rarity = 0;
    }
    return true;
}

void CEntity::Tick(float dt)
{
    if (!std::isfinite(dt) || dt < 0.f) return;
    if (GameWorld() && !GameWorld()->CanSimulateThisTick(*this)) return;
    for (const auto phase : {ETickPhase::Begin, ETickPhase::Intent, ETickPhase::Forces, ETickPhase::Motion,
                            ETickPhase::Constraints, ETickPhase::Environment, ETickPhase::Actions, ETickPhase::Requests, ETickPhase::Effects})
        TickPhase(phase, dt);
}

void CEntity::TickPhase(ETickPhase phase, float dt)
{
    if (IsMarkedForDes()) return;
    switch (phase)
    {
    case ETickPhase::Begin: m_presentation.Advance(dt); OnTickBegin(dt); break;
    case ETickPhase::Intent: OnTickIntent(dt); break;
    case ETickPhase::Forces: OnTickForces(dt); break;
    case ETickPhase::Motion: OnTickMotion(dt); break;
    case ETickPhase::Constraints: OnTickConstraints(dt); break;
    case ETickPhase::Environment: OnTickEnvironment(dt); break;
    case ETickPhase::Actions: OnTickActions(dt); break;
    case ETickPhase::Requests: OnTickActionRequests(dt); break;
    case ETickPhase::Effects: OnTickEffects(dt); break;
    }
}

SEntityHandle CEntity::GetHandle() const
{
    if (!m_p_game_world || m_id < 0 || m_generation == 0) return {};
    return { m_id, m_generation, m_p_game_world->GetId(), m_p_game_world->GetInstanceGeneration() };
}

void CEntity::MarkForDestroy(EEntityRemovalReason reason)
{
    if (!IsMarkedForDes() || reason == EEntityRemovalReason::Defeated)
        m_removal_reason = reason;
    IsMarkedForDes() = true;
    if (m_p_game_world) m_p_game_world->QueueEntityForCleanup(this);
}

void CEntity::CancelDestroy()
{
    IsMarkedForDes() = false;
    m_removal_reason = EEntityRemovalReason::Despawned;
}

bool CEntity::IsCollision(const CEntity& other) const
{
    if (!SharesPlane(other) || !std::isfinite(Pos().x) || !std::isfinite(Pos().y) || !std::isfinite(other.Pos().x) ||
        !std::isfinite(other.Pos().y) || !std::isfinite(Radius()) || !std::isfinite(other.Radius()))
        return false;
    florrbt::Vector2f diff = Pos() - other.Pos();
    float dist_sq = diff.x * diff.x + diff.y * diff.y;
    float radius_sum = Radius() + other.Radius();
    return dist_sq <= radius_sum * radius_sum;
}

void CEntity::TakeDamage(float dmg, CEntity* attacker, EDamageType damage_type)
{
    if (!std::isfinite(dmg) || dmg <= 0.f) return;
    if (!CanDealDamageToTarget(attacker, this)) return;
    if (attacker && attacker != this && BlocksNullifiedInteraction(attacker, this)) return;
    auto* events = GameWorld() ? &GameWorld()->CombatEvents() : nullptr;
    CCombatEventScope scope(events);
    if (events)
    {
        events->Touch(*this);
        if (attacker) events->Touch(*attacker);
    }
    const float previous_health = Health();
    OnTakeDamage(dmg, attacker, damage_type);
    if (attacker && Health() < previous_health)
    {
        if (GameContext())
            if (auto* player = GameContext()->FindPlayerFromEntity(attacker))
                if (auto* entity = player->GetEntity()) attacker = entity;
        m_last_damage_source = attacker->GetHandle();
    }
    if (IsDead() && IsMarkedForDes() && RemovalReason() == EEntityRemovalReason::Defeated) NotifyDefeatOnce();
}

bool CanDealDamageToTarget(const CEntity* source, const CEntity* target)
{
    if (!target) return false;
    if (source && !source->SharesPlane(*target)) return false;
    // 投射物与花瓣继承来源的伤害限制；限制深度，拒绝损坏的循环归属。
    for (int depth = 0; source && depth < 8; ++depth)
    {
        if (!source->CanDealDamageTo(*target)) return false;
        const auto* projectile = dynamic_cast<const CProjectile*>(source);
        if (!projectile) return true;
        source = projectile->GetOwner();
    }
    return source == nullptr;
}

void CEntity::NotifyDefeatOnce()
{
    if (m_defeat_notified || !IsEntityType(EEntityType::Mob) || HasTag(EEntityTag::NoDefeatRewards) ||
        RemovalReason() != EEntityRemovalReason::Defeated || !GameWorld()) return;
    GameWorld()->GameplayEvents().Publish(SEnemyDefeated{
        CaptureGameplaySubject(*GameWorld(), m_last_damage_source), GetHandle(), GetNetworkType(), Rarity()});
    m_defeat_notified = true;
    CEntity* source = GameWorld()->ResolveEntity(m_last_damage_source);
    if (source == this) return;
    if (auto* flower = dynamic_cast<CFlower*>(source)) flower->NotifyKilledEntity(this);
}

void CEntity::OnTakeDamage(float dmg, CEntity*, EDamageType)
{
    if (!std::isfinite(dmg)) return;
    dmg = std::max(0.f, dmg);
    if (dmg <= 0.f) return;

    Health() -= dmg;
    if (Health() <= 0.f)
    {
        Health() = 0.f;
        MarkForDestroy(EEntityRemovalReason::Defeated);
    }
}

void CEntity::OnCollision(CEntity* other)
{
    if (!other) return;
    if (!std::isfinite(Pos().x) || !std::isfinite(Pos().y) || !std::isfinite(other->Pos().x) ||
        !std::isfinite(other->Pos().y) || !std::isfinite(Radius()) || !std::isfinite(other->Radius()))
        return;

    florrbt::Vector2f diff = Pos() - other->Pos();
    float dist = std::sqrt(diff.x * diff.x + diff.y * diff.y);
    float overlap = (Radius() + other->Radius()) - dist;
    if (overlap <= 0.0f) return;

    florrbt::Vector2f normal;
    if (dist > game_config::entity_collision_epsilon)
    {
        normal = diff / dist;
    } else
    {
        const std::uint32_t low_id = static_cast<std::uint32_t>(std::min(Id(), other->Id()));
        const std::uint32_t high_id = static_cast<std::uint32_t>(std::max(Id(), other->Id()));
        const std::uint32_t seed = low_id * 1103515245u + high_id * 2654435761u;
        const float angle = static_cast<float>(seed % 6283u) / 1000.f;
        normal = { std::cos(angle), std::sin(angle) };
        if (Id() > other->Id()) normal = -normal;
    }

    const bool self_locked = IsCollisionPositionLocked();
    const bool other_locked = other->IsCollisionPositionLocked();
    if (self_locked && other_locked) return;

    const auto weights = florrbt::ComputeCircleContactWeights(Mass(), other->Mass(), self_locked, other_locked,
                                                             game_config::mob_contact_mass_exponent);

    float separation = overlap + game_config::entity_collision_epsilon;
    Pos() += normal * separation * weights.lhs;
    other->Pos() -= normal * separation * weights.rhs;
}
