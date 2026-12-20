#pragma once
#include "../../gamecontroller.h"
#include "../../entity.h"
#include <memory>

class CTermiteMoundController final : public IGameController
{
  public:
    explicit CTermiteMoundController(const CControllerParams& params = {});
    std::string_view SnapshotKey() const override { return "world_controller.termite_mound"; }
    void OnTick(CGameWorld& world, float dt) override;
    void OnMobDefeated(CGameWorld& world, CMobBase& mob) override;
    std::optional<florrbt::Vector2f> SelectPlayerSpawn(CGameWorld&, CPlayer&, EPlayerSpawnReason) override;
    void CaptureSnapshot(CSnapshotWriter&) const override;
    bool RestoreSnapshot(const CSnapshotReader&, std::uint32_t, std::string&) override;
    std::vector<SControllerParamInfo> ParamSchema() const override;
  private:
    bool SpawnColony(CGameWorld& world);
    ERarity m_rarity = ERarity::Common;
    bool m_spawned = false, m_closing = false;
    float m_timer = 300.f;
    std::vector<SEntityHandle> m_colony;
};
std::unique_ptr<IGameController> CreateTermiteMoundController(const CControllerParams& params = {});
