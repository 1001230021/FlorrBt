#pragma once
#include "flower.h"
#include "ghost_perception.h"

class CGhostFlower final : public CFlower
{
  public:
    using stats_type = SFlowerStats;
    CGhostFlower(CGameWorld* world, florrbt::Vector2f pos, float radius, EMobType type,
                 ERarity rarity, const SFlowerStats& stats);
    void OnTickBegin(float dt) override;
    void SetAttacking(bool value) override;
    void SetDefending(bool value) override;
    void OnTakeDamage(float damage, CEntity* attacker, EDamageType type) override;
    bool CanDealDamageTo(const CEntity& target) const override { return CanPerceiveGhost(&target, GetRarity()); }
    std::uint32_t RuntimeSnapshotVersion() const override { return 2; }
    bool NeedsLegacyInventoryMigration() const { return m_legacy_inventory_layout; }
    void MarkLegacySnapshotLayout() { m_legacy_inventory_layout = true; }
    bool CanPhysicallyCollideWith(const CEntity*) const override { return false; }
    float WallCollisionRadius() const override { return std::max(0.f, Radius()); }
  private:
    void SyncPresentation();
    bool m_legacy_inventory_layout = false;
};

const CGhostFlower* FindGhostOwner(const CEntity* entity);
