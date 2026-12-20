#include "mob_pvp_controller.h"
#include "../../entities/flower.h"
#include "../../entities/mob.h"
#include "../../gameworld.h"
#include "../../player.h"
#include "../../gamecontext.h"
#include "../../states/states.h"
#include "../../entities/portal.h"
#include "../../systems/player_lifecycle_service.h"
#include "../../extensions/extension_services.h"
#include "../../../../Shared/config/mob_config.h"
#include "../../../../Shared/config/petal_config.h"
#include "../../../../Shared/tools.h"
#include "../../../HotReload/snapshot_archive.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <random>
#include <stdexcept>
#include <chrono>

namespace
{
constexpr float kMobSpawnClearance = 24.f;
constexpr int kSpawnPositionAttempts = 24;

florrbt::Vector2f MapSize(const CGameWorld& world)
{
    const FlorrBtMap* map = world.GetMap();
    if (!map) return {0.f, 0.f};
    return {static_cast<float>(map->width * map->tile_width), static_cast<float>(map->height * map->tile_height)};
}

florrbt::Vector2f ClampToMap(const CGameWorld& world, florrbt::Vector2f pos)
{
    const florrbt::Vector2f size = MapSize(world);
    return {std::clamp(pos.x, kMobSpawnClearance, std::max(kMobSpawnClearance, size.x - kMobSpawnClearance)),
            std::clamp(pos.y, kMobSpawnClearance, std::max(kMobSpawnClearance, size.y - kMobSpawnClearance))};
}

florrbt::Vector2f RandomMapPosition(const CGameWorld& world)
{
    const florrbt::Vector2f size = MapSize(world);
    std::uniform_real_distribution<float> x(0.f, std::max(1.f, size.x));
    std::uniform_real_distribution<float> y(0.f, std::max(1.f, size.y));
    return {x(GetRng()), y(GetRng())};
}

// 显式坐标落在墙里时沿固定方向寻找最近的可站立点，避免生物生成即卡住。
florrbt::Vector2f FreePositionNear(CGameWorld& world, florrbt::Vector2f pos)
{
    pos = ClampToMap(world, pos);
    if (!world.CircleBlockedByWall(pos, kMobSpawnClearance)) return pos;
    constexpr float step = 64.f;
    for (int ring = 1; ring <= 4; ++ring)
        for (int direction = 0; direction < 8; ++direction)
        {
            const float angle = static_cast<float>(direction) * 3.14159265f / 4.f;
            const florrbt::Vector2f candidate =
                ClampToMap(world, {pos.x + std::cos(angle) * step * ring, pos.y + std::sin(angle) * step * ring});
            if (!world.CircleBlockedByWall(candidate, kMobSpawnClearance)) return candidate;
        }
    return pos;
}
}

CMobPvpController::CMobPvpController(const CControllerParams& params)
{
    m_max_mobs = std::clamp(params.GetInt("max_mobs", game_config::mob_pvp_max_mobs), 0, kMobPvpMaxMobs);
    std::string error;
    if (!ParseMobPvpEntries(params.Get("entries"), m_entries, error))
        throw std::invalid_argument(error);
    if (!ValidateMobPvpEntries(m_entries, error))
        throw std::invalid_argument(error);
    if (m_entries.size() > static_cast<std::size_t>(m_max_mobs)) throw std::invalid_argument("生成表条目不能超过生物总数");
}

std::string_view CMobPvpController::SnapshotKey() const
{
    return "world_controller.mob_pvp";
}

std::vector<SControllerParamInfo> CMobPvpController::ParamSchema() const
{
    SControllerParamInfo max_mobs;
    max_mobs.key = "max_mobs";
    max_mobs.type = EControllerParamType::Int;
    max_mobs.config_default = "mob_pvp_max_mobs";
    max_mobs.description = "地图生成时生成的生物总数（0–64）";
    max_mobs.has_range = true;
    max_mobs.min_value = 0.0;
    max_mobs.max_value = kMobPvpMaxMobs;
    max_mobs.step = 1.0;
    max_mobs.control = "number";
    return {max_mobs};
}

