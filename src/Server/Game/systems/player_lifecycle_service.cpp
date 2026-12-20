#include "player_lifecycle_service.h"
#include "../../../Engine/map_geometry.h"
#include "../../../Engine/logger.h"
#include "../../../Shared/config/mob_config.h"
#include "../../../Shared/config/world_config.h"
#include "../../../Shared/tools.h"
#include "../entities/flower.h"
#include "../entities/mob.h"
#include "../gameworld.h"
#include "../player.h"
#include "character_service.h"
#include "gameplay_events.h"
#include <cmath>
#include <limits>
#include <random>
#include <sstream>
#include <string>

namespace
{
std::mt19937& RespawnRng()
{
    static std::mt19937 rng{ std::random_device{}() };
    return rng;
}

bool RespawnPointBlockedByMob(const CGameWorld& world, florrbt::Vector2f pos, float radius)
{
    bool blocked = false;
    world.ForEachEntity([&](const CEntity* entity) {
        if (blocked) return;

        const auto* mob = dynamic_cast<const CMobBase*>(entity);
        if (!mob || mob->GetMobType() == EMobType::PlayerFlower) return;
        if (mob->IsMarkedForDes() || mob->IsDead() || !mob->CanCollide()) return;

        const float min_distance =
            radius + std::max(0.f, mob->Radius()) + std::max(0.f, game_config::checkpoint_respawn_mob_separation_skin);
        if (DistanceSq(pos, mob->Pos()) <= min_distance * min_distance) blocked = true;
    });
    return blocked;
}

bool RespawnPointSafe(const CGameWorld& world, const FlorrBtMap::Checkpoint& checkpoint, florrbt::Vector2f pos, float radius)
{
    if (!CheckpointContainsPoint(checkpoint, pos.x, pos.y)) return false;
    if (world.CircleBlockedByWall(pos, radius)) return false;
    return !RespawnPointBlockedByMob(world, pos, radius);
}

bool MoveRespawnPointToSafeSpot(const CGameWorld& world, const FlorrBtMap::Checkpoint& checkpoint, florrbt::Vector2f& pos,
                                float radius)
{
    if (RespawnPointSafe(world, checkpoint, pos, radius)) return true;

    const float step = std::max(radius * game_config::checkpoint_respawn_search_step_radius_multiplier,
                                game_config::checkpoint_respawn_search_step_min);
    const int safety_rings = std::max(0, game_config::checkpoint_respawn_safety_rings);
    const int safety_angles = std::max(1, game_config::checkpoint_respawn_safety_angles);
    for (int ring = 1; ring <= safety_rings; ++ring)
    {
        const float distance = step * static_cast<float>(ring);
        for (int angle_index = 0; angle_index < safety_angles; ++angle_index)
        {
            const float angle =
                game_config::pi * 2.f * static_cast<float>(angle_index) / static_cast<float>(safety_angles);
            florrbt::Vector2f candidate = { pos.x + std::cos(angle) * distance, pos.y + std::sin(angle) * distance };
            if (!RespawnPointSafe(world, checkpoint, candidate, radius)) continue;
            pos = candidate;
            return true;
        }
    }

    return false;
}

bool RandomPointInCheckpoint(const CGameWorld& world, const FlorrBtMap::Checkpoint& checkpoint, florrbt::Vector2f& out_pos)
{
    if (checkpoint.w <= 0.f || checkpoint.h <= 0.f) return false;

    std::uniform_real_distribution<float> random_x(0.f, checkpoint.w);
    std::uniform_real_distribution<float> random_y(0.f, checkpoint.h);
    for (int attempt = 0; attempt < std::max(1, game_config::checkpoint_spawn_attempts); ++attempt)
    {
        const FlorrBtMap::Point point =
            CheckpointLocalToWorldPoint(checkpoint, random_x(RespawnRng()), random_y(RespawnRng()));
        florrbt::Vector2f candidate = { point.x, point.y };
        if (!MoveRespawnPointToSafeSpot(world, checkpoint, candidate, game_config::mob_player_flower_radius)) continue;
        out_pos = candidate;
        return true;
    }
    return false;
}

bool CheckpointContains(const FlorrBtMap::Checkpoint& checkpoint, florrbt::Vector2f pos)
{
    return CheckpointContainsPoint(checkpoint, pos.x, pos.y);
}

florrbt::Vector2f CheckpointCenter(const FlorrBtMap::Checkpoint& checkpoint)
{
    const FlorrBtMap::Point point = CheckpointCenterPoint(checkpoint);
    return { point.x, point.y };
}

std::string Vec2String(florrbt::Vector2f pos)
{
    std::ostringstream oss;
    oss << pos.x << "," << pos.y;
    return oss.str();
}

std::string CheckpointLabel(const FlorrBtMap::Checkpoint& checkpoint)
{
    std::ostringstream oss;
    const florrbt::Vector2f center = CheckpointCenter(checkpoint);
    oss << "id=" << checkpoint.id << " level=" << checkpoint.level << " center=" << Vec2String(center)
        << " size=" << checkpoint.w << "x" << checkpoint.h << " rotation=" << checkpoint.rotation;
    return oss.str();
}

std::string CheckpointEntryLabel(const SPlayerCheckpointEntry& entry)
{
    std::ostringstream oss;
    oss << "id=" << entry.checkpoint_id << " level=" << entry.level << " count=" << static_cast<int>(entry.count);
    return oss.str();
}

std::string CheckpointStackLabel(const CPlayer& player)
{
    std::ostringstream oss;
    oss << "[";
    for (size_t i = 0; i < player.m_cp_stack.size(); ++i)
    {
        if (i > 0) oss << ", ";
        oss << CheckpointEntryLabel(player.m_cp_stack[i]);
    }
    oss << "]";
    return oss.str();
}

void LogCheckpoint(const CPlayer& player, const std::string& msg) {}

void UpdatePlayerCheckpoint(CPlayer& player)
{
    if (!player.IsAuthenticated() || player.HasNpcInventory()) return;

    CEntity* entity = player.GetEntity();
    if (!entity || entity->IsMarkedForDes() || entity->IsDead()) return;

    CGameWorld* world = entity->GameWorld();
    const FlorrBtMap* map = world ? world->GetMap() : nullptr;
    if (!map) return;

    for (const FlorrBtMap::Checkpoint& checkpoint : map->checkpoints)
    {
        if (!checkpoint.is_save || checkpoint.level <= 0) continue;
        if (!CheckpointContains(checkpoint, entity->Pos())) continue;

        if (checkpoint.id == 0)
        {
            LogCheckpoint(player, "hit checkpoint with missing id at pos=" + Vec2String(entity->Pos()) +
                                      " stack=" + CheckpointStackLabel(player));
            return;
        }

        if (!player.m_cp_stack.empty() && player.m_cp_stack.back().checkpoint_id == checkpoint.id) return;

        const std::string before_stack = CheckpointStackLabel(player);

        while (!player.m_cp_stack.empty() && player.m_cp_stack.back().level > checkpoint.level)
        {
            LogCheckpoint(player, "pop higher checkpoint " + CheckpointEntryLabel(player.m_cp_stack.back()) +
                                      " before hit " + CheckpointLabel(checkpoint));
            player.m_cp_stack.pop_back();
        }

        uint8_t count = static_cast<uint8_t>(std::clamp(game_config::checkpoint_death_protection_max, 0,
                                                        static_cast<int>(std::numeric_limits<uint8_t>::max())));
        if (!player.m_cp_stack.empty() && player.m_cp_stack.back().level == checkpoint.level)
        {
            count = player.m_cp_stack.back().count;
            LogCheckpoint(player, "replace same-level checkpoint " + CheckpointEntryLabel(player.m_cp_stack.back()) +
                                      " with " + CheckpointLabel(checkpoint));
            player.m_cp_stack.pop_back();
        }

        player.m_cp_stack.push_back({ checkpoint.id, checkpoint.level, count });
        CCharacterService::SaveLocation(player);
        LogCheckpoint(player, "hit " + CheckpointLabel(checkpoint) + " pos=" + Vec2String(entity->Pos()) + " stack " +
                                  before_stack + " -> " + CheckpointStackLabel(player));
        return;
    }
}

bool ShouldUpdatePlayerCheckpoint(CPlayer& player)
{
    const int interval = std::max(1, game_config::checkpoint_check_interval_ticks);
    player.m_cp_check_phase = static_cast<uint8_t>((player.m_cp_check_phase + 1) % interval);
    return player.m_cp_check_phase == 0;
}

bool PickCheckpointRespawnPosition(const CPlayer& player, const CGameWorld& world, const FlorrBtMap& map,
                                   const SPlayerCheckpointEntry& entry, florrbt::Vector2f& out_pos)
{
    if (entry.checkpoint_id == 0)
    {
        LogCheckpoint(player, "skip respawn checkpoint with missing id entry=" + CheckpointEntryLabel(entry));
        return false;
    }

    for (const FlorrBtMap::Checkpoint& checkpoint : map.checkpoints)
    {
        if (!checkpoint.is_save) continue;
        if (checkpoint.id != entry.checkpoint_id) continue;

        if (checkpoint.level != entry.level)
            LogCheckpoint(player, "checkpoint level changed for " + CheckpointEntryLabel(entry) +
                                      " map_level=" + std::to_string(checkpoint.level));

        if (checkpoint.w > 0.f && checkpoint.h > 0.f && RandomPointInCheckpoint(world, checkpoint, out_pos))
        {
            LogCheckpoint(player, "respawn selected " + CheckpointLabel(checkpoint) + " pos=" + Vec2String(out_pos));
            return true;
        }

        LogCheckpoint(player, "respawn point failed for " + CheckpointLabel(checkpoint) +
                                  " entry=" + CheckpointEntryLabel(entry));
        return false;
    }

    LogCheckpoint(player, "respawn checkpoint id not found entry=" + CheckpointEntryLabel(entry));
    return false;
}

bool PickStackCheckpointRespawnPosition(CPlayer& player, const CGameWorld& world, const FlorrBtMap& map,
                                        florrbt::Vector2f& out_pos)
{
    if (player.m_cp_stack.empty())
    {
        LogCheckpoint(player, "respawn has empty checkpoint stack");
        return false;
    }

    if (player.m_cp_stack.back().count > 0)
    {
        const std::string before_stack = CheckpointStackLabel(player);
        --player.m_cp_stack.back().count;
        const SPlayerCheckpointEntry current_entry = player.m_cp_stack.back();
        if (PickCheckpointRespawnPosition(player, world, map, current_entry, out_pos))
        {
            LogCheckpoint(player, "respawn keep current checkpoint " + CheckpointEntryLabel(current_entry) + " stack " +
                                      before_stack + " -> " + CheckpointStackLabel(player));
            return true;
        }

        LogCheckpoint(player, "respawn pop unresolved protected checkpoint " + CheckpointEntryLabel(current_entry));
        player.m_cp_stack.pop_back();
    } else
    {
        const std::string before_stack = CheckpointStackLabel(player);
        const SPlayerCheckpointEntry current_entry = player.m_cp_stack.back();
        player.m_cp_stack.pop_back();
        LogCheckpoint(player, "respawn discard depleted checkpoint " + CheckpointEntryLabel(current_entry) + " stack " +
                                  before_stack + " -> " + CheckpointStackLabel(player));
    }

    while (!player.m_cp_stack.empty())
    {
        const SPlayerCheckpointEntry entry = player.m_cp_stack.back();
        if (PickCheckpointRespawnPosition(player, world, map, entry, out_pos)) return true;
        LogCheckpoint(player, "respawn pop unresolved checkpoint " + CheckpointEntryLabel(entry));
        player.m_cp_stack.pop_back();
    }
    LogCheckpoint(player, "respawn exhausted checkpoint stack");
    return false;
}

florrbt::Vector2f PickRespawnAreaPosition(const CPlayer& player, CGameWorld& world)
{
    const FlorrBtMap* map = world.GetMap();
    if (map)
    {
        std::vector<size_t> checkpoints;
        for (size_t i = 0; i < map->checkpoints.size(); ++i)
        {
            if (!map->checkpoints[i].is_respawn_area) continue;
            if (map->checkpoints[i].w > 0.f && map->checkpoints[i].h > 0.f) checkpoints.push_back(i);
        }
        if (!checkpoints.empty())
        {
            std::uniform_int_distribution<size_t> dist(0, checkpoints.size() - 1);
            florrbt::Vector2f pos;
            const FlorrBtMap::Checkpoint& checkpoint = map->checkpoints[checkpoints[dist(RespawnRng())]];
            if (RandomPointInCheckpoint(world, checkpoint, pos))
            {
                LogCheckpoint(player, "respawn selected respawn_area " + CheckpointLabel(checkpoint) +
                                          " pos=" + Vec2String(pos));
                return pos;
            }
        }
    }

    LogCheckpoint(player, "respawn selected default pos=" +
                              Vec2String({ game_config::player_respawn_x, game_config::player_respawn_y }));
    return { game_config::player_respawn_x, game_config::player_respawn_y };
}

florrbt::Vector2f PickRespawnPosition(CPlayer& player, CGameWorld& world, bool consume_checkpoint = true)
{
    if (const FlorrBtMap* map = world.GetMap())
    {
        florrbt::Vector2f saved_pos;
        if (!consume_checkpoint) {
            for (auto it = player.m_cp_stack.rbegin(); it != player.m_cp_stack.rend(); ++it)
                if (PickCheckpointRespawnPosition(player, world, *map, *it, saved_pos)) return saved_pos;
            return PickRespawnAreaPosition(player, world);
        }
        if (PickStackCheckpointRespawnPosition(player, world, *map, saved_pos)) return saved_pos;
    }
    return PickRespawnAreaPosition(player, world);
}
}

