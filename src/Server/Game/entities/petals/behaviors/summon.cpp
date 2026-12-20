#include "summon_and_healing.h"
#include "../../../gameworld.h"

SPetalStats CStingerBehavior::GetPetalStats(ERarity rarity) const
{
    int copy = GetLevel(rarity) > GetLevel(ERarity::Legendary) ? 3 : 1;

    SPetalStats stats;
    stats.damage = game_config::default_stinger_base_damage * GetPetalRarityScale(rarity);
    stats.health = game_config::default_stinger_base_health;
    stats.reload = .1f;
    stats.preload = .1f;
    stats.copy = copy;
    stats.mass = game_config::default_stinger_mass;
    stats.radius = game_config::default_stinger_base_radius;
    return stats;
}

void CStingerBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                             false, dt);
}

float BeetleEggReload(ERarity rarity)
{
    switch (rarity)
    {
    case ERarity::Common:
        return game_config::default_beetleegg_reload_common;
    case ERarity::Unusual:
        return game_config::default_beetleegg_reload_unusual;
    case ERarity::Rare:
        return game_config::default_beetleegg_reload_rare;
    case ERarity::Epic:
        return game_config::default_beetleegg_reload_epic;
    case ERarity::Legendary:
        return game_config::default_beetleegg_reload_legendary;
    case ERarity::Mythic:
        return game_config::default_beetleegg_reload_mythic;
    case ERarity::Ultra:
        return game_config::default_beetleegg_reload_ultra;
    case ERarity::Expensive:
        return game_config::default_beetleegg_reload_common;
    case ERarity::Super:
        return game_config::default_beetleegg_reload_super;
    case ERarity::Eternal:
        return game_config::default_beetleegg_reload_eternal;
    case ERarity::Unique:
        return game_config::default_beetleegg_reload_unique;
    case ERarity::Primordial:
        return game_config::default_beetleegg_reload_primordial;
    default:
        return 0.f;
    }
}

float BrokenEggSummonedHealthMultiplier(ERarity rarity)
{
    const float first_level = static_cast<float>(GetLevel(ERarity::Common));
    const float pivot_level = static_cast<float>(GetLevel(ERarity::Ultra));
    const float last_level = static_cast<float>(GetLevel(ERarity::Primordial));
    float level = std::clamp(GetSpecialPetalLevel(rarity), first_level, last_level);
    if (level <= pivot_level)
    {
        float t = (level - first_level) / (pivot_level - first_level);
        return game_config::default_brokenegg_summoned_health_common +
               (game_config::default_brokenegg_summoned_health_ultra -
                game_config::default_brokenegg_summoned_health_common) *
                   t;
    }
    float t = (level - pivot_level) / (last_level - pivot_level);
    return game_config::default_brokenegg_summoned_health_ultra +
           (game_config::default_brokenegg_summoned_health_primordial -
            game_config::default_brokenegg_summoned_health_ultra) *
               t;
}

float BrokenEggSummonedDamageMultiplier(ERarity rarity)
{
    const float first_level = static_cast<float>(GetLevel(ERarity::Common));
    const float pivot_level = static_cast<float>(GetLevel(ERarity::Ultra));
    const float last_level = static_cast<float>(GetLevel(ERarity::Primordial));
    float level = std::clamp(GetSpecialPetalLevel(rarity), first_level, last_level);
    if (level <= pivot_level)
    {
        float t = (level - first_level) / (pivot_level - first_level);
        return game_config::default_brokenegg_summoned_damage_common +
               (game_config::default_brokenegg_summoned_damage_ultra -
                game_config::default_brokenegg_summoned_damage_common) *
                   t;
    }
    float t = (level - pivot_level) / (last_level - pivot_level);
    return game_config::default_brokenegg_summoned_damage_ultra +
           (game_config::default_brokenegg_summoned_damage_primordial -
            game_config::default_brokenegg_summoned_damage_ultra) *
               t;
}

