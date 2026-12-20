# Client expansion handoff — 2026-11-11

Client implementation is in the shared working tree; no commit or push was made. No C++, PlayAgent, generated_ids.js, generated_magic_petal_data.js or version.js was edited by this worker.

## Delivered

- `web/src/entity_presentation.js`: named registry for all 37 new primary mobs and 48 new petals, original SVG component rigs, source-only Cutter gear, corrected Mjölnir asset routing, projectile-kind rendering, authoritative action poses, incarnation/scene isolation, and client-only Tomb decorations. Only Cactus is procedurally drawn; its native palette and fixed world-size concave teeth follow the supplied references. No replacement silhouettes are drawn during loading.
- `web/src/expansion_content.js`: explicit Wiki source IDs mapped by researched names; five original segmented-body assets in addition to primary types. Reserved native enum gaps are excluded.
- `web/src/expansion_petal_info.js`: all expansion card stats/effects, per-copy normalization, fixed Fang 10G health, Blood Stinger totals/self-damage, Pearl/Bean/luck radii, nonstack rules, Lotus exclusion of combat stats, Mecha Antennae/Electric Web comparisons, and the requested Pharaoh/Nazar rules.
- `web/src/game.js`, `petal_info.js`, `ui_codex.js`, `game_ids.js`, `scene_passes.js`: actual main-canvas, equipment, drop/card, tooltip, codex and segment-order integration.
- `web/src/protocol.js`: format 4 = full_states payload followed by action/variant/sequence/elapsedMs/durationMs/aimAngle. Formats 0–3 remain accepted. Explicit Idle clears the action even when sequence remains nonzero. No action time is advanced speculatively.
- `web/assets/expansion/`, `web/assets/sandstorm.svg`, `web/src/asset_manifest.js`: 92 original SVG source records including corrections and segment bodies. All checksummed; no primary source missing; no GIFs. Runtime transforms leave original source bytes unchanged.
- `tools/acquire_expansion_assets.mjs`: repeatable acquisition, hash-verified cache preference, official petal downloads, >=3.1-second Wiki request spacing, source attribution and failure records.
- `tools/test_expansion_client.mjs` and the updated dependency boundary in `tools/test_codex_ui.mjs`.
- `web/tools/expansion-preview.html`, `web/src/expansion_preview.js`: local visual fixture using the production render functions.

## Validation

Twelve selected Node test scripts passed: expansion client, codex UI, scene layers, snapshot identity, snapshot motion, scene boundaries, Moon cards, render pipeline, motion/slot values, death presentation, menu inventory and menu petal motion. Syntax checks passed for modified/new main modules; `git diff --check` found no whitespace errors in client changes.

Mirasim managed Edge performed real-browser checks of all primary SVG decoding (86/86), the production game canvas with 85 new-type fixture entities, original component animation, all 49 new/corrected petal cards (114 decoded card images, zero failures), the cactus reference correction, native Cutter gear, Mjölnir, Sandstorm, inert Tomb and seven projectile variants. This was client-side visual QA, not a claim of complete server gameplay testing.

Screenshots are outside the repo in `D:/VSProject/FlorrBt-backups/client-expansion-qa/`: `native-mobs.jpg`, `native-petals.jpg`, `main-canvas.jpg`, `petal-cards-layout.jpg`, `corrections-native-checked.jpg`. The temporary local preview is served at `http://127.0.0.1:8091/tools/expansion-preview.html`.

## Final Tomb protocol decision

The user canceled the proposed EntityRemnant (0x22) extension and chose the existing brief disappearance/death presentation. No dedicated death notification or terminal-snapshot delivery is required from the parent. An existing explicit death/zero-health snapshot can produce a client fade that uses the standard mob death duration (currently 0.25 seconds) and curve, then automatically deletes itself even offscreen. Repeated dead snapshots cannot extend or restart it; bare visibility removal creates no remnant. Tomb leaves no permanent decoration waiting for a scene change. No 0x22 parser, handler, queue, or tests were added. PlayAgent must copy the final protocol.js with snapshot presentation format 4, but without any 0x22 message.

Card/Domino use original native illustrations, with authoritative variant labels; no alternate face art is invented. Only the base variants are in the documented cached Game_Files source list.

## Card/native stats alignment

Pharaoh Crown now uses `max(1, GetLevel(crownRarity) - 3)`, matching the implemented summon rule: Unique → Mythic, Primordial → Ultra, Expensive → Common. The tooltip names the actual summon rarity and retains the one-second interval.

`tools/test_expansion_card_stats.mjs` differentially checks all 576 expansion type/rarity profiles against the scalar stats functions read from the current C++ source and configuration defaults. It also verifies production tooltip output and the separation of base-copy normalization from talent-added copies. Example: Common Peas with six observed copies still shows damage 15 and durability 5 per copy; Mythic Blood Stinger with four copies shows damage 8100 and durability 1 per copy, with self-damage 303.75 per copy before display rounding.

Other corrections from this audit: Laser body damage 5 plus the separate 50/s beam; native preload times; Blueberries mana cost and zero reload; correct RNG-only luck coverage; Mysterious Stick's four Sandstorms, Totem's kill trigger, Privet Berry's poison trigger and Mecha Missile's Antennae requirement. No protocol change accompanies this update. Cards describe source defaults; this audit does not claim live propagation of server tuning overrides.

## Native Cactus spine correction and action artwork

The earlier approximate green-tooth cactus has been replaced. `cactus_renderer.js` instances the ten original black SVG triangle paths extracted verbatim from the verified Mob_2.svg, preserving their no-stroke fill, shape, radial orientation and fixed world dimensions. Original paint order covers their bases with the green body and outline. Common reference rendering uses both original green paths too; larger bodies increase the number of fixed-size native spines. The source contains no interior spine/speckle paths, and the invented surface flecks were removed. `tools/test_cactus_geometry.mjs` checks source hashes/path identity, exact reference placement, invariant dimensions, outward orientation and painting order. `/tools/cactus-preview.html` provides source/procedural browser comparison.

The invented actionCue arcs/rings/arrows and decorative Electric Web zigzag were removed. Actions use native SVG part transforms only; existing functional lightning effects are unchanged. Expansion tests exercise all actions for all non-Cactus new mobs and reject primitive highlight drawing. Other accepted features and the protocol were not extended.

Verified in managed Edge: `cactus-native-paths-comparison.jpg` compares untouched source / generated Common / overlay, plus equal-zoom bodies with 10/30/90 native spines. Mean channel difference at the reference size was 0.1873/255; the geometry test separately proves exact source-path placement and fixed world dimensions. `native-actions-no-highlights.jpg` shows Windup with native art and no added cue frames. Both screenshots are in `D:/VSProject/FlorrBt-backups/client-expansion-qa/`. The Cactus, expansion client, death presentation, render pipeline and scene layers test scripts all passed. Protocol file hash remains `e37e2319dd5b9981848b2b13c4dc2e19d5d26e59`.
