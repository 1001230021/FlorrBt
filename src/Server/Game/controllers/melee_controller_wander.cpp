#include "melee_controller_internal.h"

using namespace melee_controller_detail;

namespace melee_controller_detail
{
overmind_ban_profile OvermindBanProfile(ERarity rarity)
{
    switch (rarity)
    {
    case ERarity::Super:
        return { std::max(0.f, game_config::mob_termite_overmind_ban_interval_super),
                 std::max(0.f, game_config::mob_termite_overmind_ban_duration_super) };
    case ERarity::Eternal:
    case ERarity::Unique:
        return { std::max(0.f, game_config::mob_termite_overmind_ban_interval_eternal),
                 std::max(0.f, game_config::mob_termite_overmind_ban_duration_eternal) };
    case ERarity::Primordial:
        return { std::max(0.f, game_config::mob_termite_overmind_ban_interval_primordial),
                 std::max(0.f, game_config::mob_termite_overmind_ban_duration_primordial) };
    default:
        return {};
    }
}

} // namespace melee_controller_detail

void CTermiteOvermindController::OnActions(CMobBase* mob, float dt)
{
    if (!mob || !mob->GameWorld() || mob->IsDead() || mob->IsMarkedForDes()) return;

    const overmind_ban_profile profile = OvermindBanProfile(mob->GetRarity());
    if (profile.interval <= game_config::entity_collision_epsilon ||
        profile.duration <= game_config::entity_collision_epsilon)
        return;

    if (!m_ban_skill_initialized)
    {
        m_ban_skill_timer = profile.interval;
        m_ban_skill_initialized = true;
        return;
    }

    m_ban_skill_timer -= std::max(0.f, dt);
    if (m_ban_skill_timer > 0.f) return;

    const float remainder = std::fmod(std::max(0.f, -m_ban_skill_timer), profile.interval);
    m_ban_skill_timer = profile.interval - remainder;
    if (m_ban_skill_timer <= game_config::entity_collision_epsilon) m_ban_skill_timer = profile.interval;
    mob->BeginPresentation(EEntityAnimation::Attack, .5f, mob->FacingAngle());
    ApplyBanSkill(mob, profile.duration);
}

void CTermiteOvermindController::ApplyBanSkill(CMobBase* mob, float duration) const
{
    if (!mob || !mob->GameWorld() || duration <= game_config::entity_collision_epsilon) return;

    const float range = std::max(0.f, mob->Radius()) + std::max(0.f, game_config::psionic_connection_range);
    if (range <= game_config::entity_collision_epsilon) return;
    const float range_sq = range * range;

    std::vector<CFlower*> targets;
    mob->GameWorld()->GetSpatialGrid().ForEachInRange(mob->Pos(), range, [&](CEntity* entity) {
        if (!mob->SharesPlane(*entity)) return;
        if (!entity || entity == mob || entity->IsMarkedForDes() || entity->IsDead()) return;
        auto* flower = dynamic_cast<CFlower*>(entity);
        if (!flower || CheckTeam(flower->Team(), mob->Team())) return;
        if (DistanceSq(flower->Pos(), mob->Pos()) > range_sq) return;
        targets.push_back(flower);
    });

    for (CFlower* flower : targets)
    {
        if (!flower || flower->IsMarkedForDes() || flower->IsDead()) continue;

        std::vector<int> eligible_slots;
        const auto& slots = flower->GetSlots();
        eligible_slots.reserve(slots.size());
        for (size_t index = 0; index < slots.size(); ++index)
        {
            const CPetalSlot& slot = slots[index];
            if (!slot.m_available || slot.IsBanned()) continue;

            bool has_ban_state = false;
            for (const auto& state : flower->GetStates())
            {
                const auto* ban_state = state ? dynamic_cast<const CBanSlotState*>(state.get()) : nullptr;
                if (ban_state && ban_state->GetSlotIndex() == static_cast<int>(index))
                {
                    has_ban_state = true;
                    break;
                }
            }
            if (!has_ban_state) eligible_slots.push_back(static_cast<int>(index));
        }
        if (eligible_slots.empty()) continue;

        std::uniform_int_distribution<size_t> slot_dist(0, eligible_slots.size() - 1);
        const int slot_index = eligible_slots[slot_dist(GetRng())];
        flower->AddState(std::make_unique<CBanSlotState>(flower, duration, slot_index, mob->GetRarity()));
    }
}

