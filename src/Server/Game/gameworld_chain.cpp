#include "gameworld_internal.h"

using namespace gameworld_detail;

namespace gameworld_detail
{
float ChainDot(florrbt::Vector2f lhs, florrbt::Vector2f rhs)
{ return lhs.x * rhs.x + lhs.y * rhs.y; }

florrbt::Vector2f* ChainVelocity(CEntity* entity)
{
    if (auto* mob = dynamic_cast<CMobBase*>(entity)) return &mob->m_vel;
    if (auto* projectile = dynamic_cast<CProjectile*>(entity)) return &projectile->m_vel;
    return nullptr;
}

float ChainInverseMass(const CEntity* entity)
{
    if (!entity || entity->IsCollisionPositionLocked()) return 0.f;
    const float mass = entity->Mass();
    if (!std::isfinite(mass)) return 0.f;
    return 1.f / std::max(0.001f, mass);
}

double ChainPullMass(const CEntity* entity)
{
    constexpr double mass_floor = 0.001;
    constexpr double mass_cap = 1'000'000.0;
    if (!entity || entity->IsCollisionPositionLocked()) return mass_cap;
    const double mass = static_cast<double>(entity->Mass());
    if (!std::isfinite(mass)) return mass_cap;
    return std::clamp(mass, mass_floor, mass_cap);
}

float ChainMassPullMultiplier(const CEntity* first, const CEntity* second)
{
    const double first_mass = ChainPullMass(first);
    const double second_mass = ChainPullMass(second);
    // 两倍约化质量即调和平均质量，同时受两个端点影响，并受较轻端点限制。
    const double pair_mass = 2.0 / (1.0 / first_mass + 1.0 / second_mass);
    const double reference_mass = std::max(0.001, static_cast<double>(game_config::default_linker_mass));
    const double exponent = std::max(0.0, static_cast<double>(game_config::default_linker_chain_mass_pull_exponent));
    const double raw_multiplier = std::pow(std::max(0.001, pair_mass / reference_mass), exponent);
    const float minimum = std::max(0.f, game_config::default_linker_chain_mass_pull_min);
    const float maximum = std::max(minimum, game_config::default_linker_chain_mass_pull_max);
    if (!std::isfinite(raw_multiplier)) return maximum;
    return std::clamp(static_cast<float>(raw_multiplier), minimum, maximum);
}

} // namespace gameworld_detail

CChainEntity::CChainEntity(CGameWorld* world, CEntity& first, CEntity& second, float max_length, float integrity,
                           float elasticity, CEntity* lease_owner, bool pallid_network)
    : CEntity(world, 0.f, 0.f, 0.f, MakeEntityType(EEntityType::Effect, server_chain_entity_type)),
      m_first(first.GetHandle()), m_second(second.GetHandle()),
      m_lease_ref(lease_owner ? lease_owner->GetHandle() : SChainEndpointRef{}),
      m_max_length(std::isfinite(max_length) ? std::max(0.f, max_length) : 0.f),
      m_max_integrity(std::isfinite(integrity) ? std::max(1.f, integrity) : 1.f),
      m_elasticity(std::isfinite(elasticity) ? elasticity : -1.f), m_pallid_network(pallid_network)
{
    SetTeam(0);
    Mass() = std::numeric_limits<float>::max();
    Health() = m_max_integrity;
    TickMode() = EEntityTickMode::Always;
    AllowSkipTick() = false;
    if (m_pallid_network)
        m_network_width = 2.f * std::min(std::max(1.f, first.Radius()), std::max(1.f, second.Radius()));
    UpdateGeometry(&first, &second);
}

CEntity* CChainEntity::Resolve(const SChainEndpointRef& ref) const
{
    if (!GameWorld() || !ref.IsValid()) return nullptr;
    CEntity* entity = GameWorld()->ResolveEntity(ref);
    if (!entity || entity->IsMarkedForDes() || entity->IsDead() || entity->GameWorld() != GameWorld()) return nullptr;
    return entity;
}

