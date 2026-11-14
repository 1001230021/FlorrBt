#include "../extensions/extension_runtime.h"
#include "../../../Shared/circle_contact.h"
#include "../controllers/melee_controller.h"
#include "../controllers/ranged_motion.h"
#include "../controllers/pickup_controller.h"
#include "../controllers/player_controller.h"
#include "../gamecontext.h"
#include "../gameworld.h"
#include "../player.h"
#include "../states/states.h"
#include "../../HotReload/snapshot_archive.h"
#include "flower.h"
#include "eou_mob.h"
#include "mob.h"
#include "expansion_mobs.h"
#include "../../../Shared/mob_skill_rules.h"
#include "petals/petal.h"
#include "petals/petal_slot.h"
#include "projectile.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
using CBasicMob = CMob<SMobStats>;
using CAttackableBasicMob = CAttackableMob<SMobStats>;
using CSkillCasterBasicMob = CSkillCasterMob<SMobStats>;

enum class EFireflyLarvaVisualVariant : std::uint8_t
{
    Head = 0,
    Thorax = 1,
    Tail = 7,
};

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

float DotProduct(florrbt::Vector2f lhs, florrbt::Vector2f rhs) { return lhs.x * rhs.x + lhs.y * rhs.y; }

florrbt::Vector2f NormalizeOrZero(florrbt::Vector2f value)
{
    if (!std::isfinite(value.x) || !std::isfinite(value.y)) return { 0.f, 0.f };
    float len = Length(value);
    if (!std::isfinite(len) || len <= game_config::entity_collision_epsilon) return { 0.f, 0.f };
    return value / len;
}

float FiniteNonNegative(float value, float fallback = 0.f)
{
    return std::isfinite(value) ? std::max(0.f, value) : fallback;
}

constexpr std::size_t max_runtime_snapshot_entries = 4096;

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
    if (!SupportsMobSkillAtLeast(rarity, ERarity::Mythic) || missile_speed <= game_config::entity_collision_epsilon)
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

class CBandageBeetleMob : public CBasicMob
{
  public:
    using CBasicMob::CBasicMob;

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override
    { writer.Field("death_lock_started", m_death_lock_started); }
    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override
    {
        if (!CBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
        m_death_lock_started = reader.Bool("death_lock_started", false);
        return true;
    }
    void OnTickBegin(float dt) override
    {
        // 兼容旧快照以及王冠直接生成的锁血体，状态到期后也保留已触发记录。
        if (HasState<CUndeadState>()) m_death_lock_started = true;
        CBasicMob::OnTickBegin(dt);
    }

    void OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type) override
    {
        if (HasState<CUndeadState>()) m_death_lock_started = true;
        if (ShouldBlockDiggingDamage(this, attacker, dmg_type)) return;
        if (dmg_type == EDamageType::Normal) dmg = std::max(0.f, dmg - CombatArmor(m_base_stats.armor));
        if (dmg <= 0.f) return;
        if (TrySharePsionicDamage(this, dmg, attacker, dmg_type)) return;

        ApplyDamageDirect(dmg, attacker, dmg_type);
        if (IsMarkedForDes() && !m_death_lock_started && !HasState<CUndeadState>())
        {
            m_death_lock_started = true;
            CancelDestroy();
            Health() = std::max(game_config::mob_bandage_min_revive_health, Health());
            AddState(std::make_unique<CUndeadState>(this, GetBandageUndeadDuration(SkillProfileRarity(GetRarity())), GetRarity(), -1), EStateApplyTiming::DamageProtection);
            BeginPresentation(EEntityAnimation::DeathLock, GetBandageUndeadDuration(SkillProfileRarity(GetRarity())), FacingAngle());
        }
    }
  private:
    bool m_death_lock_started = false;
};

class CBeeMob : public CBasicMob
{
  public:
    using CBasicMob::CBasicMob;

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override { writer.Field("wave_timer", m_wave_timer); }

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override
    {
        if (!CBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
        m_wave_timer = reader.Float("wave_timer", m_wave_timer);
        return true;
    }

    void MoveTowards(const florrbt::Vector2f& target_pos, float dt, float target_radius = -1.f) override
    {
        MoveTowards(target_pos, dt, target_radius, 0.f);
    }

    void MoveTowards(const florrbt::Vector2f& target_pos, float dt, float target_radius,
                     float full_speed_distance) override
    {
        MoveTowardsWithWave(target_pos, dt, target_radius, full_speed_distance, m_wave_timer);
    }

  private:
    float m_wave_timer = 0.f;
};

class CFireflyMob : public CAttackableBasicMob, public ILightningBoostSource
{
  public:
    using CAttackableBasicMob::CAttackableBasicMob;

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override
    {
        CBasicMob::CaptureRuntimeSnapshot(writer);
        writer.Field("wave_timer", m_wave_timer);
        writer.Field("lightning_cooldown", m_lightning_cooldown);
        writer.Field("active_lightning_cooldown", m_active_lightning_cooldown);
    }

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override
    {
        if (!CBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
        m_wave_timer = reader.Float("wave_timer", m_wave_timer);
        m_lightning_cooldown = FiniteNonNegative(reader.Float("lightning_cooldown", m_lightning_cooldown));
        m_active_lightning_cooldown =
            FiniteNonNegative(reader.Float("active_lightning_cooldown", m_active_lightning_cooldown));
        return true;
    }

    void OnTickActions(float dt) override
    {
        CBasicMob::OnTickActions(dt);
        if (m_lightning_cooldown > 0.f) m_lightning_cooldown = std::max(0.f, m_lightning_cooldown - dt);
        if (m_active_lightning_cooldown > 0.f) m_active_lightning_cooldown = std::max(0.f, m_active_lightning_cooldown - dt);
        if (!IsPlayerControlled() && IsSuperPlus() && m_active_lightning_cooldown <= 0.f) TryAttack(nullptr);
    }

    bool TryAttack(CEntity*) override
    {
        if (!GameWorld() || IsDead() || IsMarkedForDes() || HasState<CNullificationState>() ||
            !IsSuperPlus() || m_active_lightning_cooldown > 0.f) return false;
        return TryFireActiveLightning();
    }

    void MoveTowards(const florrbt::Vector2f& target_pos, float dt, float target_radius = -1.f) override
    {
        MoveTowards(target_pos, dt, target_radius, 0.f);
    }

    void MoveTowards(const florrbt::Vector2f& target_pos, float dt, float target_radius,
                     float full_speed_distance) override
    {
        MoveTowardsWithWave(target_pos, dt, target_radius, full_speed_distance, m_wave_timer);
    }

    void OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type) override
    {
        const bool was_alive = !IsDead();
        CBasicMob::OnTakeDamage(dmg, attacker, dmg_type);
        if (!was_alive || IsDead() || IsMarkedForDes()) return;
        if (dmg <= 0.f || m_lightning_cooldown > 0.f) return;
        if (!GameWorld()) return;

        // 低于 Super 仅反击怪物；Super 反击任意攻击者，更高档位还会主动攻击。
        if (!SupportsMobSkillAtLeast(GetRarity(), ERarity::Super) && !IsMobAttacker(attacker)) return;

        FireChainLightning();
    }

    bool IsSuperPlus() const { return SupportsMobSkillAtLeast(GetRarity(), ERarity::Eternal); }

    static bool IsMobAttacker(const CEntity* attacker)
    {
        if (!attacker || dynamic_cast<const CPlayerFlower*>(attacker)) return false;
        return dynamic_cast<const CMobBase*>(attacker) != nullptr;
    }

    void FireChainLightning()
    {
        m_lightning_cooldown = game_config::mob_firefly_lightning_cooldown_seconds;
        BeginPresentation(EEntityAnimation::Attack, .25f, FacingAngle());
        const float lightning = FireflyLightningDamage(GetRarity());
        const int bounces = FireflyLightningBounces(GetRarity());
        if (ShouldUseMagicLightning())
            GameWorld()->MagicChainLightning(*this, lightning, bounces, bounces, this);
        else
            GameWorld()->ChainLightning(*this, lightning, bounces, this);
    }

    bool ShouldUseMagicLightning() const
    {
        // 魔法萤火虫的反击和主动攻击均使用蓝色魔法连锁。
        return GetMobType() == EMobType::MagicFirefly;
    }

    // 高于 Super 时主动攻击连锁范围内最近的敌人。
    bool TryFireActiveLightning()
    {
        m_active_lightning_cooldown = game_config::mob_firefly_active_lightning_interval_seconds;
        CGameWorld* world = GameWorld();
        if (!world || IsDead() || IsMarkedForDes()) return false;

        const float range = game_config::WorldUnits(256.f);
        const float query_radius = Radius() + range + game_config::WorldUnits(256.f);
        CMobBase* best = nullptr;
        float best_dist_sq = std::numeric_limits<float>::max();
        world->GetSpatialGrid().ForEachInRange(Pos(), query_radius, [&](const CEntity* entity) {
            const auto* mob = dynamic_cast<const CMobBase*>(entity);
            if (!mob || mob == this || mob->IsMarkedForDes() || mob->IsDead()) return;
            if (mob->GetMobType() == EMobType::Ghost && !CanPerceiveGhost(this, mob->GetRarity())) return;
            if (mob->Team() == Team()) return;
            if (mob->HasState<CNullificationState>()) return;

            const float dist_sq = DistanceSq(Pos(), mob->Pos());
            const float edge = std::sqrt(dist_sq) - mob->Radius() - Radius();
            if (edge > range) return;
            if (dist_sq < best_dist_sq)
            {
                best_dist_sq = dist_sq;
                best = const_cast<CMobBase*>(mob);
            }
        });
        if (!best) return false;
        FireChainLightning();
        return true;
    }

    static float FireflyLightningDamage(ERarity rarity)
    {
        // 闪电伤害每提升一档乘三。
        return game_config::mob_firefly_lightning_damage *
               std::pow(3.f, static_cast<float>(GetRaritySortRank(rarity) - 1.f));
    }

    float LightningBoostDamage() const override { return FireflyLightningDamage(GetRarity()); }
    float LightningBoostDamageAtRarity(ERarity rarity) const override { return FireflyLightningDamage(rarity); }

    static int FireflyLightningBounces(ERarity rarity)
    {
        return game_config::mob_firefly_lightning_bounces +
               std::max(0, static_cast<int>(GetRaritySortRank(SkillProfileRarity(rarity)) - 1.f));
    }

  private:
    float m_wave_timer = 0.f;
    float m_lightning_cooldown = 0.f;
    float m_active_lightning_cooldown = 0.f;
};

class CJellyfishMob : public CAttackableBasicMob, public ILightningBoostSource
{
  public:
    using CAttackableBasicMob::CAttackableBasicMob;

    void OnTickActions(float dt) override
    {
        CAttackableBasicMob::OnTickActions(dt);
        m_lightning_cooldown = std::max(0.f, m_lightning_cooldown - dt);
    }

    bool TryAttack(CEntity*) override
    {
        if (!GameWorld() || IsDead() || IsMarkedForDes() || HasState<CNullificationState>() || m_lightning_cooldown > 0.f) return false;
        m_lightning_cooldown = std::max(game_config::server_fixed_dt, game_config::mob_jellyfish_lightning_interval);
        BeginPresentation(EEntityAnimation::Attack, .25f, FacingAngle());
        const int bounces = std::max(0, game_config::mob_jellyfish_lightning_bounces) +
            std::max(0, static_cast<int>(GetRaritySortRank(SkillProfileRarity(GetRarity()))) - 1);
        GameWorld()->ChainLightning(*this, LightningBoostDamage(), bounces, this,
            [this](const CMobBase& candidate) { return IsPlayerControlled() || dynamic_cast<const CPlayerFlower*>(&candidate); });
        return true;
    }

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override
    {
        CAttackableBasicMob::CaptureRuntimeSnapshot(writer);
        writer.Field("lightning_cooldown", m_lightning_cooldown);
    }

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override
    {
        if (!CAttackableBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
        m_lightning_cooldown = FiniteNonNegative(reader.Float("lightning_cooldown"));
        return true;
    }

    float LightningBoostDamage() const override { return LightningBoostDamageAtRarity(GetRarity()); }
    float LightningBoostDamageAtRarity(ERarity rarity) const override
    {
        const int level = std::max(1, static_cast<int>(GetRaritySortRank(rarity)));
        return std::max(0.f, game_config::mob_jellyfish_lightning_damage) *
               std::pow(std::max(0.f, game_config::mob_jellyfish_lightning_damage_scale),
                        static_cast<float>(level - 1));
    }
  private:
    float m_lightning_cooldown = 0.f;
};

float ScaleFireflyLarvaDamage(float base, ERarity rarity, float rarity_scale)
{
    return std::max(0.f, base) *
           std::pow(std::max(0.f, rarity_scale), std::max(0.f, GetRaritySortRank(rarity) - 1.f));
}

class CFireflyLarvaHeadMob final : public CMultiSegmentHeadMob<SMobStats>,
                                   public IAttackableMob,
                                   public ISkillCasterMob,
                                   public ILightningBoostSource
{
  public:
    using CMultiSegmentHeadMob<SMobStats>::CMultiSegmentHeadMob;

    void CollectTickDependencies(std::vector<SEntityHandle>& output) const override
    {
        CMultiSegmentHeadMob<SMobStats>::CollectTickDependencies(output);
        if (m_grabbed_target_ref.IsValid()) output.push_back(m_grabbed_target_ref);
    }

    void OnTickActions(float dt) override
    {
        auto* target = RefreshGrabTarget();
        if (!target) return;
        m_poison_refresh_timer -= std::max(0.f, dt);
        if (m_poison_refresh_timer <= 0.f)
        {
            const float refresh = std::max(game_config::server_fixed_dt,
                                           game_config::mob_firefly_larva_grab_poison_refresh_seconds);
            m_poison_refresh_timer = refresh;
            const float configured=ScaleFireflyLarvaDamage(game_config::mob_firefly_larva_poison_damage_per_second,GetRarity(),
                game_config::mob_firefly_larva_poison_damage_rarity_scale);
            // 跟随实际碰撞属性，而非只改 Common 基数，品质及运行时增伤后仍严格超过 25 倍。
            const double minimum=static_cast<double>(std::max(0.f,GetFinalStats()->damage))*26.0;
            const float poison_dps=std::max(configured,static_cast<float>(std::min(minimum,static_cast<double>(std::numeric_limits<float>::max()))));
            auto poison = std::make_unique<CPoisonState>(
                target, refresh * 1.5f,poison_dps,
                GetRarity(), this);
            if (poison->IsValid()) target->AddState(std::move(poison));
        }
    }

    void OnTickConstraints(float dt) override
    {
        CMultiSegmentHeadMob<SMobStats>::OnTickConstraints(dt);
        if (auto* target = RefreshGrabTarget()) HoldGrabbedTarget(*target, dt);
    }

    bool IsAttacking() const override { return m_attacking; }
    bool IsDefending() const override { return false; }
    void SetAttacking(bool attacking) override { m_attacking = attacking; }
    void SetDefending(bool) override {}
    bool TryAttack(CEntity* target) override { return TryCastSkill(grab_skill, target); }

    int GetSkillCount() const override { return 1; }

    bool CanCastSkill(int skill_index) const override
    {
        if (skill_index != grab_skill || !GameWorld() || IsDead() || IsMarkedForDes()) return false;
        if (HasState<CNullificationState>()) return false;
        CEntity* target = ResolveGrabbedTarget();
        return !target || !IsGrabWithinBreakDistance(*target);
    }

    bool TryCastSkill(int skill_index, CEntity* target) override
    {
        if (!CanCastSkill(skill_index)) return false;

        // 施法前清除失效或过远的旧抓取目标，不能等待维护阶段才解锁技能。
        if (m_grabbed_target_ref.IsValid()) ReleaseGrab();

        CEntity* selected = FindGrabTarget(target);
        if (!selected) return false;

        m_grabbed_target_ref = selected->GetHandle();
        m_poison_refresh_timer = 0.f;
        m_attacking = true;
        return true;
    }

    bool IsSkillBusy() const override
    {
        CEntity* target = ResolveGrabbedTarget();
        return target && IsGrabWithinBreakDistance(*target);
    }

    uint8_t GetWindupSkillId() const override { return 0; }

    float LightningBoostDamage() const override { return LightningBoostDamageAtRarity(GetRarity()); }
    float LightningBoostDamageAtRarity(ERarity rarity) const override
    {
        return ScaleFireflyLarvaDamage(game_config::mob_firefly_larva_lightning_damage, rarity,
                                       game_config::mob_damage_scale_base);
    }

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override
    {
        CMultiSegmentHeadMob<SMobStats>::CaptureRuntimeSnapshot(writer);
        CaptureRuntimeHandle(writer, "grabbed_target", m_grabbed_target_ref);
        writer.Field("poison_refresh_timer", m_poison_refresh_timer);
    }

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override
    {
        if (!CMultiSegmentHeadMob<SMobStats>::RestoreRuntimeSnapshot(reader, version, error)) return false;
        m_grabbed_target_ref = RestoreRuntimeHandle(reader, "grabbed_target", GameWorld());
        m_poison_refresh_timer = FiniteNonNegative(reader.Float("poison_refresh_timer", 0.f));
        m_attacking = m_grabbed_target_ref.IsValid();
        return true;
    }

  private:
    static constexpr int grab_skill = 0;

    bool IsValidGrabTarget(const CEntity* target) const
    {
        const auto* mob = dynamic_cast<const CMobBase*>(target);
        if (!mob || mob == this || mob->GameWorld() != GameWorld()) return false;
        if (mob->IsDead() || mob->IsMarkedForDes() || !mob->CanCollide()) return false;
        if (CheckTeam(Team(), mob->Team()) || ShareMultiSegmentAssembly(this, mob)) return false;
        if (HasState<CNullificationState>() || mob->HasState<CNullificationState>()) return false;
        return true;
    }

    CEntity* ResolveGrabbedTarget() const
    {
        CEntity* target = GameWorld() ? GameWorld()->ResolveEntity(m_grabbed_target_ref) : nullptr;
        return IsValidGrabTarget(target) ? target : nullptr;
    }

    bool IsGrabWithinContactDistance(const CEntity& target) const
    {
        const float contact = Radius() + target.Radius() +
                              Radius() * std::max(0.f, game_config::mob_firefly_larva_grab_contact_radius_multiplier);
        return DistanceSq(Pos(), target.Pos()) <= contact * contact;
    }

    bool IsGrabWithinBreakDistance(const CEntity& target) const
    {
        const float break_distance = Radius() + target.Radius() +
                                     Radius() * std::max(0.f, game_config::mob_firefly_larva_grab_break_radius_multiplier);
        return DistanceSq(Pos(), target.Pos()) <= break_distance * break_distance;
    }

    CEntity* FindGrabTarget(CEntity* preferred) const
    {
        if (IsValidGrabTarget(preferred) && IsGrabWithinContactDistance(*preferred)) return preferred;
        if (!GameWorld()) return nullptr;

        CEntity* best = nullptr;
        float best_distance_sq = std::numeric_limits<float>::max();
        const float query_radius = Radius() + std::max(0.f, game_config::mob_firefly_larva_grab_scan_radius);
        GameWorld()->GetSpatialGrid().ForEachInRange(Pos(), query_radius, [&](CEntity* candidate) {
            if (!IsValidGrabTarget(candidate) || !IsGrabWithinContactDistance(*candidate)) return;
            const float distance_sq = DistanceSq(Pos(), candidate->Pos());
            if (distance_sq >= best_distance_sq) return;
            best = candidate;
            best_distance_sq = distance_sq;
        });
        return best;
    }

    CMobBase* RefreshGrabTarget()
    {
        auto* target = dynamic_cast<CMobBase*>(ResolveGrabbedTarget());
        if (IsDead() || IsMarkedForDes() || !target || !IsGrabWithinBreakDistance(*target))
        { ReleaseGrab(); return nullptr; }
        m_attacking = true;
        return target;
    }

    void HoldGrabbedTarget(CEntity& target, float dt)
    {
        const florrbt::Vector2f forward{ std::cos(FacingAngle()), std::sin(FacingAngle()) };
        const florrbt::Vector2f desired = Pos() + forward * (Radius() + target.Radius() * 0.35f);
        const florrbt::Vector2f correction = desired - target.Pos();
        const float follow = std::clamp(std::max(0.f, dt) * 8.f, 0.f, 0.45f);
        target.Pos() += correction * follow;
        if (auto* mob = dynamic_cast<CMobBase*>(&target))
            mob->m_vel = mob->m_vel * (1.f - follow * 0.5f) + m_vel * (follow * 0.5f);
    }

    void ReleaseGrab()
    {
        m_grabbed_target_ref = {};
        m_poison_refresh_timer = 0.f;
        m_attacking = false;
    }

    SEntityHandle m_grabbed_target_ref;
    float m_poison_refresh_timer = 0.f;
    bool m_attacking = false;
};

class CFireflyLarvaBodyMob final : public CMultiSegmentBodyMob<SMobStats>, public ILightningBoostSource
{
  public:
    using CMultiSegmentBodyMob<SMobStats>::CMultiSegmentBodyMob;

