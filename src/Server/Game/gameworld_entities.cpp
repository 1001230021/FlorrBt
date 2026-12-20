#include "gameworld_internal.h"
#include "../../Engine/map_tools.h"

using namespace gameworld_detail;

int CGameWorld::GetNewID()
{
    while (!m_free_ids.empty())
    {
        int id = m_free_ids.back();
        m_free_ids.pop_back();
        if (id < 0 || id >= static_cast<int>(m_id_in_use.size()) || m_id_in_use[id])
        {
            LOG_FATAL("gameworld", "Corrupt free ID " + std::to_string(id));
            continue;
        }
        m_id_in_use[id] = 1;
        return id;
    }

    const int id = m_next_id++;
    if (id >= static_cast<int>(m_id_in_use.size())) m_id_in_use.resize(static_cast<size_t>(id) + 1, 0);
    m_id_in_use[id] = 1;
    return id;
}

void CGameWorld::FreeID(int id)
{
    if (id < 0 || id >= static_cast<int>(m_id_in_use.size()) || !m_id_in_use[id])
    {
        LOG_FATAL("gameworld", "Free ID " + std::to_string(id) + " twice");
        return;
    }

    m_id_in_use[id] = 0;
    m_free_ids.push_back(id);
}

void CGameWorld::RegisterLiveEntity(CEntity* entity)
{
    if (!entity) return;
    entity->m_birth_tick_marker = m_tick_active ? m_active_tick_marker : 0;
    if (auto* chain = dynamic_cast<CChainEntity*>(entity)) m_chains.push_back(chain);
    entity->LiveIndex() = m_live_entities.size();
    m_live_entities.push_back(entity);
    m_spatial_grid.InsertTracked(entity);
    if (entity->IsMarkedForDes()) QueueEntityForCleanup(entity);
    SyncAlwaysTickMembership(entity);
    SyncConditionalTickMembership(entity);
    SyncLargeEntityMembership(entity);
}

void CGameWorld::UnregisterLiveEntity(CEntity* entity)
{
    if (!entity) return;
    m_detachment_field.RemoveSourcesOwnedBy(entity->GetHandle());
    if (auto* chain = dynamic_cast<CChainEntity*>(entity)) std::erase(m_chains, chain);
    m_spawn_habitat_cache.erase(entity->Id());
    m_spatial_grid.RemoveTracked(entity->Id());
    RemoveQueuedCleanupEntity(entity);
    RemoveAlwaysTickEntity(entity);
    RemoveConditionalTickEntity(entity);
    RemoveLargeEntity(entity);

    const size_t index = entity->LiveIndex();
    if (index >= m_live_entities.size() || m_live_entities[index] != entity)
    {
        LOG_FATAL("gameworld", "Invalid live entity index for ID " + std::to_string(entity->Id()));
        return;
    }

    CEntity* moved = m_live_entities.back();
    m_live_entities[index] = moved;
    moved->LiveIndex() = index;
    m_live_entities.pop_back();
    entity->LiveIndex() = std::numeric_limits<size_t>::max();
}

void CGameWorld::QueueEntityForCleanup(CEntity* entity)
{
    if (!entity || entity->GameWorld() != this) return;

    const size_t index = entity->CleanupIndex();
    if (index < m_cleanup_entities.size() && m_cleanup_entities[index] == entity) return;

    entity->CleanupIndex() = m_cleanup_entities.size();
    m_cleanup_entities.push_back(entity);
}

void CGameWorld::RemoveQueuedCleanupEntity(CEntity* entity)
{
    if (!entity) return;
    const size_t index = entity->CleanupIndex();
    if (index >= m_cleanup_entities.size() || m_cleanup_entities[index] != entity)
    {
        entity->CleanupIndex() = std::numeric_limits<size_t>::max();
        return;
    }

    CEntity* moved = m_cleanup_entities.back();
    m_cleanup_entities[index] = moved;
    moved->CleanupIndex() = index;
    m_cleanup_entities.pop_back();
    entity->CleanupIndex() = std::numeric_limits<size_t>::max();
}