void CChainEntity::UpdateGeometry(const CEntity* first, const CEntity* second)
{
    if (!first || !second) return;
    const florrbt::Vector2f delta = second->Pos() - first->Pos();
    const float distance = Length(delta);
    PrevPos() = Pos();
    Pos() = (first->Pos() + second->Pos()) * 0.5f;
    Radius() = m_pallid_network
        ? std::max(1.f, distance * 0.5f + std::max(m_network_width * 0.5f, 8.f))
        : std::max(1.f, distance * 0.5f + std::max(8.f, m_max_length * 0.5f));
}

bool CChainEntity::HasEndpoint(const CEntity& entity) const
{
    const SEntityHandle ref = entity.GetHandle();
    return m_first.RefersTo(ref) || m_second.RefersTo(ref);
}

bool CChainEntity::HasLease(const CEntity& entity) const
{
    return m_lease_ref.RefersTo(entity.GetHandle());
}

bool CChainEntity::ConvertEndpoint(CEntity& from, CEntity& replacement)
{
    if (replacement.GameWorld() != GameWorld() || replacement.IsMarkedForDes()) return false;
    bool converted = false;
    if (m_first.RefersTo(from.GetHandle()))
    {
        m_first = replacement.GetHandle();
        converted = true;
    }
    if (m_second.RefersTo(from.GetHandle()))
    {
        m_second = replacement.GetHandle();
        converted = true;
    }
    return converted && !m_first.RefersTo(m_second);
}

void CChainEntity::NotifyLeaseOnce()
{
    if (m_lease_notified) return;
    m_lease_notified = true;
    if (CEntity* lease = Resolve(m_lease_ref))
        if (auto* callback = dynamic_cast<IChainLease*>(lease)) callback->OnChainBroken(*this);
    m_lease_ref = {};
}

void CChainEntity::Break()
{
    if (IsMarkedForDes()) return;
    MarkForDestroy(EEntityRemovalReason::Expired);
    NotifyLeaseOnce();
}

void CChainEntity::OnBeforeRemoved(EEntityRemovalReason)
{
    NotifyLeaseOnce();
}

void CChainEntity::ValidateReferences()
{
    if (IsMarkedForDes()) return;
    CEntity* first = Resolve(m_first);
    CEntity* second = Resolve(m_second);
    if (!first || !second || first == second || (m_lease_ref.IsValid() && !Resolve(m_lease_ref))) Break();
}

