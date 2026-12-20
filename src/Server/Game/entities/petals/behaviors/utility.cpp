#include "utility.h"
#include "../../../gameworld.h"

bool CompassCanPoint(ERarity rarity)
{ return GetLevel(rarity) >= game_config::default_compass_point_min_level; }

float CompassMobWait(ERarity rarity)
{
    if (rarity == ERarity::Primordial) return 0.f;
    if (rarity == ERarity::Unique || rarity == ERarity::Eternal) return game_config::default_compass_wait_unique;
    if (rarity == ERarity::Super) return game_config::default_compass_wait_super;
    if (rarity == ERarity::Ultra) return game_config::default_compass_wait_ultra;
    return std::numeric_limits<float>::max();
}

int CompassMobPriority(ERarity rarity)
{
    if (rarity == ERarity::Primordial) return game_config::default_compass_priority_primordial;
    if (rarity == ERarity::Unique) return game_config::default_compass_priority_unique;
    if (rarity == ERarity::Eternal) return game_config::default_compass_priority_eternal;
    return 0;
}

bool IsCompassMagnetPetal(const CEntity* entity, const CCompassPetal* owner, const CFlower* flower)
{
    auto* petal = dynamic_cast<const CPetal*>(entity);
    if (!petal || petal == owner || !flower) return false;
    if (petal->GetPetalType() != EPetalType::Compass) return false;
    if (petal->IsMarkedForDes() || petal->IsDead() || !petal->CanCollide()) return false;
    if (CheckTeam(petal->Team(), flower->Team())) return false;
    if ((petal->Team() == 0 || flower->Team() == 0) && ShareRootOwner(owner, petal)) return false;
    return true;
}

CEntity* FindCompassMagnet(CCompassPetal* owner, CFlower* flower)
{
    if (!owner || !flower || !flower->GameWorld()) return nullptr;
    auto filter = [owner, flower](const CEntity* entity) -> bool {
        return IsCompassMagnetPetal(entity, owner, flower);
    };
    return flower->GameWorld()->FindClosestEntityByEdge(owner->Pos(), game_config::default_compass_magnet_range,
                                                        filter);
}

CEntity* FindCompassMob(CCompassPetal* owner, CFlower* flower)
{
    if (!owner || !flower || !flower->GameWorld()) return nullptr;

    CEntity* best = nullptr;
    int best_priority = 0;
    float best_dist_sq = std::numeric_limits<float>::max();
    flower->GameWorld()->ForEachEntity([&](CEntity* entity) {
        if (!IsValidPetalEnemyTarget(owner, flower, entity)) return;
        auto* mob = dynamic_cast<CMobBase*>(entity);
        if (!mob) return;

        int priority = CompassMobPriority(mob->GetRarity());
        if (priority <= 0) return;

        float dist_sq = DistanceSq(owner->Pos(), entity->Pos());
        if (priority > best_priority || (priority == best_priority && dist_sq < best_dist_sq))
        {
            best = entity;
            best_priority = priority;
            best_dist_sq = dist_sq;
        }
    });
    return best;
}

void CompassPointAt(CCompassPetal* owner, const CEntity* target)
{
    if (!owner || !target) return;
    florrbt::Vector2f delta = target->Pos() - owner->Pos();
    if (LengthSq(delta) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon) return;
    owner->FacingAngle() = std::atan2(delta.y, delta.x);
    owner->HasFacing() = true;
}

SPetalStats CCompassBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_compass_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_compass_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_compass_reload;
    stats.preload = game_config::default_compass_reload;
    stats.copy = static_cast<int>(game_config::default_compass_copy);
    stats.mass = game_config::default_compass_mass;
    stats.radius = game_config::default_compass_base_radius;
    return stats;
}

