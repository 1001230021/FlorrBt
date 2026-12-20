#pragma once
#include "mob.h"
#include "ghost_perception.h"
#include "projectile.h"
#include "../controllers/melee_controller.h"
#include "../world_transition.h"
#include "../states/states.h"
#include <array>
#include <optional>

bool RegisterExpansionMobs(std::string& error);
bool IsExpansionCentipede(EMobType type);
class CPlayerFlower;

struct SPallidEchoPetal
{
    EPetalType type;
    ERarity rarity;
    int slot;
};

class CPallidAggregateMob final : public CMob<SMobStats>
{
  public:
    CPallidAggregateMob(CGameWorld* world, florrbt::Vector2f pos, float radius, EMobType type,
                        ERarity rarity, const SMobStats& stats);
    void OnTickIntent(float dt) override;
    bool CanPhysicallyCollideWith(const CEntity* other) const override;
    void OnTakeDamage(float damage, CEntity* attacker, EDamageType type) override;
    void SetNetworkTarget(florrbt::Vector2f target, bool valid)
    { m_network_target = target; m_has_network_target = valid; }
    florrbt::Vector2f NetworkTarget() const { return m_network_target; }
    bool HasNetworkTarget() const { return m_has_network_target; }
    void Attract(florrbt::Vector2f direction, float impulse);
    void RestoreAggregateIntegrity(float integrity);
    void TransferTo(CEntity& receiver, float requested);
    // Derived from the current forest every tick, never persisted.
    std::uint64_t fusion_group = 0;
    float fusion_progress = 0.f;
    float attraction_budget = 0.f;
    void CopyEchoFrom(const CPallidAggregateMob& source);
    float& TargetRefresh() { return m_target_refresh; }
    float AggregateIntegrity() const { return std::clamp(Detachment().value, 0.f, 1.f); }
    void CaptureEcho(const CPlayerFlower& source);
    const std::string& EchoName() const { return m_echo_name; }
    std::span<const SPallidEchoPetal> EchoLoadout() const { return m_echo_loadout; }
    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override;
    bool RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override;

  private:
    std::string m_echo_name;
    std::vector<SPallidEchoPetal> m_echo_loadout;
    float m_wander_clock = 0.f;
    florrbt::Vector2f m_network_target{};
    bool m_has_network_target = false;
    float m_target_refresh = 0.f;
};

std::unique_ptr<CMobBase> CreatePallidAggregate(CGameWorld& world, florrbt::Vector2f pos, ERarity rarity);
void CapturePallidEcho(CMobBase& aggregate, const CPlayerFlower& source);
void PopulatePallidTrial(CGameWorld& world, florrbt::Vector2f gate);

using TTermiteMoundEntryCallback = bool (*)(CMobBase& mound, CMobBase& entrant);
void SetTermiteMoundEntryCallback(TTermiteMoundEntryCallback callback);
// 半径和范围均为世界单位；没有合法点时返回空值，调用者必须跳过召唤。
std::optional<florrbt::Vector2f> FindEmergencePosition(CGameWorld& world, florrbt::Vector2f center,
                                                     float radius, float range,
                                                     EWorldPlane plane = EWorldPlane::Material);
void StartSummonEmergence(CMobBase& mob, float seconds = 1.f);
// 复用潜地交互规则，附加原地等待和出土表现；快照须保留此派生类型。
class CSummonEmergenceState final : public CDiggingState
{
  public:
    CSummonEmergenceState(CMobBase* owner, float seconds, ERarity rarity)
        : CDiggingState(owner, seconds, rarity) {}
    bool AffectsMovementTarget() const override { return true; }
    florrbt::Vector2f ModifyMovementTarget(const CMobBase& mob, const florrbt::Vector2f&) const override
    { return mob.Pos(); }
    void Tick(float dt) override;
};
std::unique_ptr<CMobBase> CreateDyingBandageBeetle(CGameWorld& world, florrbt::Vector2f pos,
                                                ERarity rarity, const SEntityHandle& owner, bool summoned = false);

enum class EExpansionMissileKind { Plain, Scorpion, Mantis, Wasp, Homing, Pearl, GhostPetal, TeleportMarker, MechaWasp, HelWasp };

