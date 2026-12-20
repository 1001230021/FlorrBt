#include "waiting_controller.h"
#include "../mob_pvp/mob_pvp_config.h"
#include "../../../HotReload/snapshot_archive.h"
#include "../../../../Shared/config/petal_config.h"
#include "../../../../Shared/rarity.h"
#include "../../../../Shared/tools.h"
#include "../../entities/flower.h"
#include "../../gamecontext.h"
#include "../../gameworld.h"
#include "../../player.h"
#include "../world_controller_factory.h"
#include <algorithm>
#include <charconv>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <set>

namespace
{
florrbt::Vector2f PickWaitingSpawnPosition(CGameWorld& world)
{
    const FlorrBtMap* map = world.GetMap();
    if (!map) return { 0.f, 0.f };

    for (const FlorrBtMap::Checkpoint& checkpoint : map->checkpoints)
    {
        if (!checkpoint.is_respawn_area) continue;
        if (checkpoint.w <= 0.f || checkpoint.h <= 0.f) continue;
        return {
            checkpoint.x + GetLimitedRng(0.f, checkpoint.w),
            checkpoint.y + GetLimitedRng(0.f, checkpoint.h),
        };
    }

    return {
        static_cast<float>(map->width * map->tile_width) * 0.5f,
        static_cast<float>(map->height * map->tile_height) * 0.5f,
    };
}

std::string_view WaitingReleasePolicyKey(EWaitingReleasePolicy policy)
{
    switch (policy)
    {
    case EWaitingReleasePolicy::Disabled:
        return "disabled";
    case EWaitingReleasePolicy::MinimumPlayers:
        return "minimum_players";
    }
    return "disabled";
}

std::string ToLowerCopy(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return text;
}

// 配置文本进入 JSON 前的转义：控制字符写成 \u00XX，避免破坏消息结构。
std::string EscapeJson(const std::string& text)
{
    std::string out;
    out.reserve(text.size());
    for (const char ch : text)
    {
        const unsigned char byte = static_cast<unsigned char>(ch);
        if (ch == '"' || ch == '\\') { out += '\\'; out += ch; }
        else if (byte < 0x20)
        {
            constexpr char hex[] = "0123456789abcdef";
            out += "\\u00";
            out += hex[(byte >> 4) & 0xf];
            out += hex[byte & 0xf];
        }
        else out += ch;
    }
    return out;
}

// 将地图简称解析为资源路径，例如 garden 对应 data/maps/garden.tmj。
std::string ResolveGameMapPath(const std::string& value)
{
    const bool looks_like_path = value.find('/') != std::string::npos ||
                                 value.find('\\') != std::string::npos ||
                                 (value.size() >= 4 && value.substr(value.size() - 4) == ".tmj");
    const std::string candidate = looks_like_path ? value : "data/maps/" + value + ".tmj";
    std::error_code ec;
    if (std::filesystem::exists(candidate, ec)) return candidate;
    return {};
}

std::string JsonOption(const std::string& value, const std::string& label)
{
    return "{\"value\":\"" + EscapeJson(value) + "\",\"label\":\"" + EscapeJson(label) + "\"}";
}

std::string FileStemLabel(const std::string& path)
{
    const std::filesystem::path file(path);
    const std::string stem = file.stem().string();
    return stem.empty() ? path : stem;
}

std::string MapOptionsJson(const SWaitingControllerConfig& config)
{
    const auto controller = CreateWorldController(config.game_controller_key, config.game_controller_params);
    const auto allowed = controller ? controller->SelectableRoomMaps() : std::vector<std::string_view>{};
    std::set<std::string> paths;
    std::error_code error;
    for (std::filesystem::directory_iterator it("data/maps", error), end;
         !error && it != end; it.increment(error))
    {
        std::error_code file_error;
        if (!it->is_regular_file(file_error) || file_error ||
            ToLowerCopy(it->path().extension().string()) != ".tmj") continue;
        const auto path = it->path().generic_string();
        if (allowed.empty() || std::find(allowed.begin(), allowed.end(), path) != allowed.end()) paths.insert(path);
    }
    std::string out;
    bool first = true;
    for (const std::string& path : paths)
    {
        if (!first) out += ",";
        first = false;
        out += JsonOption(path, FileStemLabel(path));
    }
    return out;
}

std::string ControllerOptionsJson()
{
    std::string out;
    bool first = true;
    for (const map_declarations::SControllerOption& option : map_declarations::kCreatableControllers)
    {
        if (!first) out += ",";
        first = false;
        out += JsonOption(std::string(option.key), std::string(option.label));
    }
    return out;
}

std::string PolicyOptionsJson()
{
    return JsonOption(std::string(WaitingReleasePolicyKey(EWaitingReleasePolicy::Disabled)), "手动开局") + "," +
           JsonOption(std::string(WaitingReleasePolicyKey(EWaitingReleasePolicy::MinimumPlayers)),
                      "达到人数自动开局");
}

std::string MobTypeOptionsJson()
{
    std::string out;
    bool first = true;
    for (const EMobType type : SpawnableMobTypes())
    {
        if (!first) out += ",";
        first = false;
        const std::string name(GetMobTypeName(type));
        out += JsonOption(name, name);
    }
    return out;
}

std::string RarityOptionsJson()
{
    std::string out;
    bool first = true;
    for (int value = static_cast<int>(ERarity::Common); value < static_cast<int>(ERarity::Expensive); ++value)
    {
        if (!first) out += ",";
        first = false;
        const auto rarity = static_cast<ERarity>(value);
        out += JsonOption(std::string(GetRarityName(rarity)), std::string(GetRarityName(rarity)));
    }
    return out;
}

std::string ControllerParamLabel(std::string_view key)
{
    if (key == "max_mobs") return "生物总数";
    if (key == "start_team") return "首个参赛阵营";
    if (key == "spectator_team") return "观战阵营";
    if (key == "lock_loadout") return "锁定装备";
    if (key == "enable_permission") return "权限管理";
    if (key == "enable_spawn") return "自然生成";
    if (key == "enable_loot") return "战利品掉落";
    if (key == "pheromone_group_count") return "信息素分组数";
    return std::string(key);
}

void NormalizeConfigMapSelection(SWaitingControllerConfig& config)
{
    const auto controller = CreateWorldController(config.game_controller_key, config.game_controller_params);
    if (!controller) return;
    const auto maps = controller->SelectableRoomMaps();
    if (!maps.empty() && std::find(maps.begin(), maps.end(), config.game_map_path) == maps.end())
    {
        config.game_map_path = std::string(maps.front());
        config.config_revision = config.config_revision == 0xffffffffu ? 1u : config.config_revision + 1;
    }
}

// 只有 mob_pvp 声明集合参数；其余玩法返回空数组，客户端按扁平字段渲染。
std::string CollectionsJson(const SWaitingControllerConfig& config)
{
    if (config.game_controller_key != world_controller_keys::mob_pvp) return "[]";
    return "[{\"path\":\"controller.entries\",\"label\":\"生物\",\"maxItems\":" +
           std::to_string(kMobPvpMaxEntries) +
           ",\"itemLabel\":\"{player|默认AI} · {mob} <{rarity}> {team}\",\"fields\":["
           "{\"name\":\"player\",\"type\":\"enum\",\"source\":\"players\",\"label\":\"玩家\"},"
           "{\"name\":\"team\",\"type\":\"int\",\"min\":0,\"max\":" + std::to_string(kMobPvpMaxTeam) +
           ",\"step\":1,\"label\":\"队伍\"},"
           "{\"name\":\"mob\",\"type\":\"enum\",\"options\":[" + MobTypeOptionsJson() + "],\"label\":\"生物\"},"
           "{\"name\":\"rarity\",\"type\":\"enum\",\"options\":[" + RarityOptionsJson() + "],\"label\":\"实际品质\"},"
           "{\"name\":\"x\",\"type\":\"float\",\"label\":\"X\"},"
           "{\"name\":\"y\",\"type\":\"float\",\"label\":\"Y\"}]}]";
}
}

