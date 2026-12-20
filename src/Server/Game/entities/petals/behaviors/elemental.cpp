#include "basic.h"
#include "../../../gameworld.h"

SFlowerStats CBasilBehavior::GetStats(ERarity rarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    stats.healing_received_multiplier = 1.0f + BasilHealingReceivedBonus(rarity);
    return stats;
}

SPetalStats CBasilBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = 0.f;
    stats.health = game_config::default_basil_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_basil_reload;
    stats.preload = game_config::default_basil_reload;
    stats.copy = static_cast<int>(game_config::default_basil_copy);
    stats.mass = game_config::default_basil_mass;
    stats.radius = game_config::default_basil_base_radius;
    return stats;
}

void CBasilBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float)
{
    MovePetalToOrbit(owner, flower, GetNeutralOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                   true);
}

float LightningChainDamage(ERarity rarity)
{
    return game_config::default_lightning_base_damage * GetPetalRarityScale(rarity);
}

int LightningChainBounces(ERarity rarity)
{
    return static_cast<int>(game_config::default_lightning_bounces) + GetPetalLevel(rarity) - 1;
}

float BatteryChainDamage(ERarity rarity)
{
    return game_config::default_battery_base_damage * GetPetalRarityScale(rarity);
}

int BatteryChainBounces(ERarity rarity)
{
    return static_cast<int>(game_config::default_battery_bounces) + GetPetalLevel(rarity) - 1;
}

SPetalStats CLightningBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_lightning_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_lightning_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_lightning_reload;
    stats.preload = game_config::default_lightning_reload;
    stats.copy = static_cast<int>(game_config::default_lightning_copy);
    stats.mass = game_config::default_lightning_mass;
    stats.radius = game_config::default_lightning_base_radius;
    return stats;
}

void CLightningBehavior::OnTick(CPetal* owner, ERarity rarity, CFlower* flower, float dt)
{
    // 接触结束后只释放一次累计连锁。
    if (owner && owner->m_chain_target_ref.IsValid() && owner->m_chain_hit_count > 0)
    {
        CGameWorld* world = owner->GameWorld();
        CEntity* target =
            world ? world->ResolveEntity(owner->m_chain_target_ref) : nullptr;
        if (!target || target->IsMarkedForDes() || target->IsDead() ||
            !IsStillTouching(owner, target))
            ReleaseChain(owner, rarity, flower);
    }
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             true, dt);
}

void CLightningBehavior::OnPetalSpawned(CPetal* owner, ERarity, CFlower*)
{
    if (!owner) return;
    owner->m_chain_target_ref = {};
    owner->m_chain_hit_count = 0;
}

void CLightningBehavior::OnPetalDestroyed(CPetal* owner, ERarity rarity, CFlower* flower)
{
    if (owner && owner->m_chain_hit_count > 0) ReleaseChain(owner, rarity, flower);
}

void CLightningBehavior::OnPetalHit(CPetal* owner, ERarity rarity, CEntity* target, float& damage)
{
    // 本次接触仍正常造成伤害，连锁在接触会话结束时才释放。
    if (!owner || !target || damage <= 0.f) return;
    if (!dynamic_cast<const CMobBase*>(target)) return;
    if (CheckTeam(owner->Team(), target->Team())) return;

    if (!owner->m_chain_target_ref.RefersTo(target->GetHandle()))
    {
        // 中途换目标时先结算上一段接触。
        if (owner->m_chain_hit_count > 0) ReleaseChain(owner, rarity, owner->GetOwner());
        owner->m_chain_target_ref = target->GetHandle();
        owner->m_chain_hit_count = 1;
    } else ++owner->m_chain_hit_count;
}

bool CLightningBehavior::IsStillTouching(const CPetal* owner, const CEntity* target)
{
    if (!owner || !target) return false;
    const float contact = owner->Radius() + target->Radius();
    return LengthSq(target->Pos() - owner->Pos()) <= contact * contact + game_config::entity_collision_epsilon;
}

