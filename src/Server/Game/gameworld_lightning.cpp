#include "gameworld_internal.h"

using namespace gameworld_detail;

namespace gameworld_detail
{
const CMobBase* ResolveLightningPulseHolder(const CEntity& origin, const CEntity* owner)
{
    const CEntity* current = owner ? owner : &origin;
    std::unordered_set<SEntityHandle, SEntityHandleHash> visited;
    for (int depth = 0; current && depth < 8; ++depth)
    {
        const SEntityHandle ref = current->GetHandle();
        if (ref.IsValid() && !visited.insert(ref).second) break;
        if (const auto* mob = dynamic_cast<const CMobBase*>(current)) return mob;
        const auto* projectile = dynamic_cast<const CProjectile*>(current);
        if (!projectile || !projectile->GetOwner() || projectile->GetOwner() == current) break;
        current = projectile->GetOwner();
    }
    return nullptr;
}

float LightningSourcePulseMultiplier(const CEntity& origin, const CEntity* owner)
{
    return GetPulseLightningDamageMultiplier(ResolveLightningPulseHolder(origin, owner));
}

bool DefaultMagicLightningBoostFilter(const CEntity& entity)
{
    if (dynamic_cast<const ILightningBoostSource*>(&entity)) return true;
    if (const auto* petal = dynamic_cast<const CPetal*>(&entity))
        return petal->GetPetalType() == EPetalType::Lightning || petal->GetPetalType() == EPetalType::Battery;
    return false;
}

float DefaultMagicLightningBoostReader(const CEntity& entity)
{
    float damage = 0.f;
    if (const auto* source = dynamic_cast<const ILightningBoostSource*>(&entity))
        damage = source->LightningBoostDamage();
    else if (const auto* petal = dynamic_cast<const CPetal*>(&entity))
    {
        if (petal->GetPetalType() == EPetalType::Lightning)
            damage = std::max(0.f, petal->m_final_petal_stats.damage);
        else if (petal->GetPetalType() == EPetalType::Battery)
            damage = std::max(0.f, game_config::default_battery_base_damage) *
                     std::pow(std::max(0.f, game_config::default_petal_pow),
                              static_cast<float>(std::max(1, GetLevel(petal->GetRarity())) - 1));
    }

    if (!std::isfinite(damage) || damage <= 0.f) return 0.f;
    return damage * LightningSourcePulseMultiplier(entity, nullptr);
}

ERarity ResolveMagicLightningSourceRarity(const CEntity& origin, const CEntity* owner)
{
    // 魔法闪电优先使用发起花瓣自身稀有度，宿主仅作通用回退来源。
    if (const auto* mob = dynamic_cast<const CMobBase*>(&origin)) return mob->GetRarity();
    if (const auto* petal = dynamic_cast<const CPetal*>(&origin)) return petal->GetRarity();
    if (owner)
    {
        if (const auto* mob = dynamic_cast<const CMobBase*>(owner)) return mob->GetRarity();
        if (const auto* petal = dynamic_cast<const CPetal*>(owner)) return petal->GetRarity();
    }
    return ERarity::Null;
}

float MagicLightningBoostRarityScale(const CEntity& entity, ERarity rarity)
{
    if (rarity == ERarity::Null) return 0.f;
    if (const auto* petal = dynamic_cast<const CPetal*>(&entity))
    {
        if (petal->GetPetalType() == EPetalType::Lightning || petal->GetPetalType() == EPetalType::Battery)
            return std::pow(std::max(0.f, game_config::default_petal_pow),
                            static_cast<float>(std::max(0, GetLevel(rarity) - 1)));
    }
    return 1.f;
}

float LimitMagicLightningBoostToSourceRarity(const CEntity& target, float value, ERarity source_rarity)
{
    if (!std::isfinite(value) || value <= 0.f || source_rarity == ERarity::Null) return 0.f;

    ERarity target_rarity = ERarity::Null;
    if (const auto* mob = dynamic_cast<const CMobBase*>(&target)) target_rarity = mob->GetRarity();
    else if (const auto* petal = dynamic_cast<const CPetal*>(&target)) target_rarity = petal->GetRarity();

    if (target_rarity == ERarity::Null ||
        GetRaritySortRank(target_rarity) <= GetRaritySortRank(source_rarity))
        return value;

    if (const auto* source = dynamic_cast<const ILightningBoostSource*>(&target))
    {
        const float capped = source->LightningBoostDamageAtRarity(source_rarity);
        if (!std::isfinite(capped) || capped < 0.f) return value;
        return capped * LightningSourcePulseMultiplier(target, nullptr);
    }

    const float target_scale = MagicLightningBoostRarityScale(target, target_rarity);
    const float source_scale = MagicLightningBoostRarityScale(target, source_rarity);
    if (!std::isfinite(target_scale) || target_scale <= game_config::entity_collision_epsilon ||
        !std::isfinite(source_scale) || source_scale < 0.f)
        return value;
    return value * std::clamp(source_scale / target_scale, 0.f, 1.f);
}

florrbt::Vector2f RandomLightningPathPoint(const std::vector<florrbt::Vector2f>& points, float max_step)
{
    if (points.empty()) return {};
    max_step = std::max(game_config::entity_collision_epsilon, max_step);

    florrbt::Vector2f heading{};
    float average_step = 0.f;
    int segment_count = 0;
    const size_t first = points.size() > 4 ? points.size() - 4 : 1;
    for (size_t i = first; i < points.size(); ++i)
    {
        const florrbt::Vector2f segment = points[i] - points[i - 1];
        const float length = Length(segment);
        if (length <= game_config::entity_collision_epsilon) continue;
        const float weight = 1.f + static_cast<float>(i - first) * 0.35f;
        heading += segment / length * weight;
        average_step += length;
        ++segment_count;
    }

    if (LengthSq(heading) <= game_config::entity_collision_epsilon)
    {
        const float angle = GetLimitedRng(-game_config::pi, game_config::pi);
        heading = { std::cos(angle), std::sin(angle) };
    }
    else
        heading = NormalizeOrZero(heading);

    const float turn = GetLimitedRng(-game_config::pi * 0.42f, game_config::pi * 0.42f);
    heading = { heading.x * std::cos(turn) - heading.y * std::sin(turn),
                heading.x * std::sin(turn) + heading.y * std::cos(turn) };
    const float observed_step = segment_count > 0 ? average_step / static_cast<float>(segment_count)
                                                   : max_step * 0.72f;
    const float base_step = std::clamp(observed_step, max_step * 0.38f, max_step * 0.92f);
    const float step = base_step * GetLimitedRng(0.72f, 1.08f);
    return points.back() + heading * std::min(step, max_step);
}

} // namespace gameworld_detail

