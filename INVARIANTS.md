# FlorrBt Architectural Invariants

> **Purpose:** Rules that must remain true when modifying FlorrBt. These are intended to be checked by developers and AI coding agents before and after changes.
>
> **Scope note:** Items marked **Source-backed** describe implementation behavior. Items marked **Policy** document engineering rules. Re-check the implementation when changing any related subsystem.

## Repository checks

* Keep the shared version, browser handshake and CMake project version aligned. Regenerate shared IDs after enum changes.
* Retain a single runtime fixture session across translation units. Test data must be isolated from live account stores. Preserve failed fixtures for diagnosis.
* Shared maps and tiles are authored under `data/`. Publish only the manifest roots and their dependencies. The static training map and its tileset are client-specific.

## 1. Ownership and identity

### INV-001 — World owns live entities (**Source-backed**)

A live entity belongs to its `CGameWorld` and enters world ownership through the world's insertion/restore mechanisms. Do not create a second independent owner for an entity that is already live in a world.

- Prefer `InsertEntity(std::unique_ptr<CEntity>)` for ownership transfer.
- Do not retain an owning pointer to a live entity outside its world.
- Follow the world's cleanup/removal path; do not manually delete a world-owned entity.

### INV-002 — Entity ID alone is not identity (**Source-backed**)

Entity IDs may be reused. A durable or deferred entity reference must not rely on `id` alone. Use `SEntityHandle` with entity generation and, where available, world ID plus world-instance generation.

Resolve the handle through the current owning world at the point of use. Treat a failed resolution as a normal stale-reference outcome, not as permission to use an old pointer.

### INV-003 — World identity includes instance generation (**Source-backed**)

World IDs may be reused. References to a world-scoped object must distinguish world instances using `SWorldHandle` / world-instance generation. An extension view or deferred operation associated with an old world instance must not act on a replacement instance that happens to reuse the same numeric world ID.

### INV-004 — Deferred work must not capture borrowed gameplay pointers (**Source-backed / Policy**)

For passive-deadline callbacks, delayed tasks, queued cross-world operations, or other work that may run after the current call/frame, capture complete handles or stable record keys and resolve them when executing. Do not capture borrowed `CEntity*`, `CPlayer*`, or controller pointers unless the owning subsystem explicitly guarantees their lifetime for the entire deferred interval.

## 2. World simulation

### INV-005 — World Tick is not reentrant (**Source-backed**)

Do not recursively tick the same world. `CGameWorld::Tick` rejects recursive dispatch and validates frame timing before simulation.

### INV-006 — Preserve the authoritative tick phase order (**Source-backed**)

The established world phase order is behaviorally significant. Do not reorder, skip, or move work between phases without auditing all affected systems and obtaining explicit architectural approval.

Current high-level order:

1. Cleanup / active collection.
2. World rules (`IGameController::OnTick`).
3. Entity Begin.
4. Aggregate-network update / Intent.
5. Forces.
6. Motion.
7. Constraints and related resolution.
8. Environment.
9. Actions.
10. Requests.
11. Entity collision and related resolution/fusion.
12. Effects.
13. Commit conversions/plane changes, clear frame views, cleanup.

The implementation in `src/Server/Game/gameworld.cpp` is authoritative if this summary becomes stale.

### INV-007 — Physics uses simulation time only (**Source-backed**)

Movement, combat, and fixed-step simulation consume `SFrameTime::simulation_dt`. Do not use `real_elapsed_seconds`, wall-clock deltas, or UTC time as a substitute physics/combat delta.

### INV-008 — Choose the correct clock for the job (**Source-backed**)

- Process-local timeout/grace period: `SSteadyDeadline` based on `steady_now`.
- Persisted calendar deadline that must account for downtime: `SUtcDeadline` and its integer `unix_ms` value.
- Simulation timers: use the established simulation-time mechanism for that feature.

Never serialize a `steady_clock::time_point` as a restart-stable deadline. Never persist a remaining duration when the feature's contract requires a calendar deadline across downtime.

### INV-009 — Empty-passive sleep is opt-in and must be safe (**Source-backed**)

A world must not enter `EmptyPassive` merely because it currently appears quiet. The controller must explicitly opt in via `AllowsEmptyWorldSleep()` after implementing passive rule/spawn state. Players, live entities, pending effects, transitions, and other active dependencies must continue to force full simulation according to `CanUseEmptyPassiveTick()`.

Do not broaden sleep eligibility without auditing every entity/system whose behavior depends on ordinary world ticks.

## 3. Controller and transition boundaries

### INV-010 — Keep entity controllers and world controllers distinct (**Source-backed**)

`IController` and its factory are for entity AI/input behavior. `IGameController` and `world_controller_factory` are for world/game-mode rules. Do not register a world mode in the entity-controller factory or move entity AI into the world-mode factory.

### INV-011 — World-mode lifecycle is owned by the world (**Source-backed**)

World controller activation, deactivation, replacement, and mode snapshot behavior must go through the established `CGameWorld` controller lifecycle (`SetController` and the `IGameController` hooks). Do not directly replace or destroy a controller behind the world's back.

### INV-012 — Transition validation is pre-commit; committed hooks are notifications (**Source-backed**)

