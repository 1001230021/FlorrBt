#include "melee_controller_internal.h"

using namespace melee_controller_detail;

void CBumbleBeeController::SpawnPollen(CMobBase* mob) const
{
    if (!mob || !mob->GameWorld()) return;

    int level = std::max(1, GetLevel(mob->GetRarity()));
    float damage = game_config::mob_bumblebee_pollen_base_damage *
                   std::pow(game_config::mob_damage_scale_base, static_cast<float>(level - 1));
    float health = game_config::mob_bumblebee_pollen_base_health *
                   game_config::GetMobHealthScaleForLevel(level);
    float mass = game_config::GetMobProjectileMassForLevel(level);
    float radius = std::max(1.f, mob->Radius() * game_config::mob_bumblebee_pollen_radius_multiplier);

    auto pollen = std::make_unique<CPollenProjectile>(mob->GameWorld(), mob->Pos(), radius, damage, health,
                                                      game_config::mob_bumblebee_pollen_lifetime, mass, mob);
    pollen->SetTeam(mob->Team());
    mob->GameWorld()->InsertEntity(std::move(pollen));
}

void CBumbleBeeController::SetHoneyTarget(CEntity* target)
{
    m_honey_target_ref = target ? target->GetHandle() : SEntityHandle{};
}

void CBumbleBeeController::ClearHoneyTarget() { SetHoneyTarget(nullptr); }

CEntity* CBumbleBeeController::ResolveHoneyTarget(CMobBase* mob)
{
    CGameWorld* world = mob ? mob->GameWorld() : nullptr;
    CEntity* resolved = world ? world->ResolveEntity(m_honey_target_ref) : nullptr;
    if (!resolved || !mob->SharesPlane(*resolved))
    {
        ClearHoneyTarget();
        return nullptr;
    }
    return resolved;
}

void CBumbleBeeController::OnTick(CMobBase* mob, float dt)
{
    if (!mob || !mob->GameWorld()) return;

    const SMobStats* stats = mob->GetFinalStats();
    if (!stats) return;

    if (!m_initialized)
    {
        m_heading = mob->HasFacing() ? mob->FacingAngle() : GetLimitedRng(-game_config::pi, game_config::pi);
        PickTurnTimer();
        m_initialized = true;
    }

    if (LengthSq(mob->m_vel) > game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        m_heading = std::atan2(mob->m_vel.y, mob->m_vel.x);

    CEntity* honey_target = ResolveHoneyTarget(mob);
    const float honey_search_range = std::max(stats->horizon, game_config::default_honey_attract_range);
    if (honey_target &&
        IsCurrentMeleeTargetUnavailable(mob, honey_target, honey_search_range, dt, m_honey_los_check_timer))
    {
        ClearHoneyTarget();
        honey_target = nullptr;
        m_honey_los_check_timer = 0.f;
    }
    if (!honey_target &&
        ShouldRunEntityTargetScan(m_honey_target_scan_cooldown, mob, game_config::honey_target_scan_interval_ticks))
    {
        SetHoneyTarget(FindClosestHoneyTarget(mob, honey_search_range));
        honey_target = ResolveHoneyTarget(mob);
    }

    if (honey_target)
    {
        FaceTarget(mob, honey_target);
        mob->MoveTowards(honey_target->Pos(), dt, honey_target->Radius());
    } else
    {
        m_turn_timer -= dt;
        if (m_turn_timer <= 0.f)
        {
            float max_angle = std::max(0.f, game_config::mob_bumblebee_turn_max_angle);
            m_heading += GetLimitedRng(-max_angle, max_angle);
            PickTurnTimer();
        }

        m_wave_timer += dt;
        float wave = std::sin(m_wave_timer * game_config::mob_bee_wave_frequency) * game_config::mob_bee_wave_strength *
                     game_config::mob_bumblebee_wave_strength_multiplier;
        florrbt::Vector2f target =
            mob->Pos() +
            florrbt::Vector2f(std::cos(m_heading + wave), std::sin(m_heading + wave)) *
                std::max(game_config::mob_bumblebee_wander_horizon_min,
                         stats->max_velocity * game_config::mob_bumblebee_wander_horizon_velocity_multiplier);
        mob->MoveTowards(target, dt);
    }

}

void CBumbleBeeController::OnActions(CMobBase* mob, float dt)
{
    if (!mob || !mob->GameWorld() || mob->IsDead() || mob->IsMarkedForDes()) return;
    m_pollen_timer += dt;
    float interval = std::max(game_config::server_fixed_dt, game_config::mob_bumblebee_pollen_interval);
    if (m_pollen_timer >= interval)
    {
        m_pollen_timer = std::fmod(m_pollen_timer, interval);
        SpawnPollen(mob);
    }
}

void CFireflyController::OnActions(CMobBase* mob, float dt)
{
    if (!mob || !mob->GameWorld() || mob->IsDead() || mob->IsMarkedForDes()) return;

    if (m_summoning_disabled) return;
    const ERarity rarity = mob->GetRarity();
    if (rarity != ERarity::Eternal && rarity != ERarity::Unique && rarity != ERarity::Primordial) return;
    m_skill_timer -= std::max(0.f, dt);
    if (m_skill_timer > 0.f) return;
    const float interval = std::max(game_config::server_fixed_dt,
                                    game_config::mob_firefly_summon_interval_seconds);
    m_skill_timer = rarity == ERarity::Primordial ? interval * 0.5f : interval;
    TrySummonSkill(mob);
}

void CFireflyController::CaptureSnapshot(CSnapshotWriter& writer) const
{
    CMeleeController::CaptureSnapshot(writer);
    writer.Field("skill_timer", m_skill_timer);
    writer.Field("summoning_disabled", m_summoning_disabled);
    writer.Field("summon_type", static_cast<int>(m_summon_type));
}

bool CFireflyController::RestoreSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error)
{
    if (!CMeleeController::RestoreSnapshot(reader, version, error)) return false;
    m_skill_timer = FiniteNonNegative(reader.Float("skill_timer", m_skill_timer), m_skill_timer);
    m_summoning_disabled = reader.Bool("summoning_disabled", m_summoning_disabled);
    const int summon_type = reader.Int("summon_type", static_cast<int>(m_summon_type));
    if (summon_type != static_cast<int>(EMobType::None) && !IsKnownMobTypeId(summon_type))
    { error = "Invalid Firefly summon type"; return false; }
    m_summon_type = static_cast<EMobType>(summon_type);
    return true;
}