void CGameWorld::ChainLightning(CEntity& origin, float damage, int bounces, CEntity* owner,
                                const std::function<bool(const CMobBase&)>& target_filter)
{
    if (bounces <= 0 || damage <= 0.f) return;

    damage *= LightningSourcePulseMultiplier(origin, owner);

    float humidity = 0.f;
    if (const CGameContext* context = GameContext())
        humidity = context->Extensions().Globals().Find<IWeatherDiurnalView>()->GetWeatherDiurnalSnapshot().meteorology.humidity;
    const float damage_multiplier = lightning_humidity::DamageMultiplier(humidity);
    const float range_multiplier = lightning_humidity::RangeMultiplier(humidity);
    bounces = lightning_humidity::ScaledBounces(bounces, humidity);

    std::vector<florrbt::Vector2f> chain;
    chain.push_back(origin.Pos());

    florrbt::Vector2f current_pos = origin.Pos();
    float current_radius = std::max(0.f, origin.Radius());
    std::unordered_set<SEntityHandle, SEntityHandleHash> struck;
    const SEntityHandle origin_ref = origin.GetHandle();
    const SEntityHandle owner_ref = owner ? owner->GetHandle() : SEntityHandle{};
    const float one_tile = game_config::WorldUnits(256.f);

    bounces = std::min(bounces, k_max_network_lightning_hops);
    for (int bounce = 0; bounce < bounces; ++bounce)
    {
        const float query_radius = current_radius + one_tile * range_multiplier;
        CMobBase* best = nullptr;
        float best_dist_sq = std::numeric_limits<float>::max();

        ForEachEntityInEdgeRange(current_pos, query_radius, [&](const CEntity* entity) {
            const auto* mob = dynamic_cast<const CMobBase*>(entity);
            if (!mob || !origin.SharesPlane(*mob) || mob->IsMarkedForDes() || mob->IsDead()) return;
            if (origin_ref.RefersTo(mob->GetHandle())) return;
            if (owner_ref.RefersTo(mob->GetHandle())) return;
            if (struck.contains(mob->GetHandle())) return;
            if (mob->Team() == (owner ? owner->Team() : origin.Team())) return;
            if (mob->HasState<CNullificationState>()) return;
            if (target_filter && !target_filter(*mob)) return;

            const float dist_sq = DistanceSq(current_pos, mob->Pos());
            const float edge = std::sqrt(dist_sq) - mob->Radius() - current_radius;
            if (edge > one_tile * range_multiplier) return;

            if (dist_sq < best_dist_sq)
            {
                best_dist_sq = dist_sq;
                best = const_cast<CMobBase*>(mob);
            }
        });

        if (!best)
        {
            if (GetLimitedRng(0.f, 1.f) >= 0.5f) break;
            current_pos = RandomLightningPathPoint(chain, one_tile * range_multiplier);
            current_radius = 0.f;
            chain.push_back(current_pos);
            continue;
        }
        struck.insert(best->GetHandle());
        best->TakeDamage(damage * damage_multiplier, owner, EDamageType::Lighting);
        best->m_vel *= std::max(0.f, game_config::chain_lightning_speed_multiplier);
        chain.push_back(best->Pos());
        current_pos = best->Pos();
        current_radius = std::max(0.f, best->Radius());
    }

    if (chain.size() <= 1) return;
    CGameContext* context = GameContext();
    if (!context) return;
    context->WorldEffects().BroadcastLightningChain(*this, chain, 0);
}

