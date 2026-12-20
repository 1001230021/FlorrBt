#include "../petal_helpers.h"
#include "../../../gameworld.h"

SFlowerStats EmptyFlowerStats()
{
    SFlowerStats stats;
    stats.max_health = 0.f;
    stats.armor = 0.f;
    stats.damage = 0.f;
    stats.radius = 0.f;
    stats.mass = 0.f;
    stats.horizon = 0.f;
    stats.max_absorb_range = 0.f;
    stats.detection_multiplier = 1.f;
    stats.detection_range_bonus = 0.f;
    stats.max_velocity = 0.f;
    stats.acceleration = 0.f;
    stats.extra_hit_num = 0;
    stats.max_health_multiplier = 1.f;
    stats.max_mana = 0.f;
    stats.mana_regen = 0.f;
    stats.health_regen = 0.f;
    stats.defense_health_regen = 0.f;
    stats.recovery_multiplier = 1.f;
    stats.tridmgbonus = 0.f;
    stats.reach = 0.f;
    stats.petal_attraction_range = 0.f;
    stats.petal_dmg_multiplier = 1.f;
    stats.petal_reload_multiplier = 1.f;
    stats.petal_health_multiplier = 1.f;
    stats.petal_medicine_multiplier = 1.f;
    stats.healing_received_multiplier = 1.f;
    stats.overheal_to_shield = 0.f;
    stats.mult_summoned_health = 1.f;
    stats.mult_summoned_damage = 1.f;
    stats.poison_damage_multiplier = 1.f;
    stats.poison_duration_multiplier = 1.f;
    stats.body_poison_damage_multiplier = 0.f;
    stats.body_poison_duration = 0.f;
    stats.petal_extra_hit_num = 0;
    stats.petal_hit_compression_power = 0.f;
    stats.petal_swap_min_reload = game_config::default_petal_swap_min_reload;
    stats.petal_rotation_speed = 0.f;
    stats.petal_rotation_quantized = false;
    stats.petal_rotation_mode = EPetalRotationMode::Orbit;
    return stats;
}

float GetPetalRarityScale(ERarity rarity)
{
    return std::pow(game_config::default_petal_pow, static_cast<float>(GetLevel(rarity) - 1));
}

int GetPetalLevel(ERarity rarity)
{ return GetLevel(rarity); }

float GetPetalValueLevel(ERarity rarity)
{ return GetRarityValueLevel(rarity); }

float GetSpecialPetalLevel(ERarity rarity)
{
    return static_cast<float>(GetLevel(rarity));
}

float TriBonusDamage(ERarity rarity)
{
    return game_config::default_triangle_bonus_damage * GetPetalRarityScale(rarity);
}

float GetBaseOrbitRadius(const CPetal* owner, const CFlower* flower)
{
    if (!owner || !flower || !flower->GetFinalStats()) return 0.f;
    CEntity* anchor = owner->GetOrbitAnchor();
    if (!anchor || anchor == flower) return flower->GetFinalStats()->radius;
    return std::max(0.f, anchor->Radius());
}

float GetOrbitReach(const CPetal* owner, const CFlower* flower, bool include_mode_offset)
{
    if (!flower || !flower->GetFinalStats()) return 0.f;

    float reach = game_config::default_petal_neutral_reach;
    const EPetalType type = owner ? owner->GetPetalType() : EPetalType::None;
    const bool heavy = type == EPetalType::Heavy;
    const bool base_only = owner && (UsesBaseAndDefenseReach(type) || type == EPetalType::Sponge ||
                                     type == EPetalType::Totem || type == EPetalType::Laser);
    const bool ignores_bonus = owner && IgnoresReachBonus(type);

    // 特殊花瓣可忽略攻击/Third Eye 延伸，但非 Heavy 花瓣都使用防御距离缩减。
    if (flower->m_attacking && !base_only && !ignores_bonus)
        reach += flower->GetFinalStats()->reach + game_config::default_petal_attack_offset;
    if (include_mode_offset && flower->m_defending && !heavy)
        reach += game_config::default_petal_defend_offset;
    return reach;
}