void CFireflyController::TrySummonSkill(CMobBase* mob)
{
    CEntity* target = ResolveTarget(mob);
    if (!target) return;
    CGameWorld* world = mob->GameWorld();
    if (!world) return;

    const ERarity minion_rarity = mob->GetRarity();
    const int limit = mob->GetRarity() == ERarity::Primordial ? game_config::mob_firefly_summon_limit_primordial
                                                              : game_config::mob_firefly_summon_limit_eternal;
    if (CountNearbySummons(mob, minion_rarity) >= limit) return;

    EMobType summoned_type = m_summon_type;
    if (summoned_type == EMobType::None)
        if (IGameController* controller = world->GetController())
            summoned_type = controller->PickHabitatMobType(*world, mob->Pos());
    if (summoned_type == EMobType::None || summoned_type == EMobType::PlayerFlower)
        summoned_type = EMobType::Firefly;

    // 技能召唤保留施法者稀有度，不占自然刷新 ET/Unique 配额，也不执行自然稀有度替换。
    auto created = CreateMob(summoned_type, world, mob->Pos(), minion_rarity, false, false);
    if (!created) return;

    // 先构造生物再按真实半径计算间距，避免大体型使随机距离下限超过上限。
    const float separation = std::max(
        0.f, mob->Radius() + created->Radius() + game_config::entity_collision_epsilon);
    const float preferred_range =
        std::min(game_config::simulation_active_view_radius_cap, game_config::WorldUnits(400.f));
    const float outer_range = std::max(separation, preferred_range);
    florrbt::Vector2f spawn_pos = mob->Pos();
    bool found_spawn = false;
    constexpr int spawn_attempts = 8;
    for (int attempt = 0; attempt < spawn_attempts; ++attempt)
    {
        const float angle = GetLimitedRng(0.f, 2.f * game_config::pi);
        const float dist = outer_range > separation + game_config::entity_collision_epsilon
                               ? GetLimitedRng(separation, outer_range)
                               : separation;
        const florrbt::Vector2f candidate =
            mob->Pos() + florrbt::Vector2f(std::cos(angle), std::sin(angle)) * dist;
        if (world->CircleBlockedByWall(candidate, created->WallCollisionRadius())) continue;
        spawn_pos = candidate;
        found_spawn = true;
        break;
    }
    if (!found_spawn) return;
    created->Pos() = spawn_pos;
    created->PrevPos() = spawn_pos;
    // 插入实体时会组装体节，必须提前设置奖励策略，避免召唤体的身体段掉落奖励。
    created->AddTag(EEntityTag::NoDefeatRewards);
    created->AddTag(EEntityTag::FireflySkillSummon);

    CMobBase* raw_mob = dynamic_cast<CMobBase*>(world->InsertEntity(std::move(created)));
    if (!raw_mob) return;
    raw_mob->SetTeam(mob->Team());
    raw_mob->AddTag(EEntityTag::NoDefeatRewards);
    raw_mob->AddTag(EEntityTag::FireflySkillSummon);
    mob->BeginPresentation(EEntityAnimation::Summon, .5f, mob->FacingAngle());

    if (auto* controller = dynamic_cast<CFireflyController*>(raw_mob->GetController()))
    {
        // 回退生成的萤火虫可战斗，但不能递归召唤下一代。
        controller->SetSummoningDisabled(true);
        controller->SetTarget(target);
    }

    CGameContext* context = world->GameContext();
    if (context && context->Events().ShouldReportRarity(raw_mob->GetRarity(), game_config::min_mob_spawn_report_rarity))
        context->Events().ReportMob("has been summoned", raw_mob->GetRarity(), GetMobTypeName(raw_mob->GetMobType()));
}

int CFireflyController::CountNearbySummons(const CMobBase* mob, ERarity rarity) const
{
    CGameWorld* world = mob->GameWorld();
    if (!world) return 0;
    int count = 0;
    const float range = game_config::simulation_active_view_radius_cap;
    world->GetSpatialGrid().ForEachInRange(mob->Pos(), range, [&](const CEntity* entity) {
        if (!mob->SharesPlane(*entity)) return;
        const auto* candidate = dynamic_cast<const CMobBase*>(entity);
        if (candidate && candidate->GetRarity() == rarity && candidate->Team() == mob->Team() &&
            candidate->HasTag(EEntityTag::FireflySkillSummon) && !candidate->IsDead() &&
            !candidate->IsMarkedForDes())
            ++count;
    });
    return count;
}
