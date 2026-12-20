#pragma once
#include "gameworld.h"
#include "chain.h"
#include "../../Engine/logger.h"
#include "../../Shared/config/values.h"
#include "../../Shared/circle_contact.h"
#include "../../Shared/petal_motion.h"
#include "../../Shared/spawn_dominance.h"
#include "../../Shared/luck_difficulty.h"
#include "controllers/melee_controller.h"
#include "controllers/pickup_controller.h"
#include "entities/drop.h"
#include "entities/expansion_mobs.h"
#include "entities/flower.h"
#include "entities/mob.h"
#include "entities/petals/petal.h"
#include "entities/petals/expansion_petals.h"
#include "entities/portal.h"
#include "entities/projectile.h"
#include "gamecontext.h"
#include "controllers/world_controller_factory.h"
#include "player.h"
#include "state_zone.h"
#include "states/states.h"
#include "systems/lightning_humidity.h"
#include "extensions/weather_view.h"
#include "extensions/extension_services.h"
#include "zone_mob_tools.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <stdexcept>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <limits>
#include <random>
#include <sstream>
#include <typeinfo>
#include <unordered_set>
#include <utility>

namespace gameworld_detail
{
inline constexpr float k_retire_sweep_interval = 0.5f;
inline constexpr int k_max_network_lightning_hops =
    static_cast<int>(std::numeric_limits<std::uint8_t>::max()) - 1;
struct crash_entity_snapshot
{
    const std::type_info* concrete_type = nullptr;
    int id = -1;
    std::uint64_t generation = 0;
    int team = 0;
    float health = 0.f;
    float radius = 0.f;
    florrbt::Vector2f pos = { 0.f, 0.f };
    bool marked_for_destroy = false;
    bool valid = false;
};
struct collision_crash_context
{
    crash_entity_snapshot entity;
    crash_entity_snapshot other;
    bool valid = false;
};
struct summon_owner_link
{
    SEntityHandle direct_owner_ref;
    SEntityHandle root_owner_ref;
};
struct collision_entity_view
{
    CEntity* entity = nullptr;
    CProjectile* projectile = nullptr;
    CPetal* petal = nullptr;
    CMissile* missile = nullptr;
    CPollenProjectile* pollen = nullptr;
    CTrapProjectile* trap = nullptr;
    CMobBase* mob = nullptr;
    CFlower* flower = nullptr;
    CDrop* drop = nullptr;
    mutable const CMobBase* interaction_mob = nullptr;
    mutable bool interaction_mob_resolved = false;

    bool IsWax() const { return petal && petal->GetPetalType() == EPetalType::Wax; }
    bool IsGlass() const
    {
        return petal && (petal->GetPetalType() == EPetalType::Glass ||
                         petal->GetPetalType() == ToPetalType(EModPetalType::PhantomGlass));
    }
    bool IsTrapperPetal() const { return petal && petal->GetPetalType() == EPetalType::Trapper; }
    float ProjectileDamage() const
    {
        if (missile) return missile->m_damage;
        return pollen ? pollen->m_damage : 0.f;
    }
    const CMobBase* InteractionMob() const
    {
        if (!interaction_mob_resolved)
        {
            interaction_mob = ResolveInteractionMob(entity);
            interaction_mob_resolved = true;
        }
        return interaction_mob;
    }
};
using active_tick_view = CActiveTickView;
using player_tick_view = CPlayerTickView;
struct collision_pair_context
{
    collision_entity_view lhs;
    collision_entity_view rhs;
    summon_owner_link lhs_summon;
    summon_owner_link rhs_summon;
    bool same_team = false;
    bool team_heal = false;

