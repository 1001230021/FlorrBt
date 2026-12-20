#include "character_service.h"
#include "../player.h"
#include "../gameworld.h"
#include "../gamecontext.h"
#include "../entities/flower.h"
#include "../gamecontrollers/opencontroller.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace
{
bool Available(const CPlayer& player, const CGameWorld& world)
{
    return world.GetMap() && !world.IsRecovering() && !world.IsTicking() &&
           !world.IsTransitionActive() && !world.IsCombatEventActive() && player.CanEnterWorld(world);
}

void RestoreCheckpoints(CPlayer& player, const CGameWorld& world, const SCharacterLocation& location)
{
    player.m_cp_stack.clear();
    if (!world.GetMap()) return;
    for (const auto& entry : location.checkpoints)
        for (const auto& checkpoint : world.GetMap()->checkpoints)
            if (checkpoint.id == entry.checkpoint_id && checkpoint.is_save && checkpoint.level == entry.level)
            {
                player.m_cp_stack.push_back({entry.checkpoint_id, entry.level, entry.count});
                break;
            }
}
}

bool CCharacterService::IsPublicArea(const CGameWorld& world)
{
    // Controller type alone cannot distinguish a public area from a room using open rules.
    const auto* context = world.GameContext();
    return context && context->Worlds().IsPersistentPublicWorld(world) && world.GetMap() &&
           (!world.GetController() || dynamic_cast<const COpenController*>(world.GetController()));
}

void CCharacterService::Bind(CPlayer& player)
{
    player.m_character_id.clear();
    player.m_character_location.reset();
    player.m_character_resume_pending = false;
    player.m_character_location_sample = {};
    if (!CAccountDataStore::GetCharacterId(player.GetAccountName(), player.m_character_id)) return;
    SCharacterLocation location;
    if (CAccountDataStore::LoadCharacterLocation(player.GetAccountName(), location))
    {
        player.m_character_location = std::move(location);
        player.m_character_resume_pending = true;
    }
}

std::optional<SCharacterLocation> CCharacterService::CaptureLocation(const CPlayer& player)
{
    if (!player.IsAuthenticated() || player.CharacterId().empty() ||
        player.HasIsolatedProgress() || player.HasNpcInventory()) return std::nullopt;
    const auto* entity = player.GetEntity();
    const auto* world = player.GetWorld();
    if (!world || !IsPublicArea(*world)) return std::nullopt;
    // NPC possession is a temporary body and must never replace the real character's location.
    if (entity && !dynamic_cast<const CPlayerFlower*>(entity)) return std::nullopt;
    SCharacterLocation location;
    location.map_key = world->GetMapName();
    location.alive = entity && !entity->IsDead();
    if (entity)
    {
        location.x = entity->Pos().x;
        location.y = entity->Pos().y;
        location.has_position = std::isfinite(location.x) && std::isfinite(location.y);
        location.plane = entity->Plane() == EWorldPlane::Pallid ? ECharacterPlane::Pallid : ECharacterPlane::Material;
        location.detachment = entity->Detachment().value;
        location.detachment_phase = static_cast<std::uint8_t>(entity->Detachment().phase);
        location.detachment_lock_remaining = entity->Detachment().lock_remaining;
        location.detachment_deferred_delta = entity->Detachment().deferred_delta;
        location.detachment_lock_slot = entity->Detachment().lock_slot;
        location.detachment_lock_slot_epoch = entity->Detachment().lock_slot_epoch;
        location.detachment_lock_rarity = entity->Detachment().lock_rarity;
    }
    for (const auto& checkpoint : player.m_cp_stack)
        location.checkpoints.push_back({checkpoint.checkpoint_id, checkpoint.level, checkpoint.count});
    return location;
}

bool CCharacterService::SaveLocation(CPlayer& player, const SCharacterLocation& location)
{
    if (!player.IsAuthenticated() || player.CharacterId().empty()) return false;
    std::string error;
    if (!CAccountDataStore::SaveCharacterLocation(player.GetAccountName(), location, &error))
    {
        LOG_WARN("character", "Location save rejected for " + player.GetAccountName() + ": " + error);
        return false;
    }
    player.m_character_location = location;
    player.m_character_location_sample = std::chrono::steady_clock::now();
    return true;
}