void CCompassBehavior::OnTick(CPetal* raw_owner, ERarity rarity, CFlower* flower, float dt)
{
    auto* owner = dynamic_cast<CCompassPetal*>(raw_owner);
    if (!owner || !flower) return;

    MovePetalToOrbit(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k, true);
    if (!CompassCanPoint(rarity)) return;

    if (rarity != ERarity::Super)
    {
        if (CEntity* magnet = FindCompassMagnet(owner, flower))
        {
            owner->m_compass_target_ref = magnet->GetHandle();
            owner->m_compass_wait_timer = 0.f;
            CompassPointAt(owner, magnet);
            return;
        }
    }

    CEntity* target = FindCompassMob(owner, flower);
    if (!target)
    {
        owner->m_compass_target_ref = {};
        owner->m_compass_wait_timer = 0.f;
        return;
    }

    if (!owner->m_compass_target_ref.RefersTo(target->GetHandle()))
    {
        owner->m_compass_target_ref = target->GetHandle();
        owner->m_compass_wait_timer = 0.f;
    }
    owner->m_compass_wait_timer += dt;

    if (owner->m_compass_wait_timer >= CompassMobWait(rarity)) CompassPointAt(owner, target);
}

float RelicHealthBonus(ERarity rarity)
{
    switch (rarity)
    {
    case ERarity::Common:
        return game_config::default_relic_health_bonus_common;
    case ERarity::Unusual:
        return game_config::default_relic_health_bonus_unusual;
    case ERarity::Rare:
        return game_config::default_relic_health_bonus_rare;
    case ERarity::Epic:
        return game_config::default_relic_health_bonus_epic;
    case ERarity::Legendary:
        return game_config::default_relic_health_bonus_legendary;
    case ERarity::Mythic:
        return game_config::default_relic_health_bonus_mythic;
    case ERarity::Ultra:
        return game_config::default_relic_health_bonus_ultra;
    case ERarity::Expensive:
        return game_config::default_relic_health_bonus_common;
    case ERarity::Super:
        return game_config::default_relic_health_bonus_super;
    case ERarity::Eternal:
        return game_config::default_relic_health_bonus_eternal;
    case ERarity::Unique:
        return game_config::default_relic_health_bonus_unique;
    case ERarity::Primordial:
        return game_config::default_relic_health_bonus_primordial;
    default:
        return 0.f;
    }
}

float RelicPsionicZoneRadius(ERarity rarity)
{
    if (rarity == ERarity::Primordial) return game_config::default_relic_psionic_zone_radius_primordial;
    if (rarity == ERarity::Unique || rarity == ERarity::Eternal) return game_config::default_relic_psionic_zone_radius;
    return 0.f;
}

SFlowerStats CRelicBehavior::GetStats(ERarity rarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    stats.max_health_multiplier = 1.f + RelicHealthBonus(rarity);
    return stats;
}

SPetalStats CRelicBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_relic_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_relic_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_relic_reload;
    stats.preload = game_config::default_relic_reload;
    stats.copy = static_cast<int>(game_config::default_relic_copy);
    stats.stack = false;
    stats.mass = game_config::default_relic_mass;
    stats.radius = game_config::default_relic_base_radius;
    return stats;
}

void CRelicBehavior::OnTick(CPetal* owner, ERarity rarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             true, dt);
    RefreshPsionicZone(owner, rarity, flower);
}

void CRelicBehavior::OnPetalSpawned(CPetal* owner, ERarity rarity, CFlower* flower)
{
    RefreshPsionicZone(owner, rarity, flower);
}

