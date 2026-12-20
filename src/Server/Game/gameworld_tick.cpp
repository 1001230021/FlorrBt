#include "gameworld_internal.h"

using namespace gameworld_detail;

bool CGameWorld::CanUseEmptyPassiveTick() const
{
    // No existing entity is silently frozen: buffs, projectiles, persistent NPCs,
    // chains and AlwaysTick dependencies all require the ordinary fixed step.
    const bool empty = m_tick_policy == ETickPolicy::EmptyPassive && !IsRecovering() &&
           (!m_p_controller || m_p_controller->AllowsEmptyWorldSleep()) &&
           !m_transition_active && !IsCombatEventActive() && GetPlayerCount() == 0 &&
           m_live_entities.empty() && m_cleanup_entities.empty() && m_pending_psionic_damage.empty() &&
           m_plane_changes.empty() && m_detachment_conversions.empty() && m_carried_entities.empty();
    if (!empty) return false;
    if (m_p_game_context)
        for (const auto& player : m_p_game_context->Players())
        {
            if (!player) continue;
            if (player->GetAffiliationWorld() == this) return false;
            if (!player->IsAuthenticated() || !player->IsInStartMenu()) continue;
            const auto resume = player->MenuResumeWorld();
            auto* saved = resume.generation ? m_p_game_context->Worlds().FindWorldById(resume.id) : nullptr;
            if (saved && saved->GetInstanceGeneration() == resume.generation &&
                (saved == this || m_p_game_context->Worlds().AffiliationWorld(*saved) == this)) return false;
        }
    return true;
}

void CGameWorld::Tick(float dt)
{
    Tick(SFrameTime::Synthetic(dt));
}

