#include "ghost_controller.h"
#include "../entities/ghost_flower.h"
#include "../gameworld.h"
#include "../../HotReload/snapshot_archive.h"
#include "../../../Shared/mob_skill_rules.h"

void CGhostController::OnTick(CMobBase* base, float dt)
{
    auto* ghost = dynamic_cast<CGhostFlower*>(base);
    if (!ghost || !ghost->GameWorld()) return;
    const float range = ghost->GetFinalStats()->horizon;
    const auto unavailable = [&](CEntity* target, float& timer) {
        return !target || !CanPerceiveGhost(target, ghost->GetRarity()) || IsTargetUnavailable(ghost, target, range, dt, timer);
    };
    CEntity* target = ResolveTarget(ghost);
    if (!m_retaliating || !SupportsMobSkillAtLeast(ghost->GetRarity(), ERarity::Epic) || unavailable(target, m_target_los_check_timer))
    { ClearTarget(); target = nullptr; m_retaliating = false; }
    if (target)
        ghost->MoveTowards(target->Pos(), dt, target->Radius());
    else
    {
        CEntity* threat = ghost->GameWorld()->ResolveEntity(m_threat);
        if (unavailable(threat, m_threat_los_timer)) { m_threat = {}; threat = nullptr; }
        if (!threat && ShouldRunTargetScan(ghost))
        {
            threat = FindTargetCandidate(ghost, range);
            if (threat && CanPerceiveGhost(threat, ghost->GetRarity())) m_threat = threat->GetHandle();
            else threat = nullptr;
        }
        if (threat) ghost->MoveTowards(ghost->Pos() * 2.f - threat->Pos(), dt);
        else
        {
            if (!m_has_random_target_pos || ReachedOrStalledRandomTarget(ghost, dt)) PickRandomTargetPos(ghost, *ghost->GetFinalStats());
            MoveTowardsWanderTarget(ghost, dt);
        }
    }
    ghost->SetAttacking(target != nullptr);
    ghost->SetDefending(target == nullptr);
}

void CGhostController::OnDamaged(CMobBase* mob, CEntity* attacker)
{
    if (!mob || !attacker || attacker->IsDead() || attacker->IsMarkedForDes() ||
        CheckTeam(mob->Team(), attacker->Team()) || !CanPerceiveGhost(attacker, mob->GetRarity())) return;
    CNeutralMeleeController::OnDamaged(mob, attacker);
    if (CEntity* target = ResolveTarget(mob)) m_threat = target->GetHandle();
    m_retaliating = SupportsMobSkillAtLeast(mob->GetRarity(), ERarity::Epic) && ResolveTarget(mob);
    if (!m_retaliating) ClearTarget();
    if (auto* ghost = dynamic_cast<CGhostFlower*>(mob))
    { ghost->SetAttacking(m_retaliating); ghost->SetDefending(!m_retaliating); }
}

void CGhostController::OnWorldChanged(CMobBase* mob)
{
    CNeutralMeleeController::OnWorldChanged(mob);
    m_retaliating = false; m_threat = {}; m_threat_los_timer = 0.f;
    if (auto* ghost = dynamic_cast<CGhostFlower*>(mob)) { ghost->SetAttacking(false); ghost->SetDefending(true); }
}

void CGhostController::CaptureSnapshot(CSnapshotWriter& writer) const
{
    CNeutralMeleeController::CaptureSnapshot(writer);
    writer.Field("ghost_retaliating", m_retaliating);
    writer.Field("ghost_threat_id", m_threat.id); writer.UInt64("ghost_threat_generation", m_threat.generation);
    writer.Field("ghost_threat_world", m_threat.world_id); writer.UInt64("ghost_threat_world_generation", m_threat.world_instance_generation);
}

bool CGhostController::RestoreSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error)
{
    if (!CNeutralMeleeController::RestoreSnapshot(reader, version, error)) return false;
    m_retaliating = reader.Bool("ghost_retaliating");
    m_threat = {reader.Int("ghost_threat_id", -1), reader.UInt64("ghost_threat_generation"),
        reader.UInt32("ghost_threat_world"), reader.UInt64("ghost_threat_world_generation")};
    // 旧扩展控制器把避让对象和反击目标放在同一个字段中。
    if (!m_retaliating) { if (!m_threat.IsValid()) m_threat = m_target_ref; ClearTarget(); }
    m_threat_los_timer = 0.f;
    return true;
}
