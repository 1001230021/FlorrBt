#include "summon_and_healing.h"
#include "../../../gameworld.h"
#include "utility.h"

float MagicAttributeScale(ERarity rarity)
{ return GetPetalRarityScale(rarity); }

float MagicDoublingScale(float common_value, ERarity rarity)
{
    return common_value * std::pow(2.f, static_cast<float>(std::max(0, GetPetalLevel(rarity) - 1)));
}

float MagicManaCost(float common_cost, ERarity rarity)
{ return MagicDoublingScale(common_cost, rarity); }

float MagicBaseManaCapacity(ERarity rarity)
{
    return MagicDoublingScale(magic_petal_data::base_mana_capacity_common, rarity);
}

float OrbManaRestore(ERarity rarity)
{
    return magic_petal_data::orb_mana_restore_common * MagicAttributeScale(rarity);
}

bool IsBaseManaProvider(EPetalType type)
{
    return type == ToPetalType(EModPetalType::Orb) || type == ToPetalType(EModPetalType::MagicLeaf);
}

bool IsSelectedBaseManaProviderSlot(const CPetalSlot* slot, const CFlower* flower)
{
    if (!slot || !flower) return true;

    const CPetalSlot* selected = nullptr;
    int selected_level = 0;
    for (const CPetalSlot& candidate : flower->GetSlots())
    {
        if (!candidate.m_available || candidate.IsBanned() || !candidate.m_p_proto ||
            !IsBaseManaProvider(candidate.m_p_proto->m_type))
            continue;

        const int level = std::max(1, GetPetalLevel(candidate.m_stored_rarity));
        if (!selected || level > selected_level ||
            (level == selected_level && candidate.m_slot_index < selected->m_slot_index))
        {
            selected = &candidate;
            selected_level = level;
        }
    }
    return !selected || selected == slot;
}

float MagicEyeDamagePerMana(ERarity rarity)
{
    static constexpr float values[] = { 0.f, 3.3f, 4.9f, 7.4f, 11.1f, 16.7f,
                                        25.1f, 37.6f, 56.4f, 84.6f, 84.6f, 127.3f };
    const int index = static_cast<int>(rarity);
    if (index == static_cast<int>(ERarity::Expensive)) return values[static_cast<int>(ERarity::Common)];
    return index > 0 && index < static_cast<int>(std::size(values)) ? values[index] : values[1];
}

SFlowerStats COrbBehavior::GetStats(ERarity rarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    stats.max_mana = MagicBaseManaCapacity(rarity);
    return stats;
}

SFlowerStats COrbBehavior::GetStatsForSlot(ERarity rarity, const CPetalSlot* slot, const CFlower* flower) const
{
    SFlowerStats stats = GetStats(rarity);
    if (!IsSelectedBaseManaProviderSlot(slot, flower)) stats.max_mana = 0.f;
    return stats;
}

SPetalStats COrbBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = game_config::default_rose_base_damage * MagicAttributeScale(rarity);
    stats.health = 25.f * MagicAttributeScale(rarity);
    stats.reload = 1.5f;
    stats.preload = 2.5f;
    stats.copy = 1;
    stats.mass = game_config::default_rose_mass;
    stats.radius = game_config::default_rose_base_radius;
    return stats;
}

void COrbBehavior::OnTick(CPetal* raw_owner, ERarity rarity, CFlower* flower, float dt)
{
    auto* owner = dynamic_cast<CRosePetal*>(raw_owner);
    if (!owner || !flower) return;

    CFlower* target = nullptr;
    if (owner->m_lifetime >= game_config::default_healing_petal_target_delay && flower->GetMaxMana() > 0.f &&
        flower->Mana() + game_config::entity_collision_epsilon < flower->GetMaxMana())
        target = flower;

    if (!target)
    {
        ResetAttractionMotion(owner);
        ClearPetalTarget(owner);
        MovePetalToOrbit(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k, true);
        return;
    }

    const bool target_changed = !owner->m_target_ref.RefersTo(target->GetHandle());
    SetPetalTarget(owner, target);
    AdvanceAttractionMotion(owner, target, game_config::default_healing_petal_target_move_time, dt,
                            target_changed);
    const float contact = owner->Radius() + target->Radius();
    if (DistanceSq(owner->Pos(), target->Pos()) <= contact * contact)
    {
        target->RestoreMana(OrbManaRestore(rarity));
        owner->Health() = 0.f;
    }
}