void CGameWorld::Tick(const SFrameTime& frame)
{
    if (IsRecovering()) return;
    const float dt = frame.simulation_dt;
    if (!frame.valid) return;
    if (!std::isfinite(dt) || dt <= 0.f) return;
    if (m_tick_active || m_frame_dispatch_active) throw std::logic_error("Cannot recursively tick a world");
    struct SFrameScope { bool& active; SFrameScope(bool& value) : active(value) { active = true; } ~SFrameScope() { active = false; } } frame_scope(m_frame_dispatch_active);
    const bool profile_cost = game_config::world_tick_telemetry_enabled;
    const auto tick_started = profile_cost ? SFrameTime::steady_clock::now() : SFrameTime::steady_clock::time_point{};
    m_frame_time = frame;
    m_passive_deadlines.Advance(frame);
    if (IsRecovering()) return;
    m_last_tick_passive = CanUseEmptyPassiveTick();
    const auto record_cost = [&] {
        if (profile_cost) m_tick_telemetry.Record(
            std::chrono::duration<double, std::milli>(SFrameTime::steady_clock::now() - tick_started).count(),
            game_config::world_tick_budget_ms, !m_last_tick_passive);
    };
    if (m_last_tick_passive)
    {
        m_detachment_field.Advance(dt);
        m_last_active_entity_count = 0;
        record_cost();
        return;
    }
    {
    struct STickScope
    {
        bool& active;
        explicit STickScope(bool& value) : active(value) { active = true; }
        ~STickScope() { active = false; }
    } tick_scope(m_tick_active);
    auto run_tick_phases = [this, dt](auto&& phase_done) {
        Cleanup();
        CollectActiveEntitiesForTick();
        phase_done(ETickPhase::ActiveCollection);

        m_retire_sweep_timer += dt;
        if (m_retire_sweep_timer >= k_retire_sweep_interval)
        {
            RetireInactiveMobs(m_retire_sweep_timer);
            m_retire_sweep_timer = 0.f;
        }

        if (m_p_controller) m_p_controller->OnTick(*this, dt);
        RemoveTransferredActiveEntities();
        phase_done(ETickPhase::Rules);

        TickEntityPhase(CEntity::ETickPhase::Begin, dt);
        phase_done(ETickPhase::Begin);
        UpdatePallidAggregateNetworks(dt);
        TickEntityPhase(CEntity::ETickPhase::Intent, dt);
        phase_done(ETickPhase::Intent);
        TickEntityPhase(CEntity::ETickPhase::Forces, dt);
        phase_done(ETickPhase::Forces);
        TickEntityPhase(CEntity::ETickPhase::Motion, dt);
        SyncSpatialPositionsAndLargeMemberships(m_active_entities);
        phase_done(ETickPhase::Motion);

        TickEntityPhase(CEntity::ETickPhase::Constraints, dt);
        FlushPendingPsionicDamage();
        ApplyChainConstraints(dt);
        RefreshAttachedMissileTransforms(m_active_entities);
        ResolveWallCollisions(m_active_entities);
        ResolveCarryConstraints(m_active_entities);
        RefreshAttachedMissileTransforms(m_active_entities);
        ResolveBodyGeometry(m_active_entities, dt);
        ResolveWallCollisions(m_active_entities, false);
        ResolveCarryConstraints(m_active_entities);
        RefreshAttachedMissileTransforms(m_active_entities);
        phase_done(ETickPhase::Constraints);

        TickEntityPhase(CEntity::ETickPhase::Environment, dt);
        AdvanceDetachment(dt);
        // An entity integrates exposure over this physics interval using the
        // concentration sampled at its start. Publish completed 5Hz field steps
        // only after all entities have consumed that interval, avoiding a one-
        // frame early field change when 0.2s is divided into 0.05s World ticks.
        m_detachment_field.Advance(dt);
        SyncSpatialPositions(m_active_entities);
        phase_done(ETickPhase::Environment);

        TickEntityPhase(CEntity::ETickPhase::Actions, dt);
        m_owner_driven_entities.clear();
        for (auto* entity : m_active_entities)
            if (entity && !entity->FrameUsesWorldTick() && entity->GetProjectileType() == EProjectileType::Petal)
                m_owner_driven_entities.push_back(entity);
        ResolveWallCollisions(m_owner_driven_entities);
        RefreshAttachedMissileTransforms(m_active_entities);
        SyncSpatialPositionsAndMemberships(m_active_entities);
        phase_done(ETickPhase::Actions);
        TickEntityPhase(CEntity::ETickPhase::Requests, dt);
        phase_done(ETickPhase::Requests);
        ResolveCollisions(m_active_entities, dt);
        ProcessPallidAggregateFusions(dt);
        FlushPendingPsionicDamage();
        ResolveCarryConstraints(m_active_entities);
        RefreshAttachedMissileTransforms(m_active_entities);
        for (auto* entity : m_active_entities)
            if (auto* mob = dynamic_cast<CMobBase*>(entity); mob && mob->GameWorld() == this)
                mob->SynchronizeEnvironmentAfterDisplacement();
        SyncSpatialPositionsAndMemberships(m_active_entities);
        phase_done(ETickPhase::EntityCollision);

        TickEntityPhase(CEntity::ETickPhase::Effects, dt);
        FlushPendingPsionicDamage();
        SyncSpatialPositionsAndMemberships(m_active_entities);
        phase_done(ETickPhase::Effects);

        CommitDetachmentConversions();
        CommitPlaneChanges();
        ClearFrameViews();
        Cleanup();
        phase_done(ETickPhase::Cleanup);
    };

    if (!game_config::world_tick_phase_profile_enabled)
    {
        run_tick_phases([](ETickPhase) {});
    }
    else
    {
        using tick_clock = std::chrono::steady_clock;
        std::array<double, tick_phase_count> sample_ms{};
        auto phase_started = tick_clock::now();
        run_tick_phases([&](ETickPhase phase) {
            const auto now = tick_clock::now();
            sample_ms[static_cast<std::size_t>(phase)] =
                std::chrono::duration<double, std::milli>(now - phase_started).count();
            phase_started = now;
        });

        ++m_tick_phase_telemetry.samples;
        m_tick_phase_telemetry.last_ms = sample_ms;
        for (std::size_t i = 0; i < tick_phase_count; ++i)
        {
            m_tick_phase_telemetry.total_ms[i] += sample_ms[i];
            m_tick_phase_telemetry.max_ms[i] = std::max(m_tick_phase_telemetry.max_ms[i], sample_ms[i]);
        }
    }
    }
    // 模拟屏障已解除：玩法可以在这里补做必须在非 ticking 状态提交的玩家事务（例如附身）。
    if (m_p_controller) m_p_controller->OnTickCompleted(*this);
    record_cost();
}

