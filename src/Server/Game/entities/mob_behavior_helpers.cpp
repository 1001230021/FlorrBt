#include "mob_behavior_internal.h"
#include "../gameworld.h"

namespace mob_behavior_detail
{
void CaptureRuntimeHandle(CSnapshotWriter& writer, std::string_view prefix, const SEntityHandle& handle)
{
    const std::string base(prefix);
    writer.Field(base + "_id", handle.id);
    writer.UInt64(base + "_generation", handle.generation);
    writer.Field(base + "_world_id", handle.world_id);
    writer.UInt64(base + "_world_instance_generation", handle.world_instance_generation);
}

SEntityHandle RestoreRuntimeHandle(const CSnapshotReader& reader, std::string_view prefix, CGameWorld* world)
{
    const std::string base(prefix);
    SEntityHandle handle;
    handle.id = reader.Int(base + "_id", -1);
    handle.generation = reader.UInt64(base + "_generation");
    handle.world_id = reader.UInt32(base + "_world_id");
    handle.world_instance_generation = reader.UInt64(base + "_world_instance_generation");

    // 旧快照仅存 ID 时，在恢复世界中解析一次并补足代数，避免 ID 重用后误指新实体。
    const bool has_world_identity = reader.Has(base + "_world_id") && reader.Has(base + "_world_instance_generation");
    if (world && handle.IsValid() && !has_world_identity)
    {
        if (CEntity* entity = world->GetEntity(handle.id, handle.generation)) handle = entity->GetHandle();
        else handle = {};
    }
    else if (!handle.IsValid() && world && handle.id >= 0 && !has_world_identity)
    {
        if (CEntity* entity = world->GetEntity(handle.id)) handle = entity->GetHandle();
    }
    return handle;
}

float HornetMissileSpeed(ERarity rarity)
{
    int level = GetLevel(rarity);
    return game_config::mob_hornet_missile_speed *
           (1.f + game_config::mob_hornet_missile_speed_level_step * static_cast<float>(level));
}

float GetMobHealthScaleForRarity(ERarity rarity)
{
    return game_config::GetMobHealthScaleForLevel(GetLevel(rarity));
}

SMobStats ScaleMobStats(SMobStats stats, ERarity rarity)
{
    int level = GetLevel(rarity);
    float health_scale = GetMobHealthScaleForRarity(rarity);
    float damage_scale = std::pow(game_config::mob_damage_scale_base, static_cast<float>(level - 1));
    float radius_scale = game_config::GetMobRadiusScaleForLevel(level);
    float horizon_scale = std::pow(static_cast<float>(level), game_config::mob_horizon_scale_exp);
    float mass_scale = game_config::GetMobMassScaleForLevel(level);

    stats.max_health *= health_scale;
    stats.damage *= damage_scale;
    stats.armor *= damage_scale;
    stats.radius *= radius_scale;
    stats.horizon *= horizon_scale;
    stats.mass *= mass_scale;
    if (std::isfinite(stats.acceleration) && stats.acceleration > 0.f)
        stats.acceleration *= std::max(0.f, game_config::mob_acceleration_multiplier);
    return stats;
}

SMobStats ScaleSummonedMobStats(SMobStats stats, ERarity rarity)
{
    const float base_radius = stats.radius;
    const float base_mass = stats.mass;
    const float rarity_bonus = game_config::mob_summoned_rarity_linear_scale * GetRarityValueLevel(rarity);
    stats = ScaleMobStats(stats, rarity);
    stats.radius = base_radius *
                   (1.f + rarity_bonus * std::max(0.f, game_config::mob_summoned_radius_bonus_multiplier));
    stats.mass = base_mass * (1.f + rarity_bonus * std::max(0.f, game_config::mob_summoned_mass_bonus_multiplier)) *
                 std::max(0.f, game_config::mob_summoned_mass_multiplier);
    return stats;
}

SMobStats ScaleHornetStats(SMobStats stats, ERarity rarity)
{
    stats = ScaleMobStats(stats, rarity);
    stats.horizon = HornetMissileSpeed(rarity) * game_config::default_missile_lifetime *
                    game_config::mob_hornet_horizon_lifetime_multiplier;
    return stats;
}

SMobStats ScaleFixedHorizonMobStats(SMobStats stats, ERarity rarity)
{
    const float base_horizon = stats.horizon;
    stats = ScaleMobStats(stats, rarity);
    stats.horizon = base_horizon;
    return stats;
}

SMobStats ScaleAntEggStats(SMobStats stats, ERarity rarity)
{
    const float fixed_mass = stats.mass;
    stats = ScaleMobStats(stats, rarity);
    stats.mass = fixed_mass;
    return stats;
}

SMobStats FireAntStats(SMobStats stats)
{
    stats.damage *= game_config::mob_fire_ant_damage_multiplier;
    return stats;
}

SMobStats TermiteStats(SMobStats stats)
{
    stats.max_health *= game_config::mob_termite_health_multiplier;
    return stats;
}

SFlowerStats ScaleFlowerStats(SFlowerStats stats, ERarity rarity)
{
    static_cast<SMobStats&>(stats) = ScaleMobStats(stats, rarity);
    if (std::isfinite(stats.acceleration) && stats.acceleration > 0.f)
        stats.acceleration *= std::max(0.f, game_config::flower_acceleration_multiplier);
    return stats;
}

SFlowerStats NormalFlowerBaseStats()
{
    SFlowerStats stats;
    stats.max_health = game_config::mob_normal_flower_max_health;
    stats.armor = game_config::mob_normal_flower_armor;
    stats.damage = game_config::mob_normal_flower_damage;
    stats.radius = game_config::default_flower_radius;
    stats.mass = game_config::mob_normal_flower_mass;
    stats.horizon = game_config::default_horizon;
    stats.max_absorb_range = game_config::default_absorb_range;
    stats.max_velocity = game_config::default_max_velocity;
    stats.acceleration = game_config::default_acceleration;
    stats.petal_rotation_speed = game_config::mob_normal_flower_petal_rotation_speed;
    return stats;
}

float DotProduct(florrbt::Vector2f lhs, florrbt::Vector2f rhs)
{ return lhs.x * rhs.x + lhs.y * rhs.y; }

florrbt::Vector2f NormalizeOrZero(florrbt::Vector2f value)
{
    if (!std::isfinite(value.x) || !std::isfinite(value.y)) return { 0.f, 0.f };
    float len = Length(value);
    if (!std::isfinite(len) || len <= game_config::entity_collision_epsilon) return { 0.f, 0.f };
    return value / len;
}

float FiniteNonNegative(float value, float fallback)
{
    return std::isfinite(value) ? std::max(0.f, value) : fallback;
}

florrbt::Vector2f GetEntityVelocity(CEntity* entity)
{
    if (auto* mob = dynamic_cast<CMobBase*>(entity)) return mob->m_vel;
    if (auto* projectile = dynamic_cast<CProjectile*>(entity)) return projectile->m_vel;
    return { 0.f, 0.f };
}

std::string FormatDummyNumber(float value)
{
    if (!std::isfinite(value)) return "0";

    const float abs_value = std::abs(value);
    const char* suffix = "";
    float scaled = value;
    if (abs_value >= 1000000000.f)
    {
        scaled = value / 1000000000.f;
        suffix = "b";
    } else if (abs_value >= 1000000.f)
    {
        scaled = value / 1000000.f;
        suffix = "m";
    } else if (abs_value >= 1000.f)
    {
        scaled = value / 1000.f;
        suffix = "k";
    }

    float abs_scaled = std::abs(scaled);
    int precision = abs_scaled >= 100.f ? 0 : (abs_scaled >= 10.f ? 1 : 2);

    std::ostringstream out;
    out << std::fixed << std::setprecision(precision) << scaled;

    std::string text = out.str();
    if (text.find('.') != std::string::npos)
    {
        while (!text.empty() && text.back() == '0')
            text.pop_back();
        if (!text.empty() && text.back() == '.') text.pop_back();
    }
    text += suffix;
    return text;
}

void SendDummyDamageReport(CGameContext* context, const SPlayerSessionRef& session, float total_damage, float dps)
{
    if (!context) return;
    CPlayer* player = context->PlayerDirectory().FindPlayerById(session.id);
    if (!player || !player->IsAuthenticated() || !player->MatchesSession(session)) return;
    auto* service = context->Extensions().Globals().Find<IChatService>();
    if (!service) return;

    std::string message = "Dummy total dmg: " + FormatDummyNumber(total_damage) + " | DPS: " + FormatDummyNumber(dps);
    const SChatEntry chat = service->Submit(nullptr, { 0.f, 0.f }, EChatFlag::Server, 0, "Dummy", message,
                                                     static_cast<int>(player->GetId()));
    if (!chat.message.empty()) service->SendTo(*player, chat);
}

float DummyInitialReportDelay(const CEntity* attacker)
{
    float delay = std::max(0.f, game_config::mob_dummy_damage_report_interval);
    const auto* flower = dynamic_cast<const CFlower*>(attacker);
    if (!flower) return delay;

    for (const CPetalSlot& slot : flower->GetSlots())
    {
        if (!slot.m_available || slot.IsBanned()) continue;
        for (const CPetal* petal : slot.m_p_petals)
        {
            if (!petal || petal->m_hidden || petal->IsMarkedForDes() || petal->Health() <= 0.f) continue;
            if (petal->m_final_petal_stats.damage <= 0.f) continue;
            delay = std::max(delay, std::max(0.f, petal->m_final_petal_stats.reload));
        }
    }
    return delay;
}

florrbt::Vector2f GetHornetShotDirection(CEntity* shooter, CEntity* target, float missile_speed, ERarity rarity)
{
    if (!shooter || !target) return { 0.f, 0.f };

    florrbt::Vector2f direct = NormalizeOrZero(target->Pos() - shooter->Pos());
    if ((!shooter->IsExpensive() && !SupportsMobSkillAtLeast(rarity, ERarity::Mythic)) ||
        missile_speed <= game_config::entity_collision_epsilon)
        return direct;

    florrbt::Vector2f target_vel = GetEntityVelocity(target);
    if (LengthSq(target_vel) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        return direct;

    florrbt::Vector2f relative_pos = target->Pos() - shooter->Pos();
    float a = DotProduct(target_vel, target_vel) - missile_speed * missile_speed;
    float b = 2.f * DotProduct(relative_pos, target_vel);
    float c = DotProduct(relative_pos, relative_pos);
    float t = -1.f;

    if (std::abs(a) <= game_config::entity_collision_epsilon)
    {
        if (std::abs(b) > game_config::entity_collision_epsilon) t = -c / b;
    } else
    {
        float disc = b * b - 4.f * a * c;
        if (disc >= 0.f)
        {
            float root = std::sqrt(disc);
            float t1 = (-b - root) / (2.f * a);
            float t2 = (-b + root) / (2.f * a);
            if (t1 > game_config::entity_collision_epsilon) t = t1;
            if (t2 > game_config::entity_collision_epsilon && (t <= 0.f || t2 < t)) t = t2;
        }
    }

    if (t <= game_config::entity_collision_epsilon) return direct;

    florrbt::Vector2f lead_pos = target->Pos() + target_vel * t;
    florrbt::Vector2f lead_dir = NormalizeOrZero(lead_pos - shooter->Pos());
    return LengthSq(lead_dir) > game_config::entity_collision_epsilon ? lead_dir : direct;
}

ERarity PreviousRarity(ERarity rarity)
{
    int level = std::max(GetLevel(ERarity::Common), GetLevel(rarity) - 1);
    switch (level)
    {
    case 1:
        return ERarity::Common;
    case 2:
        return ERarity::Unusual;
    case 3:
        return ERarity::Rare;
    case 4:
        return ERarity::Epic;
    case 5:
        return ERarity::Legendary;
    case 6:
        return ERarity::Mythic;
    case 7:
        return ERarity::Ultra;
    case 8:
        return ERarity::Super;
    case 9:
        return ERarity::Eternal;
    default:
        return ERarity::Primordial;
    }
}

ERarity RarityFromNaturalMobLevel(int level)
{
    level = std::clamp(level, GetLevel(ERarity::Common), GetLevel(ERarity::Primordial));
    switch (level)
    {
    case 1:
        return ERarity::Common;
    case 2:
        return ERarity::Unusual;
    case 3:
        return ERarity::Rare;
    case 4:
        return ERarity::Epic;
    case 5:
        return ERarity::Legendary;
    case 6:
        return ERarity::Mythic;
    case 7:
        return ERarity::Ultra;
    case 8:
        return ERarity::Super;
    case 9:
        return ERarity::Eternal;
    default:
        return ERarity::Primordial;
    }
}

float LeafPieceRegenPerSecond(ERarity rarity)
{
    return std::max(0.f, game_config::mob_leaf_piece_regen_per_second) *
           std::max(0.f, GetMobHealthScaleForRarity(rarity));
}

int CountOwnedSummonedSoldierAnts(CGameWorld* world, const CEntity* owner)
{
    if (!world || !owner) return 0;

    int count = 0;
    world->ForEachEntity([&](CEntity* entity) {
        auto* mob = dynamic_cast<CMobBase*>(entity);
        if (!mob || mob->IsMarkedForDes() || mob->IsDead()) return;
        switch (mob->GetMobType())
        {
        case EMobType::SoldierAnt:
        case EMobType::SoldierFireAnt:
        case EMobType::SummonedSoldierAnt:
        case EMobType::QueenAntEgg:
        case EMobType::QueenFireAntEgg:
            break;
        default:
            return;
        }
        auto* controller = dynamic_cast<CSummonedMeleeController*>(mob->GetController());
        if (controller && controller->IsOwnedBy(owner)) ++count;
    });
    return count;
}

} // namespace mob_behavior_detail
