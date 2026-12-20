#pragma once
#include "../../Shared/gameplay_types.h"
#include "../../Shared/rarity.h"
#include "../../Shared/math_types.h"
#include "../../Shared/terrain_rules.h"
#include "../../Shared/source_effects.h"
#include "../../Shared/entity_presentation.h"
#include "detachment.h"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <span>
#include <utility>
#include <vector>

class CGameWorld;
class CGameContext;

// 实体 ID 可复用，必须用代数区分生命周期，并用世界实例身份隔离房间。
// 仅旧快照允许缺少世界代数，此时只能在调用方所属世界解析。
struct SEntityHandle
{
    int id = -1;
    std::uint64_t generation = 0;
    std::uint32_t world_id = 0;
    std::uint64_t world_instance_generation = 0;

    bool IsValid() const { return id >= 0 && generation != 0; }
    bool HasWorldIdentity() const { return world_instance_generation != 0; }

    // 旧句柄恢复到当前世界后可按 ID 与代数比较；完整句柄还必须匹配世界身份。
    bool RefersTo(const SEntityHandle& other) const
    {
        if (!IsValid() || !other.IsValid() || id != other.id || generation != other.generation) return false;
        if (!HasWorldIdentity() || !other.HasWorldIdentity()) return true;
        return world_id == other.world_id && world_instance_generation == other.world_instance_generation;
    }

    bool operator==(const SEntityHandle& other) const
    {
        return id == other.id && generation == other.generation && world_id == other.world_id &&
               world_instance_generation == other.world_instance_generation;
    }
};

struct SEntityHandleHash
{
    std::size_t operator()(const SEntityHandle& value) const noexcept
    {
        std::size_t seed = std::hash<int>{}(value.id);
        seed ^= std::hash<std::uint64_t>{}(value.generation) + 0x9e3779b9U + (seed << 6U) + (seed >> 2U);
        seed ^= std::hash<std::uint32_t>{}(value.world_id) + 0x9e3779b9U + (seed << 6U) + (seed >> 2U);
        seed ^= std::hash<std::uint64_t>{}(value.world_instance_generation) + 0x9e3779b9U + (seed << 6U) +
                (seed >> 2U);
        return seed;
    }
};

using TEntityHandleRemap = std::span<const std::pair<SEntityHandle, SEntityHandle>>;
inline SEntityHandle RemapTransferredHandle(const SEntityHandle& handle, TEntityHandleRemap mapping) noexcept
{
    for (const auto& [before, after] : mapping) if (handle.RefersTo(before)) return after;
    return {};
}

enum class EEntityTag : std::uint32_t
{
    ClearOwnedEntitiesOnDestroy = 1u << 0,
    ClearOwnedSummonsOnDestroy = 1u << 1,
    NoDefeatRewards = 1u << 2,
    FireflySkillSummon = 1u << 3,
};

enum class EEntityRemovalReason : std::uint8_t
{
    Despawned,
    Defeated,
    Expired,
    Consumed,
    Transformed,
    Replaced,
    OwnerRemoved,
};

enum class EEntityTickMode : std::uint8_t
{
    Default,
    Always,
    PlayerVisible,
};

// Expensive 只是实体上的修饰标记：实体始终持有一个用于全部计算的真实品质。
struct SEntityRarity
{
    ERarity actual = ERarity::Null;
    bool expensive = false;
};

inline SEntityRarity ResolveEntityRarity(ERarity requested, ERarity actual_if_expensive = ERarity::Common)
{
    if (requested == ERarity::Expensive)
        return {actual_if_expensive == ERarity::Expensive ? ERarity::Common : actual_if_expensive, true};
    return {requested, false};
}

class CEntity
{
  public:
    CEntity(CGameWorld* pworld, float x, float y, float r, SEntityTypeInfo entity_type,
            ERarity requested_rarity = ERarity::Null)
        : m_p_game_world(pworld), m_entity_type(entity_type), m_pos(x, y), m_prev_pos(x, y), m_radius(r)
    {
        InitializeRarity(requested_rarity);
    }
    virtual ~CEntity() = default;