CWaitingController::CWaitingController(SWaitingControllerConfig config) : m_config(config)
{
    m_config.minimum_player_count = std::max(1u, m_config.minimum_player_count);
    NormalizeConfigMapSelection(m_config);
}

void CWaitingController::FinishRound()
{
    m_config.destination_world_id = SWaitingControllerConfig::invalid_world_id;
    m_start_requested = false;
    m_config.release_policy = EWaitingReleasePolicy::Disabled;
    ++m_config.config_revision;
}

void CWaitingController::OnDeactivate(CGameWorld& world)
{
    // 离开玩法只撤销自身限制，跨世界迁移由统一事务入口负责。
    for (CPlayer* player : CollectWaitingPlayers(world)) SetPlayerPetalsBanned(player, false);
}

void CWaitingController::OnTick(CGameWorld& world, float dt)
{
    (void)dt;
    MaintainPetalBans(world);

    const size_t player_count = CountWaitingPlayers(world);
    if (!ShouldRelease(player_count)) return;

    CGameWorld* destination_world = ResolveOrCreateDestinationWorld(world);
    if (!destination_world) return;

    m_start_requested = false;
    ReleasePlayers(world, *destination_world);
}

void CWaitingController::CaptureSnapshot(CSnapshotWriter& writer) const
{
    writer.Field("release_policy", WaitingReleasePolicyKey(m_config.release_policy));
    writer.Field("minimum_player_count", m_config.minimum_player_count);
    writer.Field("destination_world_id", m_config.destination_world_id);
    writer.Field("game_map_path", m_config.game_map_path);
    writer.Field("game_controller_key", m_config.game_controller_key);
    writer.Field("room_code", m_config.room_code);
    writer.Field("owner_account", m_config.owner_account);
    writer.UInt64("owner_session_generation", m_config.owner_session_generation);
    writer.Field("config_revision", m_config.config_revision);
    writer.Field("start_requested", m_start_requested);
    m_config.game_controller_params.CaptureSnapshot(writer);
}

