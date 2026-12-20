#include "petal.h"
#include "../../../../Shared/petal_motion.h"
#include "../../gamecontext.h"
#include "../../gameworld.h"
#include "../../player.h"
#include "../../talent.h"
#include "petal_slot.h"
#include "expansion_petals.h"
#include <algorithm>
#include <cmath>

namespace
{
constexpr auto phantom_fang_type = ToPetalType(EModPetalType::PhantomFang);

bool IsActiveSlotPetal(const CPetal* petal, const CFlower* flower)
{
    if (!petal || !flower) return false;

    CGameWorld* world = const_cast<CFlower*>(flower)->GameWorld();
    if (!world || petal->Id() < 0) return false;
    return world->ResolveEntity(petal->GetHandle()) == petal && !petal->IsMarkedForDes();
}

const CPetalPrototype* GetRuntimeSlotPrototype(const CPetalSlot* slot, const CFlower* flower)
{
    if (!slot || !slot->m_p_proto || !slot->m_p_proto->m_p_behavior) return nullptr;

    const CPetalPrototype* runtime =
        slot->m_p_proto->m_p_behavior->GetRuntimeSlotPrototype(slot->m_stored_rarity, slot, flower);
    if (runtime && runtime->m_p_behavior && runtime->m_factory) return runtime;
    return slot->m_p_proto;
}

const CPetalPrototype* GetActivePetalPrototype(const CPetalSlot* slot, const CPetal* petal, const CFlower* flower)
{
    if (petal)
    {
        const CPetalPrototype* active = FindPetalPrototype(petal->GetPetalType());
        if (active && active->m_p_behavior) return active;
    }
    return GetRuntimeSlotPrototype(slot, flower);
}

SPetalStats GetSlotPetalStats(const CPetalSlot* slot, const CFlower* flower)
{
    if (!slot || !slot->m_p_proto || !slot->m_p_proto->m_p_behavior) return {};

    SPetalStats stats = slot->m_p_proto->m_p_behavior->GetSlotPetalStats(slot->m_stored_rarity, slot, flower);
    const CPetalPrototype* runtime_proto = GetRuntimeSlotPrototype(slot, flower);
    NormalizePetalStatsPerCopy(stats);

    CFlower* mutable_flower = const_cast<CFlower*>(flower);
    CGameContext* context = mutable_flower ? mutable_flower->GameContext() : nullptr;
    CPlayer* player = context && mutable_flower ? context->FindPlayerFromEntity(mutable_flower) : nullptr;
    if (!player) return stats;

    STalentContext talent_ctx;
    talent_ctx.world = mutable_flower ? mutable_flower->GameWorld() : nullptr;
    talent_ctx.player = player;
    talent_ctx.entity = mutable_flower;
    talent_ctx.flower = mutable_flower;
    talent_ctx.slot = const_cast<CPetalSlot*>(slot);
    talent_ctx.petal_stats = &stats;
    talent_ctx.is_leftmost_slot = slot->m_slot_index == 0;
    talent_ctx.petal_type = runtime_proto ? runtime_proto->m_type : slot->m_p_proto->m_type;
    talent_ctx.rarity = slot->m_stored_rarity;
    player->ApplyTalents(ETalentEvent::RebuildPetalStats, talent_ctx);
    if(talent_ctx.petal_type==EPetalType::Ankh) stats.copy=1;
    return stats;
}

void ApplySlotPetalStats(CPetal* petal, SPetalStats stats, CFlower* flower, bool refill_health)
{
    if (!petal) return;

    const float old_max_health = petal->m_final_petal_stats.health;
    const float health_fraction = old_max_health > 0.f ? petal->Health() / old_max_health : 1.f;
    stats.radius *= game_config::default_petal_collision_radius_multiplier;

    petal->m_base_petal_stats = stats;
    petal->m_final_petal_stats = stats;
    if (flower && flower->GetFinalStats())
    {
        const SFlowerStats& flower_stats = *flower->GetFinalStats();
        const float damage_bonus = petal->GetPetalType() == EPetalType::Triangle ? flower_stats.tridmgbonus : 0.f;
        petal->m_final_petal_stats.ActedOn(flower_stats, damage_bonus);
        petal->m_applied_flower_stats_revision = flower->GetFinalStatsRevision();
    }
    petal->Radius() = stats.radius;
    petal->Mass() = stats.mass;
    petal->Health() = refill_health ? petal->m_final_petal_stats.health
                                    : std::clamp(health_fraction * petal->m_final_petal_stats.health, 0.f,
                                                 petal->m_final_petal_stats.health);
}

EPetalBonusMode GetSlotBonusMode(const CPetalSlot* slot, const CFlower* flower)
{
    if (!slot || !slot->m_p_proto || !slot->m_p_proto->m_p_behavior) return EPetalBonusMode::AliveOnly;
    return slot->m_p_proto->m_p_behavior->GetSlotBonusMode(slot->m_stored_rarity, slot, flower);
}

void ClearSlotPetal(const CPetalSlot* slot, CPetal* petal, CFlower* flower)
{
    if (!petal) return;
    (void)slot;
    (void)flower;
    petal->MarkForDestroy(EEntityRemovalReason::Replaced);
    petal->NotifyCleared();
}
}