void ApplySummonedStatMultipliers(CMobBase* summon, const CFlower* flower)
{
    if (!summon || !flower || !flower->GetFinalStats()) return;

    float health_multiplier = std::max(0.f, flower->GetFinalStats()->mult_summoned_health);
    float damage_multiplier = std::max(0.f, flower->GetFinalStats()->mult_summoned_damage);
    if (std::abs(health_multiplier - 1.f) <= game_config::entity_collision_epsilon &&
        std::abs(damage_multiplier - 1.f) <= game_config::entity_collision_epsilon)
        return;

    if (auto* mob = dynamic_cast<CMob<SMobStats>*>(summon))
    {
        mob->m_base_stats.max_health *= health_multiplier;
        mob->m_final_stats.max_health *= health_multiplier;
        mob->m_base_stats.damage *= damage_multiplier;
        mob->m_final_stats.damage *= damage_multiplier;
    }

    summon->Health() = std::max(1.f, summon->Health() * health_multiplier);
}

float BubbleReload(ERarity rarity)
{
    switch (rarity)
    {
    case ERarity::Common:
        return game_config::default_bubble_reload_common;
    case ERarity::Unusual:
        return game_config::default_bubble_reload_unusual;
    case ERarity::Rare:
        return game_config::default_bubble_reload_rare;
    case ERarity::Epic:
        return game_config::default_bubble_reload_epic;
    case ERarity::Legendary:
        return game_config::default_bubble_reload_legendary;
    case ERarity::Mythic:
        return game_config::default_bubble_reload_mythic;
    case ERarity::Ultra:
        return game_config::default_bubble_reload_ultra;
    case ERarity::Expensive:
        return game_config::default_bubble_reload_common;
    case ERarity::Super:
        return game_config::default_bubble_reload_super;
    case ERarity::Eternal:
        return game_config::default_bubble_reload_eternal;
    case ERarity::Unique:
        return game_config::default_bubble_reload_unique;
    case ERarity::Primordial:
        return game_config::default_bubble_reload_primordial;
    default:
        return game_config::default_bubble_reload_common;
    }
}

bool CSummonEggBehavior::CountsForPetalLayout(const CPetal* owner) const
{
    const auto* egg = dynamic_cast<const CBeetleEggPetal*>(owner);
    return !egg || !egg->m_has_spawned_summon;
}

void CSummonEggBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float dt)
{
    auto* egg = dynamic_cast<CBeetleEggPetal*>(owner);
    if (!egg || !flower || !flower->GameWorld()) return;

    if (!egg->m_has_spawned_summon)
    {
        // Broken Egg 明确触发孵化，每个副本独立完成一次销毁和召唤，只释放自己的位置。
        if (flower->HasActivePetal(EPetalType::BrokenEgg))
        {
            owner->Health() = 0.f;
            return;
        }
        MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower),
                                 game_config::default_petal_orbit_k, true, dt);
        return;
    }

    CEntity* summon = flower->GameWorld()->ResolveEntity(egg->m_summon_ref);
    if (summon && !summon->IsMarkedForDes())
    {
        owner->Health() = std::max(1.f, summon->Health());
        return;
    }

    egg->m_summon_ref = {};
    owner->Health() = 0.f;
    owner->MarkForDestroy(EEntityRemovalReason::Despawned);
}

void CSummonEggBehavior::OnPetalSpawned(CPetal* owner, ERarity rarity, CFlower* flower)
{
    auto* egg = dynamic_cast<CBeetleEggPetal*>(owner);
    if (!egg) return;

    egg->m_summon_ref = {};
    egg->m_has_spawned_summon = false;
    owner->Health() = 1.f;
    (void)rarity;
    (void)flower;
}

void CSummonEggBehavior::OnPetalCleared(CPetal* owner, ERarity, CFlower* flower)
{
    auto* egg = dynamic_cast<CBeetleEggPetal*>(owner);
    if (!egg || !flower || !flower->GameWorld()) return;

    CEntity* summon = flower->GameWorld()->ResolveEntity(egg->m_summon_ref);
    if (summon) summon->MarkForDestroy(EEntityRemovalReason::OwnerRemoved);
    egg->m_summon_ref = {};
    egg->m_has_spawned_summon = false;
}

