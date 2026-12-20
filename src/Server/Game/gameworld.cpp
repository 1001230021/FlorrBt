#include "gameworld_internal.h"
#include "../../Engine/map_tools.h"

using namespace gameworld_detail;

CGameWorld::CGameWorld() : CGameWorld(game_config::lobby_map_path, 0) {}

CGameWorld::CGameWorld(const std::string& path, std::uint32_t world_id)
    : CGameWorld(path, world_id, game_config::detachment_field_cell_size)
{
}

CGameWorld::CGameWorld(const std::string& path, std::uint32_t world_id, int detachment_cell_size)
    : m_world_id(world_id), m_map(LoadMapFromTmj(path)), m_map_path(std::filesystem::path(path).generic_string()),
      m_spatial_grid(
          game_config::spatial_grid_cell_size, [](const CEntity& entity) { return entity.Pos(); },
          [](const CEntity& entity) { return entity.Id(); }, [this](int id) { return GetEntity(id); },
          [](const CEntity& entity) { return entity.Id() >= 0; }),
      m_wall_grid(
          game_config::spatial_grid_cell_size,
          [](const FlorrBtMap::Wall& wall) { return florrbt::Vector2f{ wall.center.x, wall.center.y }; },
          [](const FlorrBtMap::Wall& wall) { return wall.id; }, [this](int id) { return GetWall(id); },
          [](const FlorrBtMap::Wall& wall) { return wall.id >= 0; }),
      m_detachment_field(detachment_cell_size)
{
    m_normal_entity_radius_limit =
        std::max(game_config::spatial_grid_cell_size * game_config::spatial_grid_large_radius_cell_multiplier,
                 game_config::default_horizon * game_config::spatial_grid_large_radius_horizon_multiplier);
    if (!m_map) LOG_ERROR("gameworld", "Failed to load map: " + path);
    if (m_map) m_spawn_zone_bounds = florrbt::BuildSpawnZoneBounds(m_map->zones);
    m_terrain.ResetForMap();
    BuildWallGrid();
    SpawnMapPortals();
    m_extension_config = map_declarations::ExtensionsForMap(m_map_path);
    SetController(CreateWorldController(map_declarations::ControllerKeyForMap(m_map_path)));
}

CGameWorld::~CGameWorld()
{
    // 玩法停用由世界析构统一负责，房间删除和服务器退出遵循同一路径。
    if (m_p_controller)
    {
        m_p_controller->OnDeactivate(*this);
        m_p_controller.reset();
    }

    // 实体存储释放前先解除玩家的世界绑定，避免后续网络或天赋更新解析已释放世界。
    if (m_p_game_context)
    {
        for (const auto& player : m_p_game_context->Players())
        {
            if (!player) continue;
            player->ClearOwnedEntityFromWorld(this);
        }
    }
    m_cleanup_entities.clear();
    m_always_tick_entities.clear();
    m_conditional_tick_entities.clear();
    m_large_entities.clear();
    m_live_entities.clear();
    m_p_entities.clear();
    if (m_p_game_context)
    {
        m_p_game_context->NaturalSpawnPopulation().Invalidate();
        m_p_game_context->Extensions().DetachWorld({GetId(), GetInstanceGeneration()});
    }
}

void CGameWorld::SetGameContext(CGameContext* context)
{
    if (m_transition_active) return;
    if (m_p_game_context == context) return;
    if (m_p_game_context)
    {
        m_p_game_context->NaturalSpawnPopulation().Invalidate();
        m_p_game_context->Extensions().DetachWorld({GetId(), GetInstanceGeneration()});
    }
    m_p_game_context = context;
    if (context) context->NaturalSpawnPopulation().Invalidate();
    m_extensions = context ? context->Extensions().AttachWorld(*this, m_extension_config) : CExtensionView{};
}

void CGameWorld::ConfigureExtensions(SWorldExtensionConfig config)
{
    if (m_transition_active) return;
    if (m_p_game_context) m_extensions = m_p_game_context->Extensions().AttachWorld(*this, config);
    m_extension_config = config;
}

std::vector<CPlayer*> CGameWorld::Players() const
{
    std::vector<CPlayer*> result;
    if (m_p_game_context)
        for (const auto& player : m_p_game_context->Players())
            if (player && player->GetWorld() == this)
                result.push_back(player.get());
    return result;
}