bool CWaitingController::RestoreSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error)
{
    if (version > SnapshotVersion())
    {
        error = "Unsupported waiting controller snapshot version " + std::to_string(version);
        return false;
    }

    const std::string policy = reader.String("release_policy", "disabled");
    if (policy == "disabled") m_config.release_policy = EWaitingReleasePolicy::Disabled;
    else if (policy == "minimum_players") m_config.release_policy = EWaitingReleasePolicy::MinimumPlayers;
    else
    {
        error = "Unknown waiting controller release policy " + policy;
        return false;
    }

    m_config.minimum_player_count = reader.UInt32("minimum_player_count", 1);
    m_config.destination_world_id =
        reader.UInt32("destination_world_id", SWaitingControllerConfig::invalid_world_id);
    m_config.game_map_path = reader.String("game_map_path", "");
    m_config.game_controller_key = reader.String("game_controller_key", "");
    m_config.room_code = reader.Int("room_code", -1);
    m_config.owner_account = reader.String("owner_account", "");
    m_config.owner_session_generation = reader.UInt64("owner_session_generation");
    m_config.config_revision = reader.UInt32("config_revision");
    m_start_requested = reader.Bool("start_requested", false);
    m_config.game_controller_params.RestoreSnapshot(reader);
    NormalizeConfigMapSelection(m_config);
    m_access_policy.reset();
    if (m_config.minimum_player_count == 0)
    {
        error = "Waiting controller minimum player count must be positive";
        return false;
    }
    return true;
}

bool CWaitingController::ResolveReferences(CGameWorld& world, const IGameWorldResolver& worlds, std::string& error)
{
    MaintainPetalBans(world);
    if (m_config.release_policy == EWaitingReleasePolicy::Disabled) return true;

    if (m_config.destination_world_id != SWaitingControllerConfig::invalid_world_id)
    {
        CGameWorld* destination_world = worlds.FindWorldById(m_config.destination_world_id);
        if (!destination_world)
        {
            error = "Waiting controller destination world " + std::to_string(m_config.destination_world_id) +
                    " is unavailable";
            return false;
        }
        if (destination_world == &world)
        {
            error = "Waiting controller destination cannot be its own world";
            return false;
        }
        return true;
    }

    if (m_config.room_code < 0 || m_config.game_map_path.empty() || m_config.game_controller_key.empty())
    {
        error = "Waiting controller has no destination world or room creation blueprint";
        return false;
    }
    return true;
}

std::optional<florrbt::Vector2f> CWaitingController::SelectPlayerSpawn(CGameWorld& world, CPlayer& player,
                                                                  EPlayerSpawnReason reason)
{
    (void)player;
    if (reason != EPlayerSpawnReason::Login) return std::nullopt;
    return PickWaitingSpawnPosition(world);
}

void CWaitingController::OnPlayerEntityReady(CGameWorld& world, CPlayer& player, CPlayerFlower& flower,
                                              EPlayerSpawnReason reason)
{
    (void)world;
    (void)flower;
    (void)reason;
    SetPlayerPetalsBanned(&player, true);
}

void CWaitingController::OnPlayerArrivalCommitted(CGameWorld& world, CPlayer& player)
{
    (void)world;
    SetPlayerPetalsBanned(&player, true);
}

