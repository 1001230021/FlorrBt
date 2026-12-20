#pragma once

#include "../controller_params.h"
#include "../extension.h"
#include <array>
#include <memory>
#include <string_view>
#include <vector>

class IGameController;

namespace world_controller_keys
{
inline constexpr std::string_view open = "world_controller.open";
inline constexpr std::string_view waiting = "world_controller.waiting";
inline constexpr std::string_view mutable_terrain = "world_controller.mutable_terrain";
inline constexpr std::string_view pvp = "world_controller.pvp";
inline constexpr std::string_view ant_kingdom = "world_controller.ant_kingdom";
inline constexpr std::string_view deathmatch = "world_controller.deathmatch";
inline constexpr std::string_view sandbox = "world_controller.sandbox";
inline constexpr std::string_view mob_pvp = "world_controller.mob_pvp";
}

namespace map_declarations
{
struct SMapDeclaration
{
    std::string_view map_path;
    std::string_view controller_key;
    SWorldExtensionConfig extensions;
};

inline const std::array<SMapDeclaration, 4> kMaps = {{
    { "data/maps/garden.tmj", world_controller_keys::open, {true, true, true} },
    { "data/maps/test.tmj", world_controller_keys::mutable_terrain, {true, false, false} },
    { "data/maps/ant_hel.tmj", world_controller_keys::open, {true, false, false} },
    { "data/maps/pallid_trial.tmj", world_controller_keys::open, {true, false, false} },
}};

struct SControllerOption
{
    std::string_view key;
    std::string_view label;
};

// 房间配置面板可选的玩法；等待房本身不在其中。
inline constexpr SControllerOption kCreatableControllers[] = {
    {world_controller_keys::open, "开放世界"},
    {world_controller_keys::mutable_terrain, "可变地形"},
    {world_controller_keys::pvp, "PvP"},
    {world_controller_keys::ant_kingdom, "蚁国（EOU）"},
    {world_controller_keys::deathmatch, "死斗"},
    {world_controller_keys::sandbox, "沙盒"},
    {world_controller_keys::mob_pvp, "生物乱斗"},
};

inline std::string_view ControllerKeyForMap(std::string_view map_path)
{
    for (const SMapDeclaration& declaration : kMaps)
        if (declaration.map_path == map_path) return declaration.controller_key;
    return {};
}

inline SWorldExtensionConfig ExtensionsForMap(std::string_view map_path)
{
    for (const SMapDeclaration& declaration : kMaps)
        if (declaration.map_path == map_path) return declaration.extensions;
    return {};
}

// 表单使用规范键，命令行兼容简称；两者共用同一解析入口。
inline std::string_view ControllerKeyForName(std::string_view name)
{
    for (const SControllerOption& option : kCreatableControllers)
        if (name == option.key) return option.key;
    if (name == world_controller_keys::waiting) return world_controller_keys::waiting;
    if (name == "open" || name == "open_world") return world_controller_keys::open;
    if (name == "weather" || name == "weather_diurnal" || name == "weather_diurnal_open")
        return "world_controller.weather_diurnal_open"; // 旧命令蓝图标识，无对应控制器类。
    if (name == "waiting" || name == "waiting_room") return world_controller_keys::waiting;
    if (name == "mutable_terrain" || name == "terrain" || name == "brush")
        return world_controller_keys::mutable_terrain;
    if (name == "pvp" || name == "ant_hel" || name == "ant_hel_pvp" || name == "ant_pvp")
        return world_controller_keys::pvp;
    if (name == "ant_kingdom" || name == "eou")
        return world_controller_keys::ant_kingdom;
    if (name == "deathmatch" || name == "dm")
        return world_controller_keys::deathmatch;
    if (name == "sandbox" || name == "sand_box" || name == "sb")
        return world_controller_keys::sandbox;
    if (name == "mob_pvp" || name == "mobpvp" || name == "mob" || name == "mob_arena")
        return world_controller_keys::mob_pvp;
    return {};
}
}

// 按快照键创建玩法控制器，并由其参数模式处理构造覆盖值。
std::unique_ptr<IGameController> CreateWorldController(std::string_view snapshot_key,
                                                       const CControllerParams& params = {});
std::vector<SControllerParamInfo> ControllerParamSchemaForKey(std::string_view snapshot_key);
