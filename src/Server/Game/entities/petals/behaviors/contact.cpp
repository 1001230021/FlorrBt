#include "combat.h"

std::optional<florrbt::Vector2f> CWingBehavior::GetSlotMotionTarget(CPetal* owner, CFlower* flower,
                                                          float time_offset) const
{
    if (!owner || !flower) return std::nullopt;
    float distance = GetOrbitDistance(owner, flower);
    if (flower->m_attacking)
    {
        const float phase = (owner->m_lifetime + time_offset) * game_config::pi * 2.f;
        const float wave = std::sin(phase) + game_config::default_wing_wave_offset;
        distance = GetBaseOrbitRadius(owner, flower) + game_config::default_petal_orbit_radius +
                   GetOrbitReach(owner, flower, true) * wave;
    }
    return GetProjectedOrbitPosition(owner, flower, distance, true, time_offset);
}

SPetalStats CWingBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_wing_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_wing_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_wing_reload;
    stats.preload = game_config::default_wing_reload;
    stats.copy = static_cast<int>(game_config::default_wing_copy);
    stats.mass = game_config::default_wing_mass;
    stats.radius = game_config::default_wing_base_radius;
    return stats;
}

void CWingBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    float distance = GetOrbitDistance(owner, flower);
    if (owner && flower && flower->m_attacking)
    {
        float wave = std::sin(owner->m_lifetime * game_config::pi * 2.f) + game_config::default_wing_wave_offset;
        distance = GetBaseOrbitRadius(owner, flower) + game_config::default_petal_orbit_radius +
                   GetOrbitReach(owner, flower, true) * wave;
    }
    MovePetalToOrbitAndAttract(owner, flower, distance, game_config::default_petal_orbit_k, true, dt);
}

SFlowerStats CTriangleBehavior::GetStats(ERarity rarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    stats.tridmgbonus = TriBonusDamage(rarity);
    return stats;
}

SPetalStats CTriangleBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_triangle_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_triangle_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_triangle_reload;
    stats.preload = game_config::default_triangle_reload;
    stats.copy = static_cast<int>(game_config::default_triangle_copy);
    stats.mass = game_config::default_triangle_mass;
    stats.radius = game_config::default_triangle_base_radius;
    return stats;
}

void CTriangleBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             true, dt);
}

SPetalStats CSawbladeBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_sawblade_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_sawblade_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_sawblade_reload;
    stats.preload = game_config::default_sawblade_reload;
    stats.copy = static_cast<int>(game_config::default_sawblade_copy);
    stats.mass = game_config::default_sawblade_mass;
    stats.radius = game_config::default_sawblade_base_radius;
    return stats;
}

void CSawbladeBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    float reach = game_config::default_petal_neutral_reach;
    if (flower && flower->m_attacking) reach += game_config::default_petal_attack_offset;
    if (flower && flower->m_defending) reach += game_config::default_petal_defend_offset;
    float distance = GetBaseOrbitRadius(owner, flower) + game_config::default_petal_orbit_radius + reach;
    MovePetalToOrbitAndAttract(owner, flower, distance, game_config::default_petal_orbit_k, true, dt);
}

float FragmentValue(ERarity rarity)
{
    switch (rarity)
    {
    case ERarity::Ultra:
        return game_config::default_fragment_value_ultra;
    case ERarity::Expensive:
        return GetPetalRarityScale(ERarity::Common);
    case ERarity::Super:
        return game_config::default_fragment_value_super;
    case ERarity::Eternal:
        return game_config::default_fragment_value_eternal;
    case ERarity::Unique:
        return game_config::default_fragment_value_unique;
    case ERarity::Primordial:
        return game_config::default_fragment_value_primordial;
    default:
        return GetPetalRarityScale(rarity);
    }
}

EDamageType CFragmentBehavior::GetPetalDamageType(const CPetal* owner) const
{ return owner && owner->GetRarity() == ERarity::Unique ? EDamageType::Lighting : EDamageType::Normal; }

