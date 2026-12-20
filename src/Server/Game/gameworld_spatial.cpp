#include "gameworld_internal.h"

using namespace gameworld_detail;

CEntity* CGameWorld::FindClosestEntity(const florrbt::Vector2f& center, float max_range,
                                       std::function<bool(const CEntity*)> filter) const
{
    return m_spatial_grid.FindClosest(center, max_range, filter);
}

CEntity* CGameWorld::FindClosestEntityByEdge(const florrbt::Vector2f& center, float max_edge_range,
                                             std::function<bool(const CEntity*)> filter) const
{
    if (max_edge_range <= 0.f) return nullptr;

    CEntity* target = nullptr;
    float best_edge_distance = max_edge_range;
    ForEachEntityInEdgeRange(center, max_edge_range, [&](CEntity* candidate) {
        if (!candidate) return;
        if (filter && !filter(candidate)) return;
        float edge_distance = std::max(0.f, Distance(center, candidate->Pos()) - candidate->Radius());
        if (edge_distance <= best_edge_distance)
        {
            best_edge_distance = edge_distance;
            target = candidate;
        }
    });
    return target;
}

void CGameWorld::CollectEntities(std::vector<CEntity*>& result) const
{
    result.assign(m_live_entities.begin(), m_live_entities.end());
}

void CGameWorld::SyncSpatialPositions(const std::vector<CEntity*>& entities)
{
    for (CEntity* entity : entities)
    {
        if (!entity || entity->GameWorld() != this) continue;
        m_spatial_grid.UpdateTracked(entity);
    }
}

void CGameWorld::SyncSpatialPositionsAndLargeMemberships(const std::vector<CEntity*>& entities)
{
    for (CEntity* entity : entities)
    {
        if (!entity || entity->GameWorld() != this) continue;
        m_spatial_grid.UpdateTracked(entity);
        SyncLargeEntityMembership(entity);
    }
}

void CGameWorld::SyncSpatialPositionsAndMemberships(const std::vector<CEntity*>& entities)
{
    for (CEntity* entity : entities)
    {
        if (!entity || entity->GameWorld() != this) continue;
        m_spatial_grid.UpdateTracked(entity);
        SyncAlwaysTickMembership(entity);
        SyncConditionalTickMembership(entity);
        SyncLargeEntityMembership(entity);
    }
}

std::vector<CEntity*> CGameWorld::GetAllEntities() const
{
    std::vector<CEntity*> result;
    CollectEntities(result);
    return result;
}

std::string CGameWorld::GetMapName() const { return std::filesystem::path(m_map_path).stem().generic_string(); }

int CGameWorld::GetMobSpawnRarityExcess(const CMobBase& mob) const
{
    if (!m_map || mob.IsDead() || mob.IsMarkedForDes() || mob.GameWorld() != this ||
        mob.GetMobType() == EMobType::PlayerFlower || mob.GetMobType() == EMobType::SummonedBeetle ||
        mob.GetMobType() == EMobType::SummonedSoldierAnt || mob.GetMobType() == EMobType::SummonedMummy ||
        mob.GetMobType() == EMobType::SummonedSandstorm || GetLevel(mob.GetRarity()) < 3 ||
        dynamic_cast<const CSummonedMeleeController*>(mob.GetController())) return 0;
    auto& cached = m_spawn_habitat_cache[mob.Id()];
    if (!cached.valid || cached.generation != mob.Generation() || cached.position != mob.Pos())
    {
        cached.valid = true;
        cached.generation = mob.Generation();
        cached.position = mob.Pos();
        cached.difficulty = florrbt::FindSpawnHabitatDifficulty(m_map->zones, mob.Pos(), &m_spawn_zone_bounds);
    }
    const auto difficulty = cached.difficulty;
    return difficulty ? florrbt::ComputeSpawnRarityExcess(GetLevel(mob.GetRarity()), *difficulty,
        game_config::open_rarity_difficulty_scale) : 0;
}

float CGameWorld::GetZoneLuckDifficultyBonus(const FlorrBtMap::Zone& zone) const
{
    if (!m_p_game_context) return 0.f;
    double luck = 0;
    for (const auto& player : m_p_game_context->Players())
    {
        const auto* flower = player ? dynamic_cast<const CFlower*>(player->GetEntity()) : nullptr;
        if (!flower || flower->GameWorld() != this || flower->IsDead() || flower->IsMarkedForDes() ||
            flower->ArePetalsSuppressed() || !IsPointInZone(zone, flower->Pos())) continue;
        // 只汇总玩家自身属性，不重复叠加两格内共享的概率幸运。
        const float value = flower->GetFinalStats()->luck;
        if (std::isfinite(value) && value > 0.f) luck += value;
    }
    return CloverDifficultyBonus(static_cast<float>(std::min(luck, static_cast<double>(std::numeric_limits<float>::max()))));
}

ERarity CGameWorld::GetSpawnZoneRarity(const florrbt::Vector2f& pos) const
{
    float max_difficulty = 0.f;
    if (m_map)
    {
        for (const FlorrBtMap::Zone& zone : m_map->zones)
        {
            if (!IsPointInZone(zone, pos)) continue;
            max_difficulty = std::max(max_difficulty, zone.difficulty + GetZoneLuckDifficultyBonus(zone));
        }
    }

    const int rarity = std::clamp(static_cast<int>(std::lround(max_difficulty / 10.f)),
                                  static_cast<int>(ERarity::Common), static_cast<int>(ERarity::Primordial));
    return static_cast<ERarity>(rarity);
}

std::size_t CGameWorld::GetPlayerCount() const
{
    if (!m_p_game_context) return 0;

    std::size_t count = 0;
    for (const auto& player : m_p_game_context->Players())
    {
        if (player && player->GetWorld() == this) ++count;
    }
    return count;
}

std::optional<florrbt::Vector2f> CGameWorld::FindWarpPoint(const std::string& from) const
{
    if (!m_map || from.empty()) return std::nullopt;

    const std::string key = WarpKey(from);
    std::vector<const FlorrBtMap::Warp*> matches;
    for (const FlorrBtMap::Warp& warp : m_map->warps)
    {
        if (WarpKey(warp.point) == key || WarpKey(warp.name) == key || WarpKey(warp.goal) == key)
            matches.push_back(&warp);
    }
    if (matches.empty()) return std::nullopt;

    const FlorrBtMap::Warp* warp = matches.front();
    if (matches.size() > 1)
    {
        std::uniform_int_distribution<size_t> dist(0, matches.size() - 1);
        warp = matches[dist(GetRng())];
    }
    return florrbt::Vector2f{ warp->x, warp->y };
}
