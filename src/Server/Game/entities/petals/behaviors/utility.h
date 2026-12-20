#pragma once

#include "combat.h"

class CCompassBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* raw_owner, ERarity rarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

float RelicHealthBonus(ERarity rarity);

float RelicPsionicZoneRadius(ERarity rarity);

class CRelicBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    SFlowerStats GetStats(ERarity rarity) const override;

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity rarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal* owner, ERarity rarity, CFlower* flower) override;
    void OnPetalCleared(CPetal* owner, ERarity, CFlower* flower) override { DestroyPsionicZone(owner, flower); }
    void OnPetalDestroyed(CPetal* owner, ERarity, CFlower* flower) override { DestroyPsionicZone(owner, flower); }

  private:
    void RefreshPsionicZone(CPetal* owner, ERarity rarity, CFlower* flower) const;

    void DestroyPsionicZone(CPetal* owner, CFlower* flower) const;
};

class CAmuletBehavior final : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    SFlowerStats GetStats(ERarity rarity) const override;

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

class CPlankBehavior final : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float) override;

    void OnPetalHit(CPetal*, ERarity, CEntity* target, float& damage) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

class CTomatoBehavior final : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal* owner, ERarity, CFlower*) override;
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

class CHallucinogenicMushroomBehavior final : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}

    void OnPetalHit(CPetal* owner, ERarity rarity, CEntity* target, float&) override;
};

class CYinYangBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }
    EPetalBonusMode GetBonusMode() const override { return EPetalBonusMode::PreloadKeepsBonus; }

    SFlowerStats GetStats(ERarity) const override;

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

float MagicAttributeScale(ERarity rarity);

float MagicDoublingScale(float common_value, ERarity rarity);

float MagicManaCost(float common_cost, ERarity rarity);

float MagicBaseManaCapacity(ERarity rarity);

float OrbManaRestore(ERarity rarity);

bool IsBaseManaProvider(EPetalType type);

// Orb 与 Magic Leaf 共用基础法力池，取最高档提供者而不重复相加；Magic Cactus 独立叠加。
bool IsSelectedBaseManaProviderSlot(const CPetalSlot* slot, const CFlower* flower);

float MagicEyeDamagePerMana(ERarity rarity);

class COrbBehavior final : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }
    EPetalBonusMode GetBonusMode() const override { return EPetalBonusMode::PreloadKeepsBonus; }

    SFlowerStats GetStats(ERarity rarity) const override;

    SFlowerStats GetStatsForSlot(ERarity rarity, const CPetalSlot* slot, const CFlower* flower) const override;

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* raw_owner, ERarity rarity, CFlower* flower, float dt) override;

    void OnPetalHit(CPetal* owner, ERarity rarity, CEntity* target, float& damage) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal* owner, ERarity, CFlower*) override;
    void OnPetalDestroyed(CPetal* owner, ERarity, CFlower*) override;
};

class CMagicLeafBehavior final : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }
    EPetalBonusMode GetBonusMode() const override { return EPetalBonusMode::PreloadKeepsBonus; }
    SFlowerStats GetStats(ERarity rarity) const override;
    SFlowerStats GetStatsForSlot(ERarity rarity, const CPetalSlot* slot, const CFlower* flower) const override;
    SPetalStats GetPetalStats(ERarity rarity) const override;
    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;
    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

class CMagicStingerBehavior final : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return false; }
    float GetSpawnManaCost(ERarity rarity) const override { return MagicManaCost(10.f, rarity); }
    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }
    SPetalStats GetPetalStats(ERarity rarity) const override;
    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;
    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

class CMagicMissileBehavior final : public CMissileBehavior
{
  public:
    float GetSpawnManaCost(ERarity rarity) const override { return MagicManaCost(5.4f, rarity); }
    SPetalStats GetPetalStats(ERarity rarity) const override;
};

class CMagicEyeBehavior final : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }
    bool CountsForPetalLayout(const CPetal*) const override { return false; }
    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }
    SPetalStats GetPetalStats(ERarity) const override;
    void OnTick(CPetal* raw_owner, ERarity rarity, CFlower* flower, float dt) override;
    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal* raw_owner, ERarity, CFlower* flower) override;
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

class CMagicBubbleBehavior final : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }
    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }
    SPetalStats GetPetalStats(ERarity rarity) const override;
    void OnTick(CPetal* owner, ERarity rarity, CFlower* flower, float) override;
    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

class CMagicLightningBehavior final : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }
    float GetSpawnManaCost(ERarity rarity) const override;
    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }
    SPetalStats GetPetalStats(ERarity rarity) const override;
    void OnTick(CPetal* owner, ERarity rarity, CFlower* flower, float dt) override;
    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

class CMagicCactusBehavior final : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }
    EPetalBonusMode GetBonusMode() const override { return EPetalBonusMode::PreloadKeepsBonus; }
    SFlowerStats GetStats(ERarity rarity) const override;
    SPetalStats GetPetalStats(ERarity rarity) const override;
    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;
    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};
