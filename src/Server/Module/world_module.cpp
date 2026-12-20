#include "world_module.h"
#include "../../Engine/logger.h"
#include "../../Shared/game_config.h"
#include "../../Shared/tools.h"
#include "../Game/gamecontext.h"
#include "../Game/player.h"
#include "../Game/entities/flower.h"
#include "../Game/controllers/world_controller_factory.h"
#include "../Game/controllers/waiting/waiting_controller.h"
#include "../Game/systems/player_lifecycle_service.h"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <random>
#include <unordered_set>

namespace
{

std::string NormalizeMapName(std::string name)
{
    std::replace(name.begin(), name.end(), '\\', '/');
    std::filesystem::path path(name);
    if (path.has_extension()) name = path.stem().generic_string();
    else if (path.has_parent_path()) name = path.filename().generic_string();

    std::transform(name.begin(), name.end(), name.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return name;
}

}

IWorldModule::IWorldModule()
{
    m_worlds.reserve(map_declarations::kMaps.size() * 64);
    for (const map_declarations::SMapDeclaration& declaration : map_declarations::kMaps)
    {
        const size_t instance_count = std::clamp<size_t>(OpenWorldInstancesForMap(declaration.map_path), 1, 64);
        for (size_t instance = 0; instance < instance_count; ++instance)
        {
            auto world = std::make_unique<CGameWorld>(std::string(declaration.map_path),
                                                      static_cast<std::uint32_t>(m_worlds.size()),
                                                      game_config::detachment_field_cell_size);
            if (!world->GetMap())
            {
                LOG_ERROR("world", "Startup world skipped (map not loaded): " + std::string(declaration.map_path));
                continue;
            }
            if (declaration.controller_key == world_controller_keys::open)
                m_persistent_public_worlds.push_back(MakeWorldRef(world.get()));
            m_worlds.emplace_back(std::move(world));
        }
    }
    if (!m_worlds.empty() && m_worlds.front()) m_main_world_ref = MakeWorldRef(m_worlds.front().get());
}

IWorldModule::SWorldRef IWorldModule::MakeWorldRef(const CGameWorld* world) const
{
    if (!world) return {};
    return { world->GetId(), world->GetInstanceGeneration() };
}

CGameWorld* IWorldModule::ResolveWorld(const SWorldRef& reference) const
{
    if (!reference.IsValid()) return nullptr;
    for (const auto& world : m_worlds)
    {
        if (!world || world->GetId() != reference.id) continue;
        if (world->GetInstanceGeneration() == reference.instance_generation) return world.get();
    }
    return nullptr;
}

CGameWorld* IWorldModule::GetMainWorld() const { return ResolveWorld(m_main_world_ref); }

bool IWorldModule::SetMainWorld(std::uint32_t world_id)
{
    if (IsSimulationActive()) return false;
    for (const auto& candidate : m_worlds)
        if (candidate && (candidate->IsTransitionActive() || candidate->IsTicking() || candidate->IsCombatEventActive())) return false;
    CGameWorld* world = FindWorldById(world_id);
    if (!world) return false;
    if (m_mounts.contains(world_id)) return false;
    const SWorldRef ref = MakeWorldRef(world);
    for (const auto& [code, active] : m_rooms) if (active == ref) return false;
    for (const auto& [code, waiting] : m_room_waiting_worlds) if (waiting == ref) return false;
    m_main_world_ref = ref;
    return true;
}

bool IWorldModule::IsMainWorld(const CGameWorld& world) const
{
    return MakeWorldRef(&world) == m_main_world_ref;
}

bool IWorldModule::IsPersistentPublicWorld(const CGameWorld& world) const
{
    if (FindWorldById(world.GetId()) != &world ||
        (world.GetController() && world.GetController()->SnapshotKey() != world_controller_keys::open) ||
        m_mounts.contains(world.GetId())) return false;
    const auto ref = MakeWorldRef(&world);
    if (std::find(m_persistent_public_worlds.begin(), m_persistent_public_worlds.end(), ref) == m_persistent_public_worlds.end()) return false;
    for (const auto& [code, room] : m_rooms) if (room == ref) return false;
    for (const auto& [code, room] : m_room_waiting_worlds) if (room == ref) return false;
    return true;
}

size_t IWorldModule::OpenWorldInstancesForMap(std::string_view map_path) const
{
    const std::string name = NormalizeMapName(std::string(map_path));
    if (name == "garden") return game_config::garden_world_instances;
    if (name == "ant_hel") return game_config::ant_hel_world_instances;
    return game_config::open_world_instances_per_map;
}

bool IWorldModule::Init() { return true; }

IWorldModule::STopologySnapshot IWorldModule::CaptureTopology() const
{
    STopologySnapshot result;
    result.main_world = m_main_world_ref.id;
    for (const auto& world : m_worlds)
        if (world) result.worlds.push_back({world->GetId(), world->GetInstanceGeneration(), world->GetMapPath(),
            std::find(m_persistent_public_worlds.begin(), m_persistent_public_worlds.end(), MakeWorldRef(world.get())) != m_persistent_public_worlds.end()});
    for (const auto& [code, active] : m_rooms)
    {
        if (!ResolveWorld(active)) continue;
        SRoomBlueprint room;
        room.code = code;
        room.active_world = active.id;
        const auto waiting = m_room_waiting_worlds.find(code);
        if (waiting != m_room_waiting_worlds.end() && ResolveWorld(waiting->second)) room.waiting_world = waiting->second.id;
        const auto timer = m_room_empty_seconds.find(code);
        if (timer != m_room_empty_seconds.end()) room.empty_seconds = timer->second;
        result.rooms.push_back(room);
    }
    std::sort(result.rooms.begin(), result.rooms.end(), [](const auto& a, const auto& b) { return a.code < b.code; });
    for (const auto& [id, mount] : m_mounts) result.mounts.push_back(mount);
    std::sort(result.mounts.begin(), result.mounts.end(), [](const auto& a, const auto& b) { return a.child.id < b.child.id; });
    return result;
}

bool IWorldModule::ValidateTopology(const STopologySnapshot& snapshot, std::string& error) const
{
    if (IsSimulationActive()) { error = "Cannot replace topology during world simulation"; return false; }
    for (const auto& world : m_worlds)
        if (world && (world->IsTransitionActive() || world->IsTicking() || world->IsCombatEventActive()))
        { error = "Cannot replace topology during a transition or simulation"; return false; }
    if (snapshot.worlds.empty() || snapshot.worlds.size() > 1024 || snapshot.rooms.size() > 1024 || snapshot.mounts.size() > 256)
    { error = "Invalid world topology size"; return false; }
    std::unordered_set<std::uint32_t> ids;
    std::unordered_set<std::uint64_t> generations;
    for (const auto& world : snapshot.worlds)
    {
        if (world.id == SWorldRef::invalid_id || world.generation == 0 ||
            world.generation == std::numeric_limits<std::uint64_t>::max() || world.map_path.empty() ||
            !ids.insert(world.id).second || !generations.insert(world.generation).second)
        { error = "Invalid or duplicate world identity in topology"; return false; }
    }
    if (!ids.contains(snapshot.main_world)) { error = "Main world missing from topology"; return false; }
    std::unordered_set<int> codes;
    std::unordered_set<std::uint32_t> room_worlds;
    for (const auto& room : snapshot.rooms)
    {
        if (room.code <= 0 || !codes.insert(room.code).second || !ids.contains(room.active_world) ||
            (room.waiting_world != SWorldRef::invalid_id && !ids.contains(room.waiting_world)) ||
            !std::isfinite(room.empty_seconds) || room.empty_seconds < 0.f)
        { error = "Invalid room registry in topology"; return false; }
        // 房间独占两个世界；不能复用主世界或其他房间的世界，避免空闲清理误删。
        if (room.active_world == snapshot.main_world || room.waiting_world == snapshot.main_world ||
            !room_worlds.insert(room.active_world).second ||
            (room.waiting_world != SWorldRef::invalid_id && room.waiting_world != room.active_world &&
             !room_worlds.insert(room.waiting_world).second))
        { error = "Room worlds must be exclusive and cannot own the main world"; return false; }
    }
    std::unordered_map<std::uint32_t, std::uint32_t> parents;
    std::unordered_set<SEntityHandle, SEntityHandleHash> entrances;
    for (const auto& mount : snapshot.mounts)
    {
        const auto known = [&](SWorldHandle ref) { return std::any_of(snapshot.worlds.begin(), snapshot.worlds.end(), [&](const auto& w) { return w.id == ref.id && w.generation == ref.generation; }); };
        if (!known(mount.parent) || !known(mount.child) || mount.parent == mount.child || mount.child.id == snapshot.main_world || room_worlds.contains(mount.child.id) ||
            !mount.entrance.IsValid() || mount.entrance.world_id != mount.parent.id || mount.entrance.world_instance_generation != mount.parent.generation ||
            !std::isfinite(mount.return_position.x) || !std::isfinite(mount.return_position.y) || !std::isfinite(mount.empty_seconds) ||
            mount.empty_seconds < 0.f || mount.participants.size() > 1024 || !entrances.insert(mount.entrance).second || !parents.emplace(mount.child.id, mount.parent.id).second)
        { error = "Invalid mounted-world identity"; return false; }
    }
    for (const auto& [child, parent] : parents)
    {
        auto next = parent;
        for (std::size_t depth = 0; depth <= parents.size(); ++depth)
        {
            if (next == child || depth >= 32) { error = "Mounted-world cycle or excessive depth"; return false; }
            const auto it = parents.find(next); if (it == parents.end()) break; next = it->second;
        }
    }
    return true;
}

bool IWorldModule::RestoreTopology(const STopologySnapshot& snapshot, std::string& error)
{
    if (!ValidateTopology(snapshot, error)) return false;
    CGameContext* context = GetMainWorld() ? GetMainWorld()->GameContext() : nullptr;
    // 先加载全部缺失地图，再移除旧世界；消费者解析当前主世界句柄，不固定对象地址。
    std::unordered_map<std::uint32_t, std::unique_ptr<CGameWorld>> staged;
    for (const auto& blueprint : snapshot.worlds)
    {
        CGameWorld* existing = FindWorldById(blueprint.id);
        if (existing && existing->GetMapPath() == blueprint.map_path) continue;
        auto world = std::make_unique<CGameWorld>(blueprint.map_path, blueprint.id,
                                                  game_config::detachment_field_cell_size);
        if (!world->GetMap()) { error = "Cannot restore world map " + blueprint.map_path; return false; }
        staged.emplace(blueprint.id, std::move(world));
    }

    std::vector<std::unique_ptr<CGameWorld>> restored;
    restored.reserve(snapshot.worlds.size());
    for (const auto& blueprint : snapshot.worlds)
    {
        std::unique_ptr<CGameWorld> world;
        if (auto fresh = staged.find(blueprint.id); fresh != staged.end()) world = std::move(fresh->second);
        else
            for (auto& existing : m_worlds)
                if (existing && existing->GetId() == blueprint.id) { world = std::move(existing); break; }
        world->ClearEntitiesForRestore();
        world->SetGameContext(nullptr);
        if (!world->RestoreInstanceGeneration(blueprint.generation))
        { error = "Failed to restore validated world identity"; return false; }
        restored.push_back(std::move(world));
    }
    m_worlds = std::move(restored);
    m_persistent_public_worlds.clear();
    for (const auto& blueprint : snapshot.worlds)
        if (blueprint.persistent_public)
            m_persistent_public_worlds.push_back(MakeWorldRef(FindWorldById(blueprint.id)));
    for (const auto& world : m_worlds) world->SetGameContext(context);
    m_main_world_ref = MakeWorldRef(FindWorldById(snapshot.main_world));
    m_rooms.clear();
    m_finished_games.clear();
    m_room_waiting_worlds.clear();
    m_room_empty_seconds.clear();
    m_mount_entries.clear(); m_mount_closes.clear(); m_mounts.clear();
    for (const auto& mount : snapshot.mounts) m_mounts.emplace(mount.child.id, mount);
    for (const auto& room : snapshot.rooms)
    {
        m_rooms.emplace(room.code, MakeWorldRef(FindWorldById(room.active_world)));
        if (room.waiting_world != SWorldRef::invalid_id)
            m_room_waiting_worlds.emplace(room.code, MakeWorldRef(FindWorldById(room.waiting_world)));
        m_room_empty_seconds.emplace(room.code, room.empty_seconds);
    }
    return true;
}

void IWorldModule::Tick(float dt)
{
    Tick(SFrameTime::Synthetic(dt));
}

void IWorldModule::Tick(const SFrameTime& frame)
{
    // A zero-step boundary still commits deferred transfers, mounts and closes;
    // individual worlds skip physics for it. Administrative flushes use this.
    if (!frame.valid || !std::isfinite(frame.simulation_dt) || frame.simulation_dt < 0.f ||
        !std::isfinite(frame.real_elapsed_seconds) || frame.real_elapsed_seconds < 0.0) return;
    // 本帧创建的世界下帧才参与模拟；迁移等待全部源世界完成本帧。
    {
        struct CGuard { bool& value; CGuard(bool& v) : value(v) { value = true; } ~CGuard() { value = false; } } guard(m_simulating_worlds);
        const size_t participating_worlds = m_worlds.size();
        for (size_t i = 0; i < participating_worlds; ++i)
            if (m_worlds[i]) m_worlds[i]->Tick(frame);
    }
    // 全部实体完成源世界模拟后，才提交排队迁移。
    auto requests = std::move(m_deferred_transfers);
    m_deferred_transfers.clear();
    for (const auto& request : requests)
    {
        CGameWorld* source = FindWorldById(request.source.id);
        CGameWorld* destination = FindWorldById(request.destination.id);
        if (!source || !destination || source->GetInstanceGeneration() != request.source.generation ||
            destination->GetInstanceGeneration() != request.destination.generation || !source->GameContext()) continue;
        CPlayer* player = nullptr;
        for (const auto& candidate : source->GameContext()->Players())
            if (candidate && candidate->MatchesSession(request.player)) { player = candidate.get(); break; }
        if (!player || !player->GetEntity() || player->GetEntity()->GetHandle() != request.entity) continue;
        if (request.revive_on_commit)
        {
            auto* corpse = dynamic_cast<CPlayerFlower*>(player->GetEntity());
            if (!corpse || !corpse->m_is_dead || corpse->IsMarkedForDes()) continue;
        }
        const auto result = CWorldTransfer::Move(*player, *source, *destination, request.position);
        if (!result) LOG_WARN("world", "Deferred world transfer rejected: " + result.error);
        else if (request.revive_on_commit)
        {
            auto* revived = dynamic_cast<CPlayerFlower*>(player->GetEntity());
            if (revived && revived->ReviveFromYggdrasil(1.f))
            {
                if (request.world_stay_seconds > 0.f) player->RestrictWorldStay(request.destination, request.world_stay_seconds);
                destination->GameContext()->Scenes().NotifyPlayerWorldChanged(*player);
            }
        }
    }
    UpdateMountedWorlds(frame.real_elapsed_seconds);
    ProcessFinishedGames();
    UpdateRoomLifecycle(frame.real_elapsed_seconds);
}

bool IWorldModule::FinishRoomGame(CGameWorld& world)
{
    const auto ref = MakeWorldRef(&world);
    if (std::none_of(m_rooms.begin(), m_rooms.end(), [&](const auto& room) { return room.second == ref; })) return false;
    if (std::find(m_finished_games.begin(), m_finished_games.end(), ref) == m_finished_games.end()) m_finished_games.push_back(ref);
    return true;
}

void IWorldModule::ProcessFinishedGames()
{
    auto finished = std::move(m_finished_games); m_finished_games.clear();
    std::vector<SWorldRef> retry;
    for (const auto& ref : finished)
    {
        CGameWorld* game = ResolveWorld(ref); if (!game) continue;
        auto room = std::find_if(m_rooms.begin(), m_rooms.end(), [&](const auto& value) { return value.second == ref; });
        if (room == m_rooms.end()) { if (!DestroyWorldById(game->GetId())) retry.push_back(ref); continue; }
        const int code = room->first;
        const auto waiting_ref = m_room_waiting_worlds.find(code);
        CGameWorld* waiting = waiting_ref != m_room_waiting_worlds.end() ? ResolveWorld(waiting_ref->second) : nullptr;
        if (!waiting)
        {
            waiting = CreateWorld(game_config::room_waiting_map_path, world_controller_keys::waiting);
            if (!waiting) { retry.push_back(ref); continue; }
            SWaitingControllerConfig config; config.room_code = code; config.game_map_path = game->GetMapPath();
            config.game_controller_key = std::string(game->GetController()->SnapshotKey());
            config.game_controller_params = game->GetController()->RoomRestartParams(); config.destination_world_id = game->GetId();
            waiting->SetController(std::make_unique<CWaitingController>(config));
            m_room_waiting_worlds[code] = MakeWorldRef(waiting);
        }
        auto* controller = dynamic_cast<CWaitingController*>(waiting->GetController());
        if (!controller) { retry.push_back(ref); continue; }
        if (game->IsRecovering() || waiting->IsRecovering()) { retry.push_back(ref); continue; }
        if (controller->GetConfig().destination_world_id != SWaitingControllerConfig::invalid_world_id) controller->FinishRound();
        bool returned = true;
        for (CPlayer* player : game->Players())
        {
            if (!player || !player->IsAuthenticated()) continue;
            if (player->IsInStartMenu())
            {
                if (!player->SynchronizeGameplayScope(*waiting)) { returned = false; continue; }
                player->RestoreStartMenuState(true, {waiting->GetId(), waiting->GetInstanceGeneration()}, false);
                continue;
            }
            auto* flower = dynamic_cast<CPlayerFlower*>(player->GetEntity());
            if (!flower || flower->IsDead() || flower->IsMarkedForDes())
                flower = dynamic_cast<CPlayerFlower*>(CPlayerLifecycleService{}.SpawnPlayer(*player, *game, EPlayerSpawnReason::Respawn));
            if (!flower) { returned = false; continue; }
            const auto moved = game->TransferPlayerEntityToWorld(*player, *waiting);
            if (!moved || moved.recovering) returned = false;
        }
        if (!returned) { retry.push_back(ref); continue; }
        m_rooms[code] = MakeWorldRef(waiting); m_room_empty_seconds[code] = 0.f;
        if (!DestroyWorldById(game->GetId())) retry.push_back(ref);
    }
    m_finished_games = std::move(retry);
}

bool IWorldModule::DeferWorldTransfer(const SDeferredWorldTransfer& request)
{
    if (!m_simulating_worlds) return false;
    // 同一会话同帧只接受第一个传送请求。
    if (std::none_of(m_deferred_transfers.begin(), m_deferred_transfers.end(), [&](const auto& pending) {
        return pending.player == request.player;
    })) m_deferred_transfers.push_back(request);
    return true;
}

void IWorldModule::ShutDown() {}

CGameWorld* IWorldModule::FindWorldById(std::uint32_t world_id) const
{
    for (const auto& world : m_worlds)
    {
        if (world && world->GetId() == world_id) return world.get();
    }
    return nullptr;
}

std::vector<CGameWorld*> IWorldModule::FindWorldsByMapName(const std::string& map_name) const
{
    std::vector<CGameWorld*> result;
    const std::string target = NormalizeMapName(map_name);
    if (target.empty()) return result;

    for (const auto& world : m_worlds)
    {
        if (!world) continue;
        if (NormalizeMapName(world->GetMapName()) == target || NormalizeMapName(world->GetMapPath()) == target)
            result.push_back(world.get());
    }
    return result;
}

CGameWorld* IWorldModule::FindRandomWorldByMapName(const std::string& map_name) const
{
    std::vector<CGameWorld*> worlds = FindWorldsByMapName(map_name);
    if (worlds.empty()) return nullptr;

    std::uniform_int_distribution<size_t> dist(0, worlds.size() - 1);
    return worlds[dist(GetRng())];
}

CGameWorld* IWorldModule::CreateWorld(const std::string& map_path, std::string_view controller_key,
                                      const CControllerParams& controller_params)
{
    CGameContext* context = nullptr;
    for (const auto& world : m_worlds)
    {
        if (world && world->GameContext())
        {
            context = world->GameContext();
            break;
        }
    }
    if (!context) return nullptr;

    std::uint32_t next_id = 0;
    for (const auto& world : m_worlds)
        if (world) next_id = std::max(next_id, world->GetId() + 1);

    auto world = std::make_unique<CGameWorld>(map_path, next_id, game_config::detachment_field_cell_size);
    if (!world->GetMap())
    {
        LOG_ERROR("world", "CreateWorld failed: cannot load map " + map_path);
        return nullptr;
    }
    if (!controller_key.empty())
    {
        auto controller = CreateWorldController(controller_key, controller_params);
        if (!controller) return nullptr;
        auto config = world->ExtensionConfig();
        config.squads = controller_key != world_controller_keys::waiting;
        config.weather_spawns = controller_key == "world_controller.weather_diurnal_open";
        // 等待世界挂载房间配置扩展；玩法世界不暴露该入口。
        config.room_config = controller_key == world_controller_keys::waiting;
        world->ConfigureExtensions(config);
        if (!world->SetController(std::move(controller))) return nullptr;
    }
    world->SetGameContext(context);

    CGameWorld* raw = world.get();
    m_worlds.emplace_back(std::move(world));
    return raw;
}

CGameWorld* IWorldModule::CreateRoomWorld(const std::string& map_path, std::string_view controller_key, int room_code)
{
    auto existing = m_rooms.find(room_code);
    if (existing != m_rooms.end())
    {
        LOG_WARN("world", "CreateRoomWorld: room code " + std::to_string(room_code) + " already in use");
        return nullptr;
    }

    // 初始只建等待世界，/start 释放玩家时才创建玩法世界。
    CGameWorld* waiting_world = CreateWorld(game_config::room_waiting_map_path, world_controller_keys::waiting);
    if (!waiting_world) return nullptr;

    SWaitingControllerConfig config;
    config.release_policy = EWaitingReleasePolicy::Disabled; // 只能通过 /start 开始。
    config.minimum_player_count = 1;
    config.destination_world_id = SWaitingControllerConfig::invalid_world_id;
    config.game_map_path = map_path;
    config.game_controller_key = std::string(controller_key);
    config.room_code = room_code;
    waiting_world->SetController(std::make_unique<CWaitingController>(config));

    m_rooms[room_code] = MakeWorldRef(waiting_world);
    m_room_waiting_worlds[room_code] = MakeWorldRef(waiting_world);
    LOG_INFO("world", "Room " + std::to_string(room_code) + " created (waiting world " +
                          std::to_string(waiting_world->GetId()) + " on " +
                          game_config::room_waiting_map_path + ", game world " + map_path + " / " +
                          std::string(controller_key) + " created on start)");
    return waiting_world;
}

CGameWorld* IWorldModule::CreateRoomGameWorld(int room_code)
{
    auto room_it = m_rooms.find(room_code);
    if (room_it == m_rooms.end()) return nullptr;

    CGameWorld* waiting_world = ResolveWorld(room_it->second);
    auto* waiting = waiting_world ? dynamic_cast<CWaitingController*>(waiting_world->GetController()) : nullptr;
    if (!waiting) return nullptr;

    const SWaitingControllerConfig& config = waiting->GetConfig();
    if (config.game_map_path.empty() || config.game_controller_key.empty())
    {
        LOG_ERROR("world", "Room " + std::to_string(room_code) + " has no game world blueprint");
        return nullptr;
    }

    CGameWorld* game_world = CreateWorld(config.game_map_path, config.game_controller_key,
                                         config.game_controller_params);
    if (!game_world)
    {
        LOG_ERROR("world", "Room " + std::to_string(room_code) + " failed to create game world on " +
                               config.game_map_path);
        return nullptr;
    }

    m_rooms[room_code] = MakeWorldRef(game_world);
    LOG_INFO("world", "Room " + std::to_string(room_code) + " started: game world " +
                          std::to_string(game_world->GetId()) + " (" + config.game_map_path + " / " +
                          config.game_controller_key + ")");
    return game_world;
}

CGameWorld* IWorldModule::FindRoomWorld(int room_code) const
{
    auto it = m_rooms.find(room_code);
    return it == m_rooms.end() ? nullptr : ResolveWorld(it->second);
}

bool IWorldModule::DestroyWorldById(std::uint32_t world_id)
{
    if (IsSimulationActive()) return false;
    for (size_t i = 0; i < m_worlds.size(); ++i)
    {
        CGameWorld* world = m_worlds[i].get();
        if (!world || world->GetId() != world_id) continue;
        if (world->IsTransitionActive() || world->IsTicking() || world->IsCombatEventActive()) return false;
        if (IsMainWorld(*world))
        {
            LOG_WARN("world", "Refusing to destroy the main world");
            return false;
        }
        const std::string map_path = world->GetMapPath();

        // 双方控制器和源句柄仍有效时迁移；已在移除的实体则安排玩家重生。
        CGameContext* context = world->GameContext();
        CGameWorld* destination = GetMainWorld();
        std::optional<florrbt::Vector2f> return_position;
        if (auto mounted = m_mounts.find(world_id); mounted != m_mounts.end())
        {
            auto* parent = FindWorldById(mounted->second.parent.id);
            if (parent && parent->GetInstanceGeneration() == mounted->second.parent.generation)
            { destination = parent; return_position = mounted->second.return_position; }
        }
        std::vector<std::uint32_t> children;
        for (const auto& [child, mount] : m_mounts) if (mount.parent.id == world_id && mount.parent.generation == world->GetInstanceGeneration()) children.push_back(child);
        for (const auto child : children) if (!DestroyWorldById(child)) return false;
        // 子世界清理会改变容器位置；按身份重新寻找当前世界。
        for (i = 0; i < m_worlds.size() && m_worlds[i].get() != world; ++i) {}
        if (i == m_worlds.size()) return false;
        if (context)
        {
            for (const auto& player : context->Players())
            {
                if (!player) continue;
                if (player->IsInStartMenu() && player->MenuResumeWorld() == SWorldHandle{world->GetId(), world->GetInstanceGeneration()})
                {
                    const bool after_death = player->MenuResumeAfterDeath();
                    if (destination && destination != world && !player->SynchronizeGameplayScope(*destination)) return false;
                    player->ClearMenuResume();
                    if (destination && destination != world)
                    {
                        player->RestoreStartMenuState(true, {destination->GetId(), destination->GetInstanceGeneration()}, after_death);
                    }
                    continue;
                }
                CEntity* entity = player->GetEntity();
                if (!entity || entity->GameWorld() != world) continue;
                if (player->WorldStayScope() == SWorldHandle{world->GetId(), world->GetInstanceGeneration()})
                    player->RestrictWorldStay({}, 0.f);
                if (destination && world->TransferPlayerEntityToWorld(*player, *destination, return_position)) continue;
                // 强制销毁世界单独提交离开事件；被拒绝的迁移尚未修改成员关系。
                if (IGameController* controller = world->GetController())
                    controller->OnPlayerDepartureCommitted(*world, *player, entity);
                entity = player->GetEntity();
                if (entity && entity->GameWorld() == world) entity->MarkForDestroy(EEntityRemovalReason::OwnerRemoved);
            }
        }

        const SWorldRef destroyed_ref = MakeWorldRef(world);
        std::vector<SWorldRef> companion_worlds;
        for (auto it = m_rooms.begin(); it != m_rooms.end();)
        {
            if (it->second == destroyed_ref)
            {
                const int code = it->first;
                const auto waiting = m_room_waiting_worlds.find(code);
                if (waiting != m_room_waiting_worlds.end())
                {
                    if (!(waiting->second == destroyed_ref)) companion_worlds.push_back(waiting->second);
                    m_room_waiting_worlds.erase(waiting);
                }
                m_room_empty_seconds.erase(code);
                it = m_rooms.erase(it);
            }
            else ++it;
        }
        for (auto it = m_room_waiting_worlds.begin(); it != m_room_waiting_worlds.end();)
        {
            if (it->second == destroyed_ref) it = m_room_waiting_worlds.erase(it);
            else ++it;
        }
        m_mounts.erase(world_id);
        m_worlds.erase(m_worlds.begin() + static_cast<std::ptrdiff_t>(i));
        LOG_INFO("world", "Destroyed world id=" + std::to_string(world_id) + " (" + map_path + ")");
        // 等待世界沿用相同迁移清理路径；离开钩子后重新校验世界代数。
        for (const SWorldRef& companion : companion_worlds)
            if (CGameWorld* remaining = ResolveWorld(companion)) DestroyWorldById(remaining->GetId());
        return true;
    }
    LOG_WARN("world", "DestroyWorldById: world " + std::to_string(world_id) + " not found");
    return false;
}

int IWorldModule::NextRoomCode() const
{
    for (int attempt = 0; attempt < 64; ++attempt)
    {
        const int code = 1000 + static_cast<int>(GetLimitedRng(0.f, 9000.f));
        if (m_rooms.find(code) == m_rooms.end()) return code;
    }
    return -1;
}

void IWorldModule::UpdateRoomLifecycle(double real_elapsed_seconds)
{
    if (m_rooms.empty()) return;

    std::vector<int> idle_room_codes;
    std::vector<int> retired_waiting_worlds;
    for (const auto& [room_code, active_ref] : m_rooms)
    {
        CGameWorld* active_world = ResolveWorld(active_ref);
        auto waiting_it = m_room_waiting_worlds.find(room_code);
        CGameWorld* waiting_world = waiting_it != m_room_waiting_worlds.end() ? ResolveWorld(waiting_it->second) : nullptr;

        const bool has_separate_waiting = waiting_world && waiting_world != active_world;
        const size_t waiting_players = has_separate_waiting ? AffiliatedPlayerCount(*waiting_world) : 0;
        const size_t player_count = (active_world ? AffiliatedPlayerCount(*active_world) : 0) + waiting_players;

        // 空等待房间可独立回收，但不能清理仍有玩家的等待房间。
        const bool retained = active_world && active_world->GetController() && active_world->GetController()->RetainsWaitingRoom();
        if (has_separate_waiting && waiting_players == 0 && !retained) retired_waiting_worlds.push_back(room_code);

        if (player_count > 0)
        {
            m_room_empty_seconds[room_code] = 0.f;
            continue;
        }

        float& empty_seconds = m_room_empty_seconds[room_code];
        empty_seconds = static_cast<float>(std::min(static_cast<double>((std::numeric_limits<float>::max)()),
            static_cast<double>(empty_seconds) + real_elapsed_seconds));
        if (empty_seconds >= game_config::room_idle_destroy_seconds) idle_room_codes.push_back(room_code);
    }

    for (int room_code : retired_waiting_worlds)
        DestroyRoomWaitingWorld(room_code);
    for (int room_code : idle_room_codes)
        DestroyRoom(room_code);
}

void IWorldModule::DestroyRoomWaitingWorld(int room_code)
{
    auto waiting_it = m_room_waiting_worlds.find(room_code);
    if (waiting_it == m_room_waiting_worlds.end()) return;

    CGameWorld* waiting_world = ResolveWorld(waiting_it->second);
    if (waiting_world && IsMainWorld(*waiting_world))
    {
        LOG_ERROR("world", "Refusing to retire the main world through a room reference");
        return;
    }
    m_room_waiting_worlds.erase(waiting_it);
    if (!waiting_world) return;
    const std::uint32_t waiting_world_id = waiting_world->GetId();

    DestroyWorldById(waiting_world_id);
    LOG_INFO("world", "Room " + std::to_string(room_code) + " waiting world " +
                          std::to_string(waiting_world_id) + " retired");
}

void IWorldModule::DestroyRoom(int room_code)
{
    auto room_it = m_rooms.find(room_code);
    if (room_it == m_rooms.end()) return;
    CGameWorld* active_world = ResolveWorld(room_it->second);
    m_rooms.erase(room_it);

    auto waiting_it = m_room_waiting_worlds.find(room_code);
    CGameWorld* waiting_world =
        waiting_it != m_room_waiting_worlds.end() ? ResolveWorld(waiting_it->second) : nullptr;
    if (waiting_it != m_room_waiting_worlds.end()) m_room_waiting_worlds.erase(waiting_it);
    m_room_empty_seconds.erase(room_code);

    std::vector<CGameWorld*> doomed_worlds;
    if (waiting_world) doomed_worlds.push_back(waiting_world);
    if (active_world && active_world != waiting_world) doomed_worlds.push_back(active_world);

    for (CGameWorld* world : doomed_worlds)
    {
        if (!world) continue;
        if (IsMainWorld(*world))
        {
            LOG_ERROR("world", "Refusing to destroy the main world through a room reference");
            continue;
        }
        DestroyWorldById(world->GetId());
    }
    LOG_INFO("world", "Room " + std::to_string(room_code) + " destroyed (empty for " +
                          std::to_string(game_config::room_idle_destroy_seconds) + "s)");
}