void CGameWorld::SyncAlwaysTickMembership(CEntity* entity)
{
    if (!entity) return;

    const EEntityTickMode tick_mode = EffectiveTickMode(entity);
    const bool should_tick_always = tick_mode == EEntityTickMode::Always ||
                                    (tick_mode == EEntityTickMode::Default && !entity->AllowSkipTick());
    const bool is_always_tick = entity->AlwaysTickIndex() < m_always_tick_entities.size() &&
                                m_always_tick_entities[entity->AlwaysTickIndex()] == entity;
    if (should_tick_always == is_always_tick) return;
    if (!should_tick_always)
    {
        RemoveAlwaysTickEntity(entity);
        return;
    }

    entity->AlwaysTickIndex() = m_always_tick_entities.size();
    m_always_tick_entities.push_back(entity);
}

void CGameWorld::RemoveAlwaysTickEntity(CEntity* entity)
{
    if (!entity) return;
    const size_t index = entity->AlwaysTickIndex();
    if (index >= m_always_tick_entities.size() || m_always_tick_entities[index] != entity)
    {
        entity->AlwaysTickIndex() = std::numeric_limits<size_t>::max();
        return;
    }

    CEntity* moved = m_always_tick_entities.back();
    m_always_tick_entities[index] = moved;
    moved->AlwaysTickIndex() = index;
    m_always_tick_entities.pop_back();
    entity->AlwaysTickIndex() = std::numeric_limits<size_t>::max();
}

void CGameWorld::SyncConditionalTickMembership(CEntity* entity)
{
    if (!entity) return;

    const bool should_tick_conditionally = EffectiveTickMode(entity) == EEntityTickMode::PlayerVisible;
    const bool is_conditional_tick = entity->ConditionalTickIndex() < m_conditional_tick_entities.size() &&
                                     m_conditional_tick_entities[entity->ConditionalTickIndex()] == entity;
    if (should_tick_conditionally == is_conditional_tick) return;
    if (!should_tick_conditionally)
    {
        RemoveConditionalTickEntity(entity);
        return;
    }

    entity->ConditionalTickIndex() = m_conditional_tick_entities.size();
    m_conditional_tick_entities.push_back(entity);
}

void CGameWorld::RemoveConditionalTickEntity(CEntity* entity)
{
    if (!entity) return;
    const size_t index = entity->ConditionalTickIndex();
    if (index >= m_conditional_tick_entities.size() || m_conditional_tick_entities[index] != entity)
    {
        entity->ConditionalTickIndex() = std::numeric_limits<size_t>::max();
        return;
    }

    CEntity* moved = m_conditional_tick_entities.back();
    m_conditional_tick_entities[index] = moved;
    moved->ConditionalTickIndex() = index;
    m_conditional_tick_entities.pop_back();
    entity->ConditionalTickIndex() = std::numeric_limits<size_t>::max();
}

void CGameWorld::SyncLargeEntityMembership(CEntity* entity)
{
    if (!entity) return;
    const bool should_be_large = entity->Radius() > m_normal_entity_radius_limit;
    const bool is_large = entity->LargeSpatialIndex() < m_large_entities.size() &&
                          m_large_entities[entity->LargeSpatialIndex()] == entity;
    if (should_be_large == is_large) return;

    if (!should_be_large)
    {
        RemoveLargeEntity(entity);
        return;
    }

    entity->LargeSpatialIndex() = m_large_entities.size();
    m_large_entities.push_back(entity);
}

void CGameWorld::RemoveLargeEntity(CEntity* entity)
{
    if (!entity) return;
    const size_t index = entity->LargeSpatialIndex();
    if (index >= m_large_entities.size() || m_large_entities[index] != entity)
    {
        entity->LargeSpatialIndex() = std::numeric_limits<size_t>::max();
        return;
    }

    CEntity* moved = m_large_entities.back();
    m_large_entities[index] = moved;
    moved->LargeSpatialIndex() = index;
    m_large_entities.pop_back();
    entity->LargeSpatialIndex() = std::numeric_limits<size_t>::max();
}

