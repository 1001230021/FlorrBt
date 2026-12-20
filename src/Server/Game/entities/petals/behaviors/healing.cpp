#include "summon_and_healing.h"

EMedicRecoveryNeed MedicRecoveryNeed(const CMobBase* mob)
{
    if (NeedsMobHealing(mob)) return EMedicRecoveryNeed::Health;

    const auto* flower = dynamic_cast<const CFlower*>(mob);
    const SFlowerStats* stats = flower ? flower->GetFinalStats() : nullptr;
    if (!flower || !stats || stats->overheal_to_shield <= game_config::entity_collision_epsilon ||
        stats->max_health <= 0.f)
        return EMedicRecoveryNeed::None;

    return flower->GetShield() < stats->max_health - game_config::entity_collision_epsilon
               ? EMedicRecoveryNeed::Shield
               : EMedicRecoveryNeed::None;
}

float HealingReceivedMultiplier(const CMobBase* mob)
{
    if (!mob) return 0.f;

    float multiplier = std::max(0.f, GetMedicMultiplier(mob));
    if (const auto* flower = dynamic_cast<const CFlower*>(mob))
        multiplier *= std::max(0.f, flower->m_final_stats.healing_received_multiplier);
    return multiplier;
}

void ApplyHealing(CMobBase* mob, float amount)
{
    if (!mob || amount <= 0.f) return;
    const float max_health = GetMobMaxHealth(mob);
    if (max_health <= 0.f) return;
    if (auto* flower = dynamic_cast<CFlower*>(mob))
        flower->Heal(amount);
    else
        mob->Health() = std::min(max_health, mob->Health() + amount);
}

void HealMob(CMobBase* mob, float amount)
{
    ApplyHealing(mob, amount * HealingReceivedMultiplier(mob));
}

SPetalStats CBroccoliBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    const float raw_health = game_config::default_broccoli_base_health * RoseMedicineScale(rarity);
    const float rounding_step = game_config::default_broccoli_health_rounding_step;
    stats.damage = game_config::default_broccoli_base_damage * GetPetalRarityScale(rarity);
    stats.health = rounding_step > game_config::entity_collision_epsilon
                       ? std::round(raw_health / rounding_step) * rounding_step
                       : raw_health;
    stats.health = std::max(game_config::entity_collision_epsilon, stats.health);
    stats.medicine = game_config::default_broccoli_petal_health_heal_per_second;
    stats.reload = game_config::default_broccoli_reload;
    stats.preload = game_config::default_broccoli_reload;
    stats.copy = static_cast<int>(game_config::default_broccoli_copy);
    stats.mass = game_config::default_broccoli_mass;
    stats.radius = game_config::default_broccoli_base_radius;
    return stats;
}

void CBroccoliBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    ClearPetalTarget(owner);
    MovePetalToOrbit(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k, true);

    if (!owner || !flower || dt <= 0.f || owner->Health() <= 0.f || flower->IsDead() ||
        !NeedsMobHealing(flower))
        return;

    const float received_multiplier = HealingReceivedMultiplier(flower);
    if (received_multiplier <= game_config::entity_collision_epsilon) return;

const float missing_health = std::max(0.f, GetMobMaxHealth(flower) - flower->Health());
    const float healing_per_second =
        owner->m_final_petal_stats.health * owner->m_final_petal_stats.medicine * received_multiplier;
    const float requested_damage = std::min({ owner->Health(), healing_per_second * dt, missing_health });
    if (requested_damage <= game_config::entity_collision_epsilon) return;

    const float health_before_damage = owner->Health();
    owner->TakeDamage(requested_damage, nullptr, EDamageType::Normal);
    const float self_damage = std::max(0.f, health_before_damage - owner->Health());
    ApplyHealing(flower, self_damage);
}

bool RoseCanHealTarget(const CPetal* owner, const CFlower* flower, const CEntity* entity,
                              EMedicRecoveryNeed required_need)
{
    if (!owner || !flower || !entity || entity == owner) return false;
    if (entity->IsMarkedForDes() || entity->IsDead() || !entity->CanCollide()) return false;
    if (!CheckTeam(GetPreCorruptionTeam(entity), GetPreCorruptionTeam(flower))) return false;
    if (BlocksNullifiedInteraction(owner, entity)) return false;

    const auto* mob = dynamic_cast<const CMobBase*>(entity);
    return mob && MedicRecoveryNeed(mob) == required_need;
}

float YggdrasilChannelTime(ERarity rarity)
{
    switch (rarity)
    {
    case ERarity::Unusual:
        return game_config::default_yggdrasil_channel_unusual;
    case ERarity::Rare:
        return game_config::default_yggdrasil_channel_rare;
    case ERarity::Epic:
        return game_config::default_yggdrasil_channel_epic;
    case ERarity::Legendary:
        return game_config::default_yggdrasil_channel_legendary;
    case ERarity::Mythic:
        return game_config::default_yggdrasil_channel_mythic;
    case ERarity::Ultra:
        return game_config::default_yggdrasil_channel_ultra;
    case ERarity::Expensive:
        return game_config::default_yggdrasil_channel_common;
    case ERarity::Super:
        return game_config::default_yggdrasil_channel_super;
    case ERarity::Eternal:
        return game_config::default_yggdrasil_channel_eternal;
    case ERarity::Unique:
        return game_config::default_yggdrasil_channel_unique;
    case ERarity::Primordial:
        return game_config::default_yggdrasil_channel_primordial;
    case ERarity::Common:
    default:
        return game_config::default_yggdrasil_channel_common;
    }
}