    // 实际品质：所有数值、内容表、掉落与图鉴都使用它；永远是真实品质而不是 Expensive。
    virtual ERarity GetRarity() const { return m_rarity; }
    ERarity Rarity() const { return m_rarity; }
    bool IsExpensive() const { return m_expensive; }
    // 线上展示品质：Expensive 实体仍然按 Expensive 发给客户端。
    ERarity NetworkRarity() const { return m_expensive ? ERarity::Expensive : m_rarity; }

    // 创建时赋值，不触发重建回调。
    void InitializeRarity(ERarity requested)
    {
        const SEntityRarity resolved = ResolveEntityRarity(requested);
        m_rarity = resolved.actual;
        m_expensive = resolved.expensive;
    }

    // 生命周期中修改品质；派生类通过 OnRarityChanged 重建属性。
    void SetRarity(ERarity requested)
    {
        const SEntityRarity resolved = ResolveEntityRarity(requested);
        if (resolved.actual == m_rarity && resolved.expensive == m_expensive) return;
        const ERarity previous = m_rarity;
        m_rarity = resolved.actual;
        m_expensive = resolved.expensive;
        OnRarityChanged(previous, m_rarity);
    }

    // 显式指定 Expensive 的实际品质（运行时使用），并保留 Expensive 标记。
    void SetExpensiveRarity(ERarity actual)
    {
        if (actual == ERarity::Expensive || actual == ERarity::Null) actual = ERarity::Common;
        if (actual == m_rarity && m_expensive) return;
        const ERarity previous = m_rarity;
        m_rarity = actual;
        m_expensive = true;
        OnRarityChanged(previous, m_rarity);
    }

    void MarkExpensive(bool expensive = true) { m_expensive = expensive; }

    CGameWorld* GameWorld() const { return m_p_game_world; }
    // Legacy plane IDs are accepted when loading older saves. Gameplay has one world layer.
    EWorldPlane Plane() const { return EWorldPlane::Material; }
    const SDetachmentState& Detachment() const { return m_detachment; }
    bool SharesPlane(const CEntity& other) const { return GameWorld() == other.GameWorld() && Plane() == other.Plane(); }
    void RestorePlaneState(EWorldPlane plane, SDetachmentState state);
    bool SetDetachmentValue(float value);
    bool ApplyDetachmentDelta(float delta);
    double TransferDetachment(double delta);
    float RefundDetachment(float amount);
    bool CanSpendDetachment(float amount) const;
    bool TrySpendDetachment(float amount);
    bool TryLockDetachment(float seconds, int slot = -1, std::uint64_t slot_epoch = 0,
                           ERarity rarity = ERarity::Null);
    float DetachmentThreshold() const;
    SEntityHandle GetHandle() const;
    CGameContext* GameContext();

    const SEntityTypeInfo& GetEntityTypeInfo() const { return m_entity_type; }
    EEntityType GetEntityType() const { return m_entity_type.family; }
    EProjectileType GetProjectileType() const { return m_entity_type.projectile; }
    std::uint8_t GetNetworkType() const { return m_entity_type.network_type; }
    bool IsEntityType(EEntityType type) const { return m_entity_type.Is(type); }
    bool IsProjectileType(EProjectileType type) const { return m_entity_type.Is(type); }

