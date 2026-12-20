#pragma once

#include "gameplay_events.h"
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

class CGameWorld;

enum class EInteractionResult
{
    Available, Completed, InvalidActor, InvalidTarget, WrongWorld, WrongPlane,
    TooFar, NoLineOfSight, Ineligible, NoProvider, InvalidAction, StaleOptions,
    StateChanged, Rejected,
};

// Providers receive owned values; querying eligibility may not retain borrowed
// entity pointers. The service re-resolves both handles after each query.
struct SInteractionView
{
    SGameplaySubject actor;
    SEntityHandle target;
    florrbt::Vector2f actor_position{}, target_position{};
    float actor_radius = 0.f, target_radius = 0.f;
    EWorldPlane plane = EWorldPlane::Material;
};

struct SInteractionOption
{
    std::string action_id;
    float max_edge_range = 96.f;
    bool require_line_of_sight = false;
    bool operator==(const SInteractionOption&) const = default;
};

struct SInteractionOptions
{
    std::uint64_t revision = 0;
    std::vector<SInteractionOption> actions;
};

struct SInteractionQuery
{
    EInteractionResult result = EInteractionResult::NoProvider;
    SInteractionOptions options;
};

struct SInteractionCommit
{
    SInteractionView view;
    std::string action_id;
    std::uint64_t option_revision = 0;
    std::string request_id;
};

// Register one shared provider per target. NPCs, shops and harvest nodes can
// supply the same contract without adding network/UI behavior here. Commit
// owns its atomic mutation, request deduplication and durable receipts; true
// means committed, false means rejected without mutation. Exceptions propagate
// to the caller and never become a successful InteractionCompleted fact.
// request_id is only forwarded: the service does not deduplicate retries.
class IInteractionProvider
{
  public:
    virtual ~IInteractionProvider() = default;
    virtual SInteractionOptions QueryOptions(const SInteractionView&) const = 0;
    virtual bool IsEligible(const SInteractionView&, const SInteractionOption&) const { return true; }
    virtual bool Commit(const SInteractionCommit&) = 0;
};

class CInteractionService
{
  public:
    explicit CInteractionService(CGameWorld& world) : m_world(world) {}
    bool RegisterProvider(SEntityHandle target, std::shared_ptr<IInteractionProvider> provider);
    void UnregisterProvider(SEntityHandle target);
    void Reset();
    SInteractionQuery QueryInteractions(SEntityHandle actor, SEntityHandle target) const;
    EInteractionResult TryInteract(SEntityHandle actor, SEntityHandle target,
                                   std::string action_id, std::uint64_t option_revision,
                                   std::string request_id);
  private:
    EInteractionResult Capture(const SEntityHandle& actor, const SEntityHandle& target, SInteractionView& view) const;
    EInteractionResult CheckOption(const SInteractionView& view, const SInteractionOption& option) const;
    bool StillCurrent(const SInteractionView& view, const std::shared_ptr<IInteractionProvider>& provider) const;
    CGameWorld& m_world;
    std::unordered_map<SEntityHandle, std::shared_ptr<IInteractionProvider>, SEntityHandleHash> m_providers;
};
