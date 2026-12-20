#pragma once
#include "../../../../Shared/config/values.h"
#include "../../../../Shared/math_types.h"
#include "../../../../Shared/magic_petal_data.h"
#include "../../../../Shared/petal_motion.h"
#include "../../controllers/melee_controller.h"
#include "../../state_zone.h"
#include "../../states/states.h"
#include "petal.h"
#include "petal_slot.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <optional>

SFlowerStats EmptyFlowerStats();

float GetPetalRarityScale(ERarity rarity);

float RoseMedicineScale(ERarity rarity);

int GetPetalLevel(ERarity rarity);

float GetPetalValueLevel(ERarity rarity);

float GetSpecialPetalLevel(ERarity rarity);

float TriBonusDamage(ERarity rarity);

float GetBaseOrbitRadius(const CPetal* owner, const CFlower* flower);

float GetOrbitReach(const CPetal* owner, const CFlower* flower, bool include_mode_offset);

float GetOrbitReach(const CFlower* flower, bool include_mode_offset);

float GetNeutralOrbitDistance(const CPetal* owner, const CFlower* flower);

float GetOrbitDistance(const CPetal* owner, const CFlower* flower);

florrbt::Vector2f GetOrbitCenter(const CPetal* owner, CFlower* flower);

float GetClosedClusterSpacing(const CPetal* owner);

float GetClosedClusterRadius(const CPetal* owner, int copies_in_group);

int GetPetalLayoutRank(const CPetal* owner, const CFlower* flower);

std::optional<florrbt::Vector2f> GetGlobalOrbitPosition(CPetal* owner, CFlower* flower, float orbit_distance,
                                                               bool is_open,
                                                               std::optional<float> rotation_override = std::nullopt,
                                                               std::optional<florrbt::Vector2f> center_override = std::nullopt);

std::optional<florrbt::Vector2f> GetProjectedOrbitPosition(CPetal* owner, CFlower* flower,
    float orbit_distance, bool is_open, float time_offset);


void MovePetalToOrbit(CPetal* owner, CFlower* flower, float orbit_distance, float k, bool is_open);

bool IsPetalTargetSuppressed(const CPetal* owner, const CEntity* entity);

bool IsValidPetalEnemyTarget(const CPetal* owner, const CFlower* flower, const CEntity* entity);

float GetEdgeDistance(const florrbt::Vector2f& center, const CEntity* entity);

bool IsTargetInRange(const florrbt::Vector2f& center, float range, const CEntity* entity);

void SetPetalTarget(CPetal* owner, const CEntity* target);

void ClearPetalTarget(CPetal* owner);

CEntity* GetCachedTarget(CPetal* owner, CFlower* flower, const florrbt::Vector2f& center, float range,
                                     const std::function<bool(const CEntity*)>& filter);

CEntity* FindClosestTarget(CPetal* owner, CFlower* flower, const florrbt::Vector2f& center, float range,
                                       const std::function<bool(const CEntity*)>& filter);

float GetEnemyTargetRange(const CPetal* owner, const CFlower* flower, bool include_final_bonus);

CEntity* FindTarget(CPetal* owner, CFlower* flower);

void SuppressPetalTarget(CPetal* owner, const CEntity* target);

bool ReleasePetalTargetIfClose(CPetal* owner, const CEntity* target);

florrbt::Vector2f GetSeekVelocity(const CPetal* owner, const CEntity* target, float velocity);

florrbt::Vector2f GetEntityVelocity(const CEntity* target);


void ResetAttractionMotion(CPetal* owner);

void BeginAttractionMotion(CPetal* owner);

florrbt::Vector2f EvaluateAttractionCurve(const florrbt::Vector2f& start,
                                                  const florrbt::Vector2f& start_tangent,
                                                  const florrbt::Vector2f& end,
                                                  const florrbt::Vector2f& end_tangent, float progress);

// 三次曲线保留出发时的轨道切向速度，完成后跟随目标；Yggdrasil 可继续对尸体引导。
void AdvanceAttractionMotion(CPetal* owner, const CEntity* target, float duration, float dt,
                                    bool restart);

float GetDefaultTargetRangeScale();

float GetMaximumTargetRangeScale();

float GetTargetRangeScale(const CFlower* flower);

float GetTargetAcceleration(const CFlower* flower,
                                     float multiplier = game_config::default_petal_target_acceleration_multiplier,
                                     bool include_range_scale = true);

float GetLockedTargetAcceleration(const CFlower* flower,
                                           float multiplier = game_config::default_petal_target_acceleration_multiplier,
                                           bool include_range_scale = true);

florrbt::Vector2f GetGlobalPullVelocity(CPetal* owner, CFlower* flower, float orbit_distance, float k, bool is_open);

florrbt::Vector2f GetTargetReturnVelocity(CPetal* owner, CFlower* flower, float orbit_distance, float k,
                                                 bool is_open);

florrbt::Vector2f ConstrainTargetVelocity(const CPetal* owner, const CFlower* flower, const CEntity* target,
                                                 float acceleration_multiplier, florrbt::Vector2f target_velocity,
                                                 florrbt::Vector2f global_pull_velocity, float dt);

void MovePetalToOrbitAndAttract(CPetal* owner, CFlower* flower, float orbit_distance, float k, bool is_open,
                                     float dt, float acceleration_multiplier = 1.f);

// 释放的辅助花瓣使用记忆中的轨道点，不再向槽位布局索取位置。
void MovePetalToOrbitPointAndAttract(CPetal* owner, CFlower* flower,
                                            const florrbt::Vector2f& orbit_point, float orbit_distance, float k,
                                            float dt, float acceleration_multiplier = 1.f);