void CSummonEggBehavior::OnPetalDestroyed(CPetal* owner, ERarity rarity, CFlower* flower)
{
    auto* egg = dynamic_cast<CBeetleEggPetal*>(owner);
    if (!egg || !flower || !flower->GameWorld()) return;
    if (egg->m_has_spawned_summon) return;

    ERarity summon_rarity = LowerSummonRarity(rarity);
    florrbt::Vector2f spawn_pos = owner ? owner->Pos() : flower->Pos();
    EMobType summon_type = ResolveSummonType(flower);
    auto summon = CreateMob(summon_type, flower->GameWorld(), spawn_pos, summon_rarity);
    if (!summon)
    {
        owner->MarkForDestroy(EEntityRemovalReason::Despawned);
        return;
    }

    summon->SetTeam(flower->Team());
    // 花瓣召唤物不再递归产出战利品，NPC 花朵的召唤也遵循此规则。
    summon->AddTag(EEntityTag::NoDefeatRewards);
    summon->SetController(std::make_unique<CSummonedMeleeController>(flower));
    CMobBase* raw_summon = dynamic_cast<CMobBase*>(flower->GameWorld()->InsertEntity(std::move(summon)));
    if (!raw_summon)
    {
        owner->MarkForDestroy(EEntityRemovalReason::Despawned);
        return;
    }

    ApplySummonedStatMultipliers(raw_summon, flower);
    egg->m_summon_ref = raw_summon->GetHandle();
    egg->m_has_spawned_summon = true;
    owner->Health() = std::max(1.f, raw_summon->Health());
}

bool CSummonEggBehavior::ShouldReloadAfterPetalDestroyed(CPetal* owner) const
{
    auto* egg = dynamic_cast<CBeetleEggPetal*>(owner);
    return !egg || !egg->m_has_spawned_summon || !egg->m_summon_ref.IsValid();
}

EMobType CSummonEggBehavior::ResolveSummonType(CFlower* flower) const
{
    if (m_summon_type == EMobType::SummonedSoldierAnt && flower && flower->HasState<CPsionicConnectionState>())
        return EMobType::SoldierTermite;
    return m_summon_type;
}

ERarity CSummonEggBehavior::LowerSummonRarity(ERarity rarity)
{
    if (rarity == ERarity::Primordial) return ERarity::Eternal;
    if (rarity == ERarity::Unique || rarity == ERarity::Eternal) return ERarity::Super;
    if (rarity == ERarity::Expensive) return ERarity::Common;

    int value = static_cast<int>(rarity);
    int common = static_cast<int>(ERarity::Common);
    return static_cast<ERarity>(std::max(common, value - 1));
}

SPetalStats CAntEggBehavior::GetPetalStats(ERarity rarity) const
{
    (void)rarity;
    SPetalStats stats;
    stats.health = game_config::default_antegg_base_health;
    stats.reload = AntEggReload(rarity);
    stats.preload = AntEggReload(rarity);
    stats.copy = static_cast<int>(game_config::default_antegg_copy);
    stats.mass = game_config::default_antegg_mass;
    stats.radius = game_config::default_antegg_base_radius;
    return stats;
}

SPetalStats CBeetleEggBehavior::GetPetalStats(ERarity rarity) const
{
    (void)rarity;
    SPetalStats stats;
    stats.health = game_config::default_beetleegg_base_health;
    stats.reload = BeetleEggReload(rarity);
    stats.preload = BeetleEggReload(rarity);
    stats.copy = static_cast<int>(game_config::default_beetleegg_copy);
    stats.mass = game_config::default_beetleegg_mass;
    stats.radius = game_config::default_beetleegg_base_radius;
    return stats;
}

float LinkerChainLength(ERarity rarity)
{
    const float common = std::max(0.001f, game_config::default_linker_chain_length_common);
    const float primordial = std::max(0.001f, game_config::default_linker_chain_length_primordial);
    // Linker 链长使用数值稀有度等级，Expensive 按 Common 计算，不使用显示排序。
    const int level = std::clamp(GetLevel(rarity), 1, 10);
    const float t = static_cast<float>(level - 1) / 9.f;
    return std::exp(std::log(common) * (1.f - t) + std::log(primordial) * t);
}