CPetal::CPetal(float r, CFlower* owner, int slot, SPetalStats petal_stats, EPetalType type)
    : CProjectile(owner->Pos().x, owner->Pos().y, r, owner,
                  MakePetalEntityType(static_cast<std::uint8_t>(type))),
      m_base_petal_stats(petal_stats), m_final_petal_stats(petal_stats), m_petal_type(type),
      m_max_slot_num(petal_stats.copy), m_slot_index(slot)
{
    SetPetalType(type);
    SkipWorldTick() = true;
    Mass() = petal_stats.mass;
    Health() = petal_stats.health;
}

void CPetal::OnRarityChanged(ERarity, ERarity current)
{
    const CPetalPrototype* prototype = FindPetalPrototype(GetPetalType());
    if (!prototype || !prototype->m_p_behavior) return;
    SPetalStats stats = prototype->m_p_behavior->GetPetalStats(current);
    NormalizePetalStatsPerCopy(stats);
    stats.radius *= game_config::default_petal_collision_radius_multiplier;
    m_base_petal_stats = stats;
    m_final_petal_stats = stats;
    Radius() = stats.radius;
    Health() = stats.health;
    Mass() = stats.mass;
}

void CPetal::NotifyCleared()
{
    if (m_clear_notified) return;
    m_clear_notified = true;
    auto* flower = dynamic_cast<CFlower*>(GetOwner());
    const auto* proto = FindPetalPrototype(GetPetalType());
    if (proto && proto->m_p_behavior) proto->m_p_behavior->OnPetalCleared(this, GetRarity(), flower);
}

void CPetal::RefreshOrbitAnchor(CFlower* flower)
{
    if (!flower)
    {
        m_orbit_anchor_ref = {};
        return;
    }

    // Moon 围绕花朵运动，其余花瓣共享活跃 Moon 作为生成和轨道锚点。
    if (GetPetalType() == EPetalType::Moon)
    {
        m_orbit_anchor_ref = flower->GetHandle();
        return;
    }
    CPetal* moon = flower->GetMoonPetal();
    CEntity* anchor = moon && moon != this ? static_cast<CEntity*>(moon) : static_cast<CEntity*>(flower);
    m_orbit_anchor_ref = anchor ? anchor->GetHandle() : SEntityHandle{};
}

CEntity* CPetal::GetOrbitAnchor() const
{
    CGameWorld* world = const_cast<CPetal*>(this)->GameWorld();
    return world ? world->ResolveEntity(m_orbit_anchor_ref) : nullptr;
}

void CPetal::OnBeforeRemoved(EEntityRemovalReason)
{
    if (m_petal_type == phantom_fang_type && m_phantom_fang_cost_recorded && !m_phantom_fang_refund_resolved)
    {
        m_phantom_fang_refund_resolved = true;
        const float refund = m_phantom_fang_contact_resolved
                                 ? std::max(0.f, m_phantom_fang_detachment_intended_transfer -
                                                   m_phantom_fang_detachment_transferred)
                                 : m_phantom_fang_detachment_cost * 2.f;
        if (auto* flower = dynamic_cast<CFlower*>(GetOwner())) flower->RefundDetachment(refund);
    }
    // 睡眠宿主也会进入清理；先解绑，再调用可能重建槽位的回调。
    if (auto* flower = dynamic_cast<CFlower*>(GetOwner()))
    {
        for (auto& slot : flower->GetSlots())
            for (size_t i = 0; i < slot.m_p_petals.size(); ++i)
                if (slot.m_p_petals[i] == this)
                {
                    slot.m_p_petals[i] = nullptr;
                    if (i < slot.m_bonus_active.size()) slot.m_bonus_active[i] = false;
                    slot.StartReload(static_cast<int>(i), m_reload_override >= 0.f ? m_reload_override : m_final_petal_stats.reload);
                    if (i < slot.m_reload_ignore_multiplier.size()) slot.m_reload_ignore_multiplier[i] = m_reload_ignore_multiplier;
                    flower->MarkFinalStatsDirty();
                }
    }
    NotifyCleared();
}