void CRelicBehavior::RefreshPsionicZone(CPetal* owner, ERarity rarity, CFlower* flower) const
{
    auto* relic = dynamic_cast<CRelicPetal*>(owner);
    if (!relic || !flower || !flower->GameWorld()) return;

    float radius = RelicPsionicZoneRadius(rarity);
    if (radius <= 0.f)
    {
        DestroyPsionicZone(owner, flower);
        return;
    }

    CEntity* raw_zone = flower->GameWorld()->ResolveEntity(relic->m_state_zone_ref);
    auto* zone = dynamic_cast<CStateZone*>(raw_zone);
    if (!zone)
    {
        int team = flower->Team();
        auto new_zone = std::make_unique<CStateZone>(flower->GameWorld(), flower->Pos(), radius,
                                                     CStateZone::MakeStateFactory<CPsionicConnectionState>(
                                                         game_config::default_relic_psionic_zone_refresh, rarity),
                                                     [team](CEntity* entity) -> bool {
                                                         auto* mob = dynamic_cast<CMobBase*>(entity);
                                                         return mob && !mob->HasState<CDiggingState>() &&
                                                                CheckTeam(mob->Team(), team);
                                                     });
        new_zone->RestorePlaneState(flower->Plane(), {});

        zone = dynamic_cast<CStateZone*>(flower->GameWorld()->InsertEntity(std::move(new_zone)));
        if (!zone)
        {
            relic->m_state_zone_ref = {};
            return;
        }
        relic->m_state_zone_ref = zone->GetHandle();
    }

    zone->SetCenter(flower->Pos());
    zone->Radius() = radius;
    zone->m_timer = game_config::default_relic_psionic_zone_refresh *
                    game_config::default_relic_psionic_zone_lifetime_multiplier;
    zone->m_state = CStateZone::MakeStateFactory<CPsionicConnectionState>(
        game_config::default_relic_psionic_zone_refresh, rarity);
    int team = flower->Team();
    zone->m_filter = [team](CEntity* entity) -> bool {
        auto* mob = dynamic_cast<CMobBase*>(entity);
        return mob && !mob->HasState<CDiggingState>() && CheckTeam(mob->Team(), team);
    };
}

void CRelicBehavior::DestroyPsionicZone(CPetal* owner, CFlower* flower) const
{
    auto* relic = dynamic_cast<CRelicPetal*>(owner);
    if (!relic || !flower || !flower->GameWorld()) return;

    CEntity* zone = flower->GameWorld()->ResolveEntity(relic->m_state_zone_ref);
    if (zone) zone->MarkForDestroy(EEntityRemovalReason::OwnerRemoved);
    relic->m_state_zone_ref = {};
}

SFlowerStats CAmuletBehavior::GetStats(ERarity rarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    stats.overheal_to_shield =
        game_config::default_amulet_overheal_conversion_per_level * GetSpecialPetalLevel(rarity);
    return stats;
}

SPetalStats CAmuletBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_amulet_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_amulet_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_amulet_reload;
    stats.preload = game_config::default_amulet_reload;
    stats.copy = static_cast<int>(game_config::default_amulet_copy);
    stats.mass = game_config::default_amulet_mass;
    stats.radius = game_config::default_amulet_base_radius;
    return stats;
}

void CAmuletBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float)
{
    ClearPetalTarget(owner);
    MovePetalToOrbit(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k, true);
}

SPetalStats CPlankBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_plank_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_plank_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_plank_reload;
    stats.preload = game_config::default_plank_reload;
    stats.copy = static_cast<int>(game_config::default_plank_copy);
    stats.mass = game_config::default_plank_mass;
    stats.radius = game_config::default_plank_base_radius;
    return stats;
}

void CPlankBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float)
{
    ClearPetalTarget(owner);
    MovePetalToOrbit(owner, flower, GetNeutralOrbitDistance(owner, flower),
                     game_config::default_petal_orbit_k, true);
}

void CPlankBehavior::OnPetalHit(CPetal*, ERarity, CEntity* target, float& damage)
{
    if (target && target->IsEntityType(EEntityType::Projectile))
        damage *= std::max(0.f, game_config::default_plank_projectile_damage_multiplier);
}

SPetalStats CTomatoBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_tomato_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_tomato_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_tomato_reload;
    stats.preload = game_config::default_tomato_reload;
    stats.copy = static_cast<int>(game_config::default_tomato_copy);
    stats.mass = game_config::default_tomato_mass;
    stats.radius = game_config::default_tomato_base_radius;
    return stats;
}

void CTomatoBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    if (!owner || !flower) return;

    const std::uint64_t stats_revision = flower->GetFinalStatsRevision();
    if (owner->m_growth_stats_revision != stats_revision)
    {
        owner->m_growth_base_damage = owner->m_final_petal_stats.damage;
        owner->m_growth_base_health = owner->m_final_petal_stats.health;
        owner->m_growth_base_radius = owner->m_final_petal_stats.radius;
        owner->m_growth_stats_revision = stats_revision;
    }

    const float growth_delay = std::max(0.f, game_config::default_tomato_growth_delay);
    const float growth_duration = std::max(0.f, game_config::default_tomato_growth_duration);
    const float growth_age = std::max(0.f, owner->m_lifetime - growth_delay);
    const float progress = owner->m_lifetime < growth_delay
                               ? 0.f
                               : (growth_duration <= game_config::entity_collision_epsilon
                                      ? 1.f
                                      : std::clamp(growth_age / growth_duration, 0.f, 1.f));
    const float damage_multiplier =
        1.f + (std::max(1.f, game_config::default_tomato_max_damage_multiplier) - 1.f) * progress;
    const float health_multiplier =
        1.f + (std::max(1.f, game_config::default_tomato_max_health_multiplier) - 1.f) * progress;
    const float radius_multiplier =
        1.f + (std::max(1.f, game_config::default_tomato_max_radius_multiplier) - 1.f) * progress;

    const float old_max_health = owner->m_final_petal_stats.health;
    const float new_max_health = owner->m_growth_base_health * health_multiplier;
    owner->m_final_petal_stats.damage = owner->m_growth_base_damage * damage_multiplier;
    owner->m_final_petal_stats.health = new_max_health;
    owner->m_final_petal_stats.radius = owner->m_growth_base_radius * radius_multiplier;
    if (old_max_health > game_config::entity_collision_epsilon)
        owner->Health() *= new_max_health / old_max_health;
    owner->Health() = std::clamp(owner->Health(), 0.f, new_max_health);
    owner->Radius() = owner->m_final_petal_stats.radius;

    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             true, dt);
}

void CTomatoBehavior::OnPetalSpawned(CPetal* owner, ERarity, CFlower*)
{
    if (owner) owner->m_growth_stats_revision = std::numeric_limits<std::uint64_t>::max();
}

SPetalStats CHallucinogenicMushroomBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_hallucinogenic_mushroom_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_hallucinogenic_mushroom_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_hallucinogenic_mushroom_reload;
    stats.preload = game_config::default_hallucinogenic_mushroom_reload;
    stats.copy = static_cast<int>(game_config::default_hallucinogenic_mushroom_copy);
    stats.mass = game_config::default_hallucinogenic_mushroom_mass;
    stats.radius = game_config::default_hallucinogenic_mushroom_base_radius;
    return stats;
}

void CHallucinogenicMushroomBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             true, dt);
}

void CHallucinogenicMushroomBehavior::OnPetalHit(CPetal* owner, ERarity rarity, CEntity* target, float&)
{
    auto* mob = dynamic_cast<CMobBase*>(target);
    if (!owner || !mob) return;

    ApplyHallucinogenicExposure(mob, rarity, std::max(0.f, game_config::hallucinogenic_evolution_per_hit));
}

SFlowerStats CYinYangBehavior::GetStats(ERarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    stats.petal_rotation_mode = EPetalRotationMode::YinYang;
    return stats;
}

SPetalStats CYinYangBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_yinyang_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_yinyang_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_yinyang_reload;
    stats.preload = game_config::default_yinyang_reload;
    stats.copy = static_cast<int>(game_config::default_yinyang_copy);
    stats.mass = game_config::default_yinyang_mass;
    stats.radius = game_config::default_yinyang_base_radius;
    return stats;
}

void CYinYangBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    float orbit_distance = GetOrbitDistance(owner, flower);
    MovePetalToOrbitAndAttract(owner, flower, orbit_distance, game_config::default_petal_orbit_k, true, dt);
}
