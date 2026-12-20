#include "basic.h"

SFlowerStats CAirBehavior::GetStats(ERarity rarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    float level = GetPetalValueLevel(rarity);
    stats.radius = game_config::default_air_base_radius * level;
    stats.mass = game_config::default_air_base_mass;
    return stats;
}

SPetalStats CAirBehavior::GetPetalStats(ERarity) const
{
    SPetalStats stats;
    stats.stack = false;
    stats.reload = 0.f;
    stats.preload = 0.f;
    stats.copy = 0;
    stats.radius = 0.f;
    return stats;
}

SPetalStats CBrushBehavior::GetPetalStats(ERarity) const
{
    SPetalStats stats;
    stats.stack = false;
    stats.reload = game_config::default_brush_reload;
    stats.preload = game_config::default_brush_reload;
    stats.copy = 0;
    stats.radius = 0.f;
    return stats;
}

SPetalStats CBloodSacrificeBehavior::GetPetalStats(ERarity) const
{
    SPetalStats stats;
    stats.stack = false;
    stats.reload = 0.f;
    stats.preload = 0.f;
    stats.copy = static_cast<int>(game_config::default_blood_sacrifice_copy);
    stats.radius = game_config::default_blood_sacrifice_base_radius;
    return stats;
}

SPetalStats CCorruptionBehavior::GetPetalStats(ERarity) const
{
    SPetalStats stats;
    stats.stack = false;
    stats.reload = 0.f;
    stats.preload = 0.f;
    stats.copy = static_cast<int>(game_config::default_corruption_copy);
    stats.radius = game_config::default_corruption_base_radius;
    return stats;
}

void CCorruptionBehavior::OnPetalSpawned(CPetal* owner, ERarity, CFlower*)
{
    if (!owner) return;
    owner->FacingAngle() = GetLimitedRng(-game_config::pi, game_config::pi);
    owner->HasFacing() = true;
}

SPetalStats CBandageBehavior::GetPetalStats(ERarity) const
{
    SPetalStats stats;
    stats.stack = false;
    stats.reload = 0.f;
    stats.preload = 0.f;
    stats.copy = static_cast<int>(game_config::default_bandage_copy);
    stats.radius = game_config::default_bandage_base_radius;
    return stats;
}

float AntennaeHorizonMultiplier(ERarity rarity)
{
    switch (rarity)
    {
    case ERarity::Common:
        return game_config::default_antennae_horizon_common;
    case ERarity::Unusual:
        return game_config::default_antennae_horizon_unusual;
    case ERarity::Rare:
        return game_config::default_antennae_horizon_rare;
    case ERarity::Epic:
        return game_config::default_antennae_horizon_epic;
    case ERarity::Legendary:
        return game_config::default_antennae_horizon_legendary;
    case ERarity::Mythic:
        return game_config::default_antennae_horizon_mythic;
    case ERarity::Ultra:
        return game_config::default_antennae_horizon_ultra;
    case ERarity::Expensive:
        return game_config::default_antennae_horizon_common;
    case ERarity::Super:
        return game_config::default_antennae_horizon_super;
    case ERarity::Eternal:
        return game_config::default_antennae_horizon_eternal;
    case ERarity::Unique:
        return game_config::default_antennae_horizon_unique;
    case ERarity::Primordial:
        return game_config::default_antennae_horizon_primordial;
    default:
        return 0.f;
    }
}

float AntEggReload(ERarity rarity)
{
    switch (rarity)
    {
    case ERarity::Common:
        return game_config::default_antegg_reload_common;
    case ERarity::Unusual:
        return game_config::default_antegg_reload_unusual;
    case ERarity::Rare:
        return game_config::default_antegg_reload_rare;
    case ERarity::Epic:
        return game_config::default_antegg_reload_epic;
    case ERarity::Legendary:
        return game_config::default_antegg_reload_legendary;
    case ERarity::Mythic:
        return game_config::default_antegg_reload_mythic;
    case ERarity::Ultra:
        return game_config::default_antegg_reload_ultra;
    case ERarity::Expensive:
        return game_config::default_antegg_reload_common;
    case ERarity::Super:
        return game_config::default_antegg_reload_super;
    case ERarity::Eternal:
        return game_config::default_antegg_reload_eternal;
    case ERarity::Unique:
        return game_config::default_antegg_reload_unique;
    case ERarity::Primordial:
        return game_config::default_antegg_reload_primordial;
    default:
        return 0.f;
    }
}

