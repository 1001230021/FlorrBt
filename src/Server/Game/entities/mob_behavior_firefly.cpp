#include "mob_behavior_internal.h"
#include "../gameworld.h"

namespace mob_behavior_detail
{
void CBandageBeetleMob::CaptureRuntimeSnapshot(CSnapshotWriter& writer) const
{ writer.Field("death_lock_started", m_death_lock_started); }

bool CBandageBeetleMob::RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error)
{
    if (!CBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
    m_death_lock_started = reader.Bool("death_lock_started", false);
    return true;
}

void CBandageBeetleMob::OnTickBegin(float dt)
{
    // 兼容旧快照以及王冠直接生成的锁血体，状态到期后也保留已触发记录。
    if (HasState<CUndeadState>()) m_death_lock_started = true;
    CBasicMob::OnTickBegin(dt);
}

void CBandageBeetleMob::OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type)
{
    if (HasState<CUndeadState>()) m_death_lock_started = true;
    if (ShouldBlockDiggingDamage(this, attacker, dmg_type)) return;
    if (dmg_type == EDamageType::Normal) dmg = std::max(0.f, dmg - CombatArmor(m_base_stats.armor));
    if (dmg <= 0.f) return;
    if (TrySharePsionicDamage(this, dmg, attacker, dmg_type)) return;

    ApplyDamageDirect(dmg, attacker, dmg_type);
    if (IsMarkedForDes() && !m_death_lock_started && !HasState<CUndeadState>())
    {
        m_death_lock_started = true;
        CancelDestroy();
        Health() = std::max(game_config::mob_bandage_min_revive_health, Health());
        AddState(std::make_unique<CUndeadState>(this, GetBandageUndeadDuration(GetRarity()), GetRarity(), -1), EStateApplyTiming::DamageProtection);
        BeginPresentation(EEntityAnimation::DeathLock, GetBandageUndeadDuration(GetRarity()), FacingAngle());
    }
}