void CPetal::OnTickActions(float dt)
{
    if (std::isfinite(dt) && dt > 0.f)
        m_slot_hurt_flash_remaining = std::max(0.f, m_slot_hurt_flash_remaining - dt);

    if (m_target_release_timer > 0.f)
    {
        const float elapsed = std::isfinite(dt) ? std::max(0.f, dt) : 0.f;
        m_target_release_timer = std::max(0.f, m_target_release_timer - elapsed);
        if (m_target_release_timer <= game_config::entity_collision_epsilon)
        {
            m_target_release_timer = 0.f;
            m_target_release_ref = {};
        }
    }

    auto* flower = dynamic_cast<CFlower*>(GetOwner());
    if (flower)
    {
        RefreshOrbitAnchor(flower);
        SetTeam(flower->Team());
        const std::uint64_t flower_stats_revision = flower->GetFinalStatsRevision();
        if (m_applied_flower_stats_revision != flower_stats_revision)
        {
            float old_max_health = m_final_petal_stats.health;
            m_final_petal_stats = m_base_petal_stats;
            const SFlowerStats& flower_stats = *flower->GetFinalStats();
            const float damage_bonus = GetPetalType() == EPetalType::Triangle ? flower_stats.tridmgbonus : 0.f;
            m_final_petal_stats.ActedOn(flower_stats, damage_bonus);
            m_applied_flower_stats_revision = flower_stats_revision;
            float new_max_health = m_final_petal_stats.health;
            if (old_max_health > 0.f && new_max_health > 0.f && new_max_health != old_max_health)
                Health() = Health() * new_max_health / old_max_health;
            if (new_max_health > 0.f) Health() = std::clamp(Health(), 0.f, new_max_health);
        }
    } else
    {
        MarkForDestroy(EEntityRemovalReason::OwnerRemoved);
        return;
    }
    CProjectile::OnTickActions(dt);
    m_lifetime += dt;
    if (m_timer > 0.f)
    {
        m_timer -= dt;
        if (m_timer <= 0.f)
        {
            m_timer = 0.f;
            Health() = 0.f;
            MarkForDestroy(EEntityRemovalReason::Expired);
        }
    }

    for (auto it = m_hit_credits.begin(); it != m_hit_credits.end();)
    {
        CEntity* target = GameWorld() ? GameWorld()->ResolveEntity(it->first) : nullptr;
        if (!target || target->IsMarkedForDes()) it = m_hit_credits.erase(it);
        else ++it;
    }
}

void CPetal::OnTakeDamage(float dmg, CEntity*, EDamageType damage_type)
{
    if (damage_type == EDamageType::Normal) dmg = std::max(0.f, dmg - m_final_petal_stats.armor);
    if (dmg <= 0.f) return;

    const float previous_health = Health();
    Health() -= dmg;
    if (Health() < previous_health)
    {
        m_slot_hurt_flash_remaining = 0.14f;
        ++m_slot_hurt_flash_sequence;
    }
    if (Health() <= 0.f)
    {
        Health() = 0.f;
        if (auto* flower = dynamic_cast<CFlower*>(GetOwner())) flower->MarkFinalStatsDirty();
    }
}

bool CPetal::CollidesWithWalls() const
{
    switch (GetPetalType())
    {
    case EPetalType::AntEgg:
    case EPetalType::BeetleEgg:
    case EPetalType::BrokenEgg:
    case EPetalType::Carrot:
    case EPetalType::Moon:
    case EPetalType::Web:
    case EPetalType::Pollen:
    case EPetalType::Honey:
    case EPetalType::Wax:
        return true;
    default:
        return false;
    }
}

void CMoonPetal::OnTickMotion(float dt)
{
    if (!m_orbit_initialized)
    {
        m_orbit_center = Pos() + florrbt::Vector2f{ Radius(), 0.f };
        m_orbit_velocity = {};
        m_orbit_phase = game_config::pi;
        m_orbit_initialized = true;
    }
    if (!(dt > 0.f) || !std::isfinite(dt)) return;
    const auto motion = florrbt::StepDriftingMoonOrbit(Pos(), m_vel, m_orbit_center, m_orbit_velocity,
        m_orbit_phase, Radius(), game_config::default_moon_orbit_speed,
        game_config::default_moon_slowdown_time, dt);
    m_vel = motion.movement_velocity;
    CPetal::OnTickMotion(dt);
    m_vel = motion.final_velocity;
}

void CBeetleEggPetal::OnTakeDamage(float dmg, CEntity* attacker, EDamageType damage_type)
{
    CEntity* summon =
        GameWorld() ? GameWorld()->ResolveEntity(m_summon_ref) : nullptr;
    if (m_has_spawned_summon && summon && !summon->IsMarkedForDes())
    {
        summon->TakeDamage(dmg, attacker, damage_type);
        Health() = std::max(1.f, summon->Health());
        return;
    }

    CPetal::OnTakeDamage(dmg, attacker, damage_type);
}

void CLinkerPetal::OnChainBroken(CChainEntity&)
{
    m_chain_ref = {};
    m_first_target_ref = {};
    m_saved_chain_health = 0.f;
    m_released_orbit_angle_offset = 0.f;
    m_charges_remaining = 2;
    m_chain_finalized = false;
    m_has_released_orbit_angle = false;
    Health() = 0.f;
    if (auto* flower = dynamic_cast<CFlower*>(GetOwner())) flower->MarkFinalStatsDirty();
}

