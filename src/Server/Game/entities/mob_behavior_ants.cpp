#include "mob_behavior_internal.h"
#include "../gameworld.h"

namespace mob_behavior_detail
{
void CAntEggMob::CaptureRuntimeSnapshot(CSnapshotWriter& writer) const
{
    writer.Field("initialized", m_initialized);
    writer.Field("auto_hatch_timer", m_auto_hatch_timer);
}

bool CAntEggMob::RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error)
{
    if (!CBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
    m_initialized = reader.Bool("initialized", m_initialized);
    const float auto_hatch_timer = reader.Float("auto_hatch_timer", m_auto_hatch_timer);
    m_auto_hatch_timer = auto_hatch_timer < 0.f ? -1.f : auto_hatch_timer;
    return true;
}

void CAntEggMob::OnTickBegin(float dt)
{
    CBasicMob::OnTickBegin(dt);
    InitializeByType();
}

void CAntEggMob::OnTickIntent(float dt)
{ if (IsPlayerControlled()) CBasicMob::OnTickIntent(dt); }

void CAntEggMob::OnTickActions(float dt)
{
    if (m_auto_hatch_timer >= 0.f)
    {
        m_auto_hatch_timer -= dt;
        if (m_auto_hatch_timer <= 0.f)
        {
            Hatch(AutoHatchType(), true);
            MarkForDestroy(EEntityRemovalReason::Transformed);
            return;
        }
    }

}

void CAntEggMob::OnTickMotion(float dt)
{
    CBasicMob::OnTickMotion(dt);
    m_vel *=
        std::pow(game_config::mob_stop_damping, std::max(0.f, dt) * game_config::mob_stop_damping_ticks_per_second);
}

void CAntEggMob::OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type)
{
    bool was_dead = IsMarkedForDes() || IsDead();
    CBasicMob::OnTakeDamage(dmg, attacker, dmg_type);
    if (was_dead || !IsMarkedForDes()) return;

    EMobType hatch_type = NaturalDeathHatchType();
    if (hatch_type == EMobType::None) return;
    if (!CheckChance(game_config::mob_ant_egg_death_hatch_chance)) return;
    Hatch(hatch_type, false);
}

void CAntEggMob::InitializeByType()
{
    if (m_initialized) return;
    m_initialized = true;
    if (AutoHatchType() != EMobType::None)
        m_auto_hatch_timer = std::max(0.f, game_config::mob_queen_laid_egg_hatch_time);
}

EMobType CAntEggMob::AutoHatchType() const
{
    switch (GetMobType())
    {
    case EMobType::QueenAntEgg:
        return EMobType::SoldierAnt;
    case EMobType::QueenFireAntEgg:
        return EMobType::SoldierFireAnt;
    default:
        return EMobType::None;
    }
}

EMobType CAntEggMob::NaturalDeathHatchType() const
{
    switch (GetMobType())
    {
    case EMobType::AntEgg:
        return EMobType::BabyAnt;
    case EMobType::FireAntEgg:
        return EMobType::BabyFireAnt;
    case EMobType::TermiteEgg:
        return EMobType::BabyTermite;
    default:
        return EMobType::None;
    }
}

void CAntEggMob::Hatch(EMobType hatch_type, bool preserve_owner)
{
    CGameWorld* world = GameWorld();
    if (!world || hatch_type == EMobType::None) return;

    CEntity* owner = nullptr;
    bool persist_after_owner_death = false;
    if (preserve_owner)
    {
        auto* summoned = dynamic_cast<CSummonedMeleeController*>(GetController());
        persist_after_owner_death = summoned && summoned->PersistsAfterOwnerDeath();
        owner = summoned ? summoned->GetOwner(world) : nullptr;
        if (owner && (owner->IsMarkedForDes() || owner->IsDead())) owner = nullptr;
    }

    auto spawned = CreateMob(hatch_type, world, Pos(), NetworkRarity());
    auto* mob = spawned ? dynamic_cast<CMobBase*>(spawned.get()) : nullptr;
    if (!mob) return;

    mob->SetTeam(Team());
    mob->FacingAngle() = FacingAngle();
    mob->HasFacing() = HasFacing();
    if (preserve_owner)
    {
        if (owner)
        {
            auto controller = std::make_unique<CSummonedMeleeController>(owner);
            controller->SetPersistAfterOwnerDeath(persist_after_owner_death);
            mob->SetController(std::move(controller));
        } else
        {
            mob->SetController(std::make_unique<CMeleeController>());
        }
    }
    world->InsertEntity(std::move(spawned));
}