void CMobPvpController::OnActivate(CGameWorld& world)
{
    m_contenders.clear(); m_members.clear(); m_started = m_settled = false;
    world.ForEachEntity([](CEntity* entity) {
        if (dynamic_cast<CPortal*>(entity)) entity->MarkForDestroy(EEntityRemovalReason::Replaced);
    });
    m_bodies.assign(m_entries.size(), {}); m_claimed.assign(m_entries.size(), false);
    m_spawn_pending = true;
}

void CMobPvpController::SpawnInitialMobs(CGameWorld& world)
{
    m_bodies.assign(m_entries.size(), SEntityHandle{});
    m_claimed.assign(m_entries.size(), false);
    if (m_max_mobs <= 0 || !world.GetMap()) return;
    int spawned = 0;
    for (std::size_t index = 0; index < m_entries.size(); ++index)
    {
        if (spawned >= m_max_mobs) break;
        const SMobPvpEntry& entry = m_entries[index];
        if (!IsMobTypeSpawnable(entry.mob)) continue;
        if (CEntity* body = SpawnMob(world, entry.mob, entry.rarity, entry.team,
                                     FreePositionNear(world, {entry.x, entry.y})))
        {
            m_bodies[index] = body->GetHandle();
            ++spawned;
        }
    }

    // 剩余名额随机补足；只有配置表小于总上限时才会走到这里。
    const std::vector<EMobType> pool = SpawnableMobTypes();
    if (pool.empty()) return;
    std::uniform_int_distribution<std::size_t> pick(0, pool.size() - 1);
    int attempts = 0;
    while (spawned < m_max_mobs && attempts++ < m_max_mobs * 8)
    {
        const EMobType type = pool[pick(GetRng())];
        if (SpawnMob(world, type, ERarity::Common, 0, FreePositionNear(world, RandomMapPosition(world))))
            ++spawned;
    }
}

void CMobPvpController::OnTickCompleted(CGameWorld& world)
{
    if (m_spawn_pending) { m_spawn_pending = false; SpawnInitialMobs(world); }
    if (m_settled)
    {
        if (world.GameContext()) world.GameContext()->Worlds().FinishRoomGame(world);
        return;
    }
    if (world.GameContext())
        std::erase_if(m_members, [&](const auto& member) {
            const auto* player = world.GameContext()->PlayerDirectory().FindPlayerById(member.player.id);
            return !player || !player->MatchesSession(member.player) || player->GetWorld() != &world;
        });
    for (CPlayer* player : world.Players())
    {
        if (!player || !player->IsAuthenticated() || player->IsInStartMenu()) continue;
        m_started = true;
        auto member = std::find_if(m_members.begin(), m_members.end(), [&](const auto& value) { return player->MatchesSession(value.player); });
        if (member == m_members.end())
        {
            SMember joined{player->SessionRef(), {}, {}};
            for (std::size_t index = 0; index < m_entries.size(); ++index)
            {
                if (index >= m_bodies.size() || m_claimed[index] || m_entries[index].player != player->GetAccountName()) continue;
                auto* mob = dynamic_cast<CMobBase*>(world.ResolveEntity(m_bodies[index]));
                if (!mob || mob->IsDead() || mob->IsMarkedForDes() || mob->HasPlayerControlLease()) continue;
                const auto previous = player->GetEntity() ? player->GetEntity()->GetHandle() : SEntityHandle{};
                const auto result = CWorldTransfer::Possess(*player, world, mob->GetHandle());
                if (!result.committed || result.deferred) continue;
                m_claimed[index] = true; joined.body = mob->GetHandle(); joined.position = mob->Pos();
                for (auto& contender : m_contenders)
                    if (contender.body == joined.body) contender.player_name = player->GetName();
                if (auto* flower = dynamic_cast<CPlayerFlower*>(world.ResolveEntity(previous)))
                    flower->PrepareRespawnDestroy(EEntityRemovalReason::Replaced);
                break;
            }
            m_members.push_back(std::move(joined)); member = std::prev(m_members.end());
        }
        CEntity* body = world.ResolveEntity(member->body);
        if (body && !body->IsDead() && !body->IsMarkedForDes() && player->GetEntity() == body)
            member->position = body->Pos();
        else
        {
            if (!member->spectating && world.GameContext())
                if (auto* chat = world.GameContext()->Extensions().Globals().Find<IChatService>())
                    chat->SendSystem(*player, "已进入旁观，等待本局结束后返回等待房。");
            member->spectating = true;
            MakeSpectator(world, *player);
        }
    }
    if (!m_started) return;
    std::optional<std::size_t> winner;
    bool contested = false;
    for (std::size_t index = 0; index < m_contenders.size(); ++index)
    {
        CEntity* body = world.ResolveEntity(m_contenders[index].body);
        if (!body || body->IsDead() || body->IsMarkedForDes()) continue;
        if (!winner) winner = index;
        else if (m_contenders[index].team == 0 || m_contenders[index].team != m_contenders[*winner].team)
        { contested = true; break; }
    }
    if (contested) return;
    m_settled = true;
    if (!winner) Announce(world, "生物乱斗结束：平局。");
    else
    {
        const int team = m_contenders[*winner].team;
        Announce(world, team ? "生物乱斗结束：队伍 " + std::to_string(team) + " 获胜！" : "生物乱斗结束：自由混战胜者已产生！");
        for (std::size_t index = 0; index < m_contenders.size(); ++index)
            if (team ? m_contenders[index].team == team : index == *winner)
                Announce(world, "胜方成员：" + (m_contenders[index].player_name.empty()
                    ? std::string(GetMobTypeName(m_contenders[index].type)) : m_contenders[index].player_name));
    }
    for (CPlayer* player : world.Players())
        if (player && player->IsAuthenticated() && !player->IsInStartMenu()) MakeSpectator(world, *player);
    if (world.GameContext()) world.GameContext()->Worlds().FinishRoomGame(world);
}