SPetalStats CYggdrasilBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = 0.f;
    stats.health = game_config::default_yggdrasil_base_health * GetPetalRarityScale(rarity);
    stats.medicine = game_config::default_yggdrasil_heal_fraction;
    stats.reload = game_config::default_yggdrasil_preload;
    stats.preload = game_config::default_yggdrasil_preload;
    stats.copy = static_cast<int>(game_config::default_yggdrasil_copy);
    stats.radius = game_config::default_yggdrasil_base_radius;
    return stats;
}

bool CYggdrasilBehavior::IsValidCorpse(const CPetal* owner, const CFlower* flower, const CEntity* entity)
{
    const auto* corpse = dynamic_cast<const CPlayerFlower*>(entity);
    return owner && flower && corpse && owner->SharesPlane(*corpse) && corpse->m_is_dead &&
           !corpse->Detachment().ReadyToTransform() && !corpse->IsMarkedForDes() &&
           CheckTeam(GetPreCorruptionTeam(corpse), GetPreCorruptionTeam(flower)) &&
           !BlocksNullifiedInteraction(owner, corpse);
}

CEntity* CYggdrasilBehavior::FindCorpse(CPetal* owner, CFlower* flower)
{
    if (!owner || !flower || !flower->GameWorld() ||
        owner->m_lifetime < game_config::default_healing_petal_target_delay)
        return nullptr;

    const float range = owner->Radius() * game_config::default_yggdrasil_target_range_multiplier;
    if (range <= 0.f) return nullptr;

    const auto can_revive = [owner, flower](const CEntity* entity) { return IsValidCorpse(owner, flower, entity); };
    CEntity* target = GetCachedTarget(owner, flower, owner->Pos(), range, can_revive);
    return target ? target : FindClosestTarget(owner, flower, owner->Pos(), range, can_revive);
}

void CYggdrasilBehavior::OnTick(CPetal* raw_owner, ERarity rarity, CFlower* flower, float dt)
{
    auto* owner = dynamic_cast<CYggdrasilPetal*>(raw_owner);
    CEntity* target = FindCorpse(owner, flower);
    if (!owner || !flower) return;
    if (!target)
    {
        owner->m_revive_timer = 0.f;
        ResetAttractionMotion(owner);
        ClearPetalTarget(owner);
        MovePetalToOrbit(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k, true);
        return;
    }

    const bool target_changed = !owner->m_target_ref.RefersTo(target->GetHandle());
    SetPetalTarget(owner, target);
    if (target_changed)
    {
        owner->m_revive_timer = 0.f;
    }
    AdvanceAttractionMotion(owner, target, game_config::default_healing_petal_target_move_time, dt,
                            target_changed);

    if (!owner->IsCollision(*target))
    {
        owner->m_revive_timer = 0.f;
        return;
    }

    owner->m_revive_timer += dt;
    if (owner->m_revive_timer < YggdrasilChannelTime(rarity)) return;

    auto* corpse = static_cast<CPlayerFlower*>(target);
    if (!corpse->ReviveFromYggdrasil(1.f))
    {
        owner->m_revive_timer = 0.f;
        ResetAttractionMotion(owner);
        ClearPetalTarget(owner);
        return;
    }
    owner->m_reload_override = YggdrasilChannelTime(rarity);
    owner->m_reload_ignore_multiplier = true;
    owner->Health() = 0.f;
}

void CYggdrasilBehavior::OnPetalDestroyed(CPetal* owner, ERarity, CFlower*)
{
    if (!owner) return;
    owner->m_reload_override =
        owner->m_reload_override >= 0.f ? owner->m_reload_override : game_config::default_yggdrasil_preload;
    auto* ygg = dynamic_cast<CYggdrasilPetal*>(owner);
    if (ygg)
    {
        ResetAttractionMotion(ygg);
        ygg->m_revive_timer = 0.f;
    }
}

CEntity* RoseFindTarget(CPetal* owner, CFlower* flower)
{
    if (!owner || !flower || !flower->GameWorld()) return nullptr;
    if (owner->m_lifetime < game_config::default_healing_petal_target_delay) return nullptr;

    float range = owner->Radius() * game_config::default_healing_petal_target_range_multiplier;
    auto find_target_for_need = [owner, flower, range](EMedicRecoveryNeed need) -> CEntity* {
        auto is_valid_heal_target = [owner, flower, need](const CEntity* entity) -> bool {
            return RoseCanHealTarget(owner, flower, entity, need);
        };

        if (RoseCanHealTarget(owner, flower, flower, need)) return flower;
        if (range <= 0.f) return nullptr;

        CEntity* raw = GetCachedTarget(owner, flower, owner->Pos(), range, is_valid_heal_target);
        return raw ? raw : FindClosestTarget(owner, flower, owner->Pos(), range, is_valid_heal_target);
    };

    if (CEntity* target = find_target_for_need(EMedicRecoveryNeed::Health)) return target;
    if (CEntity* target = find_target_for_need(EMedicRecoveryNeed::Shield)) return target;
    if (range <= 0.f)
    {
        ClearPetalTarget(owner);
    }
    return nullptr;
}