void CWaitingController::OnPlayerDepartureCommitted(CGameWorld& world, CPlayer& player, CEntity* departing)
{
    (void)world;
    (void)player;
    if (auto* flower = dynamic_cast<CPlayerFlower*>(departing))
        for (size_t i = 0; i < flower->GetSlots().size(); ++i) flower->SetBanned(false, static_cast<int>(i));
}

bool CWaitingController::HandlePlayerCommand(CGameWorld& world, CPlayer& player,
                                             const std::vector<std::string>& args)
{
    if (args.empty()) return false;

    std::string name = ToLowerCopy(args[0]);
    if (!name.empty() && name.front() == '/') name.erase(name.begin());

    if (name == "setting" || name == "set") return HandleSettingCommand(world, player, args);

    if (name != "start") return false;

    if (!CanStartRoom(player))
    {
        SendSystemMessage(world, player, "only the room owner can start the game");
        return true;
    }

    if (m_config.destination_world_id == SWaitingControllerConfig::invalid_world_id &&
        (m_config.game_map_path.empty() || m_config.game_controller_key.empty()))
    {
        SendSystemMessage(world, player, "this waiting room has no game world");
        return true;
    }

    CGameWorld* destination_world = ResolveOrCreateDestinationWorld(world);
    if (!destination_world)
    {
        SendSystemMessage(world, player, "failed to create game world");
        return true;
    }

    RequestStart();
    SendSystemMessage(world, player, "start requested: releasing to game world");
    return true;
}

bool CWaitingController::HandleSettingCommand(CGameWorld& world, CPlayer& player,
                                              const std::vector<std::string>& args)
{
    if (args.size() < 3)
    {
        SendSystemMessage(world, player,
                          "Usage: /setting [map|controller|policy|min_players|<controller param>] [value]");
        return true;
    }

    const std::string key = ToLowerCopy(args[1]);
    SConfigChange change;
    if (!ResolveCommandKey(key, change.path))
    {
        SendSystemMessage(world, player, "unknown setting: " + key);
        return true;
    }
    change.value = args[2];

    // 文本命令与面板共用同一个原子提交入口；失败不会写入任何字段。
    const SConfigApplyResult result = ApplyConfigChanges(player, { change });
    if (result.ok)
    {
        SendSystemMessage(world, player, key + " set to " + change.value);
        return true;
    }
    SendSystemMessage(world, player, result.errors.empty() ? "setting rejected" : result.errors.front().message);
    return true;
}

bool CWaitingController::ResolveCommandKey(const std::string& key, std::string& path) const
{
    if (key == "map") { path = "room.map"; return true; }
    if (key == "controller" || key == "ctrl") { path = "room.controller"; return true; }
    if (key == "policy" || key == "release") { path = "room.policy"; return true; }
    if (key == "min_players" || key == "minplayers" || key == "minimum") { path = "room.min_players"; return true; }

    for (const SControllerParamInfo& info : ControllerParamSchemaForKey(m_config.game_controller_key))
        if (key == info.key) { path = "controller." + key; return true; }
    return false;
}

ERoomAccessPolicy CWaitingController::CurrentRoomAccessPolicy() const
{
    // 特征清单每 tick 都会查询访问策略，缓存结果避免反复构造控制器。
    if (m_access_policy) return *m_access_policy;
    ERoomAccessPolicy policy = ERoomAccessPolicy::OwnerOnly;
    try
    {
        const auto controller = CreateWorldController(m_config.game_controller_key, m_config.game_controller_params);
        if (controller) policy = controller->RoomAccessPolicy();
    }
    catch (const std::exception&)
    {
        // 参数尚不完整时按最严格策略处理，避免误放权。
    }
    m_access_policy = policy;
    return policy;
}

bool CWaitingController::CanEditConfig(const CPlayer& player) const
{
    // 旧房间没有记录房主时保持原有开放行为。
    if (m_config.owner_account.empty()) return true;
    if (player.GetAccountName() == m_config.owner_account) return true;
    // 是否允许非房主编辑由目标玩法控制器声明。
    return CurrentRoomAccessPolicy() == ERoomAccessPolicy::Everyone;
}

bool CWaitingController::CanStartRoom(const CPlayer& player) const { return CanEditConfig(player); }

void CWaitingController::SetOwner(const std::string& account, std::uint64_t session_generation)
{
    m_config.owner_account = account;
    m_config.owner_session_generation = session_generation;
}

