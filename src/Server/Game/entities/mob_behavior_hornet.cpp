#include "mob_behavior_internal.h"
#include "../gameworld.h"

namespace mob_behavior_detail
{
void CHornetMob::OnWorldTransferCommitted()
{
    // 轨道、抓取目标和排队发射属于原世界；迁入只保留冷却，不重放旧动作。
    m_skill_actions.Cancel(this);
    m_skill_tick_owns_movement = false;
    m_attack_windup_timer = 0.f;
    m_attack_target_ref = {};
    m_has_attack_direction = false;
    // 已装填弹药随结构迁移并完成身份映射，不再次消耗或补满。
}

void CHornetMob::RemapTransferredReferences(TEntityHandleRemap mapping) noexcept
{
    CSkillCasterBasicMob::RemapTransferredReferences(mapping);
    m_loaded_missile_ref = RemapTransferredHandle(m_loaded_missile_ref, mapping);
    m_attack_target_ref = RemapTransferredHandle(m_attack_target_ref, mapping);
}

bool CHornetMob::RestoreSkillActions(const CSnapshotReader& reader, std::uint32_t version, std::string& error)
{
    return m_skill_actions.RestoreSnapshot(reader, version, error);
}

void CHornetMob::CaptureRuntimeSnapshot(CSnapshotWriter& writer) const
{
    writer.Field("attack_timer", m_attack_timer);
    writer.Field("attack_windup_timer", m_attack_windup_timer);
    writer.Field("attack_recovery_timer", m_attack_recovery_timer);
    writer.Field("missile_reload_timer", m_missile_reload_timer);
    CJsonOwner actions = MakeJsonObject();
    CSnapshotWriter action_writer(actions.get());
    m_skill_actions.CaptureSnapshot(action_writer);
    writer.Node("special_actions", actions.release());
    CaptureRuntimeHandle(writer, "attack_target", m_attack_target_ref);
    CaptureRuntimeHandle(writer, "loaded_missile", m_loaded_missile_ref);
    writer.Field("attack_direction", m_attack_direction);
    writer.Field("has_attack_direction", m_has_attack_direction);
    writer.Field("missile_generation_suppressed", m_missile_generation_suppressed);
}

bool CHornetMob::RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error)
{
    if (!CSkillCasterBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
    m_attack_timer = FiniteNonNegative(reader.Float("attack_timer", m_attack_timer));
    m_attack_windup_timer = FiniteNonNegative(reader.Float("attack_windup_timer", m_attack_windup_timer));
    m_attack_recovery_timer = FiniteNonNegative(reader.Float("attack_recovery_timer", m_attack_recovery_timer));
    m_missile_reload_timer = FiniteNonNegative(reader.Float("missile_reload_timer", m_missile_reload_timer));
    if (reader.Has("special_actions") && !RestoreSkillActions(CSnapshotReader(reader.Node("special_actions")), 1, error))
        return false;
    m_attack_target_ref = RestoreRuntimeHandle(reader, "attack_target", GameWorld());
    m_loaded_missile_ref = RestoreRuntimeHandle(reader, "loaded_missile", GameWorld());
    m_attack_direction = reader.Vector2("attack_direction", m_attack_direction);
    m_has_attack_direction = reader.Bool("has_attack_direction", m_has_attack_direction);
    m_missile_generation_suppressed =
        reader.Bool("missile_generation_suppressed", m_missile_generation_suppressed);
    return true;
}

void CHornetMob::OnTickActions(float dt)
{
    m_attack_timer = std::max(0.f, m_attack_timer - dt);
    m_attack_recovery_timer = std::max(0.f, m_attack_recovery_timer - dt);
    m_skill_actions.TickActions(this, dt);
    if (m_attack_windup_timer > 0.f)
    {
        auto direction=m_attack_direction;
        if(!m_has_attack_direction)
            if(auto* target=GameWorld()->ResolveEntity(m_attack_target_ref);target && !target->IsDead() && !target->IsMarkedForDes())
                direction=GetHornetShotDirection(this,target,HornetMissileSpeed(GetRarity()),GetRarity());
        if(LengthSq(direction)>.000001f)
            FacingAngle()=TurnRangedFacing(FacingAngle(),std::atan2(-direction.y,-direction.x),dt,game_config::mob_hornet_attack_windup);
        m_attack_windup_timer -= dt;
        if (m_attack_windup_timer <= 0.f) FireQueuedAttack();
    }
    CSkillCasterBasicMob::OnTickActions(dt);
    UpdateLoadedMissile(dt);
}

void CHornetMob::OnTickBegin(float dt)
{
    CSkillCasterBasicMob::OnTickBegin(dt);
    m_skill_tick_owns_movement = false;
    m_skill_actions.BeginTick(this, dt);
}

void CHornetMob::OnTickMotion(float dt)
{
    m_skill_tick_owns_movement = m_skill_actions.TickMotion(this, dt);
    CSkillCasterBasicMob::OnTickMotion(dt);
}

void CHornetMob::OnTickConstraints(float dt)
{
    CSkillCasterBasicMob::OnTickConstraints(dt);
    m_skill_actions.Constrain(this);
}

bool CHornetMob::IsFacingLocked() const
{
    return IsMovementControlledBySkill() || m_attack_windup_timer > 0.f || m_attack_recovery_timer > 0.f;
}

int CHornetMob::GetSkillCount() const
{
    // 玩家接管保留原有四个手动技能入口，野生 AI 仍按品质开放。
    if (IsPlayerControlled()) return 4;
    if (CanUseSkillTier(ERarity::Eternal)) return 4;
    return CanUseSkillTier(ERarity::Super) ? 3 : 1;
}

bool CHornetMob::CanCastSkill(int skill_index) const
{
    if (skill_index < 0 || skill_index >= GetSkillCount()) return false;
    if (!GameWorld() || IsDead() || IsMarkedForDes() || HasState<CNullificationState>()) return false;
    if (skill_index == hornet_missile_skill)
    {
        return m_attack_timer <= 0.f && m_attack_windup_timer <= 0.f && !m_skill_actions.IsActive() &&
               !m_missile_generation_suppressed &&
               (m_loaded_missile_ref.IsValid() || m_missile_reload_timer <= 0.f);
    }
    if (skill_index == hornet_summon_skill || skill_index == hornet_dash_skill || skill_index == hornet_grab_skill)
        return m_attack_windup_timer <= 0.f && !m_skill_actions.IsActive();
    return false;
}

bool CHornetMob::TryCastSkill(int skill_index, CEntity* target)
{
    if (skill_index == hornet_summon_skill || skill_index == hornet_dash_skill || skill_index == hornet_grab_skill)
    {
        if (!CanCastSkill(skill_index)) return false;
        return m_skill_actions.TryStart(this, skill_index, target);
    }

    if (skill_index != hornet_missile_skill) return false;
    if (!target) return TryAttackInDirection({std::cos(FacingAngle()), std::sin(FacingAngle())});
    if (!CanCastSkill(skill_index) || !SharesPlane(*target) || target->IsDead() ||
        target->IsMarkedForDes() || CheckTeam(Team(), target->Team())) return false;
    if (!GetLoadedMissile()) return false;

    m_attack_target_ref = target ? target->GetHandle() : SEntityHandle{};
    m_has_attack_direction = false;
    m_attack_windup_timer = game_config::mob_hornet_attack_windup;
    BeginPresentation(EEntityAnimation::Windup, m_attack_windup_timer, FacingAngle());
    return true;
}

bool CHornetMob::TryCastMissileInDirection(florrbt::Vector2f direction)
{
    if (IsDead() || IsMarkedForDes() || HasState<CNullificationState>() ||
        !std::isfinite(direction.x) || !std::isfinite(direction.y)) return false;
    if (m_attack_timer > 0.f || m_attack_windup_timer > 0.f || m_skill_actions.IsActive() ||
        m_missile_generation_suppressed || !GameWorld())
        return false;
    if (!GetLoadedMissile()) return false;

    const float length = Length(direction);
    if (!std::isfinite(length) || length <= game_config::entity_collision_epsilon) return false;
    m_attack_direction = direction / length;
    m_has_attack_direction = true;
    m_attack_target_ref = {};
    m_attack_windup_timer = game_config::mob_hornet_attack_windup;
    BeginPresentation(EEntityAnimation::Windup, m_attack_windup_timer, FacingAngle());
    return true;
}

void CHornetMob::SetMissileGenerationSuppressed(bool suppressed, bool discard_loaded)
{
    m_missile_generation_suppressed = suppressed;
    if (!discard_loaded) return;
    if (CMissile* missile = FindLoadedMissile()) missile->MarkForDestroy(EEntityRemovalReason::Replaced);
    m_loaded_missile_ref = {};
    m_missile_reload_timer = 0.f;
}

bool CHornetMob::TryAttack(CEntity* target)
{
    if (target) return TryCastSkill(hornet_missile_skill, target);
    return TryAttackInDirection({std::cos(FacingAngle()), std::sin(FacingAngle())});
}

uint8_t CHornetMob::GetWindupSkillId() const
{
    if (m_skill_actions.IsActive()) return m_skill_actions.WindupSkillId();
    return m_attack_windup_timer > 0.f ? hornet_missile_windup_id : 0;
}

CMissile* CHornetMob::FindLoadedMissile()
{
    if (!GameWorld() || !m_loaded_missile_ref.IsValid()) return nullptr;

    CEntity* entity = GameWorld()->ResolveEntity(m_loaded_missile_ref);
    auto* missile = dynamic_cast<CMissile*>(entity);
    if (!missile || missile->IsMarkedForDes() || missile->GetOwner() != this || !missile->IsAttachedToOwner())
    {
        return nullptr;
    }
    return missile;
}

void CHornetMob::RefreshLoadedMissileState()
{
    if (!m_loaded_missile_ref.IsValid()) return;
    if (FindLoadedMissile()) return;

    m_loaded_missile_ref = {};
    if (m_missile_reload_timer <= 0.f) m_missile_reload_timer = game_config::mob_hornet_missile_reload;
}

CMissile* CHornetMob::GetLoadedMissile()
{
    RefreshLoadedMissileState();
    if (!m_loaded_missile_ref.IsValid() && m_missile_reload_timer <= 0.f && !m_missile_generation_suppressed)
        SpawnLoadedMissile();
    return FindLoadedMissile();
}

florrbt::Vector2f CHornetMob::LoadedMissileDirection() const
{
    florrbt::Vector2f facing = { std::cos(FacingAngle()), std::sin(FacingAngle()) };
    if (LengthSq(facing) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        facing = { 1.f, 0.f };
    return -facing;
}

florrbt::Vector2f CHornetMob::LoadedMissilePosition() const
{
    return Pos() + LoadedMissileDirection() * (Radius() * game_config::mob_hornet_missile_attach_offset);
}

void CHornetMob::UpdateLoadedMissile(float dt)
{
    if (!GameWorld() || IsMarkedForDes() || IsDead()) return;

    RefreshLoadedMissileState();
    if (m_loaded_missile_ref.IsValid()) return;
    if (m_missile_generation_suppressed) return;

    if (m_missile_reload_timer > 0.f)
    {
        m_missile_reload_timer = std::max(0.f, m_missile_reload_timer - dt);
        if (m_missile_reload_timer > 0.f) return;
    }

    SpawnLoadedMissile();
}

void CHornetMob::SpawnLoadedMissile()
{
    if (!GameWorld() || m_missile_generation_suppressed) return;

    int level = GetLevel(GetRarity());
    float missile_damage = game_config::mob_hornet_missile_base_damage *
                           std::pow(game_config::mob_damage_scale_base, static_cast<float>(level - 1));
    float missile_health = game_config::mob_hornet_missile_base_health * GetMobHealthScaleForRarity(GetRarity());
    float radius_scale = Radius() / std::max(game_config::entity_collision_epsilon, game_config::mob_hornet_radius);
    float missile_radius = game_config::mob_hornet_missile_radius * radius_scale;

    auto missile = std::make_unique<CMissile>(GameWorld(), LoadedMissilePosition(), missile_radius,
                                              LoadedMissileDirection(), 0.f, missile_damage, missile_health,
                                              game_config::default_missile_lifetime, this);
    missile->SetTeam(Team());
    missile->Mass() = game_config::GetMobProjectileMassForLevel(level);
    missile->AttachToOwner();

    CEntity* inserted = GameWorld()->InsertEntity(std::move(missile));
    if (!inserted)
    {
        m_missile_reload_timer = game_config::mob_hornet_missile_reload;
        return;
    }

    m_loaded_missile_ref = inserted->GetHandle();
    m_missile_reload_timer = 0.f;
}

void CHornetMob::FireQueuedAttack()
{
    auto clear_queued_attack = [this]() {
        m_attack_target_ref = {};
        m_attack_direction = { 1.f, 0.f };
        m_has_attack_direction = false;
    };

    if (!GameWorld())
    {
        clear_queued_attack();
        return;
    }
    CMissile* missile = GetLoadedMissile();
    if (!missile)
    {
        clear_queued_attack();
        return;
    }

    CEntity* target = GameWorld()->ResolveEntity(m_attack_target_ref);
    florrbt::Vector2f rear_direction = { std::cos(FacingAngle()), std::sin(FacingAngle()) };
    float missile_speed = HornetMissileSpeed(GetRarity());
    if (m_has_attack_direction)
    {
        rear_direction = m_attack_direction;
    } else if (target && !target->IsMarkedForDes() && !target->IsDead())
    {
        florrbt::Vector2f shot_direction = GetHornetShotDirection(this, target, missile_speed, GetRarity());
        if (LengthSq(shot_direction) >
            game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
            rear_direction = shot_direction;
    }

    if (LengthSq(rear_direction) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
    {
        clear_queued_attack();
        return;
    }

    florrbt::Vector2f recoil_direction = -rear_direction;
    FacingAngle() = std::atan2(recoil_direction.y, recoil_direction.x);
    HasFacing() = true;

    florrbt::Vector2f spawn_pos =
        Pos() + rear_direction * (Radius() * game_config::mob_hornet_rear_spawn_radius_multiplier);
    missile->Pos() = spawn_pos;
    missile->PrevPos() = spawn_pos;
    missile->SetTeam(Team());
    if (!missile->Fire(rear_direction, missile_speed, game_config::default_missile_lifetime))
    {
        clear_queued_attack();
        RefreshLoadedMissileState();
        return;
    }

    m_loaded_missile_ref = {};
    m_missile_reload_timer = game_config::mob_hornet_missile_reload;
    BeginPresentation(EEntityAnimation::Attack, .2f, std::atan2(rear_direction.y, rear_direction.x));

    m_vel += recoil_direction * RangedRecoilSpeed();
    m_attack_timer = game_config::mob_hornet_attack_interval;
    m_attack_recovery_timer = game_config::mob_hornet_attack_recovery;
    clear_queued_attack();
}

void CCrabMob::OnWorldTransferCommitted()
{
    m_dash_skill_active = false;
    m_dash_skill_remaining = 0.f;
    m_dash_skill_recovery = 0.f;
}

void CCrabMob::CaptureRuntimeSnapshot(CSnapshotWriter& writer) const
{
    CSkillCasterBasicMob::CaptureRuntimeSnapshot(writer);
    writer.Field("dash_skill_cooldown", m_dash_skill_cooldown);
    writer.Field("dash_skill_active", m_dash_skill_active);
    writer.Field("dash_skill_remaining", m_dash_skill_remaining);
    writer.Field("dash_skill_recovery", m_dash_skill_recovery);
    writer.Field("dash_skill_direction", m_dash_skill_direction);
}

bool CCrabMob::RestoreRuntimeSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string& error)
{
    if (!CSkillCasterBasicMob::RestoreRuntimeSnapshot(reader, version, error)) return false;
    m_dash_skill_cooldown = FiniteNonNegative(reader.Float("dash_skill_cooldown"));
    m_dash_skill_active = reader.Bool("dash_skill_active", reader.Bool("dash_skill_requested"));
    m_dash_skill_remaining = FiniteNonNegative(reader.Float("dash_skill_remaining"));
    m_dash_skill_recovery = FiniteNonNegative(reader.Float("dash_skill_recovery"));
    m_dash_skill_direction = reader.Vector2("dash_skill_direction", { 1.f, 0.f });
    const florrbt::Vector2f normalized_direction = NormalizeOrZero(m_dash_skill_direction);
    if (LengthSq(normalized_direction) <= game_config::entity_collision_epsilon *
                                               game_config::entity_collision_epsilon)
        m_dash_skill_direction = { 1.f, 0.f };
    else
        m_dash_skill_direction = normalized_direction;
    return true;
}

void CCrabMob::OnTickMotion(float dt)
{
    dt = FiniteNonNegative(dt);
    m_dash_skill_cooldown = std::max(0.f, m_dash_skill_cooldown - dt);
    m_dash_skill_recovery = std::max(0.f, m_dash_skill_recovery - dt);
    const SMobStats* stats = GetFinalStats();
    if (m_dash_skill_active && stats)
    {
        // 冲刺速度由当前配置最大速度和状态倍率决定。
        const float base_speed = std::isfinite(stats->max_velocity) && stats->max_velocity > 0.f
                                     ? stats->max_velocity
                                     : game_config::mob_crab_max_velocity;
        const float speed = FiniteNonNegative(base_speed) *
                            FiniteNonNegative(game_config::mob_crab_dash_speed_multiplier) *
                            FiniteNonNegative(GetMobMovementSpeedMultiplier(this));
        const float step = std::min(m_dash_skill_remaining, speed * dt);
        if (dt > 0.f && step > 0.f)
        {
            m_vel = m_dash_skill_direction * (step / dt);
            FacingAngle() = std::atan2(m_dash_skill_direction.y, m_dash_skill_direction.x);
            HasFacing() = true;
            m_dash_skill_remaining -= step;
        }
        if (m_dash_skill_remaining <= game_config::entity_collision_epsilon)
        {
            m_dash_skill_remaining = 0.f;
            m_dash_skill_active = false;
            m_dash_skill_recovery = std::max(0.f, game_config::mob_crab_dash_recovery);
        }
    }
    else if (m_dash_skill_recovery > 0.f && stats)
    {
        m_vel = florrbt::StepVelocityTowards(m_vel, {}, stats->acceleration, dt);
    }
    CSkillCasterBasicMob::OnTickMotion(dt);
}

bool CCrabMob::CanCastSkill(int skill_index) const
{
    return skill_index == 0 && GameWorld() && !IsMarkedForDes() && !IsDead() &&
           m_dash_skill_cooldown <= 0.f && !m_dash_skill_active;
}

bool CCrabMob::TryCastSkill(int skill_index, CEntity* target)
{
    if (!CanCastSkill(skill_index)) return false;

    florrbt::Vector2f direction = target ? target->Pos() - Pos()
                                          : florrbt::Vector2f{ std::cos(FacingAngle()), std::sin(FacingAngle()) };
    if (LengthSq(direction) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        direction = { 1.f, 0.f };
    m_dash_skill_direction = direction / Length(direction);
    m_dash_skill_active = true;
    m_dash_skill_remaining = FiniteNonNegative(game_config::mob_crab_dash_distance);
    m_dash_skill_cooldown = FiniteNonNegative(game_config::mob_crab_dash_cooldown);
    BeginPresentation(EEntityAnimation::Attack, .4f, std::atan2(m_dash_skill_direction.y, m_dash_skill_direction.x));
    return true;
}

} // namespace mob_behavior_detail