void CLightningBehavior::ReleaseChain(CPetal* owner, ERarity rarity, CEntity* flower)
{
    if (!owner || !owner->GameWorld()) return;
    const int count = owner->m_chain_hit_count;
    owner->m_chain_target_ref = {};
    owner->m_chain_hit_count = 0;
    if (count <= 0) return;
    if (!flower) return;

    // 目标已被秒杀时仍从花瓣位置向附近存活敌人释放连锁。
    owner->GameWorld()->ChainLightning(*owner, LightningChainDamage(rarity) * static_cast<float>(count),
                                       LightningChainBounces(rarity), flower);
}

SPetalStats CBatteryBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = 0.f;
    stats.health = game_config::default_battery_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_battery_reload;
    stats.preload = game_config::default_battery_reload;
    stats.copy = static_cast<int>(game_config::default_battery_copy);
    stats.mass = game_config::default_battery_mass;
    stats.radius = game_config::default_battery_base_radius;
    return stats;
}

void CBatteryBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float)
{
    MovePetalToOrbit(owner, flower, GetNeutralOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                   true);
}

void CBatteryBehavior::OnFlowerTakeDamage(CPetal* owner, ERarity rarity, CFlower* flower, float& dmg, EDamageType damage_type,
                            CEntity*)
{
    if (!owner || !flower) return;
    if (dmg <= 0.f || damage_type == EDamageType::Poison) return;
    auto* battery = dynamic_cast<CBatteryPetal*>(owner);
    if (!battery || battery->m_charges_remaining <= 0) return;

    --battery->m_charges_remaining;

    CGameWorld* world = owner->GameWorld();
    if (world)
        world->ChainLightning(*flower, BatteryChainDamage(rarity), BatteryChainBounces(rarity), flower);

    if (battery->m_charges_remaining <= 0) battery->Health() = 0.f;
}

void CBatteryBehavior::OnPetalSpawned(CPetal* owner, ERarity, CFlower*)
{
    if (auto* battery = dynamic_cast<CBatteryPetal*>(owner))
        battery->m_charges_remaining = static_cast<int>(game_config::default_battery_charges);
}

float BulbRadius(ERarity rarity)
{
    return game_config::default_bulb_detect_radius +
           game_config::default_bulb_detect_radius_step * static_cast<float>(GetLevel(rarity) - 1);
}

SFlowerStats CBulbBehavior::GetStats(ERarity rarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    stats.detection_range_bonus = BulbRadius(rarity);
    return stats;
}

SPetalStats CBulbBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_bulb_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_bulb_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_bulb_reload;
    stats.preload = game_config::default_bulb_preload;
    stats.copy = static_cast<int>(game_config::default_bulb_copy);
    stats.mass = game_config::default_bulb_mass;
    stats.radius = game_config::default_basic_base_radius;
    stats.stack = false;
    return stats;
}

void CBulbBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float)
{
    MovePetalToOrbit(owner, flower, GetNeutralOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                   true);
}

SPetalStats CBoneBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_bone_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_bone_base_health * GetPetalRarityScale(rarity);
    stats.armor = game_config::default_bone_base_armor * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_bone_reload;
    stats.preload = game_config::default_bone_reload;
    stats.copy = static_cast<int>(game_config::default_bone_copy);
    stats.mass = game_config::default_bone_mass;
    stats.radius = game_config::default_bone_base_radius;
    return stats;
}

void CBoneBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             true, dt);
}

SPetalStats CCoinBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_coin_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_coin_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_coin_reload;
    stats.preload = game_config::default_coin_reload;
    stats.copy = static_cast<int>(game_config::default_coin_copy);
    stats.mass = game_config::default_coin_mass;
    stats.radius = game_config::default_coin_base_radius;
    return stats;
}

void CCoinBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             true, dt);
}

SFlowerStats CHeavyBehavior::GetStats(ERarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    stats.petal_rotation_speed = game_config::default_heavy_rotation_speed;
    return stats;
}