// 普通导弹命中路径通过虚函数派发；额外飞行状态与导弹公共字段一起保存到热重载快照。
class CExpansionMissile final : public CMissile
{
  public:
    CExpansionMissile(CGameWorld* world, florrbt::Vector2f pos, float radius, florrbt::Vector2f direction,
                      float speed, float damage, float health, float lifetime, CEntity* owner,
                      EExpansionMissileKind kind, ERarity rarity);
    bool ApplyHit(CEntity* target) override;
    bool CanCollide() const override { return !IsAttachedToOwner() && m_kind != EExpansionMissileKind::TeleportMarker && CMissile::CanCollide(); }
    bool CollidesWithWalls() const override;
    void OnTickMotion(float dt) override;
    void CaptureExpansionSnapshot(CSnapshotWriter& writer) const;
    bool RestoreExpansionSnapshot(const CSnapshotReader& reader, std::string& error);
    void RemapTransferredReferences(TEntityHandleRemap mapping) noexcept override;
    EExpansionMissileKind Kind() const { return m_kind; }
    ERarity Rarity() const { return CEntity::GetRarity(); }
    void Recall() { m_returning = true; }
    void SetOrbitIndex(int index) { m_orbit_index = index; }
    void SetMountAngle(float angle) { m_mount_angle = angle; }
    void SetMountSlot(int slot) { m_mount_slot = std::clamp(slot, 0, 4); }
    int MountSlot() const { return m_mount_slot; }
    bool Launch(florrbt::Vector2f direction, float speed, float lifetime);
  protected:
    florrbt::Vector2f AttachedDirection(const CEntity& owner) const override;
    florrbt::Vector2f AttachedPositionOffset(const CEntity& owner) const override;
  private:
    EExpansionMissileKind m_kind;
    ERarity m_rarity;
    florrbt::Vector2f m_direction;
    float m_speed = 0.f;
    float m_flight_age = 0.f;
    float m_mount_angle = 0.f;
    int m_mount_slot = 0;
    bool m_returning = false;
    int m_orbit_index = 0;
    SEntityHandle m_target;
};

