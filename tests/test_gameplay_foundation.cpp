#include "test_framework.h"
#include "Server/Game/gameworld.h"
#include "Server/Game/systems/gameplay_events.h"
#include "Server/Game/systems/interaction_service.h"
#include <functional>
#include <limits>
#include <stdexcept>
#include <type_traits>

namespace
{
CEntity* AddActor(CGameWorld& world, florrbt::Vector2f position = {1000.f, 1000.f})
{
    return world.InsertEntity(std::make_unique<CEntity>(&world, position.x, position.y, 5.f,
        MakeMobEntityType(5), ERarity::Common));
}

struct CProvider final : IInteractionProvider
{
    mutable SInteractionOptions options{7, {{"use", 64.f, false}}};
    mutable std::function<void()> query, eligibility;
    std::function<bool()> commit;
    bool eligible = true;
    int commits = 0;
    SInteractionOptions QueryOptions(const SInteractionView&) const override
    { if (query) query(); return options; }
    bool IsEligible(const SInteractionView&, const SInteractionOption&) const override
    { if (eligibility) eligibility(); return eligible; }
    bool Commit(const SInteractionCommit& request) override
    {
        CHECK(request.action_id == "use" && request.option_revision == 7 && !request.request_id.empty());
        ++commits;
        return commit ? commit() : true;
    }
};

struct SInteractionFixture
{
    CGameWorld world{"data/maps/test.tmj", 451};
    CEntity* actor = nullptr;
    CEntity* target = nullptr;
    SEntityHandle actor_ref, target_ref;
    std::shared_ptr<CProvider> provider = std::make_shared<CProvider>();
    SInteractionFixture()
    {
        world.SetController(nullptr);
        world.ClearEntitiesForRestore();
        actor = AddActor(world);
        target = AddActor(world, {1020.f, 1000.f});
        CHECK(actor && target);
        actor_ref = actor->GetHandle(); target_ref = target->GetHandle();
        CHECK(world.Interactions().RegisterProvider(target_ref, provider));
    }
    EInteractionResult Try(std::uint64_t revision = 7)
    { return world.Interactions().TryInteract(actor_ref, target_ref, "use", revision, "request-1"); }
};
}

TEST(GameplayFoundationFactsAreImmutableBoundedAndWorldScoped)
{
    CGameWorld world{"data/maps/test.tmj", 450};
    CGameplayEventStream history(world, 2);
    SItemGranted grant{{{}, "character-1", "scope-1"}, 4, 2, 3, "grant-1", "reward"};
    CHECK(history.Publish(grant) == 1);
    const auto first = history.ReadAfter(0);
    CHECK(first.events.size() == 1);
    if (first.events.empty()) return;
    static_assert(std::is_const_v<std::remove_reference_t<decltype(*first.events.front())>>);
    grant.grant_id = "changed";
    CHECK(std::get<SItemGranted>(first.events.front()->payload).grant_id == "grant-1");
    CHECK(first.events.front()->world.id == 450);
    CHECK(first.events.front()->world.generation == world.GetInstanceGeneration());
    CHECK(first.events.front()->area == "test");
    history.Publish(SAreaEntered{{{}, "character-1", "scope-1"}, {}, "login"});
    history.Publish(SInteractionCompleted{{}, {}, "use", "request-1", 7, "interaction"});
    const auto gap = history.ReadAfter(0, 1);
    CHECK(gap.history_lost && gap.latest_sequence == 3 && gap.events.size() == 1);
    CHECK(gap.events.front()->sequence == 2);
    CHECK(!history.ReadAfter(2).history_lost);
    CHECK(history.ReadAfter(3).events.empty());
    CHECK(history.ReadAfter(99).history_lost);
    CHECK(history.ReadAfter(0, 0).events.empty());
    // Eviction does not invalidate a subscriber's retained immutable value.
    CHECK(std::get<SItemGranted>(first.events.front()->payload).count == 3);
    bool oversized = false;
    try { grant.grant_id.assign(257, 'x'); history.Publish(grant); }
    catch (const std::invalid_argument&) { oversized = true; }
    CHECK(oversized && history.ReadAfter(3).latest_sequence == 3);
    history.Reset();
    CHECK(history.ReadAfter(2).history_lost && history.ReadAfter(2).events.empty());
    CHECK(!history.ReadAfter(3).history_lost);
    CHECK(history.Publish(SAreaEntered{{}, {}, "reload"}) == 4);
    CHECK(history.ReadAfter(3).events.front()->sequence == 4);
}

