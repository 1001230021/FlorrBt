#include "combat.h"
#include "../../../gameworld.h"
#include "summon_and_healing.h"

float SignedAngleBetween(florrbt::Vector2f base, florrbt::Vector2f target)
{
    float base_len = Length(base);
    float target_len = Length(target);
    if (base_len <= game_config::entity_collision_epsilon || target_len <= game_config::entity_collision_epsilon)
        return game_config::pi;

    base /= base_len;
    target /= target_len;
    float cross = base.x * target.y - base.y * target.x;
    float dot = std::clamp(base.x * target.x + base.y * target.y, -1.f, 1.f);
    return std::atan2(cross, dot);
}

CEntity* FindMissileLaunchTarget(CMissilePetal* missile, CFlower* flower, florrbt::Vector2f launch_direction)
{
    if (!missile || !flower || !flower->GameWorld()) return nullptr;

    float max_range = game_config::default_missile_lock_range;
    float max_angle = game_config::default_missile_lock_angle_degrees * game_config::pi / 180.f;
    auto filter = [missile, flower, launch_direction, max_angle](const CEntity* entity) -> bool {
        if (!IsValidPetalEnemyTarget(missile, flower, entity)) return false;
        florrbt::Vector2f to_target = entity->Pos() - missile->Pos();
        return std::abs(SignedAngleBetween(launch_direction, to_target)) <= max_angle;
    };

    return flower->GameWorld()->FindClosestEntityByEdge(missile->Pos(), max_range, filter);
}

std::optional<florrbt::Vector2f> CMoonBehavior::GetSlotMotionTarget(CPetal* owner, CFlower*, float time_offset) const
{
    const auto* moon = dynamic_cast<const CMoonPetal*>(owner);
    if (!moon) return std::nullopt;
    return moon->m_orbit_center + florrbt::Vector2f{
        std::cos(moon->m_orbit_phase + game_config::default_moon_orbit_speed * time_offset),
        std::sin(moon->m_orbit_phase + game_config::default_moon_orbit_speed * time_offset)} * moon->Radius();
}

void CMoonBehavior::StepSlotMotionPrediction(CPetal* owner, CFlower* flower, float dt) const
{
    auto* moon = dynamic_cast<CMoonPetal*>(owner);
    if (!moon || !flower || !(dt > 0.f)) return;
    if (!moon->m_slot_motion_prediction_initialized)
    {
        moon->m_slot_motion_prediction_position = moon->Pos();
        moon->m_slot_motion_prediction_velocity = moon->m_vel;
        moon->m_slot_motion_prediction_orbit_center = moon->m_orbit_center;
        moon->m_slot_motion_prediction_orbit_velocity = moon->m_orbit_velocity;
        moon->m_slot_motion_prediction_orbit_phase = moon->m_orbit_phase;
        moon->m_slot_motion_prediction_acceleration = {};
        moon->m_slot_motion_prediction_relative_velocity = moon->m_vel - flower->m_vel;
        moon->m_slot_motion_prediction_relative_acceleration = {};
        moon->m_slot_motion_prediction_initialized = true;
        return;
    }
    const auto previous_relative_velocity = moon->m_slot_motion_prediction_relative_velocity;
    const auto previous_velocity = moon->m_slot_motion_prediction_velocity;
    const auto motion = florrbt::StepDriftingMoonOrbit(moon->m_slot_motion_prediction_position,
        moon->m_slot_motion_prediction_velocity, moon->m_slot_motion_prediction_orbit_center,
        moon->m_slot_motion_prediction_orbit_velocity, moon->m_slot_motion_prediction_orbit_phase,
        moon->Radius(), game_config::default_moon_orbit_speed, game_config::default_moon_slowdown_time, dt);
    moon->m_slot_motion_prediction_position += motion.movement_velocity * dt;
    moon->m_slot_motion_prediction_velocity = motion.final_velocity;
    moon->m_slot_motion_prediction_acceleration = (motion.final_velocity - previous_velocity) / dt;
    moon->m_slot_motion_prediction_relative_velocity = motion.final_velocity - flower->m_vel;
    moon->m_slot_motion_prediction_relative_acceleration =
        (moon->m_slot_motion_prediction_relative_velocity - previous_relative_velocity) / dt;
}

