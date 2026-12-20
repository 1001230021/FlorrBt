# Gameplay facts and interactions

These services run on the authoritative game thread and add no client protocol,
NPC content or Tick phases.

`world.GameplayEvents()` records typed, copied facts after the corresponding rule
commits. `SEnemyDefeated` comes from the once-only defeat path; `SAreaEntered`
comes from successful spawn and cross-world transition completion. Reward code
publishes `SItemGranted` after persistence confirms the grant. The interaction
service publishes `SInteractionCompleted` only when its provider commits.

```cpp
auto batch = world.GameplayEvents().ReadAfter(last_sequence, 128);
// Keep the world {id, generation} with the subscriber cursor. A new world
// instance or batch.history_lost requires the subscriber to reconcile state.
for (const auto& fact : batch.events) {
    std::visit([&](const auto& value) { /* consume an immutable typed value */ }, fact->payload);
    last_sequence = fact->sequence;
}
```

The stream retains 1024 facts per world by default, with at most 256 bytes per
text field. Facts carry their sequence, world instance and map name. Returned
`shared_ptr<const SGameplayFact>` values survive later eviction or entity
removal. Clearing history preserves sequence numbers. Publication invokes no
subscriber callbacks and is independent of `CCombatEventSystem`, which batches
status mutations. This history is volatile; permanent quest/reward consumers
need their own durable business receipts and reconciliation.

To make a server entity interactive, register a shared `IInteractionProvider`
against its complete entity handle:

```cpp
world.Interactions().RegisterProvider(target->GetHandle(), provider);
auto query = world.Interactions().QueryInteractions(actor_handle, target_handle);
if (query.result == EInteractionResult::Available) {
    auto result = world.Interactions().TryInteract(actor_handle, target_handle,
        "harvest", query.options.revision, request_id);
}
```

Providers return an action list and nonzero revision from `QueryOptions`; each
action declares its edge range and optional line of sight. The service checks
complete handle generations, world, actor/target life, plane, finite geometry,
range and sight, then checks provider eligibility and rechecks the selected
option revision before `Commit`. Material walls block material sight; Pallid
sight follows the existing rule that ignores material walls. Providers receive
copied views, and the service resolves current handles after each query. A
provider can consume its target during a successful commit.

`request_id` is forwarded to the provider; this service does **not** deduplicate
repeated requests. `Commit` owns resource/cooldown validation, atomic mutation,
deduplication and any durable receipt. Return true only after committing, or
false without changing gameplay state. Exceptions propagate, and no completion
fact is emitted for a rejected or throwing commit. Registration is removed when
the target is cleaned up, changes handle during transfer, or the world restores.

## Clocks, passive deadlines and world budgets

Live server frames pass `SFrameTime` through the world module. Movement, combat
and the original phase order consume only `simulation_dt` (normally 0.05s).
`steady_now` is for process-local deadlines; `real_elapsed_seconds` measures the
actual gap between server frames; `utc_now` is for calendar deadlines that an
owner persists. Catch-up frames keep the fixed simulation step and measure only
the real time that actually elapsed. `CFrameClock::Sample` accepts explicit
steady/UTC samples for tests. Existing `Tick(float)` entry points remain for
isolated simulation and use that dt as their synthetic elapsed interval.

`SSteadyDeadline::After(seconds, frame.steady_now)` represents request/grace
timeouts. It must not be serialized across a process restart. `SUtcDeadline`
stores `unix_ms`; save that integer with the owning record and reconstruct the
deadline when loading. `Remaining(frame.utc_now)` accounts for elapsed offline
time. The Titan forge cooldown uses this path in hot-reload snapshot section
version 2, with migration from version 1 remaining durations. It does not add a
new cold-start persistence backend. Player mute/world-stay snapshot timers
deduct downtime; their live timers use steady deadlines. Combat talent timers
retain simulation time.

Deadline-driven work can run before world simulation without advancing physics:

```cpp
const auto deadline = SUtcDeadline::After(3600.0, SFrameTime::utc_clock::now());
// Persist deadline.unix_ms in the feature's own record first when required.
const auto timer = world.PassiveDeadlines().Schedule(deadline,
    [world_ref, entity_ref](const SFrameTime& frame) {
        // Resolve complete handles, reconcile the persisted record and enqueue
        // any cross-world mutation through its ordinary boundary service.
        // Never pass frame.real_elapsed_seconds as a physics/combat dt.
    });
world.PassiveDeadlines().Cancel(timer);
```

The queue holds at most 1024 callbacks and returns zero when a task cannot be
scheduled. Callbacks run once in registration order among due tasks, may cancel
other tasks, and may schedule work for a later frame. Recursive dispatch is
ignored. Throwing callbacks propagate to the server failure boundary; the
throwing task is removed and remaining tasks stay registered. The queue is
volatile: persistent owners restore their UTC records and register fresh
callbacks after entity restoration. Controller replacement and entity restore
clear old callbacks. Capture handles or stable record keys and resolve them at
dispatch time; do not capture borrowed entity/controller pointers.

`EmptyPassive` is an explicit world policy. A controller must additionally
override `AllowsEmptyWorldSleep()` after implementing passive rule/spawn state;
the default is false. Any player, live entity, pending effect or transition
forces full simulation. This includes ordinary sleeping mobs, persistent NPCs,
Bosses, projectiles, chains and entities with buffs/dependencies. Due passive
callbacks run before checking eligibility, so spawning an entity wakes the
world for the same frame's fixed step. Existing production controllers stay on
the full simulation path. `SetController` resets the policy to full simulation;
an opting-in controller can select the policy during activation.

`GetTickTelemetry()` records complete-world cost when
`world_tick_telemetry_enabled` is true, independently of phase profiling. It
keeps lifetime count/total/average/max/budget overruns and exact nearest-rank
P95/P99 from the latest 256 frames. `world_tick_budget_ms` is a diagnostic
budget; exceeding it never interrupts a phase. All sequential worlds and the
network/global work still share the server frame deadline. Use `perf`,
`perf worlds` or `perf worlds <world_id>` alongside `world_tick_phase_profile_enabled` to locate hot
worlds before changing scheduling or entity lifecycles.
