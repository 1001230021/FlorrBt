#pragma once
#include "../controller_params.h"
#include "../gamecontroller.h"
#include "mob_pvp_config.h"
#include <string>
#include <string_view>
#include <vector>

class CGameWorld;
class CEntity;

// 生物乱斗：开局按配置表在地图上生成固定生物，剩余名额随机补足。
// 不读取地图区域，位置完全由配置与随机取点决定；统一以 Exotic 标记出场，数值取实际品质。
class CMobPvpController final : public IGameController
{
  public:
    explicit CMobPvpController(const CControllerParams& params = {});

    void OnActivate(CGameWorld& world) override;
    void OnTick(CGameWorld&, float) override {}
    std::string_view SnapshotKey() const override;
    std::vector<SControllerParamInfo> ParamSchema() const override;
    void CaptureSnapshot(CSnapshotWriter& writer) const override;
    bool RestoreSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override;

    int MaxMobs() const { return m_max_mobs; }
    const std::vector<SMobPvpEntry>& Entries() const { return m_entries; }

  private:
    CEntity* SpawnMob(CGameWorld& world, EMobType type, ERarity rarity, int team, florrbt::Vector2f pos);

    // 生成时的总上限，同时决定开局生成数量。
    int m_max_mobs = 16;
    std::vector<SMobPvpEntry> m_entries;
};
