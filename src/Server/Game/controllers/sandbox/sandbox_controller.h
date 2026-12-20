#pragma once
#include "../../gamecontrollers/opencontroller.h"
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

class CPlayer;
class CPlayerFlower;
class CMobBase;

// 沙盒进度与正式账号隔离；命令受房间权限约束，省略目标时作用于发送者。
class CSandboxController : public COpenController
{
  public:
    CSandboxController(CControllerParams params);
    std::string_view SnapshotKey() const override { return "world_controller.sandbox"; }
    std::uint32_t SnapshotVersion() const override { return 2; }
    bool UsesIsolatedProgress() const override { return true; }
    std::vector<SControllerParamInfo> ParamSchema() const override;
    // 未开启权限管理时，沙盒房间保持所有人可配置；开启后只允许房主。
    ERoomAccessPolicy RoomAccessPolicy() const override
    {
        return m_enable_permission ? ERoomAccessPolicy::OwnerOnly : ERoomAccessPolicy::Everyone;
    }
    bool HandlePlayerCommand(CGameWorld& world, CPlayer& player, const std::vector<std::string>& args) override;
    void OnPlayerArrivalCommitted(CGameWorld& world, CPlayer& player) override;
    void OnPlayerDepartureCommitted(CGameWorld& world, CPlayer& player, CEntity* departing) override;
    void OnMobDefeated(CGameWorld& world, CMobBase& mob) override;
    void OnTick(CGameWorld& world, float dt) override;
    void CaptureSnapshot(CSnapshotWriter& writer) const override;
    bool RestoreSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error) override;
    bool ResolveReferences(CGameWorld& world, const IGameWorldResolver&, std::string& error) override;

  private:
    bool HandlePermCommand(CGameWorld& world, CPlayer& player, const std::vector<std::string>& args);
    bool HandleSandboxCommand(CGameWorld& world, CPlayer& player, const std::vector<std::string>& args);
    CPlayer* FindSandboxPlayer(CGameWorld& world, std::string_view name) const;
    bool IsAdmin(const CPlayer& player) const;
    bool IsMember(const CGameWorld& world, const CPlayer& player) const;
    void PruneAdmins(CGameWorld& world);
    void SendSystem(CGameWorld& world, CPlayer& player, const std::string& message) const;
    static bool ValidateBool(const std::string& value);
    static bool ValidateMapPath(const std::string& value);

    bool m_enable_permission = false;
    bool m_enable_spawn = true;
    bool m_enable_loot = true;
    std::string m_map_path;
    std::unordered_map<std::uint32_t, std::uint64_t> m_admin_sessions;
    bool m_restore_legacy_permissions = false;
};