CEntity* CGameWorld::InsertEntity(std::unique_ptr<CEntity> entity)
{
    if (!entity) return nullptr;
    if (entity->Id() != -1)
    {
        LOG_FATAL("gameworld", "The entity already has ID " + std::to_string(entity->Id()) + ".");
        return nullptr;
    }

    int id = GetNewID();
    if (id >= static_cast<int>(m_p_entities.size())) m_p_entities.resize(id + 1);

    if (m_p_entities[id] != nullptr)
    {
        LOG_FATAL("gameworld", "The ID " + std::to_string(id) + " is already occupied.");
        FreeID(id);
        return nullptr;
    }

    CEntity* raw_entity = entity.get();
    entity->SetGameWorld(this);
    entity->SetIdentity(id, m_next_generation++);
    if (auto* mob = dynamic_cast<CMobBase*>(raw_entity))
        if (auto* summoned = dynamic_cast<CSummonedMeleeController*>(mob->GetController()))
            if (CEntity* owner = summoned->GetOwner(this))
                if (owner->Plane() != mob->Plane()) mob->RestorePlaneState(owner->Plane(), {});
    if (m_next_generation == 0) m_next_generation = 1;
    m_p_entities[id] = std::move(entity);
    RegisterLiveEntity(raw_entity);
    // 多节根取得完整身份后才能装配；恢复插入跳过此钩子，由专门引用阶段重建。
    if (auto* mob = dynamic_cast<CMobBase*>(raw_entity))
    { mob->RebindStateOwners(); AssembleMultiSegmentMob(*mob); }
    return raw_entity;
}

bool CGameWorld::RestoreInstanceGeneration(std::uint64_t generation)
{
    if (m_transition_active) return false;
    if (!m_live_entities.empty() || generation == 0 || generation == std::numeric_limits<std::uint64_t>::max())
        return false;
    if (m_p_game_context) m_p_game_context->Extensions().DetachWorld({GetId(), GetInstanceGeneration()});
    m_instance_generation = generation;
    m_gameplay_events.Reset();
    m_interactions.Reset();
    m_pallid_parent.clear();
    m_pallid_edge_ids.clear();
    if (m_p_game_context) m_extensions = m_p_game_context->Extensions().AttachWorld(*this, m_extension_config);
    auto previous = s_next_instance_generation.load();
    while (previous < generation && !s_next_instance_generation.compare_exchange_weak(previous, generation)) {}
    return true;
}

bool CGameWorld::ConfigureDetachmentEnvironment(EWorldPlane plane, SDetachmentEnvironment environment)
{
    if (static_cast<std::size_t>(plane) > 1 ||
        !std::isfinite(environment.equilibrium) || environment.equilibrium < 0.f ||
        environment.equilibrium > 1.f || !std::isfinite(environment.time_constant) ||
        environment.time_constant <= 0.f || m_tick_active)
        return false;
    if (!m_detachment_field.SetBackground(plane, environment.equilibrium)) return false;
    m_detachment_environment = environment;
    return true;
}

bool CGameWorld::QueuePlaneChange(CEntity& entity, EWorldPlane plane)
{
    (void)entity;
    (void)plane;
    return false;
}

void CGameWorld::CommitPlaneChanges()
{
    m_plane_changes.clear();
}

void CGameWorld::AdvanceDetachment(float dt)
{
    // Advance attributes even when the AI is outside every player's active radius.
    for (CEntity* entity : m_live_entities)
    {
        if (!entity || !CanSimulateThisTick(*entity) ||
            entity->IsMarkedForDes()) continue;
        auto& state = entity->m_detachment;
        if (entity->IsDead() && !state.HasDeferredLock()) continue;
        if (state.ReadyToTransform()) continue;
        auto environment = SampleDetachmentEnvironment(entity->Plane(), entity->Pos());
        if (state.phase == EDetachmentPhase::Stable && !state.Locked() && !state.HasDeferredLock() &&
            state.value == environment.equilibrium && state.value < entity->DetachmentThreshold()) continue;
        float remaining = dt;
        auto* flower = dynamic_cast<CFlower*>(entity);
        while (flower && state.HasDeferredLock())
        {
            const float locked_time = std::min(remaining, state.lock_remaining);
            state.Advance(locked_time, environment, entity->DetachmentThreshold());
            remaining -= locked_time;
            if (state.Locked()) break;
            flower->ResolveExpiredPhantomBandage();
            if (remaining <= 0.f || entity->IsMarkedForDes()) break;
        }
        if (remaining > 0.f && !state.HasDeferredLock() && !state.ReadyToTransform())
            state.Advance(remaining, environment, entity->DetachmentThreshold());
    }
}

