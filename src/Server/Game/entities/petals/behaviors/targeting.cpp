#include "../petal_helpers.h"
#include "../../../gameworld.h"

void MovePetalToOrbit(CPetal* owner, CFlower* flower, float orbit_distance, float k, bool is_open)
{
    if (!owner || !flower) return;
    std::optional<florrbt::Vector2f> global = GetGlobalOrbitPosition(owner, flower, orbit_distance, is_open);
    if (!global) return;

    florrbt::Vector2f delta = *global - owner->Pos();
    float effective_k = k * game_config::default_petal_follow_k_multiplier *
                        std::max(0.f, game_config::default_petal_follow_multiplier);
    if (owner->m_spawn_flight_boost)
    {
        if (LengthSq(delta) <= (owner->Radius() * owner->Radius())) owner->m_spawn_flight_boost = false;
    }
    owner->m_vel = delta * effective_k;
}

bool IsPetalTargetSuppressed(const CPetal* owner, const CEntity* entity)
{
    if (!owner || !entity || owner->m_target_release_timer <= game_config::entity_collision_epsilon) return false;
    return owner->m_target_release_ref.RefersTo(entity->GetHandle());
}

bool IsValidPetalEnemyTarget(const CPetal* owner, const CFlower* flower, const CEntity* entity)
{
    if (!owner || !flower || !entity) return false;
    if (!owner->SharesPlane(*entity) || !flower->SharesPlane(*entity)) return false;
    if (IsPetalTargetSuppressed(owner, entity)) return false;
    if (entity->IsMarkedForDes() || entity->IsDead() || !entity->CanCollide()) return false;
    if (entity == owner || entity == flower) return false;
    if (IsDiggingEntity(entity)) return false;
    if (dynamic_cast<const CPetal*>(entity)) return false;
    if (CheckTeam(entity->Team(), flower->Team())) return false;
    if ((entity->Team() == 0 || flower->Team() == 0) && ShareRootOwner(owner, entity)) return false;
    if (BlocksNullifiedInteraction(owner, entity)) return false;
    return dynamic_cast<const CMobBase*>(entity) != nullptr;
}

float GetEdgeDistance(const florrbt::Vector2f& center, const CEntity* entity)
{
    if (!entity) return std::numeric_limits<float>::max();
    return std::max(0.f, Distance(center, entity->Pos()) - entity->Radius());
}

bool IsTargetInRange(const florrbt::Vector2f& center, float range, const CEntity* entity)
{
    return entity && GetEdgeDistance(center, entity) <= range;
}

void SetPetalTarget(CPetal* owner, const CEntity* target)
{
    if (!owner) return;
    owner->m_target_ref = target ? target->GetHandle() : SEntityHandle{};
}

void ClearPetalTarget(CPetal* owner)
{
    SetPetalTarget(owner, nullptr);
    if (owner && owner->m_target_release_timer <= game_config::entity_collision_epsilon)
    {
        owner->m_target_release_ref = {};
    }
}

CEntity* GetCachedTarget(CPetal* owner, CFlower* flower, const florrbt::Vector2f& center, float range,
                                     const std::function<bool(const CEntity*)>& filter)
{
    if (!owner || !flower || !flower->GameWorld() || !owner->m_target_ref.IsValid()) return nullptr;

    CEntity* target = flower->GameWorld()->ResolveEntity(owner->m_target_ref);
    if (!target || !owner->SharesPlane(*target))
    {
        ClearPetalTarget(owner);
        return nullptr;
    }
    // 释放窗口保留最后目标身份，供接触效果使用。
    if (IsPetalTargetSuppressed(owner, target)) return nullptr;
    if (!filter(target) || !IsTargetInRange(center, range, target))
    {
        ClearPetalTarget(owner);
        return nullptr;
    }
    return target;
}

CEntity* FindClosestTarget(CPetal* owner, CFlower* flower, const florrbt::Vector2f& center, float range,
                                       const std::function<bool(const CEntity*)>& filter)
{
    if (!owner || !flower) return nullptr;

    CGameWorld* world = flower->GameWorld();
    if (!world) return nullptr;
    if (range <= 0.0f) return nullptr;

    return world->FindClosestEntityByEdge(center, range, [&](const CEntity* candidate) {
        return owner->SharesPlane(*candidate) && (!filter || filter(candidate));
    });
}

float GetEnemyTargetRange(const CPetal* owner, const CFlower* flower, bool include_final_bonus)
{
    if (!owner) return 0.f;

    // Pearl/Grapes 保持放置或直线发射玩法，不进入 Lentil 自动索敌和加速路径。
    if (owner->GetPetalType() == EPetalType::Pearl || owner->GetPetalType() == EPetalType::Grapes) return 0.f;

    float range = owner->Radius() + game_config::default_petal_attraction_range;
    if (include_final_bonus && flower && flower->GetFinalStats())
        range += flower->GetFinalStats()->petal_attraction_range;
    return range;
}