SControllerChangeResult CGameWorld::SetController(std::unique_ptr<IGameController> controller, bool notify_players)
{
    if (m_tick_active || IsCombatEventActive()) return {false, false, "玩法切换必须在模拟帧边界提交"};
    if (m_transition_active) return {false, false, "玩法切换不能重入"};
    const auto players = notify_players ? Players() : std::vector<CPlayer*>{};
    std::vector<bool*> participants{&m_transition_active};
    participants.reserve(players.size() + 1);
    for (auto* player : players) participants.push_back(&player->m_transition_active);
    struct CGuard
    {
        const std::vector<bool*>& flags;
        explicit CGuard(const std::vector<bool*>& values) : flags(values) { for (auto* value : flags) *value = true; }
        ~CGuard() { for (auto* value : flags) *value = false; }
    } guard(participants);
    CWorldPreparation preparation(*this);
    std::vector<std::unique_ptr<CPlayer::SPreparedGameplayScope>> progress;
    try
    {
        std::string error;
        if (controller && !controller->PrepareActivation(preparation, error))
            return {false, false, error.empty() ? "无法准备玩法资源" : error};
        progress.reserve(players.size());
        for (auto* player : players)
        {
            auto prepared = player->PrepareGameplayScope(*this, controller.get(), player->GetEntity(), error);
            if (!prepared) return {false, false, error};
            progress.push_back(std::move(prepared));
        }
    }
    catch (const std::exception& error) { return {false, false, error.what()}; }
    catch (...) { return {false, false, "玩法准备发生未知异常"}; }

    bool committed = false;
    try
    {
        if (m_p_controller)
            for (auto* player : players)
                m_p_controller->OnPlayerDepartureCommitted(*this, *player, player->GetEntity());
        if (m_p_controller) m_p_controller->OnDeactivate(*this);
        m_passive_deadlines.Clear();
        m_tick_policy = ETickPolicy::FullSimulation;
        m_p_controller = std::move(controller);
        preparation.Commit();
        committed = true;
        if (m_p_controller) m_p_controller->OnActivate(*this);
        for (auto& prepared : progress) prepared->Commit();
        for (auto* player : players)
            if (m_p_controller) m_p_controller->OnPlayerArrivalCommitted(*this, *player);
        m_recovery_error.clear();
        for (auto* player : players)
            if (m_p_game_context) m_p_game_context->Scenes().NotifyPlayerRulesChanged(*player);
        return {true, false, {}};
    }
    catch (const std::exception& error) { EnterRecovery(error.what()); }
    catch (...) { EnterRecovery("玩法提交回调发生未知异常"); }
    return {committed, true, m_recovery_error};
}

void CGameWorld::EnterRecovery(std::string error)
{
    m_recovery_error = error.empty() ? "房间状态需要恢复" : std::move(error);
    LOG_ERROR("world", "房间 " + std::to_string(GetId()) + " 已停止模拟：" + m_recovery_error);
    if (!m_p_game_context) return;
    if (auto* chat = m_p_game_context->Extensions().Globals().Find<IChatService>())
        for (auto* player : Players())
        {
            player->ResetControlledMob();
            chat->SendSystem(*player, "房间暂不可用，请等待管理员恢复。");
        }
}

void CGameWorld::SpawnMapPortals()
{
    if (!m_map || (m_p_controller && !m_p_controller->AllowsMapPortals())) return;

    for (const FlorrBtMap::Warp& warp : m_map->warps)
    {
        if (warp.goal.empty()) continue;
        float radius = warp.radius > 0.f ? warp.radius : game_config::portal_radius;
        auto portal = std::make_unique<CPortal>(this, florrbt::Vector2f{ warp.x, warp.y }, radius, warp.goal);
        portal->SetFromPointName(warp.point.empty() ? warp.name : warp.point);
        const auto at = portal->Pos();
        const bool pallid_gate = portal->IsPallidGate();
        if (pallid_gate)
        {
            if (GetMapName() == "pallid_trial") PopulatePallidTrial(*this, at);
            continue;
        }
        InsertEntity(std::move(portal));
    }
}

SPlayerTransitionResult CGameWorld::TransferPlayerEntityToWorld(CPlayer& player, CGameWorld& target_world,
    std::optional<florrbt::Vector2f> target_pos, std::optional<std::string> from)
{
    const auto rng_before = GetRng();
    if (from && !from->empty())
        if (auto point = target_world.FindWarpPoint(*from)) target_pos = point;
    if (!target_pos) target_pos = PickDefaultTransferSpawnPosition(target_world);
    auto result = CWorldTransfer::Move(player, *this, target_world, *target_pos);
    if (!result && !result.deferred) GetRng() = rng_before;
    return result;
}

SPlayerTransitionResult CGameWorld::TransferPlayerEntityToWorld(CPlayer& player, CGameWorld& target_world,
                                                               const std::string& from)
{
    return TransferPlayerEntityToWorld(player, target_world, std::nullopt, from);
}