void CQueenAntMob::CaptureRuntimeSnapshot(CSnapshotWriter& writer) const
{
    writer.Field("attack_timer", m_attack_timer);
    writer.Field("attack_windup_timer", m_attack_windup_timer);
    writer.Field("attack_recovery_timer", m_attack_recovery_timer);
    CaptureRuntimeHandle(writer, "attack_target", m_attack_target_ref);
}

bool CQueenAntMob::RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error)
{
    if (!CAttackableBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
    m_attack_timer = FiniteNonNegative(reader.Float("attack_timer", m_attack_timer));
    m_attack_windup_timer = FiniteNonNegative(reader.Float("attack_windup_timer", m_attack_windup_timer));
    m_attack_recovery_timer = FiniteNonNegative(reader.Float("attack_recovery_timer", m_attack_recovery_timer));
    m_attack_target_ref = RestoreRuntimeHandle(reader, "attack_target", GameWorld());
    return true;
}

void CQueenAntMob::OnTickActions(float dt)
{
    m_attack_timer = std::max(0.f, m_attack_timer - dt);
    m_attack_recovery_timer = std::max(0.f, m_attack_recovery_timer - dt);
    if (m_attack_windup_timer > 0.f)
    {
        m_attack_windup_timer -= dt;
        if (m_attack_windup_timer <= 0.f) SpawnQueuedAnt();
    }

    bool paused = m_attack_windup_timer > 0.f || m_attack_recovery_timer > 0.f;
    m_attacking = paused;
    if (paused)
    {
        m_vel = { 0.f, 0.f };
        return;
    }

    CAttackableBasicMob::OnTickActions(dt);
}

void CQueenAntMob::OnTickIntent(float dt)
{
    CAttackableBasicMob::OnTickIntent(dt);
    if (m_attack_windup_timer > 0.f || m_attack_recovery_timer > 0.f) m_vel = {};
}

bool CQueenAntMob::TryAttack(CEntity* target)
{
    if (!target || !GameWorld()) return false;
    if (m_attack_timer > 0.f || m_attack_windup_timer > 0.f || m_attack_recovery_timer > 0.f) return false;
    if (CountOwnedSummonedSoldierAnts(GameWorld(), this) >= game_config::mob_queen_ant_max_summons) return false;

    florrbt::Vector2f delta = target->Pos() - Pos();
    if (LengthSq(delta) > game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
    {
        FacingAngle() = std::atan2(delta.y, delta.x);
        HasFacing() = true;
    }

    m_attack_target_ref = target->GetHandle();
    m_attack_windup_timer = game_config::mob_queen_ant_attack_windup;
    m_attacking = true;
    return true;
}

void CQueenAntMob::SpawnQueuedAnt()
{
    CGameWorld* world = GameWorld();
    if (!world) return;
    if (CountOwnedSummonedSoldierAnts(world, this) >= game_config::mob_queen_ant_max_summons)
    {
        FinishAttack();
        return;
    }

    florrbt::Vector2f forward = { std::cos(FacingAngle()), std::sin(FacingAngle()) };
    if (LengthSq(forward) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        forward = { 1.f, 0.f };

    ERarity spawn_rarity = PreviousRarity(GetRarity());
    florrbt::Vector2f spawn_pos = Pos() - forward * (Radius() * game_config::mob_hornet_rear_spawn_radius_multiplier);
    EMobType egg_type =
        GetMobType() == EMobType::FireQueenAnt ? EMobType::QueenFireAntEgg : EMobType::QueenAntEgg;
    auto spawned = CreateMob(egg_type, world, spawn_pos, spawn_rarity);
    auto* egg = spawned ? dynamic_cast<CMobBase*>(spawned.get()) : nullptr;
    if (egg)
    {
        egg->SetTeam(Team());
        egg->FacingAngle() = FacingAngle();
        egg->HasFacing() = true;
        auto controller = std::make_unique<CSummonedMeleeController>(this);
        controller->SetPersistAfterOwnerDeath(true);
        egg->SetController(std::move(controller));
        world->InsertEntity(std::move(spawned));
    }
    FinishAttack();
}

void CQueenAntMob::FinishAttack()
{
    m_attack_timer = game_config::mob_queen_ant_attack_interval;
    m_attack_recovery_timer = game_config::mob_queen_ant_attack_recovery;
    m_attack_target_ref = {};
}

void CAntHoleMob::CaptureRuntimeSnapshot(CSnapshotWriter& writer) const
{
    CJsonOwner queue = MakeJsonArray();
    for (const SQueuedSpawn& queued : m_spawn_queue)
    {
        CJsonOwner value = MakeJsonObject();
        CSnapshotWriter value_writer(value.get());
        value_writer.Field("type", static_cast<int>(queued.type));
        value_writer.Field("rarity", static_cast<int>(queued.rarity));
        AppendJson(queue.get(), value.release());
    }
    writer.Node("spawn_queue", queue.release());
    writer.UInt64("spawn_index", static_cast<std::uint64_t>(m_spawn_index));
    writer.Field("release_timer", m_release_timer);
    writer.UInt64("health_wave_index", static_cast<std::uint64_t>(m_health_wave_index));
    writer.Field("same_rarity_queen_queued", m_same_rarity_queen_queued);
    writer.Field("pending_death_cleanup", m_pending_death_cleanup);
    writer.Field("death_release_ticks", m_death_release_ticks);
}

bool CAntHoleMob::RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error)
{
    if (!CBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
    m_spawn_queue.clear();
    const json_t* queue = reader.Node("spawn_queue");
    if (json_is_array(queue))
    {
        const size_t count = std::min(json_array_size(queue), max_runtime_snapshot_entries);
        m_spawn_queue.reserve(count);
        for (size_t i = 0; i < count; ++i)
        {
            CSnapshotReader value(json_array_get(queue, i));
            const int type = value.Int("type", -1);
            const ERarity rarity = static_cast<ERarity>(value.Int("rarity", -1));
            if (!IsKnownMobTypeId(type) || !IsKnownRarity(rarity))
            { error = "Invalid ant-hole queued spawn type or rarity"; return false; }
            m_spawn_queue.push_back({static_cast<EMobType>(type), rarity});
        }
    }
    m_spawn_index = static_cast<size_t>(
        std::min<std::uint64_t>(reader.UInt64("spawn_index"), static_cast<std::uint64_t>(m_spawn_queue.size())));
    m_release_timer = FiniteNonNegative(reader.Float("release_timer", m_release_timer));
    m_health_wave_index = static_cast<size_t>(
        std::min<std::uint64_t>(reader.UInt64("health_wave_index"), HealthWaves().size()));
    m_same_rarity_queen_queued = reader.Bool("same_rarity_queen_queued", m_same_rarity_queen_queued);
    m_pending_death_cleanup = reader.Bool("pending_death_cleanup", m_pending_death_cleanup);
    m_death_release_ticks = std::max(0, reader.Int("death_release_ticks", m_death_release_ticks));
    return true;
}

void CAntHoleMob::OnTickIntent(float dt)
{
    if (IsPlayerControlled()) CBasicMob::OnTickIntent(dt);
    m_vel = {};
}

void CAntHoleMob::OnTickActions(float dt)
{
    ReleaseQueuedSpawns(dt);
    if (m_pending_death_cleanup && m_spawn_index >= m_spawn_queue.size())
        MarkForDestroy(EEntityRemovalReason::Defeated);
}

void CAntHoleMob::OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type)
{
    if (m_pending_death_cleanup) return;
    if (dmg_type == EDamageType::Normal) dmg = std::max(0.f, dmg - CombatArmor(m_base_stats.armor));
    if (dmg <= 0.f) return;
    if (TrySharePsionicDamage(this, dmg, attacker, dmg_type)) return;

    float before = Health();
    ApplyDamageDirect(dmg, attacker);
    float dealt = std::max(0.f, before - Health());
    if (dealt <= 0.f) return;

    if (IsMarkedForDes())
    {
        CancelDestroy();
        Health() = 0.f;
        m_pending_death_cleanup = true;
        AllowSkipTick() = false;
        QueueAllRemainingHealthWaves();
        if (CanUseSkillTier(ERarity::Super))
        {
            LOG_INFO("loot", "AntHole pending death id=" + std::to_string(Id()) +
                                 " rarity=" + std::string(GetRarityName(GetRarity())) +
                                 " recorded_damage=" + std::to_string(RecordedDamageTotal()) +
                                 " queued_spawns_left=" + std::to_string(m_spawn_queue.size() - m_spawn_index));
        }
    } else
    {
        QueueHealthTriggeredSpawns();
    }
}

void CAntHoleMob::QueueHealthTriggeredSpawns()
{
    const float max_health = std::max(1.f, m_base_stats.max_health);
    const float health_fraction = std::clamp(Health() / max_health, 0.f, 1.f);
    const auto health_waves = HealthWaves();

    while (m_health_wave_index < health_waves.size() &&
           health_fraction <= health_waves[m_health_wave_index].health_fraction)
    {
        QueueHealthWave(health_waves[m_health_wave_index]);
        ++m_health_wave_index;
    }
}

void CAntHoleMob::QueueAllRemainingHealthWaves()
{
    const auto health_waves = HealthWaves();
    while (m_health_wave_index < health_waves.size())
    {
        QueueHealthWave(health_waves[m_health_wave_index]);
        ++m_health_wave_index;
    }
}

float CAntHoleMob::RecordedDamageTotal() const
{
    float total = 0.f;
    for (const CDamageData& damage_data : GetDamageData())
    {
        if (damage_data.m_total_dmg > 0.f) total += damage_data.m_total_dmg;
    }
    return total;
}

void CAntHoleMob::QueueHealthWave(const SHealthWave& wave)
{
    QueueSpawn(EMobType::BabyAnt, wave.baby_ants);
    QueueSpawn(EMobType::WorkerAnt, wave.worker_ants);
    QueueSpawn(EMobType::SoldierAnt, wave.soldier_ants);

    if (wave.queen && !m_same_rarity_queen_queued)
    {
        m_same_rarity_queen_queued = true;
        QueueSpawn(EMobType::QueenAnt, 1, GetRarity());
    }
}

ERarity CAntHoleMob::PickAntRarity() const
{
    const int level = GetLevel(GetRarity());
    const bool allow_same = level <= GetLevel(ERarity::Ultra);
    const float same_weight =
        allow_same ? std::max(game_config::mob_ant_hole_rarity_same_min_weight,
                              game_config::mob_ant_hole_rarity_same_base_weight -
                                  game_config::mob_ant_hole_rarity_same_level_decay * static_cast<float>(level - 1))
                   : 0.f;
    const float low_one_weight =
        std::max(game_config::mob_ant_hole_rarity_low_one_min_weight,
                 game_config::mob_ant_hole_rarity_low_one_base_weight -
                     game_config::mob_ant_hole_rarity_low_one_level_decay * static_cast<float>(level - 1));
    const float low_two_weight = game_config::mob_ant_hole_rarity_low_two_weight;
    const float total_weight = low_two_weight + low_one_weight + same_weight;

    float roll = GetLimitedRng(0.f, total_weight);
    if (roll <= low_two_weight) return RarityFromNaturalMobLevel(level - 2);
    roll -= low_two_weight;
    if (roll <= low_one_weight) return RarityFromNaturalMobLevel(level - 1);
    return RarityFromNaturalMobLevel(level);
}

void CAntHoleMob::QueueSpawn(EMobType type, int count)
{
    count = std::max(0, count);
    for (int i = 0; i < count; ++i)
        QueueSpawn(type, 1, PickAntRarity());
}

void CAntHoleMob::QueueSpawn(EMobType type, int count, ERarity rarity)
{
    count = std::max(0, count);
    for (int i = 0; i < count; ++i)
        m_spawn_queue.push_back({ type, rarity });
}

void CAntHoleMob::ReleaseQueuedSpawns(float dt)
{
    if (!GameWorld() || m_spawn_index >= m_spawn_queue.size()) return;

    if (m_pending_death_cleanup)
    {
        int ticks_left = std::max(1, game_config::mob_ant_hole_death_release_ticks - m_death_release_ticks);
        size_t remaining = m_spawn_queue.size() - m_spawn_index;
        size_t release_limit = std::max<size_t>(1, (remaining + static_cast<size_t>(ticks_left) - 1) /
                                                       static_cast<size_t>(ticks_left));
        for (size_t released = 0; released < release_limit && m_spawn_index < m_spawn_queue.size(); ++released)
        {
            ReleaseSpawn(m_spawn_queue[m_spawn_index]);
            ++m_spawn_index;
        }
        ++m_death_release_ticks;
        return;
    }

    m_release_timer += dt;
    float interval = std::max(game_config::server_fixed_dt, game_config::mob_ant_hole_release_interval);
    int release_limit = std::max(1, game_config::mob_ant_hole_release_per_tick);
    int released = 0;
    while (m_release_timer >= interval && m_spawn_index < m_spawn_queue.size() && released < release_limit)
    {
        const SQueuedSpawn& queued = m_spawn_queue[m_spawn_index];
        m_release_timer -= interval;
        ReleaseSpawn(queued);
        ++m_spawn_index;
        ++released;
    }
}

void CAntHoleMob::ReleaseSpawn(const SQueuedSpawn& queued)
{
    if (queued.type == EMobType::None || !GameWorld()) return;

    float angle = GetLimitedRng(-game_config::pi, game_config::pi);
    florrbt::Vector2f dir = { std::cos(angle), std::sin(angle) };
    florrbt::Vector2f spawn_pos = Pos() + dir * (Radius() + game_config::mob_ant_hole_spawn_offset);
    auto mob = CreateMob(queued.type, GameWorld(), spawn_pos, queued.rarity);
    if (!mob) return;

    mob->SetTeam(Team());
    if (auto* spawned = dynamic_cast<CMobBase*>(mob.get()))
        spawned->m_vel =
            dir * std::max(game_config::mob_ant_hole_spawn_velocity_min,
                           spawned->Radius() * game_config::mob_ant_hole_spawn_velocity_radius_multiplier);
    GameWorld()->InsertEntity(std::move(mob));
}

} // namespace mob_behavior_detail