SFlowerStats CAntennaeBehavior::GetStats(ERarity rarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    stats.horizon = game_config::default_horizon * AntennaeHorizonMultiplier(rarity);
    return stats;
}

SPetalStats CAntennaeBehavior::GetPetalStats(ERarity) const
{
    SPetalStats stats;
    stats.stack = false;
    stats.reload = 0.f;
    stats.preload = 0.f;
    stats.copy = 0;
    stats.radius = 0.f;
    return stats;
}

SPetalStats CDouliBehavior::GetPetalStats(ERarity) const
{
    SPetalStats stats;
    stats.stack = false;
    stats.reload = 0.f;
    stats.preload = 0.f;
    stats.copy = game_config::default_douli_copy;
    stats.radius = 0.f;
    return stats;
}

float ThirdEyeReachBonus(ERarity rarity)
{
    switch (rarity)
    {
    case ERarity::Legendary:
        return game_config::default_third_eye_reach_legendary;
    case ERarity::Mythic:
        return game_config::default_third_eye_reach_mythic;
    case ERarity::Ultra:
        return game_config::default_third_eye_reach_ultra;
    case ERarity::Expensive:
        return 0.f;
    case ERarity::Super:
        return game_config::default_third_eye_reach_super;
    case ERarity::Eternal:
        return game_config::default_third_eye_reach_eternal;
    case ERarity::Unique:
        return game_config::default_third_eye_reach_unique;
    case ERarity::Primordial:
        return game_config::default_third_eye_reach_primordial;
    default:
        return 0.f;
    }
}

SFlowerStats CThirdEyeBehavior::GetStats(ERarity rarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    stats.reach = ThirdEyeReachBonus(rarity);
    return stats;
}

SPetalStats CThirdEyeBehavior::GetPetalStats(ERarity) const
{
    SPetalStats stats;
    stats.stack = false;
    stats.reload = 0.f;
    stats.preload = 0.f;
    stats.copy = 0;
    stats.radius = 0.f;
    return stats;
}

SPetalStats CBasicBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_basic_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_basic_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_basic_reload;
    stats.preload = game_config::default_basic_reload;
    stats.copy = static_cast<int>(game_config::default_basic_copy);
    stats.mass = game_config::default_basic_mass;
    stats.radius = game_config::default_basic_base_radius;
    return stats;
}

void CBasicBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    float orbit_distance = GetOrbitDistance(owner, flower);
    MovePetalToOrbitAndAttract(owner, flower, orbit_distance, game_config::default_petal_orbit_k, true, dt);
}

int LightCopy(ERarity rarity)
{
    int level = GetLevel(rarity);
    if (level <= GetLevel(ERarity::Common)) return game_config::default_light_copy_common;
    if (level <= GetLevel(ERarity::Rare)) return game_config::default_light_copy_rare;
    if (level <= GetLevel(ERarity::Legendary)) return game_config::default_light_copy_legendary;
    return game_config::default_light_copy_high;
}

int PollenCopy(ERarity rarity)
{
    int level = GetLevel(rarity);
    if (level <= GetLevel(ERarity::Common)) return game_config::default_pollen_copy_common;
    if (level <= GetLevel(ERarity::Rare)) return game_config::default_pollen_copy_rare;
    return game_config::default_pollen_copy_high;
}

