#include "gameworld_internal.h"

using namespace gameworld_detail;

namespace gameworld_detail
{
florrbt::Vector2f WallPoint(const FlorrBtMap::Point& point)
{ return { point.x, point.y }; }

float Dot(florrbt::Vector2f a, florrbt::Vector2f b)
{ return a.x * b.x + a.y * b.y; }

float Cross(florrbt::Vector2f a, florrbt::Vector2f b)
{ return a.x * b.y - a.y * b.x; }

florrbt::Vector2f NormalizeOrZero(florrbt::Vector2f value)
{
    float len = Length(value);
    if (len <= game_config::entity_collision_epsilon) return { 0.f, 0.f };
    return value / len;
}

florrbt::Vector2f GetEntityVelocity(CEntity& entity)
{
    if (auto* mob = dynamic_cast<CMobBase*>(&entity)) return mob->m_vel;
    if (auto* projectile = dynamic_cast<CProjectile*>(&entity)) return projectile->m_vel;
    return { 0.f, 0.f };
}

void SetEntityVelocity(CEntity& entity, florrbt::Vector2f velocity)
{
    if (auto* mob = dynamic_cast<CMobBase*>(&entity))
    {
        mob->m_vel = velocity;
        return;
    }
    if (auto* projectile = dynamic_cast<CProjectile*>(&entity)) projectile->m_vel = velocity;
}

bool ResolveWaxMobHardCollision(const collision_entity_view& lhs, const collision_entity_view& rhs)
{
    CEntity* wax = nullptr;
    CMobBase* mob = nullptr;
    CFlower* flower = nullptr;
    if (lhs.IsWax())
    {
        wax = lhs.entity;
        mob = rhs.mob;
        flower = rhs.flower;
    } else if (rhs.IsWax())
    {
        wax = rhs.entity;
        mob = lhs.mob;
        flower = lhs.flower;
    }

    if (!wax || !mob) return false;

    florrbt::Vector2f delta = mob->Pos() - wax->Pos();
    float distance = Length(delta);
    float overlap = mob->Radius() + wax->Radius() - distance;
    if (overlap <= 0.f) return true;

    florrbt::Vector2f normal = NormalizeOrZero(delta);
    if (LengthSq(normal) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        normal = NormalizeOrZero(mob->PrevPos() - wax->Pos());
    if (LengthSq(normal) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        normal = NormalizeOrZero(-GetEntityVelocity(*mob));
    if (LengthSq(normal) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        normal = { 1.f, 0.f };

    if (flower)
    {
        // 花朵推开 Wax 时只移动 Wax。
        wax->Pos() -= normal * (overlap + game_config::entity_collision_epsilon);
        florrbt::Vector2f wax_vel = GetEntityVelocity(*wax);
        float wax_inward_speed = Dot(wax_vel, normal);
        if (wax_inward_speed > 0.f) SetEntityVelocity(*wax, wax_vel - normal * wax_inward_speed);
        return true;
    }

    const auto wax_velocity = GetEntityVelocity(*wax);
    const float wax_approach = Dot(wax_velocity, normal);
    const float mob_approach = Dot(mob->m_vel, -normal);
    // Wax 使用原始质量权重，不套用普通生物的质量指数；主动挤入接触时由生物承担主要分离和冲量。
    const auto weights = florrbt::ComputeWaxContactWeights(wax->Mass(), mob->Mass(),
        mob->IsCollisionPositionLocked(), 1.f,
        wax_approach > 0.f || mob_approach > 0.f, game_config::default_wax_passive_push_fraction);
    const auto wax_before = wax->Pos(), mob_before = mob->Pos();
    auto velocity = wax_velocity;
    florrbt::ResolveCircleContact(wax->Pos(), velocity, wax->Radius(), weights.lhs,
        mob->Pos(), mob->m_vel, mob->Radius(), weights.rhs);
    SetEntityVelocity(*wax, velocity);
    ConstrainContactDisplacement(*wax, wax_before);
    ConstrainContactDisplacement(*mob, mob_before);
    return true;
}

bool BounceFiredCarrotFromEntity(CPetal* petal, const CEntity* target)
{
    if (!petal || petal->GetPetalType() != EPetalType::Carrot) return false;
    auto* missile = dynamic_cast<CMissilePetal*>(petal);
    if (!missile || !target || !missile->m_fired) return false;

    florrbt::Vector2f normal = NormalizeOrZero(missile->Pos() - target->Pos());
    if (LengthSq(normal) <= game_config::entity_collision_epsilon) normal = NormalizeOrZero(-missile->m_vel);
    if (LengthSq(normal) <= game_config::entity_collision_epsilon) normal = { 1.f, 0.f };

    if (Dot(missile->m_vel, normal) > 0.f) normal = -normal;

    florrbt::Vector2f old_vel = missile->m_vel;
    float speed = Length(old_vel);
    float into_entity = Dot(old_vel, normal);
    missile->Pos() =
        target->Pos() + normal * (target->Radius() + missile->Radius() + game_config::entity_projectile_contact_skin);
    missile->m_vel = old_vel - normal * (2.f * into_entity);
    if (LengthSq(missile->m_vel) <= game_config::entity_collision_epsilon &&
        speed > game_config::entity_collision_epsilon)
        missile->m_vel = normal * speed;
    if (LengthSq(missile->m_vel) > game_config::entity_collision_epsilon)
    {
        missile->FacingAngle() = std::atan2(missile->m_vel.y, missile->m_vel.x);
        missile->HasFacing() = true;
    }
    return true;
}

float EffectivePetalReload(const CPetal* petal)
{
    if (!petal) return 0.f;

    float reload = petal->m_final_petal_stats.reload;
    auto* flower = dynamic_cast<CFlower*>(petal->GetOwner());
    if (flower && flower->GetFinalStats())
    {
        float multiplier = std::max(game_config::default_petal_reload_multiplier_min,
                                    flower->GetFinalStats()->petal_reload_multiplier);
        reload = petal->m_base_petal_stats.reload * multiplier;
    }
    return std::max(0.f, reload);
}

int CalculatePetalHitCount(CPetal* petal, const CEntity* target, float dt)
{
    if (!petal || !target || dt <= 0.f) return 1;
    if (petal->GetPetalType() == EPetalType::Carrot || petal->GetPetalType() == EPetalType::Missile)
    {
        if (const auto* missile = dynamic_cast<const CMissilePetal*>(petal); missile && missile->m_fired) return 1;
    }

    float reload = EffectivePetalReload(petal);
    if (reload <= game_config::entity_collision_epsilon || reload >= dt) return 1;

    const SEntityHandle target_handle = target->GetHandle();
    if (!target_handle.IsValid()) return 1;

    float& credit = petal->m_hit_credits[target_handle];
    float total = credit + dt / reload;
    int hits = static_cast<int>(std::floor(total));
    credit = total - static_cast<float>(hits);
    return std::clamp(hits, 1, std::max(1, game_config::entity_max_hits_per_tick));
}

bool UsesPetalPhysicalHitCompensation(const CPetal* petal)
{
    if (!petal) return false;

    switch (petal->GetPetalType())
    {
    case EPetalType::Basic:
    case EPetalType::Bone:
    case EPetalType::Cogwheel:
    case EPetalType::Dust:
    case EPetalType::Heavy:
    case EPetalType::Faster:
    case EPetalType::Pincer:
    case EPetalType::Stinger:
    case EPetalType::Wing:
    case EPetalType::Sawblade:
    case EPetalType::Light:
    case EPetalType::Leaf:
    case EPetalType::Rock:
    case EPetalType::Cactus:
    case EPetalType::Corn:
    case EPetalType::Dandelion:
    case EPetalType::Orange:
    case EPetalType::Rice:
    case EPetalType::Soil:
        return true;
    default:
        return false;
    }
}

int PhysicalHitCountForTick(const CEntity* attacker, const CEntity* target)
{
    if (!attacker || !target) return 1;

    florrbt::Vector2f attacker_delta = attacker->Pos() - attacker->PrevPos();
    florrbt::Vector2f target_delta = target->Pos() - target->PrevPos();
    float relative_sweep = Length(attacker_delta - target_delta);
    float hit_spacing =
        std::max(game_config::entity_hit_spacing_min,
                 std::min(attacker->Radius(), target->Radius()) * game_config::entity_hit_spacing_radius_multiplier);

    int hits = 1 + static_cast<int>(std::floor(relative_sweep / hit_spacing));
    return std::clamp(hits, 1, std::max(1, game_config::entity_max_physical_hits_per_tick));
}

int CalculatePetalPhysicalHitCount(CPetal* petal, const CEntity* target, float dt)
{
    int hit_count = CalculatePetalHitCount(petal, target, dt);
    if (UsesPetalPhysicalHitCompensation(petal))
        hit_count = std::max(hit_count, PhysicalHitCountForTick(petal, target));
    return hit_count;
}

void ApplyPhysicalDamageHits(CEntity* target, float damage, CEntity* attacker, int hit_count,
                             const CEntity* collision_source)
{
    if (!target || damage <= 0.f) return;

    const CEntity* source = collision_source ? collision_source : attacker;
    const int total_hit_count = CollisionDamageHitCount(source, hit_count);
    for (int hit = 0; hit < total_hit_count; ++hit)
    {
        if (target->IsDead() || target->Health() <= 0.f) break;
        target->TakeDamage(damage, attacker, EDamageType::Normal);
    }
}

float CalculatePetalContactDamage(CPetal* petal, CEntity* target)
{
    if (!petal || !target) return 0.f;

    float damage = petal->m_final_petal_stats.damage;
    const CPetalPrototype* proto = FindPetalPrototype(petal->GetPetalType());
    if (proto && proto->m_p_behavior) proto->m_p_behavior->OnPetalHit(petal, petal->GetRarity(), target, damage);
    return damage;
}

void RefreshAttachedMissileTransforms(const std::vector<CEntity*>& entities)
{
    for (CEntity* entity : entities)
    {
        auto* missile = dynamic_cast<CMissile*>(entity);
        if (!missile || !missile->IsAttachedToOwner() || missile->IsMarkedForDes()) continue;
        if (!missile->RefreshAttachedTransform()) missile->MarkForDestroy(EEntityRemovalReason::OwnerRemoved);
    }
}

void DealPetalContact(CPetal* petal, CEntity* target, float damage)
{
    const auto* proto = FindPetalPrototype(petal->GetPetalType());
    const auto kind = proto && proto->m_p_behavior ? proto->m_p_behavior->GetPetalDamageType(petal) : EDamageType::Normal;
    const float before = target->Health();
    target->TakeDamage(damage, GetExpansionPetalDamageOwner(petal), kind);
    const float applied = std::clamp(before - target->Health(), 0.f, std::max(0.f, before));
    if (applied > 0.f && proto && proto->m_p_behavior)
        if (auto* flower = dynamic_cast<CFlower*>(petal->GetOwner()))
            proto->m_p_behavior->OnPetalDamageDealt(petal, petal->GetRarity(), flower, target, applied, kind);
}

void ApplyPetalMobContact(CPetal* petal, CMobBase* mob, float dt)
{
    if (!petal || !mob) return;
    if (ResolvePhantomFangContact(*petal, *mob)) return;
    if (petal->GetPetalType() == EPetalType::Basic && petal->GameWorld()->PallidEnabled() &&
        CanDealDamageToTarget(petal, mob))
        mob->ApplyDetachmentDelta(mob->Detachment().value * std::expm1(-3.f * dt));

    const int hit_multiplier = std::max(1, game_config::entity_petal_mob_hit_multiplier);
    const int petal_hit_count = ScaleCollisionHitCount(
        CollisionDamageHitCount(petal, CalculatePetalPhysicalHitCount(petal, mob, dt)), hit_multiplier);
    const int mob_hit_count = ScaleCollisionHitCount(PhysicalHitCountForTick(mob, petal), hit_multiplier);
    const int exchange_count = std::max(petal_hit_count, mob_hit_count);
    const SMobStats* mob_stats = mob->GetFinalStats();
    bool petal_can_deal_damage = true;

    for (int hit = 0; hit < exchange_count; ++hit)
    {
        if (!CollisionPairUsableForPetalContact(petal, mob)) break;

        // 先确定双方伤害，再结算；致死 Stinger 命中不能取消当前接触中已经成立的反击。
        float petal_damage = 0.f;
        if (petal_can_deal_damage && hit < petal_hit_count)
        {
            petal_damage = CalculatePetalContactDamage(petal, mob);
            if (petal_damage <= 0.f) petal_can_deal_damage = false;
        }

        const float mob_damage = mob_stats && mob_stats->damage > 0.f && hit < mob_hit_count
                                     ? mob_stats->damage
                                     : 0.f;

        // 即使第一侧伤害标记端点移除，仍完成本次双向交换；下一次接触重新筛选。
        if (petal_damage > 0.f) DealPetalContact(petal, mob, petal_damage);
        if (mob_damage > 0.f) petal->TakeDamage(mob_damage, mob, EDamageType::Normal);
    }
}

void ApplyPetalPetalContact(CPetal* lhs, CPetal* rhs, float dt)
{
    if (!lhs || !rhs) return;

    const int lhs_hit_count = CollisionDamageHitCount(lhs, CalculatePetalPhysicalHitCount(lhs, rhs, dt));
    const int rhs_hit_count = CollisionDamageHitCount(rhs, CalculatePetalPhysicalHitCount(rhs, lhs, dt));
    const int exchange_count = std::max(lhs_hit_count, rhs_hit_count);
    bool lhs_can_deal_damage = true;
    bool rhs_can_deal_damage = true;

    for (int hit = 0; hit < exchange_count; ++hit)
    {
        if (!CollisionPairAlive(lhs, rhs)) break;

        float lhs_damage = 0.f;
        if (lhs_can_deal_damage && hit < lhs_hit_count)
        {
            lhs_damage = CalculatePetalContactDamage(lhs, rhs);
            if (lhs_damage <= 0.f) lhs_can_deal_damage = false;
        }

        float rhs_damage = 0.f;
        if (rhs_can_deal_damage && hit < rhs_hit_count)
        {
            rhs_damage = CalculatePetalContactDamage(rhs, lhs);
            if (rhs_damage <= 0.f) rhs_can_deal_damage = false;
        }

        // 双方攻击先于伤害回调确定，保证致死接触对称。
        if (lhs_damage > 0.f) DealPetalContact(lhs, rhs, lhs_damage);
        if (rhs_damage > 0.f) DealPetalContact(rhs, lhs, rhs_damage);
    }
}

void ApplyContactDamageToMissile(CMissile* missile, const collision_entity_view& target, float dt)
{
    if (!missile || !target.entity) return;

    if (CPetal* petal = target.petal)
    {
        const int hit_count = CalculatePetalPhysicalHitCount(petal, missile, dt);
        const float damage = CalculatePetalContactDamage(petal, missile);
        for (int hit = 0; hit < CollisionDamageHitCount(petal, hit_count) && CollisionPairAlive(petal, missile); ++hit)
            if (damage > 0.f) DealPetalContact(petal, missile, damage);
        return;
    }

    if (CProjectile* projectile = target.projectile)
    {
        const float damage = target.ProjectileDamage();
        if (damage > 0.f) ApplyPhysicalDamageHits(missile, damage, projectile->GetOwner(), 1, projectile);
        return;
    }

    if (CMobBase* mob = target.mob)
    {
        if (const SMobStats* stats = mob->GetFinalStats())
        {
            if (stats->damage > 0.f)
                ApplyPhysicalDamageHits(missile, stats->damage, mob, PhysicalHitCountForTick(mob, missile));
        }
        return;
    }
}

bool ApplyAttachedMissileContact(CMissile* missile, const collision_entity_view& target, float dt)
{
    if (!missile || !target.entity || !missile->IsAttachedToOwner() ||
        IsProjectileOwnerCollision(missile, target.entity))
        return false;

    const int missile_hit_count = PhysicalHitCountForTick(missile, target.entity);
    if (missile->m_damage > 0.f)
        ApplyPhysicalDamageHits(target.entity, missile->m_damage, missile->GetOwner(), missile_hit_count, missile);

    if (!CollisionPairAlive(missile, target.entity)) return true;

    ApplyContactDamageToMissile(missile, target, dt);
    return true;
}

bool ApplyFiredMissileContact(CMissile* missile, const collision_entity_view& target, float dt)
{
    if (!missile || !target.entity || missile->IsAttachedToOwner()) return false;
    bool hit_applied = false;
    const int hit_count = CollisionDamageHitCount(missile, 1);
    for (int hit = 0; hit < hit_count; ++hit)
    {
        if (target.entity->IsDead() || target.entity->IsMarkedForDes()) break;
        if (!missile->ApplyHit(target.entity)) break;
        hit_applied = true;
    }
    if (!hit_applied) return false;
    if (!CollisionPairAlive(missile, target.entity)) return true;
    ApplyContactDamageToMissile(missile, target, dt);
    return true;
}

bool ApplyMissileHit(CMissile* missile, const collision_entity_view& target, float dt)
{
    if (!missile || !target.entity || target.drop) return false;
    if (IsProjectileOwnerCollision(missile, target.entity)) return false;
    if (!target.mob && !target.petal && !target.projectile)
        return false;
    if (auto* dandelion = dynamic_cast<CDandelionMissile*>(missile))
    {
        if (target.mob) ApplyDandelionAntiHeal(target.mob, dandelion->GetRarity());
    }
    if (missile->IsAttachedToOwner()) return ApplyAttachedMissileContact(missile, target, dt);
    return ApplyFiredMissileContact(missile, target, dt);
}

bool ApplyPollenHit(CPollenProjectile* pollen, const collision_entity_view& target)
{
    if (!pollen || !target.entity || target.drop) return false;
    CMobBase* mob = target.mob;
    CPetal* petal = target.petal;
    CProjectile* projectile = target.projectile;
    if (!mob && !petal && !projectile) return false;

    bool hit_applied = false;
    const int hit_count = CollisionDamageHitCount(pollen, 1);
    for (int hit = 0; hit < hit_count; ++hit)
    {
        if (target.entity->IsDead() || target.entity->IsMarkedForDes()) break;
        if (!pollen->ApplyHit(target.entity)) break;
        hit_applied = true;
    }
    if (!hit_applied) return false;

    float retaliation = 0.f;
    CEntity* retaliation_owner = target.entity;
    if (mob)
    {
        if (const SMobStats* stats = mob->GetFinalStats()) retaliation = stats->damage;
    } else if (petal)
    {
        retaliation = CalculatePetalContactDamage(petal, pollen);
        retaliation_owner = petal->GetOwner();
    } else if (projectile)
    {
        retaliation = target.ProjectileDamage();
        retaliation_owner = projectile->GetOwner();
    }
    if (!CollisionPairAlive(pollen, target.entity)) return true;
    if (retaliation > 0.f)
    {
        if (petal)
        {
            const int hits = CollisionDamageHitCount(petal, 1);
            for (int hit = 0; hit < hits && CollisionPairAlive(petal, pollen); ++hit)
                DealPetalContact(petal, pollen, retaliation);
        }
        else ApplyPhysicalDamageHits(pollen, retaliation, retaliation_owner, 1, target.entity);
    }
    return true;
}

bool CollisionPairAlive(const CEntity* lhs, const CEntity* rhs)
{
    return lhs && rhs && !lhs->IsMarkedForDes() && !rhs->IsMarkedForDes() && lhs->CanCollide() &&
           rhs->CanCollide() && lhs->GameWorld() && lhs->GameWorld() == rhs->GameWorld();
}

bool IsPetalMobContactPair(const CEntity* lhs, const CEntity* rhs)
{
    return (dynamic_cast<const CPetal*>(lhs) && dynamic_cast<const CMobBase*>(rhs)) ||
           (dynamic_cast<const CMobBase*>(lhs) && dynamic_cast<const CPetal*>(rhs));
}

// 移除中的实体不能重新参与寻路或物理；已成立接触中的反击仍需完成。
bool CollisionPairUsableForPetalContact(const CEntity* lhs, const CEntity* rhs)
{
    if (!lhs || !rhs || lhs == rhs || !lhs->CanCollide() || !rhs->CanCollide() || !lhs->GameWorld() ||
        lhs->GameWorld() != rhs->GameWorld())
        return false;
    if (!CanDealDamageToTarget(lhs, rhs) || !CanDealDamageToTarget(rhs, lhs)) return false;
    const auto removed_by_owner = [](const CEntity* entity) {
        return entity->IsMarkedForDes() && entity->RemovalReason() == EEntityRemovalReason::OwnerRemoved;
    };
    if (removed_by_owner(lhs) || removed_by_owner(rhs)) return false;
    if ((lhs->IsMarkedForDes() || rhs->IsMarkedForDes()) && !IsPetalMobContactPair(lhs, rhs)) return false;
    return true;
}

void ApplyBodyPoison(CMobBase* attacker, CFlower* attacker_flower, CMobBase* target)
{
    if (!attacker || !target || target == attacker) return;

    if (attacker->GetMobType() == EMobType::Spider)
    {
        const int level = GetLevel(attacker->GetRarity());
        const float duration = game_config::mob_spider_poison_duration;
        const float total_poison = game_config::mob_spider_poison_total * std::pow(3.f, static_cast<float>(level - 1));
        if (duration > 0.f && total_poison > 0.f)
        {
            auto poison = std::make_unique<CPoisonState>(target, duration, total_poison / duration,
                                                         attacker->GetRarity(), attacker);
            if (poison->IsValid()) target->AddState(std::move(poison));
        }
    }

    if (!attacker_flower) return;

    const SFlowerStats* stats = attacker_flower->GetFinalStats();
    if (!stats || stats->body_poison_damage_multiplier <= 0.f || stats->body_poison_duration <= 0.f) return;

    float total_poison = stats->damage * stats->body_poison_damage_multiplier;
    float poison_per_second = total_poison / stats->body_poison_duration;
    auto poison = std::make_unique<CPoisonState>(target, stats->body_poison_duration, poison_per_second,
                                                 attacker_flower->GetRarity(), attacker_flower);
    if (poison->IsValid()) target->AddState(std::move(poison));
}

} // namespace gameworld_detail

void CGameWorld::QueuePsionicDamage(CMobBase* receiver, float damage, CEntity* attacker, EDamageType damage_type)
{
    if (!receiver || receiver->GameWorld() != this || !std::isfinite(damage) || damage <= 0.f) return;
    if (IsSharedDamageType(damage_type)) return;

    const SPsionicReceiverKey key{ receiver->GetHandle() };
    auto [it, inserted] = m_pending_psionic_damage.try_emplace(key);
    if (inserted)
    {
        it->second.origin = receiver->Pos();
        it->second.team = receiver->Team();
    }
    it->second.damage_by_source[{ attacker ? attacker->GetHandle() : SEntityHandle{}, BaseDamageType(damage_type) }] +=
        damage;
}

void CGameWorld::FlushPendingPsionicDamage()
{
    if (m_pending_psionic_damage.empty()) return;

    auto pending_damage = std::move(m_pending_psionic_damage);
    m_pending_psionic_damage.clear();
    std::vector<SPsionicReceiverKey> anchor_keys;
    anchor_keys.reserve(pending_damage.size());
    for (const auto& [key, pending] : pending_damage)
    {
        (void)pending;
        anchor_keys.push_back(key);
    }
    std::sort(anchor_keys.begin(), anchor_keys.end(), [](const SPsionicReceiverKey& lhs, const SPsionicReceiverKey& rhs) {
        if (lhs.entity_ref.id != rhs.entity_ref.id) return lhs.entity_ref.id < rhs.entity_ref.id;
        return lhs.entity_ref.generation < rhs.entity_ref.generation;
    });

    std::unordered_map<SPsionicDamageKey, float, SPsionicDamageKeyHash> distributed_damage;
    std::unordered_set<SPsionicReceiverKey, SPsionicReceiverKeyHash> assigned_targets;
    std::vector<CMobBase*> candidates;
    std::unordered_map<SPsionicSourceKey, float, SPsionicSourceKeyHash> group_damage_by_source;
    const float link_range = std::max(0.f, game_config::psionic_connection_range);
    const float link_range_sq = link_range * link_range;
    for (const SPsionicReceiverKey& anchor_key : anchor_keys)
    {
        auto anchor_it = pending_damage.find(anchor_key);
        if (anchor_it == pending_damage.end()) continue;
        const SPendingPsionicDamage anchor = anchor_it->second;
        const CEntity* anchor_entity = GetEntity(anchor_key.entity_ref);
        candidates.clear();
        m_spatial_grid.ForEachInRange(anchor.origin, link_range, [&](CEntity* entity) {
            if (!entity || entity->IsMarkedForDes() || entity->IsDead()) return;
            if (anchor_entity && !anchor_entity->SharesPlane(*entity)) return;
            if (!entity->IsEntityType(EEntityType::Mob)) return;
            auto* mob = static_cast<CMobBase*>(entity);
            if (!mob || !CheckTeam(mob->Team(), anchor.team)) return;
            if (DistanceSq(mob->Pos(), anchor.origin) > link_range_sq) return;
            if (!HasActivePsionicConnection(mob)) return;
            const SPsionicReceiverKey candidate_key{ mob->GetHandle() };
            if (!assigned_targets.insert(candidate_key).second) return;
            candidates.push_back(mob);
        });
        if (candidates.empty())
        {
            pending_damage.erase(anchor_it);
            continue;
        }
        std::sort(candidates.begin(), candidates.end(), [](const CMobBase* lhs, const CMobBase* rhs) {
            if (lhs->Id() != rhs->Id()) return lhs->Id() < rhs->Id();
            return lhs->Generation() < rhs->Generation();
        });

        group_damage_by_source.clear();
        for (CMobBase* mob : candidates)
        {
            const SPsionicReceiverKey key{ mob->GetHandle() };
            auto pending_it = pending_damage.find(key);
            if (pending_it == pending_damage.end()) continue;
            for (const auto& [source, damage] : pending_it->second.damage_by_source)
                group_damage_by_source[source] += damage;
            pending_damage.erase(pending_it);
        }

        // 锚点可能在分摊前消失，但附近连接成员仍可有效。
        auto stale_anchor = pending_damage.find(anchor_key);
        if (stale_anchor != pending_damage.end())
        {
            for (const auto& [source, damage] : stale_anchor->second.damage_by_source)
                group_damage_by_source[source] += damage;
            pending_damage.erase(stale_anchor);
        }

        const float divisor = static_cast<float>(candidates.size());
        for (const auto& [source, damage] : group_damage_by_source)
        {
            if (damage <= 0.f) continue;
            const float shared_damage = damage / divisor;
            const EDamageType shared_type = ToSharedDamageType(source.damage_type);
            for (CMobBase* mob : candidates)
            {
                const SPsionicDamageKey target{ mob->GetHandle(), source.attacker_ref, shared_type };
                distributed_damage[target] += shared_damage;
            }
        }
    }

    std::vector<std::pair<SPsionicDamageKey, float>> ordered_damage(distributed_damage.begin(), distributed_damage.end());
    std::sort(ordered_damage.begin(), ordered_damage.end(), [](const auto& first, const auto& second) {
        const auto& a = first.first; const auto& b = second.first;
        if (a.entity_ref.id != b.entity_ref.id) return a.entity_ref.id < b.entity_ref.id;
        if (a.entity_ref.generation != b.entity_ref.generation) return a.entity_ref.generation < b.entity_ref.generation;
        if (a.attacker_ref.world_id != b.attacker_ref.world_id) return a.attacker_ref.world_id < b.attacker_ref.world_id;
        if (a.attacker_ref.world_instance_generation != b.attacker_ref.world_instance_generation)
            return a.attacker_ref.world_instance_generation < b.attacker_ref.world_instance_generation;
        if (a.attacker_ref.id != b.attacker_ref.id) return a.attacker_ref.id < b.attacker_ref.id;
        if (a.attacker_ref.generation != b.attacker_ref.generation) return a.attacker_ref.generation < b.attacker_ref.generation;
        return static_cast<unsigned>(a.damage_type) < static_cast<unsigned>(b.damage_type);
    });
    for (const auto& [target, damage] : ordered_damage)
    {
        CEntity* entity = ResolveEntity(target.entity_ref);
        if (!entity || !entity->IsEntityType(EEntityType::Mob)) continue;
        CEntity* attacker = ResolveEntity(target.attacker_ref);
        static_cast<CMobBase*>(entity)->TakeDamage(damage, attacker, target.damage_type);
    }
}