SPetalStats CFragmentBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    float value = rarity == ERarity::Unique ? 328050.f : FragmentValue(rarity);
    stats.damage = value;
    stats.health = value;
    stats.reload = rarity == ERarity::Unique ? game_config::default_fragment_reload_unique
                                             : game_config::default_fragment_reload;
    stats.preload = stats.reload;
    stats.copy = rarity == ERarity::Unique
                     ? game_config::default_fragment_copy_unique
                     : (GetLevel(rarity) >= GetLevel(ERarity::Ultra) ? game_config::default_fragment_copy_ultra
                                                                     : game_config::default_fragment_copy);
    stats.mass = game_config::default_basic_mass;
    stats.radius = game_config::default_basic_base_radius;
    return stats;
}

void CFragmentBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             true, dt);
}

const CPetalPrototype* MimicTargetPrototype(int slot_index, const CFlower* flower)
{
    if (!flower) return nullptr;
    const auto& slots = flower->GetSlots();
    if (slots.empty()) return nullptr;

    int slot_count = static_cast<int>(slots.size());
    int target_index = slot_index <= 0 ? slot_count - 1 : slot_index - 1;
    if (target_index < 0 || target_index >= slot_count) return nullptr;

    const CPetalPrototype* proto = slots[target_index].m_p_proto;
    if (!proto || proto->m_type == EPetalType::Mimic || proto->m_type == EPetalType::None) return nullptr;
    return proto;
}

const CPetalPrototype* MimicTargetPrototype(CPetal* owner, CFlower* flower)
{
    return owner ? MimicTargetPrototype(owner->m_slot_index, flower) : nullptr;
}

const CPetalPrototype* MimicTargetPrototype(const CPetalSlot* slot, const CFlower* flower)
{
    return slot ? MimicTargetPrototype(slot->m_slot_index, flower) : nullptr;
}

SPetalStats CMimicBehavior::GetPetalStats(ERarity rarity) const
{
    (void)rarity;
    SPetalStats stats;
    stats.damage = game_config::default_mimic_base_damage;
    stats.health = game_config::default_mimic_base_health;
    stats.reload = game_config::default_mimic_reload;
    stats.preload = game_config::default_mimic_reload;
    stats.copy = static_cast<int>(game_config::default_mimic_copy);
    stats.mass = game_config::default_mimic_mass;
    stats.radius = game_config::default_mimic_base_radius;
    return stats;
}

SFlowerStats CMimicBehavior::GetStatsForSlot(ERarity rarity, const CPetalSlot* slot, const CFlower* flower) const
{
    const CPetalPrototype* proto = MimicTargetPrototype(slot, flower);
    if (!proto || !proto->m_p_behavior) return EmptyFlowerStats();
    return proto->m_p_behavior->GetStats(rarity);
}

SPetalStats CMimicBehavior::GetSlotPetalStats(ERarity rarity, const CPetalSlot* slot, const CFlower* flower) const
{
    const CPetalPrototype* proto = MimicTargetPrototype(slot, flower);
    if (!proto || !proto->m_p_behavior) return GetPetalStats(rarity);
    return proto->m_p_behavior->GetPetalStats(rarity);
}

const CPetalPrototype* CMimicBehavior::GetRuntimeSlotPrototype(ERarity, const CPetalSlot* slot,
                                                      const CFlower* flower) const
{
    return MimicTargetPrototype(slot, flower);
}

EPetalBonusMode CMimicBehavior::GetSlotBonusMode(ERarity, const CPetalSlot* slot, const CFlower* flower) const
{
    const CPetalPrototype* proto = MimicTargetPrototype(slot, flower);
    if (!proto || !proto->m_p_behavior) return EPetalBonusMode::AliveOnly;
    return proto->m_p_behavior->GetBonusMode();
}

void CMimicBehavior::OnTick(CPetal* owner, ERarity rarity, CFlower* flower, float dt)
{
    const CPetalPrototype* proto = MimicTargetPrototype(owner, flower);
    if (!proto || !proto->m_p_behavior)
    {
        MovePetalToOrbit(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k, true);
        return;
    }

    if (owner && owner->GetPetalType() != proto->m_type) ApplyMimicStats(owner, rarity, proto, flower);
    proto->m_p_behavior->OnTick(owner, rarity, flower, dt);
}