    bool HasWax() const { return lhs.IsWax() || rhs.IsWax(); }
    bool HasGlass() const { return lhs.IsGlass() || rhs.IsGlass(); }
    bool IsTrapPair() const { return lhs.trap && rhs.trap; }
};
extern thread_local collision_crash_context g_last_collision_crash_context;
collision_entity_view BuildCollisionEntityView(CEntity* entity);
EEntityTickMode EffectiveTickMode(const CEntity* entity);
bool SweptProjectileTouches(const CEntity& lhs, const CEntity& rhs);
bool TryMergeActiveTickViews(active_tick_view& base, const active_tick_view& incoming);
void AddActiveTickView(std::vector<active_tick_view>& views, active_tick_view view);
std::string WarpKey(std::string text);
bool RandomPointInTransferCheckpoint(const CGameWorld& world, const FlorrBtMap::Checkpoint& checkpoint,
                                     florrbt::Vector2f& out_pos);
florrbt::Vector2f PickDefaultTransferSpawnPosition(const CGameWorld& world);
summon_owner_link GetSummonOwnerLink(const collision_entity_view& entity);
bool HasSummonOwnerLink(const summon_owner_link& link);
bool IsPetalOwnedBy(const collision_entity_view& entity, const SEntityHandle& owner_ref);
bool IsProjectileOwnerCollision(const CProjectile* projectile, const CEntity* target);
bool IsSummonOwnerLink(const summon_owner_link& link, const collision_entity_view& other);
bool ShouldSkipSummonCollision(const collision_entity_view& lhs, const collision_entity_view& rhs,
                               const summon_owner_link& lhs_link, const summon_owner_link& rhs_link);
bool AreBothSummons(const summon_owner_link& lhs_link, const summon_owner_link& rhs_link);
bool IsSameRootOwnerSummonCollision(const summon_owner_link& lhs_link, const summon_owner_link& rhs_link);
void ConstrainContactDisplacement(CEntity& entity, florrbt::Vector2f before);
bool ResolveBodyContact(const collision_entity_view& lhs_view, const collision_entity_view& rhs_view,
                        float separation, float velocity_transfer = 1.f);
bool ApplyWeakOverlapCollision(const collision_entity_view& lhs_view, const collision_entity_view& rhs_view,
                               float push_multiplier);
crash_entity_snapshot CaptureEntityForCrash(const CEntity* entity);
void WriteEntityForCrash(std::ostream& output, const crash_entity_snapshot& entity);
void SetLastCollisionCrashContext(const CEntity* entity, const CEntity* other);
bool IsCarriedEntityPair(const collision_entity_view& lhs, const collision_entity_view& rhs);
void ResolveCarryConstraints(const std::vector<CEntity*>& entities);
void BuildActiveTickViews(CGameWorld& world, std::vector<active_tick_view>& views,
                          std::vector<player_tick_view>& player_views);
bool IsOwnedTrapTrapperPair(const collision_entity_view& lhs, const collision_entity_view& rhs);
bool IsFiredCarrotPetal(const CEntity* entity);
int CollisionDamageHitCount(const CPetal* source_petal, int base_hit_count);
int CollisionDamageHitCount(const CEntity* source, int base_hit_count);
int ScaleCollisionHitCount(int hit_count, int multiplier);
void DamageYggdrasilOnEnemyContact(CPetal* petal, CMobBase* mob);
bool IsHealPetalType(EPetalType type);
bool NeedsMedicRecovery(const CMobBase* mob);
bool IsRoseTeamHealCollision(const collision_entity_view& lhs, const collision_entity_view& rhs);
collision_pair_context BuildCollisionPairContext(CEntity* lhs, CEntity* rhs);
bool ShouldIgnorePhaseCollision(const collision_pair_context& pair);
bool ShouldIgnoreConstraintCollision(const collision_pair_context& pair);
bool ShouldIgnoreOwnershipCollision(const collision_pair_context& pair);
bool ShouldIgnoreFriendlyCollision(const collision_pair_context& pair);
bool ShouldResolveWeakSummonCollision(const collision_pair_context& pair);
bool CanResolvePhysicalCollision(const collision_pair_context& pair);
void ResolvePhysicalCollision(const collision_pair_context& pair);
bool CanResolveCollisionDamage(const collision_pair_context& pair);
florrbt::Vector2f WallPoint(const FlorrBtMap::Point& point);
float Dot(florrbt::Vector2f a, florrbt::Vector2f b);
float Cross(florrbt::Vector2f a, florrbt::Vector2f b);
florrbt::Vector2f NormalizeOrZero(florrbt::Vector2f value);
florrbt::Vector2f GetEntityVelocity(CEntity& entity);
void SetEntityVelocity(CEntity& entity, florrbt::Vector2f velocity);
bool ResolveWaxMobHardCollision(const collision_entity_view& lhs, const collision_entity_view& rhs);
bool BounceFiredCarrotFromEntity(CPetal* petal, const CEntity* target);
float EffectivePetalReload(const CPetal* petal);
int CalculatePetalHitCount(CPetal* petal, const CEntity* target, float dt);
bool UsesPetalPhysicalHitCompensation(const CPetal* petal);
int PhysicalHitCountForTick(const CEntity* attacker, const CEntity* target);
int CalculatePetalPhysicalHitCount(CPetal* petal, const CEntity* target, float dt);
void ApplyPhysicalDamageHits(CEntity* target, float damage, CEntity* attacker, int hit_count,
                             const CEntity* collision_source = nullptr);
float CalculatePetalContactDamage(CPetal* petal, CEntity* target);
void RefreshAttachedMissileTransforms(const std::vector<CEntity*>& entities);
void DealPetalContact(CPetal* petal, CEntity* target, float damage);
void ApplyPetalMobContact(CPetal* petal, CMobBase* mob, float dt);
void ApplyPetalPetalContact(CPetal* lhs, CPetal* rhs, float dt);
void ApplyContactDamageToMissile(CMissile* missile, const collision_entity_view& target, float dt);
bool ApplyAttachedMissileContact(CMissile* missile, const collision_entity_view& target, float dt);
bool ApplyFiredMissileContact(CMissile* missile, const collision_entity_view& target, float dt);
bool ApplyMissileHit(CMissile* missile, const collision_entity_view& target, float dt);
bool ApplyPollenHit(CPollenProjectile* pollen, const collision_entity_view& target);
bool CollisionPairAlive(const CEntity* lhs, const CEntity* rhs);
bool IsPetalMobContactPair(const CEntity* lhs, const CEntity* rhs);
bool CollisionPairUsableForPetalContact(const CEntity* lhs, const CEntity* rhs);
void ApplyBodyPoison(CMobBase* attacker, CFlower* attacker_flower, CMobBase* target);
void ResolveOverlappingEntityPair(CEntity* entity, CEntity* other, float dt, bool resolve_physical_collision,
                                  std::vector<std::pair<CMobBase*, CMobBase*>>* mob_contacts,
                                  bool allow_damage = true);
florrbt::Vector2f ClosestPointOnSegment(florrbt::Vector2f point, florrbt::Vector2f a, florrbt::Vector2f b);
bool SegmentIntersectsSegment(florrbt::Vector2f a, florrbt::Vector2f b, florrbt::Vector2f c, florrbt::Vector2f d);
float SegmentDistanceSq(florrbt::Vector2f a, florrbt::Vector2f b, florrbt::Vector2f c, florrbt::Vector2f d);
bool PointInWallPolygon(florrbt::Vector2f point, const FlorrBtMap::Wall& wall);
int WallSegmentCount(const FlorrBtMap::Wall& wall);
bool ExpandedWallBoundsMayTouch(const FlorrBtMap::Wall& wall, florrbt::Vector2f min_pos, florrbt::Vector2f max_pos, float padding);
bool SweptCircleHitsWall(florrbt::Vector2f start, florrbt::Vector2f end, float radius, const FlorrBtMap::Wall& wall);
int FindBlockingWallSegment(florrbt::Vector2f start, florrbt::Vector2f end, float radius, const FlorrBtMap::Wall& wall);
int FindClosestWallSegment(florrbt::Vector2f point, const FlorrBtMap::Wall& wall);
florrbt::Vector2f WallSegmentTangent(const FlorrBtMap::Wall& wall, int segment_index);
florrbt::Vector2f ProjectEntityVelocityAlongWall(CEntity& entity, const FlorrBtMap::Wall& wall, int segment_index);
florrbt::Vector2f ChooseWallNormal(const FlorrBtMap::Wall& wall, int segment_index, florrbt::Vector2f point,
                              florrbt::Vector2f motion = { 0.f, 0.f });
bool HandleFiredMissileWallHit(CEntity& entity, const FlorrBtMap::Wall& wall, int segment_index, florrbt::Vector2f start,
                               florrbt::Vector2f end);
bool HandleBumbleBeeWallHit(CEntity& entity, const FlorrBtMap::Wall& wall, int segment_index, florrbt::Vector2f start,
                            florrbt::Vector2f end);
bool PushEntityOutOfWall(CEntity& entity, const FlorrBtMap::Wall& wall);
float ChainDot(florrbt::Vector2f lhs, florrbt::Vector2f rhs);
florrbt::Vector2f* ChainVelocity(CEntity* entity);
float ChainInverseMass(const CEntity* entity);
double ChainPullMass(const CEntity* entity);
float ChainMassPullMultiplier(const CEntity* first, const CEntity* second);
const CMobBase* ResolveLightningPulseHolder(const CEntity& origin, const CEntity* owner);
float LightningSourcePulseMultiplier(const CEntity& origin, const CEntity* owner);
bool DefaultMagicLightningBoostFilter(const CEntity& entity);
float DefaultMagicLightningBoostReader(const CEntity& entity);
ERarity ResolveMagicLightningSourceRarity(const CEntity& origin, const CEntity* owner);
float MagicLightningBoostRarityScale(const CEntity& entity, ERarity rarity);
float LimitMagicLightningBoostToSourceRarity(const CEntity& target, float value, ERarity source_rarity);
florrbt::Vector2f RandomLightningPathPoint(const std::vector<florrbt::Vector2f>& points, float max_step);
}
