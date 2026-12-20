#include "gameworld_internal.h"
#include "../../Engine/map_geometry.h"

using namespace gameworld_detail;

namespace gameworld_detail
{
thread_local collision_crash_context g_last_collision_crash_context;

collision_entity_view BuildCollisionEntityView(CEntity* entity)
{
    collision_entity_view view;
    view.entity = entity;
    if (!entity) return view;

    switch (entity->GetEntityType())
    {
    case EEntityType::Projectile:
        view.projectile = static_cast<CProjectile*>(entity);
        switch (entity->GetProjectileType())
        {
        case EProjectileType::Petal:
            view.petal = static_cast<CPetal*>(entity);
            break;
        case EProjectileType::Missile:
            view.missile = static_cast<CMissile*>(entity);
            break;
        case EProjectileType::Pollen:
            view.pollen = static_cast<CPollenProjectile*>(entity);
            break;
        case EProjectileType::Trap:
            view.pollen = static_cast<CPollenProjectile*>(entity);
            view.trap = static_cast<CTrapProjectile*>(entity);
            break;
        default:
            break;
        }
        return view;
    case EEntityType::Mob:
        view.mob = static_cast<CMobBase*>(entity);
        view.flower = dynamic_cast<CFlower*>(view.mob);
        break;
    case EEntityType::Drop:
        view.drop = static_cast<CDrop*>(entity);
        break;
    default:
        break;
    }
    return view;
}

EEntityTickMode EffectiveTickMode(const CEntity* entity)
{
    if (!entity) return EEntityTickMode::Default;
    if (entity->IsEntityType(EEntityType::Mob))
    {
        const ERarity rarity = static_cast<const CMobBase*>(entity)->GetRarity();
        if (rarity == ERarity::Eternal || rarity == ERarity::Unique || rarity == ERarity::Primordial)
            return EEntityTickMode::Always;
    }
    if (entity->IsProjectileType(EProjectileType::Missile) || entity->IsProjectileType(EProjectileType::Pollen) ||
        entity->IsProjectileType(EProjectileType::Trap))
    {
        const auto* projectile = static_cast<const CProjectile*>(entity);
        const CEntity* owner = projectile->GetOwner();
        if (owner && owner->IsEntityType(EEntityType::Mob))
        {
            const ERarity rarity = static_cast<const CMobBase*>(owner)->GetRarity();
            if (rarity == ERarity::Eternal || rarity == ERarity::Unique || rarity == ERarity::Primordial)
                return EEntityTickMode::Always;
        }
    }
    return entity->TickMode();
}

// 高速投射物可能一帧越过整个目标；按相对运动线段与合并半径检测扫掠命中。
bool SweptProjectileTouches(const CEntity& lhs, const CEntity& rhs)
{
    if (!dynamic_cast<const CProjectile*>(&lhs) && !dynamic_cast<const CProjectile*>(&rhs)) return false;

    const florrbt::Vector2f start = lhs.PrevPos() - rhs.PrevPos();
    const florrbt::Vector2f motion = (lhs.Pos() - rhs.Pos()) - start;
    const float motion_sq = LengthSq(motion);
    float fraction = 0.f;
    if (motion_sq > game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        fraction = std::clamp(-Dot(start, motion) / motion_sq, 0.f, 1.f);

    const florrbt::Vector2f closest = start + motion * fraction;
    const float radius = std::max(0.f, lhs.Radius()) + std::max(0.f, rhs.Radius());
    return LengthSq(closest) <= radius * radius;
}

bool TryMergeActiveTickViews(active_tick_view& base, const active_tick_view& incoming)
{
    if (base.plane != incoming.plane) return false;
    if (incoming.radius <= 0.f) return true;
    if (base.radius <= 0.f)
    {
        base = incoming;
        return true;
    }

    florrbt::Vector2f delta = incoming.center - base.center;
    const float dist_sq = delta.x * delta.x + delta.y * delta.y;
    const float dist = std::sqrt(std::max(0.f, dist_sq));
    if (dist + incoming.radius <= base.radius) return true;
    if (dist + base.radius <= incoming.radius)
    {
        base = incoming;
        return true;
    }

    const float min_radius = std::min(base.radius, incoming.radius);
    if (dist > min_radius * game_config::drop_merge_distance_radius_multiplier) return false;
    if (dist <= game_config::entity_collision_epsilon)
    {
        base.radius = std::max(base.radius, incoming.radius);
        return true;
    }

    const float merged_radius = (dist + base.radius + incoming.radius) * 0.5f;
    const florrbt::Vector2f dir = delta / dist;
    base.center += dir * (merged_radius - base.radius);
    base.radius = merged_radius;
    return true;
}

void AddActiveTickView(std::vector<active_tick_view>& views, active_tick_view view)
{
    if (view.radius <= 0.f) return;

    for (size_t i = 0; i < views.size();)
    {
        active_tick_view merged = views[i];
        if (!TryMergeActiveTickViews(merged, view))
        {
            ++i;
            continue;
        }

        view = merged;
        views.erase(views.begin() + static_cast<std::ptrdiff_t>(i));
        i = 0;
    }

    views.push_back(view);
}

std::string WarpKey(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return text;
}

bool RandomPointInTransferCheckpoint(const CGameWorld& world, const FlorrBtMap::Checkpoint& checkpoint,
                                     florrbt::Vector2f& out_pos)
{
    if (checkpoint.w <= 0.f || checkpoint.h <= 0.f) return false;

    std::uniform_real_distribution<float> random_x(0.f, checkpoint.w);
    std::uniform_real_distribution<float> random_y(0.f, checkpoint.h);
    for (int attempt = 0; attempt < std::max(1, game_config::gameworld_transfer_spawn_position_attempts); ++attempt)
    {
        const FlorrBtMap::Point point = CheckpointLocalToWorldPoint(checkpoint, random_x(GetRng()), random_y(GetRng()));
        florrbt::Vector2f candidate = { point.x, point.y };
        if (world.CircleBlockedByWall(candidate, game_config::mob_player_flower_radius)) continue;
        out_pos = candidate;
        return true;
    }
    return false;
}

florrbt::Vector2f PickDefaultTransferSpawnPosition(const CGameWorld& world)
{
    const FlorrBtMap* map = world.GetMap();
    if (map)
    {
        std::vector<const FlorrBtMap::Checkpoint*> checkpoints;
        for (const FlorrBtMap::Checkpoint& checkpoint : map->checkpoints)
        {
            if (!checkpoint.is_respawn_area) continue;
            if (checkpoint.w <= 0.f || checkpoint.h <= 0.f) continue;
            checkpoints.push_back(&checkpoint);
        }
        if (!checkpoints.empty())
        {
            std::uniform_int_distribution<size_t> dist(0, checkpoints.size() - 1);
            florrbt::Vector2f pos;
            if (RandomPointInTransferCheckpoint(world, *checkpoints[dist(GetRng())], pos)) return pos;
        }
    }

    return { game_config::player_respawn_x, game_config::player_respawn_y };
}

summon_owner_link GetSummonOwnerLink(const collision_entity_view& entity)
{
    summon_owner_link link;
    const CMobBase* mob = entity.mob;
    if (!mob) return link;

    auto* controller = dynamic_cast<CSummonedMeleeController*>(const_cast<CMobBase*>(mob)->GetController());
    if (!controller) return link;

    CGameWorld* world = const_cast<CMobBase*>(mob)->GameWorld();
    CEntity* owner = controller->GetOwner(world);
    if (!owner)
    {
        return link;
    }
    link.direct_owner_ref = owner->GetHandle();
    link.root_owner_ref = link.direct_owner_ref;
    auto* owner_projectile = dynamic_cast<CProjectile*>(owner);
    if (owner_projectile)
    {
        if (CEntity* root_owner = owner_projectile->GetOwner()) link.root_owner_ref = root_owner->GetHandle();
    }
    return link;
}

bool HasSummonOwnerLink(const summon_owner_link& link)
{ return link.direct_owner_ref.IsValid(); }

bool IsPetalOwnedBy(const collision_entity_view& entity, const SEntityHandle& owner_ref)
{
    CEntity* owner = entity.projectile ? entity.projectile->GetOwner() : nullptr;
    return owner && owner_ref.RefersTo(owner->GetHandle());
}

bool IsProjectileOwnerCollision(const CProjectile* projectile, const CEntity* target)
{
    if (!projectile || !target) return false;
    return projectile->GetOwner() == target;
}

bool IsSummonOwnerLink(const summon_owner_link& link, const collision_entity_view& other)
{
    if (!HasSummonOwnerLink(link) || !other.entity) return false;
    const SEntityHandle other_ref = other.entity->GetHandle();
    if (link.direct_owner_ref.RefersTo(other_ref) || link.root_owner_ref.RefersTo(other_ref)) return true;
    return IsPetalOwnedBy(other, link.root_owner_ref);
}

bool ShouldSkipSummonCollision(const collision_entity_view& lhs, const collision_entity_view& rhs,
                               const summon_owner_link& lhs_link, const summon_owner_link& rhs_link)
{
    return IsSummonOwnerLink(lhs_link, rhs) || IsSummonOwnerLink(rhs_link, lhs);
}

bool AreBothSummons(const summon_owner_link& lhs_link, const summon_owner_link& rhs_link)
{
    return HasSummonOwnerLink(lhs_link) && HasSummonOwnerLink(rhs_link);
}

bool IsSameRootOwnerSummonCollision(const summon_owner_link& lhs_link, const summon_owner_link& rhs_link)
{
    return HasSummonOwnerLink(lhs_link) && HasSummonOwnerLink(rhs_link) &&
           lhs_link.root_owner_ref.RefersTo(rhs_link.root_owner_ref);
}

void ConstrainContactDisplacement(CEntity& entity, florrbt::Vector2f before)
{
    CGameWorld* world = entity.GameWorld();
    const FlorrBtMap* map = world ? world->GetMap() : nullptr;
    if (!map || map->walls.empty() || !entity.CollidesWithWalls() || entity.Pos() == before) return;
    // 大体型推挤也须检查途中墙体，不能把小生物推穿走廊；校正不重放伤害或反弹。
    if (world->SweptCircleBlockedByWall(before, entity.Pos(), std::max(0.f, entity.WallCollisionRadius()),
                                      entity.WallCollisionMask()))
        entity.Pos() = before;
    if (auto* mob = dynamic_cast<CMobBase*>(&entity)) mob->SynchronizeEnvironment(before);
}

bool ResolveBodyContact(const collision_entity_view& lhs_view, const collision_entity_view& rhs_view,
                        float separation, float velocity_transfer)
{
    CEntity* lhs = lhs_view.entity;
    CEntity* rhs = rhs_view.entity;
    if (!lhs || !rhs) return false;
    const auto weights = florrbt::ComputeCircleContactWeights(lhs->Mass(), rhs->Mass(),
        lhs->IsCollisionPositionLocked(), rhs->IsCollisionPositionLocked(), game_config::mob_contact_mass_exponent);
    florrbt::Vector2f lhs_static_velocity{}, rhs_static_velocity{};
    florrbt::Vector2f& lhs_velocity = lhs_view.mob ? lhs_view.mob->m_vel :
        lhs_view.projectile ? lhs_view.projectile->m_vel : lhs_static_velocity;
    florrbt::Vector2f& rhs_velocity = rhs_view.mob ? rhs_view.mob->m_vel :
        rhs_view.projectile ? rhs_view.projectile->m_vel : rhs_static_velocity;
    const florrbt::Vector2f lhs_before = lhs->Pos(), rhs_before = rhs->Pos();
    const bool contact = florrbt::ResolveCircleContact(lhs->Pos(), lhs_velocity, lhs->Radius(), weights.lhs,
        rhs->Pos(), rhs_velocity, rhs->Radius(), weights.rhs, separation, velocity_transfer);
    if (contact && separation > 0.f)
    {
        ConstrainContactDisplacement(*lhs, lhs_before);
        ConstrainContactDisplacement(*rhs, rhs_before);
    }
    return contact;
}

bool ApplyWeakOverlapCollision(const collision_entity_view& lhs_view, const collision_entity_view& rhs_view,
                               float push_multiplier)
{
    return ResolveBodyContact(lhs_view, rhs_view, push_multiplier, game_config::world_mob_overlap_velocity_retention);
}

crash_entity_snapshot CaptureEntityForCrash(const CEntity* entity)
{
    crash_entity_snapshot snapshot;
    if (!entity) return snapshot;

    snapshot.concrete_type = &typeid(*entity);
    snapshot.id = entity->Id();
    snapshot.generation = entity->Generation();
    snapshot.team = entity->Team();
    snapshot.health = entity->Health();
    snapshot.radius = entity->Radius();
    snapshot.pos = entity->Pos();
    snapshot.marked_for_destroy = entity->IsMarkedForDes();
    snapshot.valid = true;
    return snapshot;
}

void WriteEntityForCrash(std::ostream& output, const crash_entity_snapshot& entity)
{
    if (!entity.valid)
    {
        output << "null";
        return;
    }

    output << entity.concrete_type->name() << "#" << entity.id << " gen=" << entity.generation
           << " team=" << entity.team << " hp=" << std::fixed << std::setprecision(2) << entity.health
           << " r=" << entity.radius << " pos=(" << entity.pos.x << "," << entity.pos.y << ")"
           << " marked=" << (entity.marked_for_destroy ? "true" : "false");
}

void SetLastCollisionCrashContext(const CEntity* entity, const CEntity* other)
{
    collision_crash_context context;
    context.entity = CaptureEntityForCrash(entity);
    context.other = CaptureEntityForCrash(other);
    context.valid = true;
    g_last_collision_crash_context = context;
}

bool IsCarriedEntityPair(const collision_entity_view& lhs, const collision_entity_view& rhs)
{
    auto is_carried_pair = [](const collision_entity_view& carrier_view, const collision_entity_view& carried_view) {
        const CMobBase* carrier = carrier_view.mob;
        if (!carrier) return false;
        const auto* pickup = carrier->GetPickupController();
        return pickup && pickup->IsCarrying(carrier, carried_view.entity);
    };
    return is_carried_pair(lhs, rhs) || is_carried_pair(rhs, lhs);
}

void ResolveCarryConstraints(const std::vector<CEntity*>& entities)
{
    for (CEntity* entity : entities)
    {
        auto* mob = dynamic_cast<CMobBase*>(entity);
        if (!mob || mob->IsMarkedForDes() || mob->IsDead()) continue;

        auto* pickup = mob->GetPickupController();
        if (pickup) pickup->ResolveCarriedConstraint(mob);
    }
}

void BuildActiveTickViews(CGameWorld& world, std::vector<active_tick_view>& views,
                          std::vector<player_tick_view>& player_views)
{
    views.clear();
    player_views.clear();
    CGameContext* context = world.GameContext();
    if (!context) return;

    const auto& players = context->Players();
    views.reserve(players.size());
    player_views.reserve(players.size());
    for (const auto& player : players)
    {
        if (!player || !player->IsConnected() || !player->IsAuthenticated()) continue;

        CEntity* owner = player->GetEntity();
        auto* owner_mob = dynamic_cast<CMobBase*>(owner);
        const SMobStats* stats = owner_mob ? owner_mob->GetFinalStats() : nullptr;
        if (owner && owner->GameWorld() != &world) continue;
        if (!owner || owner->IsMarkedForDes() || !stats) continue;

const float horizon = std::max(0.f, stats->horizon);
        player_views.push_back({ owner->Pos(), horizon, std::max(0.f, owner->Radius()), owner->Plane() });

        // 按客户端视野圆激活生物，不额外填充范围或截断数量。
        AddActiveTickView(views, { owner->Pos(), horizon, owner->Plane() });
    }
}

bool IsOwnedTrapTrapperPair(const collision_entity_view& lhs, const collision_entity_view& rhs)
{
    const auto matches = [](const collision_entity_view& trap_candidate,
                            const collision_entity_view& trapper_candidate) {
        const CTrapProjectile* trap = trap_candidate.trap;
        const CPetal* trapper = trapper_candidate.IsTrapperPetal() ? trapper_candidate.petal : nullptr;
        if (!trap || !trapper) return false;
        CEntity* trap_owner = trap->GetOwner();
        CEntity* trapper_owner = trapper->GetOwner();
        return trap_owner && trap_owner == trapper_owner;
    };

    return matches(lhs, rhs) || matches(rhs, lhs);
}

bool IsFiredCarrotPetal(const CEntity* entity)
{
    const auto* missile = dynamic_cast<const CMissilePetal*>(entity);
    return missile && missile->GetPetalType() == EPetalType::Carrot && missile->m_fired;
}

int CollisionDamageHitCount(const CPetal* source_petal, int base_hit_count)
{
    const std::int64_t physical_hits = std::max(1, base_hit_count);
    const std::int64_t extra_hits =
        source_petal ? std::max<std::int64_t>(0, source_petal->GetEntityStats().extra_hit_num) : 0;
    const std::int64_t total_hits = physical_hits + extra_hits;
    return static_cast<int>(std::min(total_hits, static_cast<std::int64_t>(std::numeric_limits<int>::max())));
}

int CollisionDamageHitCount(const CEntity* source, int base_hit_count)
{
    return CollisionDamageHitCount(dynamic_cast<const CPetal*>(source), base_hit_count);
}

int ScaleCollisionHitCount(int hit_count, int multiplier)
{
    const std::int64_t hits = std::max(1, hit_count);
    const std::int64_t scale = std::max(1, multiplier);
    return static_cast<int>(
        std::min(hits * scale, static_cast<std::int64_t>(std::numeric_limits<int>::max())));
}

void DamageYggdrasilOnEnemyContact(CPetal* petal, CMobBase* mob)
{
    if (!petal || !mob || petal->GetPetalType() != EPetalType::Yggdrasil) return;
    const SMobStats* stats = mob->GetFinalStats();
    if (!stats) return;
    ApplyPhysicalDamageHits(petal, stats->damage, mob,
                            std::max(1, game_config::entity_petal_mob_hit_multiplier));
}

bool IsHealPetalType(EPetalType type)
{ return type == EPetalType::Rose || type == EPetalType::Dahlia; }

bool NeedsMedicRecovery(const CMobBase* mob)
{
    const SMobStats* stats = mob ? mob->GetFinalStats() : nullptr;
    if (!stats || stats->max_health <= 0.f) return false;
    if (mob->Health() < stats->max_health - game_config::entity_collision_epsilon) return true;

    const auto* flower = dynamic_cast<const CFlower*>(mob);
    const SFlowerStats* flower_stats = flower ? flower->GetFinalStats() : nullptr;
    return flower_stats && flower_stats->overheal_to_shield > game_config::entity_collision_epsilon &&
           flower->GetShield() < flower_stats->max_health - game_config::entity_collision_epsilon;
}

bool IsRoseTeamHealCollision(const collision_entity_view& lhs, const collision_entity_view& rhs)
{
    if (!lhs.entity || !rhs.entity) return false;

    if (lhs.petal && IsHealPetalType(lhs.petal->GetPetalType()) && rhs.mob &&
        lhs.petal->m_target_ref.RefersTo(rhs.entity->GetHandle()) &&
        NeedsMedicRecovery(rhs.mob) &&
        CheckTeam(GetPreCorruptionTeam(lhs.entity, lhs.InteractionMob()),
                  GetPreCorruptionTeam(rhs.entity, rhs.InteractionMob())))
        return true;
    if (rhs.petal && IsHealPetalType(rhs.petal->GetPetalType()) && lhs.mob &&
        rhs.petal->m_target_ref.RefersTo(lhs.entity->GetHandle()) &&
        NeedsMedicRecovery(lhs.mob) &&
        CheckTeam(GetPreCorruptionTeam(lhs.entity, lhs.InteractionMob()),
                  GetPreCorruptionTeam(rhs.entity, rhs.InteractionMob())))
        return true;
    return false;
}

collision_pair_context BuildCollisionPairContext(CEntity* lhs, CEntity* rhs)
{
    collision_pair_context pair;
    pair.lhs = BuildCollisionEntityView(lhs);
    pair.rhs = BuildCollisionEntityView(rhs);
    pair.lhs_summon = GetSummonOwnerLink(pair.lhs);
    pair.rhs_summon = GetSummonOwnerLink(pair.rhs);
    pair.same_team = CheckTeam(lhs->Team(), rhs->Team());
    pair.team_heal = IsRoseTeamHealCollision(pair.lhs, pair.rhs);
    return pair;
}

bool ShouldIgnorePhaseCollision(const collision_pair_context& pair)
{
    if (!pair.lhs.entity->SharesPlane(*pair.rhs.entity)) return true;
    if (ShouldSkipDiggingCollision(pair.lhs.entity, pair.rhs.entity)) return true;
    if (pair.team_heal) return false;
    return BlocksNullifiedMobInteraction(pair.lhs.InteractionMob(), pair.rhs.InteractionMob());
}

bool ShouldIgnoreConstraintCollision(const collision_pair_context& pair)
{
    return IsCarriedEntityPair(pair.lhs, pair.rhs) || IsOwnedTrapTrapperPair(pair.lhs, pair.rhs) ||
           ShareMultiSegmentAssembly(pair.lhs.entity, pair.rhs.entity);
}

bool ShouldIgnoreOwnershipCollision(const collision_pair_context& pair)
{
    if (pair.team_heal) return false;

    if (IsProjectileOwnerCollision(pair.lhs.projectile, pair.rhs.entity) && !pair.lhs.IsWax()) return true;
    if (IsProjectileOwnerCollision(pair.rhs.projectile, pair.lhs.entity) && !pair.rhs.IsWax()) return true;

    return !pair.HasWax() && ShouldSkipSummonCollision(pair.lhs, pair.rhs, pair.lhs_summon, pair.rhs_summon);
}

bool ShouldIgnoreFriendlyCollision(const collision_pair_context& pair)
{
    if (pair.team_heal) return false;
    if (!pair.same_team) return false;
    const auto passes_friends = [](const collision_entity_view& view) {
        if (!view.mob) return false;
        return view.mob->GetMobType() == EMobType::SummonedSandstorm ||
               (view.mob->GetMobType() == EMobType::Square && view.entity->HasTag(EEntityTag::NoDefeatRewards));
    };
    if (passes_friends(pair.lhs) || passes_friends(pair.rhs)) return true;
    // 召唤物穿过同队花朵，只阻挡敌人。
    if (pair.lhs.flower && HasSummonOwnerLink(pair.rhs_summon)) return true;
    if (pair.rhs.flower && HasSummonOwnerLink(pair.lhs_summon)) return true;
    return false;
}

bool ShouldResolveWeakSummonCollision(const collision_pair_context& pair)
{
    if (pair.team_heal || pair.HasWax()) return false;
    return (pair.same_team && AreBothSummons(pair.lhs_summon, pair.rhs_summon)) ||
           IsSameRootOwnerSummonCollision(pair.lhs_summon, pair.rhs_summon);
}

bool CanResolvePhysicalCollision(const collision_pair_context& pair)
{
    if (pair.team_heal || pair.HasGlass()) return false;
    // Wax 与所有花朵发生物理碰撞，不按阵营过滤。
    if (pair.HasWax() && (pair.lhs.flower || pair.rhs.flower)) return true;
    return pair.lhs.entity->CanPhysicallyCollideWith(pair.rhs.entity) &&
           pair.rhs.entity->CanPhysicallyCollideWith(pair.lhs.entity);
}

void ResolvePhysicalCollision(const collision_pair_context& pair)
{
    if (!CanResolvePhysicalCollision(pair)) return;
    if (pair.IsTrapPair())
    {
        ApplyWeakOverlapCollision(pair.lhs, pair.rhs, game_config::default_trapper_trap_collision_push);
        return;
    }

    // Wax 使用质量权重与额外阻力；花朵穿行时保留优先权。
    if (ResolveWaxMobHardCollision(pair.lhs, pair.rhs)) return;

    // 传递相对法向动量，保留群体较柔和的分离效果。
    if (pair.lhs.mob && pair.rhs.mob)
    {
        const bool nonflower_mob_pair = !pair.lhs.flower && !pair.rhs.flower;
        ResolveBodyContact(pair.lhs, pair.rhs, nonflower_mob_pair ?
            game_config::nonflower_mob_overlap_push_multiplier : game_config::mob_overlap_push_multiplier);
        return;
    }

    if (pair.lhs.missile && pair.lhs.missile->IsAttachedToOwner()) pair.rhs.entity->OnCollision(pair.lhs.entity);
    else pair.lhs.entity->OnCollision(pair.rhs.entity);
}

bool CanResolveCollisionDamage(const collision_pair_context& pair)
{ return !pair.same_team || pair.team_heal; }

void ResolveOverlappingEntityPair(CEntity* entity, CEntity* other, float dt, bool resolve_physical_collision,
                                  std::vector<std::pair<CMobBase*, CMobBase*>>* mob_contacts,
                                  bool allow_damage)
{
    auto* first_aggregate = dynamic_cast<CPallidAggregateMob*>(entity);
    auto* second_aggregate = dynamic_cast<CPallidAggregateMob*>(other);
    if (first_aggregate && second_aggregate && entity->GameWorld() &&
        entity->SharesPlane(*other) && entity->IsCollision(*other))
    {
        if (entity->GameWorld()->ArePallidAggregatesConnected(*entity, *other))
        {
            if (resolve_physical_collision && first_aggregate->CanPhysicallyCollideWith(other))
                ResolvePhysicalCollision(BuildCollisionPairContext(entity, other));
            return;
        }
        const bool connected = entity->GameWorld()->TryConnectPallidAggregates(*first_aggregate, *second_aggregate);
        if (!connected && resolve_physical_collision)
            ResolvePhysicalCollision(BuildCollisionPairContext(entity, other));
        return;
    }
    if (!CollisionPairUsableForPetalContact(entity, other)) return;

    auto* events = allow_damage ? &entity->GameWorld()->CombatEvents() : nullptr;
    CCombatEventScope event(events);
    if (events) { events->Touch(*entity); events->Touch(*other); }

    const collision_pair_context pair = BuildCollisionPairContext(entity, other);

    if (ShouldIgnorePhaseCollision(pair)) return;

    if (ShouldIgnoreConstraintCollision(pair) || ShouldIgnoreOwnershipCollision(pair)) return;

    if (ShouldIgnoreFriendlyCollision(pair)) return;

    SetLastCollisionCrashContext(entity, other);
    // 预算只限制额外压力迭代，耗尽时不丢弃正常接触伤害。
    if (mob_contacts && mob_contacts->size() < 65536 && resolve_physical_collision && pair.lhs.mob && pair.rhs.mob &&
        CanResolvePhysicalCollision(pair))
        mob_contacts->emplace_back(pair.lhs.mob, pair.rhs.mob);
    if (ShouldResolveWeakSummonCollision(pair))
    {
        if (resolve_physical_collision)
            ApplyWeakOverlapCollision(pair.lhs, pair.rhs, game_config::world_mob_overlap_weak_push);
        return;
    }

    // 物理响应独立于伤害资格，标记移除后不再施加位置推挤。
    if (resolve_physical_collision && !entity->IsMarkedForDes() && !other->IsMarkedForDes())
    {
        const auto lhs_velocity = pair.lhs.flower ? pair.lhs.flower->m_vel : florrbt::Vector2f{};
        const auto rhs_velocity = pair.rhs.flower ? pair.rhs.flower->m_vel : florrbt::Vector2f{};
        ResolvePhysicalCollision(pair);
        // 身体批量压力解算在批次末尾放大一次；独立投射物碰撞在此处理。
        if (allow_damage)
        {
            if (pair.lhs.flower) AmplifyExpansionFlowerKnockback(*pair.lhs.flower, lhs_velocity);
            if (pair.rhs.flower) AmplifyExpansionFlowerKnockback(*pair.rhs.flower, rhs_velocity);
        }
    }

    if (!allow_damage) return;
    if (pair.lhs.mob && pair.rhs.mob)
    {
        const auto& lhs = entity->Detachment();
        const auto& rhs = other->Detachment();
        if (lhs.phase == EDetachmentPhase::Aggregate || rhs.phase == EDetachmentPhase::Aggregate)
        {
            if (lhs.phase != rhs.phase)
            {
                CEntity* target = lhs.phase == EDetachmentPhase::Aggregate ? other : entity;
                // Contact induces further loss of anchoring, including at full ambient
                // recovery strength. A 1.25 target crosses 1 instead of stalling below it.
                const float remaining = 1.25f - target->Detachment().value;
                if (auto* donor = first_aggregate ? first_aggregate : second_aggregate)
                    donor->TransferTo(*target, remaining * -std::expm1(-0.55f * dt));
            }
        }
        else if (lhs.phase == EDetachmentPhase::Stable && rhs.phase == EDetachmentPhase::Stable &&
                 (!lhs.Locked() || lhs.HasDeferredLock()) && (!rhs.Locked() || rhs.HasDeferredLock()) &&
                 !(pair.lhs.mob->IsPlayerControlled() && pair.rhs.mob->IsPlayerControlled()))
        {
            const float moved = 0.5f * (lhs.value - rhs.value) * -std::expm1(-2.f * dt);
            entity->ApplyDetachmentDelta(-moved);
            other->ApplyDetachmentDelta(moved);
        }
    }
    // 伤害只用于敌对接触或明确的队友治疗交互。
    if (!CanResolveCollisionDamage(pair)) return;

    CPetal* entity_petal = pair.lhs.petal;
    CPetal* other_petal = pair.rhs.petal;
    CMissile* entity_missile = pair.lhs.missile;
    CMissile* other_missile = pair.rhs.missile;
    CPollenProjectile* entity_pollen = pair.lhs.pollen;
    CPollenProjectile* other_pollen = pair.rhs.pollen;
    CMobBase* entity_mob = pair.lhs.mob;
    CMobBase* other_mob = pair.rhs.mob;

    if (entity_missile)
    {
        ApplyMissileHit(entity_missile, pair.rhs, dt);
        return;
    }
    if (other_missile)
    {
        ApplyMissileHit(other_missile, pair.lhs, dt);
        return;
    }
    if (entity_pollen)
    {
        ApplyPollenHit(entity_pollen, pair.rhs);
        return;
    }
    if (other_pollen)
    {
        ApplyPollenHit(other_pollen, pair.lhs);
        return;
    }

    if (entity_petal && other_petal)
    {
        BounceFiredCarrotFromEntity(entity_petal, other);
        BounceFiredCarrotFromEntity(other_petal, entity);
        ApplyPetalPetalContact(entity_petal, other_petal, dt);
        return;
    }

    if (entity_petal && other_mob)
    {
        BounceFiredCarrotFromEntity(entity_petal, other);
        if (entity_petal->GetPetalType() == EPetalType::Yggdrasil)
        {
            DamageYggdrasilOnEnemyContact(entity_petal, other_mob);
            return;
        }

        ApplyPetalMobContact(entity_petal, other_mob, dt);
        return;
    }

    if (other_petal && entity_mob)
    {
        BounceFiredCarrotFromEntity(other_petal, entity);
        if (other_petal->GetPetalType() == EPetalType::Yggdrasil)
        {
            DamageYggdrasilOnEnemyContact(other_petal, entity_mob);
            return;
        }

        ApplyPetalMobContact(other_petal, entity_mob, dt);
        return;
    }

    if (entity_mob && other_mob)
    {
        const SMobStats* entity_stats = entity_mob->GetFinalStats();
        const SMobStats* other_stats = other_mob->GetFinalStats();
        const float entity_damage = entity_stats ? entity_stats->damage : 0.f;
        const float other_damage = other_stats ? other_stats->damage : 0.f;
        const int mob_hits_per_tick = std::max(1, game_config::entity_mob_mob_hits_per_tick);
        const int entity_hit_count = std::max(PhysicalHitCountForTick(entity, other), mob_hits_per_tick);
        const int other_hit_count = std::max(PhysicalHitCountForTick(other, entity), mob_hits_per_tick);

        // 先保存双方攻击，避免实体顺序抹掉致死反击。
        if (entity_damage > 0.f)
            ApplyPhysicalDamageHits(other, entity_damage, entity, entity_hit_count);
        if (other_damage > 0.f)
            ApplyPhysicalDamageHits(entity, other_damage, other, other_hit_count);

        if (!other->IsDead() && !other->IsMarkedForDes()) ApplyBodyPoison(entity_mob, pair.lhs.flower, other_mob);
        if (!entity->IsDead() && !entity->IsMarkedForDes()) ApplyBodyPoison(other_mob, pair.rhs.flower, entity_mob);
        return;
    }

    if (entity_mob && !other_petal)
    {
        if (const SMobStats* stats = entity_mob->GetFinalStats())
        {
            ApplyPhysicalDamageHits(other, stats->damage, entity, PhysicalHitCountForTick(entity, other));
            if (!CollisionPairAlive(entity, other)) return;
            ApplyBodyPoison(entity_mob, pair.lhs.flower, other_mob);
        }
    }
    if (other_mob && !entity_petal)
    {
        if (const SMobStats* stats = other_mob->GetFinalStats())
        {
            ApplyPhysicalDamageHits(entity, stats->damage, other, PhysicalHitCountForTick(other, entity));
            if (!CollisionPairAlive(entity, other)) return;
            ApplyBodyPoison(other_mob, pair.rhs.flower, entity_mob);
        }
    }
}

} // namespace gameworld_detail

// namespace
std::string GetLastServerCrashContext()
{
    const collision_crash_context context = g_last_collision_crash_context;
    if (!context.valid) return "startup";

    std::ostringstream output;
    output << "collision ";
    WriteEntityForCrash(output, context.entity);
    output << " <-> ";
    WriteEntityForCrash(output, context.other);
    return output.str();
}

void CGameWorld::ResolveBodyGeometry(const std::vector<CEntity*>& entities, float dt)
{
    if (entities.empty()) { m_body_contact_sweep.clear(); return; }
    std::vector<std::pair<CFlower*, florrbt::Vector2f>> flower_velocities;
    const int velocity_passes = std::clamp(game_config::mob_contact_velocity_passes, 1, 8);
    auto& mob_contacts = m_collision_mob_contacts;
    mob_contacts.clear();
    if (velocity_passes > 1) mob_contacts.reserve(std::min<size_t>(entities.size() * 4, 65536));
    auto& inactive_collision_entities = m_collision_inactive_entities;
    inactive_collision_entities.clear();
    ++m_collision_sync_marker;
    if (m_collision_sync_marker == 0)
    {
        m_collision_sync_marker = 1;
        for (CEntity* entity : m_live_entities)
            if (entity) entity->CollisionSyncMarker() = 0;
    }

    // 固定移动后的身体几何，推挤不会改变本帧已建立的接触候选。
    auto& sweep = m_body_contact_sweep;
    sweep.clear();
    sweep.reserve(m_live_entities.size());
    for (CEntity* entity : m_live_entities)
    {
        if (!entity || !entity->IsEntityType(EEntityType::Mob) || entity->GameWorld() != this ||
            entity->IsMarkedForDes() || !entity->CanCollide() || !CanSimulateThisTick(*entity)) continue;
        const bool active = entity->ActiveTickMarker() == m_active_tick_marker;
        const auto bounds = florrbt::MakeSweptCircleBounds(entity->Pos(), entity->Pos(), entity->Radius());
        if (!std::isfinite(bounds.min.x) || !std::isfinite(bounds.min.y) ||
            !std::isfinite(bounds.max.x) || !std::isfinite(bounds.max.y)) continue;
        SBodyContactSweepEntry entry;
        entry.bounds = bounds; entry.entity = entity; entry.id = entity->Id(); entry.active = active;
        entry.handle = entity->GetHandle(); entry.position = entity->Pos(); entry.radius = std::max(0.f, entity->Radius());
        sweep.push_back(entry);
        if (auto* flower = dynamic_cast<CFlower*>(entity)) flower_velocities.emplace_back(flower, flower->m_vel);
    }
    florrbt::VisitSweptCirclePairs(sweep, [&](const auto& first, const auto& second) {
        CEntity* entity = first.entity;
        CEntity* other = second.entity;
        bool other_active = second.active;
        if (!first.active || (second.active && entity->Id() > other->Id()))
        {
            std::swap(entity, other);
            other_active = first.active;
        }
        if (entity->GameWorld() != this || other->GameWorld() != this) return;
        if (!other_active) other->PrevPos() = other->Pos();
        if (!entity->IsCollision(*other)) return;
        const bool unloaded_mob = !other_active && other->IsEntityType(EEntityType::Mob);
        ResolveOverlappingEntityPair(entity, other, dt, !unloaded_mob, velocity_passes > 1 ? &mob_contacts : nullptr, false);
        if (!other_active && other->CollisionSyncMarker() != m_collision_sync_marker)
        {
            other->CollisionSyncMarker() = m_collision_sync_marker;
            inactive_collision_entities.push_back(other);
        }
    });

    // 交替方向传播接触压力，仅修正速度，不重复位置修正或伤害。
    auto transfer_contact_velocity = [this](const auto& contact) {
        CMobBase* lhs = contact.first;
        CMobBase* rhs = contact.second;
        if (!CollisionPairAlive(lhs, rhs) || lhs->GameWorld() != this) return;
        const auto pair = BuildCollisionPairContext(lhs, rhs);
        if (ShouldIgnorePhaseCollision(pair) || ShouldIgnoreConstraintCollision(pair) ||
            ShouldIgnoreOwnershipCollision(pair) || ShouldIgnoreFriendlyCollision(pair) ||
            !CanResolvePhysicalCollision(pair)) return;
        const float transfer = ShouldResolveWeakSummonCollision(pair) ?
            game_config::world_mob_overlap_velocity_retention : 1.f;
        ResolveBodyContact(pair.lhs, pair.rhs, 0.f, transfer);
    };
    for (int pass = 1; pass < velocity_passes; ++pass)
    {
        if (pass % 2)
            for (auto it = mob_contacts.rbegin(); it != mob_contacts.rend(); ++it) transfer_contact_velocity(*it);
        else
            for (const auto& contact : mob_contacts) transfer_contact_velocity(contact);
    }

    for (const auto& [flower, before] : flower_velocities)
        AmplifyExpansionFlowerKnockback(*flower, before);

    for (CEntity* entity : inactive_collision_entities)
    {
        if (!entity || entity->GameWorld() != this || entity->IsMarkedForDes()) continue;
        m_spatial_grid.UpdateTracked(entity);
    }
}

void CGameWorld::ResolveCollisions(const std::vector<CEntity*>& entities, float dt)
{
    if (entities.empty()) return;
    florrbt::VisitPreparedSweptCirclePairs(m_body_contact_sweep, [&](const auto& first, const auto& second) {
        const auto difference = first.position - second.position;
        const float radius = first.radius + second.radius;
        if (LengthSq(difference) > radius * radius) return;
        CEntity* entity = ResolveEntity(first.handle);
        CEntity* other = ResolveEntity(second.handle);
        if (!entity || !other) return;
        if (!first.active || (second.active && entity->Id() > other->Id())) std::swap(entity, other);
        ResolveOverlappingEntityPair(entity, other, dt, false, nullptr);
    });
    m_body_contact_sweep.clear();

    auto& inactive = m_collision_inactive_entities;
    inactive.clear();
    if (++m_collision_sync_marker == 0)
    {
        m_collision_sync_marker = 1;
        for (auto* entity : m_live_entities) if (entity) entity->CollisionSyncMarker() = 0;
    }
    auto& sweep = m_contact_sweep;
    sweep.clear(); sweep.reserve(m_live_entities.size());
    for (auto* entity : m_live_entities)
    {
        if (!entity || entity->GameWorld() != this || !entity->CanCollide() || !CanSimulateThisTick(*entity)) continue;
        if (entity->IsMarkedForDes() && !entity->IsEntityType(EEntityType::Mob)) continue;
        const bool active = entity->ActiveTickMarker() == m_active_tick_marker;
        const auto from = active ? entity->PrevPos() : entity->Pos();
        const auto bounds = florrbt::MakeSweptCircleBounds(from, entity->Pos(), entity->Radius());
        if (!std::isfinite(bounds.min.x) || !std::isfinite(bounds.min.y) ||
            !std::isfinite(bounds.max.x) || !std::isfinite(bounds.max.y)) continue;
        sweep.push_back({bounds, entity, entity->Id(), active});
    }
    florrbt::VisitSweptCirclePairs(sweep, [&](const auto& first, const auto& second) {
        CEntity* entity = first.entity;
        CEntity* other = second.entity;
        if (entity->IsEntityType(EEntityType::Mob) && other->IsEntityType(EEntityType::Mob)) return;
        bool other_active = second.active;
        if (!first.active || (second.active && entity->Id() > other->Id()))
        { std::swap(entity, other); other_active = first.active; }
        if (entity->GameWorld() != this || other->GameWorld() != this) return;
        if (!other_active) other->PrevPos() = other->Pos();
        const bool overlapping = entity->IsCollision(*other);
        if (!overlapping && !SweptProjectileTouches(*entity, *other)) return;
        const bool unloaded_mob = !other_active && other->IsEntityType(EEntityType::Mob);
        ResolveOverlappingEntityPair(entity, other, dt, !unloaded_mob, nullptr);
        if (!other_active && other->CollisionSyncMarker() != m_collision_sync_marker)
        { other->CollisionSyncMarker() = m_collision_sync_marker; inactive.push_back(other); }
    });
    for (auto* entity : inactive)
        if (entity && entity->GameWorld() == this && !entity->IsMarkedForDes()) m_spatial_grid.UpdateTracked(entity);
}
