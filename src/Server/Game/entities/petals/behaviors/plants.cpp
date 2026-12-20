#include "summon_and_healing.h"

SFlowerStats CCogwheelBehavior::GetStats(ERarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    stats.petal_rotation_quantized = true;
    return stats;
}

SPetalStats CCogwheelBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_cogwheel_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_cogwheel_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_cogwheel_reload;
    stats.preload = game_config::default_cogwheel_reload;
    stats.copy = static_cast<int>(game_config::default_cogwheel_copy);
    stats.mass = game_config::default_cogwheel_mass;
    stats.radius = game_config::default_cogwheel_base_radius;
    return stats;
}

void CCogwheelBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             true, dt);
}

SFlowerStats CDustBehavior::GetStats(ERarity rarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    float level = GetSpecialPetalLevel(rarity);
    stats.petal_reload_multiplier = std::max(game_config::default_petal_stat_reload_multiplier_min,
                                             1.0f - level * game_config::default_dust_reload_reduction);
    return stats;
}

SPetalStats CDustBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_dust_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_dust_base_health * GetPetalRarityScale(rarity);
    stats.copy = static_cast<int>(game_config::default_dust_copy);
    stats.mass = game_config::default_dust_mass;
    stats.radius = game_config::default_dust_base_radius;
    return stats;
}

void CDustBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    float orbit_distance = GetOrbitDistance(owner, flower);
    m_is_open = flower->m_attacking;
    MovePetalToOrbitAndAttract(owner, flower, orbit_distance, game_config::default_petal_orbit_k, m_is_open, dt);
}

SFlowerStats CGoldenLeafBehavior::GetStats(ERarity rarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    float level = GetSpecialPetalLevel(rarity);
    stats.petal_reload_multiplier = std::max(game_config::default_petal_stat_reload_multiplier_min,
                                             1.0f - level * game_config::default_goldenleaf_base_reload_reduction);
    return stats;
}

SPetalStats CGoldenLeafBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_goldenleaf_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_goldenleaf_base_health * GetPetalRarityScale(rarity);
    stats.copy = static_cast<int>(game_config::default_goldenleaf_copy);
    stats.mass = game_config::default_goldenleaf_mass;
    stats.radius = game_config::default_goldenleaf_base_radius;
    return stats;
}

void CGoldenLeafBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    float orbit_distance = GetOrbitDistance(owner, flower);
    MovePetalToOrbitAndAttract(owner, flower, orbit_distance, game_config::default_petal_orbit_k, true, dt);
}

SFlowerStats CLeafBehavior::GetStats(ERarity rarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    stats.health_regen = game_config::default_leaf_base_regen * RoseMedicineScale(rarity);
    return stats;
}

SPetalStats CLeafBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_leaf_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_leaf_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_leaf_reload;
    stats.preload = game_config::default_leaf_reload;
    stats.copy = static_cast<int>(game_config::default_leaf_copy);
    stats.mass = game_config::default_leaf_mass;
    stats.radius = game_config::default_leaf_base_radius;
    return stats;
}

void CLeafBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             true, dt);
}

SFlowerStats CYuccaBehavior::GetStats(ERarity rarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    stats.defense_health_regen = game_config::default_leaf_base_regen *
                                 game_config::default_yucca_regen_multiplier * RoseMedicineScale(rarity);
    return stats;
}

SPetalStats CYuccaBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_yucca_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_yucca_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_yucca_reload;
    stats.preload = game_config::default_yucca_reload;
    stats.copy = static_cast<int>(game_config::default_yucca_copy);
    stats.mass = game_config::default_yucca_mass;
    stats.radius = game_config::default_yucca_base_radius;
    return stats;
}

void CYuccaBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             true, dt);
}

float MagnetAbsorbBonus(ERarity rarity)
{
    return game_config::default_magnet_bonus_base *
           std::max(0.f, static_cast<float>(GetLevel(rarity)) - 1.f) / 5.f;
}

SFlowerStats CMagnetBehavior::GetStats(ERarity rarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    // AliveOnly 使预加载和重载期间不提供加成。
    stats.max_absorb_range = MagnetAbsorbBonus(rarity);
    return stats;
}

SPetalStats CMagnetBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_magnet_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_magnet_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_magnet_reload;
    stats.preload = game_config::default_magnet_reload;
    stats.copy = 1;
    stats.mass = game_config::default_magnet_mass;
    stats.radius = game_config::default_magnet_base_radius;
    stats.stack = false;
    return stats;
}

void CMagnetBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             true, dt);
}

int WhiteFungusPetalExtraHits(ERarity rarity)
{
    switch (rarity)
    {
    case ERarity::Unusual:
        return game_config::default_white_fungus_petal_extra_hits_unusual;
    case ERarity::Rare:
        return game_config::default_white_fungus_petal_extra_hits_rare;
    case ERarity::Epic:
        return game_config::default_white_fungus_petal_extra_hits_epic;
    case ERarity::Legendary:
        return game_config::default_white_fungus_petal_extra_hits_legendary;
    case ERarity::Mythic:
        return game_config::default_white_fungus_petal_extra_hits_mythic;
    case ERarity::Ultra:
        return game_config::default_white_fungus_petal_extra_hits_ultra;
    case ERarity::Expensive:
        return game_config::default_white_fungus_petal_extra_hits_common;
    case ERarity::Super:
        return game_config::default_white_fungus_petal_extra_hits_super;
    case ERarity::Eternal:
        return game_config::default_white_fungus_petal_extra_hits_eternal;
    case ERarity::Unique:
        return game_config::default_white_fungus_petal_extra_hits_unique;
    case ERarity::Primordial:
        return game_config::default_white_fungus_petal_extra_hits_primordial;
    case ERarity::Common:
    default:
        return game_config::default_white_fungus_petal_extra_hits_common;
    }
}

void CFungusBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             true, dt);
}

SFlowerStats CWhiteFungusBehavior::GetStats(ERarity rarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    stats.petal_extra_hit_num = std::max(
        0, static_cast<int>(std::lround(static_cast<float>(WhiteFungusPetalExtraHits(rarity)) *
                                        game_config::default_white_fungus_petal_extra_hits_multiplier)));
    return stats;
}

SPetalStats CWhiteFungusBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_white_fungus_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_white_fungus_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_white_fungus_reload;
    stats.preload = game_config::default_white_fungus_reload;
    stats.copy = static_cast<int>(game_config::default_white_fungus_copy);
    stats.mass = game_config::default_white_fungus_mass;
    stats.radius = game_config::default_white_fungus_base_radius;
    return stats;
}

SFlowerStats CBlackFungusBehavior::GetStats(ERarity rarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    stats.petal_hit_compression_power = static_cast<float>(WhiteFungusPetalExtraHits(rarity));
    return stats;
}

SPetalStats CBlackFungusBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_black_fungus_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_black_fungus_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_black_fungus_reload;
    stats.preload = game_config::default_black_fungus_reload;
    stats.copy = static_cast<int>(game_config::default_black_fungus_copy);
    stats.mass = game_config::default_black_fungus_mass;
    stats.radius = game_config::default_black_fungus_base_radius;
    return stats;
}

float RoseMedicineScale(ERarity rarity)
{
    switch (rarity)
    {
    case ERarity::Common:
        return game_config::default_rose_medicine_scale_common;
    case ERarity::Unusual:
        return game_config::default_rose_medicine_scale_unusual;
    case ERarity::Rare:
        return game_config::default_rose_medicine_scale_rare;
    case ERarity::Epic:
        return game_config::default_rose_medicine_scale_epic;
    case ERarity::Legendary:
        return game_config::default_rose_medicine_scale_legendary;
    case ERarity::Mythic:
        return game_config::default_rose_medicine_scale_mythic;
    case ERarity::Ultra:
        return game_config::default_rose_medicine_scale_ultra;
    case ERarity::Expensive:
        return game_config::default_rose_medicine_scale_common;
    case ERarity::Super:
        return game_config::default_rose_medicine_scale_super;
    case ERarity::Eternal:
        return game_config::default_rose_medicine_scale_eternal;
    case ERarity::Unique:
        return game_config::default_rose_medicine_scale_unique;
    case ERarity::Primordial:
        return game_config::default_rose_medicine_scale_primordial;
    default:
        return game_config::default_rose_medicine_scale_common;
    }
}

float GetMobMaxHealth(const CMobBase* mob)
{
    if (!mob) return 0.f;
    const SMobStats* stats = mob->GetFinalStats();
    return stats ? stats->max_health : 0.f;
}

bool NeedsMobHealing(const CMobBase* mob)
{
    float max_health = GetMobMaxHealth(mob);
    return max_health > 0.f && mob->Health() < max_health - game_config::entity_collision_epsilon;
}