void CPlayerLifecycleService::ProcessDropPickups(const std::vector<std::unique_ptr<CPlayer>>& players,
                                                 IPlayerLifecycleNotifier& notifier) const
{
    for (const auto& player : players)
    {
        if (!player || !player->IsConnected() || !player->IsAuthenticated()) continue;
        CCharacterService::SampleLocation(*player);
        if (ShouldUpdatePlayerCheckpoint(*player)) UpdatePlayerCheckpoint(*player);
        if (player->TickDropPickup())
        {
            notifier.QueueInventoryUpdate(*player);
            notifier.QueueOwnerStateUpdate(*player);
        }
    }
}

CEntity* CPlayerLifecycleService::SpawnPlayer(CPlayer& player, CGameWorld& world, EPlayerSpawnReason reason,
                                             const SCharacterLocation* resume) const
{
    if (!player.CanEnterWorld(world)) return nullptr;
    if (world.IsRecovering()) return nullptr;
    const bool entering_world = player.GetWorld() != &world;
    const auto* previous_world = player.GetWorld();
    const SWorldHandle previous_world_handle = previous_world
        ? SWorldHandle{previous_world->GetId(), previous_world->GetInstanceGeneration()} : SWorldHandle{};
    std::vector<SPlayerCheckpointEntry> checkpoint_stack_before;
    if (reason == EPlayerSpawnReason::Respawn) checkpoint_stack_before = player.m_cp_stack;

    std::optional<florrbt::Vector2f> spawn_pos;
    if (resume && resume->alive && resume->has_position)
        spawn_pos = florrbt::Vector2f{static_cast<float>(resume->x), static_cast<float>(resume->y)};
    if (!spawn_pos)
        if (auto* controller = world.GetController()) spawn_pos = controller->SelectPlayerSpawn(world, player, reason);
    if (!spawn_pos)
    {
        spawn_pos = reason == EPlayerSpawnReason::MenuResume ? PickRespawnPosition(player, world, false)
                  : reason == EPlayerSpawnReason::Respawn ? PickRespawnPosition(player, world)
                                                          : PickRespawnAreaPosition(player, world);
    }

    auto restore_checkpoint_stack = [&]() {
        if (reason == EPlayerSpawnReason::Respawn) player.m_cp_stack = checkpoint_stack_before;
    };
    if (resume)
    {
        const auto safe = world.NearestUnblockedPosition(*spawn_pos, game_config::mob_player_flower_radius);
        if (!safe) { restore_checkpoint_stack(); return nullptr; }
        spawn_pos = safe;
    }

    auto entity = CreateMob(EMobType::PlayerFlower, &world, *spawn_pos, ERarity::Common);
    auto* raw_flower = dynamic_cast<CPlayerFlower*>(entity.get());
    if (!raw_flower)
    {
        restore_checkpoint_stack();
        return nullptr;
    }

    auto* old_mob = dynamic_cast<CMobBase*>(player.GetEntity());
    auto* old_flower = dynamic_cast<CPlayerFlower*>(old_mob);
    const auto inherited_lock = old_flower && old_flower->Detachment().HasDeferredLock()
        ? std::optional{old_flower->Detachment()} : std::nullopt;
    const EWorldPlane inherited_plane = old_flower ? old_flower->Plane() : EWorldPlane::Material;
    std::string scope_error;
    auto progress = player.PrepareGameplayScope(world, world.GetController(), raw_flower, scope_error);
    if (!progress)
    {
        LOG_WARN("player", scope_error);
        restore_checkpoint_stack();
        return nullptr;
    }
    std::unique_ptr<IController> released_ai;
    if (old_mob && !old_flower && !old_mob->IsMarkedForDes() && !old_mob->IsDead())
        if (const auto* prototype = FindMobPrototype(old_mob->GetMobType()); prototype && prototype->m_controller_factory)
            released_ai = prototype->m_controller_factory(old_mob->GetRarity());
    raw_flower->m_name = player.GetName();
    if (inherited_lock)
        raw_flower->RestorePlaneState(inherited_plane, *inherited_lock);
    else if (resume && (resume->alive || resume->detachment_lock_slot >= 0))
    {
        SDetachmentState detachment;
        detachment.value = static_cast<float>(resume->detachment);
        detachment.phase = static_cast<EDetachmentPhase>(resume->detachment_phase);
        detachment.lock_remaining = static_cast<float>(resume->detachment_lock_remaining);
        detachment.deferred_delta = resume->detachment_deferred_delta;
        detachment.lock_slot = resume->detachment_lock_slot;
        detachment.lock_slot_epoch = resume->detachment_lock_slot_epoch;
        detachment.lock_rarity = resume->detachment_lock_rarity;
        raw_flower->RestorePlaneState(resume->plane == ECharacterPlane::Pallid ? EWorldPlane::Pallid : EWorldPlane::Material,
                                      detachment);
    }
    raw_flower = dynamic_cast<CPlayerFlower*>(world.InsertEntity(std::move(entity)));
    if (!raw_flower)
    {
        restore_checkpoint_stack();
        return nullptr;
    }

    if (old_flower)
    {
        if (inherited_lock)
        {
            auto transferred = old_flower->Detachment();
            transferred.ClearDeferredLock();
            old_flower->RestorePlaneState(old_flower->Plane(), transferred);
        }
        old_flower->PrepareRespawnDestroy(EEntityRemovalReason::Replaced);
    }
    player.SetOwnedEntity(raw_flower);
    if (old_mob && !old_flower) old_mob->ReleasePlayerControl(std::move(released_ai));
    progress->Commit(old_flower);
    if (raw_flower->Detachment().HasDeferredLock()) raw_flower->RebindPhantomBandageLockSource();
    raw_flower->SynchronizeEnvironment();

    if (auto* controller = world.GetController())
    {
        controller->OnPlayerEntityReady(world, player, *raw_flower, reason);
        if (reason == EPlayerSpawnReason::Login || entering_world) controller->OnPlayerArrivalCommitted(world, player);
    }
    if (reason == EPlayerSpawnReason::Login) player.ConsumeUseNewPlayerSpawn();
    auto* ready_flower = dynamic_cast<CPlayerFlower*>(player.GetEntity());
    if (ready_flower) ready_flower->SynchronizeEnvironment();
    if (ready_flower)
    {
        player.m_character_resume_pending = false;
        CCharacterService::SaveLocation(player);
        if (reason == EPlayerSpawnReason::Login || entering_world)
            world.GameplayEvents().Publish(SAreaEntered{
                CaptureGameplaySubject(world, ready_flower->GetHandle()), previous_world_handle,
                reason == EPlayerSpawnReason::Login ? "login" : "spawn"});
    }

    player.m_logged_missing_entity = false;
    LOG_INFO("network", "Player " + std::to_string(player.GetId()) +
                            (reason == EPlayerSpawnReason::Login ? " spawned" : " respawned"));
    return ready_flower;
}

