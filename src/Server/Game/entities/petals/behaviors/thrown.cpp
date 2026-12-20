#include "basic.h"
#include "../../../gameworld.h"
#include "combat.h"

SPetalStats CWebBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_web_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_web_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_web_reload;
    stats.preload = game_config::default_web_reload;
    stats.copy = static_cast<int>(game_config::default_web_copy);
    stats.mass = game_config::default_web_mass;
    stats.radius = game_config::default_web_base_radius;
    return stats;
}

void CWebBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    auto* thrown = dynamic_cast<CThrownPetal*>(owner);
    if (thrown && thrown->m_thrown) return;

    MovePetalToOrbit(owner, flower, GetNeutralOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                   true);
    if (!owner || !flower || owner->m_lifetime < game_config::default_web_fire_cooldown) return;
    if (!flower->m_attacking && !flower->m_defending) return;

    float flower_speed =
        flower->GetFinalStats() ? flower->GetFinalStats()->max_velocity : game_config::default_max_velocity;
    float speed_mult = flower->m_attacking ? game_config::default_web_throw_attack_speed
                                           : game_config::default_web_throw_defend_speed;
    if (thrown)
        thrown->BeginThrow(GetPetalThrowDirection(owner, flower), flower_speed * speed_mult,
                           game_config::default_web_throw_deceleration, true, false, true);
}

void CWebBehavior::OnPetalDestroyed(CPetal* owner, ERarity rarity, CFlower* flower)
{
    SpawnPetalWebZone(owner, rarity, flower);
}

SPetalStats CPollenBehavior::GetPetalStats(ERarity rarity) const
{
    int copy = PollenCopy(rarity);
    float scale = GetPetalRarityScale(rarity);

    SPetalStats stats;
    stats.damage = game_config::default_pollen_base_damage * scale;
    stats.health = game_config::default_pollen_base_health * scale;
    stats.reload = game_config::default_pollen_reload;
    stats.preload = game_config::default_pollen_reload;
    stats.copy = copy;
    stats.mass = game_config::default_pollen_mass;
    stats.radius = game_config::default_pollen_base_radius;
    return stats;
}

void CPollenBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    auto* thrown = dynamic_cast<CThrownPetal*>(owner);
    if (thrown && thrown->m_thrown) return;

    MovePetalToOrbit(owner, flower, GetNeutralOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                   true);
    if (!owner || !flower || owner->m_lifetime < game_config::default_pollen_fire_cooldown) return;
    if (!flower->m_attacking && !flower->m_defending) return;

    float flower_speed =
        flower->GetFinalStats() ? flower->GetFinalStats()->max_velocity : game_config::default_max_velocity;
    float speed_mult = flower->m_attacking ? game_config::default_web_throw_attack_speed
                                           : game_config::default_web_throw_defend_speed;
    if (thrown)
    {
        thrown->BeginThrow(GetPetalThrowDirection(owner, flower), flower_speed * speed_mult,
                           game_config::default_web_throw_deceleration, false, true, true);
        owner->m_timer = std::max(0.f, game_config::default_pollen_lifetime);
        if (owner->m_timer <= 0.f) owner->Health() = 0.f;
        owner->m_detach_from_slot = true;
        owner->m_reload_override = game_config::default_pollen_reload;
    }
}

void CPollenBehavior::OnPetalHit(CPetal* owner, ERarity, CEntity*, float&)
{
    if (auto* thrown = dynamic_cast<CThrownPetal*>(owner)) thrown->StopThrow(false);
}

SPetalStats CHoneyBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = 0.f;
    stats.health = game_config::default_honey_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_honey_reload;
    stats.preload = game_config::default_honey_reload;
    stats.copy = static_cast<int>(game_config::default_honey_copy);
    stats.stack = false;
    stats.mass = game_config::default_honey_mass;
    stats.radius = game_config::default_honey_base_radius;
    return stats;
}

void CHoneyBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float)
{
    auto* thrown = dynamic_cast<CThrownPetal*>(owner);
    if (thrown && thrown->m_thrown) return;

    MovePetalToOrbit(owner, flower, GetNeutralOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                   true);
    if (!owner || !flower || owner->m_lifetime < game_config::default_honey_fire_cooldown) return;
    if (!flower->m_attacking && !flower->m_defending) return;

    float flower_speed =
        flower->GetFinalStats() ? flower->GetFinalStats()->max_velocity : game_config::default_max_velocity;
    float speed_mult = flower->m_attacking ? game_config::default_web_throw_attack_speed
                                           : game_config::default_web_throw_defend_speed;
    if (thrown)
        thrown->BeginThrow(GetPetalThrowDirection(owner, flower), flower_speed * speed_mult,
                           game_config::default_web_throw_deceleration, false, false, true);
}