SPetalStats CRoseBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_rose_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_rose_base_health * GetPetalRarityScale(rarity);
    stats.medicine = game_config::default_rose_base_medicine * RoseMedicineScale(rarity);
    stats.reload = game_config::default_rose_reload;
    stats.preload = game_config::default_rose_preload;
    stats.copy = static_cast<int>(game_config::default_rose_copy);
    stats.mass = game_config::default_rose_mass;
    stats.radius = game_config::default_rose_base_radius;
    return stats;
}

void CRoseBehavior::OnTick(CPetal* raw_owner, ERarity, CFlower* flower, float dt)
{
    auto* owner = dynamic_cast<CRosePetal*>(raw_owner);
    if (!owner) return;

    CEntity* target = RoseFindTarget(owner, flower);
    if (target)
    {
        const bool target_changed = !owner->m_target_ref.RefersTo(target->GetHandle());
        SetPetalTarget(owner, target);
        AdvanceAttractionMotion(owner, target, game_config::default_healing_petal_target_move_time, dt,
                                target_changed);
        return;
    }

    ResetAttractionMotion(owner);
    ClearPetalTarget(owner);
    MovePetalToOrbit(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k, true);
}

void CRoseBehavior::OnPetalDestroyed(CPetal* owner, ERarity, CFlower*)
{
    ResetAttractionMotion(owner);
}

void CRoseBehavior::OnPetalHit(CPetal* owner, ERarity, CEntity* target, float& damage)
{
    auto* mob = dynamic_cast<CMobBase*>(target);
    CEntity* flower = owner ? owner->GetOwner() : nullptr;
    if (!owner || !flower || !mob) return;
    if (owner->m_lifetime < game_config::default_healing_petal_target_delay ||
        !owner->m_target_ref.RefersTo(target->GetHandle()))
    {
        damage = 0.f;
        return;
    }

    if (CheckTeam(GetPreCorruptionTeam(owner), GetPreCorruptionTeam(target)))
    {
        if (MedicRecoveryNeed(mob) == EMedicRecoveryNeed::None)
        {
            damage = 0.f;
            return;
        }
        HealMob(mob, owner->m_final_petal_stats.medicine);
        damage = 0.f;
        owner->Health() = 0.f;
        return;
    }

    damage = owner->m_final_petal_stats.damage;
    owner->Health() = 0.f;
}

SPetalStats CDahliaBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_dahlia_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_dahlia_base_health * GetPetalRarityScale(rarity);
    stats.medicine = game_config::default_dahlia_base_medicine * RoseMedicineScale(rarity);
    stats.reload = game_config::default_dahlia_reload;
    stats.preload = game_config::default_dahlia_reload;
    stats.copy = static_cast<int>(game_config::default_dahlia_copy);
    stats.mass = game_config::default_dahlia_mass;
    stats.radius = game_config::default_dahlia_base_radius;
    return stats;
}

void CDahliaBehavior::OnTick(CPetal* raw_owner, ERarity, CFlower* flower, float dt)
{
    auto* owner = dynamic_cast<CDahliaPetal*>(raw_owner);
    if (!owner) return;

    CEntity* target = RoseFindTarget(owner, flower);
    if (target)
    {
        const bool target_changed = !owner->m_target_ref.RefersTo(target->GetHandle());
        SetPetalTarget(owner, target);
        AdvanceAttractionMotion(owner, target, game_config::default_healing_petal_target_move_time, dt,
                                target_changed);
        return;
    }

    ResetAttractionMotion(owner);
    ClearPetalTarget(owner);
    MovePetalToOrbit(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k, false);
}

void CDahliaBehavior::OnPetalDestroyed(CPetal* owner, ERarity, CFlower*)
{
    ResetAttractionMotion(owner);
}

void CDahliaBehavior::OnPetalHit(CPetal* owner, ERarity, CEntity* target, float& damage)
{
    auto* mob = dynamic_cast<CMobBase*>(target);
    if (!owner || !mob) return;
    if (owner->m_lifetime < game_config::default_healing_petal_target_delay ||
        !owner->m_target_ref.RefersTo(target->GetHandle()))
    {
        damage = 0.f;
        return;
    }

    if (CheckTeam(GetPreCorruptionTeam(owner), GetPreCorruptionTeam(target)))
    {
        if (MedicRecoveryNeed(mob) == EMedicRecoveryNeed::None)
        {
            damage = 0.f;
            return;
        }
        HealMob(mob, owner->m_final_petal_stats.medicine);
        damage = 0.f;
        owner->Health() = 0.f;
        return;
    }

    damage = owner->m_final_petal_stats.damage;
    owner->Health() = 0.f;
}
