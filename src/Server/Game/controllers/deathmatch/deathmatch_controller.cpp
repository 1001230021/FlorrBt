#include "deathmatch_controller.h"
#include "../../../../Engine/logger.h"
#include "../../controller_params.h"
#include "../../player.h"
#include "../../entities/flower.h"
#include <algorithm>
#include <filesystem>

namespace
{
bool DoesMapPathExist(std::string_view value)
{
    if (value.empty()) return false;
    std::string path(value);
    std::filesystem::path resolved_path = path;
    if (!std::filesystem::exists(resolved_path))
    {
        const std::filesystem::path candidates[] = {
            std::filesystem::path("..") / path,
            std::filesystem::path("..") / ".." / path,
        };
        for (const auto& candidate : candidates)
            if (std::filesystem::exists(candidate)) resolved_path = candidate;
    }
    return std::filesystem::exists(resolved_path);
}
}

void CDeathmatchController::OnPlayerArrivalCommitted(CGameWorld&, CPlayer& player)
{
    if (auto* entity = player.GetEntity()) entity->SetTeam(0);
}

void CDeathmatchController::OnPlayerEntityReady(CGameWorld&, CPlayer&, CPlayerFlower& flower, EPlayerSpawnReason)
{
    flower.SetTeam(0);
}

void CDeathmatchController::OnPlayerDepartureCommitted(CGameWorld&, CPlayer&, CEntity* departing)
{
    if (departing) departing->SetTeam(game_config::mob_player_flower_team);
}

bool CDeathmatchController::ValidateMapPath(const std::string& value)
{
    return DoesMapPathExist(value);
}

CDeathmatchController::CDeathmatchController(CControllerParams params)
{
    // 兼容旧快照：历史房间可能保存过 map 参数，仅记录，不再改变世界地图。
    if (params.Contains("map")) m_map_path = params.Get("map", "");
}

std::vector<SControllerParamInfo> CDeathmatchController::ParamSchema() const
{
    // 房间地图统一由等待房的 room.map 设置，控制器不再重复声明 map 参数。
    return {};
}