CEntity* FindTarget(CPetal* owner, CFlower* flower)
{
    if (!owner || !flower || !flower->GetFinalStats()) return nullptr;
    if (owner->GetPetalType() == EPetalType::Glass || owner->GetPetalType() == EPetalType::Pearl ||
        owner->GetPetalType() == EPetalType::Grapes)
    {
        ClearPetalTarget(owner);
        return nullptr;
    }

    float range = GetEnemyTargetRange(owner, flower, true);
    auto filter = [owner, flower](const CEntity* entity) -> bool {
        return IsValidPetalEnemyTarget(owner, flower, entity);
    };

    return FindClosestTarget(owner, flower, owner->Pos(), range, filter);
}

void SuppressPetalTarget(CPetal* owner, const CEntity* target)
{
    if (!owner || !target) return;
    SetPetalTarget(owner, target);
    owner->m_target_release_ref = target->GetHandle();
    owner->m_target_release_timer = std::max(0.f, game_config::default_petal_target_release_cooldown);
}

bool ReleasePetalTargetIfClose(CPetal* owner, const CEntity* target)
{
    if (!owner || !target) return false;
    const float release_distance = std::max(0.f, game_config::default_petal_target_release_distance);
    if (GetEdgeDistance(owner->Pos(), target) > release_distance) return false;
    SuppressPetalTarget(owner, target);
    return true;
}

florrbt::Vector2f GetSeekVelocity(const CPetal* owner, const CEntity* target, float velocity)
{
    if (!owner || !target || velocity <= 0.f) return {};

    florrbt::Vector2f delta = target->Pos() - owner->Pos();
    if (LengthSq(delta) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon) return {};

    float len = Length(delta);
    if (len <= game_config::entity_collision_epsilon) return {};

    return delta / len * velocity;
}

florrbt::Vector2f GetEntityVelocity(const CEntity* target)
{
    if (const auto* mob = dynamic_cast<const CMobBase*>(target)) return mob->m_vel;
    if (const auto* projectile = dynamic_cast<const CProjectile*>(target)) return projectile->m_vel;
    return { 0.f, 0.f };
}

void ResetAttractionMotion(CPetal* owner)
{
    if (!owner) return;
    owner->m_attraction_start_pos = {};
    owner->m_attraction_start_velocity = {};
    owner->m_attraction_elapsed = 0.f;
    owner->m_attraction_active = false;
}

void BeginAttractionMotion(CPetal* owner)
{
    if (!owner) return;
    owner->m_attraction_start_pos = owner->Pos();
    owner->m_attraction_start_velocity = owner->m_vel;
    owner->m_attraction_elapsed = 0.f;
    owner->m_attraction_active = true;
}

florrbt::Vector2f EvaluateAttractionCurve(const florrbt::Vector2f& start,
                                                  const florrbt::Vector2f& start_tangent,
                                                  const florrbt::Vector2f& end,
                                                  const florrbt::Vector2f& end_tangent, float progress)
{
    const float t = std::clamp(progress, 0.f, 1.f);
    const float t2 = t * t;
    const float t3 = t2 * t;
    const float start_weight = 2.f * t3 - 3.f * t2 + 1.f;
    const float start_tangent_weight = t3 - 2.f * t2 + t;
    const float end_weight = -2.f * t3 + 3.f * t2;
    const float end_tangent_weight = t3 - t2;
    return start * start_weight + start_tangent * start_tangent_weight + end * end_weight +
           end_tangent * end_tangent_weight;
}

void AdvanceAttractionMotion(CPetal* owner, const CEntity* target, float duration, float dt,
                                    bool restart)
{
    if (!owner || !target) return;
    if (restart || !owner->m_attraction_active) BeginAttractionMotion(owner);

    const float elapsed_dt = std::isfinite(dt) ? std::max(0.f, dt) : 0.f;
    const float safe_duration = std::max(game_config::entity_collision_epsilon, duration);
    if (elapsed_dt <= game_config::entity_collision_epsilon)
    {
        owner->m_vel = {};
        return;
    }

    const florrbt::Vector2f target_velocity = GetEntityVelocity(target);
    if (owner->m_attraction_elapsed >= safe_duration)
    {
        owner->m_vel = target_velocity + (target->Pos() - owner->Pos()) / elapsed_dt;
        return;
    }

    const float next_elapsed = std::min(safe_duration, owner->m_attraction_elapsed + elapsed_dt);
    const float remaining = std::max(0.f, safe_duration - owner->m_attraction_elapsed);
    const florrbt::Vector2f predicted_end = target->Pos() + target_velocity * remaining;
    const float momentum = std::max(0.f, game_config::default_healing_petal_target_arc_momentum);
    const florrbt::Vector2f start_tangent = owner->m_attraction_start_velocity * safe_duration * momentum;
    const florrbt::Vector2f end_tangent = target_velocity * safe_duration;
    const florrbt::Vector2f next_pos =
        EvaluateAttractionCurve(owner->m_attraction_start_pos, start_tangent, predicted_end, end_tangent,
                                next_elapsed / safe_duration);
    owner->m_vel = (next_pos - owner->Pos()) / elapsed_dt;
    owner->m_attraction_elapsed = next_elapsed;
}