bool CWaitingController::ApplyOne(SWaitingControllerConfig& candidate, const SConfigChange& change,
                                  std::string& error)
{
    const std::string& path = change.path;
    if (path == "room.map")
    {
        const std::string map_path = ResolveGameMapPath(change.value);
        if (map_path.empty()) { error = "unknown map: " + change.value; return false; }
        candidate.game_map_path = map_path;
        // 仅当控制器尚未显式指定时，采用地图声明的默认玩法。
        if (candidate.game_controller_key.empty())
            candidate.game_controller_key = std::string(map_declarations::ControllerKeyForMap(map_path));
        return true;
    }
    if (path == "room.controller")
    {
        const std::string_view controller_key = map_declarations::ControllerKeyForName(ToLowerCopy(change.value));
        if (controller_key.empty() || controller_key == world_controller_keys::waiting)
        {
            error = "unknown controller: " + change.value;
            return false;
        }
        candidate.game_controller_key = std::string(controller_key);
        return true;
    }
    if (path == "room.policy")
    {
        const std::string policy = ToLowerCopy(change.value);
        if (policy == "disabled" || policy == "manual")
            candidate.release_policy = EWaitingReleasePolicy::Disabled;
        else if (policy == "minimum_players" || policy == "minimum" || policy == "min_players" || policy == "auto")
            candidate.release_policy = EWaitingReleasePolicy::MinimumPlayers;
        else { error = "unknown policy: " + change.value + " (disabled|minimum)"; return false; }
        return true;
    }
    if (path == "room.min_players")
    {
        std::uint32_t count = 0;
        const auto [end, err] = std::from_chars(change.value.data(), change.value.data() + change.value.size(), count);
        if (err != std::errc{} || end != change.value.data() + change.value.size() || count == 0 || count > 255)
        {
            error = "invalid player count: " + change.value;
            return false;
        }
        candidate.minimum_player_count = count;
        return true;
    }

    // mob_pvp 的生成表是集合参数：整表按项校验后以规范 JSON 存回参数表。
    if (path == "controller.entries")
    {
        if (candidate.game_controller_key != world_controller_keys::mob_pvp)
        {
            error = "unknown setting: " + path;
            return false;
        }
        if (change.reset) { candidate.game_controller_params.Erase("entries"); return true; }
        if (change.value.size() > kMobPvpMaxEntryJson) { error = "生成表过大"; return false; }
        std::vector<SMobPvpEntry> entries;
        std::string parse_error;
        if (!ParseMobPvpEntries(change.value, entries, parse_error) ||
            !ValidateMobPvpEntries(entries, parse_error))
        {
            error = parse_error;
            return false;
        }
        candidate.game_controller_params.Set("entries", SerializeMobPvpEntries(entries));
        return true;
    }

    constexpr std::string_view prefix = "controller.";
    if (path.size() <= prefix.size() || path.compare(0, prefix.size(), prefix) != 0)
    {
        error = "unknown setting: " + path;
        return false;
    }
    const std::string key = path.substr(prefix.size());
    const std::vector<SControllerParamInfo> schema =
        ControllerParamSchemaForKey(candidate.game_controller_key);
    const auto it = std::find_if(schema.begin(), schema.end(),
                                 [&key](const SControllerParamInfo& info) { return info.key == key; });
    if (it == schema.end()) { error = "unknown setting: " + path; return false; }
    if (change.reset) { candidate.game_controller_params.Erase(key); return true; }

    if (it->validate && !it->validate(change.value))
    {
        error = "invalid value for " + key + ": " + change.value;
        return false;
    }
    if (!it->validate && !ControllerParamValueLegal(it->type, change.value))
    {
        error = "invalid " + std::string(ControllerParamTypeName(it->type)) + " value for " + key + ": " + change.value;
        return false;
    }
    candidate.game_controller_params.Set(key, CControllerParams::Normalize(it->type, change.value));
    return true;
}

