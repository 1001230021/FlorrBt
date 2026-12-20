#include "information_chain.h"
#include "../entity.h"
#include "../entities/mob.h"
#include "../gamecontext.h"
#include "../gameworld.h"
#include "../../../Shared/tools.h"
#include <limits>
#include <numbers>
#include <vector>

namespace
{
constexpr unsigned maximum_mob_jumps = 64;
constexpr unsigned maximum_ground_jumps = 32;
constexpr double minimum_transfer = 0.000000001;

florrbt::Vector2f GroundDestination(const CGameWorld& world, florrbt::Vector2f current,
                                   float angle, unsigned jump)
{
    const float turn = angle + static_cast<float>(jump) * 0.8f;
    const float distance = information_chain::jump_range;
    florrbt::Vector2f destination{current.x + std::cos(turn) * distance,
                                current.y + std::sin(turn) * distance};
    if (const auto* map = world.GetMap())
    {
        const float max_x = std::nextafter(static_cast<float>(map->width * map->tile_width), 0.f);
        const float max_y = std::nextafter(static_cast<float>(map->height * map->tile_height), 0.f);
        destination.x = std::clamp(destination.x, 0.f, std::max(0.f, max_x));
        destination.y = std::clamp(destination.y, 0.f, std::max(0.f, max_y));
    }
    return destination;
}

void DepositGroundBudget(CGameWorld& world, EWorldPlane plane, florrbt::Vector2f start,
                         florrbt::Vector2f end, double budget)
{
    const float size = static_cast<float>(world.GetCellSize());
    const auto center_of = [size](florrbt::Vector2f position) {
        return florrbt::Vector2f{(std::floor(position.x / size) + 0.5f) * size,
                                 (std::floor(position.y / size) + 0.5f) * size};
    };
    const auto impact = center_of(end);
    const auto displacement = end - start;
    const unsigned steps = static_cast<unsigned>(std::clamp(
        std::ceil(Length(displacement) / (size * 0.5f)), 1.f, 256.f));
    std::vector<florrbt::Vector2f> trail;
    trail.reserve(steps);
    for (unsigned step = 0; step < steps; ++step)
    {
        const auto center = center_of(start + displacement * (static_cast<float>(step) / steps));
        if (center != impact && (trail.empty() || trail.back() != center)) trail.push_back(center);
    }
    auto& field = world.DetachmentField();
    const auto deposit = [&](florrbt::Vector2f center, double amount) {
        const float previous = field.Sample(plane, center);
        const float next = static_cast<float>(std::clamp(
            previous + amount * information_chain::terrain_conversion, 0.0, 1.0));
        field.SetCellConcentration(plane, center, next);
    };
    // Half stays at the impact; the remainder marks the traversed terrain.
    // Saturation is absorbed by the world, keeping the signed budget bounded.
    const double impact_budget = trail.empty() ? budget : budget * 0.5;
    deposit(impact, impact_budget);
    if (!trail.empty())
        for (const auto center : trail) deposit(center, (budget - impact_budget) / trail.size());
}

void EmitInformationPath(CEntity& origin, double signed_budget, ERarity source_rarity, float direction,
                         bool directional = false)
{
    CGameWorld* world = origin.GameWorld();
    if (!world || !std::isfinite(signed_budget) || signed_budget == 0.0) return;

    const EWorldPlane plane = origin.Plane();
    const SEntityHandle origin_handle = origin.GetHandle();
    SEntityHandle previous_target = origin_handle;
    florrbt::Vector2f current = origin.Pos();
    float current_radius = std::max(0.f, origin.Radius());
    double remaining = signed_budget;
    std::vector<florrbt::Vector2f> path{current};
    path.reserve(maximum_mob_jumps + maximum_ground_jumps + 1);

    unsigned mob_jumps = 0;
    unsigned ground_jumps = 0;
    while (remaining != 0.0)
    {
        CMobBase* target = nullptr;
        float best_distance = (std::numeric_limits<float>::max)();
        const float range = current_radius + information_chain::jump_range;
        if (mob_jumps < maximum_mob_jumps && std::abs(remaining) >= minimum_transfer)
            world->ForEachEntityInEdgeRange(current, range, [&](CEntity* entity) {
            auto* mob = dynamic_cast<CMobBase*>(entity);
            if (!mob || mob->Plane() != plane || mob->IsDead() || mob->IsMarkedForDes() ||
                mob->GetHandle() == origin_handle || mob->GetHandle() == previous_target ||
                mob->Detachment().phase == EDetachmentPhase::Aggregate) return;
            const int rarity_gap = std::max(0, GetLevel(mob->GetRarity()) - GetLevel(source_rarity));
            const double effective_detachment = std::clamp(
                static_cast<double>(mob->Detachment().value) + mob->Detachment().DeferredDelta(), 0.0, 1.0);
            if (std::abs(information_chain::TransferAmount(remaining, effective_detachment, rarity_gap)) <
                minimum_transfer) return;
            const auto offset = mob->Pos() - current;
            float distance = DistanceSq(current, mob->Pos());
            if (directional && path.size() == 1)
            {
                const float length = std::sqrt(distance);
                const float alignment = length > 0.f
                    ? (offset.x * std::cos(direction) + offset.y * std::sin(direction)) / length : 1.f;
                if (alignment < 0.5f) return;
                distance += (1.f - alignment) * information_chain::jump_range * information_chain::jump_range;
            }
            if (distance < best_distance || (distance == best_distance && target && mob->Id() < target->Id()))
            {
                target = mob;
                best_distance = distance;
            }
            });
        if (target)
        {
            const int rarity_gap = std::max(0, GetLevel(target->GetRarity()) - GetLevel(source_rarity));
            const double effective_detachment = std::clamp(
                static_cast<double>(target->Detachment().value) + target->Detachment().DeferredDelta(), 0.0, 1.0);
            const double requested = information_chain::TransferAmount(remaining, effective_detachment, rarity_gap);
            const double accepted = target->TransferDetachment(requested);
            if (accepted != 0.0)
            {
                remaining -= accepted;
                if (directional)
                {
                    const double terrain_budget = remaining * 0.25;
                    DepositGroundBudget(*world, plane, current, target->Pos(), terrain_budget);
                    remaining -= terrain_budget;
                }
                current = target->Pos();
                current_radius = std::max(0.f, target->Radius());
                previous_target = target->GetHandle();
                path.push_back(current);
                ++mob_jumps;
                continue;
            }
        }

        // The ground is always a receiver. Aggregate large tails within a bounded
        // number of visible hops so a large stored debt cannot stall the world tick.
        const auto destination = GroundDestination(*world, current, direction, ground_jumps);
        current_radius = 0.f;
        ++ground_jumps;
        const bool final_jump = ground_jumps == maximum_ground_jumps || std::abs(remaining) < minimum_transfer * 2.0;
        const double deposited = final_jump ? remaining : remaining * information_chain::transfer_fraction;
        DepositGroundBudget(*world, plane, current, destination, deposited);
        current = destination;
        remaining -= deposited;
        path.push_back(current);
    }

    if (path.size() > 1)
        if (CGameContext* context = world->GameContext())
            context->WorldEffects().BroadcastLightningChain(*world, path, signed_budget > 0.0 ? 2 : 3);
}
}

void EmitInformationChain(CEntity& origin, double signed_budget, ERarity source_rarity)
{
    EmitInformationPath(origin, signed_budget, source_rarity, origin.FacingAngle());
}

void EmitInformationBurst(CEntity& origin, double signed_budget, ERarity source_rarity)
{
    if (!std::isfinite(signed_budget) || signed_budget == 0.0) return;
    const unsigned count = static_cast<unsigned>(std::clamp(3.0 + std::sqrt(std::abs(signed_budget)), 3.0, 8.0));
    const float sector = 2.f * std::numbers::pi_v<float> / count;
    const float rotation = GetLimitedRng(0.f, 2.f * std::numbers::pi_v<float>);
    double remaining = signed_budget;
    for (unsigned branch = 0; branch < count; ++branch)
    {
        const double budget = branch + 1 == count ? remaining : signed_budget / count;
        remaining -= budget;
        const float direction = rotation + sector * branch + GetLimitedRng(-sector * 0.3f, sector * 0.3f);
        EmitInformationPath(origin, budget, source_rarity, direction, true);
    }
}
