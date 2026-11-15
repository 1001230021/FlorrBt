#include "mob_pvp_controller.h"
#include "../entities/flower.h"
#include "../entities/mob.h"
#include "../gameworld.h"
#include "../player.h"
#include "../../../Shared/game_config.h"
#include "../../../Shared/tools.h"
#include "../../HotReload/snapshot_archive.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <random>
#include <stdexcept>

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
    if (m_entries.empty()) return;
    for (CPlayer* player : world.Players())
    {
        if (!player || !player->IsAuthenticated() || player->IsInStartMenu()) continue;
        // 只处理仍使用默认花朵身体的玩家：附身完成后身体是生物，不再进入这里。
        auto* flower = dynamic_cast<CPlayerFlower*>(player->GetEntity());
        if (!flower) continue;
        for (std::size_t index = 0; index < m_entries.size(); ++index)
        {
            if (m_claimed[index] || m_entries[index].player.empty() ||
                m_entries[index].player != player->GetAccountName())
                continue;
            CEntity* body = world.ResolveEntity(m_bodies[index]);
            auto* mob = dynamic_cast<CMobBase*>(body);
            if (!mob || mob->IsDead() || mob->IsMarkedForDes() || mob->HasPlayerControlLease()) continue;
            const SPlayerTransitionResult result = CWorldTransfer::Possess(*player, world, body->GetHandle());
            if (!result.committed || result.deferred) continue;
            m_claimed[index] = true;
            // 附身后默认花朵不再需要，销毁而不是留给 AI 控制。
            if (flower != player->GetEntity()) flower->PrepareRespawnDestroy(EEntityRemovalReason::Replaced);
            break;
        }
    }
}

CEntity* CMobPvpController::SpawnMob(CGameWorld& world, EMobType type, ERarity rarity, int team,
                                     florrbt::Vector2f pos)
{
    std::unique_ptr<CMobBase> mob = CreateMob(type, &world, pos, rarity, false, false);
    if (!mob) return nullptr;
    // 统一以 Exotic 标记出场：技能资格全开，数值与技能参数取实际品质。
    mob->MarkExotic(true);
    CEntity* entity = world.InsertEntity(std::move(mob));
    if (!entity) return nullptr;
    entity->SetTeam(team);
    return entity;
}

void CMobPvpController::CaptureSnapshot(CSnapshotWriter& writer) const
{
    writer.Field("max_mobs", m_max_mobs);
    writer.Field("entries", SerializeMobPvpEntries(m_entries));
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
    return ValidateMobPvpEntries(m_entries, error);
}