float GetDefaultTargetRangeScale()
{
    const float base_range =
        std::max(game_config::entity_collision_epsilon, game_config::default_lentil_petal_attraction_range);
    return std::max(1.f, game_config::stats_default_flower_petal_attraction_range / base_range);
}

float GetMaximumTargetRangeScale()
{
    const float primordial_lentils =
        static_cast<float>(std::max(0, game_config::default_petal_target_max_primordial_lentils));
    return GetDefaultTargetRangeScale() + primordial_lentils * GetPetalValueLevel(ERarity::Primordial);
}

float GetTargetRangeScale(const CFlower* flower)
{
    const float base_range =
        std::max(game_config::entity_collision_epsilon, game_config::default_lentil_petal_attraction_range);
    float range_scale = GetDefaultTargetRangeScale();
    if (flower && flower->GetFinalStats()) range_scale = flower->GetFinalStats()->petal_attraction_range / base_range;
    return std::clamp(range_scale, GetDefaultTargetRangeScale(), GetMaximumTargetRangeScale());
}

float GetTargetAcceleration(const CFlower* flower,
                                     float multiplier,
                                     bool include_range_scale)
{
    float acceleration = game_config::default_acceleration;
    if (flower && flower->GetFinalStats())
        acceleration = std::max(acceleration, flower->GetFinalStats()->acceleration);

    const float range_scale = include_range_scale ? GetTargetRangeScale(flower) : 1.f;
    return acceleration * multiplier * range_scale * game_config::default_petal_target_acceleration_scale;
}

float GetLockedTargetAcceleration(const CFlower* flower,
                                           float multiplier,
                                           bool include_range_scale)
{
    return GetTargetAcceleration(flower, multiplier, include_range_scale) *
           game_config::default_petal_locked_target_acceleration_scale;
}

florrbt::Vector2f GetGlobalPullVelocity(CPetal* owner, CFlower* flower, float orbit_distance, float k, bool is_open)
{
    if (!owner || !flower) return {};

    std::optional<florrbt::Vector2f> global = GetGlobalOrbitPosition(owner, flower, orbit_distance, is_open);
    if (!global) return {};

    return (*global - owner->Pos()) * k * game_config::default_petal_target_orbit_tether;
}

florrbt::Vector2f GetTargetReturnVelocity(CPetal* owner, CFlower* flower, float orbit_distance, float k,
                                                 bool is_open)
{
    if (!owner || !flower) return {};

    const std::optional<florrbt::Vector2f> global = GetGlobalOrbitPosition(owner, flower, orbit_distance, is_open);
    if (!global) return {};

    const florrbt::Vector2f delta = *global - owner->Pos();
    const float distance = Length(delta);
    if (distance <= game_config::entity_collision_epsilon) return {};

    // 回归牵引随偏离轨道的距离增强，并限制单帧位移，避免目标加速长期抵消回归力。
    const float reference = std::max({ 1.f, std::max(0.f, orbit_distance), owner->Radius() });
    const float ratio = std::clamp(distance / reference, 0.f, 8.f);
    const float gain = 1.f + std::max(0.f, game_config::default_petal_target_return_distance_gain) * ratio * ratio;
    float speed = distance * std::max(0.f, k) * std::max(0.f, game_config::default_petal_target_orbit_tether) * gain;
    const float max_speed = std::max(0.f, game_config::default_petal_target_return_max_speed);
    if (max_speed > game_config::entity_collision_epsilon) speed = std::min(speed, max_speed);
    return delta / distance * speed;
}