class CExpansionMob final : public CMultiSegmentHeadMob<SMobStats>, public ISkillCasterMob,
                            public IAttackableMob, public IHornetMob, public IMountedWorldEntrance
{
  public:
    using Base = CMultiSegmentHeadMob<SMobStats>;
    CExpansionMob(CGameWorld* world, florrbt::Vector2f pos, float radius, EMobType type,
                  ERarity rarity, const SMobStats& stats);
    void OnTickBegin(float dt) override;
    void CollectTickDependencies(std::vector<SEntityHandle>& output) const override;
    void OnTickActions(float dt) override;
    void OnTickMotion(float dt) override;
    void OnTickConstraints(float dt) override;
    void OnTakeDamage(float damage, CEntity* attacker, EDamageType type) override;
    void OnBeforeRemoved(EEntityRemovalReason reason) override;
    bool CanCollide() const override;
    bool IsCollisionPositionLocked() const override;
    bool CanPhysicallyCollideWith(const CEntity* other) const override;
    bool IsFacingLocked() const override;
    bool IsMovementControlledBySkill() const override;
    void MoveTowards(const florrbt::Vector2f& pos, float dt, float radius = -1.f) override;
    void MoveTowards(const florrbt::Vector2f& pos, float dt, float radius, float full_speed_distance) override;
    int GetSkillCount() const override;
    bool CanCastSkill(int index) const override;
    bool TryCastSkill(int index, CEntity* target) override;
    bool IsSkillBusy() const override;
    std::uint8_t GetWindupSkillId() const override;
    bool TryAttack(CEntity* target) override;
    bool TryAttackInDirection(florrbt::Vector2f direction) override;
    bool IsAttacking() const override { return m_attacking; }
    bool IsDefending() const override { return m_defending; }
    void SetAttacking(bool value) override;
    void SetDefending(bool value) override;
    bool TryCastMissileInDirection(florrbt::Vector2f direction) override;
    void SetMissileGenerationSuppressed(bool value, bool) override { m_missiles_suppressed = value; }
    bool RestoreSkillActions(const CSnapshotReader&, std::uint32_t, std::string&) override;
    CPickupController* GetPickupController() override { return &m_hornet_actions; }
    const CPickupController* GetPickupController() const override { return &m_hornet_actions; }
    void CaptureRuntimeSnapshot(CSnapshotWriter& writer) const override;
    bool RestoreRuntimeSnapshot(const CSnapshotReader&, std::uint32_t, std::string&) override;
    void CollectTransferDependencies(std::vector<SEntityHandle>& output) const override;
    void RemapTransferredReferences(TEntityHandleRemap mapping) noexcept override;
    void OnWorldTransferCommitted() override;
    void SetCombatTarget(CEntity* target);
    CEntity* CombatTarget() const;
    void SetHome(const SEntityHandle& owner) { m_home = owner; }
    CEntity* Home() const;
    bool IsRecoveringHealth() const { return m_healing; }
    bool IsBurrowed() const { return m_burrowed; }
    void SetBag(const SEntityHandle& bag) { m_bag = bag; }
    CEntity* Bag() const;
    void StartDying();
    void CreditChildDamage(const CMobBase& child);
    float Shield() const { return m_shield; }
    int NazarCharges() const { return m_nazar_charges; }
    float NazarGuardRemaining() const { return m_guard_timer; }
    void SetInitialSize(float scale);
    void OnMountedWorldClosed(const std::vector<SPlayerSessionRef>& participants, bool completed) override;
  private:
    void FinishAbility();
    float AttackFacing() const;
    void ApplyShotRecoil(florrbt::Vector2f direction);
    void FireVolley(florrbt::Vector2f direction, bool radial = false);
    void SpawnWeb(float radius);
    CMobBase* SpawnChild(EMobType type, ERarity rarity, bool rewards = false, bool dying = false);
    void TickSummons(float dt);
    void TickContacts(float dt);
    void TickMountedMissiles(float dt);
    void TickLeech(float dt);
    bool IsValidLeechGrabTarget(const CEntity* target) const;
    CMobBase* ResolveLeechGrabTarget() const;
    bool TryLeechGrab(CEntity* preferred);
    void HoldLeechGrab(CMobBase& target, float dt);
    void ReleaseLeechGrab();
    void TickElectricWebs(float dt);
    float HealAmount(float amount);
    bool m_attacking = false, m_defending = false, m_healing = false, m_burrowed = false;
    bool m_death_triggered = false, m_missiles_suppressed = false, m_burrow_activated = false;
    bool m_beam_requested = false;
    int m_phase = 0, m_ability = 0, m_shots = 0, m_spawn_remaining = 0, m_nazar_charges = 3;
    int m_burst_remaining = 0;
    float m_phase_timer = 0.f, m_cooldown = 0.f, m_special_cooldown = 12.f;
    float m_spawn_timer = 0.f, m_contact_timer = 0.f, m_burrow_timer = 6.f;
    float m_guard_timer = 0.f, m_nazar_reload = 0.f, m_shield = 0.f, m_wave = 0.f;
    float m_drain_timer = 0.f, m_entry_timer = 0.f;
    float m_mount_reload = 0.f;
    float m_recoil_timer = 0.f;
    florrbt::Vector2f m_aim{1.f, 0.f}, m_teleport_pos{};
    SEntityHandle m_target, m_home, m_latched, m_bag;
    std::vector<SEntityHandle> m_children, m_pearls;
    std::array<SEntityHandle, 5> m_mounted_missiles{};
    struct SElectricWeb { florrbt::Vector2f pos; float radius = 0.f, timer = 0.f; };
    std::vector<SElectricWeb> m_electric_webs;
    CHornetSkillActions m_hornet_actions;
};

class CExpansionBodyMob final : public CMultiSegmentBodyMob<SMobStats>
{
  public:
    using CMultiSegmentBodyMob::CMultiSegmentBodyMob;
    void OnTakeDamage(float damage, CEntity* attacker, EDamageType type) override;
    bool CanCollide() const override;
    bool CanPhysicallyCollideWith(const CEntity* other) const override;
    void OnTickActions(float dt) override;
    void OnBeforeRemoved(EEntityRemovalReason reason) override;
};