void CGameWorld::CommitDetachmentConversions()
{
    m_detachment_conversions.clear();
    for (CEntity* entity : m_live_entities)
        if (entity && entity->IsEntityType(EEntityType::Mob) && !entity->IsDead() && !entity->IsMarkedForDes() &&
            entity->Detachment().ReadyToTransform())
            m_detachment_conversions.push_back(entity->GetHandle());
    for (const auto& handle : m_detachment_conversions)
    {
        CEntity* entity = ResolveEntity(handle);
        if (!entity || entity->IsDead() || entity->IsMarkedForDes() || !entity->Detachment().ReadyToTransform()) continue;
        auto aggregate = CreatePallidAggregate(*this, entity->Pos(), entity->GetRarity());
        if (!aggregate) continue;
        auto* flower = dynamic_cast<CPlayerFlower*>(entity);
        if (flower) CapturePallidEcho(*aggregate, *flower);
        if (!InsertEntity(std::move(aggregate))) continue;
        if (flower) flower->EnterDeathState(true);
        else entity->MarkForDestroy(EEntityRemovalReason::Transformed);
    }
    m_detachment_conversions.clear();
}

bool CGameWorld::RestoreNextEntityGeneration(std::uint64_t generation)
{
    if (m_transition_active) return false;
    if (generation == 0 || generation == std::numeric_limits<std::uint64_t>::max()) return false;
    m_next_generation = std::max(m_next_generation, generation);
    return true;
}

CEntity* CGameWorld::InsertEntityWithIdentity(std::unique_ptr<CEntity> entity, int id, std::uint64_t generation)
{
    constexpr int max_restore_entity_id = 1000000;
    // 拒绝 UINT64_MAX，避免下一代回绕使旧句柄复活。
    if (!entity || id < 0 || id > max_restore_entity_id || generation == 0 ||
        generation == std::numeric_limits<std::uint64_t>::max())
        return nullptr;
    if (entity->Id() != -1)
    {
        LOG_ERROR("gameworld", "Restored entity already has an ID");
        return nullptr;
    }

    if (id >= static_cast<int>(m_p_entities.size())) m_p_entities.resize(static_cast<size_t>(id) + 1);
    if (m_p_entities[id])
    {
        LOG_ERROR("gameworld", "Restored entity ID " + std::to_string(id) + " is already occupied");
        return nullptr;
    }
    if (id >= static_cast<int>(m_id_in_use.size())) m_id_in_use.resize(static_cast<size_t>(id) + 1, 0);
    if (m_id_in_use[id])
    {
        LOG_ERROR("gameworld", "Restored entity ID " + std::to_string(id) + " is already marked in use");
        return nullptr;
    }

    CEntity* raw_entity = entity.get();
    entity->SetGameWorld(this);
    entity->SetIdentity(id, generation);
    m_p_entities[id] = std::move(entity);
    m_id_in_use[id] = 1;
    m_next_id = std::max(m_next_id, id + 1);
    if (generation >= m_next_generation)
    {
        m_next_generation = generation + 1;
        if (m_next_generation == 0) m_next_generation = 1;
    }
    RegisterLiveEntity(raw_entity);
    if (auto* mob = dynamic_cast<CMobBase*>(raw_entity)) mob->RebindStateOwners();
    return raw_entity;
}

bool CGameWorld::ReloadMapForRestore(std::string& error)
{
    if (m_transition_active || !m_live_entities.empty()) { error = "Cannot reload an occupied world map"; return false; }
    auto map = LoadMapFromTmj(m_map_path);
    if (!map) { error = "Cannot reload snapshot map: " + m_map_path; return false; }
    m_map = std::move(map);
    m_spawn_zone_bounds = florrbt::BuildSpawnZoneBounds(m_map->zones);
    m_spawn_habitat_cache.clear();
    m_terrain.ResetForMap();
    BuildWallGrid();
    return true;
}