    float LightningBoostDamage() const override { return LightningBoostDamageAtRarity(GetRarity()); }
    float LightningBoostDamageAtRarity(ERarity rarity) const override
    {
        const float base = IsTailSegment() ? game_config::mob_firefly_larva_tail_lightning_damage
                                           : game_config::mob_firefly_larva_lightning_damage;
        return ScaleFireflyLarvaDamage(base, rarity, game_config::mob_damage_scale_base);
    }

  private:
    bool IsTailSegment() const
    {
        const CMobBase* root = ResolveRoot();
        const CMobPrototype* prototype = root ? FindMobPrototype(root->GetMobType()) : nullptr;
        return root && prototype && SegmentIndex() == prototype->ResolveSegmentCount(root->GetRarity());
    }
};

class CHornetMob : public CSkillCasterBasicMob, public IHornetMob
{
  public:
    using CSkillCasterBasicMob::CSkillCasterBasicMob;
    std::uint32_t RuntimeSnapshotVersion() const override { return 2; }
    CPickupController* GetPickupController() override { return &m_skill_actions; }
    const CPickupController* GetPickupController() const override { return &m_skill_actions; }
    bool IsMovementControlledBySkill() const override { return m_skill_tick_owns_movement || m_skill_actions.IsActive(); }
    void OnBeforeRemoved(EEntityRemovalReason) override { m_skill_actions.Cancel(this); }
    void OnWorldTransferCommitted() override
    {
        // 轨道、抓取目标和排队发射属于原世界；迁入只保留冷却，不重放旧动作。
        m_skill_actions.Cancel(this);
        m_skill_tick_owns_movement = false;
        m_attack_windup_timer = 0.f;
        m_attack_target_ref = {};
        m_has_attack_direction = false;
        // 已装填弹药随结构迁移并完成身份映射，不再次消耗或补满。
    }
    void RemapTransferredReferences(TEntityHandleRemap mapping) noexcept override
    {
        CSkillCasterBasicMob::RemapTransferredReferences(mapping);
        m_loaded_missile_ref = RemapTransferredHandle(m_loaded_missile_ref, mapping);
        m_attack_target_ref = RemapTransferredHandle(m_attack_target_ref, mapping);
    }
    bool RestoreSkillActions(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override
    {
        return m_skill_actions.RestoreSnapshot(reader, version, error);
    }

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override
    {
        writer.Field("attack_timer", m_attack_timer);
        writer.Field("attack_windup_timer", m_attack_windup_timer);
        writer.Field("attack_recovery_timer", m_attack_recovery_timer);
        writer.Field("missile_reload_timer", m_missile_reload_timer);
        CJsonOwner actions = MakeJsonObject();
        CSnapshotWriter action_writer(actions.get());
        m_skill_actions.CaptureSnapshot(action_writer);
        writer.Node("special_actions", actions.release());
        CaptureRuntimeHandle(writer, "attack_target", m_attack_target_ref);
        CaptureRuntimeHandle(writer, "loaded_missile", m_loaded_missile_ref);
        writer.Field("attack_direction", m_attack_direction);
        writer.Field("has_attack_direction", m_has_attack_direction);
        writer.Field("missile_generation_suppressed", m_missile_generation_suppressed);
    }

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override
    {
        if (!CSkillCasterBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
        m_attack_timer = FiniteNonNegative(reader.Float("attack_timer", m_attack_timer));
        m_attack_windup_timer = FiniteNonNegative(reader.Float("attack_windup_timer", m_attack_windup_timer));
        m_attack_recovery_timer = FiniteNonNegative(reader.Float("attack_recovery_timer", m_attack_recovery_timer));
        m_missile_reload_timer = FiniteNonNegative(reader.Float("missile_reload_timer", m_missile_reload_timer));
        if (reader.Has("special_actions") && !RestoreSkillActions(CSnapshotReader(reader.Node("special_actions")), 1, error))
            return false;
        m_attack_target_ref = RestoreRuntimeHandle(reader, "attack_target", GameWorld());
        m_loaded_missile_ref = RestoreRuntimeHandle(reader, "loaded_missile", GameWorld());
        m_attack_direction = reader.Vector2("attack_direction", m_attack_direction);
        m_has_attack_direction = reader.Bool("has_attack_direction", m_has_attack_direction);
        m_missile_generation_suppressed =
            reader.Bool("missile_generation_suppressed", m_missile_generation_suppressed);
        return true;
    }

    void OnTickActions(float dt) override
    {
        m_attack_timer = std::max(0.f, m_attack_timer - dt);
        m_attack_recovery_timer = std::max(0.f, m_attack_recovery_timer - dt);
        m_skill_actions.TickActions(this, dt);
        if (m_attack_windup_timer > 0.f)
        {
            auto direction=m_attack_direction;
            if(!m_has_attack_direction)
                if(auto* target=GameWorld()->ResolveEntity(m_attack_target_ref);target && !target->IsDead() && !target->IsMarkedForDes())
                    direction=GetHornetShotDirection(this,target,HornetMissileSpeed(GetRarity()),GetRarity());
            if(LengthSq(direction)>.000001f)
                FacingAngle()=TurnRangedFacing(FacingAngle(),std::atan2(-direction.y,-direction.x),dt,game_config::mob_hornet_attack_windup);
            m_attack_windup_timer -= dt;
            if (m_attack_windup_timer <= 0.f) FireQueuedAttack();
        }
        CSkillCasterBasicMob::OnTickActions(dt);
        UpdateLoadedMissile(dt);
    }

    void OnTickBegin(float dt) override
    {
        CSkillCasterBasicMob::OnTickBegin(dt);
        m_skill_tick_owns_movement = false;
        m_skill_actions.BeginTick(this, dt);
    }

    void OnTickMotion(float dt) override
    {
        m_skill_tick_owns_movement = m_skill_actions.TickMotion(this, dt);
        CSkillCasterBasicMob::OnTickMotion(dt);
    }

    void OnTickConstraints(float dt) override
    {
        CSkillCasterBasicMob::OnTickConstraints(dt);
        m_skill_actions.Constrain(this);
    }

    bool IsFacingLocked() const override
    {
        return IsMovementControlledBySkill() || m_attack_windup_timer > 0.f || m_attack_recovery_timer > 0.f;
    }

    int GetSkillCount() const override
    {
        // 玩家接管保留原有四个手动技能入口，野生 AI 仍按品质开放。
        if (IsPlayerControlled()) return 4;
        if (SupportsMobSkillAtLeast(GetRarity(), ERarity::Eternal)) return 4;
        return SupportsMobSkillAtLeast(GetRarity(), ERarity::Super) ? 3 : 1;
    }

    bool CanCastSkill(int skill_index) const override
    {
        if (skill_index < 0 || skill_index >= GetSkillCount()) return false;
        if (!GameWorld() || IsDead() || IsMarkedForDes() || HasState<CNullificationState>()) return false;
        if (skill_index == hornet_missile_skill)
        {
            return m_attack_timer <= 0.f && m_attack_windup_timer <= 0.f && !m_skill_actions.IsActive() &&
                   !m_missile_generation_suppressed &&
                   (m_loaded_missile_ref.IsValid() || m_missile_reload_timer <= 0.f);
        }
        if (skill_index == hornet_summon_skill || skill_index == hornet_dash_skill || skill_index == hornet_grab_skill)
            return m_attack_windup_timer <= 0.f && !m_skill_actions.IsActive();
        return false;
    }

    bool TryCastSkill(int skill_index, CEntity* target) override
    {
        if (skill_index == hornet_summon_skill || skill_index == hornet_dash_skill || skill_index == hornet_grab_skill)
        {
            if (!CanCastSkill(skill_index)) return false;
            return m_skill_actions.TryStart(this, skill_index, target);
        }

        if (skill_index != hornet_missile_skill) return false;
        if (!target) return TryAttackInDirection({std::cos(FacingAngle()), std::sin(FacingAngle())});
        if (!CanCastSkill(skill_index) || target->GameWorld() != GameWorld() || target->IsDead() ||
            target->IsMarkedForDes() || CheckTeam(Team(), target->Team())) return false;
        if (!GetLoadedMissile()) return false;

        m_attack_target_ref = target ? target->GetHandle() : SEntityHandle{};
        m_has_attack_direction = false;
        m_attack_windup_timer = game_config::mob_hornet_attack_windup;
        BeginPresentation(EEntityAnimation::Windup, m_attack_windup_timer, FacingAngle());
        return true;
    }

    bool TryCastMissileInDirection(florrbt::Vector2f direction) override
    {
        if (IsDead() || IsMarkedForDes() || HasState<CNullificationState>() ||
            !std::isfinite(direction.x) || !std::isfinite(direction.y)) return false;
        if (m_attack_timer > 0.f || m_attack_windup_timer > 0.f || m_skill_actions.IsActive() ||
            m_missile_generation_suppressed || !GameWorld())
            return false;
        if (!GetLoadedMissile()) return false;

        const float length = Length(direction);
        if (!std::isfinite(length) || length <= game_config::entity_collision_epsilon) return false;
        m_attack_direction = direction / length;
        m_has_attack_direction = true;
        m_attack_target_ref = {};
        m_attack_windup_timer = game_config::mob_hornet_attack_windup;
        BeginPresentation(EEntityAnimation::Windup, m_attack_windup_timer, FacingAngle());
        return true;
    }

    void SetMissileGenerationSuppressed(bool suppressed, bool discard_loaded) override
    {
        m_missile_generation_suppressed = suppressed;
        if (!discard_loaded) return;
        if (CMissile* missile = FindLoadedMissile()) missile->MarkForDestroy(EEntityRemovalReason::Replaced);
        m_loaded_missile_ref = {};
        m_missile_reload_timer = 0.f;
    }

    bool TryAttack(CEntity* target) override
    {
        if (target) return TryCastSkill(hornet_missile_skill, target);
        return TryAttackInDirection({std::cos(FacingAngle()), std::sin(FacingAngle())});
    }
    bool TryAttackInDirection(florrbt::Vector2f direction) override { return TryCastMissileInDirection(direction); }
    bool IsSkillBusy() const override { return m_attack_windup_timer > 0.f || m_skill_actions.IsActive(); }
    uint8_t GetWindupSkillId() const override
    {
        if (m_skill_actions.IsActive()) return m_skill_actions.WindupSkillId();
        return m_attack_windup_timer > 0.f ? hornet_missile_windup_id : 0;
    }

  private:
    static constexpr int hornet_missile_skill = 0;
    static constexpr int hornet_summon_skill = 1;
    static constexpr int hornet_dash_skill = 2;
    static constexpr int hornet_grab_skill = 3;
    static constexpr uint8_t hornet_missile_windup_id = 1;

    CMissile* FindLoadedMissile()
    {
        if (!GameWorld() || !m_loaded_missile_ref.IsValid()) return nullptr;

        CEntity* entity = GameWorld()->ResolveEntity(m_loaded_missile_ref);
        auto* missile = dynamic_cast<CMissile*>(entity);
        if (!missile || missile->IsMarkedForDes() || missile->GetOwner() != this || !missile->IsAttachedToOwner())
        {
            return nullptr;
        }
        return missile;
    }

    void RefreshLoadedMissileState()
    {
        if (!m_loaded_missile_ref.IsValid()) return;
        if (FindLoadedMissile()) return;

        m_loaded_missile_ref = {};
        if (m_missile_reload_timer <= 0.f) m_missile_reload_timer = game_config::mob_hornet_missile_reload;
    }

    CMissile* GetLoadedMissile()
    {
        RefreshLoadedMissileState();
        if (!m_loaded_missile_ref.IsValid() && m_missile_reload_timer <= 0.f && !m_missile_generation_suppressed)
            SpawnLoadedMissile();
        return FindLoadedMissile();
    }

    florrbt::Vector2f LoadedMissileDirection() const
    {
        florrbt::Vector2f facing = { std::cos(FacingAngle()), std::sin(FacingAngle()) };
        if (LengthSq(facing) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
            facing = { 1.f, 0.f };
        return -facing;
    }

    florrbt::Vector2f LoadedMissilePosition() const
    {
        return Pos() + LoadedMissileDirection() * (Radius() * game_config::mob_hornet_missile_attach_offset);
    }

    void UpdateLoadedMissile(float dt)
    {
        if (!GameWorld() || IsMarkedForDes() || IsDead()) return;

        RefreshLoadedMissileState();
        if (m_loaded_missile_ref.IsValid()) return;
        if (m_missile_generation_suppressed) return;

        if (m_missile_reload_timer > 0.f)
        {
            m_missile_reload_timer = std::max(0.f, m_missile_reload_timer - dt);
            if (m_missile_reload_timer > 0.f) return;
        }

        SpawnLoadedMissile();
    }

    void SpawnLoadedMissile()
    {
        if (!GameWorld() || m_missile_generation_suppressed) return;

        int level = GetLevel(GetRarity());
        float missile_damage = game_config::mob_hornet_missile_base_damage *
                               std::pow(game_config::mob_damage_scale_base, static_cast<float>(level - 1));
        float missile_health = game_config::mob_hornet_missile_base_health * GetMobHealthScaleForRarity(GetRarity());
        float radius_scale = Radius() / std::max(game_config::entity_collision_epsilon, game_config::mob_hornet_radius);
        float missile_radius = game_config::mob_hornet_missile_radius * radius_scale;

        auto missile = std::make_unique<CMissile>(GameWorld(), LoadedMissilePosition(), missile_radius,
                                                  LoadedMissileDirection(), 0.f, missile_damage, missile_health,
                                                  game_config::default_missile_lifetime, this);
        missile->SetTeam(Team());
        missile->Mass() = game_config::GetMobProjectileMassForLevel(level);
        missile->AttachToOwner();

        CEntity* inserted = GameWorld()->InsertEntity(std::move(missile));
        if (!inserted)
        {
            m_missile_reload_timer = game_config::mob_hornet_missile_reload;
            return;
        }

        m_loaded_missile_ref = inserted->GetHandle();
        m_missile_reload_timer = 0.f;
    }

    void FireQueuedAttack()
    {
        auto clear_queued_attack = [this]() {
            m_attack_target_ref = {};
            m_attack_direction = { 1.f, 0.f };
            m_has_attack_direction = false;
        };

        if (!GameWorld())
        {
            clear_queued_attack();
            return;
        }
        CMissile* missile = GetLoadedMissile();
        if (!missile)
        {
            clear_queued_attack();
            return;
        }

        CEntity* target = GameWorld()->ResolveEntity(m_attack_target_ref);
        florrbt::Vector2f rear_direction = { std::cos(FacingAngle()), std::sin(FacingAngle()) };
        float missile_speed = HornetMissileSpeed(GetRarity());
        if (m_has_attack_direction)
        {
            rear_direction = m_attack_direction;
        } else if (target && !target->IsMarkedForDes() && !target->IsDead())
        {
            florrbt::Vector2f shot_direction = GetHornetShotDirection(this, target, missile_speed, GetRarity());
            if (LengthSq(shot_direction) >
                game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
                rear_direction = shot_direction;
        }

        if (LengthSq(rear_direction) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        {
            clear_queued_attack();
            return;
        }

        florrbt::Vector2f recoil_direction = -rear_direction;
        FacingAngle() = std::atan2(recoil_direction.y, recoil_direction.x);
        HasFacing() = true;

        florrbt::Vector2f spawn_pos =
            Pos() + rear_direction * (Radius() * game_config::mob_hornet_rear_spawn_radius_multiplier);
        missile->Pos() = spawn_pos;
        missile->PrevPos() = spawn_pos;
        missile->SetTeam(Team());
        if (!missile->Fire(rear_direction, missile_speed, game_config::default_missile_lifetime))
        {
            clear_queued_attack();
            RefreshLoadedMissileState();
            return;
        }

        m_loaded_missile_ref = {};
        m_missile_reload_timer = game_config::mob_hornet_missile_reload;
        BeginPresentation(EEntityAnimation::Attack, .2f, std::atan2(rear_direction.y, rear_direction.x));

        m_vel += recoil_direction * RangedRecoilSpeed();
        m_attack_timer = game_config::mob_hornet_attack_interval;
        m_attack_recovery_timer = game_config::mob_hornet_attack_recovery;
        clear_queued_attack();
    }

    float m_attack_timer = 0.f;
    float m_attack_windup_timer = 0.f;
    float m_attack_recovery_timer = 0.f;
    float m_missile_reload_timer = 0.f;
    CHornetSkillActions m_skill_actions;
    bool m_skill_tick_owns_movement = false;
    SEntityHandle m_attack_target_ref;
    SEntityHandle m_loaded_missile_ref;
    florrbt::Vector2f m_attack_direction = { 1.f, 0.f };
    bool m_has_attack_direction = false;
    bool m_missile_generation_suppressed = false;
};

class CCrabMob final : public CSkillCasterBasicMob, public ICrabDashMob
{
  public:
    using CSkillCasterBasicMob::CSkillCasterBasicMob;
    void OnWorldTransferCommitted() override
    {
        m_dash_skill_active = false;
        m_dash_skill_remaining = 0.f;
        m_dash_skill_recovery = 0.f;
    }

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override
    {
        CSkillCasterBasicMob::CaptureRuntimeSnapshot(writer);
        writer.Field("dash_skill_cooldown", m_dash_skill_cooldown);
        writer.Field("dash_skill_active", m_dash_skill_active);
        writer.Field("dash_skill_remaining", m_dash_skill_remaining);
        writer.Field("dash_skill_recovery", m_dash_skill_recovery);
        writer.Field("dash_skill_direction", m_dash_skill_direction);
    }

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override
    {
        if (!CSkillCasterBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
        m_dash_skill_cooldown = FiniteNonNegative(reader.Float("dash_skill_cooldown"));
        m_dash_skill_active = reader.Bool("dash_skill_active", reader.Bool("dash_skill_requested"));
        m_dash_skill_remaining = FiniteNonNegative(reader.Float("dash_skill_remaining"));
        m_dash_skill_recovery = FiniteNonNegative(reader.Float("dash_skill_recovery"));
        m_dash_skill_direction = reader.Vector2("dash_skill_direction", { 1.f, 0.f });
        const florrbt::Vector2f normalized_direction = NormalizeOrZero(m_dash_skill_direction);
        if (LengthSq(normalized_direction) <= game_config::entity_collision_epsilon *
                                                   game_config::entity_collision_epsilon)
            m_dash_skill_direction = { 1.f, 0.f };
        else
            m_dash_skill_direction = normalized_direction;
        return true;
    }

    void OnTickMotion(float dt) override
    {
        dt = FiniteNonNegative(dt);
        m_dash_skill_cooldown = std::max(0.f, m_dash_skill_cooldown - dt);
        m_dash_skill_recovery = std::max(0.f, m_dash_skill_recovery - dt);
        const SMobStats* stats = GetFinalStats();
        if (m_dash_skill_active && stats)
        {
            // 冲刺速度由当前配置最大速度和状态倍率决定。
            const float base_speed = std::isfinite(stats->max_velocity) && stats->max_velocity > 0.f
                                         ? stats->max_velocity
                                         : game_config::mob_crab_max_velocity;
            const float speed = FiniteNonNegative(base_speed) *
                                FiniteNonNegative(game_config::mob_crab_dash_speed_multiplier) *
                                FiniteNonNegative(GetMobMovementSpeedMultiplier(this));
            const float step = std::min(m_dash_skill_remaining, speed * dt);
            if (dt > 0.f && step > 0.f)
            {
                m_vel = m_dash_skill_direction * (step / dt);
                FacingAngle() = std::atan2(m_dash_skill_direction.y, m_dash_skill_direction.x);
                HasFacing() = true;
                m_dash_skill_remaining -= step;
            }
            if (m_dash_skill_remaining <= game_config::entity_collision_epsilon)
            {
                m_dash_skill_remaining = 0.f;
                m_dash_skill_active = false;
                m_dash_skill_recovery = std::max(0.f, game_config::mob_crab_dash_recovery);
            }
        }
        else if (m_dash_skill_recovery > 0.f && stats)
        {
            m_vel = florrbt::StepVelocityTowards(m_vel, {}, stats->acceleration, dt);
        }
        CSkillCasterBasicMob::OnTickMotion(dt);
    }

    int GetSkillCount() const override { return 1; }

    bool CanCastSkill(int skill_index) const override
    {
        return skill_index == 0 && GameWorld() && !IsMarkedForDes() && !IsDead() &&
               m_dash_skill_cooldown <= 0.f && !m_dash_skill_active;
    }

    bool TryCastSkill(int skill_index, CEntity* target) override
    {
        if (!CanCastSkill(skill_index)) return false;

        florrbt::Vector2f direction = target ? target->Pos() - Pos()
                                              : florrbt::Vector2f{ std::cos(FacingAngle()), std::sin(FacingAngle()) };
        if (LengthSq(direction) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
            direction = { 1.f, 0.f };
        m_dash_skill_direction = direction / Length(direction);
        m_dash_skill_active = true;
        m_dash_skill_remaining = FiniteNonNegative(game_config::mob_crab_dash_distance);
        m_dash_skill_cooldown = FiniteNonNegative(game_config::mob_crab_dash_cooldown);
        BeginPresentation(EEntityAnimation::Attack, .4f, std::atan2(m_dash_skill_direction.y, m_dash_skill_direction.x));
        return true;
    }

    bool TryAttack(CEntity* target) override { return TryCastSkill(0, target); }
    bool IsSkillBusy() const override { return m_dash_skill_active; }
    uint8_t GetWindupSkillId() const override { return 0; }

    bool IsDashActive() const override { return m_dash_skill_active; }
    bool IsDashRecovering() const override { return m_dash_skill_recovery > 0.f; }

  private:
    float m_dash_skill_cooldown = 0.f;
    bool m_dash_skill_active = false;
    float m_dash_skill_remaining = 0.f;
    float m_dash_skill_recovery = 0.f;
    florrbt::Vector2f m_dash_skill_direction = { 1.f, 0.f };
};

class CDandelionMob : public CAttackableBasicMob
{
  public:
    static constexpr int missile_capacity = 32;

    CDandelionMob(CGameWorld* pworld, florrbt::Vector2f pos, float r, EMobType mob_type, ERarity rarity,
                  const SMobStats& stats)
        : CAttackableBasicMob(pworld, pos, r, mob_type, rarity, stats)
    {
        m_loaded_missile_refs.fill({});
    }

    void CollectTransferDependencies(std::vector<SEntityHandle>& output) const override
    {
        if (!GameWorld()) return;
        for (const SEntityHandle& ref : m_loaded_missile_refs)
        {
            const auto* missile = dynamic_cast<const CDandelionMissile*>(GameWorld()->ResolveEntity(ref));
            if (missile && !missile->IsMarkedForDes() && !missile->IsDead() &&
                missile->GetOwner() == this && missile->IsAttachedToOwner())
                output.push_back(ref);
        }
    }
    void RemapTransferredReferences(TEntityHandleRemap mapping) noexcept override
    {
        CAttackableBasicMob::RemapTransferredReferences(mapping);
        for (auto& ref : m_loaded_missile_refs) ref = RemapTransferredHandle(ref, mapping);
    }

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override
    {
        CJsonOwner missiles = MakeJsonArray();
        for (int index = 0; index < missile_capacity; ++index)
        {
            CJsonOwner missile = MakeJsonObject();
            CSnapshotWriter missile_writer(missile.get());
            missile_writer.Field("index", index);
            const SEntityHandle& ref = m_loaded_missile_refs[index];
            missile_writer.Field("id", ref.id);
            missile_writer.UInt64("generation", ref.generation);
            missile_writer.Field("world_id", ref.world_id);
            missile_writer.UInt64("world_instance_generation", ref.world_instance_generation);
            AppendJson(missiles.get(), missile.release());
        }
        writer.Node("loaded_missiles", missiles.release());
        writer.Field("spawned_initial_missiles", m_spawned_initial_missiles);
        writer.Field("attack_committed", m_attack_committed);
        writer.Field("fire_active", m_fire_active);
        writer.Field("fire_timer", m_fire_timer);
        writer.Field("next_fire_index", m_next_fire_index);
    }

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override
    {
        if (!CAttackableBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
        m_loaded_missile_refs.fill({});
        const json_t* missiles = reader.Node("loaded_missiles");
        if (json_is_array(missiles))
        {
            const size_t count = std::min(json_array_size(missiles), static_cast<size_t>(missile_capacity));
            for (size_t i = 0; i < count; ++i)
            {
                CSnapshotReader missile(json_array_get(missiles, i));
                const int index = missile.Int("index", -1);
                if (index < 0 || index >= missile_capacity) continue;
                SEntityHandle ref;
                ref.id = missile.Int("id", -1);
                ref.generation = missile.UInt64("generation");
                ref.world_id = missile.UInt32("world_id");
                ref.world_instance_generation = missile.UInt64("world_instance_generation");
                const bool has_world_identity = missile.Has("world_id") && missile.Has("world_instance_generation");
                if (GameWorld() && ref.IsValid() && !has_world_identity)
                {
                    if (CEntity* entity = GameWorld()->GetEntity(ref.id, ref.generation)) ref = entity->GetHandle();
                    else ref = {};
                }
                else if (!ref.IsValid() && GameWorld() && ref.id >= 0 && !has_world_identity)
                {
                    if (CEntity* entity = GameWorld()->GetEntity(ref.id)) ref = entity->GetHandle();
                }
                m_loaded_missile_refs[index] = ref;
            }
        }
        m_spawned_initial_missiles = reader.Bool("spawned_initial_missiles", m_spawned_initial_missiles);
        m_attack_committed = reader.Bool("attack_committed", m_attack_committed);
        m_fire_active = reader.Bool("fire_active", m_fire_active);
        m_fire_timer = FiniteNonNegative(reader.Float("fire_timer", m_fire_timer));
        m_next_fire_index = std::clamp(reader.Int("next_fire_index", m_next_fire_index), 0, missile_capacity - 1);
        return true;
    }

    void OnTickActions(float dt) override
    {
        UpdateMissiles(dt);
    }

    void OnTickMotion(float dt) override
    {
        CAttackableBasicMob::OnTickMotion(dt);
        m_vel *= game_config::mob_stop_damping;
        if (LengthSq(m_vel) <= game_config::mob_stop_velocity_epsilon) m_vel = { 0.f, 0.f };
    }

    void OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type) override
    {
        float old_health = Health();
        CAttackableBasicMob::OnTakeDamage(dmg, attacker, dmg_type);
        if (old_health > Health() && old_health > 0.f) TryAttack(attacker);
    }

    bool TryAttack(CEntity*) override
    {
        if (!GameWorld() || IsMarkedForDes() || IsDead() || m_attack_committed) return false;

        if (!m_spawned_initial_missiles)
        {
            SpawnInitialMissiles();
            m_spawned_initial_missiles = true;
        }
        if (!HasLoadedMissile()) return false;

        m_attack_committed = true;
        m_fire_active = true;
        m_fire_timer = 0.f;
        m_attacking = true;
        m_defending = false;
        return true;
    }

    void OnBeforeRemoved(EEntityRemovalReason reason) override
    {
        if (reason == EEntityRemovalReason::Defeated)
        {
            // 击杀时一次发射全部已装填弹药。
            if (!m_spawned_initial_missiles)
            {
                SpawnInitialMissiles();
                m_spawned_initial_missiles = true;
            }
            while (FireNextMissile())
            {
            }
        } else
        {
            // 其他移除原因只销毁弹药，不触发死亡发射。
            for (int index = 0; index < missile_capacity; ++index)
            {
                CDandelionMissile* missile = FindMissile(index);
                if (!missile) continue;
                missile->MarkForDestroy(EEntityRemovalReason::OwnerRemoved);
                m_loaded_missile_refs[index] = {};
            }
        }
        RemoveTag(EEntityTag::ClearOwnedEntitiesOnDestroy);
    }

  private:
    static int MissileCount() { return std::clamp(game_config::mob_dandelion_missile_count, 0, missile_capacity); }

    static float RarityPowScale(ERarity rarity, float base)
    {
        return std::pow(base, static_cast<float>(GetLevel(rarity) - 1));
    }

    float MissileRadius() const
    {
        float radius_scale =
            Radius() / std::max(game_config::entity_collision_epsilon, game_config::mob_dandelion_radius);
        return game_config::mob_dandelion_missile_radius * radius_scale;
    }

    float MissileDamage() const
    {
        return game_config::mob_dandelion_missile_base_damage *
               RarityPowScale(GetRarity(), game_config::mob_damage_scale_base);
    }

    float MissileHealth() const
    {
        return game_config::mob_dandelion_missile_base_health * GetMobHealthScaleForRarity(GetRarity());
    }

    CDandelionMissile* FindMissile(int index)
    {
        if (!GameWorld() || index < 0 || index >= missile_capacity || !m_loaded_missile_refs[index].IsValid()) return nullptr;

        CEntity* entity = GameWorld()->ResolveEntity(m_loaded_missile_refs[index]);
        auto* missile = dynamic_cast<CDandelionMissile*>(entity);
        if (!missile || missile->IsMarkedForDes() || missile->GetOwner() != this || !missile->IsAttachedToOwner())
        {
            m_loaded_missile_refs[index] = {};
            return nullptr;
        }
        return missile;
    }

    bool HasLoadedMissile()
    {
        const int count = MissileCount();
        for (int i = 0; i < count; ++i)
        {
            if (FindMissile(i)) return true;
        }
        return false;
    }

    void SpawnInitialMissiles()
    {
        CGameWorld* world = GameWorld();
        if (!world) return;

        const int count = MissileCount();
        if (count <= 0) return;

        const float radius = MissileRadius();
        const float damage = MissileDamage();
        const float health = MissileHealth();
        const float lifetime = std::max(game_config::server_fixed_dt, game_config::mob_dandelion_missile_lifetime);
        for (int i = 0; i < count; ++i)
        {
            if (FindMissile(i)) continue;

            float attach_angle = 2.f * game_config::pi * static_cast<float>(i) / static_cast<float>(count);
            florrbt::Vector2f direction = { std::cos(FacingAngle() + attach_angle),
                                       std::sin(FacingAngle() + attach_angle) };
            florrbt::Vector2f pos = Pos() + direction * (Radius() * game_config::mob_dandelion_missile_attach_offset);
            auto missile = std::make_unique<CDandelionMissile>(world, pos, radius, attach_angle, damage, health,
                                                               lifetime, GetRarity(), this);
            missile->SetTeam(Team());
            missile->Mass() = game_config::GetMobProjectileMassForLevel(GetLevel(GetRarity()));
            missile->AttachToOwner();

            CEntity* inserted = world->InsertEntity(std::move(missile));
            if (!inserted) continue;
            m_loaded_missile_refs[i] = inserted->GetHandle();
        }
    }

    void UpdateMissiles(float dt)
    {
        if (!GameWorld() || IsMarkedForDes() || IsDead()) return;

        if (!m_spawned_initial_missiles)
        {
            SpawnInitialMissiles();
            m_spawned_initial_missiles = true;
        }

        if (!m_fire_active) return;
        m_fire_timer = std::max(0.f, m_fire_timer - dt);
        if (m_fire_timer > 0.f) return;

        if (FireNextMissile())
        {
            m_fire_timer = std::max(game_config::server_fixed_dt, game_config::mob_dandelion_missile_fire_interval);
            return;
        }
        m_fire_active = false;
        m_attacking = false;
    }

    bool FireNextMissile()
    {
        const int count = MissileCount();
        if (count <= 0 || !GameWorld()) return false;

        for (int attempt = 0; attempt < count; ++attempt)
        {
            int index = m_next_fire_index % count;
            m_next_fire_index = (m_next_fire_index + 1) % count;

            CDandelionMissile* missile = FindMissile(index);
            if (!missile) continue;

            florrbt::Vector2f direction = missile->Pos() - Pos();
            if (LengthSq(direction) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
            {
                float angle = FacingAngle() + missile->GetAttachAngle();
                direction = { std::cos(angle), std::sin(angle) };
            }

            float len = Length(direction);
            if (len <= game_config::entity_collision_epsilon) direction = { 1.f, 0.f };
            else direction /= len;

            missile->PrevPos() = missile->Pos();
            missile->SetTeam(Team());
            if (!missile->Fire(direction, game_config::mob_dandelion_missile_speed,
                               game_config::mob_dandelion_missile_lifetime))
            {
                m_loaded_missile_refs[index] = {};
                continue;
            }

            m_loaded_missile_refs[index] = {};
            return true;
        }

        return false;
    }

    std::array<SEntityHandle, missile_capacity> m_loaded_missile_refs;
    bool m_spawned_initial_missiles = false;
    bool m_attack_committed = false;
    bool m_fire_active = false;
    float m_fire_timer = 0.f;
    int m_next_fire_index = 0;
};

class CAntEggMob : public CBasicMob
{
  public:
    using CBasicMob::CBasicMob;

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override
    {
        writer.Field("initialized", m_initialized);
        writer.Field("auto_hatch_timer", m_auto_hatch_timer);
    }

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override
    {
        if (!CBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
        m_initialized = reader.Bool("initialized", m_initialized);
        const float auto_hatch_timer = reader.Float("auto_hatch_timer", m_auto_hatch_timer);
        m_auto_hatch_timer = auto_hatch_timer < 0.f ? -1.f : auto_hatch_timer;
        return true;
    }

    void OnTickBegin(float dt) override
    {
        CBasicMob::OnTickBegin(dt);
        InitializeByType();
    }

    void OnTickIntent(float dt) override
    { if (IsPlayerControlled()) CBasicMob::OnTickIntent(dt); }

    void OnTickActions(float dt) override
    {
        if (m_auto_hatch_timer >= 0.f)
        {
            m_auto_hatch_timer -= dt;
            if (m_auto_hatch_timer <= 0.f)
            {
                Hatch(AutoHatchType(), true);
                MarkForDestroy(EEntityRemovalReason::Transformed);
                return;
            }
        }

    }

    void OnTickMotion(float dt) override
    {
        CBasicMob::OnTickMotion(dt);
        m_vel *=
            std::pow(game_config::mob_stop_damping, std::max(0.f, dt) * game_config::mob_stop_damping_ticks_per_second);
    }

    void OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type) override
    {
        bool was_dead = IsMarkedForDes() || IsDead();
        CBasicMob::OnTakeDamage(dmg, attacker, dmg_type);
        if (was_dead || !IsMarkedForDes()) return;

        EMobType hatch_type = NaturalDeathHatchType();
        if (hatch_type == EMobType::None) return;
        if (!CheckChance(game_config::mob_ant_egg_death_hatch_chance)) return;
        Hatch(hatch_type, false);
    }

  private:
    void InitializeByType()
    {
        if (m_initialized) return;
        m_initialized = true;
        if (AutoHatchType() != EMobType::None)
            m_auto_hatch_timer = std::max(0.f, game_config::mob_queen_laid_egg_hatch_time);
    }

    EMobType AutoHatchType() const
    {
        switch (GetMobType())
        {
        case EMobType::QueenAntEgg:
            return EMobType::SoldierAnt;
        case EMobType::QueenFireAntEgg:
            return EMobType::SoldierFireAnt;
        default:
            return EMobType::None;
        }
    }

    EMobType NaturalDeathHatchType() const
    {
        switch (GetMobType())
        {
        case EMobType::AntEgg:
            return EMobType::BabyAnt;
        case EMobType::FireAntEgg:
            return EMobType::BabyFireAnt;
        case EMobType::TermiteEgg:
            return EMobType::BabyTermite;
        default:
            return EMobType::None;
        }
    }

    void Hatch(EMobType hatch_type, bool preserve_owner)
    {
        CGameWorld* world = GameWorld();
        if (!world || hatch_type == EMobType::None) return;

        CEntity* owner = nullptr;
        bool persist_after_owner_death = false;
        if (preserve_owner)
        {
            auto* summoned = dynamic_cast<CSummonedMeleeController*>(GetController());
            persist_after_owner_death = summoned && summoned->PersistsAfterOwnerDeath();
            owner = summoned ? summoned->GetOwner(world) : nullptr;
            if (owner && (owner->IsMarkedForDes() || owner->IsDead())) owner = nullptr;
        }

        auto spawned = CreateMob(hatch_type, world, Pos(), GetRarity());
        auto* mob = spawned ? dynamic_cast<CMobBase*>(spawned.get()) : nullptr;
        if (!mob) return;

        mob->SetTeam(Team());
        mob->FacingAngle() = FacingAngle();
        mob->HasFacing() = HasFacing();
        if (preserve_owner)
        {
            if (owner)
            {
                auto controller = std::make_unique<CSummonedMeleeController>(owner);
                controller->SetPersistAfterOwnerDeath(persist_after_owner_death);
                mob->SetController(std::move(controller));
            } else
            {
                mob->SetController(std::make_unique<CMeleeController>());
            }
        }
        world->InsertEntity(std::move(spawned));
    }

    bool m_initialized = false;
    float m_auto_hatch_timer = -1.f;
};

class CQueenAntMob : public CAttackableBasicMob
{
  public:
    using CAttackableBasicMob::CAttackableBasicMob;

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override
    {
        writer.Field("attack_timer", m_attack_timer);
        writer.Field("attack_windup_timer", m_attack_windup_timer);
        writer.Field("attack_recovery_timer", m_attack_recovery_timer);
        CaptureRuntimeHandle(writer, "attack_target", m_attack_target_ref);
    }

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override
    {
        if (!CAttackableBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
        m_attack_timer = FiniteNonNegative(reader.Float("attack_timer", m_attack_timer));
        m_attack_windup_timer = FiniteNonNegative(reader.Float("attack_windup_timer", m_attack_windup_timer));
        m_attack_recovery_timer = FiniteNonNegative(reader.Float("attack_recovery_timer", m_attack_recovery_timer));
        m_attack_target_ref = RestoreRuntimeHandle(reader, "attack_target", GameWorld());
        return true;
    }

    void OnTickActions(float dt) override
    {
        m_attack_timer = std::max(0.f, m_attack_timer - dt);
        m_attack_recovery_timer = std::max(0.f, m_attack_recovery_timer - dt);
        if (m_attack_windup_timer > 0.f)
        {
            m_attack_windup_timer -= dt;
            if (m_attack_windup_timer <= 0.f) SpawnQueuedAnt();
        }

        bool paused = m_attack_windup_timer > 0.f || m_attack_recovery_timer > 0.f;
        m_attacking = paused;
        if (paused)
        {
            m_vel = { 0.f, 0.f };
            return;
        }

        CAttackableBasicMob::OnTickActions(dt);
    }

    void OnTickIntent(float dt) override
    {
        CAttackableBasicMob::OnTickIntent(dt);
        if (m_attack_windup_timer > 0.f || m_attack_recovery_timer > 0.f) m_vel = {};
    }

    bool IsFacingLocked() const override { return m_attack_windup_timer > 0.f || m_attack_recovery_timer > 0.f; }

    bool TryAttack(CEntity* target) override
    {
        if (!target || !GameWorld()) return false;
        if (m_attack_timer > 0.f || m_attack_windup_timer > 0.f || m_attack_recovery_timer > 0.f) return false;
        if (CountOwnedSummonedSoldierAnts(GameWorld(), this) >= game_config::mob_queen_ant_max_summons) return false;

        florrbt::Vector2f delta = target->Pos() - Pos();
        if (LengthSq(delta) > game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        {
            FacingAngle() = std::atan2(delta.y, delta.x);
            HasFacing() = true;
        }

        m_attack_target_ref = target->GetHandle();
        m_attack_windup_timer = game_config::mob_queen_ant_attack_windup;
        m_attacking = true;
        return true;
    }

  private:
    void SpawnQueuedAnt()
    {
        CGameWorld* world = GameWorld();
        if (!world) return;
        if (CountOwnedSummonedSoldierAnts(world, this) >= game_config::mob_queen_ant_max_summons)
        {
            FinishAttack();
            return;
        }

        florrbt::Vector2f forward = { std::cos(FacingAngle()), std::sin(FacingAngle()) };
        if (LengthSq(forward) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
            forward = { 1.f, 0.f };

        ERarity spawn_rarity = PreviousRarity(GetRarity());
        florrbt::Vector2f spawn_pos = Pos() - forward * (Radius() * game_config::mob_hornet_rear_spawn_radius_multiplier);
        EMobType egg_type =
            GetMobType() == EMobType::FireQueenAnt ? EMobType::QueenFireAntEgg : EMobType::QueenAntEgg;
        auto spawned = CreateMob(egg_type, world, spawn_pos, spawn_rarity);
        auto* egg = spawned ? dynamic_cast<CMobBase*>(spawned.get()) : nullptr;
        if (egg)
        {
            egg->SetTeam(Team());
            egg->FacingAngle() = FacingAngle();
            egg->HasFacing() = true;
            auto controller = std::make_unique<CSummonedMeleeController>(this);
            controller->SetPersistAfterOwnerDeath(true);
            egg->SetController(std::move(controller));
            world->InsertEntity(std::move(spawned));
        }
        FinishAttack();
    }

    void FinishAttack()
    {
        m_attack_timer = game_config::mob_queen_ant_attack_interval;
        m_attack_recovery_timer = game_config::mob_queen_ant_attack_recovery;
        m_attack_target_ref = {};
    }

    float m_attack_timer = 0.f;
    float m_attack_windup_timer = 0.f;
    float m_attack_recovery_timer = 0.f;
    SEntityHandle m_attack_target_ref;
};

class CAntHoleMob : public CBasicMob
{
  public:
    CAntHoleMob(CGameWorld* pworld, florrbt::Vector2f pos, float r, EMobType mob_type, ERarity rarity,
                const SMobStats& stats)
        : CBasicMob(pworld, pos, r, mob_type, rarity, stats)
    {
        Mass() = std::numeric_limits<float>::max();
    }

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override
    {
        CJsonOwner queue = MakeJsonArray();
        for (const SQueuedSpawn& queued : m_spawn_queue)
        {
            CJsonOwner value = MakeJsonObject();
            CSnapshotWriter value_writer(value.get());
            value_writer.Field("type", static_cast<int>(queued.type));
            value_writer.Field("rarity", static_cast<int>(queued.rarity));
            AppendJson(queue.get(), value.release());
        }
        writer.Node("spawn_queue", queue.release());
        writer.UInt64("spawn_index", static_cast<std::uint64_t>(m_spawn_index));
        writer.Field("release_timer", m_release_timer);
        writer.UInt64("health_wave_index", static_cast<std::uint64_t>(m_health_wave_index));
        writer.Field("same_rarity_queen_queued", m_same_rarity_queen_queued);
        writer.Field("pending_death_cleanup", m_pending_death_cleanup);
        writer.Field("death_release_ticks", m_death_release_ticks);
    }

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override
    {
        if (!CBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
        m_spawn_queue.clear();
        const json_t* queue = reader.Node("spawn_queue");
        if (json_is_array(queue))
        {
            const size_t count = std::min(json_array_size(queue), max_runtime_snapshot_entries);
            m_spawn_queue.reserve(count);
            for (size_t i = 0; i < count; ++i)
            {
                CSnapshotReader value(json_array_get(queue, i));
                const int type = value.Int("type", -1);
                const ERarity rarity = static_cast<ERarity>(value.Int("rarity", -1));
                if (!IsKnownMobTypeId(type) || !IsKnownRarity(rarity))
                { error = "Invalid ant-hole queued spawn type or rarity"; return false; }
                m_spawn_queue.push_back({static_cast<EMobType>(type), rarity});
            }
        }
        m_spawn_index = static_cast<size_t>(
            std::min<std::uint64_t>(reader.UInt64("spawn_index"), static_cast<std::uint64_t>(m_spawn_queue.size())));
        m_release_timer = FiniteNonNegative(reader.Float("release_timer", m_release_timer));
        m_health_wave_index = static_cast<size_t>(
            std::min<std::uint64_t>(reader.UInt64("health_wave_index"), HealthWaves().size()));
        m_same_rarity_queen_queued = reader.Bool("same_rarity_queen_queued", m_same_rarity_queen_queued);
        m_pending_death_cleanup = reader.Bool("pending_death_cleanup", m_pending_death_cleanup);
        m_death_release_ticks = std::max(0, reader.Int("death_release_ticks", m_death_release_ticks));
        return true;
    }

    void OnTickIntent(float dt) override
    {
        if (IsPlayerControlled()) CBasicMob::OnTickIntent(dt);
        m_vel = {};
    }

    void OnTickActions(float dt) override
    {
        ReleaseQueuedSpawns(dt);
        if (m_pending_death_cleanup && m_spawn_index >= m_spawn_queue.size())
            MarkForDestroy(EEntityRemovalReason::Defeated);
    }

    void OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type) override
    {
        if (m_pending_death_cleanup) return;
        if (dmg_type == EDamageType::Normal) dmg = std::max(0.f, dmg - CombatArmor(m_base_stats.armor));
        if (dmg <= 0.f) return;
        if (TrySharePsionicDamage(this, dmg, attacker, dmg_type)) return;

        float before = Health();
        ApplyDamageDirect(dmg, attacker);
        float dealt = std::max(0.f, before - Health());
        if (dealt <= 0.f) return;

        if (IsMarkedForDes())
        {
            CancelDestroy();
            Health() = 0.f;
            m_pending_death_cleanup = true;
            AllowSkipTick() = false;
            QueueAllRemainingHealthWaves();
            if (SupportsMobSkillAtLeast(GetRarity(), ERarity::Super))
            {
                LOG_INFO("loot", "AntHole pending death id=" + std::to_string(Id()) +
                                     " rarity=" + std::string(GetRarityName(GetRarity())) +
                                     " recorded_damage=" + std::to_string(RecordedDamageTotal()) +
                                     " queued_spawns_left=" + std::to_string(m_spawn_queue.size() - m_spawn_index));
            }
        } else
        {
            QueueHealthTriggeredSpawns();
        }
    }

    bool CanPhysicallyCollideWith(const CEntity*) const override { return true; }

    bool IsDead() const override { return m_pending_death_cleanup || CBasicMob::IsDead(); }
    bool CanCollide() const override { return !m_pending_death_cleanup && CBasicMob::CanCollide(); }
    bool IsVisible() const override { return !m_pending_death_cleanup && CBasicMob::IsVisible(); }

  private:
    struct SQueuedSpawn
    {
        EMobType type = EMobType::None;
        ERarity rarity = ERarity::Common;
    };

    struct SHealthWave
    {
        float health_fraction = 1.f;
        int baby_ants = 0;
        int worker_ants = 0;
        int soldier_ants = 0;
        bool queen = false;
    };

    void QueueHealthTriggeredSpawns()
    {
        const float max_health = std::max(1.f, m_base_stats.max_health);
        const float health_fraction = std::clamp(Health() / max_health, 0.f, 1.f);
        const auto health_waves = HealthWaves();

        while (m_health_wave_index < health_waves.size() &&
               health_fraction <= health_waves[m_health_wave_index].health_fraction)
        {
            QueueHealthWave(health_waves[m_health_wave_index]);
            ++m_health_wave_index;
        }
    }

    void QueueAllRemainingHealthWaves()
    {
        const auto health_waves = HealthWaves();
        while (m_health_wave_index < health_waves.size())
        {
            QueueHealthWave(health_waves[m_health_wave_index]);
            ++m_health_wave_index;
        }
    }

    static std::array<SHealthWave, 4> HealthWaves()
    {
        return { {
            { game_config::mob_ant_hole_wave1_health_fraction, game_config::mob_ant_hole_wave1_baby_ants,
              game_config::mob_ant_hole_wave1_worker_ants, game_config::mob_ant_hole_wave1_soldier_ants, false },
            { game_config::mob_ant_hole_wave2_health_fraction, game_config::mob_ant_hole_wave2_baby_ants,
              game_config::mob_ant_hole_wave2_worker_ants, game_config::mob_ant_hole_wave2_soldier_ants, false },
            { game_config::mob_ant_hole_wave3_health_fraction, game_config::mob_ant_hole_wave3_baby_ants,
              game_config::mob_ant_hole_wave3_worker_ants, game_config::mob_ant_hole_wave3_soldier_ants, false },
            { game_config::mob_ant_hole_wave4_health_fraction, game_config::mob_ant_hole_wave4_baby_ants,
              game_config::mob_ant_hole_wave4_worker_ants, game_config::mob_ant_hole_wave4_soldier_ants,
              game_config::mob_ant_hole_wave4_spawn_queen },
        } };
    }

    float RecordedDamageTotal() const
    {
        float total = 0.f;
        for (const CDamageData& damage_data : GetDamageData())
        {
            if (damage_data.m_total_dmg > 0.f) total += damage_data.m_total_dmg;
        }
        return total;
    }

    void QueueHealthWave(const SHealthWave& wave)
    {
        QueueSpawn(EMobType::BabyAnt, wave.baby_ants);
        QueueSpawn(EMobType::WorkerAnt, wave.worker_ants);
        QueueSpawn(EMobType::SoldierAnt, wave.soldier_ants);

        if (wave.queen && !m_same_rarity_queen_queued)
        {
            m_same_rarity_queen_queued = true;
            QueueSpawn(EMobType::QueenAnt, 1, GetRarity());
        }
    }

    ERarity PickAntRarity() const
    {
        const int level = GetLevel(GetRarity());
        const bool allow_same = level <= GetLevel(ERarity::Ultra);
        const float same_weight =
            allow_same ? std::max(game_config::mob_ant_hole_rarity_same_min_weight,
                                  game_config::mob_ant_hole_rarity_same_base_weight -
                                      game_config::mob_ant_hole_rarity_same_level_decay * static_cast<float>(level - 1))
                       : 0.f;
        const float low_one_weight =
            std::max(game_config::mob_ant_hole_rarity_low_one_min_weight,
                     game_config::mob_ant_hole_rarity_low_one_base_weight -
                         game_config::mob_ant_hole_rarity_low_one_level_decay * static_cast<float>(level - 1));
        const float low_two_weight = game_config::mob_ant_hole_rarity_low_two_weight;
        const float total_weight = low_two_weight + low_one_weight + same_weight;

        float roll = GetLimitedRng(0.f, total_weight);
        if (roll <= low_two_weight) return RarityFromNaturalMobLevel(level - 2);
        roll -= low_two_weight;
        if (roll <= low_one_weight) return RarityFromNaturalMobLevel(level - 1);
        return RarityFromNaturalMobLevel(level);
    }

    void QueueSpawn(EMobType type, int count)
    {
        count = std::max(0, count);
        for (int i = 0; i < count; ++i)
            QueueSpawn(type, 1, PickAntRarity());
    }

    void QueueSpawn(EMobType type, int count, ERarity rarity)
    {
        count = std::max(0, count);
        for (int i = 0; i < count; ++i)
            m_spawn_queue.push_back({ type, rarity });
    }

    void ReleaseQueuedSpawns(float dt)
    {
        if (!GameWorld() || m_spawn_index >= m_spawn_queue.size()) return;

        if (m_pending_death_cleanup)
        {
            int ticks_left = std::max(1, game_config::mob_ant_hole_death_release_ticks - m_death_release_ticks);
            size_t remaining = m_spawn_queue.size() - m_spawn_index;
            size_t release_limit = std::max<size_t>(1, (remaining + static_cast<size_t>(ticks_left) - 1) /
                                                           static_cast<size_t>(ticks_left));
            for (size_t released = 0; released < release_limit && m_spawn_index < m_spawn_queue.size(); ++released)
            {
                ReleaseSpawn(m_spawn_queue[m_spawn_index]);
                ++m_spawn_index;
            }
            ++m_death_release_ticks;
            return;
        }

        m_release_timer += dt;
        float interval = std::max(game_config::server_fixed_dt, game_config::mob_ant_hole_release_interval);
        int release_limit = std::max(1, game_config::mob_ant_hole_release_per_tick);
        int released = 0;
        while (m_release_timer >= interval && m_spawn_index < m_spawn_queue.size() && released < release_limit)
        {
            const SQueuedSpawn& queued = m_spawn_queue[m_spawn_index];
            m_release_timer -= interval;
            ReleaseSpawn(queued);
            ++m_spawn_index;
            ++released;
        }
    }

    void ReleaseSpawn(const SQueuedSpawn& queued)
    {
        if (queued.type == EMobType::None || !GameWorld()) return;

        float angle = GetLimitedRng(-game_config::pi, game_config::pi);
        florrbt::Vector2f dir = { std::cos(angle), std::sin(angle) };
        florrbt::Vector2f spawn_pos = Pos() + dir * (Radius() + game_config::mob_ant_hole_spawn_offset);
        auto mob = CreateMob(queued.type, GameWorld(), spawn_pos, queued.rarity);
        if (!mob) return;

        mob->SetTeam(Team());
        if (auto* spawned = dynamic_cast<CMobBase*>(mob.get()))
            spawned->m_vel =
                dir * std::max(game_config::mob_ant_hole_spawn_velocity_min,
                               spawned->Radius() * game_config::mob_ant_hole_spawn_velocity_radius_multiplier);
        GameWorld()->InsertEntity(std::move(mob));
    }

    std::vector<SQueuedSpawn> m_spawn_queue;
    size_t m_spawn_index = 0;
    float m_release_timer = 0.f;
    size_t m_health_wave_index = 0;
    bool m_same_rarity_queen_queued = false;
    bool m_pending_death_cleanup = false;
    int m_death_release_ticks = 0;
};

class CRockMob : public CAttackableBasicMob
{
  public:
    using CAttackableBasicMob::CAttackableBasicMob;

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override
    {
        writer.Field("attack_cooldown_timer", m_attack_cooldown_timer);
        writer.Field("attack_flash_timer", m_attack_flash_timer);
    }

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override
    {
        if (!CAttackableBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
        m_attack_cooldown_timer = FiniteNonNegative(reader.Float("attack_cooldown_timer", m_attack_cooldown_timer));
        m_attack_flash_timer = FiniteNonNegative(reader.Float("attack_flash_timer", m_attack_flash_timer));
        return true;
    }

    void OnTickActions(float dt) override
    {
        CAttackableBasicMob::OnTickActions(dt);
        m_attack_cooldown_timer = std::max(0.f, m_attack_cooldown_timer - dt);
        m_attack_flash_timer = std::max(0.f, m_attack_flash_timer - dt);
        m_attacking = m_attack_flash_timer > 0.f;
        m_defending = false;
    }

    void OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type) override
    {
        float old_health = Health();
        CAttackableBasicMob::OnTakeDamage(dmg, attacker, dmg_type);
        if (old_health > Health() && old_health > 0.f) TryAttack(attacker);
    }

    bool CanPhysicallyCollideWith(const CEntity* other) const override { return !IsHigherRarityThan(other); }

    bool TryAttack(CEntity*) override
    {
        if (!GameWorld()) return false;
        SRockAttackProfile profile;
        if (!GetAttackProfile(GetRarity(), profile)) return false;
        if (m_attack_cooldown_timer > 0.f) return false;

        SRockRarityCounts counts = CountExistingRocks(GameWorld());
        int spawn_count = RandomSpawnCount(profile);
        bool spawned = false;
        for (int i = 0; i < spawn_count; ++i)
        {
            ERarity rarity = DowngradeToAllowedRarity(PickSpawnRarity(profile), counts);
            if (TrySpawnRock(rarity))
            {
                IncrementRockCount(counts, rarity);
                spawned = true;
            }
        }

        if (!spawned) return false;
        m_attack_cooldown_timer = profile.cooldown;
        m_attack_flash_timer = std::max(game_config::server_fixed_dt, game_config::mob_rock_attack_flash_duration);
        m_attacking = true;
        return true;
    }

  private:
    struct SRockSpawnWeight
    {
        ERarity rarity = ERarity::Mythic;
        float weight = 0.f;
    };

    struct SRockAttackProfile
    {
        float cooldown = 1.f;
        int min_spawns = 1;
        int max_spawns = 1;
        std::array<SRockSpawnWeight, 4> weights{};
        int weight_count = 0;
    };

    struct SRockRarityCounts
    {
        int ultra = 0;
        int super = 0;
        int eternal = 0;
    };

    static bool GetAttackProfile(ERarity rarity, SRockAttackProfile& out)
    {
        switch (SkillProfileRarity(rarity))
        {
        case ERarity::Super:
            out.cooldown = game_config::mob_rock_attack_super_cooldown;
            out.min_spawns = game_config::mob_rock_attack_super_min_spawns;
            out.max_spawns = game_config::mob_rock_attack_super_max_spawns;
            out.weights = { SRockSpawnWeight{ ERarity::Mythic, game_config::mob_rock_attack_super_mythic_weight },
                            SRockSpawnWeight{ ERarity::Ultra, game_config::mob_rock_attack_super_ultra_weight },
                            SRockSpawnWeight{}, SRockSpawnWeight{} };
            out.weight_count = 2;
            return true;
        case ERarity::Eternal:
        case ERarity::Unique:
            out.cooldown = game_config::mob_rock_attack_eternal_cooldown;
            out.min_spawns = game_config::mob_rock_attack_eternal_min_spawns;
            out.max_spawns = game_config::mob_rock_attack_eternal_max_spawns;
            out.weights = { SRockSpawnWeight{ ERarity::Mythic, game_config::mob_rock_attack_eternal_mythic_weight },
                            SRockSpawnWeight{ ERarity::Ultra, game_config::mob_rock_attack_eternal_ultra_weight },
                            SRockSpawnWeight{ ERarity::Super, game_config::mob_rock_attack_eternal_super_weight },
                            SRockSpawnWeight{} };
            out.weight_count = 3;
            return true;
        case ERarity::Primordial:
            out.cooldown = game_config::mob_rock_attack_primordial_cooldown;
            out.min_spawns = game_config::mob_rock_attack_primordial_min_spawns;
            out.max_spawns = game_config::mob_rock_attack_primordial_max_spawns;
            out.weights = { SRockSpawnWeight{ ERarity::Mythic, game_config::mob_rock_attack_primordial_mythic_weight },
                            SRockSpawnWeight{ ERarity::Ultra, game_config::mob_rock_attack_primordial_ultra_weight },
                            SRockSpawnWeight{ ERarity::Super, game_config::mob_rock_attack_primordial_super_weight },
                            SRockSpawnWeight{ ERarity::Eternal,
                                              game_config::mob_rock_attack_primordial_eternal_weight } };
            out.weight_count = 4;
            return true;
        default:
            return false;
        }
    }

    static int RandomSpawnCount(const SRockAttackProfile& profile)
    {
        int min_spawns = std::min(profile.min_spawns, profile.max_spawns);
        int max_spawns = std::max(profile.min_spawns, profile.max_spawns);
        int range = max_spawns - min_spawns + 1;
        return min_spawns + std::clamp(static_cast<int>(GetLimitedRng(0.f, static_cast<float>(range))), 0, range - 1);
    }

    static ERarity PickSpawnRarity(const SRockAttackProfile& profile)
    {
        float total_weight = 0.f;
        for (int i = 0; i < profile.weight_count; ++i)
            total_weight += std::max(0.f, profile.weights[i].weight);
        if (total_weight <= 0.f) return ERarity::Mythic;

        float roll = GetLimitedRng(0.f, total_weight);
        for (int i = 0; i < profile.weight_count; ++i)
        {
            roll -= std::max(0.f, profile.weights[i].weight);
            if (roll <= 0.f) return profile.weights[i].rarity;
        }
        return profile.weights[std::max(0, profile.weight_count - 1)].rarity;
    }

    static SRockRarityCounts CountExistingRocks(CGameWorld* world)
    {
        SRockRarityCounts counts;
        if (!world) return counts;

        world->ForEachEntity([&](CEntity* entity) {
            const auto* mob = dynamic_cast<const CMobBase*>(entity);
            if (!mob || mob->IsMarkedForDes() || mob->IsDead()) return;
            if (mob->GetMobType() != EMobType::Rock) return;

            switch (mob->GetRarity())
            {
            case ERarity::Ultra:
                ++counts.ultra;
                break;
            case ERarity::Super:
                ++counts.super;
                break;
            case ERarity::Eternal:
                ++counts.eternal;
                break;
            default:
                break;
            }
        });
        return counts;
    }

    static bool CanAddRockRarity(ERarity rarity, const SRockRarityCounts& counts)
    {
        switch (rarity)
        {
        case ERarity::Ultra:
            return counts.ultra < game_config::mob_rock_ultra_cap;
        case ERarity::Super:
            return counts.super < game_config::mob_rock_super_cap;
        case ERarity::Eternal:
            return counts.eternal < game_config::mob_rock_eternal_cap;
        default:
            return true;
        }
    }

    static ERarity DowngradeOneRockRarity(ERarity rarity)
    {
        switch (rarity)
        {
        case ERarity::Primordial:
        case ERarity::Unique:
            return ERarity::Eternal;
        case ERarity::Eternal:
            return ERarity::Super;
        case ERarity::Super:
            return ERarity::Ultra;
        case ERarity::Exotic:
            return ERarity::Common;
        case ERarity::Ultra:
            return ERarity::Mythic;
        default:
            return ERarity::Mythic;
        }
    }

    static ERarity DowngradeToAllowedRarity(ERarity rarity, const SRockRarityCounts& counts)
    {
        while (!CanAddRockRarity(rarity, counts))
            rarity = DowngradeOneRockRarity(rarity);
        return rarity;
    }

    static void IncrementRockCount(SRockRarityCounts& counts, ERarity rarity)
    {
        switch (rarity)
        {
        case ERarity::Ultra:
            ++counts.ultra;
            break;
        case ERarity::Super:
            ++counts.super;
            break;
        case ERarity::Eternal:
            ++counts.eternal;
            break;
        default:
            break;
        }
    }

    bool TrySpawnRock(ERarity rarity)
    {
        CGameWorld* world = GameWorld();
        if (!world) return false;

        for (int attempt = 0; attempt < std::max(1, game_config::mob_rock_spawn_position_attempts); ++attempt)
        {
            float angle = GetLimitedRng(-game_config::pi, game_config::pi);
            float distance = GetLimitedRng(0.f, std::max(game_config::entity_collision_epsilon,
                                                         Radius() * game_config::mob_rock_spawn_radius_multiplier));
            florrbt::Vector2f pos = Pos() + florrbt::Vector2f(std::cos(angle), std::sin(angle)) * distance;

            auto rock = CreateMob(EMobType::Rock, world, pos, rarity);
            if (!rock) continue;
            rock->SetTeam(Team());
            if (world->CircleBlockedByWall(pos, rock->WallCollisionRadius())) continue;

            return world->InsertEntity(std::move(rock)) != nullptr;
        }
        return false;
    }

    bool IsHigherRarityThan(const CEntity* other) const
    {
        int other_rank = CollisionRarityRank(other);
        return other_rank > 0 && GetRarityValueRank(GetRarity()) > other_rank;
    }

    static int CollisionRarityRank(const CEntity* entity)
    {
        if (const auto* mob = dynamic_cast<const CMobBase*>(entity)) return GetRarityValueRank(mob->GetRarity());
        if (const auto* petal = dynamic_cast<const CPetal*>(entity)) return GetRarityValueRank(petal->m_rarity);
        if (const auto* missile = dynamic_cast<const CDandelionMissile*>(entity))
            return GetRarityValueRank(missile->GetRarity());
        return 0;
    }

    float m_attack_cooldown_timer = 0.f;
    float m_attack_flash_timer = 0.f;
};

class CBubbleMob : public CAttackableBasicMob
{
  public:
    using CAttackableBasicMob::CAttackableBasicMob;

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override
    {
        writer.Field("attack_cooldown_timer", m_attack_cooldown_timer);
        writer.Field("attack_flash_timer", m_attack_flash_timer);
    }

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override
    {
        if (!CAttackableBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
        m_attack_cooldown_timer = FiniteNonNegative(reader.Float("attack_cooldown_timer", m_attack_cooldown_timer));
        m_attack_flash_timer = FiniteNonNegative(reader.Float("attack_flash_timer", m_attack_flash_timer));
        return true;
    }

    void OnTickActions(float dt) override
    {
        CAttackableBasicMob::OnTickActions(dt);
        m_attack_cooldown_timer = std::max(0.f, m_attack_cooldown_timer - dt);
        m_attack_flash_timer = std::max(0.f, m_attack_flash_timer - dt);
        m_attacking = m_attack_flash_timer > 0.f;
        m_defending = false;
    }

    // Super 及以上受伤时尝试分裂较低档位的 Bubble。
    void OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type) override
    {
        float old_health = Health();
        CAttackableBasicMob::OnTakeDamage(dmg, attacker, dmg_type);
        if (old_health > Health() && old_health > 0.f && SupportsMobSkillAtLeast(GetRarity(), ERarity::Super))
            TryAttack(attacker);
    }

    bool TryAttack(CEntity*) override
    {
        if (m_attack_cooldown_timer > 0.f) return false;
        if (!SupportsMobSkillAtLeast(GetRarity(), ERarity::Super)) return false;
        if (!TrySpawnBubble()) return false;
        m_attack_cooldown_timer = game_config::mob_bubble_attack_cooldown;
        m_attack_flash_timer = std::max(game_config::server_fixed_dt, game_config::mob_bubble_attack_flash_duration);
        m_attacking = true;
        return true;
    }

  private:
    bool TrySpawnBubble()
    {
        CGameWorld* world = GameWorld();
        if (!world) return false;

        // 召唤降低两档并至少为 Common；Primordial 特例召唤 Super，Unique 与 Eternal 视作同档。
        ERarity child_rarity;
        if (SkillProfileRarity(GetRarity()) == ERarity::Primordial)
            child_rarity = ERarity::Super;
        else
            child_rarity = static_cast<ERarity>(
                std::max(static_cast<int>(ERarity::Common), static_cast<int>(GetRarity()) - 2));

        for (int attempt = 0; attempt < std::max(1, game_config::mob_bubble_spawn_position_attempts); ++attempt)
        {
            float angle = GetLimitedRng(-game_config::pi, game_config::pi);
            float distance =
                GetLimitedRng(game_config::entity_collision_epsilon,
                              std::max(game_config::entity_collision_epsilon,
                                       Radius() * game_config::mob_bubble_spawn_radius_multiplier));
            florrbt::Vector2f pos = Pos() + florrbt::Vector2f(std::cos(angle), std::sin(angle)) * distance;

            auto bubble = CreateMob(EMobType::Bubble, world, pos, child_rarity);
            if (!bubble) continue;
            bubble->SetTeam(Team());
            if (world->CircleBlockedByWall(pos, bubble->WallCollisionRadius())) continue;
            return world->InsertEntity(std::move(bubble)) != nullptr;
        }
        return false;
    }

    float m_attack_cooldown_timer = 0.f;
    float m_attack_flash_timer = 0.f;
};

class CDummyMob : public CBasicMob
{
  public:
    CDummyMob(CGameWorld* pworld, florrbt::Vector2f pos, float r, EMobType mob_type, ERarity rarity,
              const SMobStats& stats)
        : CBasicMob(pworld, pos, r, mob_type, rarity, stats), m_anchor_pos(pos)
    {
        // 训练木桩不参与远距离闲置回收。
        TickMode() = EEntityTickMode::Always;
        Mass() = std::numeric_limits<float>::max();
        Health() = DummyMaxHealth();
    }

    std::uint32_t RuntimeSnapshotVersion() const override { return 2; }

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override
    {
        writer.Field("anchor_pos", m_anchor_pos);
        CJsonOwner reports = MakeJsonArray();
        for (const SDummyDamageReport& report : m_reports)
        {
            CJsonOwner value = MakeJsonObject();
            CSnapshotWriter value_writer(value.get());
            value_writer.Field("player_id", report.session.id);
            value_writer.UInt64("session_generation", report.session.generation);
            value_writer.Field("account", report.session.account);
            value_writer.Field("total_damage", report.total_damage);
            value_writer.Field("elapsed_time", report.elapsed_time);
            value_writer.Field("idle_time", report.idle_time);
            value_writer.Field("report_timer", report.report_timer);
            value_writer.Field("pending", report.pending);
            AppendJson(reports.get(), value.release());
        }
        writer.Node("reports", reports.release());
    }

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override
    {
        if (!CBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
        m_anchor_pos = reader.Vector2("anchor_pos", m_anchor_pos);
        m_reports.clear();
        const json_t* reports = reader.Node("reports");
        if (!json_is_array(reports)) return true;

        const size_t count = std::min(json_array_size(reports), max_runtime_snapshot_entries);
        m_reports.reserve(count);
        for (size_t i = 0; i < count; ++i)
        {
            CSnapshotReader value(json_array_get(reports, i));
            SDummyDamageReport report;
            // 旧统计缺少会话身份，不能推测其归属。
            if (!value.Has("session_generation")) continue;
            report.session = {value.UInt32("player_id"), value.UInt64("session_generation"), value.String("account")};
            report.total_damage = value.Float("total_damage");
            report.elapsed_time = value.Float("elapsed_time");
            report.idle_time = value.Float("idle_time");
            report.report_timer = value.Float("report_timer");
            report.pending = value.Bool("pending");
            if (!report.session.id || !report.session.generation || report.session.generation == UINT64_MAX ||
                report.session.account.empty() || !std::isfinite(report.total_damage) || report.total_damage < 0.f ||
                !std::isfinite(report.elapsed_time) || report.elapsed_time < 0.f ||
                !std::isfinite(report.idle_time) || report.idle_time < 0.f ||
                !std::isfinite(report.report_timer) || report.report_timer < 0.f)
            { error = "木桩统计身份或数值无效"; return false; }
            m_reports.push_back(std::move(report));
        }
        return true;
    }

    void OnTickIntent(float dt) override
    { if (IsPlayerControlled()) CBasicMob::OnTickIntent(dt); }

    void OnTickMotion(float) override
    {
        Pos() = m_anchor_pos;
        PrevPos() = m_anchor_pos;
        m_vel = { 0.f, 0.f };
        Health() = DummyMaxHealth();
    }

    void OnTickEffects(float dt) override
    {
        CBasicMob::OnTickEffects(dt);
        TickDamageReports(dt);
    }

    void OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type) override
    {
        if (dmg_type == EDamageType::Normal) dmg = std::max(0.f, dmg - CombatArmor(m_base_stats.armor));
        if (dmg <= 0.f) return;
        if (TrySharePsionicDamage(this, dmg, attacker, dmg_type)) return;

        if (GameWorld()) GameWorld()->RecordCombatDamage(*this, dmg, dmg_type, attacker);

        CGameContext* context = GameContext();
        CPlayer* player = context ? context->FindPlayerFromEntity(attacker) : nullptr;
        if (player && player->IsAuthenticated())
        {
            SDummyDamageReport& report = GetReport(player->SessionRef(), attacker);
            if (report.idle_time > game_config::mob_dummy_damage_session_timeout)
            {
                report.total_damage = 0.f;
                report.elapsed_time = 0.f;
                report.report_timer = DummyInitialReportDelay(attacker);
            }
            report.total_damage += dmg;
            report.idle_time = 0.f;
            report.pending = true;
        }

        if (m_p_controller) m_p_controller->OnDamaged(this, attacker);
        CancelDestroy();
        Health() = DummyMaxHealth();
    }

    bool CanPhysicallyCollideWith(const CEntity*) const override { return true; }
    bool IsCollisionPositionLocked() const override { return true; }

  private:
    struct SDummyDamageReport
    {
        SPlayerSessionRef session;
        float total_damage = 0.f;
        float elapsed_time = 0.f;
        float idle_time = 0.f;
        float report_timer = 0.f;
        bool pending = false;
    };

    float DummyMaxHealth() const
    {
        const SMobStats* stats = GetFinalStats();
        return stats ? std::max(1.f, stats->max_health) : game_config::mob_dummy_max_health;
    }

    SDummyDamageReport& GetReport(const SPlayerSessionRef& session, const CEntity* attacker)
    {
        auto it = std::find_if(m_reports.begin(), m_reports.end(),
                               [&session](const SDummyDamageReport& report) { return report.session == session; });
        if (it != m_reports.end()) return *it;

        SDummyDamageReport report;
        report.session = session;
        report.report_timer = DummyInitialReportDelay(attacker);
        m_reports.push_back(report);
        return m_reports.back();
    }

    void TickDamageReports(float dt)
    {
        for (SDummyDamageReport& report : m_reports)
        {
            report.elapsed_time += dt;
            report.idle_time += dt;
            if (report.report_timer > 0.f) report.report_timer = std::max(0.f, report.report_timer - dt);
            if (!report.pending || report.report_timer > 0.f) continue;

            const float elapsed = std::max(game_config::server_fixed_dt, report.elapsed_time);
            SendDummyDamageReport(GameContext(), report.session, report.total_damage, report.total_damage / elapsed);
            report.pending = false;
            report.report_timer = game_config::mob_dummy_damage_report_interval;
        }

        m_reports.erase(std::remove_if(m_reports.begin(), m_reports.end(),
                                       [](const SDummyDamageReport& report) {
                                           return report.idle_time > game_config::mob_dummy_damage_session_timeout &&
                                                  !report.pending;
                                       }),
                        m_reports.end());
    }

    florrbt::Vector2f m_anchor_pos;
    std::vector<SDummyDamageReport> m_reports;
};

class CLeafPieceMob : public CBasicMob
{
  public:
    using CBasicMob::CBasicMob;

    void OnTickEffects(float dt) override
    {
        CBasicMob::OnTickEffects(dt);
        if (IsMarkedForDes() || Health() <= 0.f) return;

        const SMobStats* stats = GetFinalStats();
        if (!stats || stats->max_health <= 0.f) return;

        float regen = LeafPieceRegenPerSecond(GetRarity()) * GetMedicMultiplier(this);
        if (regen <= 0.f) return;

        Health() = std::min(stats->max_health, Health() + regen * dt);
    }
};

class CLeafcutterSoldierMob : public CBasicMob
{
  public:
    using CBasicMob::CBasicMob;

    void OnTickConstraints(float dt) override
    {
        CBasicMob::OnTickConstraints(dt);
        auto* pickup = GetPickupController();
        if (pickup) pickup->SyncCarriedTransform(this);
    }
};
}

bool RegisterMobs(std::string& error)
{
    CMobRegistry& registry = mob_registry_detail::MutableRegistry();
    if (registry.IsFrozen())
    {
        error.clear();
        return true;
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_beetle_team;
        proto.m_base_stats.max_health = game_config::mob_beetle_max_health;
        proto.m_base_stats.armor = game_config::mob_beetle_armor;
        proto.m_base_stats.damage = game_config::mob_beetle_damage;
        proto.m_base_stats.radius = game_config::mob_beetle_radius;
        proto.m_base_stats.mass = game_config::mob_beetle_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_base_stats.turn_speed = game_config::mob_beetle_turn_speed;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            SMobStats stats = ScaleMobStats(base_stats, rarity);
            SMobStats soldier_stats;
            soldier_stats.mass = game_config::mob_soldier_ant_mass;
            stats.mass = ScaleMobStats(soldier_stats, rarity).mass * 10.f;
            return stats;
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CMeleeController>(); };
        RegisterMobPrototype<EMobType::Beetle, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_bandage_beetle_team;
        proto.m_base_stats.max_health = game_config::mob_bandage_beetle_max_health;
        proto.m_base_stats.armor = game_config::mob_bandage_beetle_armor;
        proto.m_base_stats.damage = game_config::mob_bandage_beetle_damage;
        proto.m_base_stats.radius = game_config::mob_bandage_beetle_radius;
        proto.m_base_stats.mass = game_config::mob_bandage_beetle_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_base_stats.turn_speed = game_config::mob_beetle_turn_speed;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CMeleeController>(); };
        RegisterMobPrototype<EMobType::BandageBeetle, CBandageBeetleMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_bee_team;
        proto.m_base_stats.max_health = game_config::mob_bee_max_health;
        proto.m_base_stats.armor = game_config::mob_bee_armor;
        proto.m_base_stats.damage = game_config::mob_bee_damage;
        proto.m_base_stats.radius = game_config::mob_bee_radius;
        proto.m_base_stats.mass = game_config::mob_bee_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::mob_bee_max_velocity;
        proto.m_base_stats.acceleration = game_config::mob_bee_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CNeutralMeleeController>(); };
        RegisterMobPrototype<EMobType::Bee, CBeeMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_firefly_team;
        proto.m_base_stats.max_health = game_config::mob_firefly_max_health;
        proto.m_base_stats.armor = game_config::mob_firefly_armor;
        proto.m_base_stats.damage = game_config::mob_firefly_damage;
        proto.m_base_stats.radius = game_config::mob_firefly_radius;
        proto.m_base_stats.mass = game_config::mob_firefly_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::mob_bee_max_velocity;
        proto.m_base_stats.acceleration = game_config::mob_bee_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CFireflyController>(); };
        RegisterMobPrototype<EMobType::Firefly, CFireflyMob>(std::move(proto));
    }

    {
        // 魔法变体沿用普通萤火虫的属性与召唤限制，仅替换召唤类型。
        CMobPrototype proto;
        proto.m_team = game_config::mob_firefly_team;
        proto.m_base_stats.max_health = game_config::mob_firefly_max_health;
        proto.m_base_stats.armor = game_config::mob_firefly_armor;
        proto.m_base_stats.damage = game_config::mob_firefly_damage;
        proto.m_base_stats.radius = game_config::mob_firefly_radius;
        proto.m_base_stats.mass = game_config::mob_firefly_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::mob_bee_max_velocity;
        proto.m_base_stats.acceleration = game_config::mob_bee_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) {
            return std::make_unique<CFireflyController>(EMobType::MagicFirefly);
        };
        RegisterMobPrototype<EMobType::MagicFirefly, CFireflyMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_firefly_team;
        proto.m_base_stats.max_health = game_config::mob_firefly_larva_max_health;
        proto.m_base_stats.armor = game_config::mob_firefly_larva_armor;
        proto.m_base_stats.damage = game_config::mob_firefly_larva_damage;
        proto.m_base_stats.radius = game_config::mob_firefly_larva_radius;
        proto.m_base_stats.mass = game_config::mob_firefly_larva_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::mob_firefly_larva_max_velocity;
        proto.m_base_stats.acceleration = game_config::mob_firefly_larva_acceleration;
        proto.m_base_stats.turn_speed = game_config::mob_firefly_larva_turn_speed;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CFireflyLarvaController>(); };
        proto.m_segment_count_factory = [](ERarity rarity) {
            const float rank = GetRaritySortRank(rarity);
            if (rank <= GetRaritySortRank(ERarity::Epic)) return 3; // 含头部共四节。
            if (rank < GetRaritySortRank(ERarity::Super)) return 4; // 含头部共五节。
            return 5; // 含头部共六节。
        };
          proto.m_segment_type_factory = [](int) { return ToMobType(EModMobType::FireflyLarvaBody); };
          proto.m_segment_visual_variant_factory = [](int index, int body_count) -> std::uint8_t {
              if (index <= 0) return static_cast<std::uint8_t>(EFireflyLarvaVisualVariant::Head);
              if (index >= body_count) return static_cast<std::uint8_t>(EFireflyLarvaVisualVariant::Tail);
              // 体节变体保留实际顺序，客户端据此选择交替贴图并从尾到头绘制。
              return static_cast<std::uint8_t>(std::clamp(
                  index, static_cast<int>(EFireflyLarvaVisualVariant::Thorax),
                  static_cast<int>(EFireflyLarvaVisualVariant::Tail) - 1));
          };
        proto.m_constrain_segment_chain = true;
        proto.m_share_segment_health = true;
        proto.m_segment_center_distance_radius_scale =
            game_config::mob_firefly_larva_segment_distance_radius_scale;
        proto.m_segment_max_turn_radians = game_config::mob_firefly_larva_max_turn_radians;
        proto.m_allow_skip_tick = false;
        RegisterMobPrototype<EMobType::FireflyLarva, CFireflyLarvaHeadMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_firefly_team;
        proto.m_base_stats.max_health = game_config::mob_firefly_larva_max_health;
        proto.m_base_stats.armor = game_config::mob_firefly_larva_armor;
        proto.m_base_stats.damage = game_config::mob_firefly_larva_damage;
        proto.m_base_stats.radius = game_config::mob_firefly_larva_radius;
        proto.m_base_stats.mass = game_config::mob_firefly_larva_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::mob_firefly_larva_max_velocity;
        proto.m_base_stats.acceleration = game_config::mob_firefly_larva_acceleration;
        proto.m_base_stats.turn_speed = game_config::mob_firefly_larva_turn_speed;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_after_create = [](CMobBase& mob, ERarity) { mob.AddTag(EEntityTag::NoDefeatRewards); };
        proto.m_allow_skip_tick = false;
        RegisterModMob<EModMobType::FireflyLarvaBody, CFireflyLarvaBodyMob>(
            std::move(proto), EMobType::FireflyLarva);
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_hornet_team;
        proto.m_base_stats.max_health = game_config::mob_hornet_max_health;
        proto.m_base_stats.armor = game_config::mob_hornet_armor;
        proto.m_base_stats.damage = game_config::mob_hornet_damage;
        proto.m_base_stats.radius = game_config::mob_hornet_radius;
        proto.m_base_stats.mass = game_config::mob_hornet_mass;
        proto.m_base_stats.horizon = game_config::mob_hornet_missile_speed * game_config::default_missile_lifetime *
                                     game_config::mob_hornet_horizon_lifetime_multiplier;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::mob_hornet_max_velocity;
        proto.m_base_stats.acceleration = game_config::mob_hornet_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleHornetStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity rarity) -> std::unique_ptr<IController> {
            if (SupportsMobSkillAtLeast(rarity, ERarity::Super))
                return std::make_unique<CSpecialHornetController>();
            return std::make_unique<CHornetRangedController>();
        };
        RegisterMobPrototype<EMobType::Hornet, CHornetMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_dandelion_team;
        proto.m_base_stats.max_health = game_config::mob_dandelion_max_health;
        proto.m_base_stats.armor = game_config::mob_dandelion_armor;
        proto.m_base_stats.damage = game_config::mob_dandelion_damage;
        proto.m_base_stats.radius = game_config::mob_dandelion_radius;
        proto.m_base_stats.mass = game_config::mob_dandelion_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::mob_dandelion_max_velocity;
        proto.m_base_stats.acceleration = game_config::mob_dandelion_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        // 蒲公英保持被动，但半径与质量仍参与物理。
        RegisterMobPrototype<EMobType::Dandelion, CDandelionMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_bumblebee_team;
        proto.m_base_stats.max_health = game_config::mob_bumblebee_max_health;
        proto.m_base_stats.armor = game_config::mob_bumblebee_armor;
        proto.m_base_stats.damage = game_config::mob_bumblebee_damage;
        proto.m_base_stats.radius = game_config::mob_bumblebee_radius;
        proto.m_base_stats.mass = game_config::mob_bumblebee_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::mob_bumblebee_max_velocity;
        proto.m_base_stats.acceleration = game_config::mob_bumblebee_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CBumbleBeeController>(); };
        RegisterMobPrototype<EMobType::BumbleBee, CBeeMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_rock_team;
        proto.m_base_stats.max_health = game_config::mob_rock_max_health_max;
        proto.m_base_stats.armor = game_config::mob_rock_armor;
        proto.m_base_stats.damage = game_config::mob_rock_damage;
        proto.m_base_stats.radius = game_config::mob_rock_radius;
        proto.m_base_stats.mass = game_config::mob_rock_mass;
        proto.m_base_stats.horizon = 0.f;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            SMobStats stats = base_stats;
            float min_health = std::min(game_config::mob_rock_max_health_min, game_config::mob_rock_max_health_max);
            float max_health = std::max(game_config::mob_rock_max_health_min, game_config::mob_rock_max_health_max);
            stats.max_health = GetLimitedRng(min_health, max_health);
            stats.radius *=
                GetLimitedRng(game_config::mob_rock_radius_random_min, game_config::mob_rock_radius_random_max);
            return ScaleMobStats(stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CRockAttackOnDamagedController>(); };
        RegisterMobPrototype<EMobType::Rock, CRockMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_bubble_team;
        proto.m_base_stats.max_health = game_config::mob_bubble_max_health;
        proto.m_base_stats.armor = game_config::mob_bubble_armor;
        proto.m_base_stats.damage = game_config::mob_bubble_damage;
        proto.m_base_stats.radius = game_config::mob_bubble_radius;
        proto.m_base_stats.mass = game_config::mob_bubble_mass;
        proto.m_base_stats.horizon = 0.f;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            SMobStats stats = base_stats;
            stats.radius *= GetLimitedRng(game_config::mob_bubble_radius_random_min,
                                          game_config::mob_bubble_radius_random_max);
            return ScaleMobStats(stats, rarity);
        };
        // 障碍生物沿用岩石控制器，Super 及以上受击反击。
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CRockAttackOnDamagedController>(); };
        RegisterMobPrototype<EMobType::Bubble, CBubbleMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_crab_team;
        proto.m_base_stats.max_health = game_config::mob_crab_max_health;
        proto.m_base_stats.armor = game_config::mob_crab_armor;
        proto.m_base_stats.damage = game_config::mob_crab_damage;
        proto.m_base_stats.radius = game_config::mob_crab_radius;
        proto.m_base_stats.mass = game_config::mob_crab_mass;
        proto.m_base_stats.horizon = game_config::mob_crab_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::mob_crab_max_velocity;
        proto.m_base_stats.acceleration = game_config::mob_crab_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CCrabController>(); };
        RegisterMobPrototype<EMobType::Crab, CCrabMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_jellyfish_team;
        proto.m_base_stats.max_health = game_config::mob_jellyfish_max_health;
        proto.m_base_stats.armor = game_config::mob_jellyfish_armor;
        proto.m_base_stats.damage = game_config::mob_jellyfish_damage;
        proto.m_base_stats.radius = game_config::mob_jellyfish_radius;
        proto.m_base_stats.mass = game_config::mob_jellyfish_mass;
        proto.m_base_stats.horizon = game_config::mob_jellyfish_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::mob_jellyfish_max_velocity;
        proto.m_base_stats.acceleration = game_config::mob_jellyfish_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CJellyfishController>(); };
        RegisterMobPrototype<EMobType::Jellyfish, CJellyfishMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_baby_ant_team;
        proto.m_base_stats.max_health = game_config::mob_baby_ant_max_health;
        proto.m_base_stats.armor = game_config::mob_baby_ant_armor;
        proto.m_base_stats.damage = game_config::mob_baby_ant_damage;
        proto.m_base_stats.radius = game_config::mob_baby_ant_radius;
        proto.m_base_stats.mass = game_config::mob_baby_ant_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CRandomWanderController>(); };
        RegisterMobPrototype<EMobType::BabyAnt, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_worker_ant_team;
        proto.m_base_stats.max_health = game_config::mob_worker_ant_max_health;
        proto.m_base_stats.armor = game_config::mob_worker_ant_armor;
        proto.m_base_stats.damage = game_config::mob_worker_ant_damage;
        proto.m_base_stats.radius = game_config::mob_worker_ant_radius;
        proto.m_base_stats.mass = game_config::mob_worker_ant_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CNeutralMeleeController>(); };
        RegisterMobPrototype<EMobType::WorkerAnt, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_queen_ant_team;
        proto.m_base_stats.max_health = game_config::mob_queen_ant_max_health;
        proto.m_base_stats.armor = game_config::mob_queen_ant_armor;
        proto.m_base_stats.damage = game_config::mob_queen_ant_damage;
        proto.m_base_stats.radius = game_config::mob_queen_ant_radius;
        proto.m_base_stats.mass = game_config::mob_queen_ant_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CQueenAntController>(); };
        RegisterMobPrototype<EMobType::QueenAnt, CQueenAntMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_ant_egg_team;
        proto.m_base_stats.max_health = game_config::mob_ant_egg_max_health;
        proto.m_base_stats.armor = game_config::mob_ant_egg_armor;
        proto.m_base_stats.damage = game_config::mob_ant_egg_damage;
        proto.m_base_stats.radius = game_config::mob_ant_egg_radius;
        proto.m_base_stats.mass = game_config::mob_ant_egg_mass;
        proto.m_base_stats.horizon = 0.f;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleAntEggStats(base_stats, rarity);
        };
        RegisterMobPrototype<EMobType::AntEgg, CAntEggMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_fire_ant_team;
        proto.m_base_stats.max_health = game_config::mob_ant_egg_max_health;
        proto.m_base_stats.armor = game_config::mob_ant_egg_armor;
        proto.m_base_stats.damage = game_config::mob_fire_ant_egg_damage;
        proto.m_base_stats.radius = game_config::mob_ant_egg_radius;
        proto.m_base_stats.mass = game_config::mob_ant_egg_mass;
        proto.m_base_stats.horizon = 0.f;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleAntEggStats(base_stats, rarity);
        };
        RegisterMobPrototype<EMobType::FireAntEgg, CAntEggMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_termite_team;
        proto.m_base_stats.max_health = game_config::mob_ant_egg_max_health;
        proto.m_base_stats.armor = game_config::mob_ant_egg_armor;
        proto.m_base_stats.damage = game_config::mob_termite_egg_damage;
        proto.m_base_stats.radius = game_config::mob_ant_egg_radius;
        proto.m_base_stats.mass = game_config::mob_ant_egg_mass;
        proto.m_base_stats.horizon = 0.f;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return TermiteStats(ScaleAntEggStats(base_stats, rarity));
        };
        proto.m_after_create = [](CMobBase& mob, ERarity rarity) {
            mob.AddState(std::make_unique<CPsionicConnectionState>(&mob, endless, rarity));
        };
        RegisterMobPrototype<EMobType::TermiteEgg, CAntEggMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_queen_ant_team;
        proto.m_base_stats.max_health = game_config::mob_ant_egg_max_health;
        proto.m_base_stats.armor = game_config::mob_ant_egg_armor;
        proto.m_base_stats.damage = game_config::mob_ant_egg_damage;
        proto.m_base_stats.radius = game_config::mob_ant_egg_radius;
        proto.m_base_stats.mass = game_config::mob_ant_egg_mass;
        proto.m_base_stats.horizon = 0.f;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleAntEggStats(base_stats, rarity);
        };
        RegisterMobPrototype<EMobType::QueenAntEgg, CAntEggMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_fire_ant_team;
        proto.m_base_stats.max_health = game_config::mob_ant_egg_max_health;
        proto.m_base_stats.armor = game_config::mob_ant_egg_armor;
        proto.m_base_stats.damage = game_config::mob_fire_ant_egg_damage;
        proto.m_base_stats.radius = game_config::mob_ant_egg_radius;
        proto.m_base_stats.mass = game_config::mob_ant_egg_mass;
        proto.m_base_stats.horizon = 0.f;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleAntEggStats(base_stats, rarity);
        };
        RegisterMobPrototype<EMobType::QueenFireAntEgg, CAntEggMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_fire_ant_team;
        proto.m_base_stats.max_health = game_config::mob_baby_ant_max_health;
        proto.m_base_stats.armor = game_config::mob_baby_ant_armor;
        proto.m_base_stats.damage = game_config::mob_baby_ant_damage;
        proto.m_base_stats.radius = game_config::mob_baby_ant_radius;
        proto.m_base_stats.mass = game_config::mob_baby_ant_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(FireAntStats(base_stats), rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CRandomWanderController>(); };
        RegisterMobPrototype<EMobType::BabyFireAnt, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_fire_ant_team;
        proto.m_base_stats.max_health = game_config::mob_worker_ant_max_health;
        proto.m_base_stats.armor = game_config::mob_worker_ant_armor;
        proto.m_base_stats.damage = game_config::mob_worker_ant_damage;
        proto.m_base_stats.radius = game_config::mob_worker_ant_radius;
        proto.m_base_stats.mass = game_config::mob_worker_ant_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(FireAntStats(base_stats), rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CNeutralMeleeController>(); };
        RegisterMobPrototype<EMobType::WorkerFireAnt, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_fire_ant_team;
        proto.m_base_stats.max_health = game_config::mob_queen_ant_max_health;
        proto.m_base_stats.armor = game_config::mob_queen_ant_armor;
        proto.m_base_stats.damage = game_config::mob_queen_ant_damage;
        proto.m_base_stats.radius = game_config::mob_queen_ant_radius;
        proto.m_base_stats.mass = game_config::mob_queen_ant_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(FireAntStats(base_stats), rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CQueenAntController>(); };
        RegisterMobPrototype<EMobType::FireQueenAnt, CQueenAntMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_termite_team;
        proto.m_base_stats.max_health = game_config::mob_baby_ant_max_health;
        proto.m_base_stats.armor = game_config::mob_baby_ant_armor;
        proto.m_base_stats.damage = game_config::mob_baby_ant_damage;
        proto.m_base_stats.radius = game_config::mob_baby_ant_radius;
        proto.m_base_stats.mass = game_config::mob_baby_ant_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(TermiteStats(base_stats), rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CRandomWanderController>(); };
        proto.m_after_create = [](CMobBase& mob, ERarity rarity) {
            mob.AddState(std::make_unique<CPsionicConnectionState>(&mob, endless, rarity));
        };
        RegisterMobPrototype<EMobType::BabyTermite, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_termite_team;
        proto.m_base_stats.max_health = game_config::mob_worker_ant_max_health;
        proto.m_base_stats.armor = game_config::mob_worker_ant_armor;
        proto.m_base_stats.damage = game_config::mob_worker_ant_damage;
        proto.m_base_stats.radius = game_config::mob_worker_ant_radius;
        proto.m_base_stats.mass = game_config::mob_worker_ant_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(TermiteStats(base_stats), rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CNeutralMeleeController>(); };
        proto.m_after_create = [](CMobBase& mob, ERarity rarity) {
            mob.AddState(std::make_unique<CPsionicConnectionState>(&mob, endless, rarity));
        };
        RegisterMobPrototype<EMobType::WorkerTermite, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_termite_team;
        proto.m_base_stats.max_health = game_config::mob_queen_ant_max_health;
        proto.m_base_stats.armor = game_config::mob_queen_ant_armor;
        proto.m_base_stats.damage = game_config::mob_queen_ant_damage;
        proto.m_base_stats.radius =
            game_config::mob_soldier_ant_radius * game_config::mob_termite_overmind_radius_multiplier;
        proto.m_base_stats.mass =
            game_config::mob_soldier_ant_mass * game_config::mob_termite_overmind_mass_multiplier;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity =
            game_config::default_max_velocity * game_config::mob_termite_overmind_velocity_multiplier;
        proto.m_base_stats.acceleration =
            game_config::default_acceleration * game_config::mob_termite_overmind_velocity_multiplier;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(TermiteStats(base_stats), rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CTermiteOvermindController>(); };
        proto.m_after_create = [](CMobBase& mob, ERarity rarity) {
            mob.AddState(std::make_unique<CPsionicConnectionState>(&mob, endless, rarity));
        };
        RegisterMobPrototype<EMobType::TermiteOvermind, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_leaf_piece_team;
        proto.m_base_stats.max_health = game_config::mob_leaf_piece_health;
        proto.m_base_stats.armor = game_config::mob_leaf_piece_armor;
        proto.m_base_stats.damage = game_config::mob_leaf_piece_damage;
        proto.m_base_stats.radius = game_config::mob_leaf_piece_radius;
        proto.m_base_stats.mass = game_config::mob_soldier_ant_mass * game_config::mob_leaf_piece_mass_multiplier;
        proto.m_base_stats.horizon = 0.f;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            SMobStats stats = base_stats;
            float min_scale =
                std::min(game_config::mob_leaf_piece_radius_scale_min, game_config::mob_leaf_piece_radius_scale_max);
            float max_scale =
                std::max(game_config::mob_leaf_piece_radius_scale_min, game_config::mob_leaf_piece_radius_scale_max);
            stats.radius *= GetLimitedRng(min_scale, max_scale);
            return ScaleMobStats(stats, rarity);
        };
        RegisterMobPrototype<EMobType::LeafPiece, CLeafPieceMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_ant_hole_team;
        proto.m_base_stats.max_health = game_config::mob_ant_hole_max_health;
        proto.m_base_stats.armor = game_config::mob_ant_hole_armor;
        proto.m_base_stats.damage = game_config::mob_ant_hole_damage;
        proto.m_base_stats.radius = game_config::mob_ant_hole_radius;
        proto.m_base_stats.mass = std::numeric_limits<float>::max();
        proto.m_base_stats.horizon = 0.f;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            SMobStats stats = ScaleMobStats(base_stats, rarity);
            stats.mass = std::numeric_limits<float>::max();
            return stats;
        };
        RegisterMobPrototype<EMobType::AntHole, CAntHoleMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_spider_team;
        proto.m_base_stats.max_health = game_config::mob_spider_max_health;
        proto.m_base_stats.armor = game_config::mob_spider_armor;
        proto.m_base_stats.damage = game_config::mob_spider_damage;
        proto.m_base_stats.radius = game_config::mob_spider_radius;
        proto.m_base_stats.mass = game_config::mob_spider_mass;
        proto.m_base_stats.horizon = game_config::mob_spider_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::mob_spider_max_velocity;
        proto.m_base_stats.acceleration = game_config::mob_spider_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleFixedHorizonMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CSpiderController>(); };
        RegisterMobPrototype<EMobType::Spider, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_sandstorm_team;
        proto.m_base_stats.max_health = game_config::mob_sandstorm_max_health;
        proto.m_base_stats.armor = game_config::mob_sandstorm_armor;
        proto.m_base_stats.damage = game_config::mob_sandstorm_damage;
        proto.m_base_stats.radius = game_config::mob_sandstorm_radius;
        proto.m_base_stats.mass = game_config::mob_sandstorm_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::mob_sandstorm_max_velocity;
        proto.m_base_stats.acceleration = game_config::mob_sandstorm_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CRandomWanderController>(); };
        RegisterMobPrototype<EMobType::Sandstorm, CBasicMob>(std::move(proto));
    }

    {
        SMobStats soldier_ant_stats;
        soldier_ant_stats.max_health = game_config::mob_soldier_ant_max_health;
        soldier_ant_stats.armor = game_config::mob_soldier_ant_armor;
        soldier_ant_stats.damage = game_config::mob_soldier_ant_damage;
        soldier_ant_stats.radius = game_config::mob_soldier_ant_radius;
        soldier_ant_stats.mass = game_config::mob_soldier_ant_mass;
        soldier_ant_stats.horizon = game_config::default_horizon;
        soldier_ant_stats.max_absorb_range = game_config::default_absorb_range;
        soldier_ant_stats.max_velocity = game_config::default_max_velocity;
        soldier_ant_stats.acceleration = game_config::default_acceleration;

        CMobPrototype proto;
        proto.m_team = game_config::mob_soldier_ant_team;
        proto.m_base_stats = soldier_ant_stats;
        proto.m_base_stats.max_health = game_config::mob_dummy_max_health;
        proto.m_base_stats.mass = std::numeric_limits<float>::max();
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [soldier_ant_stats](ERarity rarity) {
            SMobStats stats = ScaleMobStats(soldier_ant_stats, rarity);
            stats.max_health = game_config::mob_dummy_max_health;
            stats.mass = std::numeric_limits<float>::max();
            stats.max_velocity = 0.f;
            stats.acceleration = 0.f;
            return stats;
        };
        proto.m_rarity_resolver = [](CGameWorld& world, florrbt::Vector2f pos, ERarity) {
            return world.GetSpawnZoneRarity(pos);
        };
        RegisterMobPrototype<EMobType::Dummy, CDummyMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_normal_ladybug_team;
        proto.m_base_stats.max_health = game_config::mob_normal_ladybug_max_health;
        proto.m_base_stats.armor = game_config::mob_normal_ladybug_armor;
        proto.m_base_stats.damage = game_config::mob_normal_ladybug_damage;
        proto.m_base_stats.radius = game_config::mob_normal_ladybug_radius;
        proto.m_base_stats.mass = game_config::mob_normal_ladybug_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CNeutralMeleeController>(); };
        RegisterMobPrototype<EMobType::NormalLadybug, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_player_flower_team;
        proto.m_base_flower_stats.max_health = game_config::mob_player_flower_max_health;
        proto.m_base_flower_stats.armor = game_config::mob_player_flower_armor;
        proto.m_base_flower_stats.damage = game_config::mob_player_flower_damage;
        proto.m_base_flower_stats.radius = game_config::mob_player_flower_radius;
        proto.m_base_flower_stats.mass = game_config::mob_player_flower_mass;
        proto.m_base_flower_stats.horizon = game_config::default_player_flower_horizon;
        proto.m_base_flower_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_flower_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_flower_stats.acceleration = game_config::mob_player_flower_acceleration;
        proto.m_base_flower_stats.petal_rotation_speed = game_config::mob_player_flower_petal_rotation_speed;
        proto.m_flower_stats_factory = [base_stats = proto.m_base_flower_stats](ERarity) {
            SFlowerStats stats = base_stats;
            if (std::isfinite(stats.acceleration) && stats.acceleration > 0.f)
                stats.acceleration *= std::max(0.f, game_config::flower_acceleration_multiplier);
            return stats;
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CPlayerController>(); };
        proto.m_allow_skip_tick = false;
        RegisterMobPrototype<EMobType::PlayerFlower, CPlayerFlower>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_normal_flower_team;
        proto.m_base_flower_stats = NormalFlowerBaseStats();
        proto.m_flower_stats_factory = [base_stats = proto.m_base_flower_stats](ERarity rarity) {
            return ScaleFlowerStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CMechaFlowerRangedController>(); };
        RegisterMobPrototype<EMobType::MechaFlower, CMechaFlower>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_normal_flower_team;
        proto.m_base_flower_stats = NormalFlowerBaseStats();
        proto.m_flower_stats_factory = [base_stats = proto.m_base_flower_stats](ERarity rarity) {
            return ScaleFlowerStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CMeleeController>(); };
        RegisterMobPrototype<EMobType::NormalFlower, CNormalFlower>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::titan_team;
        proto.m_base_flower_stats.max_health = game_config::mob_soldier_ant_max_health;
        proto.m_base_flower_stats.armor = game_config::mob_soldier_ant_armor;
        proto.m_base_flower_stats.damage = game_config::mob_soldier_ant_damage;
        proto.m_base_flower_stats.radius = game_config::mob_soldier_ant_radius;
        proto.m_base_flower_stats.mass = game_config::mob_soldier_ant_mass;
        proto.m_base_flower_stats.horizon = game_config::default_horizon;
        proto.m_base_flower_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_flower_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_flower_stats.acceleration = game_config::default_acceleration;
        proto.m_base_flower_stats.petal_rotation_speed = game_config::mob_normal_flower_petal_rotation_speed;
        proto.m_flower_stats_factory = [base_stats = proto.m_base_flower_stats](ERarity rarity) {
            SFlowerStats stats = ScaleFlowerStats(base_stats, rarity);
            const float multiplier = std::max(0.f, game_config::titan_stats_multiplier);
            stats.max_health *= multiplier;
            stats.armor *= multiplier;
            stats.damage *= multiplier;
            stats.mass *= multiplier;
            stats.horizon *= multiplier;
            stats.max_absorb_range *= multiplier;
            stats.max_velocity *= multiplier * std::max(0.f, game_config::titan_speed_multiplier);
            stats.acceleration *= multiplier * std::max(0.f, game_config::titan_speed_multiplier);
            stats.turn_speed *= multiplier;
            return stats;
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CNeutralMeleeController>(); };
        proto.m_rarity_resolver = [](CGameWorld& world, florrbt::Vector2f pos, ERarity) {
            return world.GetSpawnZoneRarity(pos);
        };
        proto.m_allow_skip_tick = false;
        RegisterMobPrototype<EMobType::Titan, CTitanFlower>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_summoned_beetle_team;
        proto.m_base_stats.max_health = game_config::mob_summoned_beetle_max_health;
        proto.m_base_stats.armor = game_config::mob_summoned_beetle_armor;
        proto.m_base_stats.damage = game_config::mob_summoned_beetle_damage;
        proto.m_base_stats.radius = game_config::mob_summoned_beetle_radius;
        proto.m_base_stats.mass = game_config::mob_summoned_beetle_mass;
        proto.m_base_stats.horizon = game_config::mob_summoned_beetle_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleSummonedMobStats(base_stats, rarity);
        };
        RegisterMobPrototype<EMobType::SummonedBeetle, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_soldier_ant_team;
        proto.m_base_stats.max_health = game_config::mob_soldier_ant_max_health;
        proto.m_base_stats.armor = game_config::mob_soldier_ant_armor;
        proto.m_base_stats.damage = game_config::mob_soldier_ant_damage;
        proto.m_base_stats.radius = game_config::mob_soldier_ant_radius;
        proto.m_base_stats.mass = game_config::mob_soldier_ant_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CMeleeController>(); };
        RegisterMobPrototype<EMobType::SoldierAnt, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_soldier_ant_team;
        proto.m_base_stats.max_health = game_config::mob_soldier_ant_max_health *
                                       game_config::mob_leafcutter_soldier_health_multiplier;
        proto.m_base_stats.armor = game_config::mob_soldier_ant_armor;
        proto.m_base_stats.damage = game_config::mob_soldier_ant_damage *
                                   game_config::mob_leafcutter_soldier_damage_multiplier;
        proto.m_base_stats.radius = game_config::mob_soldier_ant_radius *
                                   game_config::mob_leafcutter_soldier_radius_multiplier;
        proto.m_base_stats.mass = game_config::mob_soldier_ant_mass *
                                 game_config::mob_leafcutter_soldier_mass_multiplier;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CLeafcutterSoldierController>(); };
        RegisterMobPrototype<EMobType::LeafcutterSoldier, CLeafcutterSoldierMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_soldier_fire_ant_team;
        proto.m_base_stats.max_health = game_config::mob_soldier_fire_ant_max_health;
        proto.m_base_stats.armor = game_config::mob_soldier_fire_ant_armor;
        proto.m_base_stats.damage = game_config::mob_soldier_fire_ant_damage;
        proto.m_base_stats.radius = game_config::mob_soldier_fire_ant_radius;
        proto.m_base_stats.mass = game_config::mob_soldier_fire_ant_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CMeleeController>(); };
        RegisterMobPrototype<EMobType::SoldierFireAnt, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_soldier_termite_team;
        proto.m_base_stats.max_health = game_config::mob_soldier_termite_max_health;
        proto.m_base_stats.armor = game_config::mob_soldier_termite_armor;
        proto.m_base_stats.damage = game_config::mob_soldier_termite_damage;
        proto.m_base_stats.radius = game_config::mob_soldier_termite_radius;
        proto.m_base_stats.mass = game_config::mob_soldier_termite_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CMeleeController>(); };
        proto.m_after_create = [](CMobBase& mob, ERarity rarity) {
            mob.AddState(std::make_unique<CPsionicConnectionState>(&mob, endless, rarity));
        };
        RegisterMobPrototype<EMobType::SoldierTermite, CBasicMob>(std::move(proto));
    }

    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_summoned_soldier_ant_team;
        proto.m_base_stats.max_health = game_config::mob_summoned_soldier_ant_max_health;
        proto.m_base_stats.armor = game_config::mob_summoned_soldier_ant_armor;
        proto.m_base_stats.damage = game_config::mob_summoned_soldier_ant_damage;
        proto.m_base_stats.radius = game_config::mob_summoned_soldier_ant_radius;
        proto.m_base_stats.mass = game_config::mob_summoned_soldier_ant_mass;
        proto.m_base_stats.horizon = game_config::mob_summoned_soldier_ant_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleSummonedMobStats(base_stats, rarity);
        };
        RegisterMobPrototype<EMobType::SummonedSoldierAnt, CBasicMob>(std::move(proto));
    }

    {
        const auto* original = FindMobPrototype(EMobType::BandageBeetle);
        const auto* beetle = FindMobPrototype(EMobType::SummonedBeetle);
        if (!original || !beetle) { error = "Missing summoned mummy source prototype"; return false; }
        CMobPrototype proto;
        proto.m_team = game_config::mob_summoned_beetle_team;
        proto.m_base_stats = original->m_base_stats;
        proto.m_stats_factory = [base = original->m_base_stats, beetle_base = beetle->m_base_stats](ERarity rarity) {
            auto stats = ScaleMobStats(base, rarity);
            stats.radius = ScaleSummonedMobStats(beetle_base, rarity).radius;
            return stats;
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CMeleeController>(); };
        RegisterMobPrototype<EMobType::SummonedMummy, CBandageBeetleMob>(std::move(proto));
    }
    {
        const auto* original = FindMobPrototype(EMobType::Sandstorm);
        const auto* beetle = FindMobPrototype(EMobType::Beetle);
        if (!original || !beetle) { error = "Missing summoned sandstorm source prototype"; return false; }
        CMobPrototype proto;
        proto.m_team = game_config::mob_summoned_beetle_team;
        proto.m_base_stats = original->m_base_stats;
        proto.m_stats_factory = [base = original->m_base_stats, beetle_base = beetle->m_base_stats](ERarity rarity) {
            // 复用召唤物的有界体型曲线，不使用野生沙尘暴的指数半径。
            auto stats=ScaleSummonedMobStats(base, rarity);
            stats.radius=ScaleSummonedMobStats(beetle_base,rarity).radius*2.f;
            return stats;
        };
        proto.m_controller_factory = [](ERarity) { return std::make_unique<CRandomWanderController>(); };
        RegisterMobPrototype<EMobType::SummonedSandstorm, CBasicMob>(std::move(proto));
    }

    registry.MarkUnsupported(EMobType::Gambler, "Reserved type with no implementation");
    if (!RegisterEouMobs(error)) return false;
    if (!RegisterExpansionMobs(error)) return false;
    return registry.Finalize(error);
}