florrbt::Vector2f ConstrainTargetVelocity(const CPetal* owner, const CFlower* flower, const CEntity* target,
                                                 float acceleration_multiplier, florrbt::Vector2f target_velocity,
                                                 florrbt::Vector2f global_pull_velocity, float dt)
{
    if (!owner || !target) return global_pull_velocity;

    const float target_speed = Length(target_velocity);
    if (target_speed > game_config::entity_collision_epsilon)
    {
        // 追踪速度限制在锁定目标加速度的 1 至 2 倍，不随吸引范围无界增长。
        const float base_velocity = GetLockedTargetAcceleration(flower, acceleration_multiplier, false);
        const float min_velocity = std::max(0.f, base_velocity);
        const float max_velocity = std::max(min_velocity, base_velocity * 2.f);
        target_velocity *= std::clamp(target_speed, min_velocity, max_velocity) / target_speed;
    }

    florrbt::Vector2f actual_velocity = target_velocity + global_pull_velocity;

    if (dt <= game_config::entity_collision_epsilon) return actual_velocity;

    const florrbt::Vector2f predicted_target = target->Pos() + GetEntityVelocity(target) * dt;
    const florrbt::Vector2f to_target = predicted_target - owner->Pos();
    const float distance = Length(to_target);
    if (distance <= game_config::entity_collision_epsilon) return GetEntityVelocity(target);

    const florrbt::Vector2f direction = to_target / distance;
    const float approach_speed = actual_velocity.x * direction.x + actual_velocity.y * direction.y;
    if (approach_speed <= 0.f) return actual_velocity;
    if (approach_speed * dt + game_config::entity_collision_epsilon < distance) return actual_velocity;

    target_velocity = direction * (distance / dt) - global_pull_velocity;
    return target_velocity + global_pull_velocity;
}

void MovePetalToOrbitAndAttract(CPetal* owner, CFlower* flower, float orbit_distance, float k, bool is_open,
                                     float dt, float acceleration_multiplier)
{
    CEntity* target = FindTarget(owner, flower);
    if (!owner || !target)
    {
        if (!owner || owner->m_target_release_timer <= game_config::entity_collision_epsilon)
            ClearPetalTarget(owner);
        MovePetalToOrbit(owner, flower, orbit_distance, k, is_open);
        return;
    }

    SetPetalTarget(owner, target);
    if (ReleasePetalTargetIfClose(owner, target))
    {
        owner->m_vel = GetTargetReturnVelocity(owner, flower, orbit_distance, k, is_open);
        return;
    }
    const florrbt::Vector2f target_velocity =
        GetSeekVelocity(owner, target, GetLockedTargetAcceleration(flower, acceleration_multiplier, true));
    const florrbt::Vector2f global_pull_velocity =
        GetTargetReturnVelocity(owner, flower, orbit_distance, k, is_open);
    owner->m_vel = ConstrainTargetVelocity(owner, flower, target, acceleration_multiplier, target_velocity,
                                                 global_pull_velocity, dt);
}

void MovePetalToOrbitPointAndAttract(CPetal* owner, CFlower* flower,
                                            const florrbt::Vector2f& orbit_point, float orbit_distance, float k,
                                            float dt, float acceleration_multiplier)
{
    if (!owner || !flower) return;

    auto return_velocity = [owner, &orbit_point, orbit_distance, k]() {
        const florrbt::Vector2f delta = orbit_point - owner->Pos();
        const float distance = Length(delta);
        if (distance <= game_config::entity_collision_epsilon) return florrbt::Vector2f{};
        const float reference = std::max({ 1.f, std::max(0.f, orbit_distance), owner->Radius() });
        const float ratio = std::clamp(distance / reference, 0.f, 8.f);
        const float gain =
            1.f + std::max(0.f, game_config::default_petal_target_return_distance_gain) * ratio * ratio;
        float speed = distance * std::max(0.f, k) *
                      std::max(0.f, game_config::default_petal_target_orbit_tether) * gain;
        const float max_speed = std::max(0.f, game_config::default_petal_target_return_max_speed);
        if (max_speed > game_config::entity_collision_epsilon) speed = std::min(speed, max_speed);
        return delta / distance * speed;
    };

    CEntity* target = FindTarget(owner, flower);
    if (!target)
    {
        if (owner->m_target_release_timer <= game_config::entity_collision_epsilon) ClearPetalTarget(owner);
        owner->m_vel = (orbit_point - owner->Pos()) * std::max(0.f, k) *
                       std::max(0.f, game_config::default_petal_follow_k_multiplier) *
                       std::max(0.f, game_config::default_petal_follow_multiplier);
        return;
    }

    SetPetalTarget(owner, target);
    if (ReleasePetalTargetIfClose(owner, target))
    {
        owner->m_vel = return_velocity();
        return;
    }

    const florrbt::Vector2f target_velocity =
        GetSeekVelocity(owner, target, GetLockedTargetAcceleration(flower, acceleration_multiplier, true));
    owner->m_vel = ConstrainTargetVelocity(owner, flower, target, acceleration_multiplier, target_velocity,
                                           return_velocity(), dt);
}