void CGameWorld::RecordCombatDamage(const CEntity& target, float amount, EDamageType damage_type, CEntity* source)
{
    if (!std::isfinite(amount) || amount <= 0.f || target.Id() < 0 || !target.IsVisible()) return;
    const uint8_t kind = static_cast<uint8_t>(BaseDamageType(damage_type));
    const uint64_t key = (static_cast<uint64_t>(target.Id()) << 8) | kind;
    // 只保留尚未发送的有界反馈批次，快照批次结束后清空。
    auto found = m_combat_feedback_indices.find(key);
    if (found == m_combat_feedback_indices.end())
    {
        if (m_combat_feedback.size() >= 256) return;
        m_combat_feedback_indices.emplace(key, m_combat_feedback.size());
        SCombatFeedbackHit entry;
        entry.target_id = static_cast<std::uint32_t>(target.Id());
        entry.kind = kind;
        entry.world_plane = static_cast<std::uint8_t>(target.Plane());
        m_combat_feedback.push_back(entry);
        found = m_combat_feedback_indices.find(key);
    }
    auto& hit = m_combat_feedback[found->second];
    if (hit.target_generation != target.Generation()) hit.amount = 0.f;
    hit.target_generation = target.Generation();
    hit.radius = target.Radius();
    hit.amount = std::min(1.e30f, hit.amount + amount);
    hit.pos = target.Pos();
    for (int depth = 0; source && depth < 8; ++depth)
    {
        const auto* projectile = dynamic_cast<const CProjectile*>(source);
        if (!projectile || !projectile->GetOwner() || projectile->GetOwner() == source) break;
        source = projectile->GetOwner();
    }
    if (source)
    {
        hit.source_type = source->GetNetworkType();
        if (const auto* mob = dynamic_cast<const CMobBase*>(source))
        {
            hit.source_rarity = static_cast<uint8_t>(mob->GetRarity());
            if (const auto* prototype = FindMobPrototype(mob->GetMobType());
                prototype && prototype->m_visual_proxy_type != EMobType::None)
                hit.source_type = static_cast<uint8_t>(prototype->m_visual_proxy_type);
        }
    } else
    {
        hit.source_type = 0;
        hit.source_rarity = 0;
    }
}

void CGameWorld::CollectActiveEntitiesForTick()
{
    BuildActiveTickViews(*this, m_active_tick_views, m_player_tick_views);
    m_active_entities.clear();
    m_active_entities.reserve(m_always_tick_entities.size() + m_conditional_tick_entities.size());

    ++m_active_tick_marker;
    if (m_active_tick_marker == 0)
    {
        m_active_tick_marker = 1;
        for (CEntity* entity : m_live_entities)
            if (entity) { entity->ActiveTickMarker() = 0; entity->m_birth_tick_marker = 0; }
    }

    auto add_active_entity = [this](CEntity* entity) {
        if (!entity || entity->GameWorld() != this || !CanSimulateThisTick(*entity)) return;
        if (entity->ActiveTickMarker() == m_active_tick_marker) return;
        entity->ActiveTickMarker() = m_active_tick_marker;
        entity->m_frame_world_tick = !entity->SkipWorldTick();
        entity->PrevPos() = entity->Pos();
        m_active_entities.push_back(entity);
    };

    for (CEntity* entity : m_always_tick_entities)
        add_active_entity(entity);

    for (const active_tick_view& view : m_active_tick_views)
    {
        ForEachEntityInEdgeRange(view.center, view.radius, [&](CEntity* entity) {
            if (!entity || !entity->AllowSkipTick()) return;
            if (entity->Plane() != view.plane) return;
            if (EffectiveTickMode(entity) == EEntityTickMode::PlayerVisible) return;
            add_active_entity(entity);
        });
    }

    for (CEntity* entity : m_conditional_tick_entities)
    {
        if (!entity || entity->IsMarkedForDes() || entity->GameWorld() != this) continue;
        const float entity_horizon = std::max(0.f, entity->TickHorizon());
        for (const player_tick_view& player_view : m_player_tick_views)
        {
            if (entity->Plane() != player_view.plane) continue;
            const float entity_sees_player = entity_horizon + player_view.radius;
            const float player_sees_entity = player_view.horizon + std::max(0.f, entity->Radius());
            const float activation_radius = std::max(entity_sees_player, player_sees_entity);
            if (DistanceSq(entity->Pos(), player_view.center) > activation_radius * activation_radius) continue;
            add_active_entity(entity);
            break;
        }
    }
    std::vector<SEntityHandle> dependencies;
    for (size_t index = 0; index < m_active_entities.size(); ++index)
    {
        dependencies.clear();
        m_active_entities[index]->CollectTickDependencies(dependencies);
        for (const auto& handle : dependencies) add_active_entity(ResolveEntity(handle));
    }
    std::sort(m_active_entities.begin(), m_active_entities.end(), [](const CEntity* first, const CEntity* second) {
        return first->Id() < second->Id();
    });
    m_last_active_entity_count = m_active_entities.size();
}