float GetOrbitReach(const CFlower* flower, bool include_mode_offset)
{
    return GetOrbitReach(nullptr, flower, include_mode_offset);
}

float GetNeutralOrbitDistance(const CPetal* owner, const CFlower* flower)
{
    if (!owner || !flower || !flower->GetFinalStats()) return 0.f;
    float reach = game_config::default_petal_neutral_reach;
    if (flower->m_defending && owner->GetPetalType() != EPetalType::Heavy)
        reach += game_config::default_petal_defend_offset;
    return GetBaseOrbitRadius(owner, flower) + game_config::default_petal_orbit_radius +
           reach;
}

float GetOrbitDistance(const CPetal* owner, const CFlower* flower)
{
    if (!owner || !flower || !flower->GetFinalStats()) return 0.f;

    float distance = GetBaseOrbitRadius(owner, flower) + game_config::default_petal_orbit_radius +
                     GetOrbitReach(owner, flower, true);
    return distance;
}

florrbt::Vector2f GetOrbitCenter(const CPetal* owner, CFlower* flower)
{
    if (!owner || !flower) return {};
    CEntity* anchor = owner->GetOrbitAnchor();
    return anchor ? anchor->Pos() : flower->Pos();
}

float GetClosedClusterSpacing(const CPetal* owner)
{
    if (!owner) return game_config::default_petal_closed_cluster_spacing;

    switch (owner->GetPetalType())
    {
    case EPetalType::Dust:
        return game_config::default_petal_closed_cluster_spacing_dust;
    case EPetalType::AntEgg:
    case EPetalType::BeetleEgg:
    case EPetalType::Dahlia:
        return game_config::default_petal_closed_cluster_spacing_compact;
    default:
        return game_config::default_petal_closed_cluster_spacing;
    }
}

float GetClosedClusterRadius(const CPetal* owner, int copies_in_group)
{
    if (!owner || copies_in_group <= 1) return 0.f;

    const float sin_step = std::max(game_config::default_petal_closed_cluster_sin_min,
                                    std::sin(game_config::pi / static_cast<float>(copies_in_group)));
    const float adjacent_center_distance = owner->Radius() * GetClosedClusterSpacing(owner);
    return adjacent_center_distance / (2.0f * sin_step);
}

int GetPetalLayoutRank(const CPetal* owner, const CFlower* flower)
{
    if (!owner || !flower || owner->m_slot_index < 0 ||
        owner->m_slot_index >= static_cast<int>(flower->GetSlots().size()))
        return owner ? owner->m_copy_index : 0;

    const CPetalSlot& slot = flower->GetSlots()[owner->m_slot_index];
    const CPetalBehavior* behavior = slot.m_p_proto && slot.m_p_proto->m_p_behavior
                                         ? slot.m_p_proto->m_p_behavior.get()
                                         : nullptr;
    if (!behavior) return owner->m_copy_index;

    int rank = 0;
    for (const CPetal* candidate : slot.m_p_petals)
    {
        if (candidate == owner) break;
        // 重载中的空副本仍保留布局位置。
        if (!candidate || behavior->CountsForPetalLayout(candidate)) ++rank;
    }
    return rank;
}