    florrbt::Vector2f& Pos() { return m_pos; }
    const florrbt::Vector2f& Pos() const { return m_pos; }
    florrbt::Vector2f& PrevPos() { return m_prev_pos; }
    const florrbt::Vector2f& PrevPos() const { return m_prev_pos; }
    float& Radius() { return m_radius; }
    const float& Radius() const { return m_radius; }
    bool& SkipWorldTick() { return m_skip_world_tick; }
    const bool& SkipWorldTick() const { return m_skip_world_tick; }
    bool& AllowSkipTick() { return m_allow_skip_tick; }
    const bool& AllowSkipTick() const { return m_allow_skip_tick; }
    EEntityTickMode& TickMode() { return m_tick_mode; }
    const EEntityTickMode& TickMode() const { return m_tick_mode; }
    int Id() const { return m_id; }
    std::uint64_t Generation() const { return m_generation; }
    size_t& LiveIndex() { return m_live_index; }
    const size_t& LiveIndex() const { return m_live_index; }
    size_t& CleanupIndex() { return m_cleanup_index; }
    const size_t& CleanupIndex() const { return m_cleanup_index; }
    size_t& AlwaysTickIndex() { return m_always_tick_index; }
    const size_t& AlwaysTickIndex() const { return m_always_tick_index; }
    size_t& ConditionalTickIndex() { return m_conditional_tick_index; }
    const size_t& ConditionalTickIndex() const { return m_conditional_tick_index; }
    size_t& LargeSpatialIndex() { return m_large_spatial_index; }
    const size_t& LargeSpatialIndex() const { return m_large_spatial_index; }
    std::uint64_t& ActiveTickMarker() { return m_active_tick_marker; }
    const std::uint64_t& ActiveTickMarker() const { return m_active_tick_marker; }
    std::uint64_t BirthTickMarker() const { return m_birth_tick_marker; }
    bool FrameUsesWorldTick() const { return m_frame_world_tick; }
    std::uint64_t& CollisionSyncMarker() { return m_collision_sync_marker; }
    const std::uint64_t& CollisionSyncMarker() const { return m_collision_sync_marker; }
    bool& IsMarkedForDes() { return m_is_marked_for_des; }
    const bool& IsMarkedForDes() const { return m_is_marked_for_des; }
    std::uint32_t& Tags() { return m_tags; }
    const std::uint32_t& Tags() const { return m_tags; }
    const int& Team() const { return m_team.Value(); }
    int BaseTeam() const { return m_team.Base(); }
    void SetTeam(int team) { m_team.SetBase(team); }
    void SetTeamOverride(std::uint64_t source, int team, int priority) { m_team.SetSource(source, team, priority); }
    virtual void RevokeStateEffects(std::uint64_t source) { m_team.RemoveSource(source); }
    void SetTickHorizon(float value) { m_tick_horizon = value; }
    float& TickHorizon() { return m_tick_horizon; }
    float& Mass() { return m_mass; }
    const float& Mass() const { return m_mass; }
    float& Health() { return m_health; }
    const float& Health() const { return m_health; }
    float& Mana() { return m_mana; }
    const float& Mana() const { return m_mana; }
    float& FacingAngle() { return m_facing_angle; }
    const float& FacingAngle() const { return m_facing_angle; }
    bool& HasFacing() { return m_has_facing; }
    const bool& HasFacing() const { return m_has_facing; }
    const SEntityPresentation& Presentation() const { return m_presentation; }
    void BeginPresentation(EEntityAnimation action, float duration, float aim_angle = 0.f, std::uint8_t variant = 0)
    { m_presentation.Begin(action, duration, aim_angle, variant); }
    void SetPresentationAimAngle(float angle)
    { if(std::isfinite(angle))m_presentation.aim_angle=std::remainder(angle,2.f*game_config::pi); }
    bool RestorePresentation(const SEntityPresentation& state)
    { if (!state.IsValid()) return false; m_presentation = state; return true; }
    SEntityStats& EntityStats() { return m_entity_stats; }
    const SEntityStats& EntityStats() const { return m_entity_stats; }

    enum class ETickPhase : std::uint8_t { Begin, Intent, Forces, Motion, Constraints, Environment, Actions, Requests, Effects };
    // 单体驱动与世界分阶段驱动共用入口，派生实体不能再次串联完整 Tick。
    virtual void Tick(float dt) final;
    void TickPhase(ETickPhase phase, float dt);
    virtual void OnTickBegin(float) {}
    virtual void OnTickIntent(float) {}
    virtual void OnTickForces(float) {}
    virtual void OnTickMotion(float) {}
    virtual void OnTickConstraints(float) {}
    virtual void OnTickEnvironment(float) {}
    virtual void OnTickActions(float) {}
    virtual void OnTickActionRequests(float) {}
    virtual void OnTickEffects(float) {}

