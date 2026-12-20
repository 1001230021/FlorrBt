#include "world_module.h"
#include "../Game/gamecontext.h"
#include "../Game/player.h"
#include "../Game/entities/mob.h"
#include "../Game/world_transition.h"
#include <algorithm>
#include <cmath>

namespace
{
SWorldHandle Handle(const CGameWorld& world) { return {world.GetId(), world.GetInstanceGeneration()}; }
bool Matches(const CGameWorld* world, SWorldHandle handle)
{ return world && world->GetId() == handle.id && world->GetInstanceGeneration() == handle.generation; }
}

CGameWorld* IWorldModule::AffiliationWorld(CGameWorld& world) const
{
    CGameWorld* current = &world;
    for (std::size_t depth = 0; depth < 32; ++depth)
    {
        const auto link = m_mounts.find(current->GetId());
        if (link == m_mounts.end() || !Matches(current, link->second.child)) return current;
        auto* parent = FindWorldById(link->second.parent.id);
        if (!Matches(parent, link->second.parent)) return current;
        current = parent;
    }
    return nullptr;
}

bool IWorldModule::HasMountedWorldForEntrance(const SEntityHandle& entrance) const
{
    if (!entrance.IsValid()) return false;
    for (const auto& [id, mount] : m_mounts)
        if (mount.entrance == entrance && Matches(FindWorldById(mount.parent.id), mount.parent) &&
            Matches(FindWorldById(id), mount.child)) return true;
    return false;
}

std::size_t IWorldModule::AffiliatedPlayerCount(const CGameWorld& world) const
{
    std::size_t count = 0;
    for (const auto& candidate : m_worlds)
        if (candidate && AffiliationWorld(*candidate) == &world) count += candidate->GetPlayerCount();
    if (const auto* context = world.GameContext())
        for (const auto& player : context->Players())
            if (player && player->IsAuthenticated() && player->IsInStartMenu())
            {
                const auto resume = player->MenuResumeWorld();
                auto* saved = resume.generation ? FindWorldById(resume.id) : nullptr;
                if (saved && saved->GetInstanceGeneration() == resume.generation && AffiliationWorld(*saved) == &world) ++count;
            }
    return count;
}

bool IWorldModule::EnterMountedWorld(CPlayer& player, const SEntityHandle& entrance)
{
    CGameWorld* source = player.GetWorld();
    CEntity* body = player.GetEntity();
    if (!source || !body || !player.IsAuthenticated() || body->IsDead() || body->IsMarkedForDes() ||
        !entrance.HasWorldIdentity() || source->GetId() != entrance.world_id ||
        source->GetInstanceGeneration() != entrance.world_instance_generation) return false;
    auto* entry = dynamic_cast<CMobBase*>(source->ResolveEntity(entrance));
    if (!entry || entry->GetMobType() != EMobType::TermiteMound || entry->IsMarkedForDes()) return false;
    const float reach = body->Radius() + entry->Radius() + 16.f;
    if (LengthSq(body->Pos() - entry->Pos()) > reach * reach) return false;
    if (std::any_of(m_mount_entries.begin(), m_mount_entries.end(), [&](const auto& r) { return r.player == player.SessionRef(); })) return true;
    if (m_mount_entries.size() >= 128 || m_mounts.size() >= 256) return false;
    m_mount_entries.push_back({player.SessionRef(), entrance});
    return true;
}

bool IWorldModule::RequestCloseMountedWorld(SWorldHandle child, bool completed)
{
    auto found = m_mounts.find(child.id);
    if (found == m_mounts.end() || found->second.child != child) return false;
    for (auto& request : m_mount_closes)
        if (request.child == child) { request.completed = request.completed || completed; return true; }
    m_mount_closes.push_back({child, completed});
    return true;
}