void CGameWorld::RetireInactiveMobs(float elapsed)
{
    const float retire_seconds = std::max(0.f, game_config::mob_inactive_retire_seconds);
    for (CEntity* entity : m_live_entities)
    {
        if (!entity || entity->IsMarkedForDes() || entity->GameWorld() != this) continue;
        if (!entity->IsEntityType(EEntityType::Mob)) continue;
        CMobBase* mob = static_cast<CMobBase*>(entity);
        if (entity->Plane() == EWorldPlane::Pallid) continue;
        if (mob->ActiveTickMarker() == m_active_tick_marker || GetMobSpawnRarityExcess(*mob) >= 2)
        {
            mob->ResetInactiveSeconds();
            continue;
        }
        bool visible_to_player = false;
        for (const player_tick_view& player_view : m_player_tick_views)
        {
            const float view_radius = player_view.horizon + std::max(0.f, mob->Radius());
            if (DistanceSq(mob->Pos(), player_view.center) <= view_radius * view_radius)
            {
                visible_to_player = true;
                break;
            }
        }
        if (visible_to_player) continue;
        mob->AddInactiveSeconds(elapsed);
        if (retire_seconds > 0.f && mob->InactiveSeconds() >= retire_seconds)
        {
            // 子世界仍挂载时，入口不能因父世界无人观看而自然消退。
            // 主动销毁入口和副本关闭仍经过原来的移除流程。
            if (m_p_game_context && m_p_game_context->Worlds().HasMountedWorldForEntrance(mob->GetHandle()))
            {
                mob->ResetInactiveSeconds();
                continue;
            }
            mob->MarkForDestroy(EEntityRemovalReason::Despawned);
        }
    }
}

void CGameWorld::TickEntityPhase(CEntity::ETickPhase phase, float dt)
{
    for (CEntity* entity : m_active_entities)
    {
        if (!entity || entity->IsMarkedForDes()) continue;
        if (entity->GameWorld() != this) continue;
        if (!CanSimulateThisTick(*entity)) continue;
        const bool passive_mob_phase = entity->IsEntityType(EEntityType::Mob) &&
            (phase == CEntity::ETickPhase::Begin || phase == CEntity::ETickPhase::Environment || phase == CEntity::ETickPhase::Effects);
        if ((!entity->FrameUsesWorldTick() || entity->SkipWorldTick()) && !passive_mob_phase) continue;
        entity->TickPhase(phase, dt);
    }
}

void CGameWorld::RemoveTransferredActiveEntities()
{
    auto remove_transferred = [this](CEntity* entity) { return !entity || entity->GameWorld() != this; };
    m_active_entities.erase(std::remove_if(m_active_entities.begin(), m_active_entities.end(), remove_transferred),
                            m_active_entities.end());
}