bool CBeeMob::RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error)
{
    if (!CBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
    m_wave_timer = reader.Float("wave_timer", m_wave_timer);
    return true;
}

void CBeeMob::MoveTowards(const florrbt::Vector2f& target_pos, float dt, float target_radius)
{
    MoveTowards(target_pos, dt, target_radius, 0.f);
}

void CBeeMob::MoveTowards(const florrbt::Vector2f& target_pos, float dt, float target_radius,
                     float full_speed_distance)
{
    MoveTowardsWithWave(target_pos, dt, target_radius, full_speed_distance, m_wave_timer);
}

void CFireflyMob::CaptureRuntimeSnapshot(CSnapshotWriter& writer) const
{
    CBasicMob::CaptureRuntimeSnapshot(writer);
    writer.Field("wave_timer", m_wave_timer);
    writer.Field("lightning_cooldown", m_lightning_cooldown);
    writer.Field("active_lightning_cooldown", m_active_lightning_cooldown);
}

bool CFireflyMob::RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error)
{
    if (!CBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
    m_wave_timer = reader.Float("wave_timer", m_wave_timer);
    m_lightning_cooldown = FiniteNonNegative(reader.Float("lightning_cooldown", m_lightning_cooldown));
    m_active_lightning_cooldown =
        FiniteNonNegative(reader.Float("active_lightning_cooldown", m_active_lightning_cooldown));
    return true;
}

void CFireflyMob::OnTickActions(float dt)
{
    CBasicMob::OnTickActions(dt);
    if (m_lightning_cooldown > 0.f) m_lightning_cooldown = std::max(0.f, m_lightning_cooldown - dt);
    if (m_active_lightning_cooldown > 0.f) m_active_lightning_cooldown = std::max(0.f, m_active_lightning_cooldown - dt);
    if (!IsPlayerControlled() && IsSuperPlus() && m_active_lightning_cooldown <= 0.f) TryAttack(nullptr);
}

bool CFireflyMob::TryAttack(CEntity*)
{
    if (!GameWorld() || IsDead() || IsMarkedForDes() || HasState<CNullificationState>() ||
        !IsSuperPlus() || m_active_lightning_cooldown > 0.f) return false;
    return TryFireActiveLightning();
}

void CFireflyMob::MoveTowards(const florrbt::Vector2f& target_pos, float dt, float target_radius)
{
    MoveTowards(target_pos, dt, target_radius, 0.f);
}

void CFireflyMob::MoveTowards(const florrbt::Vector2f& target_pos, float dt, float target_radius,
                     float full_speed_distance)
{
    MoveTowardsWithWave(target_pos, dt, target_radius, full_speed_distance, m_wave_timer);
}

void CFireflyMob::OnTakeDamage(float dmg, CEntity* attacker, EDamageType dmg_type)
{
    const bool was_alive = !IsDead();
    CBasicMob::OnTakeDamage(dmg, attacker, dmg_type);
    if (!was_alive || IsDead() || IsMarkedForDes()) return;
    if (dmg <= 0.f || m_lightning_cooldown > 0.f) return;
    if (!GameWorld()) return;

    // 低于 Super 仅反击怪物；Super 反击任意攻击者，更高档位还会主动攻击。
    if (!CanUseSkillTier(ERarity::Super) && !IsMobAttacker(attacker)) return;

    FireChainLightning();
}

void CFireflyMob::FireChainLightning()
{
    m_lightning_cooldown = game_config::mob_firefly_lightning_cooldown_seconds;
    BeginPresentation(EEntityAnimation::Attack, .25f, FacingAngle());
    const float lightning = FireflyLightningDamage(GetRarity());
    const int bounces = FireflyLightningBounces(GetRarity());
    if (ShouldUseMagicLightning())
        GameWorld()->MagicChainLightning(*this, lightning, bounces, bounces, this);
    else
        GameWorld()->ChainLightning(*this, lightning, bounces, this);
}

bool CFireflyMob::ShouldUseMagicLightning() const
{
    // 魔法萤火虫的反击和主动攻击均使用蓝色魔法连锁。
    return GetMobType() == EMobType::MagicFirefly;
}

bool CFireflyMob::TryFireActiveLightning()
{
    m_active_lightning_cooldown = game_config::mob_firefly_active_lightning_interval_seconds;
    CGameWorld* world = GameWorld();
    if (!world || IsDead() || IsMarkedForDes()) return false;

    const float range = game_config::WorldUnits(256.f);
    const float query_radius = Radius() + range + game_config::WorldUnits(256.f);
    CMobBase* best = nullptr;
    float best_dist_sq = std::numeric_limits<float>::max();
    world->GetSpatialGrid().ForEachInRange(Pos(), query_radius, [&](const CEntity* entity) {
        const auto* mob = dynamic_cast<const CMobBase*>(entity);
        if (!mob || !SharesPlane(*mob) || mob == this || mob->IsMarkedForDes() || mob->IsDead()) return;
        if (mob->GetMobType() == EMobType::Ghost && !CanPerceiveGhost(this, mob->GetRarity())) return;
        if (mob->Team() == Team()) return;
        if (mob->HasState<CNullificationState>()) return;

        const float dist_sq = DistanceSq(Pos(), mob->Pos());
        const float edge = std::sqrt(dist_sq) - mob->Radius() - Radius();
        if (edge > range) return;
        if (dist_sq < best_dist_sq)
        {
            best_dist_sq = dist_sq;
            best = const_cast<CMobBase*>(mob);
        }
    });
    if (!best) return false;
    FireChainLightning();
    return true;
}

void CJellyfishMob::OnTickActions(float dt)
{
    CAttackableBasicMob::OnTickActions(dt);
    m_lightning_cooldown = std::max(0.f, m_lightning_cooldown - dt);
}

bool CJellyfishMob::TryAttack(CEntity*)
{
    if (!GameWorld() || IsDead() || IsMarkedForDes() || HasState<CNullificationState>() || m_lightning_cooldown > 0.f) return false;
    m_lightning_cooldown = std::max(game_config::server_fixed_dt, game_config::mob_jellyfish_lightning_interval);
    BeginPresentation(EEntityAnimation::Attack, .25f, FacingAngle());
    const int bounces = std::max(0, game_config::mob_jellyfish_lightning_bounces) +
        std::max(0, static_cast<int>(GetRaritySortRank(GetRarity())) - 1);
    GameWorld()->ChainLightning(*this, LightningBoostDamage(), bounces, this,
        [this](const CMobBase& candidate) { return IsPlayerControlled() || dynamic_cast<const CPlayerFlower*>(&candidate); });
    return true;
}

void CJellyfishMob::CaptureRuntimeSnapshot(CSnapshotWriter& writer) const
{
    CAttackableBasicMob::CaptureRuntimeSnapshot(writer);
    writer.Field("lightning_cooldown", m_lightning_cooldown);
}

bool CJellyfishMob::RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error)
{
    if (!CAttackableBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
    m_lightning_cooldown = FiniteNonNegative(reader.Float("lightning_cooldown"));
    return true;
}

float CJellyfishMob::LightningBoostDamageAtRarity(ERarity rarity) const
{
    const int level = std::max(1, static_cast<int>(GetRaritySortRank(rarity)));
    return std::max(0.f, game_config::mob_jellyfish_lightning_damage) *
           std::pow(std::max(0.f, game_config::mob_jellyfish_lightning_damage_scale),
                    static_cast<float>(level - 1));
}

float ScaleFireflyLarvaDamage(float base, ERarity rarity, float rarity_scale)
{
    return std::max(0.f, base) *
           std::pow(std::max(0.f, rarity_scale), std::max(0.f, GetRaritySortRank(rarity) - 1.f));
}

void CFireflyLarvaHeadMob::CollectTickDependencies(std::vector<SEntityHandle>& output) const
{
    CMultiSegmentHeadMob<SMobStats>::CollectTickDependencies(output);
    if (m_grabbed_target_ref.IsValid()) output.push_back(m_grabbed_target_ref);
}

void CFireflyLarvaHeadMob::OnTickActions(float dt)
{
    auto* target = RefreshGrabTarget();
    if (!target) return;
    m_poison_refresh_timer -= std::max(0.f, dt);
    if (m_poison_refresh_timer <= 0.f)
    {
        const float refresh = std::max(game_config::server_fixed_dt,
                                       game_config::mob_firefly_larva_grab_poison_refresh_seconds);
        m_poison_refresh_timer = refresh;
        const float configured=ScaleFireflyLarvaDamage(game_config::mob_firefly_larva_poison_damage_per_second,GetRarity(),
            game_config::mob_firefly_larva_poison_damage_rarity_scale);
        // 跟随实际碰撞属性，而非只改 Common 基数，品质及运行时增伤后仍严格超过 25 倍。
        const double minimum=static_cast<double>(std::max(0.f,GetFinalStats()->damage))*26.0;
        const float poison_dps=std::max(configured,static_cast<float>(std::min(minimum,static_cast<double>(std::numeric_limits<float>::max()))));
        auto poison = std::make_unique<CPoisonState>(
            target, refresh * 1.5f,poison_dps,
            GetRarity(), this);
        if (poison->IsValid()) target->AddState(std::move(poison));
    }
}

void CFireflyLarvaHeadMob::OnTickConstraints(float dt)
{
    CMultiSegmentHeadMob<SMobStats>::OnTickConstraints(dt);
    if (auto* target = RefreshGrabTarget()) HoldGrabbedTarget(*target, dt);
}

bool CFireflyLarvaHeadMob::CanCastSkill(int skill_index) const
{
    if (skill_index != grab_skill || !GameWorld() || IsDead() || IsMarkedForDes()) return false;
    if (HasState<CNullificationState>()) return false;
    CEntity* target = ResolveGrabbedTarget();
    return !target || !IsGrabWithinBreakDistance(*target);
}

bool CFireflyLarvaHeadMob::TryCastSkill(int skill_index, CEntity* target)
{
    if (!CanCastSkill(skill_index)) return false;

    // 施法前清除失效或过远的旧抓取目标，不能等待维护阶段才解锁技能。
    if (m_grabbed_target_ref.IsValid()) ReleaseGrab();

    CEntity* selected = FindGrabTarget(target);
    if (!selected) return false;

    m_grabbed_target_ref = selected->GetHandle();
    m_poison_refresh_timer = 0.f;
    m_attacking = true;
    return true;
}

bool CFireflyLarvaHeadMob::IsSkillBusy() const
{
    CEntity* target = ResolveGrabbedTarget();
    return target && IsGrabWithinBreakDistance(*target);
}

float CFireflyLarvaHeadMob::LightningBoostDamageAtRarity(ERarity rarity) const
{
    return ScaleFireflyLarvaDamage(game_config::mob_firefly_larva_lightning_damage, rarity,
                                   game_config::mob_damage_scale_base);
}

void CFireflyLarvaHeadMob::CaptureRuntimeSnapshot(CSnapshotWriter& writer) const
{
    CMultiSegmentHeadMob<SMobStats>::CaptureRuntimeSnapshot(writer);
    CaptureRuntimeHandle(writer, "grabbed_target", m_grabbed_target_ref);
    writer.Field("poison_refresh_timer", m_poison_refresh_timer);
}

bool CFireflyLarvaHeadMob::RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error)
{
    if (!CMultiSegmentHeadMob<SMobStats>::RestoreRuntimeSnapshot(reader, version, error)) return false;
    m_grabbed_target_ref = RestoreRuntimeHandle(reader, "grabbed_target", GameWorld());
    m_poison_refresh_timer = FiniteNonNegative(reader.Float("poison_refresh_timer", 0.f));
    m_attacking = m_grabbed_target_ref.IsValid();
    return true;
}

