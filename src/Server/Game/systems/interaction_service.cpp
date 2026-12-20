#include "interaction_service.h"
#include "../gameworld.h"
#include <algorithm>
#include <cmath>

namespace
{
bool ValidOptions(const SInteractionOptions& options)
{
    if (options.revision == 0 || options.actions.size() > 32) return false;
    for (std::size_t i = 0; i < options.actions.size(); ++i)
    {
        const auto& option = options.actions[i];
        if (option.action_id.empty() || option.action_id.size() > 64 ||
            !std::isfinite(option.max_edge_range) || option.max_edge_range < 0.f) return false;
        for (std::size_t j = 0; j < i; ++j)
            if (options.actions[j].action_id == option.action_id) return false;
    }
    return true;
}
}

bool CInteractionService::RegisterProvider(SEntityHandle target, std::shared_ptr<IInteractionProvider> provider)
{
    if (!provider || !target.HasWorldIdentity() || !m_world.ResolveEntity(target)) return false;
    m_providers[target] = std::move(provider);
    return true;
}
void CInteractionService::UnregisterProvider(SEntityHandle target) { m_providers.erase(target); }
void CInteractionService::Reset() { m_providers.clear(); }

EInteractionResult CInteractionService::Capture(const SEntityHandle& actor, const SEntityHandle& target,
                                                SInteractionView& view) const
{
    if (!actor.IsValid() || !actor.HasWorldIdentity()) return EInteractionResult::InvalidActor;
    if (!target.IsValid() || !target.HasWorldIdentity()) return EInteractionResult::InvalidTarget;
    if (actor.world_id != m_world.GetId() || target.world_id != m_world.GetId() ||
        actor.world_instance_generation != m_world.GetInstanceGeneration() ||
        target.world_instance_generation != m_world.GetInstanceGeneration()) return EInteractionResult::WrongWorld;
    const CEntity* source = m_world.ResolveEntity(actor);
    if (!source || source->IsDead() || source->IsMarkedForDes()) return EInteractionResult::InvalidActor;
    const CEntity* destination = m_world.ResolveEntity(target);
    if (!destination || destination->IsDead() || destination->IsMarkedForDes()) return EInteractionResult::InvalidTarget;
    if (source->Plane() != destination->Plane()) return EInteractionResult::WrongPlane;
    if (!std::isfinite(source->Pos().x) || !std::isfinite(source->Pos().y) ||
        !std::isfinite(destination->Pos().x) || !std::isfinite(destination->Pos().y) ||
        !std::isfinite(source->Radius()) || !std::isfinite(destination->Radius()) ||
        source->Radius() < 0.f || destination->Radius() < 0.f) return EInteractionResult::InvalidTarget;
    view = {CaptureGameplaySubject(m_world, actor), target, source->Pos(), destination->Pos(),
            source->Radius(), destination->Radius(), source->Plane()};
    return EInteractionResult::Available;
}

EInteractionResult CInteractionService::CheckOption(const SInteractionView& view, const SInteractionOption& option) const
{
    const double dx = static_cast<double>(view.actor_position.x) - view.target_position.x;
    const double dy = static_cast<double>(view.actor_position.y) - view.target_position.y;
    const double reach = static_cast<double>(option.max_edge_range) + view.actor_radius + view.target_radius;
    if (dx * dx + dy * dy > reach * reach) return EInteractionResult::TooFar;
    if (option.require_line_of_sight && view.plane == EWorldPlane::Material &&
        m_world.SegmentBlockedByWall(view.actor_position, view.target_position))
        return EInteractionResult::NoLineOfSight;
    return EInteractionResult::Available;
}

bool CInteractionService::StillCurrent(const SInteractionView& view,
                                      const std::shared_ptr<IInteractionProvider>& provider) const
{
    SInteractionView current;
    if (Capture(view.actor.entity, view.target, current) != EInteractionResult::Available) return false;
    const auto found = m_providers.find(view.target);
    return found != m_providers.end() && found->second == provider && current.plane == view.plane &&
        current.actor_position == view.actor_position && current.target_position == view.target_position &&
        current.actor_radius == view.actor_radius && current.target_radius == view.target_radius &&
        current.actor.character_id == view.actor.character_id && current.actor.progress_scope == view.actor.progress_scope;
}

SInteractionQuery CInteractionService::QueryInteractions(SEntityHandle actor, SEntityHandle target) const
{
    SInteractionView view;
    const auto state = Capture(actor, target, view);
    if (state != EInteractionResult::Available) return {state};
    const auto found = m_providers.find(target);
    if (found == m_providers.end()) return {EInteractionResult::NoProvider};
    const auto provider = found->second;
    auto offers = provider->QueryOptions(view);
    if (!StillCurrent(view, provider)) return {EInteractionResult::StateChanged};
    if (!ValidOptions(offers)) return {EInteractionResult::InvalidAction};
    SInteractionOptions available{offers.revision};
    auto rejected = EInteractionResult::InvalidAction;
    for (const auto& option : offers.actions)
    {
        auto result = CheckOption(view, option);
        if (result == EInteractionResult::Available && !provider->IsEligible(view, option)) result = EInteractionResult::Ineligible;
        if (!StillCurrent(view, provider)) return {EInteractionResult::StateChanged};
        if (result == EInteractionResult::Available) available.actions.push_back(option);
        else rejected = result;
    }
    return {available.actions.empty() ? rejected : EInteractionResult::Available, std::move(available)};
}

EInteractionResult CInteractionService::TryInteract(SEntityHandle actor, SEntityHandle target,
                                                    std::string action_id, std::uint64_t option_revision,
                                                    std::string request_id)
{
    if (action_id.empty() || action_id.size() > 64 || request_id.empty() || request_id.size() > 128)
        return EInteractionResult::InvalidAction;
    SInteractionView view;
    const auto state = Capture(actor, target, view);
    if (state != EInteractionResult::Available) return state;
    const auto found = m_providers.find(target);
    if (found == m_providers.end()) return EInteractionResult::NoProvider;
    const auto provider = found->second;
    const auto offers = provider->QueryOptions(view);
    if (!StillCurrent(view, provider)) return EInteractionResult::StateChanged;
    if (!ValidOptions(offers)) return EInteractionResult::InvalidAction;
    if (offers.revision != option_revision) return EInteractionResult::StaleOptions;
    const auto option = std::find_if(offers.actions.begin(), offers.actions.end(), [&](const auto& value) {
        return value.action_id == action_id;
    });
    if (option == offers.actions.end()) return EInteractionResult::InvalidAction;
    const auto checked = CheckOption(view, *option);
    if (checked != EInteractionResult::Available) return checked;
    const bool eligible = provider->IsEligible(view, *option);
    if (!StillCurrent(view, provider)) return EInteractionResult::StateChanged;
    if (!eligible) return EInteractionResult::Ineligible;
    // Eligibility may change provider state. Check the revision and selected
    // option again immediately before the mutating call, then re-resolve views.
    const auto current = provider->QueryOptions(view);
    if (!StillCurrent(view, provider)) return EInteractionResult::StateChanged;
    if (!ValidOptions(current) || current.revision != option_revision) return EInteractionResult::StaleOptions;
    const auto selected = std::find(current.actions.begin(), current.actions.end(), *option);
    if (selected == current.actions.end()) return EInteractionResult::StaleOptions;
    if (!provider->Commit({view, action_id, option_revision, request_id})) return EInteractionResult::Rejected;
    m_world.GameplayEvents().Publish(SInteractionCompleted{view.actor, target, action_id, request_id,
                                                         option_revision, "interaction"});
    return EInteractionResult::Completed;
}