SConfigApplyResult CWaitingController::ApplyConfigChanges(const CPlayer& player,
                                                          const std::vector<SConfigChange>& changes)
{
    SConfigApplyResult result;
    const bool started = m_config.destination_world_id != SWaitingControllerConfig::invalid_world_id;
    if (started)
    {
        result.errors.push_back({"room", SConfigErrorCode::Locked, "game world already created"});
        return result;
    }
    if (changes.empty() || changes.size() > 64)
    {
        result.errors.push_back({"", SConfigErrorCode::InvalidValue, "invalid change count"});
        return result;
    }
    if (!CanEditConfig(player))
    {
        result.errors.push_back({"", SConfigErrorCode::Permission, "only the room owner can change the room"});
        return result;
    }

    SWaitingControllerConfig candidate = m_config;
    for (const SConfigChange& change : changes)
    {
        std::string error;
        if (!ApplyOne(candidate, change, error))
        {
            result.errors.push_back({change.path, SConfigErrorCode::InvalidValue, error});
            continue;
        }
        result.applied.push_back(change.path);
    }
    if (!result.errors.empty())
    {
        result.applied.clear();
        return result;
    }

    // 切换控制器后删除新 schema 不存在的旧参数；生成表由集合 schema 单独描述。
    const std::vector<SControllerParamInfo> schema =
        ControllerParamSchemaForKey(candidate.game_controller_key);
    std::vector<std::string> stale_keys;
    for (const auto& [key, value] : candidate.game_controller_params.Values())
    {
        const bool known = std::any_of(schema.begin(), schema.end(),
                                       [&key](const SControllerParamInfo& info) { return info.key == key; }) ||
                           (key == "entries" && candidate.game_controller_key == world_controller_keys::mob_pvp);
        if (!known) stale_keys.push_back(key);
    }
    for (const std::string& key : stale_keys) candidate.game_controller_params.Erase(key);

    // 生成表条目占用总生物名额，跨字段校验在整单改动之后进行。
    if (candidate.game_controller_key == world_controller_keys::mob_pvp)
    {
        std::vector<SMobPvpEntry> entries;
        std::string parse_error;
        if (!ParseMobPvpEntries(candidate.game_controller_params.Get("entries"), entries, parse_error) ||
            !ValidateMobPvpEntries(entries, parse_error))
        {
            result.errors.push_back({"controller.entries", SConfigErrorCode::InvalidValue, parse_error});
            return result;
        }
        const int max_mobs = candidate.game_controller_params.GetInt("max_mobs", game_config::mob_pvp_max_mobs);
        if (static_cast<int>(entries.size()) > max_mobs)
        {
            result.errors.push_back({"controller.entries", SConfigErrorCode::InvalidCombination,
                                     "生成表条目不能超过生物总数（" + std::to_string(max_mobs) + "）"});
            return result;
        }
    }

    result = {};
    if (candidate.game_map_path.empty() || candidate.game_controller_key.empty())
    {
        result.errors.push_back({"room", SConfigErrorCode::InvalidValue, "room has no map or controller"});
        return result;
    }
    try
    {
        const auto controller = CreateWorldController(candidate.game_controller_key, candidate.game_controller_params);
        if (!controller)
        {
            result.errors.push_back({"controller", SConfigErrorCode::InvalidCombination,
                                     "参数组合无效，请检查参赛与观战阵营是否冲突"});
            return result;
        }
        const auto maps = controller->SelectableRoomMaps();
        if (!maps.empty() && std::find(maps.begin(), maps.end(), candidate.game_map_path) == maps.end())
        {
            const bool explicit_map = std::any_of(changes.begin(), changes.end(), [](const auto& change) { return change.path == "room.map"; });
            if (!explicit_map && candidate.game_controller_key != m_config.game_controller_key)
                candidate.game_map_path = std::string(maps.front());
            else { result.errors.push_back({"room.map", SConfigErrorCode::InvalidValue, "当前玩法不支持此地图"}); return result; }
        }
    }
    catch (const std::exception&)
    {
        result.errors.push_back({"controller", SConfigErrorCode::InvalidCombination,
                                 "参数组合无效，请检查参赛与观战阵营是否冲突"});
        return result;
    }

    m_config = candidate;
    m_config.config_revision = m_config.config_revision == 0xffffffffu ? 1u : m_config.config_revision + 1;
    // 控制器参数已变化，访问策略需要按新参数重新推导。
    m_access_policy.reset();
    result.ok = true;
    for (const SConfigChange& change : changes) result.applied.push_back(change.path);
    return result;
}

std::string CWaitingController::EffectiveValue(const std::string& path, std::string& source) const
{
    auto from_params = [this](const std::string& key, std::string& src) {
        const std::string explicit_value = m_config.game_controller_params.Get(key);
        if (!explicit_value.empty()) { src = "explicit"; return explicit_value; }
        for (const SControllerParamInfo& info : ControllerParamSchemaForKey(m_config.game_controller_key))
        {
            if (info.key != key) continue;
            const std::string fallback = ResolveControllerParamDefault(info.config_default);
            src = fallback.empty() ? "unset" : "config-default";
            return fallback;
        }
        src = "unset";
        return std::string();
    };

    if (path == "room.map") { source = "explicit"; return m_config.game_map_path; }
    if (path == "room.controller") { source = "explicit"; return m_config.game_controller_key; }
    if (path == "room.policy") { source = "explicit"; return std::string(WaitingReleasePolicyKey(m_config.release_policy)); }
    if (path == "room.min_players") { source = "explicit"; return std::to_string(m_config.minimum_player_count); }
    if (path.compare(0, 11, "controller.") == 0) return from_params(path.substr(11), source);
    source = "unset";
    return {};
}

