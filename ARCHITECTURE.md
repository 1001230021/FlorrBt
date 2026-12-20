# FlorrBt Architecture

See [the build presets](CMakePresets.json), [test registration](tests/RuntimeTests.cmake),
[tooling guide](tools/README.md) and [CI workflow](.github/workflows/build-server.yml) for executable checks.

## Repository boundaries

* Production C++ lives in `src/`. CI checks the Release codemodel against the Visual Studio project files. The launcher builds its own copy of the shared JSON codec.
* Independent tests can be built from `tests/`. Server cases in `tests/runtime/` share the session in [server_fixture.h](tests/support/server_fixture.h). The detachment field integration suite has a distinct private test access class and a separate executable.
* The Node gateway serves approved paths from `data/`. The static export follows [a list of public map and tile roots](tools/generators/web_data_manifest.json). Client-only overrides live under `web/data/`. Generated files under `build/web/data/` are disposable.
* Test data lives in `artifacts/test-runs/`. Keep local accounts, hot reload snapshots and credentials out of source control and static client exports.

## 1. Architectural overview

FlorrBt is a C++ multiplayer game server organized around a server runtime, modules, game contexts, multiple game worlds, entities, world controllers, gameplay services, extensions, persistence, and transport/networking.

At a high level, the source is arranged as follows:

```text
Launcher
  └── Server runtime (CServer)
        ├── Engine utilities
        ├── Server modules (world, network, console, GUI, ...)
        ├── Persistence / Auth / HotReload / Transport
        └── GameContext
              ├── service interfaces (players, updates, effects, scenes, events, worlds, ...)
              ├── ExtensionRuntime
              └── Worlds
                    ├── GameWorld
                    │     ├── IGameController (world rules / mode)
                    │     ├── Entities and entity controllers
                    │     ├── Gameplay systems
                    │     ├── World terrain / spatial structures
                    │     └── World-scoped extensions
                    └── ...

Shared
  └── Protocol-facing and domain data types shared across components
```

This is a conceptual dependency map, not a claim that every arrow is enforced by the build system. Confirm actual include and call dependencies before refactoring.

## 2. Main source areas

| Path | Observed responsibility |
|---|---|
| `src/Launcher/` | Process entry point / launcher. |
| `src/Engine/` | General-purpose utilities such as console, JSON values, logging, map tools, and spatial hash grid. |
| `src/Shared/` | Shared game, protocol, configuration, identity, math, type, and rule data. |
| `src/Server/server.*` | Server lifecycle, module orchestration, world resolution, server-wide services, timing, telemetry, and hot-reload coordination. |
| `src/Server/Module/` | Runtime modules behind `IModule` (`Init`, `Tick`, `ShutDown`); includes world and network modules. |
| `src/Server/Game/gamecontext.*` | Game-level composition of service interfaces and access to worlds, players, extensions, and population services. |
| `src/Server/Game/gameworld.*` | World state, entity ownership/indexing, simulation, spatial queries, transitions, cleanup, and world-scoped systems. |
| `src/Server/Game/entity.*` | Base entity model, handles, identity, lifecycle-related state, and entity tick contracts. |
| `src/Server/Game/entities/` | Concrete gameplay entities such as mobs, flowers, projectiles, drops, portals, and rituals. |
| `src/Server/Game/entities/petals/` | Petal-specific behavior and integration. |
| `src/Server/Game/controllers/` | Named world/game-mode controllers and their mode-specific implementation. |
| `src/Server/Game/gamecontrollers/` | Open-world controller and Open-specific rules/services. This is distinct from entity AI controllers. |
| `src/Server/Game/controller.*` and `controller_factory.*` | Entity/controller interfaces and factory for entity AI/input controllers. |
| `src/Server/Game/systems/` | Reusable gameplay services and world systems: events, interactions, combat events, terrain, deadlines, character/reward/lifecycle/snapshot services, telemetry, etc. |
| `src/Server/Game/extensions/` and `extension.*` | Capability-based server/world extensions, registration, attachment, dispatch, and extension state. |
| `src/Server/HotReload/` | Snapshot archive and hot-reload state capture/restore. |
| `src/Server/Persistence/` | Durable server/account/registry storage. |
| `src/Server/Auth/` | Account linking, email verification, and OAuth-related services. |
| `src/Server/Transport/` | Transport-related implementation. |
| `src/Server/Debug/`, `DevTools/` | Diagnostics and development tooling. |