bool CFireflyLarvaHeadMob::IsValidGrabTarget(const CEntity* target) const
{
    const auto* mob = dynamic_cast<const CMobBase*>(target);
    if (!mob || mob == this || !SharesPlane(*mob)) return false;
    if (mob->IsDead() || mob->IsMarkedForDes() || !mob->CanCollide()) return false;
    if (CheckTeam(Team(), mob->Team()) || ShareMultiSegmentAssembly(this, mob)) return false;
    if (HasState<CNullificationState>() || mob->HasState<CNullificationState>()) return false;
    return true;
}

CEntity* CFireflyLarvaHeadMob::ResolveGrabbedTarget() const
{
    CEntity* target = GameWorld() ? GameWorld()->ResolveEntity(m_grabbed_target_ref) : nullptr;
    return IsValidGrabTarget(target) ? target : nullptr;
}

bool CFireflyLarvaHeadMob::IsGrabWithinContactDistance(const CEntity& target) const
{
    const float contact = Radius() + target.Radius() +
                          Radius() * std::max(0.f, game_config::mob_firefly_larva_grab_contact_radius_multiplier);
    return DistanceSq(Pos(), target.Pos()) <= contact * contact;
}

bool CFireflyLarvaHeadMob::IsGrabWithinBreakDistance(const CEntity& target) const
{
    const float break_distance = Radius() + target.Radius() +
                                 Radius() * std::max(0.f, game_config::mob_firefly_larva_grab_break_radius_multiplier);
    return DistanceSq(Pos(), target.Pos()) <= break_distance * break_distance;
}