void CGameWorld::ClearEntitiesForRestore()
{
    if (m_tick_active || IsCombatEventActive()) throw std::logic_error("Cannot replace entities during a simulation or combat event");
    if (m_transition_active) throw std::logic_error("Cannot restore a world during a transition");
    if (m_p_game_context) m_p_game_context->NaturalSpawnPopulation().Invalidate();
    // 替换实体容器前解除本世界玩家的旧绑定，玩家恢复阶段再连接规范句柄。
    if (m_p_game_context)
    {
        for (const auto& player : m_p_game_context->Players())
        {
            if (!player) continue;
            player->ClearOwnedEntityFromWorld(this);
        }
    }

    m_spawn_habitat_cache.clear();
    m_gameplay_events.Reset();
    m_interactions.Reset();
    m_pallid_parent.clear();
    m_pallid_edge_ids.clear();
    m_cleanup_entities.clear();
    m_always_tick_entities.clear();
    m_conditional_tick_entities.clear();
    m_large_entities.clear();
    ClearFrameViews();
    m_last_active_entity_count = 0;
    m_active_tick_views.clear();
    m_player_tick_views.clear();
    m_clear_owned_owner_keys.clear();
    m_clear_summon_owner_keys.clear();
    m_pending_psionic_damage.clear();
    m_plane_changes.clear();
    m_detachment_conversions.clear();
    m_carried_entities.clear();
    m_wall_query_visited.clear();
    m_combat_feedback.clear();
    m_combat_feedback_indices.clear();
    m_tick_phase_telemetry = {};
    m_tick_telemetry = {};
    m_passive_deadlines.Clear();
    m_retire_sweep_timer = 0.f;
    m_live_entities.clear();
    m_spatial_grid.Clear();
    m_chains.clear();
    m_p_entities.clear();
    m_free_ids.clear();
    m_id_in_use.clear();
    m_next_id = 0;
    m_next_generation = 1;
    m_active_tick_marker = 1;
    m_collision_sync_marker = 1;
}

void CGameWorld::FinalizeEntityRestore()
{
    m_detachment_field.RemoveSourcesWithMissingOwners([this](const SEntityHandle& handle) {
        const CEntity* entity = ResolveEntity(handle);
        return entity && !entity->IsMarkedForDes();
    });
    ForEachEntity([](CEntity* entity) {
        if (auto* mob = dynamic_cast<CMobBase*>(entity)) mob->SynchronizeEnvironment();
        if (auto* flower = dynamic_cast<CFlower*>(entity)) flower->RefreshPetalSuppression();
    });
    m_free_ids.clear();
    if (m_next_id > static_cast<int>(m_id_in_use.size())) m_id_in_use.resize(m_next_id, 0);
    for (int id = 0; id < m_next_id; ++id)
    {
        if (!m_id_in_use[id]) m_free_ids.push_back(id);
    }

    // 所有实体和控制器恢复后统一重建携带登记，避免旧目标在下一 Tick 前被第二个携带者占用。
    m_carried_entities.clear();
    ForEachEntity([this](CEntity* entity) {
        auto* mob = dynamic_cast<CMobBase*>(entity);
        if (!mob || !mob->GetController()) return;
        auto* pickup = mob->GetPickupController();
        if (!pickup) return;
        CEntity* carried = pickup->GetCarried(mob);
        if (!carried) return;
        if (!TryRegisterCarriedEntity(*carried, *mob)) pickup->DropCarried(mob);
    });
}

CEntity* CGameWorld::InsertEntity(CEntity* entity)
{
    if (!entity) return nullptr;
    return InsertEntity(std::unique_ptr<CEntity>(entity));
}

void CGameWorld::RemoveEntity(int id)
{
    CEntity* entity = GetEntity(id);
    if (!entity)
    {
        LOG_ERROR("gameworld", "Entity ID " + std::to_string(id) + " is invalid or already null");
        return;
    }

    entity->MarkForDestroy();
}

void CGameWorld::DestroyProjectilesOwnedBy(const SEntityHandle& owner_ref)
{
    if (!owner_ref.IsValid()) return;

    auto destroy_if_owned = [owner_ref](CEntity* entity) {
        auto* projectile = dynamic_cast<CProjectile*>(entity);
        if (projectile && owner_ref.RefersTo(projectile->m_owner_ref))
            projectile->MarkForDestroy(EEntityRemovalReason::OwnerRemoved);
    };

    ForEachEntity(destroy_if_owned);
}

void CGameWorld::DestroySummonedMobsOwnedBy(const SEntityHandle& owner_ref)
{
    if (!owner_ref.IsValid()) return;

    auto destroy_if_owned = [owner_ref](CEntity* entity) {
        auto* mob = dynamic_cast<CMobBase*>(entity);
        if (!mob) return;

        auto* controller = dynamic_cast<CSummonedMeleeController*>(mob->GetController());
        if (!controller || !controller->GetOwnerRef().RefersTo(owner_ref)) return;

        mob->MarkForDestroy(EEntityRemovalReason::OwnerRemoved);
    };

    ForEachEntity(destroy_if_owned);
}