SPetalStats CLightBehavior::GetPetalStats(ERarity rarity) const
{
    int copy = LightCopy(rarity);
    float scale = GetPetalRarityScale(rarity);

    SPetalStats stats;
    stats.damage = game_config::default_light_base_damage * scale;
    stats.health = game_config::default_light_base_health * scale;
    stats.reload = game_config::default_light_reload;
    stats.preload = game_config::default_light_reload;
    stats.copy = copy;
    stats.mass = game_config::default_light_mass;
    stats.radius = game_config::default_light_base_radius;
    return stats;
}

void CLightBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             true, dt);
}

SPetalStats CCornBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_corn_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_corn_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_corn_reload;
    stats.preload = game_config::default_corn_reload;
    stats.copy = static_cast<int>(game_config::default_corn_copy);
    stats.mass = game_config::default_corn_mass;
    stats.radius = game_config::default_corn_base_radius;
    return stats;
}

void CCornBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             true, dt);
}

SPetalStats CRiceBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_rice_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_rice_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_rice_reload;
    stats.preload = game_config::default_rice_reload;
    stats.copy = static_cast<int>(game_config::default_rice_copy);
    stats.mass = game_config::default_rice_mass;
    stats.radius = game_config::default_rice_base_radius;
    return stats;
}

void CRiceBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             true, dt);
}

SPetalStats CRockPetalBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_rock_petal_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_rock_petal_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_rock_petal_reload;
    stats.preload = game_config::default_rock_petal_reload;
    stats.copy = static_cast<int>(game_config::default_rock_petal_copy);
    stats.mass = game_config::default_rock_petal_mass;
    stats.radius = game_config::default_rock_petal_base_radius;
    return stats;
}

void CRockPetalBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             true, dt);
}

SFlowerStats CCactusBehavior::GetStats(ERarity rarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    stats.max_health = game_config::default_cactus_flower_health * GetPetalRarityScale(rarity);
    return stats;
}

SPetalStats CCactusBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_cactus_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_cactus_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_cactus_reload;
    stats.preload = game_config::default_cactus_reload;
    stats.copy = static_cast<int>(game_config::default_cactus_copy);
    stats.mass = game_config::default_cactus_mass;
    stats.radius = game_config::default_cactus_base_radius;
    return stats;
}

void CCactusBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             true, dt);
}

SFlowerStats CSoilBehavior::GetStats(ERarity rarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    stats.max_health = game_config::default_soil_flower_health * GetPetalRarityScale(rarity);
    stats.radius = game_config::default_soil_flower_radius;
    return stats;
}

SPetalStats CSoilBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_soil_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_soil_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_soil_reload;
    stats.preload = game_config::default_soil_reload;
    stats.copy = static_cast<int>(game_config::default_soil_copy);
    stats.mass = game_config::default_soil_mass;
    stats.radius = game_config::default_soil_base_radius;
    return stats;
}

void CSoilBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             true, dt);
}

float BasilHealingReceivedBonus(ERarity rarity)
{
    switch (rarity)
    {
    case ERarity::Common:
        return game_config::default_basil_healing_received_common;
    case ERarity::Unusual:
        return game_config::default_basil_healing_received_unusual;
    case ERarity::Rare:
        return game_config::default_basil_healing_received_rare;
    case ERarity::Epic:
        return game_config::default_basil_healing_received_epic;
    case ERarity::Legendary:
        return game_config::default_basil_healing_received_legendary;
    case ERarity::Mythic:
        return game_config::default_basil_healing_received_mythic;
    case ERarity::Ultra:
        return game_config::default_basil_healing_received_ultra;
    case ERarity::Expensive:
        return game_config::default_basil_healing_received_common;
    case ERarity::Super:
        return game_config::default_basil_healing_received_super;
    case ERarity::Eternal:
        return game_config::default_basil_healing_received_eternal;
    case ERarity::Unique:
        return game_config::default_basil_healing_received_unique;
    case ERarity::Primordial:
        return game_config::default_basil_healing_received_primordial;
    default:
        return 0.0f;
    }
}
