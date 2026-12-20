#pragma once
#include "../extensions/extension_runtime.h"
#include "../../../Shared/circle_contact.h"
#include "../controllers/melee_controller.h"
#include "../controllers/ranged_motion.h"
#include "../controllers/pickup_controller.h"
#include "../controllers/player_controller.h"
#include "../gamecontext.h"
#include "../player.h"
#include "../states/states.h"
#include "../../HotReload/snapshot_archive.h"
#include "flower.h"
#include "../controllers/ant_kingdom/entities/eou_mob.h"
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

namespace mob_behavior_detail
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
inline constexpr std::size_t max_runtime_snapshot_entries = 4096;
class CBandageBeetleMob : public CBasicMob
{
  public:
    using CBasicMob::CBasicMob;

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override;
    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override;
    void OnTickBegin(float dt) override;

    void OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type) override;
  private:
    bool m_death_lock_started = false;
};
class CBeeMob : public CBasicMob
{
  public:
    using CBasicMob::CBasicMob;

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override { writer.Field("wave_timer", m_wave_timer); }

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override;

    void MoveTowards(const florrbt::Vector2f& target_pos, float dt, float target_radius = -1.f) override;

    void MoveTowards(const florrbt::Vector2f& target_pos, float dt, float target_radius,
                     float full_speed_distance) override;

  private:
    float m_wave_timer = 0.f;
};
class CFireflyMob : public CAttackableBasicMob, public ILightningBoostSource
{
  public:
    using CAttackableBasicMob::CAttackableBasicMob;

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override;

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override;

    void OnTickActions(float dt) override;

    bool TryAttack(CEntity*) override;

    void MoveTowards(const florrbt::Vector2f& target_pos, float dt, float target_radius = -1.f) override;

    void MoveTowards(const florrbt::Vector2f& target_pos, float dt, float target_radius,
                     float full_speed_distance) override;

    void OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type) override;

    bool IsSuperPlus() const { return CanUseSkillTier(ERarity::Eternal); }

    static bool IsMobAttacker(const CEntity* attacker)
    {
        if (!attacker || dynamic_cast<const CPlayerFlower*>(attacker)) return false;
        return dynamic_cast<const CMobBase*>(attacker) != nullptr;
    }

    void FireChainLightning();

    bool ShouldUseMagicLightning() const;

    // 高于 Super 时主动攻击连锁范围内最近的敌人。
    bool TryFireActiveLightning();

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
               std::max(0, static_cast<int>(GetRaritySortRank(rarity) - 1.f));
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

    void OnTickActions(float dt) override;

    bool TryAttack(CEntity*) override;

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override;

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override;

    float LightningBoostDamage() const override { return LightningBoostDamageAtRarity(GetRarity()); }
    float LightningBoostDamageAtRarity(ERarity rarity) const override;
  private:
    float m_lightning_cooldown = 0.f;
};
class CFireflyLarvaHeadMob final : public CMultiSegmentHeadMob<SMobStats>,
                                   public IAttackableMob,
                                   public ISkillCasterMob,
                                   public ILightningBoostSource
{
  public:
    using CMultiSegmentHeadMob<SMobStats>::CMultiSegmentHeadMob;

    void CollectTickDependencies(std::vector<SEntityHandle>& output) const override;

    void OnTickActions(float dt) override;

    void OnTickConstraints(float dt) override;

    bool IsAttacking() const override { return m_attacking; }
    bool IsDefending() const override { return false; }
    void SetAttacking(bool attacking) override { m_attacking = attacking; }
    void SetDefending(bool) override {}
    bool TryAttack(CEntity* target) override { return TryCastSkill(grab_skill, target); }

    int GetSkillCount() const override { return 1; }

    bool CanCastSkill(int skill_index) const override;

    bool TryCastSkill(int skill_index, CEntity* target) override;

    bool IsSkillBusy() const override;

    uint8_t GetWindupSkillId() const override { return 0; }

    float LightningBoostDamage() const override { return LightningBoostDamageAtRarity(GetRarity()); }
    float LightningBoostDamageAtRarity(ERarity rarity) const override;

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override;

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override;

  private:
    static constexpr int grab_skill = 0;

    bool IsValidGrabTarget(const CEntity* target) const;

    CEntity* ResolveGrabbedTarget() const;

    bool IsGrabWithinContactDistance(const CEntity& target) const;

    bool IsGrabWithinBreakDistance(const CEntity& target) const;

    CEntity* FindGrabTarget(CEntity* preferred) const;

    CMobBase* RefreshGrabTarget();

    void HoldGrabbedTarget(CEntity& target, float dt);

    void ReleaseGrab();

    SEntityHandle m_grabbed_target_ref;
    float m_poison_refresh_timer = 0.f;
    bool m_attacking = false;
};
class CFireflyLarvaBodyMob final : public CMultiSegmentBodyMob<SMobStats>, public ILightningBoostSource
{
  public:
    using CMultiSegmentBodyMob<SMobStats>::CMultiSegmentBodyMob;