float LinkerMass(ERarity rarity)
{
    const int level = std::max(1, GetLevel(rarity));
    const double base_mass = std::max(0.001, static_cast<double>(game_config::default_linker_mass));
    // 倍率至少为一，保持稀有度单调；中间计算用 double 降低溢出风险。
    const double rarity_multiplier =
        std::max(1.0, static_cast<double>(game_config::default_linker_mass_rarity_multiplier));
    const double mass = base_mass * std::pow(rarity_multiplier, static_cast<double>(level - 1));
    return static_cast<float>(std::clamp(mass, 0.001, static_cast<double>(std::numeric_limits<float>::max())));
}

bool CLinkerBehavior::CountsForPetalLayout(const CPetal* raw_owner) const
{
    const auto* owner = dynamic_cast<const CLinkerPetal*>(raw_owner);
    return !owner || !owner->m_released_from_slot;
}

SPetalStats CLinkerBehavior::GetPetalStats(ERarity rarity) const
{
    SPetalStats stats;
    stats.damage = 0.f;
    stats.health = game_config::default_linker_base_health * GetPetalRarityScale(rarity);
    stats.reload = game_config::default_linker_reload;
    stats.preload = game_config::default_linker_reload;
    stats.copy = static_cast<int>(game_config::default_linker_copy);
    stats.mass = LinkerMass(rarity);
    stats.radius = game_config::default_linker_base_radius;
    return stats;
}