CEntity* CMobPvpController::SpawnMob(CGameWorld& world, EMobType type, ERarity rarity, int team,
                                     florrbt::Vector2f pos)
{
    std::unique_ptr<CMobBase> mob = CreateMob(type, &world, pos, rarity, false, false);
    if (!mob) return nullptr;
    // 统一以 Expensive 标记出场：技能资格全开，数值与技能参数取实际品质。
    mob->MarkExpensive(true);
    CEntity* entity = world.InsertEntity(std::move(mob));
    if (!entity) return nullptr;
    entity->SetTeam(team);
    m_contenders.push_back({entity->GetHandle(), team, type, {}});
    return entity;
}

bool CMobPvpController::ForcesPrimordialNullificationFor(const CEntity& entity) const
{ return dynamic_cast<const CPlayerFlower*>(&entity) != nullptr; }

std::vector<std::string_view> CMobPvpController::SelectableRoomMaps() const
{ return {"data/maps/pvp_altar.tmj", "data/maps/ctf_verge.tmj", "data/maps/test.tmj"}; }

CControllerParams CMobPvpController::RoomRestartParams() const
{
    CControllerParams result; result.Set("max_mobs", std::to_string(m_max_mobs));
    result.Set("entries", SerializeMobPvpEntries(m_entries)); return result;
}

void CMobPvpController::MakeSpectator(CGameWorld& world, CPlayer& player)
{
    auto* flower = dynamic_cast<CPlayerFlower*>(player.GetEntity());
    if (!flower || flower->IsDead() || flower->IsMarkedForDes())
    {
        flower = dynamic_cast<CPlayerFlower*>(CPlayerLifecycleService{}.SpawnPlayer(player, world, EPlayerSpawnReason::Respawn));
        if (!flower) return;
        if (world.GameContext()) world.GameContext()->Scenes().NotifyPlayerStateChanged(player);
    }
    OnPlayerEntityReady(world, player, *flower, EPlayerSpawnReason::Respawn);
}

void CMobPvpController::OnPlayerEntityReady(CGameWorld&, CPlayer&, CPlayerFlower& flower, EPlayerSpawnReason)
{
    flower.SetTeam(255);
    for (std::size_t index = 0; index < flower.GetSlots().size(); ++index) flower.SetBanned(true, static_cast<int>(index));
    flower.DestroyPetalEntities();
    CNullificationState* state = nullptr;
    for (auto* existing : flower.FindStates<CNullificationState>()) if (existing->IsRuleManaged()) { state = existing; break; }
    if (!state) { auto value = std::make_unique<CNullificationState>(&flower, endless, ERarity::Primordial);
        value->SetRuleManaged(true); flower.AddState(std::move(value)); }
    else if (state->IsRuleManaged()) { state->m_rarity = ERarity::Primordial; state->m_timer = endless; }
}