TEST(GameplayFoundationDefeatPublishesOnceAndIgnoresDespawn)
{
    CGameWorld world{"data/maps/test.tmj", 452};
    world.SetController(nullptr); world.ClearEntitiesForRestore();
    auto* source = AddActor(world), *victim = AddActor(world, {1020.f, 1000.f});
    const auto source_ref = source->GetHandle(), victim_ref = victim->GetHandle();
    victim->TakeDamage(2.f, source, EDamageType::True);
    victim->NotifyDefeatOnce();
    auto facts = world.GameplayEvents().ReadAfter(0);
    CHECK(facts.events.size() == 1);
    if (facts.events.empty()) return;
    const auto& defeat = std::get<SEnemyDefeated>(facts.events.front()->payload);
    CHECK(defeat.source.entity == source_ref && defeat.target == victim_ref && defeat.enemy_type == 5);
    CHECK(defeat.count == 1 && defeat.rarity == ERarity::Common);
    world.FlushEntityRemovals();
    CHECK(world.GameplayEvents().ReadAfter(1).events.empty());
    source->MarkForDestroy(EEntityRemovalReason::Despawned);
    world.FlushEntityRemovals();
    CHECK(world.GameplayEvents().ReadAfter(1).events.empty());
    auto* delayed = AddActor(world);
    delayed->RestoreDamageAttribution(source_ref, false);
    delayed->Health() = 0.f; delayed->MarkForDestroy(EEntityRemovalReason::Defeated);
    delayed->NotifyDefeatOnce();
    facts = world.GameplayEvents().ReadAfter(1);
    CHECK(facts.events.size() == 1);
    if (!facts.events.empty())
    {
        const auto& late = std::get<SEnemyDefeated>(facts.events.front()->payload);
        CHECK(late.source.entity == source_ref && late.source.character_id.empty());
    }
}

TEST(GameplayFoundationInteractionRejectsStaleWorldLifePlaneAndRange)
{
    SInteractionFixture fixture;
    auto& service = fixture.world.Interactions();
    CHECK(service.QueryInteractions(fixture.actor_ref, fixture.target_ref).result == EInteractionResult::Available);
    auto stale = fixture.target_ref; ++stale.generation;
    CHECK(service.TryInteract(fixture.actor_ref, stale, "use", 7, "r") == EInteractionResult::InvalidTarget);
    stale = fixture.target_ref; ++stale.world_instance_generation;
    CHECK(service.TryInteract(fixture.actor_ref, stale, "use", 7, "r") == EInteractionResult::WrongWorld);
    stale = fixture.actor_ref; stale.world_instance_generation = 0;
    CHECK(service.TryInteract(stale, fixture.target_ref, "use", 7, "r") == EInteractionResult::InvalidActor);
    fixture.actor->Health() = 0.f;
    CHECK(fixture.Try() == EInteractionResult::InvalidActor);
    fixture.actor->Health() = 1.f;
    fixture.target->RestorePlaneState(EWorldPlane::Pallid, {});
    // A legacy plane ID must not isolate the target on the shared world layer.
    CHECK(fixture.actor->SharesPlane(*fixture.target));
    CHECK(service.QueryInteractions(fixture.actor_ref, fixture.target_ref).result == EInteractionResult::Available);
    fixture.target->RestorePlaneState(EWorldPlane::Material, {});
    fixture.target->Pos() = {2000.f, 1000.f};
    CHECK(fixture.Try() == EInteractionResult::TooFar);
    fixture.target->Pos().x = std::numeric_limits<float>::quiet_NaN();
    CHECK(fixture.Try() == EInteractionResult::InvalidTarget);
    CHECK(fixture.provider->commits == 0 && fixture.world.GameplayEvents().ReadAfter(0).events.empty());
}