bool RegisterEouMobs(std::string& error)
{
    {
        CMobPrototype proto;
        proto.m_team = game_config::mob_worker_ant_team;
        proto.m_base_stats.max_health = game_config::mob_worker_ant_max_health;
        proto.m_base_stats.armor = game_config::mob_worker_ant_armor;
        proto.m_base_stats.damage = game_config::mob_worker_ant_damage;
        proto.m_base_stats.radius = game_config::mob_worker_ant_radius;
        proto.m_base_stats.mass = game_config::mob_worker_ant_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        if (!RegisterModMob<EModMobType::EouWorker, CEouWorkerAnt>(std::move(proto), EMobType::WorkerAnt))
        {
            error = "Failed to register eou worker ant prototype";
            return false;
        }
    }
    {
        // EOU 食物和尸体暂以 LeafPiece 作为视觉代理。
        CMobPrototype proto;
        proto.m_team = 0;
        proto.m_base_stats.max_health = game_config::eou_food_mob_max_health;
        proto.m_base_stats.armor = game_config::eou_food_mob_armor;
        proto.m_base_stats.damage = 0.f;
        proto.m_base_stats.radius = game_config::eou_food_mob_radius;
        proto.m_base_stats.mass = game_config::eou_food_mob_mass;
        proto.m_base_stats.horizon = 0.f;
        proto.m_base_stats.max_absorb_range = 0.f;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        if (!RegisterModMob<EModMobType::EouFood, CEouFoodMob>(std::move(proto), EMobType::LeafPiece))
        {
            error = "Failed to register eou food prototype";
            return false;
        }
    }
    {
        CMobPrototype proto;
        proto.m_team = 0;
        proto.m_base_stats.max_health = game_config::eou_food_mob_max_health;
        proto.m_base_stats.armor = game_config::eou_food_mob_armor;
        proto.m_base_stats.damage = 0.f;
        proto.m_base_stats.radius = game_config::eou_cell_size;
        proto.m_base_stats.mass = game_config::eou_food_mob_mass;
        proto.m_base_stats.horizon = 0.f;
        proto.m_base_stats.max_absorb_range = 0.f;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        if (!RegisterModMob<EModMobType::EouCell, CEouCellMob>(std::move(proto), EMobType::AntHole))
        {
            error = "Failed to register eou cell prototype";
            return false;
        }
    }
    {
        CMobPrototype proto;
        proto.m_team = 0;
        proto.m_base_stats.max_health = game_config::eou_food_mob_max_health;
        proto.m_base_stats.armor = game_config::eou_food_mob_armor;
        proto.m_base_stats.damage = 0.f;
        proto.m_base_stats.radius = game_config::eou_egg_size_start;
        proto.m_base_stats.mass = game_config::eou_food_mob_mass;
        proto.m_base_stats.horizon = 0.f;
        proto.m_base_stats.max_absorb_range = 0.f;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        if (!RegisterModMob<EModMobType::EouEgg, CEouEggMob>(std::move(proto), EMobType::AntEgg))
        {
            error = "Failed to register eou egg prototype";
            return false;
        }
    }
    {
        // EOU 蚁后固定不动，死亡触发团队判负。
        CMobPrototype proto;
        proto.m_team = 0;
        proto.m_base_stats.max_health = game_config::eou_queen_max_health;
        proto.m_base_stats.armor = game_config::eou_queen_armor;
        proto.m_base_stats.damage = game_config::eou_queen_damage;
        proto.m_base_stats.radius = game_config::eou_queen_radius;
        proto.m_base_stats.mass = game_config::eou_queen_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = 0.f;
        proto.m_base_stats.max_velocity = 0.f;
        proto.m_base_stats.acceleration = 0.f;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        if (!RegisterModMob<EModMobType::EouQueen, CEouQueenMob>(std::move(proto), EMobType::QueenAnt))
        {
            error = "Failed to register eou queen prototype";
            return false;
        }
    }
    {
        // EOU 兵蚁由孵化格产生，使用 SoldierAnt 视觉与独立战斗配置。
        CMobPrototype proto;
        proto.m_team = game_config::mob_soldier_ant_team;
        proto.m_base_stats.max_health = game_config::eou_soldier_max_health;
        proto.m_base_stats.armor = game_config::eou_soldier_armor;
        proto.m_base_stats.damage = game_config::eou_soldier_damage;
        proto.m_base_stats.radius = game_config::eou_soldier_radius;
        proto.m_base_stats.mass = game_config::eou_soldier_mass;
        proto.m_base_stats.horizon = game_config::default_horizon;
        proto.m_base_stats.max_absorb_range = game_config::default_absorb_range;
        proto.m_base_stats.max_velocity = game_config::default_max_velocity;
        proto.m_base_stats.acceleration = game_config::default_acceleration;
        proto.m_stats_factory = [base_stats = proto.m_base_stats](ERarity rarity) {
            return ScaleMobStats(base_stats, rarity);
        };
        if (!RegisterModMob<EModMobType::EouSoldier, CEouSoldierAnt>(std::move(proto), EMobType::SoldierAnt))
        {
            error = "Failed to register eou soldier ant prototype";
            return false;
        }
    }
    return true;
}