void CLinkerPetal::ResetMissingChain()
{
    m_chain_ref = {};
    m_first_target_ref = {};
    m_saved_chain_health = 0.f;
    m_released_orbit_angle_offset = 0.f;
    m_charges_remaining = 0;
    m_chain_finalized = false;
    m_has_released_orbit_angle = false;
    Health() = 0.f;
    if (auto* flower = dynamic_cast<CFlower*>(GetOwner())) flower->MarkFinalStatsDirty();
}

void CGlassPetal::OnTakeDamage(float, CEntity*, EDamageType)
{
    Health() = std::max(Health(), std::max(1.f, m_final_petal_stats.health));
}

void CPhantomGlassPetal::OnTakeDamage(float damage, CEntity* attacker, EDamageType damage_type)
{
    const auto* flower = dynamic_cast<const CFlower*>(GetOwner());
    const auto* world = flower ? flower->GameWorld() : nullptr;
    if (world && world->PallidEnabled())
    {
        const CEntity* source = attacker;
        if (const auto* projectile = dynamic_cast<const CProjectile*>(attacker))
            if (const auto* owner = projectile->GetOwner()) source = owner;
        const float source_detachment = source ? source->Detachment().value : 0.f;
        damage *= std::max(0.f, flower->Detachment().value - source_detachment);
    }
    CPetal::OnTakeDamage(damage, attacker, damage_type);
}

void CMissilePetal::OnTickActions(float dt)
{
    bool restore_fired_angle = m_fired && GetPetalType() == EPetalType::Missile && m_has_fired_angle;
    float fired_angle = m_fired_angle;

    CThrownPetal::OnTickActions(dt);
    if (restore_fired_angle)
    {
        FacingAngle() = fired_angle;
        HasFacing() = true;
    }
    if (!m_fired) return;

    m_fired_lifetime += dt;
    float lifetime = game_config::default_missile_lifetime;
    if (GetPetalType() == EPetalType::Carrot) lifetime *= game_config::default_carrot_lifetime_multiplier;
    if (Health() <= 0.f)
        MarkForDestroy(EEntityRemovalReason::Defeated);
    else if (m_fired_lifetime >= lifetime)
        MarkForDestroy(EEntityRemovalReason::Expired);
}

void CThrownPetal::BeginThrow(florrbt::Vector2f direction, float speed, float deceleration_time, bool destroy_when_stopped,
                              bool tick_from_world, bool decelerates)
{
    float len = Length(direction);
    if (len <= game_config::entity_collision_epsilon) direction = { 1.f, 0.f };
    else direction /= len;

    m_thrown = true;
    m_throw_decelerates = decelerates;
    m_destroy_when_stopped = destroy_when_stopped;
    m_throw_age = 0.f;
    m_throw_deceleration_time = std::max(game_config::default_petal_throw_min_deceleration, deceleration_time);
    m_throw_initial_speed = std::max(0.f, speed);
    m_throw_direction = direction;
    m_vel = m_throw_direction * m_throw_initial_speed;
    FacingAngle() = std::atan2(m_throw_direction.y, m_throw_direction.x);
    HasFacing() = true;
    SkipWorldTick() = !tick_from_world;
}

void CThrownPetal::StopThrow(bool destroy)
{
    if (!m_thrown) return;
    m_throw_age = m_throw_deceleration_time;
    m_vel = { 0.f, 0.f };
    if (destroy) Health() = 0.f;
}

void CThrownPetal::OnTickMotion(float dt)
{
    if (m_thrown)
    {
        if (m_throw_decelerates)
        {
            float t = std::clamp(
                m_throw_age / std::max(game_config::default_petal_throw_min_deceleration, m_throw_deceleration_time),
                0.f, 1.f);
            m_vel = m_throw_direction * (m_throw_initial_speed * (1.f - t));
        }
    }

    CPetal::OnTickMotion(dt);
}

void CThrownPetal::OnTickEffects(float dt)
{
    if (!m_thrown) return;
    m_throw_age += dt;
    if (m_throw_decelerates && m_throw_age >= m_throw_deceleration_time)
    {
        if (m_vel.x != 0.f || m_vel.y != 0.f)
        {
            m_vel = { 0.f, 0.f };
            if (m_destroy_when_stopped) Health() = 0.f;
            OnThrowStopped();
        }
    }
}

void CEouPheromonePetal::OnThrowStopped()
{
    m_thrown = false;
    m_lifetime = 0.f;
    CGameWorld* world = GameWorld();
    IGameController* controller = world ? world->GetController() : nullptr;
    if (controller) controller->OnPheromonePetalStopped(*world, m_team_id, m_group_id, Pos(), m_throw_was_defend);
}