`ValidatePlayerTransition` is a read-only preflight that may reject a transition. Arrival/departure committed callbacks report an already-committed result; they must not veto, recursively initiate another transition, or destroy transaction participants.

### INV-013 — Scene writes respect the welcome/baseline boundary (**Source-backed**)

World/controller scene data must be written through the constrained `IPlayerSceneWriter` path at the established scene synchronization point. Do not broadcast map state early from transition callbacks or bypass the queued welcome/baseline flow.

## 4. Gameplay state, events, and transactions

### INV-014 — Publish gameplay facts only after the rule commits (**Source-backed**)

`GameplayEvents` carries copied typed facts published after the corresponding gameplay rule commits. Do not publish a completion/reward/defeat fact before the underlying operation has succeeded.

### INV-015 — In-memory event history is not durable storage (**Source-backed**)

The gameplay event stream is bounded and volatile. Persistent quest/reward/account consumers must own durable receipts and reconciliation. Do not treat an event sequence cursor or retained in-memory event as proof of durable completion.

### INV-016 — Interaction provider owns business commit semantics (**Source-backed**)

The interaction service validates the generic interaction boundary (complete handles, actor/target state, world, plane, geometry, range/sight, provider eligibility, and option revision). The provider's `Commit` owns feature-specific resource/cooldown checks, atomic mutation, request deduplication, and durable receipts.

A rejected or throwing commit must not be represented as a successful completion. Do not assume the interaction service deduplicates `request_id`; the documented contract forwards it to the provider.

### INV-017 — Do not bypass canonical gameplay mutation paths (**Policy**)

When a feature already has an authoritative service/path for damage, rewards, inventory, player lifecycle, transitions, or persistence, route changes through that path. Do not add a parallel shortcut that mutates only part of the state or skips required side effects. Before adding a new path, trace and document why the existing path cannot serve the feature.

## 5. Extensions and dependencies

### INV-018 — Extension capabilities remain explicit (**Source-backed**)

Extensions use descriptors and optional capability interfaces. Do not assume every extension supports ticking, persistence, commands, player-state publication, or other capabilities. Check/register the appropriate interface and preserve descriptor scope, stable key, dependencies, and state version.

### INV-019 — Respect extension scope and world configuration (**Source-backed**)

Server-scoped and world-scoped extensions are not interchangeable. World extension views are associated with a complete world identity and configuration. Do not leak world-specific state into global scope or reuse an old world's extension view after restore/replacement.

### INV-020 — Snapshot compatibility is part of the public contract (**Source-backed / Policy**)

When changing persisted or hot-reload state:

- Update capture and restore together.
- Preserve or deliberately migrate prior versions.
- Validate required/missing sections and default-state behavior.
- Resolve entity/world references after restoration using current identities.
- Do not silently discard required state.
- Do not change stable snapshot keys or serialized meaning as an incidental rename/refactor.

Treat snapshot versions, keys, and migrations as compatibility-sensitive interfaces.

## 6. Module boundaries and code organization

### INV-021 — Keep gameplay independent of concrete transport details (**Policy based on existing service interfaces**)

Gameplay code should depend on the established game service interfaces (`IPlayerDirectory`, `IPlayerUpdates`, `IWorldEffects`, `ISceneTransitions`, `IGameWorldResolver`, etc.) rather than reaching into concrete network implementation details. If an exception is necessary, explain why and keep it narrowly scoped.

### INV-022 — Preserve the two controller directory conventions (**Source-backed**)

- New world/game-mode implementations: `src/Server/Game/controllers/<name>/`.
- Open-world controller and Open-only rules/services: `src/Server/Game/gamecontrollers/`.
- Entity AI/input controllers remain in the entity-controller area and use `IController`.

Follow `src/Server/Game/controllers/README.md` for registration, map declarations, parameter schemas, project-file updates, and tests.

### INV-023 — Avoid accidental public contract changes (**Policy**)

Before changing public headers, shared protocol types, command IDs, stable keys, snapshot fields, map paths, or factory registration, search all consumers and compatibility surfaces. Do not rename or repurpose these identifiers as part of unrelated cleanup.

## 7. AI agent change gates

The following changes require a design explanation before implementation. If the user has not explicitly approved the architectural change, stop after presenting the plan and ask for approval:

- Changing entity/world ownership or identity semantics.
- Changing World Tick phase order or fixed-step timing.
- Changing world/controller lifecycle or player transition transaction boundaries.
- Changing network/protocol message layouts or stable command IDs.
- Changing persistence formats, snapshot keys/versions, or restore ordering.
- Changing extension scope, descriptor keys, dependency ordering, or state requirements.
- Introducing a new global mutable state store or cross-module dependency.
- Replacing an established authoritative service with a parallel implementation.

For ordinary feature work, do not over-apply this gate: local algorithms and private implementation details may be changed within existing contracts.

## 8. Required self-check after a substantial change

Before reporting completion, answer:

1. Which invariants above are touched?
2. Who owns every new or modified piece of mutable state?
3. Can any deferred operation outlive the object it references?
4. Does the change alter tick phase, time source, or lifecycle ordering?
5. Does it bypass an existing authoritative service or transaction?
6. Does it affect snapshot/persistence compatibility or extension state?
7. Which tests/build checks were actually run, and what were their results?

If a check was not performed, state that explicitly. Never claim that a test passed unless it was run and passed.
