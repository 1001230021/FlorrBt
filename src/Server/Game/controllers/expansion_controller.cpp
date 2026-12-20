#include "expansion_controller.h"
#include "ranged_motion.h"
#include "../entities/expansion_mobs.h"
#include "../gameworld.h"
#include "../states/states.h"
#include "../../HotReload/snapshot_archive.h"
#include "../../../Shared/mob_skill_rules.h"
#include <cmath>

namespace
{
bool Passive(EMobType type, const CMobBase* mob)
{
    if (!mob) return false;
    return type == EMobType::Moth || type == EMobType::Square ||
        ((type == EMobType::Centipede || type == EMobType::DesertCentipede) &&
         !mob->CanUseSkillTier(ERarity::Epic));
}
bool Neutral(EMobType type)
{
    return type == EMobType::DarkLadybug || type == EMobType::YellowLadybug || type == EMobType::Shell ||
        type == EMobType::Leafbug || type == EMobType::GoldenLeafbug || type == EMobType::Roach ||
        type == EMobType::Centipede || type == EMobType::DesertCentipede || type == EMobType::Bush;
}
bool Ranged(EMobType type)
{
    return type == EMobType::Wasp || type == EMobType::HelWasp || type == EMobType::MechaWasp ||
        type == EMobType::Mantis || type == EMobType::Scorpion || type == EMobType::MechaCrab;
}
}
bool CExpansionController::IsTargetUnavailable(CMobBase* mob, const CEntity* target, float range, float dt,
    float& los_timer, SEntityHandle ignored, SEntityHandle ignored_owner)
{
    if (mob && mob->GetMobType() == EMobType::Digger)
    {
        const auto* candidate = dynamic_cast<const CMobBase*>(target);
        if (candidate && (candidate->GetMobType() == EMobType::FireAntBurrow || candidate->GetMobType() == EMobType::TermiteMound ||
            ShouldBlockDiggingDamage(const_cast<CMobBase*>(candidate), mob, EDamageType::Normal))) return true;
    }
    return CNeutralMeleeController::IsTargetUnavailable(mob, target, range, dt, los_timer, ignored, ignored_owner);
}
CEntity* CExpansionController::FindTargetCandidate(CMobBase* mob, float range, SEntityHandle ignored, SEntityHandle ignored_owner)
{
    if (!mob || mob->GetMobType() != EMobType::Digger)
        return CNeutralMeleeController::FindTargetCandidate(mob, range, ignored, ignored_owner);
    CEntity* best = nullptr; float distance = range * range;
    mob->GameWorld()->GetSpatialGrid().ForEachInRange(mob->Pos(), range, [&](CEntity* e) {
        if (!mob->SharesPlane(*e)) return;
        if (!dynamic_cast<CMobBase*>(e) || e == mob) return;
        float los_timer = 0.f;
        if (IsTargetUnavailable(mob, e, range, 0.f, los_timer, ignored, ignored_owner)) return;
        const float square = DistanceSq(mob->Pos(), e->Pos());
        if (square < distance) { distance = square; best = e; }
    });
    return best;
}
void CExpansionController::OnTick(CMobBase* base, float dt)
{
    auto* mob = dynamic_cast<CExpansionMob*>(base);
    if (!mob || !mob->GameWorld()) return;
    const auto type = mob->GetMobType();
    m_flee_timer = std::max(0.f, m_flee_timer - dt);
    m_orbit_angle += dt;
    CEntity* target = ResolveTarget(mob);
    if (mob->IsMovementControlledBySkill()) { mob->SetCombatTarget(target); return; }
    if (type == EMobType::Starfish && (!target || mob->IsRecoveringHealth() ||
        mob->Health() < mob->GetFinalStats()->max_health * .5f))
    {
        // 无目标和回血期间连续漂移，不能因随机待机或逃跑目标失效而停住。
        const florrbt::Vector2f drift{std::cos(m_orbit_angle * .25f), std::sin(m_orbit_angle * .25f)};
        mob->MoveTowards(mob->Pos() + drift * std::max(mob->Radius() * 4.f, mob->GetFinalStats()->horizon), dt);
        mob->SetCombatTarget(nullptr);
        return;
    }
    if (type == EMobType::Silverfish && !mob->Bag())
    {
        if (m_was_pushing) { m_was_pushing = false; m_bag_lost = true; m_flee_timer = 4.f; }
        CEntity* bag = nullptr;
        float best = std::pow(mob->GetFinalStats()->horizon, 2.f);
        mob->GameWorld()->GetSpatialGrid().ForEachInRange(mob->Pos(), std::sqrt(best), [&](CEntity* e) {
            auto* candidate = dynamic_cast<CMobBase*>(e);
            if (!mob->SharesPlane(*e)) return;
            if (!candidate || candidate->IsDead() || candidate->IsMarkedForDes() || candidate->GetMobType() != EMobType::Garbage || candidate->GetRarity() != mob->GetRarity()) return;
            if (auto* garbage = dynamic_cast<CExpansionMob*>(candidate); garbage && garbage->Home() && garbage->Home() != mob) return;
            const float distance = DistanceSq(mob->Pos(), candidate->Pos());
            if (distance < best) { best = distance; bag = candidate; }
        });
        if (bag)
        {
            mob->MoveTowards(bag->Pos(), dt, bag->Radius());
            if (DistanceSq(mob->Pos(), bag->Pos()) <= std::pow(mob->Radius() + bag->Radius() + 2.f, 2.f))
            {
                mob->SetBag(bag->GetHandle()); m_was_pushing = true;
                if (auto* garbage = dynamic_cast<CExpansionMob*>(bag)) garbage->SetHome(mob->GetHandle());
            }
            return;
        }
        if (!target) { target = FindTargetCandidate(mob, mob->GetFinalStats()->horizon); SetTarget(target); }
        if (target && !m_bag_lost) m_flee_timer = std::max(m_flee_timer, .1f);
    }
    if (Passive(type, mob))
    {
        if (type == EMobType::Moth && TryAcquireBulbTarget(mob, mob->GetFinalStats()->horizon))
        { MoveTowardsWanderTarget(mob, dt); mob->SetCombatTarget(nullptr); return; }
        if (m_flee_timer > 0.f && target)
        { mob->MoveTowards(mob->Pos() * 2.f - target->Pos(), dt); mob->SetCombatTarget(nullptr); return; }
        ClearTarget();
        if (!m_has_random_target_pos || ReachedOrStalledRandomTarget(mob, dt)) PickRandomTargetPos(mob, *mob->GetFinalStats());
        MoveTowardsWanderTarget(mob, dt); mob->SetCombatTarget(nullptr); return;
    }
    if ((mob->IsRecoveringHealth() || m_flee_timer > 0.f) && target)
    { mob->MoveTowards(mob->Pos() * 2.f - target->Pos(), dt); mob->SetCombatTarget(target); return; }
    if (type == EMobType::Fly)
        if (CEntity* home = mob->Home())
        {
            const float leash = std::max(home->Radius() * 6.f, game_config::WorldUnits(600.f));
            if (DistanceSq(home->Pos(), mob->Pos()) > leash * leash ||
                (target && DistanceSq(home->Pos(), target->Pos()) > leash * leash))
            { ClearTarget(); mob->SetCombatTarget(nullptr); mob->MoveTowards(home->Pos(), dt, home->Radius()); return; }
        }
    const bool exhausted_scorpion = type == EMobType::Scorpion &&
        !mob->CanUseSkillTier(ERarity::Legendary) && !mob->CanCastSkill(0);
    if (Ranged(type) && !exhausted_scorpion)
    {
        if (target && IsTargetUnavailable(mob, target, mob->GetFinalStats()->horizon, dt, m_target_los_check_timer))
        { ClearTarget(); target = nullptr; }
        if (!target && ShouldRunTargetScan(mob)) { target = FindTargetCandidate(mob, mob->GetFinalStats()->horizon); SetTarget(target); }
        if (target)
        {
            MoveRangedKeepingDistance(*mob,*target,dt,type==EMobType::MechaCrab?1.8f:1.5f);
            if(!mob->IsFacingLocked()) mob->FacingAngle()=std::atan2(target->Pos().y-mob->Pos().y,target->Pos().x-mob->Pos().x);
        }
        else CMeleeController::OnTick(mob, dt);
    }
    else if (Neutral(type)) CNeutralMeleeController::OnTick(mob, dt);
    else CMeleeController::OnTick(mob, dt);
    mob->SetCombatTarget(ResolveTarget(mob));
}
void CExpansionController::OnDamaged(CMobBase* mob, CEntity* attacker)
{
    CNeutralMeleeController::OnDamaged(mob, attacker);
    if (mob && Passive(mob->GetMobType(), mob)) m_flee_timer = 4.f;
    if (auto* expansion = dynamic_cast<CExpansionMob*>(mob)) expansion->SetCombatTarget(ResolveTarget(mob));
}
void CExpansionController::OnActions(CMobBase* mob, float)
{
    auto* caster = dynamic_cast<CExpansionMob*>(mob);
    if (!caster) return;
    CEntity* target = ResolveTarget(mob);
    if (!target || target->IsDead() || target->IsMarkedForDes()) return;
    caster->SetCombatTarget(target);
    if (caster->GetSkillCount() > 1 && m_attack_count >= 5)
    {
        const int skill = 1 + m_skill_phase % (caster->GetSkillCount() - 1);
        if (caster->TryCastSkill(skill, target)) { m_attack_count = 0; ++m_skill_phase; return; }
        // 无可抓取友军时推进轮次，避免抓取技能阻塞后续技能循环。
        if (skill == 3 && !caster->IsSkillBusy() && caster->CanCastSkill(3)) ++m_skill_phase;
    }
    if (caster->TryAttack(target)) ++m_attack_count;
}
void CExpansionController::CaptureSnapshot(CSnapshotWriter& w) const
{
    CNeutralMeleeController::CaptureSnapshot(w);
    w.Field("flee_timer", m_flee_timer); w.Field("orbit_angle", m_orbit_angle); w.Field("attack_count", m_attack_count);
    w.Field("skill_phase", m_skill_phase); w.Field("was_pushing", m_was_pushing); w.Field("bag_lost", m_bag_lost);
}
bool CExpansionController::RestoreSnapshot(const CSnapshotReader& r, std::uint32_t version, std::string& error)
{
    if (!CNeutralMeleeController::RestoreSnapshot(r, version, error)) return false;
    const float flee = r.Float("flee_timer", 0.f), orbit = r.Float("orbit_angle", 0.f);
    m_flee_timer = std::isfinite(flee) ? std::max(0.f, flee) : 0.f;
    m_orbit_angle = std::isfinite(orbit) ? orbit : 0.f; m_attack_count = std::clamp(r.Int("attack_count", 0), 0, 1000);
    m_skill_phase = std::clamp(r.Int("skill_phase", 0), 0, 1000);
    m_was_pushing = r.Bool("was_pushing", false); m_bag_lost = r.Bool("bag_lost", false);
    return true;
}