void CPetalSlot::SpawnCopy(int copy_index, CFlower* flower)
{
    if (!flower || flower->ArePetalsSuppressed()) return;
    NormalizeRuntimeState();
    const CPetalPrototype* runtime_proto = GetRuntimeSlotPrototype(this, flower);
    if (!flower || !m_p_proto || !m_p_proto->m_p_behavior || !runtime_proto || !runtime_proto->m_factory) return;
    if (copy_index < 0 || copy_index >= static_cast<int>(m_p_petals.size())) return;
    if (m_p_petals[copy_index] != nullptr || IsBanned()) return;

    const bool is_phantom_fang = runtime_proto->m_type == phantom_fang_type;
    const float phantom_fang_cost = is_phantom_fang ? PhantomFangDetachmentCost(m_stored_rarity) : 0.f;
    CGameWorld* world = flower->GameWorld();
    if (is_phantom_fang && (!world || !world->PallidEnabled() ||
                            (phantom_fang_cost > 0.f && !flower->CanSpendDetachment(phantom_fang_cost)))) return;

    std::unique_ptr<CPetal> petal = runtime_proto->m_factory(flower, m_slot_index, m_stored_rarity);
    if (!petal) return;

    petal->m_copy_index = copy_index;
    if (auto* expansion = dynamic_cast<CExpansionPetal*>(petal.get()))
        expansion->slot_epoch = GetLifecycleEpoch();
    petal->RefreshOrbitAnchor(flower);
    petal->m_max_slot_num = static_cast<int>(m_p_petals.size());
    ApplySlotPetalStats(petal.get(), GetSlotPetalStats(this, flower), flower, true);
    petal->Pos() = petal->GetOrbitAnchor() ? petal->GetOrbitAnchor()->Pos() : flower->Pos();
    petal->PrevPos() = petal->Pos();
    petal->m_spawn_flight_boost = true;

    CPetal* p_petal = static_cast<CPetal*>(flower->GameWorld()->InsertEntity(std::move(petal)));
    if (!p_petal) return;
    if (is_phantom_fang && phantom_fang_cost > 0.f && !flower->TrySpendDetachment(phantom_fang_cost))
    {
        p_petal->MarkForDestroy(EEntityRemovalReason::Despawned);
        return;
    }
    if (is_phantom_fang)
    {
        p_petal->m_phantom_fang_detachment_cost = phantom_fang_cost;
        p_petal->m_phantom_fang_cost_recorded = true;
    }

    m_p_petals[copy_index] = p_petal;
    m_bonus_active[copy_index] = true;
    if (copy_index < static_cast<int>(m_spawn_cost_paid.size())) m_spawn_cost_paid[copy_index] = false;
    if (copy_index < static_cast<int>(m_reload_durations.size())) m_reload_durations[copy_index] = 0.f;
    flower->MarkFinalStatsDirty();
    runtime_proto->m_p_behavior->OnPetalSpawned(p_petal, m_stored_rarity, flower);
}

void CPetalSlot::SetPetal(const CPetalPrototype* proto, int slot_index, ERarity rarity)
{
    ClearPetal();

    m_p_proto = proto;
    m_stored_rarity = rarity;
    m_slot_index = slot_index;
    m_runtime_type = m_p_proto ? m_p_proto->m_type : EPetalType::None;

    if (!m_p_proto || !m_p_proto->m_p_behavior) return;

    SPetalStats petal_stats = m_p_proto->m_p_behavior->GetPetalStats(rarity);
    int copies = std::max(0, petal_stats.copy);

    m_p_petals.assign(copies, nullptr);
    m_bonus_active.assign(copies, false);
    const float preload = std::max(0.f, petal_stats.preload);
    m_reload_timers.assign(copies, preload);
    m_reload_durations.assign(copies, preload);
    m_reload_ignore_multiplier.assign(copies, false);
    m_spawn_cost_paid.assign(copies, false);
}

void CPetalSlot::ClearPetal()
{
    m_lifecycle_epoch = ++s_next_epoch;
    // 清算可能造成花朵死亡并再次清槽，先移出容器再调用行为。
    auto petals = std::move(m_p_petals);
    m_p_petals = {};
    m_bonus_active.clear();
    m_reload_timers.clear();
    m_reload_durations.clear();
    m_reload_ignore_multiplier.clear();
    m_spawn_cost_paid.clear();
    m_runtime_type = EPetalType::None;
    for (CPetal* petal : petals)
    {
        if (!petal) continue;
        auto* flower = dynamic_cast<CFlower*>(petal->GetOwner());
        ClearSlotPetal(this, petal, flower);
    }
}

void CPetalSlot::NormalizeRuntimeState()
{
    const size_t copies = m_p_petals.size();
    m_bonus_active.resize(copies, 0);
    m_reload_timers.resize(copies, 0.f);
    m_reload_durations.resize(copies, 0.f);
    m_reload_ignore_multiplier.resize(copies, 0);
    m_spawn_cost_paid.resize(copies, 0);

    for (size_t i = 0; i < copies; ++i)
    {
        if (!std::isfinite(m_reload_timers[i]) || m_reload_timers[i] < 0.f) m_reload_timers[i] = 0.f;
        if (!std::isfinite(m_reload_durations[i]) || m_reload_durations[i] < 0.f)
            m_reload_durations[i] = m_reload_timers[i];
        if (m_reload_durations[i] < m_reload_timers[i]) m_reload_durations[i] = m_reload_timers[i];
    }
}