void COrbBehavior::OnPetalHit(CPetal* owner, ERarity rarity, CEntity* target, float& damage)
{
    auto* flower = dynamic_cast<CFlower*>(target);
    if (!owner || !flower || !CheckTeam(GetPreCorruptionTeam(owner), GetPreCorruptionTeam(target))) return;
    if (owner->m_lifetime < game_config::default_healing_petal_target_delay ||
        !owner->m_target_ref.RefersTo(target->GetHandle()) || flower->GetMaxMana() <= 0.f ||
        flower->Mana() >= flower->GetMaxMana())
    {
        damage = 0.f;
        return;
    }
    flower->RestoreMana(OrbManaRestore(rarity));
    damage = 0.f;
    owner->Health() = 0.f;
}

void COrbBehavior::OnPetalSpawned(CPetal* owner, ERarity, CFlower*)
{
    ResetAttractionMotion(owner);
}

void COrbBehavior::OnPetalDestroyed(CPetal* owner, ERarity, CFlower*)
{
    ResetAttractionMotion(owner);
}

SFlowerStats CMagicLeafBehavior::GetStats(ERarity rarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    const float scale = MagicAttributeScale(rarity);
    stats.max_mana = MagicBaseManaCapacity(rarity);
    stats.mana_regen = magic_petal_data::magic_leaf_mana_regen_common * scale;
    return stats;
}

SFlowerStats CMagicLeafBehavior::GetStatsForSlot(ERarity rarity, const CPetalSlot* slot, const CFlower* flower) const
{
    SFlowerStats stats = GetStats(rarity);
    if (!IsSelectedBaseManaProviderSlot(slot, flower)) stats.max_mana = 0.f;
    return stats;
}

SPetalStats CMagicLeafBehavior::GetPetalStats(ERarity rarity) const
{
    const float scale = MagicAttributeScale(rarity);
    SPetalStats stats;
    stats.damage = 16.f * scale;
    stats.health = 12.f * scale;
    stats.reload = 1.8f;
    stats.preload = 1.8f;
    stats.copy = 1;
    stats.mass = game_config::default_leaf_mass;
    stats.radius = game_config::default_leaf_base_radius;
    return stats;
}

void CMagicLeafBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                              true, dt);
}

SPetalStats CMagicStingerBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = 100.f * MagicAttributeScale(rarity);
    stats.health = 1.f;
    stats.reload = 0.1f;
    stats.preload = .1f;
    stats.copy = 1;
    stats.mass = game_config::default_stinger_mass;
    stats.radius = game_config::default_stinger_base_radius;
    return stats;
}

void CMagicStingerBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                              false, dt);
}

SPetalStats CMagicMissileBehavior::GetPetalStats(ERarity rarity) const
{
    const float scale = MagicAttributeScale(rarity);
    SPetalStats stats;
    stats.damage = 35.f * scale;
    stats.health = 2.f * scale;
    stats.reload = 0.1f;
    stats.preload = 0.f;
    stats.copy = 1;
    stats.mass = game_config::default_missile_mass;
    stats.radius = game_config::default_missile_base_radius;
    return stats;
}

SPetalStats CMagicEyeBehavior::GetPetalStats(ERarity) const
{
    SPetalStats stats;
    stats.damage = 0.f;
    stats.health = 1.f;
    // Magic Eye 是持续面部装饰，触发冷却独立于花瓣重载加成。
    stats.reload = 0.f;
    stats.preload = 0.f;
    stats.copy = 1;
    stats.stack = false;
    stats.mass = 0.f;
    stats.radius = 0.f;
    return stats;
}