### 2.1 Backend implementation boundaries

Gameplay headers use `Shared/gameplay_types.h` and the relevant `Shared/config/*_config.h` declarations. Use `config/values.h` for multiple domains and `config/config_registry.h` for lookup and registration. Keep the compatibility includes out of common gameplay headers.

The world batches `SCombatFeedbackHit` by target and damage kind. The network module filters hits by the observer's plane. `ServerMessage::SCombatHit` aliases that record for source compatibility. The plane stays on the server and does not change packet bytes.

`Engine/map_types.h` defines the in-memory map and surface queries. Gameplay code that transforms checkpoints or computes wall bounds includes `Engine/map_geometry.h`. Only map loading code needs `Engine/map_tools.h`, which brings in the TMJ and JSON parsers. Keep those parser dependencies out of `gameworld.h` and shared test fixtures.

`Shared/game_config.h` and `Shared/network_msg.h` remain compatibility includes. Configuration storage and registration each have a single implementation owner under `Shared/config/`. Wire codecs live under `Shared/protocol/`. Consumers that previously compiled these headers alone must link the corresponding implementation files.

`Game/gameworld_tick.cpp` owns the ordering of world phases. The other `gameworld_*.cpp` files implement operations on that same world. Petal behavior definitions live under `Game/entities/petals/behaviors/`. Mob registration starts in `mob_behavior.cpp` and registers common prototypes before dependent world prototypes. The melee controller, network module, account store and hot reload snapshot code follow the same file split by responsibility. Their private headers share declarations within each module. Existing classes retain ownership and lifetime responsibilities.

## 3. Runtime composition and ownership

### 3.1 Server

`CServer` is the process-level coordinator. Its visible responsibilities include:

- Initializing, ticking, and shutting down registered `IModule` instances.
- Holding references to the world and network modules.
- Owning server-level services such as extension runtime, account-link and report services, data store, and game context.
- Providing world lookup, creation, transfer, and room lifecycle entry points through resolver/service interfaces.
- Managing server tick/frame time, performance telemetry, and hot-reload/restore requests.

Do not assume every gameplay operation belongs in `CServer`. Prefer the existing game/world services and module boundaries where they already express the responsibility.

### 3.2 Modules

`IModule` exposes the lifecycle `Init()`, `Tick(float)`, and `ShutDown()`. Concrete modules are runtime components. `INetworkModule` also implements several service interfaces (player lifecycle notification/directory, chat/party delivery, player updates, world effects, and scene transitions), allowing `CGameContext` to depend on interfaces rather than directly naming the concrete network implementation in those service slots.

Before changing module initialization or tick order, inspect `CServer::InitializeModules`, `TickModules`, and shutdown code in `src/Server/server.cpp`.

### 3.3 Game context

`CGameContext` composes references to service interfaces, including player directory, player updates, world effects, scene transitions, game events, world resolution, unique-petal access, and extension runtime. It is a service boundary between game logic and server facilities.

### 3.4 Worlds and entities

`CGameWorld` owns live entities through its insertion/identity/cleanup mechanisms. The world also owns or coordinates its controller and world-scoped simulation systems. `InsertEntity(std::unique_ptr<CEntity>)` is the explicit ownership-transfer path visible in the interface. Raw-pointer insertion exists as a compatibility/convenience overload; do not infer ownership from a raw pointer without checking its implementation and call site.

Entity IDs can be reused. Entity references therefore use `SEntityHandle`, which carries entity ID, entity generation, world ID, and world-instance generation. Use complete handles for delayed or cross-boundary references; resolve them through the owning world at use time.

## 4. Two different controller concepts

Do not conflate these systems:

1. **Entity controllers** (`IController`, `controller.h`, `controller_factory.h`, and legacy files such as `melee_controller`, `player_controller`, and `ghost_controller`) drive entity AI/input behavior.
2. **World/game-mode controllers** (`IGameController`, `gamecontroller.h`, and `controllers/world_controller_factory.*`) define world rules, activation/deactivation, player spawn/transition policy, mode events, and mode snapshot state.

World-mode implementations belong under `src/Server/Game/controllers/<name>/`, except the Open-world implementation and its Open-only rules/services, which remain under `gamecontrollers/`. Shared mode rules belong under `controllers/shared/` when genuinely used by multiple modes.

The authoritative local guide is `src/Server/Game/controllers/README.md`.