std::optional<florrbt::Vector2f> GetGlobalOrbitPosition(CPetal* owner, CFlower* flower, float orbit_distance,
                                                               bool is_open,
                                                               std::optional<float> rotation_override,
                                                               std::optional<florrbt::Vector2f> center_override)
{
    if (!owner || !flower) return std::nullopt;

    int total_copies = flower->m_total_copies;
    int start_index = flower->GetStartCopyIndex(owner->m_slot_index);
    if (start_index < 0 || total_copies <= 0) return std::nullopt;

    florrbt::Vector2f global;
    florrbt::Vector2f orbit_center = center_override.value_or(GetOrbitCenter(owner, flower));
    const float rotation = rotation_override.value_or(flower->GetPetalRotationAngle());
    if // yinyang旋轉模式
        (flower->GetFinalStats()->petal_rotation_mode == EPetalRotationMode::YinYang && flower->GetYinYangCount() > 0)
    {
        int columns = flower->GetYinYangColumnCount();
        if (columns <= 0) return std::nullopt;

        int layout_index = start_index;
        if (is_open)
        {
            // 已释放的 Egg/Linker 只维持附属物归属，不在轨道中留空位；重载中的空副本仍占位。
            layout_index += GetPetalLayoutRank(owner, flower);
        }

        int column_index = layout_index % columns;
        int layer_index = layout_index / columns;
        float angle = rotation + (2.0f * game_config::pi * column_index) / static_cast<float>(columns);
        float layer_distance = static_cast<float>(layer_index) * game_config::default_petal_orbit_radius;
        global = orbit_center + florrbt::Vector2f(std::cos(angle), std::sin(angle)) * (orbit_distance + layer_distance);
        if (!is_open)
        {
            int copies_in_group = owner->m_max_slot_num;
            if (copies_in_group <= 0) copies_in_group = owner->m_base_petal_stats.copy;
            if (copies_in_group <= 0) return std::nullopt;

            float spread_radius = GetClosedClusterRadius(owner, copies_in_group);
            float sub_angle = (2.0f * game_config::pi * owner->m_copy_index) / static_cast<float>(copies_in_group);
            global += florrbt::Vector2f(std::cos(sub_angle), std::sin(sub_angle)) * spread_radius;
        }

    } else if (is_open)
    { // 非yinyang
        float angle = rotation +
                      (2.0f * game_config::pi * (start_index + GetPetalLayoutRank(owner, flower))) /
                          static_cast<float>(total_copies);
        global = orbit_center + florrbt::Vector2f(std::cos(angle), std::sin(angle)) * orbit_distance;
    } else
    {
        float group_angle = rotation + (2.0f * game_config::pi * start_index) / static_cast<float>(total_copies);
        florrbt::Vector2f group_global =
            orbit_center + florrbt::Vector2f(std::cos(group_angle), std::sin(group_angle)) * orbit_distance;
        int copies_in_group = owner->m_max_slot_num;
        if (copies_in_group <= 0) copies_in_group = owner->m_base_petal_stats.copy;
        if (copies_in_group <= 0) return std::nullopt;

        float spread_radius = GetClosedClusterRadius(owner, copies_in_group);
        float sub_angle = (2.0f * game_config::pi * owner->m_copy_index) / static_cast<float>(copies_in_group);
        global = group_global + florrbt::Vector2f(std::cos(sub_angle), std::sin(sub_angle)) * spread_radius;
    }

    return global;
}

std::optional<florrbt::Vector2f> GetProjectedOrbitPosition(CPetal* owner, CFlower* flower,
    float orbit_distance, bool is_open, float time_offset)
{
    if (!owner || !flower) return std::nullopt;
    CEntity* anchor = owner->GetOrbitAnchor();
    florrbt::Vector2f anchor_velocity = flower->m_vel;
    florrbt::Vector2f center = GetOrbitCenter(owner, flower);
    if (const auto* moon = dynamic_cast<const CMoonPetal*>(anchor);
        moon && moon->m_slot_motion_prediction_initialized)
        center = moon->Pos() + moon->m_slot_motion_prediction_velocity * time_offset +
                 moon->m_slot_motion_prediction_acceleration * (0.5f * time_offset * time_offset);
    else
    {
        if (const auto* mob = dynamic_cast<const CMobBase*>(anchor)) anchor_velocity = mob->m_vel;
        else if (const auto* projectile = dynamic_cast<const CProjectile*>(anchor)) anchor_velocity = projectile->m_vel;
        center += anchor_velocity * time_offset;
    }
    const float rotation = flower->GetPetalRotationAngle() + flower->GetPetalRotationVelocity() * time_offset;
    return GetGlobalOrbitPosition(owner, flower, orbit_distance, is_open, rotation, center);
}

