#include "network_module_internal.h"
#include "../Game/gameworld.h"

using namespace network_module_detail;

CPlayer* INetworkModule::FindPlayerById(uint32_t player_id) const
{
    const auto found = m_players_by_id.find(player_id);
    return found == m_players_by_id.end() ? nullptr : found->second;
}

bool INetworkModule::InsertPlayer(std::unique_ptr<CPlayer> player)
{
    if (!player || m_players_by_id.contains(player->GetId())) return false;
    // 先完成所有可能抛异常的分配，再将唯一所有权移入容器。
    if (m_players.size() == m_players.capacity())
        m_players.reserve(std::max<size_t>(8, m_players.size() * 2));
    m_players_by_id.emplace(player->GetId(), player.get());
    m_players.push_back(std::move(player));
    return true;
}

void INetworkModule::ResetSceneForStartMenu(CPlayer& player)
{
    DropQueuedSnapshots(player);
    ResetSnapshotState(player);
    m_pending_scene_syncs.erase(player.GetId());
    m_feature_states.erase(player.GetId());
    m_mob_info_budgets.erase(player.GetId());
    player.m_logged_missing_entity = false;
}

void INetworkModule::ClearPlayersForRestore()
{
    m_server.AccountLinks().ShutDown();
    m_feature_states.clear();
    m_detachment_field_publications.clear();
    m_mob_info_budgets.clear();
    m_economy_replies.clear();
    for (const auto& player : m_players)
        if (player && player->IsTransitionActive()) throw std::logic_error("Cannot replace sessions during a transition");
    m_server.Reports().CancelPending();
    m_pending_scene_syncs.clear();
    m_rcon_authorizations.clear();
    m_dev_debug->Reset();
    m_pending_connections.clear();
    for (const auto& player : m_players)
        if (player) ClearPendingEmailAuthentication(player->GetId());
    m_pending_auth_requests.clear();
    m_pending_registration_commits.clear();
    m_player_auth_requests.clear();
    m_active_auth_accounts.clear();
    m_pending_verified_logins.clear();
    m_email_delivery_requests.clear();
    m_proxy_header_pending.clear();
    m_auth_deadlines.clear();
    m_auth_failures.clear();
    m_players_by_id.clear();
    m_players.clear();
    m_client_snapshot_states.clear();
    m_free_player_ids.clear();
    m_next_player_id = 1;
}

bool INetworkModule::InsertRestoredPlayer(std::unique_ptr<CPlayer> player)
{
    if (!player || player->GetId() == 0 ||
        player->GetId() >= static_cast<std::uint32_t>(std::numeric_limits<int>::max()) ||
        FindPlayerById(player->GetId())) return false;
    if (CEntity* entity = player->GetEntity())
    {
        if (!dynamic_cast<CMobBase*>(entity)) return false;
        for (const auto& existing : m_players)
            if (existing && existing->GetEntity() == entity) return false;
    }
    m_free_player_ids.erase(static_cast<int>(player->GetId()));
    return InsertPlayer(std::move(player));
}

void INetworkModule::FinalizePlayerRestore()
{
    m_free_player_ids.clear();
    // 恢复的 ID 可以稀疏；按需寻找较小空闲 ID，不展开整个空洞区间。
    m_next_player_id = 1;
}

bool INetworkModule::KickPlayer(uint32_t player_id, const std::string& reason)
{
    if (CAccountDataStore::IsEconomyOperationActive()) return false;
    for (size_t i = 0; i < m_players.size(); ++i)
    {
        if (!m_players[i] || m_players[i]->GetId() != player_id) continue;
        if (m_players[i]->IsTransitionActive() || (m_players[i]->GetEntity() &&
            m_players[i]->GetEntity()->GameWorld()->IsTransitionActive())) return false;
        DropPlayer(i, reason);
        return true;
    }
    return false;
}

void INetworkModule::BanPlayerIp(uint32_t player_id, float seconds)
{
    CPlayer* player = FindPlayerById(player_id);
    if (!player || player->GetRemoteAddress().empty()) return;

    m_ip_bans.push_back({ player->GetRemoteAddress(), seconds });
    KickPlayer(player_id, "IP banned");
}

void INetworkModule::BanName(const std::string& name, float seconds)
{
    std::string target = ToLower(name);
    m_name_bans.push_back({ target, seconds });
    for (size_t i = 0; i < m_players.size();)
    {
        CPlayer* player = m_players[i].get();
        if (player && ToLower(player->GetAccountName()) == target)
        {
            if (player->IsTransitionActive()) { ++i; continue; }
            DropPlayer(i, "name banned");
            continue;
        }
        ++i;
    }
}

bool INetworkModule::IsIpBanned(const std::string& ip) const
{
    for (const auto& [banned_ip, timer] : m_ip_bans)
    {
        if (banned_ip == ip && (timer < 0.f || timer > 0.f)) return true;
    }
    return false;
}

bool INetworkModule::IsNameBanned(const std::string& name) const
{
    std::string target = ToLower(name);
    for (const auto& [banned_name, timer] : m_name_bans)
    {
        if (banned_name == target && (timer < 0.f || timer > 0.f)) return true;
    }
    return false;
}

bool INetworkModule::AssignPlayerEntity(uint32_t player_id, CGameWorld& world, int entity_id)
{
    CPlayer* player = FindPlayerById(player_id);
    CEntity* entity = world.GetEntity(entity_id);
    if (!player || !entity) return false;
    for (const auto& other : m_players)
        if (other && other.get() != player && other->GetEntity() == entity) return false;
    return static_cast<bool>(CWorldTransfer::Possess(*player, world, entity->GetHandle()));
}