void CPetalSlot::KillCopy(int copy_index)
{
    if (copy_index < 0 || copy_index >= static_cast<int>(m_p_petals.size())) return;

    CPetal* petal = m_p_petals[copy_index];
    if (petal) petal->Health() = 0.f;
}

void CPetalSlot::StartReload(int copy_index, float duration)
{
    NormalizeRuntimeState();
    if (copy_index < 0 || copy_index >= static_cast<int>(m_reload_timers.size())) return;

    const float safe_duration = std::max(0.f, duration);
    m_reload_timers[copy_index] = safe_duration;
    if (copy_index >= static_cast<int>(m_reload_durations.size()))
        m_reload_durations.resize(m_reload_timers.size(), 0.f);
    m_reload_durations[copy_index] = safe_duration;
    if (copy_index < static_cast<int>(m_spawn_cost_paid.size())) m_spawn_cost_paid[copy_index] = false;
}

float CPetalSlot::GetLoadProgress(int copy_index) const
{
    if (copy_index < 0 || copy_index >= static_cast<int>(m_reload_timers.size())) return 1.f;
    if (copy_index >= static_cast<int>(m_reload_durations.size())) return m_reload_timers[copy_index] <= 0.f ? 1.f : 0.f;

    const float duration = m_reload_durations[copy_index];
    if (duration <= 0.f) return m_reload_timers[copy_index] <= 0.f ? 1.f : 0.f;
    return std::clamp(1.f - m_reload_timers[copy_index] / duration, 0.f, 1.f);
}

void CPetalSlot::RefreshPetalState(CFlower* flower)
{
    if (IsBanned() || !m_p_proto || !m_p_proto->m_p_behavior) return;

    NormalizeRuntimeState();

    const CPetalPrototype* runtime_proto = GetRuntimeSlotPrototype(this, flower);
    EPetalType runtime_type = runtime_proto ? runtime_proto->m_type : EPetalType::None;
    SPetalStats petal_stats = GetSlotPetalStats(this, flower);
    int copies = std::max(0, petal_stats.copy);

    if (runtime_type != m_runtime_type)
    {
        for (CPetal* petal : m_p_petals)
            ClearSlotPetal(this, petal, flower);

        m_p_petals.assign(copies, nullptr);
        m_bonus_active.assign(copies, false);
        const float preload = std::max(0.f, petal_stats.preload);
        m_reload_timers.assign(copies, preload);
        m_reload_durations.assign(copies, preload);
        m_reload_ignore_multiplier.assign(copies, false);
        m_spawn_cost_paid.assign(copies, false);
        m_runtime_type = runtime_type;
        if (flower) flower->MarkFinalStatsDirty();
        return;
    }

    int old_copies = static_cast<int>(m_p_petals.size());
    const bool copy_count_changed = copies != old_copies;

    if (copies < old_copies)
    {
        for (int i = copies; i < old_copies; ++i)
            ClearSlotPetal(this, m_p_petals[i], flower);
    }

    if (copy_count_changed)
    {
        m_p_petals.resize(copies, nullptr);
        m_bonus_active.resize(copies, false);
        const float preload = std::max(0.f, petal_stats.preload);
        m_reload_timers.resize(copies, preload);
        m_reload_durations.resize(copies, preload);
        m_reload_ignore_multiplier.resize(copies, false);
        m_spawn_cost_paid.resize(copies, false);
    }

    for (CPetal* petal : m_p_petals)
    {
        if (!petal) continue;
        petal->m_max_slot_num = copies;
        ApplySlotPetalStats(petal, petal_stats, flower, false);
    }
    if (copy_count_changed && flower) flower->MarkFinalStatsDirty();
    NormalizeRuntimeState();
}

