#pragma once

#include "../petal_helpers.h"

class CWingBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    std::optional<florrbt::Vector2f> GetSlotMotionTarget(CPetal* owner, CFlower* flower,
                                                          float time_offset) const override;

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};


class CTriangleBehavior : public CPetalBehavior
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

class CSawbladeBehavior : public CPetalBehavior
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

float FragmentValue(ERarity rarity);

class CFragmentBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }
    EDamageType GetPetalDamageType(const CPetal* owner) const override;

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

const CPetalPrototype* MimicTargetPrototype(int slot_index, const CFlower* flower);

const CPetalPrototype* MimicTargetPrototype(CPetal* owner, CFlower* flower);

const CPetalPrototype* MimicTargetPrototype(const CPetalSlot* slot, const CFlower* flower);

class CMimicBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    SFlowerStats GetStatsForSlot(ERarity rarity, const CPetalSlot* slot, const CFlower* flower) const override;

    SPetalStats GetSlotPetalStats(ERarity rarity, const CPetalSlot* slot, const CFlower* flower) const override;

    const CPetalPrototype* GetRuntimeSlotPrototype(ERarity, const CPetalSlot* slot,
                                                      const CFlower* flower) const override;

    EPetalBonusMode GetSlotBonusMode(ERarity, const CPetalSlot* slot, const CFlower* flower) const override;

    void OnTick(CPetal* owner, ERarity rarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal* owner, ERarity rarity, CFlower* flower, float& dmg, EDamageType damage_type,
                            CEntity* attacker) override;

    void OnPetalHit(CPetal* owner, ERarity rarity, CEntity* target, float& damage) override;

    void OnPetalSpawned(CPetal* owner, ERarity rarity, CFlower* flower) override;

    void OnPetalCleared(CPetal* owner, ERarity rarity, CFlower* flower) override;

    void OnPetalDestroyed(CPetal* owner, ERarity rarity, CFlower* flower) override;

    bool ShouldReloadAfterPetalDestroyed(CPetal* owner) const override;

  private:
    static void ApplyMimicStats(CPetal* owner, ERarity rarity, const CPetalPrototype* proto, CFlower* flower);
};

class CIrisBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}

    void OnPetalHit(CPetal* owner, ERarity rarity, CEntity* target, float& damage) override;

    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};
class CLentilBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }
    EPetalBonusMode GetBonusMode() const override { return EPetalBonusMode::PreloadKeepsBonus; }

    SFlowerStats GetStats(ERarity rarity) const override;

    SPetalStats GetPetalStats(ERarity rarity) const override;

    static CEntity* LentilFindTarget(CPetal* owner, CFlower* flower);

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};
float MoonVisibleRadius(ERarity rarity);

class CMoonBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    std::optional<florrbt::Vector2f> GetSlotMotionTarget(CPetal* owner, CFlower*, float time_offset) const override;

    void StepSlotMotionPrediction(CPetal* owner, CFlower* flower, float dt) const override;

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal*, ERarity, CFlower*, float) override {}

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};
class CNullificationBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity) const override;

    void OnTick(CPetal*, ERarity, CFlower*, float) override {}
    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};
class CPincerBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}

    void OnPetalHit(CPetal* owner, ERarity rarity, CEntity* target, float&) override;

    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

int DandelionCopy(ERarity rarity);

class CDandelionBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}

    void OnPetalHit(CPetal*, ERarity rarity, CEntity* target, float&) override;
};

class CMissileBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}

    void OnPetalHit(CPetal* owner, ERarity, CEntity*, float& damage) override;

    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

class CTrapperBehavior final : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    std::optional<florrbt::Vector2f> GetSlotMotionTarget(CPetal* owner, CFlower* flower,
                                                          float time_offset) const override;

    void StepSlotMotionPrediction(CPetal* owner, CFlower* flower, float dt) const override;

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity rarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}

    void OnPetalSpawned(CPetal* owner, ERarity, CFlower*) override;

    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

class CCarrotBehavior : public CMissileBehavior
{
  public:
    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnPetalHit(CPetal* owner, ERarity, CEntity*, float& damage) override;
};

florrbt::Vector2f GetPetalThrowDirection(CPetal* owner, CFlower* flower);

float WebRadius(ERarity rarity);

float WebSameRaritySoldierAntMass(ERarity rarity);

float WebDesiredSpeedMultiplier(ERarity rarity);

void SpawnPetalWebZone(CPetal* owner, ERarity rarity, CFlower* flower);

class CWebBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}

    void OnPetalDestroyed(CPetal* owner, ERarity rarity, CFlower* flower) override;

    void OnPetalHit(CPetal*, ERarity, CEntity*, float&) override {}
};

class CPollenBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}

    void OnPetalHit(CPetal* owner, ERarity, CEntity*, float&) override;
};

class CHoneyBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}

    void OnPetalHit(CPetal* owner, ERarity, CEntity*, float& damage) override;
};

// 信息素沿 Honey 式轨迹投掷且穿过所有碰撞，停止时报告给按团队和槽位绑定的分组。
class CEouPheromoneBehavior : public CHoneyBehavior
{
  public:
    SPetalStats GetPetalStats(ERarity rarity) const override;

    // 攻击投掷设置分组目标，防御投掷在落点建造或删除格子。
    void OnTick(CPetal* owner, ERarity, CFlower* flower, float dt) override;

    void OnPetalHit(CPetal*, ERarity, CEntity*, float& damage) override;

    void OnPetalSpawned(CPetal* owner, ERarity, CFlower* flower) override;
};

class CWaxBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower*, float) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal* owner, ERarity, CFlower* flower) override;
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}

    void OnPetalHit(CPetal*, ERarity, CEntity*, float& damage) override { damage = 0.f; }
};

float ShovelPreload(ERarity rarity);

class CShovelBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return true; }

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
    void OnPetalHit(CPetal*, ERarity, CEntity*, float& damage) override { damage = 0.f; }
};

class COrangeBehavior : public CPetalBehavior
{
  public:
    bool IsOpen() const override { return false; }

    SFlowerStats GetStats(ERarity) const override { return EmptyFlowerStats(); }

    SPetalStats GetPetalStats(ERarity rarity) const override;

    void OnTick(CPetal* owner, ERarity, CFlower* flower, float) override;

    void OnFlowerTakeDamage(CPetal*, ERarity, CFlower*, float&, EDamageType, CEntity*) override {}
    void OnPetalSpawned(CPetal*, ERarity, CFlower*) override {}
    void OnPetalDestroyed(CPetal*, ERarity, CFlower*) override {}
};

bool CompassCanPoint(ERarity rarity);

float CompassMobWait(ERarity rarity);

int CompassMobPriority(ERarity rarity);

bool IsCompassMagnetPetal(const CEntity* entity, const CCompassPetal* owner, const CFlower* flower);

CEntity* FindCompassMagnet(CCompassPetal* owner, CFlower* flower);

CEntity* FindCompassMob(CCompassPetal* owner, CFlower* flower);

void CompassPointAt(CCompassPetal* owner, const CEntity* target);