    bool IsCollision(const CEntity& other) const;
    virtual void TakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type) final;
    virtual bool CanDealDamageTo(const CEntity&) const { return true; }
    virtual void OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type);
    void OnCollision(CEntity* other);
    virtual const SEntityStats& GetEntityStats() const { return m_entity_stats; }
    virtual bool IsDead() const { return m_health <= 0.f; }
    virtual bool CanCollide() const { return !IsDead(); }
    virtual bool CanPhysicallyCollideWith(const CEntity* other) const { return other != nullptr; }
    virtual bool IsCollisionPositionLocked() const { return false; }
    virtual bool CollidesWithWalls() const { return true; }
    virtual EWallQuery WallCollisionMask() const { return EWallQuery::All; }
    virtual float WallCollisionRadius() const { return m_radius; }
    virtual float TickHorizon() const { return m_tick_horizon; }
    virtual bool IsVisible() const { return !IsDead(); }
    virtual void OnBeforeRemoved(EEntityRemovalReason) {}
    virtual void CollectTransferDependencies(std::vector<SEntityHandle>&) const {}
    // 结构依赖默认与宿主同帧活跃；拥有额外槽位部件的实体可扩展此列表。
    virtual void CollectTickDependencies(std::vector<SEntityHandle>& output) const { CollectTransferDependencies(output); }
    virtual void RemapTransferredReferences(TEntityHandleRemap) noexcept {}
    virtual void OnWorldTransferCommitted() {}
    void MarkForDestroy(EEntityRemovalReason reason = EEntityRemovalReason::Despawned);
    void CancelDestroy();
    void NotifyDefeatOnce();
    const SEntityHandle& LastDamageSource() const { return m_last_damage_source; }
    bool DefeatNotified() const { return m_defeat_notified; }
    void RestoreDamageAttribution(SEntityHandle source, bool notified)
    { m_last_damage_source = source; m_defeat_notified = notified; }
    EEntityRemovalReason RemovalReason() const { return m_removal_reason; }

    bool HasTag(EEntityTag tag) const { return (Tags() & static_cast<std::uint32_t>(tag)) != 0; }
    void AddTag(EEntityTag tag) { Tags() |= static_cast<std::uint32_t>(tag); }
    void RemoveTag(EEntityTag tag) { Tags() &= ~static_cast<std::uint32_t>(tag); }

  protected:
    void SetNetworkType(std::uint8_t network_type) { m_entity_type.network_type = network_type; }
    // 派生类在品质变化后重建自身属性；默认忽略。
    virtual void OnRarityChanged(ERarity, ERarity) {}

  private:
    friend class CGameWorld;
    friend class CWorldTransfer;

    void SetGameWorld(CGameWorld* world) { m_p_game_world = world; }
    void SetIdentity(int id, std::uint64_t generation)
    {
        m_id = id;
        m_generation = generation;
    }

    CGameWorld* m_p_game_world = nullptr;
    SDetachmentState m_detachment;
    SEntityTypeInfo m_entity_type;
    SEntityPresentation m_presentation;
    SEntityHandle m_last_damage_source;
    bool m_defeat_notified = false;
    EEntityRemovalReason m_removal_reason = EEntityRemovalReason::Despawned;

    florrbt::Vector2f m_pos;
    florrbt::Vector2f m_prev_pos;
    float m_radius = 0.f;

    bool m_skip_world_tick = false;
    bool m_allow_skip_tick = false;
    EEntityTickMode m_tick_mode = EEntityTickMode::Default;
    float m_tick_horizon = 0.f;

    int m_id = -1;
    std::uint64_t m_generation = 0;
    size_t m_live_index = (std::numeric_limits<size_t>::max)();
    size_t m_cleanup_index = (std::numeric_limits<size_t>::max)();
    size_t m_always_tick_index = (std::numeric_limits<size_t>::max)();
    size_t m_conditional_tick_index = (std::numeric_limits<size_t>::max)();
    size_t m_large_spatial_index = (std::numeric_limits<size_t>::max)();
    std::uint64_t m_active_tick_marker = 0;
    std::uint64_t m_birth_tick_marker = 0;
    bool m_frame_world_tick = true;
    std::uint64_t m_collision_sync_marker = 0;
    bool m_is_marked_for_des = false;
    std::uint32_t m_tags = 0;

    CSourcedValue<int> m_team;
    float m_mass = 0.f;
    float m_health = 1.f;
    float m_mana = 0.f;
    float m_facing_angle = 0.f;
    bool m_has_facing = false;
    SEntityStats m_entity_stats;
    ERarity m_rarity = ERarity::Null;
    bool m_expensive = false;
};

bool CanDealDamageToTarget(const CEntity* source, const CEntity* target);
