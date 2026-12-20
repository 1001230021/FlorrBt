#include "world_controller_factory.h"
#include "ant_kingdom/ant_kingdom_controller.h"
#include "deathmatch/deathmatch_controller.h"
#include "mutable_terrain/mutable_terrain_controller.h"
#include "mob_pvp/mob_pvp_controller.h"
#include "../gamecontrollers/opencontroller.h"
#include "pvp/pvp_controller.h"
#include "sandbox/sandbox_controller.h"
#include "waiting/waiting_controller.h"
#include "termite_mound/termite_mound_controller.h"
#include "../../../Engine/logger.h"
#include <stdexcept>

std::unique_ptr<IGameController> CreateWorldController(std::string_view snapshot_key,
                                                       const CControllerParams& params)
{
    try
    {
        if (snapshot_key == world_controller_keys::open) return std::make_unique<COpenController>();
        if (snapshot_key == "world_controller.termite_mound") return CreateTermiteMoundController(params);
        if (snapshot_key == "world_controller.weather_diurnal_open") return std::make_unique<COpenController>();
        if (snapshot_key == world_controller_keys::waiting) return std::make_unique<CWaitingController>();
        if (snapshot_key == world_controller_keys::mutable_terrain)
            return std::make_unique<CMutableTerrainController>();
        if (snapshot_key == world_controller_keys::pvp) return std::make_unique<CAntHelPvpController>(params);
        if (snapshot_key == world_controller_keys::ant_kingdom)
            return std::make_unique<CAntKingdomController>(params);
        if (snapshot_key == world_controller_keys::deathmatch)
            return std::make_unique<CDeathmatchController>(params);
        if (snapshot_key == world_controller_keys::sandbox) return std::make_unique<CSandboxController>(params);
        if (snapshot_key == world_controller_keys::mob_pvp) return std::make_unique<CMobPvpController>(params);
        return {};
    }
    catch (const std::invalid_argument& error)
    {
        LOG_WARN("world", std::string("拒绝玩法参数：") + error.what());
        return {};
    }
}

std::vector<SControllerParamInfo> ControllerParamSchemaForKey(std::string_view snapshot_key)
{
    std::unique_ptr<IGameController> controller = CreateWorldController(snapshot_key);
    return controller ? controller->ParamSchema() : std::vector<SControllerParamInfo>{};
}