void CGameWorld::MagicChainLightning(CEntity& origin, float damage, int boost_bounces, int damage_bounces,
                                     CEntity* owner, const std::function<bool(const CEntity&)>& boost_filter,
                                     const std::function<float(const CEntity&)>& boost_reader,
                                     const std::function<bool(const CMobBase&)>& damage_filter)
{
    boost_bounces = std::max(0, boost_bounces);
    damage_bounces = std::max(0, damage_bounces);
    if (boost_bounces <= 0 && damage_bounces <= 0) return;

    damage = std::isfinite(damage) ? std::max(0.f, damage) * LightningSourcePulseMultiplier(origin, owner) : 0.f;
    float humidity = 0.f;
    if (const CGameContext* context = GameContext())
        humidity = context->Extensions().Globals().Find<IWeatherDiurnalView>()->GetWeatherDiurnalSnapshot().meteorology.humidity;
    const float damage_multiplier = lightning_humidity::DamageMultiplier(humidity);
    const float range_multiplier = lightning_humidity::RangeMultiplier(humidity);
    boost_bounces = lightning_humidity::ScaledBounces(boost_bounces, humidity);
    damage_bounces = lightning_humidity::ScaledBounces(damage_bounces, humidity);

    const std::function<bool(const CEntity&)> accepts_boost =
        boost_filter ? boost_filter : std::function<bool(const CEntity&)>(DefaultMagicLightningBoostFilter);
    const std::function<float(const CEntity&)> read_boost =
        boost_reader ? boost_reader : std::function<float(const CEntity&)>(DefaultMagicLightningBoostReader);
    const ERarity source_rarity = ResolveMagicLightningSourceRarity(origin, owner);
    const SEntityHandle owner_ref = owner ? owner->GetHandle() : SEntityHandle{};
    const int owner_team = owner ? owner->Team() : origin.Team();
    const float one_tile = game_config::WorldUnits(256.f);

    std::vector<florrbt::Vector2f> chain;
    chain.push_back(origin.Pos());
    florrbt::Vector2f current_pos = origin.Pos();
    float current_radius = std::max(0.f, origin.Radius());
    std::unordered_set<SEntityHandle, SEntityHandleHash> visited;
    if (origin.GetHandle().IsValid()) visited.insert(origin.GetHandle());
    if (owner_ref.IsValid()) visited.insert(owner_ref);

    auto in_range = [&](const CEntity& candidate) {
        const float dist_sq = DistanceSq(current_pos, candidate.Pos());
        const float edge = std::sqrt(dist_sq) - candidate.Radius() - current_radius;
        return edge <= one_tile * range_multiplier;
    };

    auto find_boost_target = [&]() -> CEntity* {
        if (boost_bounces <= 0) return nullptr;
        CEntity* best = nullptr;
        float best_dist_sq = std::numeric_limits<float>::max();
        const float query_radius = current_radius + one_tile * range_multiplier;
        ForEachEntityInEdgeRange(current_pos, query_radius, [&](const CEntity* candidate) {
            if (!candidate || !origin.SharesPlane(*candidate) || candidate->IsMarkedForDes() || candidate->IsDead()) return;
            if (!candidate->GetHandle().IsValid() || visited.contains(candidate->GetHandle())) return;
            if (!accepts_boost(*candidate) || !in_range(*candidate)) return;
            const float dist_sq = DistanceSq(current_pos, candidate->Pos());
            if (dist_sq < best_dist_sq)
            {
                best_dist_sq = dist_sq;
                best = const_cast<CEntity*>(candidate);
            }
        });
        return best;
    };

    auto find_damage_target = [&]() -> CMobBase* {
        if (damage_bounces <= 0) return nullptr;
        CMobBase* best = nullptr;
        float best_dist_sq = std::numeric_limits<float>::max();
        const float query_radius = current_radius + one_tile * range_multiplier;
        ForEachEntityInEdgeRange(current_pos, query_radius, [&](const CEntity* candidate) {
            const auto* mob = dynamic_cast<const CMobBase*>(candidate);
            if (!mob || !origin.SharesPlane(*mob) || mob->IsMarkedForDes() || mob->IsDead()) return;
            if (!mob->GetHandle().IsValid() || visited.contains(mob->GetHandle())) return;
            if (mob->Team() == owner_team || mob->HasState<CNullificationState>()) return;
            if (damage_filter && !damage_filter(*mob)) return;
            if (!in_range(*mob)) return;
            const float dist_sq = DistanceSq(current_pos, mob->Pos());
            if (dist_sq < best_dist_sq)
            {
                best_dist_sq = dist_sq;
                best = const_cast<CMobBase*>(mob);
            }
        });
        return best;
    };

    // 用宽整数累加可配置跳数，防止有符号溢出；协议预算需为起点预留一项。
    const std::int64_t requested_hops =
        static_cast<std::int64_t>(boost_bounces) + static_cast<std::int64_t>(damage_bounces);
    const int max_hops = static_cast<int>(
        std::min<std::int64_t>(k_max_network_lightning_hops, requested_hops));
    for (int hop = 0; hop < max_hops && (boost_bounces > 0 || damage_bounces > 0); ++hop)
    {
        CEntity* target = nullptr;
        bool is_boost = false;
        if (boost_bounces > 0)
        {
            target = find_boost_target();
            is_boost = target != nullptr;
            if (!target) target = find_damage_target();
        }
        else
        {
            target = find_damage_target();
            if (!target)
            {
                target = find_boost_target();
                is_boost = target != nullptr;
            }
        }
        if (!target)
        {
            if (GetLimitedRng(0.f, 1.f) >= 0.5f) break;
            current_pos = RandomLightningPathPoint(chain, one_tile * range_multiplier);
            current_radius = 0.f;
            chain.push_back(current_pos);
            if (boost_bounces > 0) --boost_bounces;
            else --damage_bounces;
            continue;
        }

        visited.insert(target->GetHandle());
        if (is_boost)
        {
            // 敌方增幅源先承受当前伤害，再读取其增幅；命中可能改变或销毁来源，顺序不能颠倒。
            if (!CheckTeam(owner_team, target->Team()) && damage > 0.f)
            {
                target->TakeDamage(damage * damage_multiplier, owner, EDamageType::Lighting);
                if (auto* mob = dynamic_cast<CMobBase*>(target))
                    mob->m_vel *= std::max(0.f, game_config::chain_lightning_speed_multiplier);
            }
            const float added = LimitMagicLightningBoostToSourceRarity(*target, read_boost(*target), source_rarity);
            if (std::isfinite(added) && added > 0.f) damage += added;
            --boost_bounces;
        }
        else
        {
            auto* mob = static_cast<CMobBase*>(target);
            if (damage > 0.f) mob->TakeDamage(damage * damage_multiplier, owner, EDamageType::Lighting);
            mob->m_vel *= std::max(0.f, game_config::chain_lightning_speed_multiplier);
            --damage_bounces;
        }
        chain.push_back(target->Pos());
        current_pos = target->Pos();
        current_radius = std::max(0.f, target->Radius());
    }

    if (chain.size() <= 1) return;
    CGameContext* context = GameContext();
    if (!context) return;
    context->WorldEffects().BroadcastLightningChain(*this, chain, 1);
}