void CPetalSlot::Tick(float dt, CFlower* flower, bool state_refreshed)
{
    if (IsBanned() || !m_p_proto || !m_p_proto->m_p_behavior || !flower) return;
    if (flower->ArePetalsSuppressed()) return;
    if (!state_refreshed) RefreshPetalState(flower);
    NormalizeRuntimeState();

    const CPetalPrototype* spawn_proto = GetRuntimeSlotPrototype(this, flower);
    const CPetalBehavior* spawn_behavior =
        spawn_proto && spawn_proto->m_p_behavior ? spawn_proto->m_p_behavior.get() : m_p_proto->m_p_behavior.get();
    const float spawn_mana_cost = std::max(0.f, spawn_behavior->GetSpawnManaCost(m_stored_rarity));
    for (size_t i = 0; i < m_reload_timers.size(); ++i)
    {
        if (m_p_petals[i] == nullptr && spawn_mana_cost > 0.f && !m_spawn_cost_paid[i])
        {
            if (!flower->TryConsumeMana(spawn_mana_cost)) continue;
            m_spawn_cost_paid[i] = true;
        }
        if (m_reload_timers[i] > 0.0f)
        {
            float multiplier = std::max(game_config::default_petal_reload_multiplier_min,
                                        flower->GetFinalStats()->petal_reload_multiplier);
            m_reload_timers[i] -=
                (i < m_reload_ignore_multiplier.size() && m_reload_ignore_multiplier[i]) ? dt : dt / multiplier;
            if (m_reload_timers[i] <= 0.0f)
            {
                m_reload_timers[i] = 0.0f;
                if (i < m_reload_ignore_multiplier.size()) m_reload_ignore_multiplier[i] = false;
                SpawnCopy(static_cast<int>(i), flower);
            }
        } else if (m_p_petals[i] == nullptr)
        {
            SpawnCopy(static_cast<int>(i), flower);
        }
    }

    for (size_t i = 0; i < m_p_petals.size(); ++i)
    {
        CPetal* petal = m_p_petals[i];
        if (!petal) continue;
        if (flower->GameWorld() && !flower->GameWorld()->CanSimulateThisTick(*petal)) continue;
        if (flower->GameWorld() && flower->GameWorld()->IsTicking() && petal->FrameUsesWorldTick()) continue;
        petal->RefreshOrbitAnchor(flower);
        petal->m_max_slot_num = static_cast<int>(m_p_petals.size());
        const CPetalPrototype* active_proto = GetActivePetalPrototype(this, petal, flower);
        CPetalBehavior* active_behavior = active_proto && active_proto->m_p_behavior ? active_proto->m_p_behavior.get()
                                                                                     : m_p_proto->m_p_behavior.get();
        if (petal->m_hidden)
        {
            active_behavior->OnTick(petal, m_stored_rarity, flower, dt);
            if (petal->IsDead() || petal->IsMarkedForDes())
            {
                float reload =
                    petal->m_reload_override >= 0.f ? petal->m_reload_override : petal->m_final_petal_stats.reload;
                if (!petal->IsMarkedForDes())
                    petal->MarkForDestroy(petal->IsDead() ? EEntityRemovalReason::Defeated
                                                                 : EEntityRemovalReason::Despawned);
                m_p_petals[i] = nullptr;
                StartReload(static_cast<int>(i), reload);
                if (i < m_reload_ignore_multiplier.size())
                    m_reload_ignore_multiplier[i] = petal->m_reload_ignore_multiplier;
                flower->MarkFinalStatsDirty();
            }
            continue;
        }

        if (!IsActiveSlotPetal(petal, flower))
        {
            auto* egg = dynamic_cast<CBeetleEggPetal*>(petal);
            if (egg && egg->m_has_spawned_summon)
            {
                active_behavior->OnTick(petal, m_stored_rarity, flower, dt);
                if (petal->Health() <= 0.f)
                {
                    m_p_petals[i] = nullptr;
                    StartReload(static_cast<int>(i), petal->m_final_petal_stats.reload);
                    if (i < m_reload_ignore_multiplier.size()) m_reload_ignore_multiplier[i] = false;
                    flower->MarkFinalStatsDirty();
                }
            } else
            {
                m_p_petals[i] = nullptr;
                flower->MarkFinalStatsDirty();
            }
            continue;
        }

        petal->Tick(dt);
        if (IsActiveSlotPetal(petal, flower)) active_behavior->OnTick(petal, m_stored_rarity, flower, dt);
        if (!petal->m_detach_from_slot && !petal->m_hidden)
            active_behavior->StepSlotMotionPrediction(petal, flower, dt);

        if (petal->m_detach_from_slot)
        {
            float reload =
                petal->m_reload_override >= 0.f ? petal->m_reload_override : petal->m_final_petal_stats.reload;
            petal->m_detach_from_slot = false;
            m_p_petals[i] = nullptr;
            StartReload(static_cast<int>(i), reload);
            if (i < m_reload_ignore_multiplier.size())
                m_reload_ignore_multiplier[i] = petal->m_reload_ignore_multiplier;
            flower->MarkFinalStatsDirty();
            continue;
        }

        if (petal->IsDead() || petal->IsMarkedForDes())
        {
            float reload =
                petal->m_reload_override >= 0.f ? petal->m_reload_override : petal->m_final_petal_stats.reload;
            active_behavior->OnPetalDestroyed(petal, m_stored_rarity, flower);
            if (petal->m_reload_override >= 0.f) reload = petal->m_reload_override;
            bool should_reload = active_behavior->ShouldReloadAfterPetalDestroyed(petal);
            if (should_reload)
            {
                if (!petal->IsMarkedForDes())
                    petal->MarkForDestroy(petal->IsDead() ? EEntityRemovalReason::Defeated
                                                                 : EEntityRemovalReason::Despawned);
                m_p_petals[i] = nullptr;
                StartReload(static_cast<int>(i), reload);
                if (i < m_reload_ignore_multiplier.size())
                    m_reload_ignore_multiplier[i] = petal->m_reload_ignore_multiplier;
                flower->MarkFinalStatsDirty();
            } else
            {
                petal->m_hidden = true;
                petal->m_vel = { 0.f, 0.f };
                petal->CancelDestroy();
                petal->Health() = std::max(1.f, petal->Health());
                flower->MarkFinalStatsDirty();
            }
        }
    }
}