void CHoneyBehavior::OnPetalHit(CPetal* owner, ERarity, CEntity*, float& damage)
{
    damage = 0.f;
    if (auto* thrown = dynamic_cast<CThrownPetal*>(owner)) thrown->StopThrow(false);
}

SPetalStats CEouPheromoneBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats = CHoneyBehavior::GetPetalStats(rarity);
    stats.stack = true;
    stats.copy = 1;
    return stats;
}

void CEouPheromoneBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    auto* thrown = dynamic_cast<CEouPheromonePetal*>(owner);
    if (!thrown || !flower) return;
    const bool pressed = flower->m_attacking || flower->m_defending;
    if (!pressed) thrown->m_input_latched = false;
    if (thrown->m_thrown) return;

    MovePetalToOrbit(owner, flower, GetNeutralOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                   true);
    if (!pressed || thrown->m_input_latched || owner->m_lifetime < game_config::default_web_fire_cooldown) return;
    thrown->m_input_latched = true;
    const bool defend = !flower->m_attacking && flower->m_defending;
    // 每次按下只执行一次建造，不按副本重复切换。
    if (defend && (thrown->m_group_id != 1 || owner->m_copy_index != 0)) return;
    const float flower_speed =
        flower->GetFinalStats() ? flower->GetFinalStats()->max_velocity : game_config::default_max_velocity;
    const float speed_mult = defend ? game_config::default_web_throw_defend_speed
                                    : game_config::default_web_throw_attack_speed;
    thrown->m_throw_was_defend = defend;
        thrown->BeginThrow(GetPetalThrowDirection(owner, flower), flower_speed * speed_mult,
                       game_config::default_web_throw_deceleration, false, false, true);
}

void CEouPheromoneBehavior::OnPetalHit(CPetal*, ERarity, CEntity*, float& damage)
{
    damage = 0.f;
}

void CEouPheromoneBehavior::OnPetalSpawned(CPetal* owner, ERarity, CFlower* flower)
{
    auto* pheromone = dynamic_cast<CEouPheromonePetal*>(owner);
    if (!pheromone || !flower) return;
    pheromone->m_team_id = flower->Team();
    pheromone->m_group_id = pheromone->m_slot_index;
}

SPetalStats CWaxBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = 0.f;
    stats.health = game_config::default_wax_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_wax_reload;
    stats.preload = game_config::default_wax_reload;
    stats.copy = static_cast<int>(game_config::default_wax_copy);
    stats.stack = false;
    stats.mass = game_config::default_wax_mass * game_config::GetMobMassScaleForLevel(GetLevel(rarity));
    stats.radius = MoonVisibleRadius(rarity) * 2.f;
    return stats;
}

void CWaxBehavior::OnTick(CPetal* owner, ERarity, CFlower*, float)
{
    if (!owner) return;
    if (Length(owner->m_vel) <= game_config::default_moon_stop_velocity_epsilon)
    {
        owner->m_vel = { 0.f, 0.f };
        return;
    }
    owner->m_vel *= game_config::mob_stop_damping;
}

void CWaxBehavior::OnPetalSpawned(CPetal* owner, ERarity, CFlower* flower)
{
    if (!owner) return;
    owner->FacingAngle() = GetLimitedRng(-game_config::pi, game_config::pi);
    owner->HasFacing() = true;
    // 初始滑动采用槽位方向，之后再按主动推动和玩家交互规则运动。
    const auto target = GetGlobalOrbitPosition(owner, flower, GetOrbitDistance(owner, flower), true);
    if (target)
    {
        const auto delta = *target - owner->Pos();
        const float distance = Length(delta);
        if (distance > game_config::entity_collision_epsilon)
        {
            const float slide = std::min(distance, std::max(0.f, game_config::default_wax_spawn_slide_distance));
            // 轻推先建立槽位滑动方向，避免首次花朵接触覆盖它。
            const auto nudge = delta / distance * (slide * 0.25f);
            const auto target_pos = owner->Pos() + nudge;
            if (owner->GameWorld() && !owner->GameWorld()->SweptCircleBlockedByWall(owner->Pos(), target_pos, owner->Radius()))
                owner->Pos() = target_pos;
            owner->m_vel = florrbt::ComputeWaxSpawnVelocity(delta, slide * 0.75f,
                game_config::mob_stop_damping, game_config::server_fixed_dt);
        }
    }
}