SPetalStats CMoonBehavior::GetPetalStats(ERarity rarity) const
{
    float visible_radius = MoonVisibleRadius(rarity);

    SPetalStats stats;
    stats.damage = game_config::default_moon_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_moon_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_moon_reload;
    stats.preload = game_config::default_moon_reload;
    stats.copy = static_cast<int>(game_config::default_moon_copy);
    stats.stack = false;
    stats.mass = game_config::default_moon_base_mass;
    stats.radius = visible_radius * 2.f;
    return stats;
}

SPetalStats CNullificationBehavior::GetPetalStats(ERarity) const
{
    SPetalStats stats;
    stats.stack = false;
    stats.reload = 0.f;
    stats.preload = 0.f;
    stats.copy = 0;
    stats.radius = 0.f;
    return stats;
}

SPetalStats CPincerBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_pincer_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_pincer_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_pincer_reload;
    stats.preload = game_config::default_pincer_reload;
    stats.copy = static_cast<int>(game_config::default_pincer_copy);
    stats.mass = game_config::default_pincer_mass;
    stats.radius = game_config::default_pincer_base_radius;
    return stats;
}

void CPincerBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             true, dt);
}

void CPincerBehavior::OnPetalHit(CPetal* owner, ERarity rarity, CEntity* target, float&)
{
    auto* mob = dynamic_cast<CMobBase*>(target);
    if (!owner || !mob) return;

    const auto* flower = dynamic_cast<const CFlower*>(owner->GetOwner());
    const SFlowerStats* flower_stats = flower ? flower->GetFinalStats() : nullptr;
    float poison_duration = game_config::default_pincer_poison_duration *
                            (flower_stats ? flower_stats->poison_duration_multiplier : 1.f);
    float poison_total = game_config::default_pincer_poison_total_damage * GetPetalRarityScale(rarity);
    float poison_per_second = game_config::default_pincer_poison_duration > 0.f
                                  ? poison_total / game_config::default_pincer_poison_duration
                                  : 0.f;
    poison_per_second *= flower_stats ? flower_stats->poison_damage_multiplier : 1.f;
    auto poison =
        std::make_unique<CPoisonState>(mob, poison_duration, poison_per_second, rarity, owner->GetOwner());
    if (poison->IsValid()) mob->AddState(std::move(poison));

    auto slow = std::make_unique<CPincerSpeedReduceState>(mob, game_config::default_pincer_slow_duration, rarity);
    if (slow->IsValid()) mob->AddState(std::move(slow));
}

int DandelionCopy(ERarity rarity)
{
    if (rarity == ERarity::Expensive) return game_config::default_dandelion_copy_common;
    if (IsAtLeastRarity(rarity, ERarity::Super)) return game_config::default_dandelion_copy_super;
    if (IsAtLeastRarity(rarity, ERarity::Mythic)) return game_config::default_dandelion_copy_mythic;
    return game_config::default_dandelion_copy_common;
}

SPetalStats CDandelionBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_dandelion_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_dandelion_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_dandelion_reload;
    stats.preload = game_config::default_dandelion_reload;
    stats.copy = DandelionCopy(rarity);
    stats.mass = game_config::default_dandelion_mass;
    stats.radius = game_config::default_dandelion_base_radius;
    return stats;
}

void CDandelionBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    if (!owner || !flower) return;

    float distance = GetOrbitDistance(owner, flower);
    if (flower->m_attacking) distance += game_config::default_dandelion_attack_extra_reach;
    MovePetalToOrbitAndAttract(owner, flower, distance, game_config::default_petal_orbit_k, true, dt);

    florrbt::Vector2f direction = owner->Pos() - GetOrbitCenter(owner, flower);
    if (LengthSq(direction) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        direction = { std::cos(flower->FacingAngle()), std::sin(flower->FacingAngle()) };
    if (LengthSq(direction) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        direction = { 1.f, 0.f };
    owner->FacingAngle() = std::atan2(direction.y, direction.x);
    owner->HasFacing() = true;
}

void CDandelionBehavior::OnPetalHit(CPetal*, ERarity rarity, CEntity* target, float&)
{
    if (auto* mob = dynamic_cast<CMobBase*>(target)) ApplyDandelionAntiHeal(mob, rarity);
}

SPetalStats CMissileBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_missile_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_missile_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_missile_reload;
    stats.preload = 0.f;
    stats.copy = static_cast<int>(game_config::default_missile_copy);
    stats.mass = game_config::default_missile_mass;
    stats.radius = game_config::default_missile_base_radius;
    return stats;
}

void CMissileBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    auto* missile = dynamic_cast<CMissilePetal*>(owner);
    if (!missile || !flower || missile->m_fired) return;

    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             true, dt);
    florrbt::Vector2f radial = owner->Pos() - GetOrbitCenter(owner, flower);
    if (LengthSq(radial) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        radial = { std::cos(flower->FacingAngle()), std::sin(flower->FacingAngle()) };
    if (LengthSq(radial) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        radial = { 1.f, 0.f };
    owner->FacingAngle() = std::atan2(radial.y, radial.x);
    owner->HasFacing() = true;

    // 发射不再等待存活时长；各类导弹仍各自保留重载配置。
    if (!flower->m_attacking) return;

    florrbt::Vector2f direction = owner->Pos() - GetOrbitCenter(owner, flower);
    float len = Length(direction);
    if (len <= game_config::entity_collision_epsilon)
    {
        direction = { std::cos(flower->FacingAngle()), std::sin(flower->FacingAngle()) };
        len = Length(direction);
    }
    if (len <= game_config::entity_collision_epsilon) direction = { 1.f, 0.f };
    else direction /= len;

    if (CEntity* target = FindMissileLaunchTarget(missile, flower, direction))
    {
        florrbt::Vector2f to_target = target->Pos() - owner->Pos();
        float target_len = Length(to_target);
        if (target_len > game_config::entity_collision_epsilon) direction = to_target / target_len;
    }

    float flower_speed =
        flower->GetFinalStats() ? flower->GetFinalStats()->max_velocity : game_config::default_max_velocity;
    missile->BeginThrow(direction, flower_speed * game_config::default_missile_speed_multiplier, 0.f, false, true,
                        false);
    float fired_angle = std::atan2(direction.y, direction.x);
    owner->FacingAngle() = fired_angle;
    owner->HasFacing() = true;
    owner->m_detach_from_slot = true;
    if (owner->GetPetalType() == EPetalType::Missile)
    {
        missile->m_fired_angle = fired_angle;
        missile->m_has_fired_angle = true;
    }
    missile->m_fired = true;
    missile->m_fired_lifetime = 0.f;
}

void CMissileBehavior::OnPetalHit(CPetal* owner, ERarity, CEntity*, float& damage)
{
    auto* missile = dynamic_cast<CMissilePetal*>(owner);
    if (!owner || !missile) return;

    if (!missile->m_fired) damage *= game_config::default_missile_unfired_damage_multiplier;
}

std::optional<florrbt::Vector2f> CTrapperBehavior::GetSlotMotionTarget(CPetal* owner, CFlower* flower,
                                                          float time_offset) const
{
    const auto* trapper = dynamic_cast<const CTrapperPetal*>(owner);
    if (!trapper || !flower) return std::nullopt;
    const float recoil_duration = std::max(game_config::entity_collision_epsilon,
                                            game_config::default_trapper_recoil_duration);
    const float recoil_ratio = std::clamp(std::max(0.f, trapper->m_recoil_timer - time_offset) /
                                           recoil_duration, 0.f, 1.f);
    CEntity* anchor = owner->GetOrbitAnchor();
    const auto* anchor_mob = dynamic_cast<const CMobBase*>(anchor);
    const auto* anchor_projectile = dynamic_cast<const CProjectile*>(anchor);
    const florrbt::Vector2f anchor_velocity = anchor_mob ? anchor_mob->m_vel
        : anchor_projectile ? anchor_projectile->m_vel : flower->m_vel;
    const florrbt::Vector2f center = (anchor ? anchor->Pos() : flower->Pos()) + anchor_velocity * time_offset;
    const float mount_distance = anchor && anchor != flower ? anchor->Radius()
        : (flower->GetFinalStats() ? flower->GetFinalStats()->radius : flower->Radius()) *
            std::max(0.f, game_config::default_trapper_mount_radius_multiplier);
    const float radius = std::max(0.f, mount_distance -
        std::max(0.f, game_config::default_trapper_recoil_distance) * recoil_ratio * recoil_ratio);
    const florrbt::Vector2f layout_center = GetOrbitCenter(owner, flower) + anchor_velocity * time_offset;
    const float rotation = flower->GetPetalRotationAngle() + flower->GetPetalRotationVelocity() * time_offset;
    const auto mount = GetGlobalOrbitPosition(owner, flower, radius, true, rotation, layout_center);
    florrbt::Vector2f direction = mount ? *mount - layout_center : florrbt::Vector2f{};
    if (LengthSq(direction) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        direction = {std::cos(flower->FacingAngle()), std::sin(flower->FacingAngle())};
    const float length = Length(direction);
    if (length <= game_config::entity_collision_epsilon) direction = {1.f, 0.f};
    else direction /= length;
    return center + direction * radius;
}

void CTrapperBehavior::StepSlotMotionPrediction(CPetal* owner, CFlower* flower, float dt) const
{
    if (!owner || !flower || !(dt > 0.f)) return;
    const auto p0 = GetSlotMotionTarget(owner, flower, 0.f);
    const auto p1 = GetSlotMotionTarget(owner, flower, dt);
    const auto p2 = GetSlotMotionTarget(owner, flower, 2.f * dt);
    if (!p0 || !p1 || !p2) return;
    owner->m_slot_motion_prediction_position = *p0;
    owner->m_slot_motion_prediction_velocity = (*p1 - *p0) / dt;
    owner->m_slot_motion_prediction_acceleration = (*p2 - *p1 * 2.f + *p0) / (dt * dt);
    const auto r0 = *p0 - flower->Pos();
    const auto r1 = *p1 - (flower->Pos() + flower->m_vel * dt);
    const auto r2 = *p2 - (flower->Pos() + flower->m_vel * (2.f * dt));
    owner->m_slot_motion_prediction_relative_velocity = (r1 - r0) / dt;
    owner->m_slot_motion_prediction_relative_acceleration = (r2 - r1 * 2.f + r0) / (dt * dt);
    owner->m_slot_motion_prediction_initialized = true;
}

SPetalStats CTrapperBehavior::GetPetalStats(ERarity rarity) const
{
    const float scale = std::pow(std::max(0.f, game_config::default_trapper_stat_growth),
                                 static_cast<float>(GetLevel(rarity) - 1));
    SPetalStats stats;
    stats.damage = game_config::default_trapper_base_damage * scale;
    stats.health = game_config::default_trapper_base_health * scale;
    stats.reload = game_config::default_trapper_reload;
    stats.preload = game_config::default_trapper_reload;
    stats.copy = static_cast<int>(game_config::default_trapper_copy);
    stats.mass = game_config::default_trapper_mass;
    stats.radius = game_config::default_trapper_base_radius;
    return stats;
}

void CTrapperBehavior::OnTick(CPetal* owner, ERarity rarity, CFlower* flower, float dt)
{
    auto* trapper = dynamic_cast<CTrapperPetal*>(owner);
    if (!trapper || !flower) return;

    const float recoil_duration =
        std::max(game_config::entity_collision_epsilon, game_config::default_trapper_recoil_duration);
    const float recoil_ratio = std::clamp(trapper->m_recoil_timer / recoil_duration, 0.f, 1.f);
    trapper->m_recoil_timer = std::max(0.f, trapper->m_recoil_timer - std::max(0.f, dt));

    CEntity* anchor = owner->GetOrbitAnchor();
    const bool mounted_on_moon = anchor && anchor != flower;
    const florrbt::Vector2f mount_center = anchor ? anchor->Pos() : flower->Pos();
    const float flower_radius = flower->GetFinalStats() ? flower->GetFinalStats()->radius : flower->Radius();
    const float flower_mount_distance =
        flower_radius * std::max(0.f, game_config::default_trapper_mount_radius_multiplier);
    const float mount_distance = mounted_on_moon ? anchor->Radius() : flower_mount_distance;
    const float recoil_distance = std::max(0.f, game_config::default_trapper_recoil_distance) * recoil_ratio *
                                  recoil_ratio;
    const float orbit_distance = std::max(0.f, mount_distance - recoil_distance);
    ClearPetalTarget(owner);

    const florrbt::Vector2f layout_center = GetOrbitCenter(owner, flower);
    florrbt::Vector2f direction = owner->Pos() - mount_center;
    if (const std::optional<florrbt::Vector2f> mount = GetGlobalOrbitPosition(owner, flower, orbit_distance, true))
        direction = *mount - layout_center;
    float direction_length = Length(direction);
    if (direction_length <= game_config::entity_collision_epsilon)
    {
        direction = { std::cos(flower->FacingAngle()), std::sin(flower->FacingAngle()) };
        direction_length = Length(direction);
    }
    if (direction_length <= game_config::entity_collision_epsilon) direction = { 1.f, 0.f };
    else direction /= direction_length;

    const florrbt::Vector2f mounted_pos = mount_center + direction * orbit_distance;
    owner->Pos() = mounted_pos;
    owner->PrevPos() = mounted_pos;
    owner->m_vel = {};
    owner->FacingAngle() = std::atan2(direction.y, direction.x);
    owner->HasFacing() = true;
    owner->m_reload_override = game_config::default_trapper_reload;
    if (!flower->m_attacking) return;

    const float reload_multiplier =
        std::max(game_config::default_petal_reload_multiplier_min,
                 flower->GetFinalStats() ? flower->GetFinalStats()->petal_reload_multiplier : 1.f);
    trapper->m_fire_reload_timer -= std::max(0.f, dt) / reload_multiplier;
    if (trapper->m_fire_reload_timer > 0.f) return;
    trapper->m_fire_reload_timer = std::max(game_config::entity_collision_epsilon,
                                            game_config::default_trapper_fire_interval);

    CGameWorld* world = owner->GameWorld();
    if (!world) return;

    const float scale = std::pow(std::max(0.f, game_config::default_trapper_stat_growth),
                                 static_cast<float>(GetLevel(rarity) - 1));
    float trap_damage = game_config::default_trapper_trap_base_damage * scale;
    float trap_health = game_config::default_trapper_trap_base_health * scale;
    if (const SFlowerStats* stats = flower->GetFinalStats())
    {
        trap_damage *= stats->petal_dmg_multiplier;
        trap_health *= stats->petal_health_multiplier;
    }

    const florrbt::Vector2f spawn_pos =
        owner->Pos() + direction * (owner->Radius() + game_config::default_trapper_trap_radius);
    trapper->m_recoil_timer = recoil_duration;
    auto trap = std::make_unique<CTrapProjectile>(
        world, spawn_pos, game_config::default_trapper_trap_radius, direction,
        game_config::default_trapper_trap_speed, trap_damage, trap_health,
        game_config::default_trapper_trap_lifetime, game_config::default_trapper_trap_mass,
        game_config::default_trapper_trap_deceleration, rarity, flower);
    world->InsertEntity(std::move(trap));
}

void CTrapperBehavior::OnPetalSpawned(CPetal* owner, ERarity, CFlower*)
{
    if (auto* trapper = dynamic_cast<CTrapperPetal*>(owner))
    {
        trapper->m_fire_reload_timer = std::max(game_config::entity_collision_epsilon,
                                                game_config::default_trapper_fire_interval);
        trapper->m_recoil_timer = 0.f;
    }
    if (owner) owner->m_reload_override = game_config::default_trapper_reload;
}

SPetalStats CCarrotBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_carrot_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_carrot_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_carrot_reload;
    stats.preload = game_config::default_carrot_reload;
    stats.copy = static_cast<int>(game_config::default_carrot_copy);
    stats.mass = game_config::default_carrot_mass;
    stats.radius = game_config::default_carrot_base_radius;
    return stats;
}

void CCarrotBehavior::OnPetalHit(CPetal* owner, ERarity, CEntity*, float& damage)
{
    auto* missile = dynamic_cast<CMissilePetal*>(owner);
    if (!owner || !missile) return;
    if (!missile->m_fired) damage *= game_config::default_missile_unfired_damage_multiplier;
}

florrbt::Vector2f GetPetalThrowDirection(CPetal* owner, CFlower* flower)
{
    florrbt::Vector2f direction = owner && flower ? owner->Pos() - GetOrbitCenter(owner,flower) : florrbt::Vector2f{ 0.f, 0.f };
    float len = Length(direction);
    if (len <= game_config::entity_collision_epsilon && flower)
        direction = { std::cos(flower->FacingAngle()), std::sin(flower->FacingAngle()) };
    len = Length(direction);
    if (len <= game_config::entity_collision_epsilon) return { 1.f, 0.f };
    return direction / len;
}

float WebRadius(ERarity rarity)
{
    float radius_units = game_config::default_web_radius_common;
    switch (rarity)
    {
    case ERarity::Unusual:
        radius_units = game_config::default_web_radius_unusual;
        break;
    case ERarity::Rare:
        radius_units = game_config::default_web_radius_rare;
        break;
    case ERarity::Epic:
        radius_units = game_config::default_web_radius_epic;
        break;
    case ERarity::Legendary:
        radius_units = game_config::default_web_radius_legendary;
        break;
    case ERarity::Mythic:
        radius_units = game_config::default_web_radius_mythic;
        break;
    case ERarity::Ultra:
        radius_units = game_config::default_web_radius_ultra;
        break;
    case ERarity::Expensive:
        radius_units = game_config::default_web_radius_common;
        break;
    case ERarity::Super:
        radius_units = game_config::default_web_radius_super;
        break;
    case ERarity::Eternal:
        radius_units = game_config::default_web_radius_eternal;
        break;
    case ERarity::Unique:
        radius_units = game_config::default_web_radius_unique;
        break;
    case ERarity::Primordial:
        radius_units = game_config::default_web_radius_primordial;
        break;
    default:
        break;
    }
    return game_config::default_flower_radius * 2.f * radius_units /
           std::max(game_config::entity_collision_epsilon, game_config::default_web_radius_reference);
}

float WebSameRaritySoldierAntMass(ERarity rarity)
{
    return game_config::mob_soldier_ant_mass * game_config::GetMobMassScaleForLevel(GetLevel(rarity));
}

float WebDesiredSpeedMultiplier(ERarity rarity)
{
    const float first_level = static_cast<float>(GetLevel(ERarity::Common));
    const float last_level = static_cast<float>(GetLevel(ERarity::Primordial));
    float t = std::clamp(GetSpecialPetalLevel(rarity) - first_level, 0.f, last_level - first_level) /
              (last_level - first_level);
    float target_slow =
        game_config::default_web_target_slow_common +
        (game_config::default_web_target_slow_primordial - game_config::default_web_target_slow_common) * t;
    target_slow = std::clamp(target_slow, 0.f, 1.f);

    float target_mass = std::max(game_config::entity_collision_epsilon, WebSameRaritySoldierAntMass(rarity));
    float reference_mass = std::max(game_config::entity_collision_epsilon, game_config::mob_player_flower_mass);
    float numerator = reference_mass * (1.f - target_slow);
    float denominator = target_slow * target_mass + numerator;
    if (denominator <= game_config::entity_collision_epsilon) return 1.f;
    return std::clamp(numerator / denominator, 0.f, 1.f);
}

void SpawnPetalWebZone(CPetal* owner, ERarity rarity, CFlower* flower)
{
    CGameWorld* world = owner ? owner->GameWorld() : (flower ? flower->GameWorld() : nullptr);
    if (!world || !owner) return;

    auto zone = std::make_unique<CSpiderWebZone>(world, owner->Pos(), WebRadius(rarity),
                                                 flower ? static_cast<CEntity*>(flower) : static_cast<CEntity*>(owner),
                                                 game_config::default_web_lifetime, WebDesiredSpeedMultiplier(rarity));
    world->InsertEntity(std::move(zone));
}