    float LightningBoostDamage() const override { return LightningBoostDamageAtRarity(GetRarity()); }
    float LightningBoostDamageAtRarity(ERarity rarity) const override;

  private:
    bool IsTailSegment() const;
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
    void OnWorldTransferCommitted() override;
    void RemapTransferredReferences(TEntityHandleRemap mapping) noexcept override;
    bool RestoreSkillActions(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override;

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override;

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override;

    void OnTickActions(float dt) override;

    void OnTickBegin(float dt) override;

    void OnTickMotion(float dt) override;

    void OnTickConstraints(float dt) override;

    bool IsFacingLocked() const override;

    int GetSkillCount() const override;

    bool CanCastSkill(int skill_index) const override;

    bool TryCastSkill(int skill_index, CEntity* target) override;

    bool TryCastMissileInDirection(florrbt::Vector2f direction) override;

    void SetMissileGenerationSuppressed(bool suppressed, bool discard_loaded) override;

    bool TryAttack(CEntity* target) override;
    bool TryAttackInDirection(florrbt::Vector2f direction) override { return TryCastMissileInDirection(direction); }
    bool IsSkillBusy() const override { return m_attack_windup_timer > 0.f || m_skill_actions.IsActive(); }
    uint8_t GetWindupSkillId() const override;

  private:
    static constexpr int hornet_missile_skill = 0;
    static constexpr int hornet_summon_skill = 1;
    static constexpr int hornet_dash_skill = 2;
    static constexpr int hornet_grab_skill = 3;
    static constexpr uint8_t hornet_missile_windup_id = 1;

    CMissile* FindLoadedMissile();

    void RefreshLoadedMissileState();

    CMissile* GetLoadedMissile();

    florrbt::Vector2f LoadedMissileDirection() const;

    florrbt::Vector2f LoadedMissilePosition() const;

    void UpdateLoadedMissile(float dt);

    void SpawnLoadedMissile();

    void FireQueuedAttack();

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
    void OnWorldTransferCommitted() override;

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override;

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override;

    void OnTickMotion(float dt) override;

    int GetSkillCount() const override { return 1; }

    bool CanCastSkill(int skill_index) const override;

    bool TryCastSkill(int skill_index, CEntity* target) override;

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

    void CollectTransferDependencies(std::vector<SEntityHandle>& output) const override;
    void RemapTransferredReferences(TEntityHandleRemap mapping) noexcept override;

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override;

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override;

    void OnTickActions(float dt) override;

    void OnTickMotion(float dt) override;

    void OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type) override;

    bool TryAttack(CEntity*) override;

    void OnBeforeRemoved(EEntityRemovalReason reason) override;

  private:
    static int MissileCount() { return std::clamp(game_config::mob_dandelion_missile_count, 0, missile_capacity); }

    static float RarityPowScale(ERarity rarity, float base)
    {
        return std::pow(base, static_cast<float>(GetLevel(rarity) - 1));
    }

    float MissileRadius() const;

    float MissileDamage() const;

    float MissileHealth() const;

    CDandelionMissile* FindMissile(int index);

    bool HasLoadedMissile();

    void SpawnInitialMissiles();

    void UpdateMissiles(float dt);

    bool FireNextMissile();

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

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override;

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override;

    void OnTickBegin(float dt) override;

    void OnTickIntent(float dt) override;

    void OnTickActions(float dt) override;

    void OnTickMotion(float dt) override;

    void OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type) override;

  private:
    void InitializeByType();

    EMobType AutoHatchType() const;

    EMobType NaturalDeathHatchType() const;

    void Hatch(EMobType hatch_type, bool preserve_owner);

    bool m_initialized = false;
    float m_auto_hatch_timer = -1.f;
};
class CQueenAntMob : public CAttackableBasicMob
{
  public:
    using CAttackableBasicMob::CAttackableBasicMob;

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override;

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override;

    void OnTickActions(float dt) override;

    void OnTickIntent(float dt) override;

    bool IsFacingLocked() const override { return m_attack_windup_timer > 0.f || m_attack_recovery_timer > 0.f; }

    bool TryAttack(CEntity* target) override;

  private:
    void SpawnQueuedAnt();

    void FinishAttack();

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

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override;

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override;