void CMobPvpController::OnPlayerArrivalCommitted(CGameWorld& world, CPlayer& player)
{
    if (auto* flower = dynamic_cast<CPlayerFlower*>(player.GetEntity()))
        OnPlayerEntityReady(world, player, *flower, EPlayerSpawnReason::Login);
}

std::optional<florrbt::Vector2f> CMobPvpController::SelectPlayerSpawn(CGameWorld& world, CPlayer& player, EPlayerSpawnReason)
{
    if (CEntity* current = player.GetEntity(); current && current->GameWorld() == &world) return current->Pos();
    for (const auto& member : m_members) if (player.MatchesSession(member.player)) return member.position;
    return std::nullopt;
}

void CMobPvpController::OnPlayerDepartureCommitted(CGameWorld&, CPlayer&, CEntity* departing)
{
    if (auto* flower = dynamic_cast<CPlayerFlower*>(departing))
    {
        for (auto* state : flower->FindStates<CNullificationState>()) if (state->IsRuleManaged()) flower->RemoveState(state);
        flower->SetTeam(game_config::mob_player_flower_team);
    }
    else if (departing) { departing->AddTag(EEntityTag::NoDefeatRewards); departing->MarkForDestroy(EEntityRemovalReason::Replaced); }
}

void CMobPvpController::Announce(CGameWorld& world, const std::string& text)
{
    if (!world.GameContext()) return;
    auto* chat = world.GameContext()->Extensions().Globals().Find<IChatService>(); if (!chat) return;
    for (CPlayer* player : world.Players())
    {
        if (!player || !player->IsAuthenticated()) continue;
        SChatEntry entry; entry.flag = EChatFlag::Server; entry.player_name = "Server"; entry.message = text;
        entry.target_player_id = static_cast<int>(player->GetId());
        entry.system_time = static_cast<std::uint32_t>(std::chrono::system_clock::to_time_t(std::chrono::system_clock::now()));
        chat->SendTo(*player, entry);
    }
}

void CMobPvpController::CaptureSnapshot(CSnapshotWriter& writer) const
{
    writer.Field("max_mobs", m_max_mobs);
    writer.Field("entries", SerializeMobPvpEntries(m_entries));
    writer.Field("started", m_started); writer.Field("settled", m_settled); writer.Field("spawn_pending", m_spawn_pending);
    auto write_body = [](CSnapshotWriter& item, const SEntityHandle& body) {
        item.Field("id", body.id); item.UInt64("generation", body.generation);
        item.Field("world", body.world_id); item.UInt64("world_generation", body.world_instance_generation);
    };
    auto contenders = MakeJsonArray();
    for (const auto& value : m_contenders)
    {
        auto node = MakeJsonObject(); CSnapshotWriter item(node.get()); write_body(item, value.body);
        item.Field("team", value.team); item.Field("mob", static_cast<int>(value.type)); item.Field("player_name", value.player_name);
        AppendJson(contenders.get(), node.release());
    }
    writer.Node("contenders", contenders.release());
    auto bodies = MakeJsonArray();
    for (std::size_t index = 0; index < m_bodies.size(); ++index)
    {
        auto node = MakeJsonObject(); CSnapshotWriter item(node.get()); write_body(item, m_bodies[index]);
        item.Field("claimed", index < m_claimed.size() && m_claimed[index]); AppendJson(bodies.get(), node.release());
    }
    writer.Node("bodies", bodies.release());
    auto members = MakeJsonArray();
    for (const auto& value : m_members)
    {
        auto node = MakeJsonObject(); CSnapshotWriter item(node.get()); write_body(item, value.body);
        item.Field("player", value.player.id); item.UInt64("session", value.player.generation);
        item.Field("account", value.player.account); item.Field("position", value.position);
        item.Field("spectating", value.spectating);
        AppendJson(members.get(), node.release());
    }
    writer.Node("members", members.release());
}

