#pragma once

#include "basic.h"

class CPhantomBandageBehavior final : public CBandageBehavior
{
  public:
    bool CountsForPetalLayout(const CPetal*) const override { return false; }
    SPetalStats GetPetalStats(ERarity rarity) const override;
    void OnPetalSpawned(CPetal* petal, ERarity, CFlower*) override;
};

class CPhantomFangBehavior final : public CPetalBehavior
{
  public:
    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }
    SPetalStats GetPetalStats(ERarity) const override;
    void OnTick(CPetal* petal, ERarity, CFlower* flower, float dt) override;
    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

class CPhantomGlassBehavior final : public CGlassBehavior
{
  public:
    bool IsOpen() const override { return false; }
    SPetalStats GetPetalStats(ERarity rarity) const override;
    void OnPetalHit(CPetal* petal, ERarity, CEntity* target, float& damage) override;
};

class CStingerBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return false; }

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

float BeetleEggReload(ERarity rarity);

float BrokenEggSummonedHealthMultiplier(ERarity rarity);

float BrokenEggSummonedDamageMultiplier(ERarity rarity);

void ApplySummonedStatMultipliers(CMobBase* summon, const CFlower* flower);

float BubbleReload(ERarity rarity);

class CSummonEggBehavior : public CPetalBehavior
{
  public:
    explicit CSummonEggBehavior(EMobType summon_type) : m_summon_type(summon_type) {}

    bool IsOpen() const override { return true; }

    bool CountsForPetalLayout(const CPetal* owner) const override;

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override = 0;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}

    void OnPetalSpawned(CPetal* owner, ERarity rarity, CFlower* flower) override;

    void OnPetalCleared(CPetal* owner, ERarity, CFlower* flower) override;

    void OnPetalDestroyed(CPetal* owner, ERarity rarity, CFlower* flower) override;

    bool ShouldReloadAfterPetalDestroyed(CPetal* owner) const override;

  private:
    EMobType ResolveSummonType(CFlower* flower) const;

    static ERarity LowerSummonRarity(ERarity rarity);

    EMobType m_summon_type = EMobType::None;
};

class CAntEggBehavior : public CSummonEggBehavior
{
  public:
    CAntEggBehavior() : CSummonEggBehavior(EMobType::SummonedSoldierAnt) {}

    SPetalStats GetPetalStats(ERarity rarity) const override;
};

class CBeetleEggBehavior : public CSummonEggBehavior
{
  public:
    CBeetleEggBehavior() : CSummonEggBehavior(EMobType::SummonedBeetle) {}

    SPetalStats GetPetalStats(ERarity rarity) const override;
};

float LinkerChainLength(ERarity rarity);

float LinkerMass(ERarity rarity);

class CLinkerBehavior final : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    bool CountsForPetalLayout(const CPetal* raw_owner) const override;

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* raw_owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal* raw_owner, ERarity, CFlower*) override;

    void OnPetalCleared(CPetal* raw_owner, ERarity, CFlower* flower) override;

    void OnPetalDestroyed(CPetal* raw_owner, ERarity, CFlower* flower) override;

    bool ShouldReloadAfterPetalDestroyed(CPetal* raw_owner) const override;

    void OnPetalHit(CPetal* raw_owner, ERarity rarity, CEntity* target, float& damage) override;
};

class CBrokenEggBehavior : public CPetalBehavior
{
  public:
    EPetalBonusMode GetBonusMode() const override { return EPetalBonusMode::PreloadKeepsBonus; }

    SFlowerStats GetStats(ERarity rarity) const override;

    SPetalStats GetPetalStats(ERarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

float SignedAngleBetween(florrbt::Vector2f base, florrbt::Vector2f target);

CEntity* FindMissileLaunchTarget(CMissilePetal* missile, CFlower* flower, florrbt::Vector2f launch_direction);

class CCogwheelBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    SFlowerStats GetStats(ERarity) const override;

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

class CDustBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return m_is_open; }

    SFlowerStats GetStats(ERarity rarity) const override;

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}

  private:
    bool m_is_open = false;
};

class CGoldenLeafBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }
    EPetalBonusMode GetBonusMode() const override { return EPetalBonusMode::ReloadKeepsBonus; }

    SFlowerStats GetStats(ERarity rarity) const override;

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

class CLeafBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }
    EPetalBonusMode GetBonusMode() const override { return EPetalBonusMode::ReloadKeepsBonus; }

    SFlowerStats GetStats(ERarity rarity) const override;

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

class CYuccaBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }
    EPetalBonusMode GetBonusMode() const override { return EPetalBonusMode::ReloadKeepsBonus; }

    SFlowerStats GetStats(ERarity rarity) const override;

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

// Magnet 仅在加载完成后增加吸收范围，按稀有度线性增长。
float MagnetAbsorbBonus(ERarity rarity);

class CMagnetBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }
    EPetalBonusMode GetBonusMode() const override { return EPetalBonusMode::AliveOnly; }

    SFlowerStats GetStats(ERarity rarity) const override;

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

int WhiteFungusPetalExtraHits(ERarity rarity);

class CFungusBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }
    EPetalBonusMode GetBonusMode() const override { return EPetalBonusMode::ReloadKeepsBonus; }

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

class CWhiteFungusBehavior final : public CFungusBehavior
{
  public:
    SFlowerStats GetStats(ERarity rarity) const override;

    SPetalStats GetPetalStats(ERarity rarity) const override;
};

class CBlackFungusBehavior final : public CFungusBehavior
{
  public:
    SFlowerStats GetStats(ERarity rarity) const override;

    SPetalStats GetPetalStats(ERarity rarity) const override;
};

float RoseMedicineScale(ERarity rarity);

float GetMobMaxHealth(const CMobBase* mob);

bool NeedsMobHealing(const CMobBase* mob);

enum class EMedicRecoveryNeed
{
    None,
    Shield,
    Health,
};

EMedicRecoveryNeed MedicRecoveryNeed(const CMobBase* mob);

float HealingReceivedMultiplier(const CMobBase* mob);

void ApplyHealing(CMobBase* mob, float amount);

void HealMob(CMobBase* mob, float amount);

class CBroccoliBehavior final : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

bool RoseCanHealTarget(const CPetal* owner, const CFlower* flower, const CEntity* entity,
                              EMedicRecoveryNeed required_need);

float YggdrasilChannelTime(ERarity rarity);

class CYggdrasilBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    static bool IsValidCorpse(const CPetal* owner, const CFlower* flower, const CEntity* entity);

    static CEntity* FindCorpse(CPetal* owner, CFlower* flower);

    void OnTick(CPetal* raw_owner, ERarity rarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal* owner, ERarity, CFlower*) override;
};

CEntity* RoseFindTarget(CPetal* owner, CFlower* flower);

class CRoseBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* raw_owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal* owner, ERarity, CFlower*) override { ResetAttractionMotion(owner); }
    void OnPetalDestroyed(CPetal* owner, ERarity, CFlower*) override;

    void OnPetalHit(CPetal* owner, ERarity, CEntity* target, float& damage) override;
};

class CDahliaBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return false; }

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* raw_owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal* owner, ERarity, CFlower*) override { ResetAttractionMotion(owner); }
    void OnPetalDestroyed(CPetal* owner, ERarity, CFlower*) override;

    void OnPetalHit(CPetal* owner, ERarity, CEntity* target, float& damage) override;
};