void CChainEntity::ApplyConstraint(float dt)
{
    if (IsMarkedForDes()) return;
    if (!std::isfinite(dt) || dt < 0.f)
    {
        Break();
        return;
    }
    CEntity* first = Resolve(m_first);
    CEntity* second = Resolve(m_second);
    if (!first || !second || first == second)
    {
        Break();
        return;
    }

    if (!std::isfinite(first->Pos().x) || !std::isfinite(first->Pos().y) ||
        !std::isfinite(second->Pos().x) || !std::isfinite(second->Pos().y) ||
        !std::isfinite(first->Radius()) || !std::isfinite(second->Radius()))
    {
        Break();
        return;
    }

    if (m_pallid_network)
    {
        const auto* first_aggregate = dynamic_cast<const CPallidAggregateMob*>(first);
        const auto* second_aggregate = dynamic_cast<const CPallidAggregateMob*>(second);
        if (!first_aggregate || !second_aggregate)
        {
            Break();
            return;
        }
        m_network_age = first_aggregate->GetRarity() == second_aggregate->GetRarity()
            ? std::min(3600.f, m_network_age + dt) : 0.f;
    }

    UpdateGeometry(first, second);
    if (m_pallid_network)
    {
        const float integrity = std::numeric_limits<float>::max() * .5f;
        if (Health() < integrity) Health() = integrity;
    }
    const florrbt::Vector2f delta = second->Pos() - first->Pos();
    const float center_distance = Length(delta);
    // 链长表示实体表面净空，中心距离上限每帧加上双方实际半径。
    const float first_radius = std::max(0.f, first->Radius());
    const float second_radius = std::max(0.f, second->Radius());
    const float max_center_distance = m_max_length + first_radius + second_radius;
    const float length_error = center_distance - max_center_distance;
    const bool hard_constraint = std::abs(m_elasticity) <= game_config::entity_collision_epsilon;
    const bool spring_constraint = m_elasticity > game_config::entity_collision_epsilon;

    florrbt::Vector2f* first_velocity = ChainVelocity(first);
    florrbt::Vector2f* second_velocity = ChainVelocity(second);
    const florrbt::Vector2f first_v = first_velocity ? *first_velocity : florrbt::Vector2f{};
    const florrbt::Vector2f second_v = second_velocity ? *second_velocity : florrbt::Vector2f{};
    const float relative_speed = center_distance > game_config::entity_collision_epsilon
                                     ? ChainDot(second_v - first_v, delta / center_distance)
                                     : 0.f;

    if (m_pallid_network)
    {
        const florrbt::Vector2f normal = center_distance > game_config::entity_collision_epsilon
            ? delta / center_distance : florrbt::Vector2f{1.f, 0.f};
        const float original_gap = first_radius + second_radius;
        const auto* a = static_cast<const CPallidAggregateMob*>(first);
        const auto* b = static_cast<const CPallidAggregateMob*>(second);
        const float merge_progress = a->fusion_group && a->fusion_group == b->fusion_group
            ? a->fusion_progress : 0.f;
        const float target_distance = original_gap * (1.f - merge_progress);
        const float error = std::max(0.f, center_distance - target_distance);
        const float inverse_first = ChainInverseMass(first);
        const float inverse_second = ChainInverseMass(second);
        const float inverse_total = inverse_first + inverse_second;
        m_tension = original_gap > 0.f ? std::clamp(error / original_gap + merge_progress, 0.f, 1.f) : 0.f;
        if (inverse_total > 0.f && dt > 0.f && error > game_config::entity_collision_epsilon)
        {
            const float impulse = std::clamp((180.f * error + 24.f * relative_speed) * dt, 0.f, 4000.f);
            if (first_velocity) *first_velocity += normal * (impulse * inverse_first / inverse_total);
            if (second_velocity) *second_velocity -= normal * (impulse * inverse_second / inverse_total);
            const float correction = std::min(error * std::clamp(dt * 4.f, 0.f, .2f),
                                              std::max(0.f, game_config::default_linker_chain_max_correction));
            first->Pos() += normal * (correction * inverse_first / inverse_total);
            second->Pos() -= normal * (correction * inverse_second / inverse_total);
        }
        return;
    }

    if (!(center_distance > game_config::entity_collision_epsilon))
    {
        // 重合端点使用确定性方向满足硬约束，松弛绳索无需处理。
        if (!hard_constraint || max_center_distance <= game_config::entity_collision_epsilon)
        {
            m_tension = 0.f;
            return;
        }
    }

    const florrbt::Vector2f normal = center_distance > game_config::entity_collision_epsilon
                                         ? delta / center_distance
                                         : florrbt::Vector2f{1.f, 0.f};
    // 绳索和弹簧仅在拉长时施力，零弹性定长杆才同时抵抗压缩。
    if ((!hard_constraint && length_error <= game_config::entity_collision_epsilon) ||
        (hard_constraint && std::abs(length_error) <= game_config::entity_collision_epsilon &&
         std::abs(relative_speed) <= game_config::entity_collision_epsilon))
    {
        m_tension = 0.f;
        return;
    }

    const float violation = hard_constraint ? std::abs(length_error) : std::max(0.f, length_error);
    const float direction_sign = hard_constraint
                                     ? (std::abs(length_error) > game_config::entity_collision_epsilon
                                            ? (length_error < 0.f ? -1.f : 1.f)
                                            : (relative_speed < 0.f ? -1.f : 1.f))
                                     : 1.f;
    const float violation_speed = hard_constraint
                                      ? std::max(0.f, direction_sign * relative_speed)
                                      : std::max(0.f, relative_speed);
    const float mass_pull_multiplier = ChainMassPullMultiplier(first, second);
    const float base_stiffness = std::max(0.f, game_config::default_linker_chain_stiffness);
    const float base_damping = std::max(0.f, game_config::default_linker_chain_damping);
    // 正弹性越大，刚度越低；回复力随伸长增加，不通过瞬移校正软弹簧。
    const float spring_scale = spring_constraint ? 1.f / (1.f + std::max(0.f, m_elasticity)) : 1.f;
    const float hard_stiffness = std::max(1024.f, base_stiffness * 128.f);
    const float effective_stiffness = hard_constraint ? hard_stiffness : base_stiffness * spring_scale;
    const float effective_damping = hard_constraint ? base_damping * 8.f : base_damping * spring_scale;
    const float tension_force = (effective_stiffness * violation + effective_damping * violation_speed) *
                                mass_pull_multiplier;
    const float tension_scale = std::max(1.f, effective_stiffness * std::max(1.f, m_max_length));
    m_tension = hard_constraint ? 1.f : std::clamp(tension_force / tension_scale, 0.f, 1.f);

    const float inverse_first = ChainInverseMass(first);
    const float inverse_second = ChainInverseMass(second);
    const float inverse_total = inverse_first + inverse_second;
    if (inverse_total > 0.f && dt > 0.f)
    {
        const float impulse = std::min(tension_force * dt, hard_constraint ? 4000.f : 400.f);
        const florrbt::Vector2f constraint_normal = normal * direction_sign;
        if (first_velocity) *first_velocity += constraint_normal * (impulse * inverse_first / inverse_total);
        if (second_velocity) *second_velocity -= constraint_normal * (impulse * inverse_second / inverse_total);

        float correction = 0.f;
        if (hard_constraint)
        {
            // 硬链允许双向校正，以在固定或极重端点存在时维持长度。
            correction = std::abs(length_error);
        }
        else if (!spring_constraint)
        {
            // 单向绳索只修正过度拉长，不改变较短距离。
            correction = std::min(std::max(0.f, length_error) * 0.8f,
                                  std::max(0.f, game_config::default_linker_chain_max_correction));
        }
        if (correction > 0.f)
        {
            first->Pos() += constraint_normal * (correction * inverse_first / inverse_total);
            second->Pos() -= constraint_normal * (correction * inverse_second / inverse_total);
        }
    }

    // 端点相互拉扯消耗链条完整度，链条本身不造成接触伤害。
    if (dt > 0.f && !m_pallid_network)
    {
        const double endpoint_stress = ChainPullMass(first) * std::max(0.f, -ChainDot(first_v, normal)) +
                                       ChainPullMass(second) * std::max(0.f, ChainDot(second_v, normal));
        const float stretch_tension = std::max(0.f, length_error) > game_config::entity_collision_epsilon
                                          ? m_tension
                                          : 0.f;
        const float damage = dt * std::max(0.f, game_config::default_linker_chain_damage_per_second) *
                             std::clamp(stretch_tension + static_cast<float>(endpoint_stress / 1000.0), 0.f, 2.f);
        Health() = std::max(0.f, Health() - damage);
        if (Health() <= 0.f) Break();
    }
}

std::string CChainEntity::SnapshotName() const
{
    std::ostringstream out;
    if (m_pallid_network)
        out << "pallidchain:" << m_first.id << ':' << m_first.generation << ':' << m_second.id << ':'
            << m_second.generation << ':' << std::fixed << std::setprecision(3) << m_network_width << ':'
            << m_tension;
    else
        out << "chain:" << m_first.id << ':' << m_first.generation << ':' << m_second.id << ':' << m_second.generation
            << ':' << std::fixed << std::setprecision(3) << m_max_length << ':' << Health() << ':' << m_tension << ':'
            << m_elasticity;
    return out.str();
}

void CGameWorld::ApplyChainConstraints(float dt)
{
    for (CChainEntity* chain : m_chains)
    {
        if (!chain || chain->IsMarkedForDes()) continue;
        chain->ApplyConstraint(dt);
        m_spatial_grid.UpdateTracked(chain);
    }
}

void CGameWorld::BreakChainsForEndpoint(const CEntity& endpoint)
{
    for (CChainEntity* chain : m_chains)
        if (chain->HasEndpoint(endpoint) || chain->HasLease(endpoint)) chain->Break();
}