float ShovelPreload(ERarity rarity)
{
    switch (rarity)
    {
    case ERarity::Common:
        return game_config::default_shovel_preload_common;
    case ERarity::Unusual:
        return game_config::default_shovel_preload_unusual;
    case ERarity::Rare:
        return game_config::default_shovel_preload_rare;
    case ERarity::Epic:
        return game_config::default_shovel_preload_epic;
    case ERarity::Legendary:
        return game_config::default_shovel_preload_legendary;
    case ERarity::Mythic:
        return game_config::default_shovel_preload_mythic;
    case ERarity::Ultra:
        return game_config::default_shovel_preload_ultra;
    case ERarity::Expensive:
        return game_config::default_shovel_preload_common;
    case ERarity::Super:
        return game_config::default_shovel_preload_super;
    case ERarity::Eternal:
        return game_config::default_shovel_preload_eternal;
    case ERarity::Unique:
        return game_config::default_shovel_preload_unique;
    case ERarity::Primordial:
        return game_config::default_shovel_preload_primordial;
    default:
        return game_config::default_shovel_preload_common;
    }
}

SPetalStats CShovelBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = 0.f;
    stats.health = 1.f;
    stats.reload = game_config::default_shovel_dig_duration;
    stats.preload = ShovelPreload(rarity);
    stats.copy = static_cast<int>(game_config::default_shovel_copy);
    stats.stack = false;
    stats.mass = 0.f;
    stats.radius = game_config::default_shovel_base_radius;
    return stats;
}

void CShovelBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float)
{
    if (!owner || !flower) return;
    ClearPetalTarget(owner);
    MovePetalToOrbit(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k, true);
}

SPetalStats COrangeBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_orange_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_orange_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_orange_reload;
    stats.preload = game_config::default_orange_reload;
    stats.copy = std::max(1, static_cast<int>(std::round(game_config::default_orange_copy)));
    stats.mass = game_config::default_orange_mass;
    stats.radius = game_config::default_orange_base_radius;
    return stats;
}

void COrangeBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float)
{
    if (!owner || !flower || !flower->GetFinalStats()) return;

    int total_copies = flower->m_total_copies;
    int start_index = flower->GetStartCopyIndex(owner->m_slot_index);
    if (start_index < 0 || total_copies <= 0) return;

    int copies = owner->m_max_slot_num > 0 ? owner->m_max_slot_num : owner->m_base_petal_stats.copy;
    copies = std::max(1, copies);

    float reach = game_config::default_petal_neutral_reach;
    if (flower->m_attacking) reach += flower->GetFinalStats()->reach + game_config::default_petal_attack_offset;
    if (flower->m_defending) reach += game_config::default_petal_defend_offset;

    const float reach_distance =
        GetBaseOrbitRadius(owner, flower) + game_config::default_petal_orbit_radius + reach;
    const float circle_radius = game_config::default_orange_circle_radius;
    float group_angle =
        flower->GetPetalRotationAngle() +
        (2.f * game_config::pi * static_cast<float>(start_index)) / static_cast<float>(total_copies);
    florrbt::Vector2f direction = { std::cos(group_angle), std::sin(group_angle) };
    florrbt::Vector2f circle_center = GetOrbitCenter(owner, flower) +
                                       direction * (reach_distance + circle_radius);
    float base_angle = std::atan2(-direction.y, -direction.x);
    float angle =
        base_angle + 2.f * game_config::pi * static_cast<float>(owner->m_copy_index) / static_cast<float>(copies);
    florrbt::Vector2f target = circle_center + florrbt::Vector2f(std::cos(angle), std::sin(angle)) * circle_radius;

    florrbt::Vector2f delta = target - owner->Pos();
    float effective_k = game_config::default_petal_orbit_k * game_config::default_petal_follow_k_multiplier *
                        std::max(0.f, game_config::default_petal_follow_multiplier);
    owner->m_vel = delta * effective_k;
}