bool CMobPvpController::RestoreSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error)
{
    if (version > SnapshotVersion())
    {
        error = "Unsupported mob_pvp controller snapshot version";
        return false;
    }
    m_max_mobs = std::clamp(reader.Int("max_mobs", game_config::mob_pvp_max_mobs), 0, kMobPvpMaxMobs);
    if (!ParseMobPvpEntries(reader.String("entries", ""), m_entries, error)) return false;
    if (!ValidateMobPvpEntries(m_entries, error)) return false;
    if (m_entries.size() > static_cast<std::size_t>(m_max_mobs)) { error = "Invalid mob_pvp population"; return false; }
    m_started = reader.Bool("started"); m_settled = reader.Bool("settled");
    m_spawn_pending = reader.Bool("spawn_pending", false); m_legacy_restore = version < 2;
    m_contenders.clear(); m_members.clear(); m_bodies.assign(m_entries.size(), {}); m_claimed.assign(m_entries.size(), false);
    if (m_legacy_restore) return true;
    auto read_body = [](const CSnapshotReader& item) {
        return SEntityHandle{item.Int("id", -1), item.UInt64("generation"), item.UInt32("world"), item.UInt64("world_generation")};
    };
    const auto* contenders = reader.Node("contenders"); const auto* bodies = reader.Node("bodies"); const auto* members = reader.Node("members");
    if (!json_is_array(contenders) || json_array_size(contenders) > kMobPvpMaxMobs ||
        !json_is_array(bodies) || json_array_size(bodies) != m_entries.size() ||
        !json_is_array(members) || json_array_size(members) > 1024)
    { error = "Invalid mob_pvp round snapshot"; return false; }
    for (std::size_t index = 0; index < json_array_size(contenders); ++index)
    {
        CSnapshotReader item(json_array_get(contenders, index));
        const auto type = static_cast<EMobType>(item.Int("mob"));
        if (!IsMobTypeSpawnable(type) || item.Int("team") < 0 || item.Int("team") > kMobPvpMaxTeam)
        { error = "Invalid mob_pvp contender"; return false; }
        m_contenders.push_back({read_body(item), item.Int("team"), type, item.String("player_name")});
    }
    for (std::size_t index = 0; index < json_array_size(bodies); ++index)
    {
        CSnapshotReader item(json_array_get(bodies, index)); m_bodies[index] = read_body(item); m_claimed[index] = item.Bool("claimed");
    }
    for (std::size_t index = 0; index < json_array_size(members); ++index)
    {
        CSnapshotReader item(json_array_get(members, index));
        SPlayerSessionRef player{item.UInt32("player"), item.UInt64("session"), item.String("account")};
        if (!player.generation || player.account.empty()) { error = "Invalid mob_pvp player"; return false; }
        m_members.push_back({std::move(player), read_body(item), item.Vector2("position"), item.Bool("spectating")});
    }
    return true;
}

bool CMobPvpController::ResolveReferences(CGameWorld& world, const IGameWorldResolver&, std::string&)
{
    if (!m_legacy_restore) return true;
    m_legacy_restore = false;
    world.ForEachEntity([&](CEntity* entity) {
        auto* mob = dynamic_cast<CMobBase*>(entity);
        if (!mob || !mob->IsExpensive() || !IsMobTypeSpawnable(mob->GetMobType())) return;
        auto* player = world.GameContext() ? world.GameContext()->FindPlayerFromEntity(mob) : nullptr;
        m_contenders.push_back({mob->GetHandle(), mob->BaseTeam(), mob->GetMobType(), player ? player->GetName() : std::string()});
        if (player) { m_members.push_back({player->SessionRef(), mob->GetHandle(), mob->Pos()}); m_started = true; }
    });
    std::vector<SEntityHandle> assigned;
    for (std::size_t index = 0; index < m_entries.size(); ++index)
        for (const auto& contender : m_contenders)
        {
            if (contender.type != m_entries[index].mob || contender.team != m_entries[index].team ||
                std::find(assigned.begin(), assigned.end(), contender.body) != assigned.end()) continue;
            m_bodies[index] = contender.body; assigned.push_back(contender.body);
            auto* entity = world.ResolveEntity(contender.body);
            m_claimed[index] = entity && world.GameContext() && world.GameContext()->FindPlayerFromEntity(entity);
            break;
        }
    return true;
}
