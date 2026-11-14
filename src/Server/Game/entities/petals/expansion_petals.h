#pragma once
#include "petal.h"
#include "expansion_logic.h"

class CSnapshotWriter;
class CSnapshotReader;

namespace expansion_petal_config
{
// 参考资料未给出精确几何/幸运系数，集中保留调参入口。
inline float poker_chip_luck_bonus_per_point = .01f;
inline float clay_full_distance_tiles = 10.f;
inline float laser_length_tiles = .5f;
inline float laser_body_damage = 5.f;
inline float monstera_radius_tiles = 2.f;
inline float monstera_lifetime = 10.f;
inline float powder_threat_radius_tiles = 2.f;
inline float mecha_antennae_fov_factor = .95f;
inline float electric_web_slow_relief = .05f;
inline float mecha_missile_turn_speed = 2.5f;
inline float mecha_missile_target_tiles = 2.f;
inline float jelly_contact_cooldown = .15f;
}

struct SPetalDamageDebt
{
    float amount = 0.f;
    float seconds = 0.f;
    EDamageType type = EDamageType::Normal;
    SEntityHandle attacker;
    bool nonlethal = false;
    float max_health_reference = 0.f;
};
struct SPetalSummonLease
{
    SEntityHandle entity;
    float seconds = 0.f;
};

// 只读视觉投影，不推进随机流、不修改战斗状态；协议接线由父快照层负责。
struct SExpansionPetalVisual
{
    std::uint8_t variant = 0;
    std::uint8_t roll_a = 0;
    std::uint8_t roll_b = 0;
    float damage = 0.f;                 // Sponge 为待还伤害，其余为当前单次基础伤害。
    float damage_multiplier = 1.f;      // Dice 的真实结果独立于显示点数。
    std::uint32_t counter = 0;          // Root 充能层数或 Totem 治疗层数。
    float radius = 0.f;                 // 当前实体/区域半径，世界单位。
    float length = 0.f;                 // Laser 单向束长，世界单位。
};

// 花瓣因转图或密道被清理时，尚存活的宿主继续承担原有债务。
class CSpongeDebtState final : public CState
{
  public:
    CSpongeDebtState(CMobBase* owner, ERarity rarity, std::vector<SPetalDamageDebt> debts = {});
    void Tick(float dt) override;
    void RemapTransferredReferences(TEntityHandleRemap mapping) noexcept override;
    void CaptureSnapshot(CSnapshotWriter& writer) const;
    bool RestoreSnapshot(const CSnapshotReader& reader, std::string& error);
    const std::vector<SPetalDamageDebt>& Debts() const { return m_debts; }
  private:
    std::vector<SPetalDamageDebt> m_debts;
};

class CExpansionPetal final : public CThrownPetal
{
  public:
    using CThrownPetal::CThrownPetal;
    bool IsDead() const override;
    bool CanCollide() const override;
    bool IsVisible() const override;
    bool CollidesWithWalls() const override;
    void OnTickActions(float dt) override;
    void OnTickMotion(float dt) override;
    void OnThrowStopped() override;
    void OnTakeDamage(float damage, CEntity* attacker, EDamageType type) override;
    void OnBeforeRemoved(EEntityRemovalReason reason) override;
    void RemapTransferredReferences(TEntityHandleRemap mapping) noexcept override;

    // 父快照层在通用 CPetal/CThrownPetal 字段之后调用，子节点名由调用者确定。
    void CaptureExpansionRuntime(CSnapshotWriter& writer) const;
    bool RestoreExpansionRuntime(const CSnapshotReader& reader, std::string& error);
    SExpansionPetalVisual GetRuntimeVisual() const;

    int phase = 0;
    int charges = 0;
    int generation = 0;
    int roll_a = 0;
    int roll_b = 0;
    float action_timer = 0.f;
    float pulse_timer = 0.f;
    float poison_budget = 0.f;
    float distance = 0.f;
    float runtime_damage_multiplier = 1.f;
    float runtime_health_multiplier = 1.f;
    bool input_latched = false;
    bool completed = false;
    bool initialized = false;
    florrbt::Vector2f previous_flower_pos{};
    florrbt::Vector2f placed_pos{};
    SEntityHandle placed_world_ref;
    SEntityHandle damage_owner_ref;
    SEntityHandle lease_owner_ref;
    std::uint64_t random_state = 0;
    std::uint64_t slot_epoch = 0;
    std::vector<SPetalDamageDebt> debts;
    std::vector<SPetalSummonLease> summons;
    std::vector<SPetalSummonLease> hit_cooldowns;
    std::vector<float> healing_stacks;
    std::vector<SEntityHandle> granted_petals;
};

// 普通伤害护甲结算减去此数值，可产生负护甲；状态按自己的三秒寿命结束。
class CBurArmorState final : public CState
{
  public:
    CBurArmorState(CMobBase* owner, float amount, ERarity rarity, float seconds = 3.f)
        : CState(owner, seconds, rarity, EStateType::None), reduction(amount) {}
    void Tick(float dt) override { m_timer -= dt; }
    float reduction = 0.f;
};
float GetExpansionArmorReduction(const CMobBase& target);
// 额外 Basic 以被授予者为运动宿主，以王冠持有者为伤害归属。
CEntity* GetExpansionPetalDamageOwner(CPetal* petal);
// 碰撞解算后只放大该次碰撞产生的速度变化，不放大主动移动或 Sponge 还款。
void AmplifyExpansionFlowerKnockback(CFlower& flower, florrbt::Vector2f velocity_before_contact);
bool CanFlowerAffectGhost(const CFlower& flower, ERarity ghost_rarity);
void RegisterExpansionPetals();
