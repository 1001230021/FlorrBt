#pragma once
#include "../../../Shared/gameplay_types.h"
#include "../../../Shared/math_types.h"
#include "../entities/flower.h"
#include "../state.h"
#include <array>
#include <cstdint>

class CPoisonState : public CState
{
  public:
    CPoisonState(CMobBase* owner, float timer, float basic_dmg, ERarity rarity, CEntity* applier);
    bool PrepareAttachment(CMobBase& owner) override;

    void Tick(float dt) override;
    std::optional<SStateContinuousEffect> CaptureContinuousEffect() const override
    {
        if (!m_is_valid) return std::nullopt;
        return SStateContinuousEffect{m_basic_dmg, EDamageType::Poison, m_applier_ref};
    }

    bool IsValid() const { return m_is_valid; }
    float GetBasicDmg() const { return m_basic_dmg; }
    const SEntityHandle& GetApplierRef() const { return m_applier_ref; }
    void RemapTransferredReferences(TEntityHandleRemap mapping) noexcept override
    { m_applier_ref = RemapTransferredHandle(m_applier_ref, mapping); }
    // 内部只保存完整句柄，旧访问器仅供兼容读取。
    int GetApplierId() const { return m_applier_ref.id; }
    std::uint64_t GetApplierGeneration() const { return m_applier_ref.generation; }

  private:
    float m_basic_dmg = 0.f;
    SEntityHandle m_applier_ref;
    bool m_is_valid = false;
};

class CBanSlotState : public CState
{
  public:
    CBanSlotState(CMobBase* owner, float timer, int slot, ERarity rarity);
    void OnAttached(CMobBase& owner) override;
    void Tick(float dt) override;
    int GetSlotIndex() const { return m_slot_index; }

  private:
    int m_slot_index = -1;
};

class CPincerSpeedReduceState : public CState
{
  public:
    CPincerSpeedReduceState(CMobBase* owner, float timer, ERarity rarity);
    bool PrepareAttachment(CMobBase& owner) override;

    void Tick(float dt) override { m_timer -= dt; }
    bool IsValid() const { return m_is_valid; }

  private:
    bool m_is_valid = false;
};

class CWebSpeedReduceState : public CState
{
  public:
    CWebSpeedReduceState(CMobBase* owner, float timer, float desired_multiplier, float reference_mass);
    bool PrepareAttachment(CMobBase& owner) override;

    void Tick(float dt) override { m_timer -= dt; }
    bool IsValid() const { return m_is_valid; }
    float GetMultiplier() const { return m_multiplier; }

  private:
    float m_multiplier = 1.f;
    bool m_is_valid = false;
};

class CAntiHealState : public CState
{
  public:
    CAntiHealState(CMobBase* owner, float timer, ERarity rarity, float medic_mult);

    void Tick(float dt) override { m_timer -= dt; }
    void Refresh(float timer, ERarity rarity, float medic_mult);
    float GetMedicMultiplier() const { return m_medic_mult; }

    float m_medic_mult = 1.f;
};

class CNullificationState : public CState
{
  public:
    CNullificationState(CMobBase* owner, float timer, ERarity rarity)
        : CState(owner, timer, rarity, EStateType::Nullification)
    {
    }

    void Tick(float dt) override
    {
        if (m_timer != endless) m_timer -= dt;
    }
};

class CUndeadState : public CState
{
  public:
    CUndeadState(CMobBase* owner, float timer, ERarity rarity, int source_slot);
    ~CUndeadState() override;

    void Tick(float dt) override;
    int SourceSlot() const { return m_source_slot; }
    void CancelDeathOnDestroy() { m_kill_on_destroy = false; }

  private:
    int m_source_slot = -1;
    bool m_kill_on_destroy = true;
};

class CCorruptionState : public CState
{
  public:
    CCorruptionState(CMobBase* owner, float timer, ERarity rarity);
    void OnAttached(CMobBase& owner) override;

    int GetOriginalTeam() const { return m_old_team; }
    void RestoreOriginalTeam(int team) { m_old_team = team; }
    bool Spreads() const { return m_spreads; }
    void SetSpreads(bool spreads) { m_spreads = spreads; }

    void Tick(float dt) override
    {
        if (m_timer != endless) m_timer -= dt;
    }

  private:
    int m_old_team = 0;
    bool m_spreads = false;
};

class CNoReviveState : public CState
{
  public:
    CNoReviveState(CMobBase* owner, float timer, ERarity rarity)
        : CState(owner, timer, rarity, EStateType::NoRevive)
    {
    }