std::optional<florrbt::Vector2f> CPetalBehavior::GetSlotMotionTarget(CPetal* owner, CFlower* flower,
                                                                            float time_offset) const
{
    if (!owner || !flower) return std::nullopt;
    float distance = GetOrbitDistance(owner, flower);
    bool open = IsOpen();
    switch (owner->GetPetalType())
    {
    case EPetalType::Basil: case EPetalType::Battery: case EPetalType::Bulb:
    case EPetalType::BrokenEgg: case EPetalType::Bubble: case EPetalType::Web:
    case EPetalType::Pollen: case EPetalType::Honey: case EPetalType::Plank:
    case ToPetalType(EModPetalType::EouPheromone):
    case ToPetalType(EModPetalType::MagicBubble):
        distance = GetNeutralOrbitDistance(owner, flower);
        break;
    case EPetalType::Heavy:
        if (flower->m_defending)
            distance = GetBaseOrbitRadius(owner, flower) + game_config::default_petal_orbit_radius +
                       GetOrbitReach(owner, flower, false);
        break;
    case EPetalType::Cogwheel:
        distance = GetBaseOrbitRadius(owner, flower) + game_config::default_petal_orbit_radius +
                   GetOrbitReach(owner, flower, false);
        break;
    case EPetalType::Dandelion:
        if (flower->m_attacking) distance += game_config::default_dandelion_attack_extra_reach;
        break;
    case EPetalType::Sawblade:
        distance = GetBaseOrbitRadius(owner, flower) + game_config::default_petal_orbit_radius +
                   game_config::default_petal_neutral_reach +
                   (flower->m_attacking ? game_config::default_petal_attack_offset : 0.f) +
                   (flower->m_defending ? game_config::default_petal_defend_offset : 0.f);
        break;
    case EPetalType::Dust:
        open = flower->m_attacking;
        break;
    case ToPetalType(EModPetalType::Linker):
        if (const auto* linker = dynamic_cast<const CLinkerPetal*>(owner);
            linker && linker->m_released_from_slot && linker->m_has_released_orbit_angle)
        {
            const auto center = GetOrbitCenter(owner, flower);
            const float rotation = flower->GetPetalRotationAngle() + flower->GetPetalRotationVelocity() * time_offset +
                                   linker->m_released_orbit_angle_offset;
            return center + florrbt::Vector2f{std::cos(rotation), std::sin(rotation)} * GetOrbitDistance(owner, flower);
        }
        break;
    case EPetalType::Orange:
    {
        const int total = flower->m_total_copies;
        const int start = flower->GetStartCopyIndex(owner->m_slot_index);
        const int copies = std::max(1, owner->m_max_slot_num > 0 ? owner->m_max_slot_num : owner->m_base_petal_stats.copy);
        if (start < 0 || total <= 0) return std::nullopt;
        float reach = game_config::default_petal_neutral_reach;
        if (flower->m_attacking) reach += flower->GetFinalStats()->reach + game_config::default_petal_attack_offset;
        if (flower->m_defending) reach += game_config::default_petal_defend_offset;
        const float orbit = GetBaseOrbitRadius(owner, flower) + game_config::default_petal_orbit_radius + reach;
        const float ring = game_config::default_orange_circle_radius;
        const float group_angle = flower->GetPetalRotationAngle() + flower->GetPetalRotationVelocity() * time_offset +
                                  2.f * game_config::pi * static_cast<float>(start) / static_cast<float>(total);
        const florrbt::Vector2f radial{ std::cos(group_angle), std::sin(group_angle) };
        CEntity* anchor = owner->GetOrbitAnchor();
        const auto* anchor_mob = dynamic_cast<const CMobBase*>(anchor);
        const auto* anchor_projectile = dynamic_cast<const CProjectile*>(anchor);
        const florrbt::Vector2f anchor_velocity = anchor_mob ? anchor_mob->m_vel
            : anchor_projectile ? anchor_projectile->m_vel : flower->m_vel;
        const auto center = GetOrbitCenter(owner, flower) + anchor_velocity * time_offset + radial * (orbit + ring);
        const float base_angle = std::atan2(-radial.y, -radial.x);
        const float angle = base_angle + 2.f * game_config::pi * static_cast<float>(owner->m_copy_index) /
                                         static_cast<float>(copies);
        return center + florrbt::Vector2f{ std::cos(angle), std::sin(angle) } * ring;
    }
    default:
        break;
    }
    return GetProjectedOrbitPosition(owner, flower, distance, open, time_offset);
}