bool CPlayerLifecycleService::RespawnPlayer(CPlayer& player, CGameWorld& world,
                                           IPlayerLifecycleNotifier& notifier) const
{
    const auto* previous_world = player.GetWorld();
    const auto previous_generation = previous_world ? previous_world->GetInstanceGeneration() : 0;
    if (!SpawnPlayer(player, world, EPlayerSpawnReason::Respawn)) return false;
    if (player.IsConnected())
    {
        const auto* current_world = player.GetWorld();
        if (current_world && current_world->GetInstanceGeneration() == previous_generation)
            notifier.QueuePlayerState(player);
        else
            notifier.QueueWelcome(player);
    }
    return true;
}

void CPlayerLifecycleService::RespawnDeadControlledEntities(const std::vector<std::unique_ptr<CPlayer>>& players,
                                                            CGameWorld& respawn_world,
                                                            IPlayerLifecycleNotifier& notifier) const
{
    for (const auto& player : players)
    {
        if (!player || !player->IsAuthenticated()) continue;

        CEntity* entity = player->GetEntity();
        if (!entity)
        {
            if (!player->HasOwnedEntity() && !player->NeedsRespawn()) continue;
            CGameWorld& destination = player->GetWorld() ? *player->GetWorld() : respawn_world;
            RespawnPlayer(*player, destination, notifier);
            continue;
        }
        if (dynamic_cast<CPlayerFlower*>(entity)) continue;
        if (!entity->IsDead()) continue;

        CGameWorld* current_world = entity->GameWorld();
        if (!current_world) current_world = &respawn_world;
        RespawnPlayer(*player, *current_world, notifier);
    }
}

void CPlayerLifecycleService::NotifyPlayerLogin(CPlayer& player, IPlayerLifecycleNotifier& notifier) const
{
    notifier.QueueWelcome(player);
}

void CPlayerLifecycleService::NotifyPlayerWorldChanged(CPlayer& player, IPlayerLifecycleNotifier& notifier) const
{
    notifier.QueueWelcome(player);
}
