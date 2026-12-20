#pragma once
#include "../../../Shared/mob_skill_rules.h"
#include "../entities/expansion_mobs.h"
#include "melee_controller.h"
#include "ranged_motion.h"
#include "../../../Shared/circle_contact.h"
#include "../../../Shared/config/values.h"
#include "../../HotReload/snapshot_archive.h"
#include "../entities/mob.h"
#include "../entities/petals/petal.h"
#include "../entities/projectile.h"
#include "../gameworld.h"
#include "../gamecontext.h"
#include "../state_zone.h"
#include "../states/states.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <random>
#include <utility>
#include <vector>

namespace melee_controller_detail
{
struct melee_target_candidate
{
    float dist_sq = std::numeric_limits<float>::max();
    CEntity* target = nullptr;
};
struct hornet_aim_target
{
    florrbt::Vector2f relative = { 0.f, 0.f };
    float hit_radius = 0.f;
    float weight = 0.f;
};
struct hornet_aim_event
{
    float angle = 0.f;
    float delta = 0.f;
};
struct hornet_aim_candidate
{
    float angle = 0.f;
    float upper_score = 0.f;
};
struct melee_scan_scratch
{
    std::vector<melee_target_candidate> honey_candidates;
    std::vector<melee_target_candidate> target_candidates;
    std::vector<hornet_aim_target> hornet_aim_targets;
    std::vector<hornet_aim_event> hornet_aim_events;
    std::vector<hornet_aim_candidate> hornet_aim_candidates;
};
inline constexpr float mecha_flower_orbit_exit_hysteresis_radius_multiplier = 0.25f;
inline constexpr float unlimited_target_search_range = -1.f;
struct overmind_ban_profile
{
    float interval = 0.f;
    float duration = 0.f;
};
extern thread_local melee_scan_scratch g_melee_scan_scratch;
florrbt::Vector2f NormalizeOrZero(florrbt::Vector2f value);
float FiniteOr(float value, float fallback);
float FiniteNonNegative(float value, float fallback = 0.f);
float DotProduct(florrbt::Vector2f lhs, florrbt::Vector2f rhs);
float TargetEdgeDistanceSq(const CEntity* source, const CEntity* target);
float TargetSearchQueryRange(CMobBase* mob, float edge_range);
float EffectiveTargetSearchRange(const CMobBase* mob, float configured_range);
float HornetMissileSpeed(ERarity rarity);
float ComputeHornetSkill2OrbitRadius(const CMobBase& mob);
float HornetSkill2AngularSpeed(float speed, float orbit_radius);
int TargetScanIntervalTicks();
bool ShouldRunEntityTargetScan(int& cooldown, const CEntity* entity, int interval);
bool ShouldRunEntityTargetScan(int& cooldown, const CEntity* entity);
void AddMeleeTargetCandidate(std::vector<melee_target_candidate>& candidates, CEntity* target, float dist_sq,
                             size_t candidate_limit);
CEntity* FirstVisibleMeleeTarget(CMobBase* mob, const std::vector<melee_target_candidate>& candidates);
bool IsInvalidMeleeTarget(const CMobBase* mob, const CEntity* target, SEntityHandle ignored_ref = {},
                          SEntityHandle ignored_owner_ref = {});
bool IsValidHoneyTarget(const CMobBase* mob, const CEntity* target, SEntityHandle ignored_ref = {},
                        SEntityHandle ignored_owner_ref = {});
bool IsMeleeTargetBlockedByWall(CMobBase* mob, const CEntity* target);
bool IsUnavailableMeleeTarget(CMobBase* mob, const CEntity* target, SEntityHandle ignored_ref = {},
                              SEntityHandle ignored_owner_ref = {});
bool IsCurrentMeleeTargetUnavailable(CMobBase* mob, const CEntity* target, float search_range, float dt,
                                     float& los_check_timer, SEntityHandle ignored_ref = {},
                                     SEntityHandle ignored_owner_ref = {},
                                     bool allow_detection_expansion = true);
CEntity* FindClosestHoneyTarget(CMobBase* mob, float search_range, SEntityHandle ignored_ref = {},
                                SEntityHandle ignored_owner_ref = {});
CEntity* FindClosestBulbTarget(CMobBase* mob, float search_range, SEntityHandle ignored_ref = {},
                               SEntityHandle ignored_owner_ref = {});
CEntity* FindClosestMeleeTarget(CMobBase* mob, float search_range, SEntityHandle ignored_ref = {},
                                SEntityHandle ignored_owner_ref = {});
float NormalizeAimAngle(float angle);
float ScoreHornetAimDirection(CMobBase* mob, florrbt::Vector2f direction, float missile_radius, float max_range,
                              const std::vector<hornet_aim_target>& targets);
bool FindBestHornetAimDirection(CMobBase* mob, float missile_radius, float missile_speed, float lifetime,
                                florrbt::Vector2f& result);
void FaceTarget(CMobBase* mob, const CEntity* target);
overmind_ban_profile OvermindBanProfile(ERarity rarity);
template <typename TVisitor> void ForEachTargetSearchEntity(CMobBase* mob, float query_range, TVisitor&& visitor)
{
    if (!mob || !mob->GameWorld()) return;
    if (query_range == unlimited_target_search_range)
    {
        mob->GameWorld()->ForEachEntity(std::forward<TVisitor>(visitor));
        return;
    }
    mob->GameWorld()->GetSpatialGrid().ForEachInRange(mob->Pos(), query_range,
                                                       std::forward<TVisitor>(visitor));
}
template <typename TAdditionalTargetFilter>
CEntity* FindClosestMeleeTarget(CMobBase* mob, float search_range, SEntityHandle ignored_ref,
                                SEntityHandle ignored_owner_ref,
                                TAdditionalTargetFilter&& additional_target_filter)
{
    const bool unlimited_search = search_range == unlimited_target_search_range;
    if (!mob || !mob->GameWorld() || (!unlimited_search && search_range <= 0.f)) return nullptr;

    const float search_range_sq = unlimited_search ? std::numeric_limits<float>::max() : search_range * search_range;
    float query_range = TargetSearchQueryRange(mob, search_range);
    const size_t candidate_limit = std::max<size_t>(1, game_config::melee_target_los_candidate_limit);
    auto& honey_candidates = g_melee_scan_scratch.honey_candidates;
    auto& target_candidates = g_melee_scan_scratch.target_candidates;
    honey_candidates.clear();
    target_candidates.clear();
    honey_candidates.reserve(candidate_limit);
    target_candidates.reserve(candidate_limit);
    ForEachTargetSearchEntity(mob, query_range, [&](CEntity* candidate) {
        float dist_sq = TargetEdgeDistanceSq(mob, candidate);
        if (!unlimited_search && dist_sq > search_range_sq) return;

        if (IsValidHoneyTarget(mob, candidate, ignored_ref, ignored_owner_ref))
        {
            // 黄蜂即使全域索敌，也只在正常范围内受 Honey 吸引；专用扫描可覆盖当前目标。
            if (unlimited_search)
            {
                const float honey_range = std::max(0.f, game_config::default_honey_attract_range);
                if (dist_sq > honey_range * honey_range) return;
            }
            AddMeleeTargetCandidate(honey_candidates, candidate, dist_sq, candidate_limit);
            return;
        }

        if (additional_target_filter(candidate))
        {
            AddMeleeTargetCandidate(target_candidates, candidate, dist_sq, candidate_limit);
            return;
        }

        if (IsInvalidMeleeTarget(mob, candidate, ignored_ref, ignored_owner_ref)) return;

        if (unlimited_search)
        {
            AddMeleeTargetCandidate(target_candidates, candidate, dist_sq, candidate_limit);
            return;
        }

        float detection_multiplier = 1.f;
        if (auto* flower = dynamic_cast<const CFlower*>(candidate))
            detection_multiplier = flower->m_final_stats.detection_multiplier;
        float range = search_range * detection_multiplier;
        if (auto* flower = dynamic_cast<const CFlower*>(candidate))
            range += std::max(0.f, flower->m_final_stats.detection_range_bonus);
        if (dist_sq > range * range) return;

        AddMeleeTargetCandidate(target_candidates, candidate, dist_sq, candidate_limit);
    });
    if (CEntity* honey = FirstVisibleMeleeTarget(mob, honey_candidates)) return honey;
    return FirstVisibleMeleeTarget(mob, target_candidates);
}
}