CGameContext* INetworkModule::GameContext() const { return m_server.GameContext(); }

void INetworkModule::NotifyPlayerWorldChanged(CPlayer& player)
{
    m_player_lifecycle_service.NotifyPlayerWorldChanged(player, *this);
}

void INetworkModule::NotifyPlayerRulesChanged(CPlayer& player)
{
    // 更换控制器不创建新场景，只可靠刷新归属、背包及图鉴。
    NotifyPlayerStateChanged(player);
}

void INetworkModule::NotifyPlayerStateChanged(CPlayer& player)
{
    QueuePlayerState(player);
}

CPlayer* INetworkModule::FindReconnectablePlayer(const std::string& account_name, const CPlayer* pending_player) const
{
    for (const auto& player : m_players)
    {
        if (!player || player.get() == pending_player) continue;
        if (!player->IsAuthenticated()) continue;
        if (player->GetAccountName() != account_name) continue;
        if (!player->IsConnected() && !player->IsTimedOut()) return player.get();
    }
    return nullptr;
}

void INetworkModule::TickTimeouts(float dt)
{
    const auto now = std::chrono::steady_clock::now();
    for (size_t i = 0; i < m_players.size();)
    {
        CPlayer* player = m_players[i].get();
        if (!player)
        {
            m_players.erase(m_players.begin() + i);
            continue;
        }

        if (player->IsConnected() && !player->IsAuthenticated())
        {
            const auto deadline = m_auth_deadlines.find(player->GetId());
            if (deadline != m_auth_deadlines.end() && now >= deadline->second)
            {
                DropPlayer(i, "authentication timed out");
                continue;
            }
        }

        if (m_server.HasFrameTime()) player->TickTimeout(m_server.GetFrameTime());
        else player->TickTimeout(dt);
        if (player->IsTimedOut())
        {
            DropPlayer(i, "timed out");
            continue;
        }
        ++i;
    }
}

void INetworkModule::TickBans(float dt)
{
    auto tick = [dt](auto& bans) {
        for (auto& [key, timer] : bans)
        {
            (void)key;
            if (timer > 0.f) timer -= dt;
        }
        bans.erase(std::remove_if(
                       bans.begin(), bans.end(),
                       [](const auto& ban) { return ban.second == 0.f || (ban.second > -1.f && ban.second <= 0.f); }),
                   bans.end());
    };

    tick(m_ip_bans);
    tick(m_name_bans);
}

void INetworkModule::DropPlayer(size_t index, const std::string& reason)
{
    if (index >= m_players.size() || !m_players[index]) return;

    CPlayer& player = *m_players[index];
    m_detachment_field_publications.erase(player.GetId());
    CCharacterService::SaveLocation(player);
    m_pending_scene_syncs.erase(player.GetId());
    m_rcon_authorizations.erase(player.GetId());
    LOG_INFO("network", "Player " + std::to_string(player.GetId()) + " dropped: " + reason);
    CancelAuthenticationRequest(player.GetId());
    ClearPendingEmailAuthentication(player.GetId());
    ResetSnapshotState(player);
    m_proxy_header_pending.erase(player.GetId());
    m_auth_deadlines.erase(player.GetId());
    CEntity* entity = player.GetEntity();
    CGameWorld* player_world = entity ? entity->GameWorld() : nullptr;
    if (player.IsAuthenticated() && player_world)
        if (IGameController* controller = player_world->GetController())
            controller->OnPlayerDepartureCommitted(*player_world, player, entity);
    // 离开钩子可能已经清除了旧受控实体。
    entity = player.GetEntity();
    if (auto* flower = dynamic_cast<CPlayerFlower*>(entity))
        flower->PrepareRespawnDestroy(EEntityRemovalReason::Despawned);
    else if (auto* mob = dynamic_cast<CMobBase*>(entity))
    {
        std::unique_ptr<IController> autonomous;
        try
        {
            if (!mob->IsMarkedForDes() && !mob->IsDead())
                if (const auto* prototype = FindMobPrototype(mob->GetMobType()); prototype && prototype->m_controller_factory)
                    autonomous = prototype->m_controller_factory(mob->GetRarity());
        }
        catch (const std::exception& exception) { LOG_ERROR("network", "NPC control release preparation failed: " + std::string(exception.what())); }
        player.ResetControlledMob(); player.SetOwnedEntity(nullptr);
        mob->ReleasePlayerControl(std::move(autonomous));
    }
    else if (entity) entity->MarkForDestroy(EEntityRemovalReason::Despawned);
    FreePlayerId(player.GetId());
    m_players_by_id.erase(player.GetId());
    m_server.AccountLinks().CancelSession(player.SessionRef());
    m_feature_states.erase(player.GetId());
    m_mob_info_budgets.erase(player.GetId());
    m_players.erase(m_players.begin() + index);
}

int INetworkModule::GetNewPlayerId()
{
    if (!m_free_player_ids.empty())
    {
        int id = *m_free_player_ids.begin();
        m_free_player_ids.erase(m_free_player_ids.begin());
        return id;
    }
    while (m_next_player_id < std::numeric_limits<int>::max() &&
           FindPlayerById(static_cast<std::uint32_t>(m_next_player_id)))
        ++m_next_player_id;
    if (m_next_player_id == std::numeric_limits<int>::max()) return -1;
    return m_next_player_id++;
}

void INetworkModule::FreePlayerId(int id)
{
    if (id > 0 && id < std::numeric_limits<int>::max()) m_free_player_ids.insert(id);
}