SPetalStats CHeavyBehavior::GetPetalStats(ERarity rarity) const
{
    float level = GetPetalValueLevel(rarity);
    SPetalStats stats;
    stats.damage = game_config::default_heavy_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_heavy_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_heavy_reload;
    stats.preload = game_config::default_heavy_reload;
    stats.copy = static_cast<int>(game_config::default_heavy_copy);
    float mass_level_sq = level * level;
    stats.mass = mass_level_sq * game_config::default_heavy_mass_multiplier;
    stats.radius = game_config::default_heavy_base_radius;
    return stats;
}

void CHeavyBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    if (flower && flower->m_defending)
    {
        float orbit_distance = GetBaseOrbitRadius(owner, flower) + game_config::default_petal_orbit_radius +
                               GetOrbitReach(owner, flower, false);
        MovePetalToOrbitAndAttract(owner, flower, orbit_distance, game_config::default_petal_orbit_k, true, dt);
    }
    else
    {
        MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower),
                                 game_config::default_petal_orbit_k, true, dt);
    }

    if (!owner || !flower || !flower->GameWorld() || !owner->m_target_ref.IsValid()) return;

    CEntity* target = flower->GameWorld()->ResolveEntity(owner->m_target_ref);
    if (!target) return;

    const float distance = Distance(owner->Pos(), target->Pos());
    const float contact = owner->Radius() + target->Radius();
    const float slow_range = contact + std::max(0.f, game_config::default_heavy_target_slowdown_range);
    if (distance >= slow_range) return;

    const float t = std::clamp((distance - contact) /
                                   std::max(game_config::entity_collision_epsilon, slow_range - contact),
                               0.f, 1.f);
    const float scale = game_config::default_heavy_target_min_speed_scale +
                        (1.f - game_config::default_heavy_target_min_speed_scale) * t;
    // Heavy 压制被命中的目标，不减慢花瓣自身。
    if (auto* mob = dynamic_cast<CMobBase*>(target)) mob->m_vel *= scale;
}

SFlowerStats CFasterBehavior::GetStats(ERarity rarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    stats.petal_rotation_speed = game_config::default_faster_rotation_speed_base +
                                 game_config::default_faster_rotation_speed_level * GetPetalValueLevel(rarity);
    return stats;
}

SPetalStats CFasterBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_faster_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_faster_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_faster_reload;
    stats.preload = game_config::default_faster_reload;
    stats.copy = static_cast<int>(game_config::default_faster_copy);
    stats.mass = game_config::default_faster_mass;
    stats.radius = game_config::default_faster_base_radius;
    return stats;
}

void CFasterBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             true, dt);
}

SPetalStats CGlassBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_glass_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_glass_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_glass_reload;
    stats.preload = game_config::default_glass_reload;
    stats.copy = static_cast<int>(game_config::default_glass_copy);
    stats.mass = game_config::default_glass_mass;
    stats.radius = game_config::default_glass_base_radius;
    return stats;
}

void CGlassBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    auto* glass = dynamic_cast<CGlassPetal*>(owner);
    if (glass)
    {
        for (auto it = glass->m_hit_cooldowns.begin(); it != glass->m_hit_cooldowns.end();)
        {
            it->second -= dt;
            if (it->second <= 0.f) it = glass->m_hit_cooldowns.erase(it);
            else ++it;
        }
    }

    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             true, dt);
}

void CGlassBehavior::OnPetalHit(CPetal* owner, ERarity, CEntity* target, float& damage)
{
    auto* glass = dynamic_cast<CGlassPetal*>(owner);
    if (!glass || !target) return;
    const SEntityHandle target_handle = target->GetHandle();
    if (!target_handle.IsValid()) return;
    auto it = glass->m_hit_cooldowns.find(target_handle);
    if (it != glass->m_hit_cooldowns.end() && it->second > 0.f)
    {
        damage = 0.f;
        return;
    }

    damage = glass->m_final_petal_stats.damage;
    glass->m_hit_cooldowns[target_handle] = game_config::default_glass_hit_cooldown;
}