void CPetalBehavior::StepSlotMotionPrediction(CPetal* owner, CFlower* flower, float dt) const
{
    if (!owner || !flower || !(dt > 0.f) || !std::isfinite(dt)) return;
    const auto finite = [](const florrbt::Vector2f& value) {
        return std::isfinite(value.x) && std::isfinite(value.y);
    };
    if (owner->m_attraction_active && owner->GameWorld() && owner->m_target_ref.IsValid())
    {
        CEntity* target = owner->GameWorld()->ResolveEntity(owner->m_target_ref);
        if (target && !target->IsMarkedForDes())
        {
            const float duration = std::max(game_config::entity_collision_epsilon,
                                            game_config::default_healing_petal_target_move_time);
            const float elapsed = std::clamp(owner->m_attraction_elapsed, 0.f, duration);
            const auto* target_mob = dynamic_cast<const CMobBase*>(target);
            const auto* target_projectile = dynamic_cast<const CProjectile*>(target);
            const florrbt::Vector2f target_velocity = target_mob ? target_mob->m_vel
                : target_projectile ? target_projectile->m_vel : florrbt::Vector2f{};
            const auto evaluate = [&](float time) {
                const float t = std::clamp(time / duration, 0.f, 1.f);
                const float t2 = t * t, t3 = t2 * t;
                const float remaining = std::max(0.f, duration - elapsed);
                const auto end = target->Pos() + target_velocity * remaining;
                const auto start_tangent = owner->m_attraction_start_velocity * duration *
                    std::max(0.f, game_config::default_healing_petal_target_arc_momentum);
                const auto end_tangent = target_velocity * duration;
                return owner->m_attraction_start_pos * (2.f * t3 - 3.f * t2 + 1.f) +
                    start_tangent * (t3 - 2.f * t2 + t) + end * (-2.f * t3 + 3.f * t2) +
                    end_tangent * (t3 - t2);
            };
            const float sample = std::min(0.005f, std::max(0.001f, duration * 0.01f));
            const auto p0 = evaluate(elapsed);
            const auto p1 = evaluate(std::min(duration, elapsed + sample));
            const auto p2 = evaluate(std::min(duration, elapsed + 2.f * sample));
            owner->m_slot_motion_prediction_position = p0;
            owner->m_slot_motion_prediction_velocity = (p1 - p0) / sample;
            owner->m_slot_motion_prediction_acceleration = (p2 - p1 * 2.f + p0) / (sample * sample);
            owner->m_slot_motion_prediction_initialized = true;
            return;
        }
    }
    if (!owner->m_slot_motion_prediction_initialized)
    {
        owner->m_slot_motion_prediction_position = owner->Pos();
        owner->m_slot_motion_prediction_velocity = owner->m_vel;
        owner->m_slot_motion_prediction_acceleration = {};
        owner->m_slot_motion_prediction_relative_velocity = owner->m_vel - flower->m_vel;
        owner->m_slot_motion_prediction_relative_acceleration = {};
        owner->m_slot_motion_prediction_initialized = true;
        return;
    }

    owner->m_slot_motion_prediction_position += owner->m_slot_motion_prediction_velocity * dt;
    florrbt::Vector2f next_velocity{};
    CEntity* seek_target = owner->GameWorld() && owner->m_target_ref.IsValid()
        ? owner->GameWorld()->ResolveEntity(owner->m_target_ref) : nullptr;
    const bool target_released = seek_target && owner->m_target_release_timer > game_config::entity_collision_epsilon &&
                                 owner->m_target_release_ref.RefersTo(seek_target->GetHandle());
    const bool valid_target = seek_target && !target_released && owner->SharesPlane(*seek_target) &&
        !seek_target->IsDead() && !seek_target->IsMarkedForDes() && seek_target->CanCollide() &&
        seek_target != flower && dynamic_cast<CMobBase*>(seek_target) &&
        !CheckTeam(seek_target->Team(), flower->Team());
    if (valid_target)
    {
        const auto orbit_target = GetSlotMotionTarget(owner, flower, 0.f);
        const florrbt::Vector2f orbit_delta = orbit_target ? *orbit_target - owner->m_slot_motion_prediction_position
                                                           : florrbt::Vector2f{};
        const float orbit_distance = Length(orbit_delta);
        florrbt::Vector2f pull{};
        if (orbit_distance > game_config::entity_collision_epsilon)
        {
            const float reference = std::max({1.f, GetOrbitDistance(owner, flower), owner->Radius()});
            const float ratio = std::clamp(orbit_distance / reference, 0.f, 8.f);
            const float gain = 1.f + std::max(0.f, game_config::default_petal_target_return_distance_gain) * ratio * ratio;
            float speed = orbit_distance * std::max(0.f, game_config::default_petal_orbit_k) *
                std::max(0.f, game_config::default_petal_target_orbit_tether) * gain;
            const float maximum = std::max(0.f, game_config::default_petal_target_return_max_speed);
            if (maximum > game_config::entity_collision_epsilon) speed = std::min(speed, maximum);
            pull = orbit_delta / orbit_distance * speed;
        }

        const auto seek_delta = seek_target->Pos() - owner->m_slot_motion_prediction_position;
        const float seek_distance = Length(seek_delta);
        if (seek_distance > game_config::entity_collision_epsilon)
        {
            float seek_speed = GetLockedTargetAcceleration(flower, 1.f, true);
            const float base_speed = GetLockedTargetAcceleration(flower, 1.f, false);
            if (seek_speed > game_config::entity_collision_epsilon)
                seek_speed = std::clamp(seek_speed, base_speed, std::max(base_speed, base_speed * 2.f));
            next_velocity = seek_delta / seek_distance * seek_speed + pull;
            const auto* target_mob = dynamic_cast<const CMobBase*>(seek_target);
            const auto* target_projectile = dynamic_cast<const CProjectile*>(seek_target);
            const florrbt::Vector2f target_velocity = target_mob ? target_mob->m_vel
                : target_projectile ? target_projectile->m_vel : florrbt::Vector2f{};
            const auto predicted_target = seek_target->Pos() + target_velocity * dt;
            const auto to_target = predicted_target - owner->m_slot_motion_prediction_position;
            const float distance = Length(to_target);
            if (distance > game_config::entity_collision_epsilon)
            {
                const auto direction = to_target / distance;
                const float approach = next_velocity.x * direction.x + next_velocity.y * direction.y;
                if (approach > 0.f && approach * dt + game_config::entity_collision_epsilon >= distance)
                    next_velocity = direction * (distance / dt);
            }
        }
    }
    else if (const auto target = GetSlotMotionTarget(owner, flower, 0.f))
    {
        const float rate = std::max(0.f, game_config::default_petal_orbit_k *
            game_config::default_petal_follow_k_multiplier * std::max(0.f, game_config::default_petal_follow_multiplier));
        next_velocity = (*target - owner->m_slot_motion_prediction_position) * rate;
    }
    else return;
    const auto previous_relative_velocity = owner->m_slot_motion_prediction_relative_velocity;
    const auto next_relative_velocity = next_velocity - flower->m_vel;
    const auto relative_acceleration = (next_relative_velocity - previous_relative_velocity) / dt;
    owner->m_slot_motion_prediction_relative_velocity = finite(next_relative_velocity)
        ? next_relative_velocity : florrbt::Vector2f{};
    owner->m_slot_motion_prediction_relative_acceleration = finite(relative_acceleration)
        ? relative_acceleration : florrbt::Vector2f{};
    const auto acceleration = (next_velocity - owner->m_slot_motion_prediction_velocity) / dt;
    owner->m_slot_motion_prediction_acceleration = finite(acceleration) ? acceleration : florrbt::Vector2f{};
    owner->m_slot_motion_prediction_velocity = finite(next_velocity) ? next_velocity : florrbt::Vector2f{};
}