void CLinkerBehavior::OnTick(CPetal* raw_owner, ERarity, CFlower* flower, float dt)
{
    auto* owner = dynamic_cast<CLinkerPetal*>(raw_owner);
    if (!owner || !flower || !flower->GameWorld()) return;
    if (owner->m_chain_ref.IsValid() && !flower->GameWorld()->ResolveEntity(owner->m_chain_ref))
    {
        owner->ResetMissingChain();
        return;
    }

    CEntity* first = nullptr;
    if (owner->m_released_from_slot && owner->m_first_target_ref.IsValid())
    {
        first = flower->GameWorld()->ResolveEntity(owner->m_first_target_ref);
        if (first && !first->IsDead() && !first->IsMarkedForDes())
        {
            // 已连接端点不能再次作为目标，Linker 仍需寻找第二个目标或返回轨道。
            SuppressPetalTarget(owner, first);
        }
        else first = nullptr;
    }

    if (!owner->m_released_from_slot)
    {
        MovePetalToOrbitAndAttract(owner, flower, GetOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                                   true, dt);
    } else if (!owner->m_chain_finalized && !owner->m_hidden)
    {
        if (!owner->m_has_released_orbit_angle)
        {
            const florrbt::Vector2f center = GetOrbitCenter(owner, flower);
            const florrbt::Vector2f radial = owner->Pos() - center;
            const float angle = LengthSq(radial) > game_config::entity_collision_epsilon *
                                                       game_config::entity_collision_epsilon
                                    ? std::atan2(radial.y, radial.x)
                                    : flower->GetPetalRotationAngle();
            owner->m_released_orbit_angle_offset = std::atan2(
                std::sin(angle - flower->GetPetalRotationAngle()),
                std::cos(angle - flower->GetPetalRotationAngle()));
            owner->m_has_released_orbit_angle = true;
        }

        const float orbit_distance = GetOrbitDistance(owner, flower);
        const float orbit_angle = flower->GetPetalRotationAngle() + owner->m_released_orbit_angle_offset;
        const florrbt::Vector2f orbit_point =
            GetOrbitCenter(owner, flower) +
            florrbt::Vector2f(std::cos(orbit_angle), std::sin(orbit_angle)) * orbit_distance;
        MovePetalToOrbitPointAndAttract(owner, flower, orbit_point, orbit_distance,
                                        game_config::default_petal_orbit_k, dt);

        // 花朵和释放后的 Linker 分担轨道误差与移动，形成柔性牵引。
        const float coupling = std::clamp(game_config::default_linker_flower_coupling, 0.f, 1.f);
        const florrbt::Vector2f flower_velocity = flower->m_vel;
        owner->m_vel += flower_velocity * coupling;
        const float linker_mass = std::max(game_config::entity_collision_epsilon, owner->Mass());
        const float flower_mass = std::max(game_config::entity_collision_epsilon, flower->Mass());
        const float linker_weight = linker_mass / (linker_mass + flower_mass);
        florrbt::Vector2f reaction = (owner->Pos() - orbit_point) *
                                     std::max(0.f, game_config::default_petal_orbit_k) * coupling * linker_weight;
        const float reaction_speed = Length(reaction);
        const float reaction_limit = std::max(0.f, game_config::default_linker_flower_max_reaction_speed);
        if (reaction_limit > game_config::entity_collision_epsilon && reaction_speed > reaction_limit)
            reaction *= reaction_limit / reaction_speed;
        flower->m_vel += reaction;
    }

    // 视觉连接始终指向首个端点，位移仍可追逐另一目标或轨道。
    if (first)
    {
        const florrbt::Vector2f delta = first->Pos() - owner->Pos();
        if (LengthSq(delta) > game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        {
            owner->FacingAngle() = std::atan2(delta.y, delta.x);
            owner->HasFacing() = true;
        }
    }
}

void CLinkerBehavior::OnPetalSpawned(CPetal* raw_owner, ERarity, CFlower*)
{
    auto* owner = dynamic_cast<CLinkerPetal*>(raw_owner);
    if (!owner) return;
    owner->m_first_target_ref = {};
    owner->m_chain_ref = {};
    owner->m_saved_chain_health = 0.f;
    owner->m_released_orbit_angle_offset = 0.f;
    owner->m_charges_remaining = 2;
    owner->m_released_from_slot = false;
    owner->m_chain_finalized = false;
    owner->m_has_released_orbit_angle = false;
}

void CLinkerBehavior::OnPetalCleared(CPetal* raw_owner, ERarity, CFlower* flower)
{
    auto* owner = dynamic_cast<CLinkerPetal*>(raw_owner);
    if (!owner || !flower || !flower->GameWorld()) return;
    flower->GameWorld()->BreakChainsForEndpoint(*owner);
}

void CLinkerBehavior::OnPetalDestroyed(CPetal* raw_owner, ERarity, CFlower* flower)
{
    auto* owner = dynamic_cast<CLinkerPetal*>(raw_owner);
    if (!owner || !flower || !flower->GameWorld()) return;
    if (!owner->m_chain_finalized && owner->m_chain_ref.IsValid())
        flower->GameWorld()->BreakChainsForEndpoint(*owner);
}

bool CLinkerBehavior::ShouldReloadAfterPetalDestroyed(CPetal* raw_owner) const
{
    const auto* owner = dynamic_cast<const CLinkerPetal*>(raw_owner);
    return !owner || !owner->m_chain_ref.IsValid();
}

void CLinkerBehavior::OnPetalHit(CPetal* raw_owner, ERarity rarity, CEntity* target, float& damage)
{
    damage = 0.f;
    auto* owner = dynamic_cast<CLinkerPetal*>(raw_owner);
    auto* mob = dynamic_cast<CMobBase*>(target);
    if (!owner || !mob || !owner->GameWorld() || mob->IsDead() || mob->IsMarkedForDes()) return;
    if (owner->m_charges_remaining <= 0) return;
    // 不同 Linker 可共享端点，同一条链不能重复连接自身端点。
    if (target == owner->GetOwner()) return;

    CGameWorld* world = owner->GameWorld();
    if (!owner->m_chain_ref.IsValid())
    {
        if (auto* flower = dynamic_cast<CFlower*>(owner->GetOwner()))
        {
            const florrbt::Vector2f center = GetOrbitCenter(owner, flower);
            const auto orbit = GetGlobalOrbitPosition(owner, flower, GetOrbitDistance(owner, flower), true);
            const florrbt::Vector2f radial = orbit ? *orbit - center : owner->Pos() - center;
            const float angle = LengthSq(radial) > game_config::entity_collision_epsilon *
                                                       game_config::entity_collision_epsilon
                                    ? std::atan2(radial.y, radial.x)
                                    : flower->GetPetalRotationAngle();
            owner->m_released_orbit_angle_offset = std::atan2(
                std::sin(angle - flower->GetPetalRotationAngle()),
                std::cos(angle - flower->GetPetalRotationAngle()));
            owner->m_has_released_orbit_angle = true;
        }
        auto chain = std::make_unique<CChainEntity>(world, *owner, *mob, LinkerChainLength(rarity),
                                                    std::max(1.f, owner->Health()),
                                                    game_config::default_linker_chain_elasticity, owner);
        CChainEntity* raw_chain = dynamic_cast<CChainEntity*>(world->InsertEntity(std::move(chain)));
        if (!raw_chain) return;
        owner->m_first_target_ref = mob->GetHandle();
        owner->m_chain_ref = raw_chain->GetHandle();
        owner->m_saved_chain_health = std::max(1.f, owner->Health());
        owner->m_charges_remaining = 1;
        owner->m_released_from_slot = true;
        const florrbt::Vector2f delta = mob->Pos() - owner->Pos();
        if (LengthSq(delta) > game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        {
            owner->FacingAngle() = std::atan2(delta.y, delta.x);
            owner->HasFacing() = true;
        }
        if (auto* flower = dynamic_cast<CFlower*>(owner->GetOwner())) flower->MarkFinalStatsDirty();
        return;
    }

    CEntity* chain_entity = world->ResolveEntity(owner->m_chain_ref);
    auto* chain = dynamic_cast<CChainEntity*>(chain_entity);
    if (!chain || chain->IsBroken() || !owner->m_first_target_ref.IsValid()) return;
    CEntity* first_target = world->ResolveEntity(owner->m_first_target_ref);
    if (!first_target || first_target == mob || chain->HasEndpoint(*mob)) return;
    if (!chain->ConvertEndpoint(*owner, *mob)) return;

    owner->m_chain_finalized = true;
    owner->m_charges_remaining = 0;
    owner->m_released_from_slot = true;
    owner->m_first_target_ref = first_target->GetHandle();
    // Linker 是链条租约持有者，第二次命中时只隐藏，不能立即销毁；实际断链回调再清生命并允许重载。
    owner->m_hidden = true;
    owner->m_vel = { 0.f, 0.f };
    owner->Health() = std::max(1.f, owner->m_final_petal_stats.health);
    owner->CancelDestroy();
    if (auto* flower = dynamic_cast<CFlower*>(owner->GetOwner())) flower->MarkFinalStatsDirty();
}

SFlowerStats CBrokenEggBehavior::GetStats(ERarity rarity) const
{
    SFlowerStats stats = EmptyFlowerStats();
    stats.mult_summoned_health = BrokenEggSummonedHealthMultiplier(rarity);
    stats.mult_summoned_damage = BrokenEggSummonedDamageMultiplier(rarity);
    return stats;
}

SPetalStats CBrokenEggBehavior::GetPetalStats(ERarity) const
{
    SPetalStats stats;
    stats.stack = false;
    stats.health = game_config::default_brokenegg_base_health;
    stats.damage = game_config::default_brokenegg_base_damage;
    stats.reload = game_config::default_brokenegg_reload;
    stats.preload = game_config::default_brokenegg_reload;
    stats.copy = static_cast<int>(game_config::default_brokenegg_copy);
    stats.mass = game_config::default_brokenegg_mass;
    stats.radius = game_config::default_brokenegg_base_radius;
    return stats;
}

void CBrokenEggBehavior::OnTick(CPetal* owner, ERarity, CFlower* flower, float)
{
    MovePetalToOrbit(owner, flower, GetNeutralOrbitDistance(owner, flower), game_config::default_petal_orbit_k,
                   false);
}