void IWorldModule::UpdateMountedWorlds(double real_elapsed_seconds)
{
    auto entries = std::move(m_mount_entries);
    m_mount_entries.clear();
    for (const auto& request : entries)
    {
        CGameWorld* parent = FindWorldById(request.entrance.world_id);
        if (!parent || parent->GetInstanceGeneration() != request.entrance.world_instance_generation || !parent->GameContext()) continue;
        auto* entrance = dynamic_cast<CMobBase*>(parent->ResolveEntity(request.entrance));
        if (!entrance || entrance->IsMarkedForDes() || entrance->IsDead()) continue;
        CPlayer* player = parent->GameContext()->PlayerDirectory().FindPlayerById(request.player.id);
        if (!player || !player->MatchesSession(request.player) || player->GetWorld() != parent || !player->GetEntity() ||
            player->GetEntity()->IsDead() || player->GetEntity()->IsMarkedForDes()) continue;
        CGameWorld* child = nullptr;
        for (const auto& [id, link] : m_mounts)
            if (link.entrance == request.entrance)
            {
                auto* candidate = FindWorldById(id);
                if (Matches(candidate, link.child)) child = candidate;
                break;
            }
        if (!child)
        {
            CControllerParams params;
            params.Set("rarity", std::to_string(static_cast<int>(entrance->GetRarity())));
            child = CreateWorld("data/maps/termite_mound.tmj", "world_controller.termite_mound", params);
            if (!child) continue;
            STopologySnapshot::SMount mount;
            mount.parent = Handle(*parent); mount.child = Handle(*child); mount.entrance = request.entrance;
            mount.return_position = entrance->Pos();
            m_mounts.emplace(child->GetId(), std::move(mount));
        }
        const FlorrBtMap* map = child->GetMap();
        florrbt::Vector2f position = map ? florrbt::Vector2f{map->width * map->tile_width * .5f, map->height * map->tile_height * .5f}
                                      : florrbt::Vector2f{512.f, 512.f};
        if (auto* controller = child->GetController())
            if (auto selected = controller->SelectPlayerSpawn(*child, *player, EPlayerSpawnReason::Login)) position = *selected;
        if (!parent->TransferPlayerEntityToWorld(*player, *child, position)) continue;
        auto& participants = m_mounts.at(child->GetId()).participants;
        if (std::find(participants.begin(), participants.end(), player->SessionRef()) == participants.end()) participants.push_back(player->SessionRef());
    }
    for (auto& [id, mount] : m_mounts)
    {
        CGameWorld* parent = FindWorldById(mount.parent.id);
        CGameWorld* child = FindWorldById(id);
        CEntity* entrance = Matches(parent, mount.parent) ? parent->ResolveEntity(mount.entrance) : nullptr;
        if (!Matches(child, mount.child)) continue;
        if (!entrance || entrance->IsMarkedForDes()) { RequestCloseMountedWorld(mount.child, false); continue; }
        bool occupied = child->GetPlayerCount() != 0;
        if (!occupied && child->GameContext())
            for (const auto& player : child->GameContext()->Players())
                if (player && player->IsAuthenticated() && player->IsInStartMenu() && player->MenuResumeWorld() == mount.child)
                { occupied = true; break; }
        mount.empty_seconds = occupied ? 0.f : static_cast<float>(std::min(30.0,
            static_cast<double>(mount.empty_seconds) + real_elapsed_seconds));
        if (mount.empty_seconds >= 30.f) RequestCloseMountedWorld(mount.child, false);
    }
    auto closes = std::move(m_mount_closes);
    m_mount_closes.clear();
    for (const auto& request : closes)
    {
        const auto found = m_mounts.find(request.child.id);
        if (found == m_mounts.end() || found->second.child != request.child) continue;
        const auto mount = found->second;
        auto* child = FindWorldById(mount.child.id);
        if (!Matches(child, mount.child)) { m_mounts.erase(found); continue; }
        // DestroyWorldById会先把仍存活的玩家移回父世界，再移除挂载。
        if (!DestroyWorldById(child->GetId())) { m_mount_closes.push_back(request); continue; }
        auto* parent = FindWorldById(mount.parent.id);
        auto* entrance = Matches(parent, mount.parent) ? parent->ResolveEntity(mount.entrance) : nullptr;
        if (auto* notification = dynamic_cast<IMountedWorldEntrance*>(entrance)) notification->OnMountedWorldClosed(mount.participants, request.completed);
    }
}