CEntity* CGameWorld::GetEntity(int id) const
{
    if (id < 0) return nullptr;

    if (id < static_cast<int>(m_p_entities.size()) && m_p_entities[id]) return m_p_entities[id].get();
    return nullptr;
}

CEntity* CGameWorld::GetEntity(int id, std::uint64_t generation) const
{
    CEntity* entity = GetEntity(id);
    if (!entity || entity->Generation() != generation) return nullptr;
    return entity;
}

CEntity* CGameWorld::ResolveEntity(const SEntityHandle& handle) const
{
    if (!handle.IsValid()) return nullptr;
    if (handle.HasWorldIdentity() &&
        (handle.world_id != m_world_id || handle.world_instance_generation != m_instance_generation))
        return nullptr;
    return GetEntity(handle.id, handle.generation);
}

CEntity* CGameWorld::GetEntity(const SEntityHandle& handle) const
{
    return ResolveEntity(handle);
}

bool CGameWorld::TryRegisterCarriedEntity(const CEntity& carried, const CEntity& carrier)
{
    if (carried.GameWorld() != this || carrier.GameWorld() != this || !carried.SharesPlane(carrier) ||
        carried.Id() < 0 || carrier.Id() < 0 ||
        carried.IsMarkedForDes() || carrier.IsMarkedForDes() || carried.IsDead() || carrier.IsDead())
        return false;

    const SEntityHandle carried_ref = carried.GetHandle();
    const SEntityHandle carrier_ref = carrier.GetHandle();
    if (!carried_ref.IsValid() || !carrier_ref.IsValid()) return false;

    auto existing = m_carried_entities.find(carried_ref);
    if (existing != m_carried_entities.end())
    {
        const SCarriedEntityRecord& record = existing->second;
        if (record.carrier == carrier_ref)
            return true;
        if (IsCarriedEntity(carried)) return false;
    }

    m_carried_entities[carried_ref] = { carrier_ref };
    return true;
}

void CGameWorld::UnregisterCarriedEntity(const SEntityHandle& carried, const SEntityHandle& carrier)
{
    auto existing = m_carried_entities.find(carried);
    if (existing == m_carried_entities.end()) return;

    const SCarriedEntityRecord& record = existing->second;
    if (!(record.carrier == carrier))
        return;
    m_carried_entities.erase(existing);
}

bool CGameWorld::IsCarriedEntity(const CEntity& carried)
{
    const SEntityHandle carried_ref = carried.GetHandle();
    if (!carried_ref.IsValid()) return false;
    auto existing = m_carried_entities.find(carried_ref);
    if (existing == m_carried_entities.end()) return false;

    const SCarriedEntityRecord& record = existing->second;
    if (carried.GameWorld() != this || !ResolveEntity(carried_ref))
    {
        m_carried_entities.erase(existing);
        return false;
    }

    const auto* carrier = dynamic_cast<const CMobBase*>(ResolveEntity(record.carrier));
    const auto* pickup = carrier ? carrier->GetPickupController() : nullptr;
    if (!carrier || carrier->IsMarkedForDes() || carrier->IsDead() || !pickup || !pickup->IsCarrying(carrier, &carried))
    {
        m_carried_entities.erase(existing);
        return false;
    }
    return true;
}

void CGameWorld::ReleaseCarriedRelations(CEntity& entity)
{
    if (auto* mob = dynamic_cast<CMobBase*>(&entity))
        if (auto* pickup = mob->GetPickupController()) pickup->DropCarried(mob);
    const auto held = m_carried_entities.find(entity.GetHandle());
    if (held == m_carried_entities.end()) return;
    auto* carrier = dynamic_cast<CMobBase*>(ResolveEntity(held->second.carrier));
    if (carrier && carrier->GetPickupController()) carrier->GetPickupController()->DropCarried(carrier);
    else m_carried_entities.erase(held);
}

void CGameWorld::ClearFrameViews()
{
    m_active_entities.clear();
    m_owner_driven_entities.clear();
    m_contact_sweep.clear();
    m_body_contact_sweep.clear();
    m_collision_inactive_entities.clear();
    m_collision_mob_contacts.clear();
}

void CGameWorld::FlushEntityRemovals()
{
    if (m_tick_active || IsCombatEventActive()) throw std::logic_error("Cannot flush entity removals during a simulation or combat event");
    ClearFrameViews();
    Cleanup();
}

