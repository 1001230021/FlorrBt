#include "melee_controller_internal.h"

namespace melee_controller_detail
{
thread_local melee_scan_scratch g_melee_scan_scratch;

florrbt::Vector2f NormalizeOrZero(florrbt::Vector2f value)
{
    if (!std::isfinite(value.x) || !std::isfinite(value.y)) return { 0.f, 0.f };
    const float length = Length(value);
    if (!std::isfinite(length) || length <= game_config::entity_collision_epsilon) return { 0.f, 0.f };
    return value / length;
}

float FiniteOr(float value, float fallback)
{
    return std::isfinite(value) ? value : fallback;
}

float FiniteNonNegative(float value, float fallback)
{
    return std::isfinite(value) ? std::max(0.f, value) : fallback;
}

float DotProduct(florrbt::Vector2f lhs, florrbt::Vector2f rhs)
{ return lhs.x * rhs.x + lhs.y * rhs.y; }

float TargetEdgeDistanceSq(const CEntity* source, const CEntity* target)
{
    if (!source || !target) return std::numeric_limits<float>::max();
    float center_distance = Distance(source->Pos(), target->Pos());
    float edge_distance =
        std::max(0.f, center_distance - std::max(0.f, source->Radius()) - std::max(0.f, target->Radius()));
    return edge_distance * edge_distance;
}

float TargetSearchQueryRange(CMobBase* mob, float edge_range)
{
    if (!mob) return edge_range;
    if (edge_range == unlimited_target_search_range) return unlimited_target_search_range;
    float max_target_radius = std::max(game_config::default_flower_radius,
                                       game_config::mob_queen_ant_radius *
                                           game_config::GetMobRadiusScaleForLevel(GetLevel(ERarity::Primordial)));
    return edge_range + std::max(0.f, mob->Radius()) + max_target_radius;
}

float EffectiveTargetSearchRange(const CMobBase* mob, float configured_range)
{
    // 黄蜂的 horizon 表示弹药射程，不作为 AI 视野上限；全域索敌遍历实体，避免扫描巨量空网格。
    return mob && mob->GetMobType() == EMobType::Hornet ? unlimited_target_search_range : configured_range;
}

float HornetMissileSpeed(ERarity rarity)
{
    int level = GetLevel(rarity);
    return game_config::mob_hornet_missile_speed *
           (1.f + game_config::mob_hornet_missile_speed_level_step * static_cast<float>(level));
}

float ComputeHornetSkill2OrbitRadius(const CMobBase& mob)
{
    return std::max(mob.Radius() * game_config::mob_hornet_skill2_orbit_radius_multiplier,
                    game_config::entity_collision_epsilon);
}

float HornetSkill2AngularSpeed(float speed, float orbit_radius)
{
    float angular_speed = speed / std::max(game_config::entity_collision_epsilon, orbit_radius);
    if (game_config::mob_hornet_skill2_max_duration > game_config::entity_collision_epsilon)
    {
        float capped_speed = game_config::pi * game_config::mob_hornet_skill2_arc_pi_multiplier /
                             game_config::mob_hornet_skill2_max_duration;
        angular_speed = std::max(angular_speed, capped_speed);
    }
    return angular_speed;
}

int TargetScanIntervalTicks()
{ return std::max(1, game_config::melee_target_scan_ticks); }

bool ShouldRunEntityTargetScan(int& cooldown, const CEntity* entity, int interval)
{
    interval = std::max(1, interval);
    if (interval <= 1)
    {
        cooldown = 0;
        return true;
    }

    if (cooldown < 0) cooldown = entity ? std::max(0, entity->Id()) % interval : 0;

    if (cooldown > 0)
    {
        --cooldown;
        return false;
    }

    cooldown = interval - 1;
    return true;
}

bool ShouldRunEntityTargetScan(int& cooldown, const CEntity* entity)
{
    return ShouldRunEntityTargetScan(cooldown, entity, TargetScanIntervalTicks());
}

void AddMeleeTargetCandidate(std::vector<melee_target_candidate>& candidates, CEntity* target, float dist_sq,
                             size_t candidate_limit)
{
    if (!target || candidate_limit == 0) return;

    auto insertion = std::lower_bound(
        candidates.begin(), candidates.end(), dist_sq,
        [](const melee_target_candidate& candidate, float distance) { return candidate.dist_sq < distance; });
    if (candidates.size() >= candidate_limit && insertion == candidates.end()) return;
    candidates.insert(insertion, { dist_sq, target });
    if (candidates.size() > candidate_limit) candidates.pop_back();
}

CEntity* FirstVisibleMeleeTarget(CMobBase* mob, const std::vector<melee_target_candidate>& candidates)
{
    for (const melee_target_candidate& candidate : candidates)
    {
        if (!IsMeleeTargetBlockedByWall(mob, candidate.target)) return candidate.target;
    }
    return nullptr;
}

bool IsInvalidMeleeTarget(const CMobBase* mob, const CEntity* target, SEntityHandle ignored_ref,
                          SEntityHandle ignored_owner_ref)
{
    if (!mob || !target) return true;
    if (!mob->GameWorld() || !mob->SharesPlane(*target)) return true;
    if (target->IsMarkedForDes() || target->IsDead() || !target->CanCollide()) return true;
    if (IsDiggingEntity(target)) return true;
    if (target == mob) return true;
    if (ignored_ref.RefersTo(target->GetHandle()) || ignored_owner_ref.RefersTo(target->GetHandle())) return true;
    const auto* target_mob = dynamic_cast<const CMobBase*>(target);
    if (target_mob && target_mob->GetMobType() == EMobType::Ghost &&
        !CanPerceiveGhost(mob, target_mob->GetRarity())) return true;
    if (mob->GetMobType() == EMobType::Bee && target_mob && target_mob->GetMobType() == EMobType::AntHole)
        return true;
    if (CheckTeam(target->Team(), mob->Team())) return true;
    if ((target->Team() == 0 || mob->Team() == 0) && ShareRootOwner(mob, target)) return true;
    if (BlocksNullifiedInteraction(mob, target)) return true;
    if (dynamic_cast<const CProjectile*>(target)) return true;
    return false;
}

bool IsValidHoneyTarget(const CMobBase* mob, const CEntity* target, SEntityHandle ignored_ref,
                        SEntityHandle ignored_owner_ref)
{
    if (!mob || !target) return false;
    if (!mob->GameWorld() || !mob->SharesPlane(*target)) return false;
    if (target->IsMarkedForDes() || target->IsDead() || !target->CanCollide()) return false;
    if (IsDiggingEntity(target)) return false;
    if (target == mob) return false;
    if (ignored_ref.RefersTo(target->GetHandle()) || ignored_owner_ref.RefersTo(target->GetHandle())) return false;
    if (CheckTeam(target->Team(), mob->Team())) return false;
    if ((target->Team() == 0 || mob->Team() == 0) && ShareRootOwner(mob, target)) return false;
    if (BlocksNullifiedInteraction(mob, target)) return false;

    auto* petal = dynamic_cast<const CPetal*>(target);
    if (!petal || petal->GetPetalType() != EPetalType::Honey) return false;

    int honey_level = std::max(GetLevel(ERarity::Common), GetLevel(petal->GetRarity()));
    int max_attracted_level = std::max(GetLevel(ERarity::Common), honey_level - 1);
    return GetLevel(mob->GetRarity()) <= max_attracted_level;
}

bool IsMeleeTargetBlockedByWall(CMobBase* mob, const CEntity* target)
{
    if (!mob || !target || !mob->GameWorld()) return false;
    if (!mob->SharesPlane(*target)) return true;
    if (IsDiggingEntity(target)) return true;
    if (mob->Plane() == EWorldPlane::Pallid) return false;
    return mob->GameWorld()->SegmentBlockedByWall(mob->Pos(), target->Pos());
}

bool IsUnavailableMeleeTarget(CMobBase* mob, const CEntity* target, SEntityHandle ignored_ref,
                              SEntityHandle ignored_owner_ref)
{
    if (IsValidHoneyTarget(mob, target, ignored_ref, ignored_owner_ref)) return IsMeleeTargetBlockedByWall(mob, target);
    return IsInvalidMeleeTarget(mob, target, ignored_ref, ignored_owner_ref) || IsMeleeTargetBlockedByWall(mob, target);
}

bool IsCurrentMeleeTargetUnavailable(CMobBase* mob, const CEntity* target, float search_range, float dt,
                                     float& los_check_timer, SEntityHandle ignored_ref,
                                     SEntityHandle ignored_owner_ref,
                                     bool allow_detection_expansion)
{
    if (!mob || !target || !mob->GameWorld() || !mob->SharesPlane(*target)) return true;
    if (IsDiggingEntity(target)) return true;

    const bool valid_honey = IsValidHoneyTarget(mob, target, ignored_ref, ignored_owner_ref);
    const bool unlimited_search = search_range == unlimited_target_search_range;
    float retention_range = std::max(0.f, search_range);
    if (valid_honey)
    {
        retention_range = std::max(retention_range, game_config::default_honey_attract_range);
    } else if (allow_detection_expansion)
    {
        if (auto* flower = dynamic_cast<const CFlower*>(target))
        {
            // 隐蔽只限制新索敌，不缩短已有目标的保留距离。
            retention_range *= std::max(1.f, flower->m_final_stats.detection_multiplier);
            retention_range += std::max(0.f, flower->m_final_stats.detection_range_bonus);
        }
    }
    if (!unlimited_search && TargetEdgeDistanceSq(mob, target) > retention_range * retention_range) return true;

    if (valid_honey)
    {
        los_check_timer += dt;
        if (los_check_timer < game_config::melee_target_los_recheck_interval) return false;
        los_check_timer = 0.f;
        return IsMeleeTargetBlockedByWall(mob, target);
    }

    if (IsInvalidMeleeTarget(mob, target, ignored_ref, ignored_owner_ref)) return true;

    los_check_timer += dt;
    if (los_check_timer < game_config::melee_target_los_recheck_interval) return false;
    los_check_timer = 0.f;
    return IsMeleeTargetBlockedByWall(mob, target);
}

CEntity* FindClosestHoneyTarget(CMobBase* mob, float search_range, SEntityHandle ignored_ref,
                                SEntityHandle ignored_owner_ref)
{
    if (!mob || !mob->GameWorld()) return nullptr;
    if (search_range <= 0.f) return nullptr;

    float search_range_sq = search_range * search_range;
    float query_range = TargetSearchQueryRange(mob, search_range);
    const size_t candidate_limit = std::max<size_t>(1, game_config::melee_target_los_candidate_limit);
    auto& candidates = g_melee_scan_scratch.honey_candidates;
    candidates.clear();
    candidates.reserve(candidate_limit);
    mob->GameWorld()->GetSpatialGrid().ForEachInRange(mob->Pos(), query_range, [&](CEntity* candidate) {
        if (!mob->SharesPlane(*candidate)) return;
        if (!IsValidHoneyTarget(mob, candidate, ignored_ref, ignored_owner_ref)) return;
        float dist_sq = TargetEdgeDistanceSq(mob, candidate);
        if (dist_sq > search_range_sq) return;
        AddMeleeTargetCandidate(candidates, candidate, dist_sq, candidate_limit);
    });
    return FirstVisibleMeleeTarget(mob, candidates);
}

// 灯泡照亮的花朵可扩大中立生物的目标范围；扩大查询后仍逐花验证，普通花朵不能因此进入目标列表。
CEntity* FindClosestBulbTarget(CMobBase* mob, float search_range, SEntityHandle ignored_ref,
                               SEntityHandle ignored_owner_ref)
{
    if (!mob || !mob->GameWorld()) return nullptr;
    if (search_range <= 0.f) return nullptr;

    const float max_bulb_bonus =
        game_config::default_bulb_detect_radius +
        game_config::default_bulb_detect_radius_step * static_cast<float>(GetLevel(ERarity::Primordial) - 1);
    const float query_range = TargetSearchQueryRange(mob, search_range + max_bulb_bonus);
    const size_t candidate_limit = std::max<size_t>(1, game_config::melee_target_los_candidate_limit);
    auto& candidates = g_melee_scan_scratch.target_candidates;
    candidates.clear();
    candidates.reserve(candidate_limit);
    mob->GameWorld()->GetSpatialGrid().ForEachInRange(mob->Pos(), query_range, [&](CEntity* candidate) {
        if (!mob->SharesPlane(*candidate)) return;
        if (!candidate || candidate->IsMarkedForDes() || candidate->IsDead() || !candidate->CanCollide()) return;
        if (ignored_ref.RefersTo(candidate->GetHandle()) || ignored_owner_ref.RefersTo(candidate->GetHandle())) return;
        if (CheckTeam(candidate->Team(), mob->Team())) return;
        if ((candidate->Team() == 0 || mob->Team() == 0) && ShareRootOwner(mob, candidate)) return;
        if (BlocksNullifiedInteraction(mob, candidate)) return;
        const auto* flower = dynamic_cast<const CFlower*>(candidate);
        if (!flower || !flower->GetFinalStats()) return;
        const float bonus = std::max(0.f, flower->GetFinalStats()->detection_range_bonus);
        if (bonus <= 0.f) return;
        const float range = std::max(0.f, search_range) + bonus;
        const float dist_sq = TargetEdgeDistanceSq(mob, candidate);
        if (dist_sq > range * range) return;
        AddMeleeTargetCandidate(candidates, candidate, dist_sq, candidate_limit);
    });
    return FirstVisibleMeleeTarget(mob, candidates);
}

CEntity* FindClosestMeleeTarget(CMobBase* mob, float search_range, SEntityHandle ignored_ref,
                                SEntityHandle ignored_owner_ref)
{
    return FindClosestMeleeTarget(mob, search_range, ignored_ref, ignored_owner_ref,
                                  [](const CEntity*) { return false; });
}

float NormalizeAimAngle(float angle)
{
    const float full_turn = 2.f * game_config::pi;
    while (angle < -game_config::pi) angle += full_turn;
    while (angle >= game_config::pi) angle -= full_turn;
    return angle;
}

float ScoreHornetAimDirection(CMobBase* mob, florrbt::Vector2f direction, float missile_radius, float max_range,
                              const std::vector<hornet_aim_target>& targets)
{
    if (!mob || !mob->GameWorld()) return 0.f;

    float score = 0.f;
    for (const hornet_aim_target& target : targets)
    {
        const float along = DotProduct(target.relative, direction);
        const float travel = std::clamp(along, 0.f, max_range);
        const florrbt::Vector2f offset = target.relative - direction * travel;
        if (LengthSq(offset) > target.hit_radius * target.hit_radius) continue;

        const florrbt::Vector2f end = mob->Pos() + direction * travel;
        if (travel > game_config::entity_collision_epsilon &&
            mob->GameWorld()->SweptCircleBlockedByWall(mob->Pos(), end, missile_radius))
            continue;
        score += target.weight;
    }
    return score;
}

bool FindBestHornetAimDirection(CMobBase* mob, float missile_radius, float missile_speed, float lifetime,
                                florrbt::Vector2f& result)
{
    if (!mob || !mob->GameWorld()) return false;
    const float max_range = std::max(0.f, missile_speed) * std::max(0.f, lifetime);
    if (max_range <= game_config::entity_collision_epsilon) return false;

    auto& targets = g_melee_scan_scratch.hornet_aim_targets;
    auto& events = g_melee_scan_scratch.hornet_aim_events;
    auto& aim_candidates = g_melee_scan_scratch.hornet_aim_candidates;
    targets.clear();
    events.clear();
    aim_candidates.clear();

    float initial_score = 0.f;
    const float query_range = max_range + std::max(0.f, missile_radius);
    mob->GameWorld()->ForEachEntityInEdgeRange(mob->Pos(), query_range, [&](CEntity* candidate) {
        if (!candidate || !candidate->IsEntityType(EEntityType::Mob)) return;
        if (IsInvalidMeleeTarget(mob, candidate)) return;

        const florrbt::Vector2f relative = candidate->Pos() - mob->Pos();
        const float distance_sq = LengthSq(relative);
        const float distance = std::sqrt(std::max(0.f, distance_sq));
        const float hit_radius = std::max(0.f, missile_radius) + std::max(0.f, candidate->Radius());
        if (distance > max_range + hit_radius) return;

        const float first_contact_distance = std::max(0.f, distance - hit_radius);
        const float distance_ratio = std::clamp(first_contact_distance / max_range, 0.f, 1.f);
        const float weight = std::sqrt(std::max(0.f, 1.f - distance_ratio * distance_ratio));
        if (weight <= game_config::entity_collision_epsilon) return;
        targets.push_back({ relative, hit_radius, weight });

        if (distance <= hit_radius)
        {
            initial_score += weight;
            return;
        }

        float half_angle = 0.f;
        if (distance <= max_range)
        {
            half_angle = std::asin(std::clamp(hit_radius / distance, 0.f, 1.f));
        } else
        {
            const float cosine =
                (distance_sq + max_range * max_range - hit_radius * hit_radius) /
                std::max(game_config::entity_collision_epsilon, 2.f * distance * max_range);
            half_angle = std::acos(std::clamp(cosine, -1.f, 1.f));
        }

        const float center = std::atan2(relative.y, relative.x);
        const float start = NormalizeAimAngle(center - half_angle);
        const float end = NormalizeAimAngle(center + half_angle);
        if (start <= end)
        {
            events.push_back({ start, weight });
            events.push_back({ end, -weight });
        } else
        {
            initial_score += weight;
            events.push_back({ end, -weight });
            events.push_back({ start, weight });
        }
    });
    if (targets.empty()) return false;

    std::sort(events.begin(), events.end(), [](const hornet_aim_event& lhs, const hornet_aim_event& rhs) {
        return lhs.angle < rhs.angle;
    });

    float score = initial_score;
    float previous_angle = -game_config::pi;
    size_t event_index = 0;
    while (event_index < events.size())
    {
        const float event_angle = events[event_index].angle;
        if (event_angle - previous_angle > game_config::entity_collision_epsilon)
            aim_candidates.push_back({ (previous_angle + event_angle) * 0.5f, score });

        float delta = 0.f;
        while (event_index < events.size() &&
               std::abs(events[event_index].angle - event_angle) <= game_config::entity_collision_epsilon)
        {
            delta += events[event_index].delta;
            ++event_index;
        }
        score += delta;
        previous_angle = event_angle;
    }
    if (game_config::pi - previous_angle > game_config::entity_collision_epsilon)
        aim_candidates.push_back({ (previous_angle + game_config::pi) * 0.5f, score });
    if (aim_candidates.empty())
        aim_candidates.push_back({ mob->HasFacing() ? mob->FacingAngle() : 0.f, initial_score });

    std::sort(aim_candidates.begin(), aim_candidates.end(), [](const hornet_aim_candidate& lhs,
                                                               const hornet_aim_candidate& rhs) {
        return lhs.upper_score > rhs.upper_score;
    });

    const int candidate_limit = std::max(1, game_config::mob_hornet_aim_candidate_limit);
    float best_score = 0.f;
    int checked = 0;
    for (const hornet_aim_candidate& candidate : aim_candidates)
    {
        if (checked >= candidate_limit || candidate.upper_score <= best_score) break;
        ++checked;
        const florrbt::Vector2f direction = { std::cos(candidate.angle), std::sin(candidate.angle) };
        const float exact_score = ScoreHornetAimDirection(mob, direction, missile_radius, max_range, targets);
        if (exact_score <= best_score) continue;
        best_score = exact_score;
        result = direction;
    }
    return best_score > game_config::entity_collision_epsilon;
}

void FaceTarget(CMobBase* mob, const CEntity* target)
{
    if (!mob || !target) return;
    if (mob->IsFacingLocked()) return;
    florrbt::Vector2f delta = target->Pos() - mob->Pos();
    if (LengthSq(delta) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon) return;
    mob->FacingAngle() = std::atan2(delta.y, delta.x);
    mob->HasFacing() = true;
}

} // namespace melee_controller_detail