void CMagicEyeBehavior::OnTick(CPetal* raw_owner, ERarity rarity, CFlower* flower, float dt)
{
    auto* owner = dynamic_cast<CMagicEyePetal*>(raw_owner);
    if (!owner || !flower) return;

    // 保留一个隐藏的槽位驱动体负责主动效果，不占轨道、不碰撞、不进入客户端快照。
    owner->m_hidden = true;
    owner->Pos() = flower->Pos();
    owner->PrevPos() = flower->Pos();
    owner->m_vel = {};
    owner->m_trigger_cooldown =
        std::max(0.f, owner->m_trigger_cooldown - std::max(0.f, std::isfinite(dt) ? dt : 0.f));

    if (!flower->m_defending || flower->IsDead() ||
        owner->m_trigger_cooldown > game_config::entity_collision_epsilon ||
        flower->Mana() <= game_config::entity_collision_epsilon)
        return;

    const float spent = flower->Mana() * 0.5f;
    if (!flower->TryConsumeMana(spent)) return;
    if (CGameWorld* world = flower->GameWorld())
        world->ChainLightning(*flower, spent * MagicEyeDamagePerMana(rarity), 7, flower);
    owner->m_trigger_cooldown = 1.f;
}

void CMagicEyeBehavior::OnPetalSpawned(CPetal* raw_owner, ERarity, CFlower* flower)
{
    auto* owner = dynamic_cast<CMagicEyePetal*>(raw_owner);
    if (!owner) return;
    owner->m_hidden = true;
    owner->m_trigger_cooldown = 0.f;
    if (flower)
    {
        owner->Pos() = flower->Pos();
        owner->PrevPos() = flower->Pos();
    }
    owner->m_vel = {};
}

SPetalStats CMagicBubbleBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = 0.f;
    stats.health = game_config::default_bubble_base_health * MagicAttributeScale(rarity);
    stats.reload = BubbleReload(rarity);
    stats.preload = game_config::default_bubble_reload_common;
    stats.copy = 1;
    stats.mass = game_config::default_bubble_mass;
    stats.radius = game_config::default_bubble_base_radius;
    return stats;
}

void CMagicBubbleBehavior::OnTick(CPetal* owner, ERarity rarity, CFlower* flower, float)
{
    if (!owner || !flower) return;
    MovePetalToOrbit(owner, flower, GetNeutralOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                     true);
    if (!flower->m_defending || owner->m_lifetime < BubbleReload(rarity)) return;
    if (!flower->TryConsumeMana(MagicManaCost(5.f, rarity))) return;

    const float facing = std::isfinite(flower->FacingAngle()) ? flower->FacingAngle() : 0.f;
    const florrbt::Vector2f direction{ std::cos(facing), std::sin(facing) };
    flower->m_vel += direction * game_config::default_bubble_boost_speed;
    owner->Health() = 0.f;
}

float CMagicLightningBehavior::GetSpawnManaCost(ERarity rarity) const
{
    return MagicManaCost(magic_petal_data::magic_lightning_mana_cost_common, rarity);
}

SPetalStats CMagicLightningBehavior::GetPetalStats(ERarity rarity) const
{
    const float scale = MagicAttributeScale(rarity);
    SPetalStats stats;
    stats.damage = magic_petal_data::magic_lightning_damage_common * scale;
    stats.health = 20.f * scale;
    stats.reload = magic_petal_data::magic_lightning_reload_seconds;
    stats.preload = magic_petal_data::magic_lightning_reload_seconds;
    stats.copy = 1;
    stats.mass = game_config::default_lightning_mass;
    stats.radius = game_config::default_lightning_base_radius;
    return stats;
}

void CMagicLightningBehavior::OnTick(CPetal* owner, ERarity rarity, CFlower* flower, float dt)
{
    if (!owner || !flower) return;
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                              true, dt);
    if (!flower->m_attacking) return;
    if (CGameWorld* world = owner->GameWorld())
        world->MagicChainLightning(*owner, magic_petal_data::magic_lightning_damage_common * MagicAttributeScale(rarity),
                                   2 + std::max(0, GetPetalLevel(rarity) - 1), 3, flower);
    owner->Health() = 0.f;
}

SFlowerStats CMagicCactusBehavior::GetStats(ERarity rarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    stats.max_mana = MagicManaCost(magic_petal_data::magic_cactus_mana_capacity_common, rarity);
    return stats;
}

SPetalStats CMagicCactusBehavior::GetPetalStats(ERarity rarity) const
{
    const float scale = MagicAttributeScale(rarity);
    SPetalStats stats;
    stats.damage = 7.f * scale;
    stats.health = 15.f * scale;
    stats.reload = 1.f;
    stats.preload = 1.f;
    stats.copy = 1;
    stats.mass = game_config::default_cactus_mass;
    stats.radius = game_config::default_cactus_base_radius;
    return stats;
}

void CMagicCactusBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                              true, dt);
}