## 5. World simulation and tick phases

`CGameWorld::Tick(const SFrameTime&)` is the world simulation entry point. The source defines the following broad phase order:

1. Initial cleanup and active-entity collection.
2. World controller rules (`IGameController::OnTick`).
3. Entity `Begin` phase.
4. Aggregate-network update and entity `Intent` phase.
5. `Forces`.
6. `Motion` and spatial-position synchronization.
7. `Constraints`, pending psionic damage, chain/carry/body/wall constraints.
8. `Environment`, including detachment-field advancement and spatial synchronization.
9. `Actions`.
10. `Requests`.
11. Entity collision resolution and related fusion/carry/environment synchronization.
12. `Effects`.
13. Detachment conversions, plane changes, frame-view clearing, and final cleanup.

This order is behaviorally significant. Treat it as an architectural contract unless a deliberate redesign is approved and all affected systems are audited. Consult the actual `run_tick_phases` implementation in `gameworld.cpp`; the list above is a guide, not a replacement for source.

`ETickPhase` telemetry labels are defined in `gameworld.h`. Do not reorder phases merely to make a new feature convenient.

## 6. Time model

`SFrameTime` separates three notions of time:

- `simulation_dt`: fixed simulation step consumed by movement/combat and normal world simulation.
- `steady_now` / `real_elapsed_seconds`: process-local elapsed time and deadlines.
- `utc_now`: calendar time suitable for persisted deadlines across process restarts.

Use `SSteadyDeadline` for process-local timeouts; do not serialize its steady-clock point across restarts. Use `SUtcDeadline` and persist its `unix_ms` value for calendar deadlines that must account for downtime. Never substitute `real_elapsed_seconds` for physics/combat `simulation_dt`.

## 7. Gameplay systems and event boundaries

The systems directory contains reusable world/gameplay services. Two important patterns documented in `systems/README.md` are:

- **Gameplay facts:** `world.GameplayEvents()` publishes copied, typed facts after the corresponding gameplay rule commits. The stream is bounded and volatile; it is not a durable transaction log. Persistent consumers need their own durable receipts and reconciliation.
- **Interactions:** `world.Interactions()` validates actor/target handles, world, life state, plane, finite geometry, range, sight, provider eligibility, and option revision. The provider's `Commit` owns business-specific resource/cooldown validation, atomic mutation, deduplication, and durable receipt.

Do not treat event publication as a substitute for committing the underlying gameplay or persistence operation.

## 8. Extensions

Extensions are capability-oriented rather than one mandatory monolithic interface. `CExtension` supplies descriptor/attach/detach behavior; optional interfaces cover ticking, maintenance, commands, persistence, restore boundaries, player state, and client feature descriptions.

`CExtensionRuntime` registers factories, orders dependencies, attaches global or world-scoped instances, dispatches capabilities, and captures/restores extension state. World-scoped extension views are tied to a `SWorldHandle`; stale world-instance identities must not resolve to a replacement world.

When adding an extension:

- Declare a stable descriptor key, scope, state version, dependencies, and whether state is required.
- Keep world-scoped state attached to the correct world identity/configuration.
- Define migration/default-state behavior for optional or missing state.
- Avoid retaining borrowed entity/controller pointers across deferred work.

## 9. Persistence, snapshots, and hot reload

The source contains distinct persistence and snapshot-related areas:

- `Persistence/` for durable server/account/registry data.
- `HotReload/` for process hot-reload snapshot archive and restoration.
- Controller/entity/extension snapshot hooks for their owned state.

Do not assume a world event stream or in-memory timer queue is durable. Snapshot formats and section versions are compatibility contracts. When changing serialized state, inspect capture, restore, version handling, legacy migration, reference resolution, and failure/recovery behavior together.

## 10. Practical change workflow for AI agents

Before changing a feature:

1. Read this document and `INVARIANTS.md`.
2. Read the local README/integration guide for the target subsystem, if present.
3. Trace the implementation and its callers; do not rely on names or comments alone.
4. Identify state ownership, lifecycle, tick phase, and snapshot/persistence effects.
5. Make the smallest coherent change within the existing boundary.
6. Run the narrowest relevant tests/build checks available in the complete checkout.
7. Report modified files, design choices, dependency changes, risks, and actual verification results.

If source contradicts this document, trust the current implementation for describing present behavior, flag the discrepancy, and propose a documentation update. Do not silently change architecture to match stale documentation.