bool CCharacterService::SaveLocation(CPlayer& player)
{
    const auto location = CaptureLocation(player);
    return location && SaveLocation(player, *location);
}

void CCharacterService::SampleLocation(CPlayer& player)
{
    if (std::chrono::steady_clock::now() - player.m_character_location_sample < std::chrono::seconds(10)) return;
    player.m_character_location_sample = std::chrono::steady_clock::now();
    SaveLocation(player);
}

CGameWorld* CCharacterService::ResolveLoginDestination(CPlayer& player, IGameWorldResolver& worlds,
                                                       SCharacterLocation& location)
{
    if (!player.m_character_resume_pending || !player.m_character_location) return nullptr;
    location = *player.m_character_location;
    if (location.map_key.empty()) return nullptr;
    CGameWorld* destination = nullptr;
    for (auto* candidate : worlds.FindWorldsByMapName(location.map_key))
    {
        if (!candidate || !IsPublicArea(*candidate) || !Available(player, *candidate)) continue;
        SPlayerTransitionView view{EPlayerTransitionKind::Transfer, player.GetId(), player.SessionGeneration(),
                                  {}, {candidate->GetId(), candidate->GetInstanceGeneration()}, {}, {},
                                  {static_cast<float>(location.x), static_cast<float>(location.y)}, 1};
        std::string error;
        try
        {
            if (candidate->GetController() &&
                !candidate->GetController()->ValidatePlayerTransition(view, EPlayerTransitionSide::Arrival, error)) continue;
        }
        catch (...) { continue; }
        destination = candidate;
        if (candidate == worlds.GetMainWorld()) break;
    }
    if (!destination) return nullptr;
    RestoreCheckpoints(player, *destination, location);
    if (location.plane == ECharacterPlane::Pallid && !destination->PallidEnabled())
    {
        // Capability loss moves the character to Material without clearing collapse or lock state.
        location.plane = ECharacterPlane::Material;
        location.has_position = false;
    }
    if (location.alive && location.has_position)
    {
        const auto* map = destination->GetMap();
        const float radius = game_config::mob_player_flower_radius;
        const double width = static_cast<double>(map->width) * map->tile_width;
        const double height = static_cast<double>(map->height) * map->tile_height;
        if (!std::isfinite(location.x) || !std::isfinite(location.y) || width < 2 * radius || height < 2 * radius)
            location.has_position = false;
        else
        {
            const florrbt::Vector2f bounded{static_cast<float>(std::clamp(location.x, double(radius), width - radius)),
                                          static_cast<float>(std::clamp(location.y, double(radius), height - radius))};
            if (const auto safe = destination->NearestUnblockedPosition(bounded, radius))
            { location.x = safe->x; location.y = safe->y; }
            else location.has_position = false;
        }
    }
    return destination;
}

bool CCharacterService::SelectFreshLocation(CPlayer& player, const CGameWorld& world)
{
    if (!IsPublicArea(world)) return false;
    SCharacterLocation location;
    location.map_key = world.GetMapName();
    // A fresh destination clears resume/checkpoints, while living collapse and lock
    // state remain character state so selecting Garden cannot remove their cost.
    if (player.m_character_location && player.m_character_location->alive)
    {
        location.detachment = player.m_character_location->detachment;
        location.detachment_phase = player.m_character_location->detachment_phase;
        location.detachment_lock_remaining = player.m_character_location->detachment_lock_remaining;
        location.detachment_deferred_delta = player.m_character_location->detachment_deferred_delta;
        location.detachment_lock_slot = player.m_character_location->detachment_lock_slot;
        location.detachment_lock_slot_epoch = player.m_character_location->detachment_lock_slot_epoch;
        location.detachment_lock_rarity = player.m_character_location->detachment_lock_rarity;
    }
    if (!SaveLocation(player, location)) return false;
    player.m_character_resume_pending = true;
    return true;
}