void CGameWorld::Cleanup()
{
    // 移除回调可能继续标记附属实体，须耗尽包含链条在内的整个级联闭包。
    do
    {
        auto &clear_owned_owner_keys = m_clear_owned_owner_keys;
        auto &clear_summon_owner_keys = m_clear_summon_owner_keys;
        clear_owned_owner_keys.clear();
        clear_summon_owner_keys.clear();

        auto collect_clear_owner = [&clear_owned_owner_keys, &clear_summon_owner_keys](const CEntity *entity) {
            if (entity && entity->HasTag(EEntityTag::ClearOwnedEntitiesOnDestroy))
                clear_owned_owner_keys.emplace_back(entity->GetHandle());
            if (entity && entity->HasTag(EEntityTag::ClearOwnedSummonsOnDestroy))
                clear_summon_owner_keys.emplace_back(entity->GetHandle());
        };

        while (!m_cleanup_entities.empty())
        {
            CEntity *entity = m_cleanup_entities.back();
            m_cleanup_entities.pop_back();
            if (entity)
                entity->CleanupIndex() = std::numeric_limits<size_t>::max();
            if (!entity || entity->GameWorld() != this || !entity->IsMarkedForDes())
                continue;

            const EEntityRemovalReason removal_reason = entity->RemovalReason();
            entity->NotifyDefeatOnce();
            entity->OnBeforeRemoved(removal_reason);
            if (entity->GameWorld() != this || !entity->IsMarkedForDes())
                continue;
            if (m_p_controller)
            {
                if (removal_reason == EEntityRemovalReason::Defeated)
                {
                    if (auto *mob = dynamic_cast<CMobBase *>(entity))
                        m_p_controller->OnMobDefeated(*this, *mob);
                }
                m_p_controller->OnEntityRemoved(*this, *entity, removal_reason);
            }
            if (entity->GameWorld() != this || !entity->IsMarkedForDes())
                continue;
            collect_clear_owner(entity);
            ReleaseCarriedRelations(*entity);

            const int id = entity->Id();
            m_interactions.UnregisterProvider(entity->GetHandle());
            UnregisterLiveEntity(entity);
            FreeID(id);

            if (id >= 0 && id < static_cast<int>(m_p_entities.size()) && m_p_entities[id].get() == entity)
            {
                m_p_entities[id].reset();
            }
            else
            {
                LOG_FATAL("gameworld", "Destroyed entity ID " + std::to_string(id) + " has no storage slot");
            }
        }

        auto handle_less = [](const SEntityHandle &lhs, const SEntityHandle &rhs) {
            if (lhs.world_id != rhs.world_id)
                return lhs.world_id < rhs.world_id;
            if (lhs.world_instance_generation != rhs.world_instance_generation)
                return lhs.world_instance_generation < rhs.world_instance_generation;
            if (lhs.id != rhs.id)
                return lhs.id < rhs.id;
            return lhs.generation < rhs.generation;
        };
        auto deduplicate = [&handle_less](auto &keys) {
            std::sort(keys.begin(), keys.end(), handle_less);
            keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
        };

        deduplicate(clear_owned_owner_keys);
        deduplicate(clear_summon_owner_keys);

        auto has_owner_key = [&handle_less](const auto &keys, const SEntityHandle &owner_ref) {
            if (!owner_ref.IsValid())
                return false;
            return std::binary_search(keys.begin(), keys.end(), owner_ref, handle_less);
        };

        auto destroy_if_owned = [&clear_owned_owner_keys, &clear_summon_owner_keys, &has_owner_key](CEntity *entity) {
            auto *projectile = dynamic_cast<CProjectile *>(entity);
            if (projectile && has_owner_key(clear_owned_owner_keys, projectile->m_owner_ref))
                projectile->MarkForDestroy(EEntityRemovalReason::OwnerRemoved);

            auto *mob = dynamic_cast<CMobBase *>(entity);
            if (!mob)
                return;

            auto *controller = dynamic_cast<CSummonedMeleeController *>(mob->GetController());
            if (controller && has_owner_key(clear_summon_owner_keys, controller->GetOwnerRef()))
                mob->MarkForDestroy(EEntityRemovalReason::OwnerRemoved);
        };

        if (!clear_owned_owner_keys.empty() || !clear_summon_owner_keys.empty())
            ForEachEntity(destroy_if_owned);
        for (CChainEntity *chain : m_chains)
            chain->ValidateReferences();
    } while (!m_cleanup_entities.empty());
}