    void Tick(float dt) override { m_timer -= dt; }
};

class CInvincibleState : public CState
{
  public:
    CInvincibleState(CMobBase* owner, float timer, ERarity rarity);
    void OnAttached(CMobBase& owner) override;

    void Tick(float dt) override;

  private:
    bool m_marked_for_destroy = false;
    EEntityRemovalReason m_removal_reason = EEntityRemovalReason::Despawned;
    float m_hp = 0.f;
};

class CDiggingState : public CState
{
  public:
    CDiggingState(CMobBase* owner, float timer, ERarity rarity)
        : CState(owner, timer, rarity, EStateType::Digging)
    {
    }
    ~CDiggingState() override;

    void Tick(float dt) override
    {
        if (m_timer != endless) m_timer -= dt;
    }
};

class CPsionicConnectionState : public CState
{
  public:
    CPsionicConnectionState(CMobBase* owner, float timer, ERarity rarity);
    bool PrepareAttachment(CMobBase& owner) override;

    void Tick(float dt) override
    {
        if (m_timer != endless) m_timer -= dt;
    }
    bool IsValid() const { return m_is_valid; }

  private:
    bool m_is_valid = false;
};

class CHallucinogenicState final : public CState
{
  public:
    static constexpr size_t parameter_capacity = 6;
    using parameter_array = std::array<float, parameter_capacity>;

    CHallucinogenicState(CMobBase* owner, float timer, ERarity rarity, std::uint8_t parameter_mask = 0,
                         float effect_depth = 0.f, float evolution_progress = 0.f,
                         parameter_array parameters = {});

    void Tick(float dt) override;
    bool AffectsMovementTarget() const override { return m_parameter_mask != 0; }
    florrbt::Vector2f ModifyMovementTarget(const CMobBase& owner, const florrbt::Vector2f& target_pos) const override;
    bool ComputeEffectiveParameters(const CMobBase& owner, parameter_array& out) const;

    std::uint8_t GetParameterMask() const { return m_parameter_mask; }
    int GetParameterCount() const;
    float GetEffectDepth() const { return m_effect_depth; }
    float GetEvolutionProgress() const { return m_evolution_progress; }
    const parameter_array& GetParameters() const { return m_parameters; }
    void AddEvolution(float amount, float duration);
    float ConsumeSplitProgress(float threshold);

  private:
    std::uint8_t m_parameter_mask = 0;
    float m_effect_depth = 0.f;
    float m_evolution_progress = 0.f;
    parameter_array m_parameters{};
};

class CPulseState final : public CState
{
  public:
    CPulseState(CMobBase* owner, float timer, ERarity rarity)
        : CState(owner, timer, rarity, EStateType::Pulse)
    {
    }

    void Tick(float dt) override
    {
        if (m_timer != endless) m_timer -= dt;
    }
    void Refresh(float timer, ERarity rarity);
};

bool HasActivePsionicConnection(const CMobBase* mob);

bool BlocksNullifiedInteraction(const CEntity* lhs, const CEntity* rhs);
const CMobBase* ResolveInteractionMob(const CEntity* entity);
bool BlocksNullifiedMobInteraction(const CMobBase* lhs, const CMobBase* rhs);
int GetPreCorruptionTeam(const CEntity* entity);
int GetPreCorruptionTeam(const CEntity* entity, const CMobBase* interaction_mob);
bool IsDiggingEntity(const CEntity* entity);
bool ShouldSkipDiggingCollision(const CEntity* lhs, const CEntity* rhs);
float GetPincerSpeedMultiplier(const CMobBase* mob);
int GetPulseRarityLevel(const CMobBase* mob);
float GetPulseMovementMultiplier(const CMobBase* mob);
float GetPulseLightningDamageMultiplier(const CMobBase* mob);
float GetMobMovementSpeedMultiplier(const CMobBase* mob);
void ApplyPulseState(CMobBase* mob, float timer, ERarity rarity);
float GetMedicMultiplier(const CMobBase* mob);
void ApplyDandelionAntiHeal(CMobBase* mob, ERarity rarity);
bool TrySharePsionicDamage(CMobBase* receiver, float dmg, CEntity* attacker, EDamageType dmg_type);
float GetBandageUndeadDuration(ERarity rarity);
void ApplyHallucinogenicExposure(CMobBase* mob, ERarity rarity, float evolution_amount);