void CMimicBehavior::OnFlowerTakeDamage(CPetal* owner, ERarity rarity, CFlower* flower, float& dmg, EDamageType damage_type,
                            CEntity* attacker)
{
    const CPetalPrototype* proto =
        owner ? FindPetalPrototype(owner->GetPetalType()) : MimicTargetPrototype(owner, flower);
    if (proto && proto->m_type != EPetalType::Mimic && proto->m_p_behavior)
        proto->m_p_behavior->OnFlowerTakeDamage(owner, rarity, flower, dmg, damage_type, attacker);
}

void CMimicBehavior::OnPetalHit(CPetal* owner, ERarity rarity, CEntity* target, float& damage)
{
    const CPetalPrototype* proto = owner ? FindPetalPrototype(owner->GetPetalType()) : nullptr;
    if (proto && proto->m_type != EPetalType::Mimic && proto->m_p_behavior)
        proto->m_p_behavior->OnPetalHit(owner, rarity, target, damage);
}

void CMimicBehavior::OnPetalSpawned(CPetal* owner, ERarity rarity, CFlower* flower)
{
    const CPetalPrototype* proto = MimicTargetPrototype(owner, flower);
    if (!proto || !proto->m_p_behavior) return;
    ApplyMimicStats(owner, rarity, proto, flower);
    proto->m_p_behavior->OnPetalSpawned(owner, rarity, flower);
}

void CMimicBehavior::OnPetalCleared(CPetal* owner, ERarity rarity, CFlower* flower)
{
    const CPetalPrototype* proto =
        owner ? FindPetalPrototype(owner->GetPetalType()) : MimicTargetPrototype(owner, flower);
    if (proto && proto->m_type != EPetalType::Mimic && proto->m_p_behavior)
        proto->m_p_behavior->OnPetalCleared(owner, rarity, flower);
}

void CMimicBehavior::OnPetalDestroyed(CPetal* owner, ERarity rarity, CFlower* flower)
{
    const CPetalPrototype* proto =
        owner ? FindPetalPrototype(owner->GetPetalType()) : MimicTargetPrototype(owner, flower);
    if (proto && proto->m_type != EPetalType::Mimic && proto->m_p_behavior)
        proto->m_p_behavior->OnPetalDestroyed(owner, rarity, flower);
}

bool CMimicBehavior::ShouldReloadAfterPetalDestroyed(CPetal* owner) const
{
    const CPetalPrototype* proto = owner ? FindPetalPrototype(owner->GetPetalType()) : nullptr;
    if (!proto || proto->m_type == EPetalType::Mimic || !proto->m_p_behavior) return true;
    return proto->m_p_behavior->ShouldReloadAfterPetalDestroyed(owner);
}

void CMimicBehavior::ApplyMimicStats(CPetal* owner, ERarity rarity, const CPetalPrototype* proto, CFlower* flower)
{
    if (!owner || !proto || !proto->m_p_behavior) return;

    SPetalStats stats = proto->m_p_behavior->GetPetalStats(rarity);
    NormalizePetalStatsPerCopy(stats);
    stats.radius *= game_config::default_mimic_radius_multiplier;
    owner->SetPetalType(proto->m_type);
    owner->m_base_petal_stats = stats;
    owner->m_final_petal_stats = stats;
    owner->m_growth_stats_revision = std::numeric_limits<std::uint64_t>::max();
    if (flower && flower->GetFinalStats())
    {
        const SFlowerStats& flower_stats = *flower->GetFinalStats();
        const float damage_bonus =
            owner->GetPetalType() == EPetalType::Triangle ? flower_stats.tridmgbonus : 0.f;
        owner->m_final_petal_stats.ActedOn(flower_stats, damage_bonus);
    }
    owner->Radius() = stats.radius;
    owner->Mass() = stats.mass;
    owner->Health() = std::min(owner->Health(), owner->m_final_petal_stats.health);
    if (owner->Health() <= 0.f) owner->Health() = owner->m_final_petal_stats.health;
}

SPetalStats CIrisBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_iris_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_iris_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_iris_reload;
    stats.preload = game_config::default_iris_reload;
    stats.copy = static_cast<int>(game_config::default_iris_copy);
    stats.mass = game_config::default_iris_mass;
    stats.radius = game_config::default_iris_base_radius;
    return stats;
}

void CIrisBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             true, dt);
}

void CIrisBehavior::OnPetalHit(CPetal* owner, ERarity rarity, CEntity* target, float& damage)
{
    auto* mob = dynamic_cast<CMobBase*>(target);
    if (!owner || !mob) return;

    if (dynamic_cast<CFlower*>(target)) damage *= game_config::default_iris_flower_damage_multiplier;

    const auto* flower = dynamic_cast<const CFlower*>(owner->GetOwner());
    const SFlowerStats* flower_stats = flower ? flower->GetFinalStats() : nullptr;
    float duration =
        game_config::default_iris_poison_duration * (flower_stats ? flower_stats->poison_duration_multiplier : 1.f);
    float poison_per_second =
        game_config::default_iris_poison_duration > 0.f
            ? game_config::default_iris_poison_total_damage / game_config::default_iris_poison_duration
            : 0.f;
    poison_per_second *= flower_stats ? flower_stats->poison_damage_multiplier : 1.f;
    auto poison = std::make_unique<CPoisonState>(mob, duration, poison_per_second, rarity, owner->GetOwner());
    if (poison->IsValid()) mob->AddState(std::move(poison));
}

SFlowerStats CLentilBehavior::GetStats(ERarity rarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    stats.petal_attraction_range = game_config::default_lentil_petal_attraction_range * GetPetalValueLevel(rarity);
    return stats;
}

SPetalStats CLentilBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_lentil_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_lentil_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_lentil_reload;
    stats.preload = game_config::default_lentil_reload;
    stats.copy = static_cast<int>(game_config::default_lentil_copy);
    stats.mass = game_config::default_lentil_mass;
    stats.radius = game_config::default_lentil_base_radius;
    return stats;
}

CEntity* CLentilBehavior::LentilFindTarget(CPetal* owner, CFlower* flower)
{
    if (!owner || !flower || !flower->GameWorld() || !flower->GetFinalStats()) return nullptr;

    const float range = GetEnemyTargetRange(owner, flower, true);
    if (range <= 0.f) return nullptr;

    auto filter = [owner, flower](const CEntity* entity) -> bool {
        return IsValidPetalEnemyTarget(owner, flower, entity);
    };

    CEntity* raw = GetCachedTarget(owner, flower, owner->Pos(), range, filter);
    if (!raw) raw = FindClosestTarget(owner, flower, owner->Pos(), range, filter);
    return raw;
}

void CLentilBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    if (!owner || !flower) return;

    const float orbit_distance = GetOrbitDistance(owner, flower);
    CEntity* target = LentilFindTarget(owner, flower);
    MovePetalToOrbit(owner, flower, orbit_distance, game_config::default_petal_orbit_k, true);
    if (target)
    {
        SetPetalTarget(owner, target);
        // Lentil 接触后及时释放目标并增强回归速度，避免长期被钉在敌人身上。
        if (ReleasePetalTargetIfClose(owner, target))
        {
            owner->m_vel = GetTargetReturnVelocity(owner, flower, orbit_distance,
                                                   game_config::default_petal_orbit_k, true);
            return;
        }

        const float acceleration_multiplier = game_config::default_petal_target_acceleration_multiplier;
        const florrbt::Vector2f target_velocity =
            GetSeekVelocity(owner, target, GetLockedTargetAcceleration(flower, acceleration_multiplier));
        const florrbt::Vector2f global_pull_velocity =
            GetTargetReturnVelocity(owner, flower, orbit_distance, game_config::default_petal_orbit_k, true);
        owner->m_vel = ConstrainTargetVelocity(owner, flower, target, acceleration_multiplier,
                                                    target_velocity, global_pull_velocity, dt);
        return;
    }

    // 释放窗口保留最后目标，防止下一帧立即重新锁定同一生物。
    if (owner->m_target_release_timer <= game_config::entity_collision_epsilon)
        ClearPetalTarget(owner);
}

float MoonVisibleRadius(ERarity rarity)
{
    float level = GetPetalValueLevel(rarity);
    return game_config::default_flower_radius + std::max(0.f, level - 1.f) * game_config::default_moon_radius_step;
}