void CTermiteOvermindController::CaptureSnapshot(CSnapshotWriter& writer) const
{
    CMeleeController::CaptureSnapshot(writer);
    writer.Field("ban_skill_timer", m_ban_skill_timer);
    writer.Field("ban_skill_initialized", m_ban_skill_initialized);
}

bool CTermiteOvermindController::RestoreSnapshot(const CSnapshotReader& reader, std::uint32_t version,
                                                 std::string& error)
{
    if (!CMeleeController::RestoreSnapshot(reader, version, error)) return false;
    m_ban_skill_timer = FiniteNonNegative(reader.Float("ban_skill_timer"));
    m_ban_skill_initialized = reader.Bool("ban_skill_initialized");
    return true;
}

void CRandomWanderController::OnTick(CMobBase* mob, float dt)
{
    if (!mob || !mob->GameWorld()) return;

    const SMobStats* stats = mob->GetFinalStats();
    if (!stats) return;

    m_change_target_count += dt;
    CEntity* target = ResolveTarget(mob);

    if (target && IsCurrentMeleeTargetUnavailable(mob, target, stats->horizon, dt, m_target_los_check_timer))
    {
        LoseTarget(mob);
        target = nullptr;
        m_target_los_check_timer = 0.f;
        m_has_random_target_pos = false;
        m_random_idle = false;
        m_random_idle_timer = 0.f;
    }
    if (TryAcquireHoneyTarget(mob, stats->horizon))
    {
        target = ResolveTarget(mob);
    }

    if (target)
    {
        m_target_pos = target->Pos();
        m_target_radius = target->Radius();
        mob->MoveTowards(m_target_pos, dt, m_target_radius);
        return;
    }

    bool reached_random_target = ReachedOrStalledRandomTarget(mob, dt);
    const bool switch_random_target =
        !reached_random_target &&
        (m_change_target_count >= game_config::melee_target_time || ShouldSwitchRandomWanderTarget(dt));

    if (!m_has_random_target_pos || reached_random_target || switch_random_target)
    {
        m_change_target_count = 0.f;
        PickRandomTargetPos(mob, *stats);
    }
    MoveTowardsWanderTarget(mob, dt);
}

void CQueenAntController::OnActions(CMobBase* mob, float dt)
{
    CEntity* target = ResolveTarget(mob);
    if (!mob || !target || target->IsMarkedForDes() || target->IsDead()) return;

    const SMobStats* stats = mob->GetFinalStats();
    if (!stats) return;

    float attack_range =
        std::max(mob->Radius() * game_config::mob_hornet_attack_range_radius_multiplier, stats->horizon);
    if (DistanceSq(mob->Pos(), target->Pos()) > attack_range * attack_range) return;

    if (auto* attackable = dynamic_cast<IAttackableMob*>(mob))
    {
        if (attackable->TryAttack(target)) mob->m_vel = { 0.f, 0.f };
    }
}

void CSpiderController::OnActions(CMobBase* mob, float dt)
{
    if (!mob || !mob->GameWorld()) return;
    if (!mob->CanUseSkillTier(ERarity::Legendary)) return;
    CEntity* target = ResolveTarget(mob);
    if (!target || target->IsMarkedForDes() || target->IsDead()) return;

    m_web_timer += dt;
    float interval = std::max(game_config::server_fixed_dt, game_config::mob_spider_web_interval);
    if (m_web_timer < interval) return;
    m_web_timer = std::fmod(m_web_timer, interval);

    auto web = std::make_unique<CSpiderWebZone>(mob->GameWorld(), mob->Pos(), mob->Radius(), mob,
                                                game_config::mob_spider_web_lifetime,
                                                game_config::mob_spider_web_speed_multiplier);
    mob->GameWorld()->InsertEntity(std::move(web));
}