CEntity* CFireflyLarvaHeadMob::FindGrabTarget(CEntity* preferred) const
{
    if (IsValidGrabTarget(preferred) && IsGrabWithinContactDistance(*preferred)) return preferred;
    if (!GameWorld()) return nullptr;

    CEntity* best = nullptr;
    float best_distance_sq = std::numeric_limits<float>::max();
    const float query_radius = Radius() + std::max(0.f, game_config::mob_firefly_larva_grab_scan_radius);
    GameWorld()->GetSpatialGrid().ForEachInRange(Pos(), query_radius, [&](CEntity* candidate) {
        if (!SharesPlane(*candidate)) return;
        if (!IsValidGrabTarget(candidate) || !IsGrabWithinContactDistance(*candidate)) return;
        const float distance_sq = DistanceSq(Pos(), candidate->Pos());
        if (distance_sq >= best_distance_sq) return;
        best = candidate;
        best_distance_sq = distance_sq;
    });
    return best;
}

CMobBase* CFireflyLarvaHeadMob::RefreshGrabTarget()
{
    auto* target = dynamic_cast<CMobBase*>(ResolveGrabbedTarget());
    if (IsDead() || IsMarkedForDes() || !target || !IsGrabWithinBreakDistance(*target))
    { ReleaseGrab(); return nullptr; }
    m_attacking = true;
    return target;
}

void CFireflyLarvaHeadMob::HoldGrabbedTarget(CEntity& target, float dt)
{
    const florrbt::Vector2f forward{ std::cos(FacingAngle()), std::sin(FacingAngle()) };
    const florrbt::Vector2f desired = Pos() + forward * (Radius() + target.Radius() * 0.35f);
    const florrbt::Vector2f correction = desired - target.Pos();
    const float follow = std::clamp(std::max(0.f, dt) * 8.f, 0.f, 0.45f);
    target.Pos() += correction * follow;
    if (auto* mob = dynamic_cast<CMobBase*>(&target))
        mob->m_vel = mob->m_vel * (1.f - follow * 0.5f) + m_vel * (follow * 0.5f);
}

void CFireflyLarvaHeadMob::ReleaseGrab()
{
    m_grabbed_target_ref = {};
    m_poison_refresh_timer = 0.f;
    m_attacking = false;
}

float CFireflyLarvaBodyMob::LightningBoostDamageAtRarity(ERarity rarity) const
{
    const float base = IsTailSegment() ? game_config::mob_firefly_larva_tail_lightning_damage
                                       : game_config::mob_firefly_larva_lightning_damage;
    return ScaleFireflyLarvaDamage(base, rarity, game_config::mob_damage_scale_base);
}

bool CFireflyLarvaBodyMob::IsTailSegment() const
{
    const CMobBase* root = ResolveRoot();
    const CMobPrototype* prototype = root ? FindMobPrototype(root->GetMobType()) : nullptr;
    return root && prototype && SegmentIndex() == prototype->ResolveSegmentCount(root->GetRarity());
}

} // namespace mob_behavior_detail