TEST(GameplayFoundationInteractionChecksRevisionEligibilityAndOptionalSight)
{
    SInteractionFixture fixture;
    CHECK(fixture.Try(6) == EInteractionResult::StaleOptions);
    fixture.provider->eligible = false;
    CHECK(fixture.Try() == EInteractionResult::Ineligible);
    fixture.provider->eligible = true;
    fixture.provider->eligibility = [&] { ++fixture.provider->options.revision; };
    CHECK(fixture.Try() == EInteractionResult::StaleOptions);
    fixture.provider->eligibility = {};
    fixture.provider->options.revision = 7;
    CHECK(fixture.world.GetMap() && !fixture.world.GetMap()->walls.empty());
    if (fixture.world.GetMap() && !fixture.world.GetMap()->walls.empty())
    {
        const auto& wall = fixture.world.GetMap()->walls.front();
        fixture.actor->Pos() = {wall.center.x - 1000.f, wall.center.y};
        fixture.target->Pos() = {wall.center.x + 1000.f, wall.center.y};
        fixture.provider->options.actions.front() = {"use", 5000.f, true};
        CHECK(fixture.Try() == EInteractionResult::NoLineOfSight);
        fixture.actor->RestorePlaneState(EWorldPlane::Pallid, {});
        fixture.target->RestorePlaneState(EWorldPlane::Pallid, {});
        CHECK(fixture.Try() == EInteractionResult::NoLineOfSight);
        fixture.actor->RestorePlaneState(EWorldPlane::Material, {});
        fixture.target->RestorePlaneState(EWorldPlane::Material, {});
        fixture.provider->options.actions.front().require_line_of_sight = false;
        CHECK(fixture.Try() == EInteractionResult::Completed);
    }
}

TEST(GameplayFoundationInteractionQueriesCannotRetainInvalidatedEntityPointers)
{
    SInteractionFixture fixture;
    fixture.provider->query = [&] {
        fixture.world.RemoveEntity(fixture.target_ref.id);
        fixture.world.FlushEntityRemovals();
    };
    CHECK(fixture.Try() == EInteractionResult::StateChanged);
    CHECK(fixture.provider->commits == 0);
    CHECK(fixture.world.GameplayEvents().ReadAfter(0).events.empty());
    fixture.provider->query = {};
    auto* replacement = AddActor(fixture.world, {1020.f, 1000.f});
    CHECK(replacement->GetHandle() != fixture.target_ref);
    CHECK(fixture.Try() == EInteractionResult::InvalidTarget);
}

TEST(GameplayFoundationInteractionPublishesOnlyAfterCommitAndCanConsumeTarget)
{
    SInteractionFixture fixture;
    fixture.provider->commit = [] { return false; };
    CHECK(fixture.Try() == EInteractionResult::Rejected);
    CHECK(fixture.world.GameplayEvents().ReadAfter(0).events.empty());
    fixture.provider->commit = []() -> bool { throw std::runtime_error("commit failure"); };
    bool threw = false;
    try { fixture.Try(); } catch (const std::runtime_error&) { threw = true; }
    CHECK(threw && fixture.world.GameplayEvents().ReadAfter(0).events.empty());
    fixture.provider->commit = [&] {
        CHECK(fixture.world.GameplayEvents().ReadAfter(0).events.empty());
        fixture.world.RemoveEntity(fixture.target_ref.id);
        fixture.world.FlushEntityRemovals();
        return true;
    };
    CHECK(fixture.Try() == EInteractionResult::Completed);
    const auto facts = fixture.world.GameplayEvents().ReadAfter(0);
    CHECK(facts.events.size() == 1);
    if (!facts.events.empty())
    {
        const auto& completed = std::get<SInteractionCompleted>(facts.events.front()->payload);
        CHECK(completed.actor.entity == fixture.actor_ref && completed.target == fixture.target_ref);
        CHECK(completed.option_revision == 7 && completed.action_id == "use" && completed.request_id == "request-1");
    }
    CHECK(fixture.world.ResolveEntity(fixture.target_ref) == nullptr);
}

TEST(GameplayFoundationInteractionOwnsRequestValuesAcrossProviderCallbacks)
{
    SInteractionFixture fixture;
    std::string action = "use", request = "original-request";
    fixture.provider->query = [&] { action.clear(); request.clear(); };
    CHECK(fixture.world.Interactions().TryInteract(fixture.actor_ref, fixture.target_ref,
        action, 7, request) == EInteractionResult::Completed);
    const auto facts = fixture.world.GameplayEvents().ReadAfter(0);
    CHECK(facts.events.size() == 1);
    if (!facts.events.empty())
        CHECK(std::get<SInteractionCompleted>(facts.events.front()->payload).request_id == "original-request");
}