int CPetalSlot::GetBonusCopyCount(const CFlower* flower) const
{
    if (!m_p_proto || !m_p_proto->m_p_behavior) return 0;

    SPetalStats petal_stats = GetSlotPetalStats(this, flower);
    if (petal_stats.copy <= 0) return 1;

    EPetalBonusMode bonus_mode = GetSlotBonusMode(this, flower);
    if (KeepsBonusDuringPreload(bonus_mode)) return static_cast<int>(m_bonus_active.size());

    if (LosesBonusDuringReload(bonus_mode))
    {
        int count = 0;
        for (const CPetal* petal : m_p_petals)
        {
            if (petal && !petal->IsMarkedForDes() && !petal->IsDead()) ++count;
        }
        return count;
    }

    int count = 0;
    for (uint8_t active : m_bonus_active)
    {
        if (active != 0) ++count;
    }
    return count;
}

int CPetalSlot::GetCurrentCopyCount(const CFlower* flower) const
{
    if (!m_p_proto || !m_p_proto->m_p_behavior) return 0;
    const CPetalPrototype* runtime_proto = GetRuntimeSlotPrototype(this, flower);
    const CPetalBehavior* behavior = runtime_proto && runtime_proto->m_p_behavior ? runtime_proto->m_p_behavior.get()
                                                                                  : m_p_proto->m_p_behavior.get();

    // 重载中的空副本仍保留轨道位置；已释放的 Egg/Linker 仅维持召唤或链条归属，不再占布局位置。
    int layout_count = 0;
    for (const CPetal* petal : m_p_petals)
        if (behavior->CountsForPetalLayout(petal))
            ++layout_count;
    if (behavior->IsOpen()) return layout_count;
    return layout_count > 0 ? 1 : 0;
}

void CPetalSlot::ApplyStatsTo(SFlowerStats& target, const CFlower* flower) const
{
    if (flower && !flower->AllowsStatModifiers()) return;
    if (!m_p_proto || !m_p_proto->m_p_behavior) return;
    if (!m_available || IsBanned()) return;

    SFlowerStats stats = m_p_proto->m_p_behavior->GetStatsForSlot(m_stored_rarity, this, flower);
    int count = GetBonusCopyCount(flower);
    for (int i = 0; i < count; ++i)
    {
        target.ActedOn(stats);
    }
}

const CPetalPrototype* FindPetalPrototype(EPetalType type)
{
    return GetPetalRegistry().Find(type);
}

bool ResolvePhantomFangContact(CPetal& fang, CEntity& target)
{
    if (fang.GetPetalType() != phantom_fang_type || fang.IsMarkedForDes() || fang.IsDead() ||
        !fang.GameWorld() || !fang.GameWorld()->PallidEnabled() || target.GameWorld() != fang.GameWorld() ||
        target.Plane() != fang.Plane() || !target.IsEntityType(EEntityType::Mob) || target.IsDead() ||
        target.IsMarkedForDes() || CheckTeam(fang.Team(), target.Team())) return false;

    const float cost = fang.m_phantom_fang_cost_recorded
                           ? fang.m_phantom_fang_detachment_cost : PhantomFangDetachmentCost(fang.GetRarity());
    const int rarity_gap = std::max(0, GetLevel(target.GetRarity()) - GetLevel(fang.GetRarity()));
    const float intended_transfer = std::ldexp(cost, -rarity_gap);
    const double accepted = target.TransferDetachment(intended_transfer);
    fang.m_phantom_fang_detachment_cost = cost;
    fang.m_phantom_fang_detachment_intended_transfer = intended_transfer;
    fang.m_phantom_fang_cost_recorded = true;
    fang.m_phantom_fang_contact_resolved = true;
    fang.m_phantom_fang_detachment_transferred =
        static_cast<float>(std::clamp(accepted, 0.0, static_cast<double>(intended_transfer)));
    fang.Health() = 0.f;
    fang.MarkForDestroy(EEntityRemovalReason::Expired);
    return true;
}

float PhantomFangDetachmentCost(ERarity rarity)
{
    if (rarity == ERarity::Expensive) rarity = ERarity::Common;
    const int tier = std::clamp(static_cast<int>(rarity) - static_cast<int>(ERarity::Common), 0,
                                static_cast<int>(ERarity::Primordial) - static_cast<int>(ERarity::Common));
    const float maximum = std::isfinite(game_config::phantom_fang_max_detachment)
                              ? std::max(0.f, game_config::phantom_fang_max_detachment) : 0.f;
    return maximum * static_cast<float>(tier) /
           static_cast<float>(static_cast<int>(ERarity::Primordial) - static_cast<int>(ERarity::Common));
}
