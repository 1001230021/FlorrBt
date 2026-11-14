#pragma once
#include "melee_controller.h"

class CGhostController final : public CNeutralMeleeController
{
  public:
    std::string_view SnapshotKey() const override { return "controller.ghost"; }
    void OnTick(CMobBase* mob, float dt) override;
    void OnDamaged(CMobBase* mob, CEntity* attacker) override;
    void OnWorldChanged(CMobBase* mob) override;
    void CaptureSnapshot(CSnapshotWriter& writer) const override;
    bool RestoreSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override;
  private:
    bool m_retaliating = false;
    SEntityHandle m_threat;
    float m_threat_los_timer = 0.f;
};
