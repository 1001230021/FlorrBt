#pragma once
#include "melee_controller.h"

class CExpansionController final : public CNeutralMeleeController
{
  public:
    std::string_view SnapshotKey() const override { return "controller.expansion"; }
    void OnTick(CMobBase* mob, float dt) override;
    void OnActions(CMobBase* mob, float dt) override;
    void OnDamaged(CMobBase* mob, CEntity* attacker) override;
    void CaptureSnapshot(CSnapshotWriter& writer) const override;
    bool RestoreSnapshot(const CSnapshotReader&, std::uint32_t, std::string&) override;
  private:
    CEntity* FindTargetCandidate(CMobBase*, float, SEntityHandle ignored = {}, SEntityHandle ignored_owner = {}) override;
    bool IsTargetUnavailable(CMobBase*, const CEntity*, float, float, float&, SEntityHandle ignored = {}, SEntityHandle ignored_owner = {}) override;
    float m_flee_timer = 0.f;
    float m_orbit_angle = 0.f;
    int m_attack_count = 0;
    int m_skill_phase = 0;
    bool m_was_pushing = false, m_bag_lost = false;
};