std::string CWaitingController::BuildConfigSchemaJson() const
{
    std::string out = "{\"v\":1,\"controller\":\"" + EscapeJson(m_config.game_controller_key) + "\"";
    out += ",\"revision\":" + std::to_string(m_config.config_revision);
    out += ",\"groups\":[{\"id\":\"room\",\"label\":\"房间\",\"order\":0},{\"id\":\"controller\",\"label\":\"玩法参数\",\"order\":10}]";
    out += ",\"fields\":[";

    bool first = true;
    auto add = [&](const std::string& path, const char* type, const std::string& label, const std::string& description,
                   const std::string& fallback, const char* control, const char* group, int order,
                   const SControllerParamInfo* info, const std::string& options = {}) {
        if (!first) out += ",";
        first = false;
        out += "{\"path\":\"" + EscapeJson(path) + "\",\"type\":\"" + type +
               "\",\"label\":\"" + EscapeJson(label) + "\",\"description\":\"" + EscapeJson(description) +
               "\",\"default\":\"" + EscapeJson(fallback) + "\",\"control\":\"" + control +
               "\",\"group\":\"" + group + "\",\"order\":" + std::to_string(order) + ",\"writable\":true";
        if (info && info->has_range)
        {
            out += ",\"min\":" + std::to_string(info->min_value) + ",\"max\":" + std::to_string(info->max_value) +
                   ",\"step\":" + std::to_string(info->step);
        }
        if (!options.empty()) out += ",\"options\":[" + options + "]";
        out += "}";
    };

    add("room.map", "enum", "地图", "房间使用的地图文件", m_config.game_map_path, "select", "room", 0,
        nullptr, MapOptionsJson(m_config));
    add("room.controller", "enum", "玩法", "开局时使用的世界控制器", m_config.game_controller_key, "select",
        "room", 10, nullptr, ControllerOptionsJson());
    add("room.policy", "enum", "开局方式", "手动开局或达到人数后自动开局", "disabled", "select", "room", 20,
        nullptr, PolicyOptionsJson());
    add("room.min_players", "int", "最少人数", "自动开局所需人数（1–255）", "1", "number", "room", 30, nullptr);

    int order = 0;
    for (const SControllerParamInfo& info : ControllerParamSchemaForKey(m_config.game_controller_key))
    {
        const char* type = info.type == EControllerParamType::Int ? "int"
            : info.type == EControllerParamType::Float ? "float"
            : info.type == EControllerParamType::Bool ? "bool" : "string";
        const std::string control = info.control.empty() ? "text" : std::string(info.control);
        add("controller." + std::string(info.key), type, ControllerParamLabel(info.key), std::string(info.description),
            ResolveControllerParamDefault(info.config_default), control.c_str(), "controller", order, &info);
        order += 10;
    }
    out += "],\"collections\":" + CollectionsJson(m_config) + "}";
    return out;
}

std::string CWaitingController::BuildConfigStateJson(const CPlayer* player) const
{
    const bool started = m_config.destination_world_id != SWaitingControllerConfig::invalid_world_id;
    const bool can_edit = !started && player && CanEditConfig(*player);
    const bool can_start = !started && player && CanStartRoom(*player);
    std::string out = "{\"v\":1,\"revision\":" + std::to_string(m_config.config_revision);
    out += ",\"started\":" + std::string(started ? "true" : "false");
    out += ",\"canEdit\":" + std::string(can_edit ? "true" : "false");
    out += ",\"canStart\":" + std::string(can_start ? "true" : "false");
    out += ",\"owner\":\"" + EscapeJson(m_config.owner_account) + "\",\"values\":{";
    bool first = true;
    auto emit = [&](const std::string& path) {
        std::string source;
        const std::string effective = EffectiveValue(path, source);
        if (!first) out += ",";
        first = false;
        out += "\"" + EscapeJson(path) + "\":{\"effective\":\"" +
               EscapeJson(effective) + "\",\"source\":\"" + source + "\"}";
    };
    emit("room.map");
    emit("room.controller");
    emit("room.policy");
    emit("room.min_players");
    for (const SControllerParamInfo& info : ControllerParamSchemaForKey(m_config.game_controller_key))
        emit("controller." + std::string(info.key));
    // 集合值以规范 JSON 字符串下发；玩家名单是动态数据，放在 state 而不是缓存的 schema 里。
    const bool mob_pvp = m_config.game_controller_key == world_controller_keys::mob_pvp;
    if (mob_pvp) emit("controller.entries");
    out += "}";
    if (mob_pvp)
    {
        out += ",\"players\":[";
        bool first_player = true;
        if (player && player->GetWorld())
            for (const CPlayer* member : player->GetWorld()->Players())
            {
                if (!member || !member->IsAuthenticated()) continue;
                if (!first_player) out += ",";
                first_player = false;
                out += "\"" + EscapeJson(member->GetAccountName()) + "\"";
            }
        out += "]";
    }
    out += "}";
    return out;
}