    void OnTickIntent(float dt) override;

    void OnTickActions(float dt) override;

    void OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type) override;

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

    void QueueHealthTriggeredSpawns();

    void QueueAllRemainingHealthWaves();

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

    float RecordedDamageTotal() const;

    void QueueHealthWave(const SHealthWave& wave);

    ERarity PickAntRarity() const;

    void QueueSpawn(EMobType type, int count);

    void QueueSpawn(EMobType type, int count, ERarity rarity);

    void ReleaseQueuedSpawns(float dt);

    void ReleaseSpawn(const SQueuedSpawn& queued);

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

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override;

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override;

    void OnTickActions(float dt) override;

    void OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type) override;

    bool CanPhysicallyCollideWith(const CEntity* other) const override { return !IsHigherRarityThan(other); }

    bool TryAttack(CEntity*) override;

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
        switch (rarity)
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

    static SRockRarityCounts CountExistingRocks(CGameWorld* world);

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
        case ERarity::Expensive:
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

    bool TrySpawnRock(ERarity rarity);

    bool IsHigherRarityThan(const CEntity* other) const;

    static int CollisionRarityRank(const CEntity* entity)
    {
        if (const auto* mob = dynamic_cast<const CMobBase*>(entity)) return GetRarityValueRank(mob->GetRarity());
        if (const auto* petal = dynamic_cast<const CPetal*>(entity)) return GetRarityValueRank(petal->GetRarity());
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

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override;

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override;

    void OnTickActions(float dt) override;

    // Super 及以上受伤时尝试分裂较低档位的 Bubble。
    void OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type) override;

    bool TryAttack(CEntity*) override;

  private:
    bool TrySpawnBubble();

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

    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override;

    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override;

    void OnTickIntent(float dt) override;

    void OnTickMotion(float) override;

    void OnTickEffects(float dt) override;

    void OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type) override;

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

    float DummyMaxHealth() const;

    SDummyDamageReport& GetReport(const SPlayerSessionRef& session, const CEntity* attacker);

    void TickDamageReports(float dt);

    florrbt::Vector2f m_anchor_pos;
    std::vector<SDummyDamageReport> m_reports;
};
class CLeafPieceMob : public CBasicMob
{
  public:
    using CBasicMob::CBasicMob;

    void OnTickEffects(float dt) override;
};
class CLeafcutterSoldierMob : public CBasicMob
{
  public:
    using CBasicMob::CBasicMob;

    void OnTickConstraints(float dt) override;
};
void CaptureRuntimeHandle(CSnapshotWriter& writer, std::string_view prefix, const SEntityHandle& handle);
SEntityHandle RestoreRuntimeHandle(const CSnapshotReader& reader, std::string_view prefix, CGameWorld* world);
float HornetMissileSpeed(ERarity rarity);
float GetMobHealthScaleForRarity(ERarity rarity);
SMobStats ScaleMobStats(SMobStats stats, ERarity rarity);
SMobStats ScaleSummonedMobStats(SMobStats stats, ERarity rarity);
SMobStats ScaleHornetStats(SMobStats stats, ERarity rarity);
SMobStats ScaleFixedHorizonMobStats(SMobStats stats, ERarity rarity);
SMobStats ScaleAntEggStats(SMobStats stats, ERarity rarity);
SMobStats FireAntStats(SMobStats stats);
SMobStats TermiteStats(SMobStats stats);
SFlowerStats ScaleFlowerStats(SFlowerStats stats, ERarity rarity);
SFlowerStats NormalFlowerBaseStats();
float DotProduct(florrbt::Vector2f lhs, florrbt::Vector2f rhs);
florrbt::Vector2f NormalizeOrZero(florrbt::Vector2f value);
float FiniteNonNegative(float value, float fallback = 0.f);
florrbt::Vector2f GetEntityVelocity(CEntity* entity);
std::string FormatDummyNumber(float value);
void SendDummyDamageReport(CGameContext* context, const SPlayerSessionRef& session, float total_damage, float dps);
float DummyInitialReportDelay(const CEntity* attacker);
florrbt::Vector2f GetHornetShotDirection(CEntity* shooter, CEntity* target, float missile_speed, ERarity rarity);
ERarity PreviousRarity(ERarity rarity);
ERarity RarityFromNaturalMobLevel(int level);
float LeafPieceRegenPerSecond(ERarity rarity);
int CountOwnedSummonedSoldierAnts(CGameWorld* world, const CEntity* owner);
float ScaleFireflyLarvaDamage(float base, ERarity rarity, float rarity_scale);
bool RegisterWorldMobs(std::string& error);
void RegisterCommonMobs();
}
