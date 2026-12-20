#include "termite_mound_controller.h"
#include "../../gameworld.h"
#include "../../gamecontext.h"
#include "../../game_services.h"
#include "../../entities/mob.h"
#include "../../gamecontrollers/open_reward_service.h"
#include "../../../HotReload/snapshot_archive.h"
#include <cmath>

CTermiteMoundController::CTermiteMoundController(const CControllerParams& params)
{
    auto rarity = static_cast<ERarity>(params.GetInt("rarity", static_cast<int>(ERarity::Common)));
    if (IsKnownRarity(rarity)) m_rarity = rarity;
}
std::unique_ptr<IGameController> CreateTermiteMoundController(const CControllerParams& params)
{ return std::make_unique<CTermiteMoundController>(params); }
std::vector<SControllerParamInfo> CTermiteMoundController::ParamSchema() const
{ return {{"rarity", EControllerParamType::Int, "", "Rarity inherited from the entrance", nullptr}}; }
std::optional<florrbt::Vector2f> CTermiteMoundController::SelectPlayerSpawn(CGameWorld& world, CPlayer&, EPlayerSpawnReason)
{
    const auto* map = world.GetMap();
    if (!map) return std::nullopt;
    const florrbt::Vector2f center{map->width * map->tile_width * .5f, map->height * map->tile_height * .5f};
    for (int ring = 0; ring < 12; ++ring)
        for (int side = 0; side < 8; ++side)
        {
            const float angle = side * game_config::pi / 4.f;
            const auto pos = center + florrbt::Vector2f{std::cos(angle), std::sin(angle)} * (ring * 48.f);
            if (!world.CircleBlockedByWall(pos, game_config::default_flower_radius)) return pos;
        }
    return std::nullopt;
}
bool CTermiteMoundController::SpawnColony(CGameWorld& world)
{
    const auto* map = world.GetMap();
    if (!map) return false;
    const float width = map->width * map->tile_width, height = map->height * map->tile_height;
    const florrbt::Vector2f center{width * .5f, height * .5f};
    // 子世界只生成一批有限白蚁群落，不启用主世界的持续自然刷新规则。
    for (int i = 0; i < 41; ++i)
    {
        const EMobType type = i == 0 ? EMobType::TermiteOvermind : i < 25 ? EMobType::SoldierTermite : EMobType::WorkerTermite;
        auto mob = CreateMob(type, &world, center, m_rarity, false, false);
        if (!mob) continue;
        bool placed = false;
        for (int attempt = 0; attempt < 80; ++attempt)
        {
            const florrbt::Vector2f pos{GetLimitedRng(width * .12f, width * .88f), GetLimitedRng(height * .12f, height * .88f)};
            if (DistanceSq(pos, center) < 180.f * 180.f || world.CircleBlockedByWall(pos, mob->WallCollisionRadius())) continue;
            mob->Pos() = mob->PrevPos() = pos; placed = true; break;
        }
        if (!placed) continue;
        if (auto* e = world.InsertEntity(std::move(mob))) m_colony.push_back(e->GetHandle());
    }
    if (CheckChance(.075f))
        if (auto digger = CreateMob(EMobType::Digger, &world, center, m_rarity, false, false)) world.InsertEntity(std::move(digger));
    return !m_colony.empty();
}
void CTermiteMoundController::OnTick(CGameWorld& world, float dt)
{
    if (m_closing || !world.GameContext()) return;
    if (!m_spawned)
    {
        if (world.GetPlayerCount() == 0) return;
        m_spawned = SpawnColony(world);
        if (!m_spawned) return;
    }
    m_timer = std::max(0.f, m_timer - std::max(0.f, dt));
    std::erase_if(m_colony, [&](const auto& ref) { auto* e = world.ResolveEntity(ref); return !e || e->IsMarkedForDes() || e->IsDead(); });
    if (m_colony.empty() || m_timer <= 0.f)
        m_closing = world.GameContext()->Worlds().RequestCloseMountedWorld({world.GetId(), world.GetInstanceGeneration()}, m_colony.empty());
}
void CTermiteMoundController::OnMobDefeated(CGameWorld& world, CMobBase& mob)
{
    if (mob.GetMobType() != EMobType::Digger)
        world.ForEachEntity([&](CEntity* entity) {
            auto* digger = dynamic_cast<CMobBase*>(entity);
            if (!digger || digger->GetMobType() != EMobType::Digger || digger->IsMarkedForDes()) return;
            for (const auto& credit : mob.GetDamageData())
            {
                if (credit.m_total_dmg < mob.GetBaseStats()->max_health * .05f) continue;
                auto& records = digger->GetDamageData();
                if (std::any_of(records.begin(), records.end(), [&](const auto& previous) {
                    return previous.m_account_name == credit.m_account_name && previous.m_inventory_account == credit.m_inventory_account &&
                        previous.m_progress_account == credit.m_progress_account;
                })) continue;
                auto granted = credit; granted.m_total_dmg = digger->GetBaseStats()->max_health; granted.ResetTimer();
                records.push_back(std::move(granted));
            }
        });
    COpenRewardService::OnMobDefeated(world, mob);
}
void CTermiteMoundController::CaptureSnapshot(CSnapshotWriter& w) const
{
    w.Field("rarity", static_cast<int>(m_rarity)); w.Field("spawned", m_spawned); w.Field("closing", m_closing); w.Field("timer", m_timer);
    w.Field("colony_count", static_cast<int>(m_colony.size()));
    for (std::size_t i = 0; i < m_colony.size(); ++i)
    {
        const auto key = "colony" + std::to_string(i); const auto& h = m_colony[i];
        w.Field(key + "_id", h.id); w.UInt64(key + "_gen", h.generation); w.Field(key + "_world", h.world_id); w.UInt64(key + "_instance", h.world_instance_generation);
    }
}
bool CTermiteMoundController::RestoreSnapshot(const CSnapshotReader& r, std::uint32_t version, std::string& error)
{
    if (!IGameController::RestoreSnapshot(r, version, error)) return false;
    m_rarity = static_cast<ERarity>(r.Int("rarity", static_cast<int>(ERarity::Common)));
    if (!IsKnownRarity(m_rarity)) { error = "Invalid termite mound rarity"; return false; }
    m_spawned = r.Bool("spawned", false);
    // 关闭队列归世界管理器所有，快照恢复后重新提交尚未完成的关闭请求。
    m_closing = false; m_timer = r.Bool("closing", false) ? 0.f : r.Float("timer", 300.f);
    if (!std::isfinite(m_timer) || m_timer < 0.f) m_timer = 0.f;
    m_colony.clear();
    for (int i = 0, n = std::clamp(r.Int("colony_count", 0), 0, 512); i < n; ++i)
    {
        const auto key = "colony" + std::to_string(i);
        m_colony.push_back({r.Int(key + "_id", -1), r.UInt64(key + "_gen"), r.UInt32(key + "_world"), r.UInt64(key + "_instance")});
    }
    return true;
}