bool CWaitingController::ShouldRelease(size_t player_count) const
{
    if (m_config.release_policy == EWaitingReleasePolicy::MinimumPlayers)
        return player_count >= static_cast<size_t>(m_config.minimum_player_count);
    // 手动开局只要求至少一名等待玩家。
    if (m_start_requested) return player_count > 0;
    return false;
}

CGameWorld* CWaitingController::ResolveDestinationWorld(CGameWorld& world) const
{
    if (m_config.destination_world_id == SWaitingControllerConfig::invalid_world_id) return nullptr;
    CGameContext* context = world.GameContext();
    return context ? context->Worlds().FindWorldById(m_config.destination_world_id) : nullptr;
}

CGameWorld* CWaitingController::ResolveOrCreateDestinationWorld(CGameWorld& world)
{
    CGameWorld* destination_world = ResolveDestinationWorld(world);
    if (destination_world && destination_world != &world) return destination_world;

    if (m_config.room_code < 0) return nullptr;
    CGameContext* context = world.GameContext();
    if (!context) return nullptr;

    CGameWorld* created_world = context->Worlds().CreateRoomGameWorld(m_config.room_code);
    if (!created_world) return nullptr;
    m_config.destination_world_id = created_world->GetId();
    return created_world;
}

size_t CWaitingController::CountWaitingPlayers(CGameWorld& world) const { return CollectWaitingPlayers(world).size(); }

std::vector<CPlayer*> CWaitingController::CollectWaitingPlayers(CGameWorld& world) const
{
    std::vector<CPlayer*> result;
    for (auto* player : world.Players())
    {
        if (!player) continue;
        CEntity* entity = player->GetEntity();
        if (!entity || entity->GameWorld() != &world || entity->IsMarkedForDes() || entity->IsDead()) continue;
        if (!dynamic_cast<CPlayerFlower*>(entity)) continue;
        result.push_back(player);
    }
    return result;
}

void CWaitingController::SetPlayerPetalsBanned(CPlayer* player, bool banned) const
{
    if (!player) return;

    auto* flower = dynamic_cast<CPlayerFlower*>(player->GetEntity());
    if (!flower) return;

    auto& slots = flower->GetSlots();
    for (size_t i = 0; i < slots.size(); ++i)
    {
        flower->SetBanned(banned, static_cast<int>(i));
    }
    if (banned) flower->DestroyPetalEntities();
}

void CWaitingController::MaintainPetalBans(CGameWorld& world) const
{
    for (CPlayer* player : CollectWaitingPlayers(world))
    {
        SetPlayerPetalsBanned(player, true);
    }
}

void CWaitingController::ReleasePlayers(CGameWorld& world, CGameWorld& destination_world)
{
    std::vector<CPlayer*> players = CollectWaitingPlayers(world);
    for (CPlayer* player : players)
    {
        if (!player) continue;
        world.TransferPlayerEntityToWorld(*player, destination_world);
    }
}

void CWaitingController::SendSystemMessage(CGameWorld& world, CPlayer& player, const std::string& message) const
{
    CGameContext* context = world.GameContext();
    if (!context) return;

    SChatEntry entry;
    entry.flag = EChatFlag::Server;
    entry.player_id = 0;
    entry.target_player_id = static_cast<int>(player.GetId());
    entry.player_name = "Server";
    entry.message = message;
    entry.system_time = static_cast<uint32_t>(
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
            .count());
    context->Extensions().Globals().Find<IChatService>()->SendTo(player, entry);
}
