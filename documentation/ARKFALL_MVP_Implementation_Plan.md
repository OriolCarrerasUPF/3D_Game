# ARKFALL: MVP Implementation Plan

**Planning date:** 8 November 2026 · **Last review:** 24 November 2026 (before P04) · **Status update:** 25 November 2026 (P05 done) · **Base layout change:** 27 November 2026 (domes joined by corridors, new step P05B) · **Status update:** 27 November 2026 (P06 done) · **Status update:** 28 November 2026 (P07 done) · **Status update:** 29 November 2026 (P08 done) · **Status update:** 30 November 2026 (P09 done) · **Status update:** 1 December 2026 (P10 done) · **Status update:** 1 December 2026 (P11 implemented; Windows Release build, package and play-through pending)  
**Project:** `repo_compartido/TJE_Framework`  
**Status:** revised technical implementation plan based on the supplied design documents, theory references and inspected framework source. P01–P06 are implemented, including P05B (step reports in `steps_reports/`: [P03_navigation_report.md](steps_reports/P03_navigation_report.md), [P04_camera_ui_report.md](steps_reports/P04_camera_ui_report.md), [P05_production_report.md](steps_reports/P05_production_report.md), [P05B_base_layout_report.md](steps_reports/P05B_base_layout_report.md), [P06_survival_report.md](steps_reports/P06_survival_report.md)); the pre-P03 corrections of 24 November 2026 are recorded in [P02_asset_report.md](steps_reports/P02_asset_report.md). The base layout change of 27 November 2026 and the plan review of 24 November are summarised in the next two sections.

The recommended implementation is a **single-map colony simulation using the existing SDL/OpenGL framework, a 1 m planar navigation grid, autonomous colonist state machines, and JSON-driven scene, scenario, asset, building, colonist and material definitions**.

The framework supplies rendering and resource primitives. The colony simulation, construction, utility calculations, navigation integration, selection, and UI must be built.

Sections A2–A4 describe the framework baseline inspected on 8 November, before P01. The current implementation status and the corrections of the 24 November review are summarised in the next section; the results of completed steps are in their step reports.

## Reading conventions

- **Verified:** observed in the supplied files.
- **Proposed:** a new design, contract, file, parameter, or behavior recommended by this plan.
- **Provisional:** a proposed interpretation of incomplete or conflicting requirements that should be confirmed before tuning is frozen.
- PDF references use physical page numbers, starting at 1.
- Source paths are relative to the repository root unless stated otherwise. Proposed implementation files are rooted in `TJE_Framework/`.
- All new classes and contracts below are proposals unless explicitly identified as existing.

## Base layout change of 27 November 2026 (before P06)

**Team decision:** the base is no longer one fixed rectangle surrounded by walls. As in Planet Base, every interior building is its own closed dome, and the crew joins the domes with corridors. To keep the change affordable, the inside of a dome is not simulated as walkable space:

- A dome is a solid, static model. Its footprint blocks navigation exactly like a P05 building footprint. **Changed in P06 (team decision, 27 Nov 2026): domes are walkable rooms** — see C5.
- A colonist who reaches a dome entrance to work, eat, drink or wait is hidden. The simulation records which dome the colonist is in, and the dome popup lists everyone inside and what they are doing.
- Corridors are roofless and visible, so colonists can be seen walking between the Exit Door and the domes.

Consequences, each applied in the section named:

1. **Inside is built, not fixed (C5, C9.1).** Every cell starts outside. A completed Corridor cell, or a chamber cell of a completed Exit Door, becomes inside. `scenario.json` loses `base.interior` and `base.exitDoors`, and `scene.json` loses the boundary walls, interior floor and door gate.
2. **Corridor building (A6, B1, C8).** Corridor is the only building type added to the MVP's 13. Each record is one walkable 1×1 cell that costs 1 Steel and takes 3 s to build, with no operation. Corridors are **2 cells wide**: the build tool lays 2-cell strips in straight lines, so a metre of corridor is two records.
3. **Exit Door as an airlock (C5, C8).** The Exit Door is no longer built on a fixed socket. It is a 2×3 walkable building placed anywhere outside. Its front row is an outside apron; the two edges between the apron and the chamber are the door crossings; the two chamber rows become inside when it completes and open onto a corridor. It is 2 cells wide, like the corridors.
4. **Domes (C5, C8).** Interior buildings are placed on outside cells next to the base. Their access offsets become entrance candidates, and a candidate on an inside cell is an entrance. Placement needs at least one candidate on a Corridor or Exit Door chamber cell. Work, services and idle waiting use entrances only.
5. **Hidden presence (C2, C6).** A colonist who is present at a dome entrance (working, refilling or waiting) is hidden and counts as inside that dome. Oxygen coverage still counts every living colonist on an inside cell, so the indoor oxygen rules keep their meaning.
6. **Visuals (A5, C5.2).** The Exit Door and the corridor pieces are team-authored Blender models sized for the 1.10 × 1.80 m astronaut: a 1.76 m clear corridor width, 2.20 m clear height and a 1.40 × 2.10 m door. The view places corridor floors, walls, roof arches and junction caps from the inside cells with fixed rules (C5.2) and draws colonists on the passage axis. Interior buildings use a closed dome shell per footprint size at the same scale, tinted per type, with the current machine model as a rooftop marker. These are `buildings.json` visual data, not code.
7. **New step P05B (D).** It goes between P05 and P06, because P06's oxygen, suit-refill and idle rules depend on which cells are inside. P06, P07 and P09 are adjusted: P07 adds corridor drag placement and the check that corridors never enclose part of the exterior.

**What stays:** the grid, BFS, revisions and door crossings; footprints and the quarter-turn transform; reservations, production and inventory; the global power, water and oxygen numbers; the camera, picking and popups. `NavigationGrid` already stores a zone per cell and doors as crossings, and P05 footprints already block their cells with work at adjacent access cells. The change therefore adds a per-cell zone setter, doors registered at completion, the Corridor type, the corridor view rules and a hidden flag in the view.

**Already done on 27 Nov 2026 (before P05B):** the airlock and corridor models (`tools/blender/build_base_modules.py`, `tools/blender/arkfall_base_modules.blend`, exported to `data/arkfall/models/`), their `assets.json` entries, the reference view rules (`tools/base_layout_rules.py`), a `--scene <path>` command-line option and a static dev preview, later replaced by the real base in P05B (`dev/base_layout.json`).

## Review of 24 November 2026 (before P04)

The whole plan was re-checked against the MVP Scope, the GDD and the code on `main` after P03. The product described in B1 and F3 still delivers exactly the MVP Scope: one roofless map with visible iron and copper; pan, rotate and zoom; autonomous Engineers, Miners and Farmers taking the nearest free job; Hunger, Thirst and Oxygen (refill at 20, death at 0); the 13 buildings; power, water and oxygen as global numbers; ore straight into Storage; Landing Pad calls bringing 10 colonists; victory with a completed Haven Beacon (300 Aurite) and 100 living colonists; defeat when everyone on the surface is dead; build menu, resource bar, building popup and colonist popup with need bars. The corrections below remove contradictions and gaps that would have blocked later steps. Each one is applied in the section named.

### Implementation status

| Step | Status | Evidence / notes |
|---|---|---|
| P01 | Done, one item moved | Unified exit path, `Game::~Game`, wheel reset, debug-only F5. Escape still quits the game: P04 turns it into cancel/close and P10 adds the menu. |
| P02 | Done | [P02_asset_report.md](steps_reports/P02_asset_report.md), including the 24 Nov corrections (matrix order, 2-cell door, visual-only walls, generated `scene.json`). |
| P03 | Done | [P03_navigation_report.md](steps_reports/P03_navigation_report.md); 52 headless test cases pass in Debug. |
| P04 | Done | [P04_camera_ui_report.md](steps_reports/P04_camera_ui_report.md); 69 headless test cases pass in Debug. |
| P05 | Done | [P05_production_report.md](steps_reports/P05_production_report.md); 95 headless test cases pass (Linux g++ headless build). |
| P05B | Done | [P05B_base_layout_report.md](steps_reports/P05B_base_layout_report.md); 102 headless test cases pass (Windows Debug). |
| P06 | Done | [P06_survival_report.md](steps_reports/P06_survival_report.md); 119 headless test cases pass (Windows Debug). Need tuning lives in `colonists.json` (`needs`). |
| P07 | Done | [P07_construction_report.md](steps_reports/P07_construction_report.md); 133 headless test cases pass (Windows Debug). Corridors never reserve their neighbours; `enclosed` applies to player orders. |
| P08 | Done | [P08_economy_report.md](steps_reports/P08_economy_report.md); 159 headless test cases pass (Windows Debug), including the two-cell door, 2-cell corridor and airlock-end rules added after review, the 5-slot processors with Engineers on Aurite (construction first), and demand-based work planning with event plans (170 cases). On/Off switch for buildings with an operating cost (not the Exit Door); 300 Aurite reached in `dev/economy.json` at 1545 s. |
| P09 | Next | — |
| P10–P11 | Pending | — |

### Corrections made by this review

1. **Architecture (C1–C3).** `ColonyWorld` is a pure view layer. `Game` owns the headless `ColonySimulation` and the world reads it through `ColonyWorld::syncVisuals(simulation, alpha)`. The old text, where `ColonyWorld` owned the simulation, contradicted the headless-simulation rule. The P03 sync code that lives in `Game` moves into `ColonyWorld` in P04.
2. **Building data (C8, C9.1, P05, P07).** `buildings.json` with all 13 definitions is created in P05, not P07. The old P07 item "remove the duplicate C++ source-of-truth table" implied a C++ table in P05–P06, which contradicted F3 ("no duplicated C++ constants"). The example schema now separates construction workers from operating workers and stores the footprint as `[w, h]` at 0°.
3. **Dev scenarios (C9.1, P05, P07).** `scenario.json` gains `initialInventory`, `cargoCapacity` and `initialBuildings` in P05, and `arkPassengers` and `arrivalDefaultJob` in P09. Dev scenarios live in `data/arkfall/dev/` and are selected with `--scenario`. The 12-colonist cast (4/6/2) is checked by a shipped-data test, not hard-coded in the loader, so dev scenarios can use other casts.
4. **Where colonists drink (C6, C8).** The old "indoor service point" for water was not defined by any of the 13 buildings. Storage access cells now offer the `eat` and `drink` services, declared in `buildings.json` and drawing water from the global flow.
5. **Exit Door and power (C5, C6.1, F3).** C5 and C6.1 contradicted each other. An unpowered door now stays passable, and power plus base oxygen only gate the suit refill. This also removes a deadlock where an all-or-nothing brownout would trap the Engineers who must build the next Solar Panel.
6. **Mines on deposits (C5).** The placement rule forbade any footprint overlapping a deposit, which made mines impossible. A mine's footprint must now contain exactly one free deposit of its resource.
7. **Footprint rotation (C5).** The exact quarter-turn transform is written down, so the placement preview and the commit cannot disagree.
8. **Haven Beacon power (C8).** Power demand is now 0. The Beacon has no operating function in the MVP, and a 5-unit draw at the end of the game could trigger the all-or-nothing brownout for nothing.
9. **Rocket arrivals (C5.1, P09).** Arrivals appear on the free access cells around the called Landing Pad, not at the initial landing cluster. The GDD shortcut (select the pad, press L) is added.
10. **Command timing (C4, C6.1).** C4 said "once per frame" and C6.1 said "at tick start". Commands are now applied once per frame before that frame's ticks, also while paused, so orders never wait for time to pass.
11. **Missing P04 items.** Remove the framework example controls (left-drag rotation, middle-click mouse lock); Escape no longer quits; add pause, which the P04 acceptance already required, optional edge scrolling (GDD), the command queue, picking that returns simulation IDs, the move of view sync into `ColonyWorld`, and an initial view that frames the base and both deposits.
12. **Idle colonists (C6).** Idle colonists with nothing to do no longer stand outside draining their suits; they wait inside the base when it is reachable.
13. **Visual assets (A5, P07).** The Solar Panel uses a small team-authored OBJ instead of procedural geometry, so the pipeline stays OBJ-only. The copper deposit switches to `rock_crystals.obj` in P07, and the remaining building models are copied in P05 and P07.
14. **Title/menu (P10, P11).** The title/menu screen moves to P10, because the outcome panel's Menu button needs it. P11 keeps help, loading feedback, audio and packaging.
15. **Data contracts (C9.1).** The name pool must cover the initial colonists plus `arkPassengers`, instead of a literal 200. `colonists.json` no longer lists role capabilities: `buildings.json` is the only source of role/building compatibility.
16. **Stale statements.** The A2–A4 baseline labels, build/test commands, the file tree, the verification gaps and the milestone status were updated.

## A. Sources Reviewed and Diagnosis

### A1. Source inventory

| Reference | Source and inspection |
|---|---|
| **MVP** | [ARKFALL — MVP Scope](ARKFALL%20%E2%80%94%20MVP%20Scope.pdf): both pages read; scope table and phased extras inspected visually. |
| **GDD** | [ARKFALL — Game Design Document](ARKFALL%20%E2%80%94%20Game%20Design%20Document.pdf): all 11 pages read; core-loop diagram on p. 7 and visual references on pp. 10–11 inspected. |
| **T05** | [Game and Level Design](Theory/5%20-%20Game%20and%20Level%20Design.pdf): 44 pages; pillars, core loop, pacing, prototyping and playtesting. |
| **T06** | [Writing a GDD](Theory/6%20%20-%20Writing%20a%20GDD.pdf): 10 pages; design-document requirements. |
| **T07** | [Basics of CG](Theory/7%20-%20Basics%20of%20CG.pdf): 44 pages; rendering, transforms, shaders, textures and blending. |
| **T08** | [Scene Representation](Theory/8%20-%20Scene%20Representation.pdf): 43 pages; entities, scene graphs, ownership, deferred destruction and scene export. |
| **T09** | [Render Optimization](Theory/9%20-%20Render%20Optimization.pdf): 24 pages; culling, batching, instancing and profiling. |
| **T10** | [World Rendering](Theory/10%20-%20World%20Rendering.pdf): 26 pages; grid environments, modular assets, terrain and sky. |
| **T11** | [Player Controller](Theory/11%20-%20Player%20Controller.pdf): 17 pages; controller/camera separation and indirect control. |
| **T12** | [3D Collisions](Theory/12%20-%203D%20Collisions.pdf): 35 pages; picking, bounding volumes and Coldet. |
| **T13** | [AI](Theory/13%20-%20AI.pdf): 32 pages; state machines and navigation. |
| **T14** | [Assets for Games](Theory/14%20-%20Assets%20for%20Games.pdf): 17 pages; asset integration and placeholders. |
| **T15** | [Physics](Theory/15%20-%20Physics.pdf): 19 pages; collision/physics distinction and simpler alternatives. |
| **T16** | [GUI and HUDs](Theory/16%20-%20GUI%20and%20HUDs.pdf): 19 pages; orthographic UI, input hit testing and render order. |
| **T17** | [Audio](Theory/17%20-%20Audio.pdf): 23 pages; BASS lifecycle and feedback. |
| **T18** | [3D Animations](Theory/18%20-%203D%20Animations.pdf): 43 pages; rigid animation, skinning and conversion workflow. |
| **T19** | [Final project: 3D Game](Theory/19%20-%20Final%20project_%203D%20Game.pdf): 26 pages; evaluation, completeness, deployment and submission. |
| **T20** | [Improving Graphics](Theory/20%20-%20Improving%20Graphics.pdf): 44 pages; lighting, fog, post-processing and visual styles. |
| **T21** | [Particles System](Theory/21%20-%20Particles%20System.pdf): 18 pages; emitters, particle storage and rendering. |
| **T22** | [Beyond EG](Theory/22%20-%20Beyond%20EG.pdf): 21 pages; maintainability, iteration and scope. |

All theory pages were text-extracted and visually surveyed through rendered contact sheets. Relevant project tables and the GDD core-loop diagram were additionally inspected at larger resolution.

Other inspected material:

- [Framework README](../TJE_Framework/README.md), [CMake configuration](../TJE_Framework/CMakeLists.txt), application entry point and game lifecycle.
- Entity, camera, input, mesh, material, texture, shader, audio and animation code.
- Included pathfinding interfaces and implementations.
- Existing [SceneParser header](../TJE_Framework/src/game/scene_parser.h) and [implementation](../TJE_Framework/src/game/scene_parser.cpp), plus the ZIP inventory.
- [Blender scene exporter](../TJE_Framework/data/scene_exporter.py).
- [Kenney license](../assests/License.txt), preview, asset directory inventory, OBJ/MTL structure and GLB animation metadata.
- Existing build-cache locations and Git status.

**Inspection limits:** external videos and linked websites were not watched or opened. FBX, DAE and STL variants were inventoried but not imported into an editor. No asset was rendered through the game, so loader compatibility is established by static inspection, not a completed runtime test.

### A2. Baseline project behavior (8 November 2026, before P01)

The current application:

1. Initializes SDL and creates an OpenGL window/context.
2. Initializes `Input`.
3. Allocates `Game`.
4. Processes SDL events.
5. Calls `Game::update(double)` and `Game::render()`.
6. Displays a rotating textured box, floor grid and GPU statistics.

There is no implemented ARKFALL gameplay.

| Existing implementation | Verified behavior |
|---|---|
| `TJE_Framework/src/main.cpp:85`, `mainLoop()` | Input update, event dispatch, elapsed-time calculation, update and render. |
| `TJE_Framework/src/game/game.cpp:20`, `Game::Game` | Creates camera and loads example resources. |
| `TJE_Framework/src/game/game.cpp:57`, `Game::render` | Clears buffers, sets uniforms, renders and swaps the window. |
| `TJE_Framework/src/framework/entities/entity.cpp:51`, `Entity::getGlobalMatrix` | Uses `model * parent->getGlobalMatrix()`. Preserve this convention. |
| `TJE_Framework/CMakeLists.txt:71–78` | Collects sources from explicitly listed directories, including `src/game`. |
| `TJE_Framework/CMakeLists.txt:136–137` | Requires **C++20**. |

The existing top-level build cache points to an older source location without `repo_compartido`. The nested `build/codex_verify` cache points to the current location. Neither cache proves the current sources compile.

### A3. Framework capability assessment

| Area | Exists | Required work |
|---|---|---|
| Rendering | Meshes, shaders, textures, FBOs, instancing and GPU statistics | Scene rendering adapter, selection/construction visuals, material-compatible shader. |
| Scene representation | `Entity`, parent/children, transforms and traversal | A renderable entity class and explicit ownership policy. |
| Camera | Perspective/orthographic cameras, `lookAt`, projection, ray generation and frustum tests | Strategy camera controller. |
| Input | Keyboard/mouse states, SDL callbacks | Command routing, UI consumption, camera bindings. |
| Collision | `Mesh::testRayCollision`, `testSphereCollision`, Coldet | World picking; construction occupancy and navigation obstacles. |
| Physics | No integrated gameplay physics world found | Kinematic planar movement is sufficient. |
| AI/navigation | Graph-based A*/Dijkstra utilities | A dependable grid navigation layer and colony task logic. |
| Animation | `Skeleton`, `Animation`, `Animator`, skinned rendering | No compatible character animation assets supplied. |
| Audio | BASS wrapper: `Audio::Init`, `Play`, `Stop`, `Destroy` | Initialization, event feedback, audio assets and cleanup corrections. |
| UI | `drawText`, mesh primitives and orthographic camera | Buttons, panels, bars, hit testing and responsive layout. |
| Resources | Static mesh/texture/shader caches | Asset catalog, startup validation and application shutdown. |

Important differences from the slides and current source:

- **`EntityMesh` does not exist** in the supplied entity implementation.
- The parser in `TJE_Framework/src/game` calls **`SceneParser::parse`**, whereas T08 p. 40 illustrates `parseScene`.
- CMake explicitly collects `src/game`; the parser is in the build source set. It currently references a not-yet-defined `EntityMesh` and unfinished tagged-entity logic. P02 must either complete and use it or replace it deliberately; this plan chooses to complete it for the MVP scene file.
- T12 p. 28 describes `Collision` and `EntityCollider`; those classes are absent here.
- T13 p. 21 illustrates `AStarFindPathNoTieDiag`; that function is absent.
- The actual quad contract is `Mesh::createQuad(float center_x, float center_y, float w, float h, bool flip_uvs)`.
- Mesh binary caching uses **`.mbin`** in `Mesh::Get`; do not assume the animation slides' `.wbin` naming.

### A4. Existing code risks

**Navigation:** the included A* implementation sorts `open`, selects its first element, then uses heap removal on the sorted container. This deserves correction and focused testing before reuse. Searches also require explicit state cleanup; `PathFinder::findPath` does not clear previous output or algorithm state.

**Recommendation:** implement a small four-neighbor BFS grid for the MVP. Its edges have equal cost, so BFS gives shortest routes and nearest reachable jobs. This avoids repairing a generic graph library on the critical path. T13 pp. 18–21 and 31 support planar navigation for a flat world.

**Resource lifetime:** `Entity`'s destructor does not delete children. `Game` has no explicit destructor, and `main` never deletes it. The window-close event returns early from `mainLoop`, bypassing its trailing cleanup.

**Input:** `Input::mouse_wheel_delta` is assigned on wheel events but is not reset by `Input::update`. The current middle button toggles mouse locking; this conflicts with strategy-camera dragging.

**Materials:** `Mesh::render` uploads MTL `u_Kd`, `u_Ka`, `u_Ks` and `u_maps`. The sample fragment shader ignores these and always samples a texture.

**OBJ safety:** `MAX_SUBMESH_DRAW_CALLS` is 16. The supplied `alien.obj` has 18 material runs; the OBJ parser writes draw-call entries without a checked limit. Do not batch-load the entire pack.

**Scenario/data integration:** no JSON library or complete JSON data contract currently exists in the framework. The existing `TextParser` is not a JSON parser and is not safe to reuse for JSON. Add a pinned, vendored single-header JSON dependency and keep parsing/validation behind dedicated loaders.

Relevant verified symbols:

- `TJE_Framework/src/framework/extra/pathfinder/AStar.cpp`: `AStar::getPath`, `popOpen`, `clear`.
- `TJE_Framework/src/framework/extra/pathfinder/PathFinder.h`: `findPath`.
- `TJE_Framework/src/graphics/mesh.cpp:226`: `Mesh::render`.
- `TJE_Framework/src/graphics/mesh.cpp:1095`: `Mesh::parseMTL`.
- `TJE_Framework/src/graphics/mesh.cpp:1175`: `Mesh::loadOBJ`.
- `TJE_Framework/src/graphics/mesh.cpp:1720`: `Mesh::Get`.
- `TJE_Framework/src/framework/audio.cpp:54`: `Audio::Destroy`.

**Status after P03 (24 Nov 2026):** navigation is resolved by `NavigationGrid` (BFS, P03). Resource lifetime: `Game::~Game` and the unified exit path are done (P01); cache cleanup remains for P11. Input: the wheel reset is done (P01), but the middle-button mouse lock and left-drag camera rotation are still in `Game` and are removed in P04. Materials: `arkfall_lit.fs` uses the MTL colours (P02). OBJ safety: `MAX_SUBMESH_DRAW_CALLS` was raised to 64 and every write is bounds-checked (P02). JSON: `nlohmann/json` is vendored and all loaders share `json_data` (P02/P03). Audio is untouched (P11).

### A5. Asset inventory and integration

The actual asset directory is named **`assests`**. Preserve it as source material; copy only selected runtime assets into `data`.

| Content | Existing quantity/state |
|---|---|
| OBJ | 153 models, with 153 matching MTL files; referenced MTL files exist. |
| DAE, FBX, GLB, STL | 153 variants per format. |
| GLB animation metadata | All 153 checked: **zero skins and zero animation clips**. |
| PNG | 772 images, including previews and directional renders. |
| Archive | Kenney Space Kit ZIP, 1,702 entries. |
| Game animation assets | No game `.mesh`/`.skanim` character pipeline found. |
| Game audio | No ARKFALL-specific sound set found. |

The pack's local license states CC0. Retain its license in distribution.

Verified scale examples:

- `assests/Models/OBJ format/astronautA.obj`: Y range `0 … 0.7931839`.
- `assests/Models/OBJ format/terrain.obj`: flat XZ square, `−0.5 … +0.5`.
- `assests/Models/OBJ format/platform_large.obj`: width/depth 2, height 0.1.
- Selected models use MTL colors rather than a diffuse-texture atlas.

Use **Y-up, XZ navigation and meters as proposed world units**. Scaling the astronaut uniformly by approximately `2.269` gives a 1.8 m character. Semantic forward direction still needs an in-engine orientation check.

All source candidates below are under `assests/Models/OBJ format/`.

| Gameplay purpose | Existing source candidate | Work required |
|---|---|---|
| Colonist | `astronautA.obj` | Uniform scale; role tint; rigid movement initially. |
| Ground | `terrain.obj` or generated plane | Red palette and map boundary. |
| Corridor | Team-authored `corridor_floor`, `corridor_wall_frame`, `corridor_arch`, `corridor_junction` (done 27 Nov) | Placed by the view rules of C5.2; open arched roof, so colonists stay visible. |
| Dome shell | Team-authored closed dome OBJ/MTL, one per footprint size (2×2, 3×3) | Wraps every interior building at the C5.2 scale (about 2.5–3 m high); tinted per type through `materials.json`; the machine model below sits on top as a small marker. The Greenhouse may keep `greenhouse_dome.obj` only if it is scaled up to that height. |
| Exit Door | Team-authored `airlock` (done 27 Nov) | 2×3 airlock with apron, outer door, chamber and inner frame (C5.2). Replaces `gate_simple.obj` / `gate_complex.obj`. |
| Storage | `barrels.obj` | Footprint and clear label. |
| Oxygenator | `machine_barrel.obj` | Label/color distinction. |
| Water Extractor | `machine_generator.obj` | Label/color distinction. |
| Iron/Copper/Aurite Processor | `machine_generatorLarge.obj` | Three colors and labels; shared geometry acceptable. |
| Iron/Copper deposit | `rock.obj` (iron), `rock_crystals.obj` (copper) | Today both use `rock.obj`, with a copper tint. Copper switches to `rock_crystals.obj` in P07, when mines must be placed on the matching deposit. |
| Mines | Rock + machine composition | Proposed composite placeholder. |
| Greenhouse | Platform + small machine composition | Proposed roofless placeholder; vegetation pending. |
| Solar Panel | Small team-authored OBJ/MTL (tilted panel) in `data/arkfall/models` | Keeps the OBJ-only asset pipeline; no procedural geometry. |
| Landing Pad | `platform_large.obj` composition | Landing tint from `materials.json`. |
| Haven Beacon | `machine_wireless.obj` + `satelliteDish_large.obj` | Proposed composite, visibly larger. |

These are mappings, not claims that the kit contains finished ARKFALL buildings.

### A5.1. Complete OBJ bounds and proposed scale factors

The source pack has 153 OBJ models. The table below measures the axis-aligned extents of every source OBJ model, in source coordinates and Y-up order (X × Y × Z). These raw values are not asserted to be physical metres; the plan maps them to metres by applying the proposed uniform scale. The proposed uniform scale is a visual starting point, not a gameplay footprint. Scale 1.00 deliberately preserves modular pieces, vehicles and decorative variants; small props are allowed to stay smaller than a 1 m cell. Where a model has a specific gameplay use, use its explicit target scale in the following table. Building footprints remain authoritative for occupancy.

The overrides make the building visuals fill roughly 80–85% of their 2×2 m logical footprint where the source model is a compact machine or storage cluster. They do not change the 1 m terrain cell or the 1×1 m corridor floor. Since P05B, interior buildings are drawn inside a closed dome shell and their machine model becomes a smaller rooftop marker; those scales are set in `buildings.json`. The airlock and corridor modules are authored at true scale (C5.2) and keep catalog scale 1. Composite buildings apply component scales in their building visual definition so the same model can be used at different sizes without changing its source mesh.

| OBJ asset | Source dimensions X × Y × Z (source units) | Proposed uniform scale | Vertex count |
|---|---:|---:|---:|
| `alien.obj` | 0.4832 × 0.8432 × 0.33 | 2.135 | 156 |
| `astronautA.obj` | 0.4832 × 0.7932 × 0.33 | 2.269 | 158 |
| `astronautB.obj` | 0.4832 × 0.7932 × 0.33 | 2.269 | 167 |
| `barrel.obj` | 0.2 × 0.25 × 0.1732 | 3.2 | 30 |
| `barrels_rail.obj` | 0.55 × 0.35 × 0.4964 | 1 | 220 |
| `barrels.obj` | 0.55 × 0.35 × 0.4964 | 3.1 | 144 |
| `bones.obj` | 0.8614 × 0.4422 × 0.5821 | 1 | 96 |
| `chimney_detailed.obj` | 0.4 × 2 × 0.4 | 1 | 168 |
| `chimney.obj` | 0.4 × 2 × 0.4 | 1 | 72 |
| `corridor_corner.obj` | 1 × 1 × 1 | 1 | 57 |
| `corridor_cornerRound.obj` | 1 × 1 × 1 | 1 | 209 |
| `corridor_cornerRoundWindow.obj` | 1 × 1 × 1 | 1 | 244 |
| `corridor_cross.obj` | 1 × 1 × 1 | 1 | 84 |
| `corridor_detailed.obj` | 1.2 × 1.1 × 1 | 1 | 84 |
| `corridor_end.obj` | 1 × 1 × 0.5 | 1 | 62 |
| `corridor_open.obj` | 1 × 1 × 1 | 1 | 81 |
| `corridor_roof.obj` | 1 × 0.2414 × 1 | 1 | 24 |
| `corridor_split.obj` | 1 × 1 × 1 | 1 | 64 |
| `corridor_wall.obj` | 0.1 × 0.8 × 1 | 1 | 20 |
| `corridor_wallCorner.obj` | 1 × 0.8 × 1 | 1 | 130 |
| `corridor_window.obj` | 1 × 1 × 1 | 1 | 89 |
| `corridor_windowClosed.obj` | 1 × 1 × 1 | 1 | 97 |
| `corridor.obj` | 1 × 1 × 1 | 1 | 44 |
| `craft_cargoA.obj` | 1.6 × 0.8 × 2.45 | 1 | 134 |
| `craft_cargoB.obj` | 1.5 × 0.9 × 2.5 | 1 | 192 |
| `craft_miner.obj` | 1.8 × 0.7 × 2.6 | 1 | 194 |
| `craft_racer.obj` | 1.2 × 0.75 × 2.0257 | 1 | 142 |
| `craft_speederA.obj` | 2 × 0.8 × 2.1 | 1 | 142 |
| `craft_speederB.obj` | 2 × 0.6 × 2.0257 | 1 | 137 |
| `craft_speederC.obj` | 2.8 × 0.6 × 1.9257 | 1 | 148 |
| `craft_speederD.obj` | 2.8 × 0.9 × 2.2257 | 1 | 163 |
| `crater.obj` | 0.715 × 0.1176 × 0.8256 | 1 | 30 |
| `craterLarge.obj` | 0.886 × 0.12 × 0.886 | 1 | 32 |
| `desk_chair.obj` | 0.15 × 0.2938 × 0.15 | 2.72 | 46 |
| `desk_chairArms.obj` | 0.25 × 0.3438 × 0.15 | 2.33 | 66 |
| `desk_chairStool.obj` | 0.15 × 0.1688 × 0.15 | 2.67 | 40 |
| `desk_computer.obj` | 0.525 × 0.375 × 0.225 | 1.6 | 46 |
| `desk_computerCorner.obj` | 0.75 × 0.375 × 0.75 | 1.6 | 65 |
| `desk_computerScreen.obj` | 0.525 × 0.6375 × 0.225 | 1.25 | 54 |
| `gate_complex.obj` | 1 × 1.013 × 0.5 | 1 | 230 |
| `gate_simple.obj` | 1 × 1.08 × 0.5 | 1 | 106 |
| `hangar_largeA.obj` | 2 × 1 × 3 | 1 | 200 |
| `hangar_largeB.obj` | 2.2 × 1.1 × 3 | 1 | 180 |
| `hangar_roundA.obj` | 3.2712 × 1.5 × 2.833 | 1 | 85 |
| `hangar_roundB.obj` | 3.2712 × 1.8 × 2.833 | 1 | 85 |
| `hangar_roundGlass.obj` | 3.2712 × 1.4 × 2.833 | 1 | 56 |
| `hangar_smallA.obj` | 2 × 1 × 2 | 1 | 140 |
| `hangar_smallB.obj` | 2 × 1 × 2 | 1 | 142 |
| `machine_barrel.obj` | 0.6464 × 0.6 × 0.5155 | 2.6 | 168 |
| `machine_barrelLarge.obj` | 0.7543 × 0.6 × 0.7543 | 2.25 | 98 |
| `machine_generator.obj` | 0.7 × 0.4 × 0.525 | 2.4 | 208 |
| `machine_generatorLarge.obj` | 1 × 0.683 × 1.3 | 1.3 | 65 |
| `machine_wireless.obj` | 0.75 × 0.6 × 0.5 | 3 | 89 |
| `machine_wirelessCable.obj` | 0.75 × 0.8 × 0.6 | 3 | 146 |
| `meteor_detailed.obj` | 0.866 × 0.735 × 0.825 | 1 | 100 |
| `meteor_half.obj` | 0.866 × 0.3675 × 0.75 | 1 | 24 |
| `meteor.obj` | 0.866 × 0.735 × 0.75 | 1 | 36 |
| `monorail_trackCornerLarge.obj` | 1.6 × 0.13 × 1.6 | 1 | 104 |
| `monorail_trackCornerSmall.obj` | 0.6 × 0.13 × 0.6 | 1 | 104 |
| `monorail_trackSlope.obj` | 0.2 × 0.63 × 1 | 1 | 16 |
| `monorail_trackStraight.obj` | 0.2 × 0.13 × 1 | 1 | 16 |
| `monorail_trackSupport.obj` | 0.2 × 0.5 × 0.2 | 1 | 80 |
| `monorail_trackSupportCorner.obj` | 0.2 × 0.5 × 0.2 | 1 | 76 |
| `monorail_trainBox.obj` | 0.5 × 0.8 × 1 | 1 | 52 |
| `monorail_trainCargo.obj` | 0.5 × 0.64 × 1 | 1 | 408 |
| `monorail_trainEnd.obj` | 0.5 × 0.8 × 1 | 1 | 94 |
| `monorail_trainFlat.obj` | 0.5 × 0.25 × 1 | 1 | 44 |
| `monorail_trainFront.obj` | 0.6 × 0.8 × 1.05 | 1 | 121 |
| `monorail_trainPassenger.obj` | 0.5 × 0.8 × 1 | 1 | 84 |
| `pipe_corner.obj` | 0.8464 × 0.6 × 0.8464 | 1 | 42 |
| `pipe_cornerDiagonal.obj` | 0.8464 × 0.6 × 0.8464 | 1 | 24 |
| `pipe_cornerRound.obj` | 0.8464 × 0.6 × 0.8464 | 1 | 176 |
| `pipe_cornerRoundLarge.obj` | 1.8464 × 0.6 × 1.8464 | 1 | 178 |
| `pipe_cross.obj` | 1 × 0.6 × 1 | 1 | 96 |
| `pipe_end.obj` | 0.6928 × 0.6 × 1 | 1 | 41 |
| `pipe_entrance.obj` | 0.9238 × 0.8 × 0.6 | 1 | 63 |
| `pipe_open.obj` | 0.6928 × 0.6 × 1 | 1 | 50 |
| `pipe_rampLarge.obj` | 0.6928 × 1.2 × 2 | 1 | 80 |
| `pipe_rampSmall.obj` | 0.6928 × 0.9 × 2 | 1 | 80 |
| `pipe_ring.obj` | 0.9238 × 0.8 × 1 | 1 | 72 |
| `pipe_ringHigh.obj` | 0.9238 × 1.3 × 1 | 1 | 92 |
| `pipe_ringHighEnd.obj` | 0.9238 × 1.3 × 0.8 | 1 | 91 |
| `pipe_ringSupport.obj` | 0.9238 × 1.3 × 0.4 | 1 | 50 |
| `pipe_split.obj` | 1 × 0.6 × 0.8464 | 1 | 69 |
| `pipe_straight.obj` | 0.6928 × 0.6 × 1 | 1 | 40 |
| `pipe_supportHigh.obj` | 0.4 × 1 × 0.4 | 1 | 20 |
| `pipe_supportLow.obj` | 0.4 × 0.5 × 0.4 | 1 | 20 |
| `platform_center.obj` | 1 × 0 × 1 | 1 | 4 |
| `platform_corner.obj` | 1 × 0.1 × 1 | 1 | 42 |
| `platform_cornerOpen.obj` | 1 × 0.1 × 1 | 1 | 26 |
| `platform_cornerRound.obj` | 1 × 0.1 × 1 | 1 | 158 |
| `platform_end.obj` | 1 × 0.1 × 1 | 1 | 32 |
| `platform_high.obj` | 1 × 1 × 1 | 1 | 100 |
| `platform_large.obj` | 2 × 0.1 × 2 | 1 | 36 |
| `platform_long.obj` | 2 × 0.1 × 1 | 1 | 36 |
| `platform_low.obj` | 1 × 0.5 × 1 | 1 | 76 |
| `platform_side.obj` | 1 × 0.1 × 1 | 1 | 16 |
| `platform_small.obj` | 1 × 0.1 × 1 | 1 | 36 |
| `platform_smallDiagonal.obj` | 1 × 0.1 × 1 | 1 | 35 |
| `platform_straight.obj` | 1 × 0.1 × 1 | 1 | 28 |
| `rail_corner.obj` | 0.9 × 0.25 × 0.9 | 1 | 67 |
| `rail_end.obj` | 0.9 × 0.25 × 0.05 | 1 | 26 |
| `rail_middle.obj` | 1 × 0.25 × 0.05 | 1 | 24 |
| `rail.obj` | 0.8 × 0.25 × 0.05 | 1 | 40 |
| `rock_crystals.obj` | 0.8509 × 0.3375 × 0.8015 | 1.9 | 184 |
| `rock_crystalsLargeA.obj` | 0.8339 × 0.541 × 0.9193 | 1.9 | 194 |
| `rock_crystalsLargeB.obj` | 0.9393 × 0.55 × 0.9321 | 1.9 | 192 |
| `rock_largeA.obj` | 0.9193 × 0.5 × 0.8339 | 1.9 | 90 |
| `rock_largeB.obj` | 0.9278 × 0.5 × 0.9393 | 1.9 | 88 |
| `rock.obj` | 0.8015 × 0.3 × 0.8509 | 1.9 | 88 |
| `rocket_baseA.obj` | 1.8 × 1.6 × 1.8 | 1 | 152 |
| `rocket_baseB.obj` | 1.8 × 1.3 × 1.8 | 1 | 144 |
| `rocket_finsA.obj` | 1.2 × 0.7 × 1.2 | 1 | 96 |
| `rocket_finsB.obj` | 1.2 × 0.7 × 1.2 | 1 | 122 |
| `rocket_fuelA.obj` | 1 × 0.5 × 1 | 1 | 47 |
| `rocket_fuelB.obj` | 1 × 1 × 1 | 1 | 63 |
| `rocket_sidesA.obj` | 1 × 1 × 1 | 1 | 111 |
| `rocket_sidesB.obj` | 1.3 × 1 × 1.3 | 1 | 103 |
| `rocket_topA.obj` | 1 × 0.8 × 1 | 1 | 24 |
| `rocket_topB.obj` | 1 × 1.1 × 1 | 1 | 40 |
| `rocks_smallA.obj` | 0.9372 × 0.1051 × 0.8698 | 1 | 40 |
| `rocks_smallB.obj` | 0.7288 × 0.186 × 0.6988 | 1 | 32 |
| `rover.obj` | 0.3 × 0.3853 × 0.35 | 2.4 | 88 |
| `satelliteDish_detailed.obj` | 0.7 × 0.6165 × 0.7 | 3 | 189 |
| `satelliteDish_large.obj` | 0.8487 × 0.8142 × 0.7369 | 3 | 95 |
| `satelliteDish.obj` | 0.6884 × 0.6165 × 0.5665 | 3 | 132 |
| `stairs_corner.obj` | 0.6 × 0.5 × 0.6 | 1 | 155 |
| `stairs_short.obj` | 0.3 × 0.275 × 0.4 | 1 | 74 |
| `stairs.obj` | 0.3 × 0.5 × 0.7 | 1 | 116 |
| `structure_closed.obj` | 1 × 1 × 1 | 1 | 104 |
| `structure_detailed.obj` | 1 × 1 × 1 | 1 | 108 |
| `structure_diagonal.obj` | 1 × 1 × 1 | 1 | 156 |
| `structure.obj` | 1 × 1 × 1 | 1 | 84 |
| `supports_high.obj` | 0.825 × 1 × 0.825 | 1 | 148 |
| `supports_low.obj` | 0.825 × 0.5 × 0.825 | 1 | 92 |
| `terrain_ramp.obj` | 1 × 0.5 × 1 | 1 | 6 |
| `terrain_rampLarge_detailed.obj` | 1 × 0.5 × 2 | 1 | 12 |
| `terrain_rampLarge.obj` | 1 × 0.5 × 2 | 1 | 6 |
| `terrain_roadCorner.obj` | 1 × 0 × 1 | 1 | 56 |
| `terrain_roadCross.obj` | 1 × 0 × 1 | 1 | 36 |
| `terrain_roadEnd.obj` | 1 × 0 × 1 | 1 | 34 |
| `terrain_roadSplit.obj` | 1 × 0 × 1 | 1 | 90 |
| `terrain_roadStraight.obj` | 1 × 0 × 1 | 1 | 12 |
| `terrain_side.obj` | 1 × 0.5 × 1 | 1 | 4 |
| `terrain_sideCliff.obj` | 1 × 0.5 × 1 | 1 | 11 |
| `terrain_sideCorner.obj` | 1 × 0.5 × 1 | 1 | 11 |
| `terrain_sideCornerInner.obj` | 1 × 0.5 × 1 | 1 | 10 |
| `terrain_sideEnd.obj` | 1 × 0.5 × 1 | 1 | 9 |
| `terrain.obj` | 1 × 0 × 1 | 1 | 4 |
| `turret_double.obj` | 0.9 × 0.7 × 0.6 | 1.8 | 442 |
| `turret_single.obj` | 0.6 × 0.9 × 0.7 | 1.8 | 174 |
| `weapon_gun.obj` | 0.1 × 0.225 × 0.35 | 1 | 36 |
| `weapon_rifle.obj` | 0.1 × 0.275 × 0.5 | 1 | 54 |

Proposed gameplay visual scales and resulting world-space bounds (m):

| Gameplay visual | Source OBJ dimensions X × Y × Z | Scale | Resulting visual dimensions X × Y × Z (m) | Target/logical fit |
|---|---:|---:|---:|---|
| Colonist (`astronautA.obj`) | 0.4832 × 0.7932 × 0.33 | 2.269 | 1.0963 × 1.7997 × 0.7488 | 1.8 m human height; keep current value |
| Storage (`barrels.obj`) | 0.55 × 0.35 × 0.4964 | 3.1 | 1.705 × 1.085 × 1.5389 | 2×2 cells; 1.7 m max horizontal span |
| Oxygenator (`machine_barrel.obj`) | 0.6464 × 0.6 × 0.5155 | 2.6 | 1.6807 × 1.56 × 1.3402 | 2×2 cells; 1.7 m max horizontal span |
| Water Extractor (`machine_generator.obj`) | 0.7 × 0.4 × 0.525 | 2.4 | 1.68 × 0.96 × 1.26 | 2×2 cells; 1.7 m max horizontal span |
| Processors / Mine machinery (`machine_generatorLarge.obj`) | 1 × 0.683 × 1.3 | 1.3 | 1.3 × 0.8879 × 1.69 | 2×2 cells; 1.7 m max horizontal span |
| Iron deposit (`rock.obj`) | 0.8015 × 0.3 × 0.8509 | 1.9 | 1.5228 × 0.57 × 1.6168 | 1.6–1.7 m deposit marker |
| Copper deposit (`rock_crystals.obj`) | 0.8509 × 0.3375 × 0.8015 | 1.9 | 1.6168 × 0.6413 × 1.5228 | 1.6–1.7 m deposit marker |
| Haven Beacon core (`machine_wireless.obj`) | 0.75 × 0.6 × 0.5 | 3 | 2.25 × 1.8 × 1.5 | 4×4 landmark composition |
| Haven Beacon dish (`satelliteDish_large.obj`) | 0.8487 × 0.8142 × 0.7369 | 3 | 2.5461 × 2.4426 × 2.2106 | 4×4 landmark composition |
| Exit Door (`airlock.obj`, team-authored) | 2 × 3.19 × 2.95 | 1 | 2 × 3.19 × 2.95 | 2×3 airlock (27 Nov); 1.40 × 2.10 m door for the 1.10 × 1.80 m colonist (C5.2) |
| Corridor wall (`corridor_wall_frame.obj`, team-authored) | 0.12 × 2.42 × 1 | 1 | 0.12 × 2.42 × 1 | 1 m wall segment on a corridor edge that faces the outside (C5.2) |
| Corridor arch / junction (`corridor_arch.obj`, `corridor_junction.obj`) | 2 × 0.62 × 0.08 / 2.12 × 3.12 × 2.12 | 1 | same | roof over a straight 2-cell row / over a 2×2 junction block (C5.2) |
| Terrain (`terrain.obj`) | 1 × 0 × 1 | 1 | 1 × 0 × 1 | 1×1 m terrain cell; retain current fit |
| Corridor floor (`corridor_floor.obj`, team-authored) | 1 × 0.1 × 1 | 1 | 1 × 0.1 × 1 | 1×1 m floor under each corridor cell (replaces the 2×2 `platform_large` interior floor, P05B) |
| Human-scale furniture (if selected) (`desk_chair.obj`) | 0.15 × 0.2938 × 0.15 | 2.72 | 0.408 × 0.799 × 0.408 | about 0.8 m chair height |
| Human-scale furniture (if selected) (`desk_chairArms.obj`) | 0.25 × 0.3438 × 0.15 | 2.33 | 0.5825 × 0.8009 × 0.3495 | about 0.8 m chair height |
| Human-scale furniture (if selected) (`desk_chairStool.obj`) | 0.15 × 0.1688 × 0.15 | 2.67 | 0.4005 × 0.4506 × 0.4005 | about 0.45 m stool height |
| Human-scale furniture (if selected) (`rover.obj`) | 0.3 × 0.3853 × 0.35 | 2.4 | 0.72 × 0.9246 × 0.84 | about 0.9 m utility rover height |
| Alien colonist (if selected) (`alien.obj`) | 0.4832 × 0.8432 × 0.33 | 2.135 | 1.0316 × 1.8002 × 0.7046 | 1.8 m actor height |

Every asset with scale 1.00 in the inventory keeps its source size. This is intentional for the 1 m corridor/platform/pipe/rail modules, 2 m floor/hangar modules, vehicles and small scene props. Do not enlarge them just to fill a cell. The >1.00 entries are explicit actor, building-visual, deposit or human-scale prop suggestions; variants are listed individually so interchangeable models keep a consistent size. For any later use, set the effective scale in the building visual composition or scene instance, preserve the shared source mesh, and verify it beside the 1.8 m astronaut before locking the JSON value.


### A6. Conflicts and provisional interpretations

| Issue | Interpretation for this plan |
|---|---|
| MVP p. 2 says the full GDD has 19 buildings and six needs | The GDD lists **21 buildings**, five needs and separate Health. MVP's explicit list of **13 buildings/three jobs/three needs** controls this version. |
| Rocket: 10 passengers in MVP versus up to 5 in GDD | Use 10 per accepted call; retain the GDD's finite passenger pool provisionally. |
| MVP says “100 colonists” | Count living surface colonists; no Health requirement. |
| Beacon wording could imply population is a construction cost | Charge 300 Aurite; population is a victory predicate and is never consumed. Check both predicates regardless of order, following GDD p. 8. |
| MVP oxygen wording compresses base, mine and suit oxygen | Keep three supply contexts. Mine supply is local to working Miners, not pooled into base capacity. |
| Starting resources, rates, footprints and construction times are unspecified | Use the explicit provisional tuning below; keep it centralized. |
| GDD starts with no base | Start with no constructed buildings and a finite landing-cargo inventory. |
| MVP postpones lore; T19 requires completeness | Separate the playable MVP from the academic delivery gate. A simple title/help screen is sufficient initially; narrative presentation remains later. |
| GDD: the crew builds the sealed base from nothing; the MVP building list has no wall or corridor building | **Team decision (27 Nov 2026), replacing the pre-placed rectangle:** the crew builds the base as separate domes joined by corridors, in the style of Planet Base. Corridor is the only building added to the MVP's 13; it has no operation. |
| MVP "one roofless map" versus closed domes | The map and the corridors have no roof, so colonists walking between buildings stay visible. Domes are closed shells: a colonist inside one is hidden and listed in its popup. Visible dome interiors (roof fading) stay deferred. |
| GDD: suits refill at a powered door, but passage is not tied to power | An unpowered Exit Door can still be crossed; only the suit refill needs power and base oxygen. |
| Neither the MVP nor the GDD's MVP subset says where colonists drink (the GDD's Water Deposit is deferred) | Storage access cells serve food and water (`eat`/`drink` services in `buildings.json`); water comes from the global flow. |
| MVP "Haven Beacon built" gives the Beacon no operating function | The Beacon draws no power, so completing it cannot cause a brownout. |
| Rocket arrivals: the GDD lands them at the Landing Pad | Arrivals appear on the free access cells around the called Landing Pad. |

## B. Verifiable MVP Scope

### B1. Requirements

| ID | Player-visible behavior | Source | Systems/assets | Observable completion criterion |
|---|---|---|---|---|
| **MVP-01** | One roofless map; both deposit types visible immediately | MVP p. 1 | Map, terrain, deposits | New run exposes iron and copper without scouting. |
| **MVP-02** | Pan, rotate and zoom the strategy camera | MVP p. 1; GDD p. 9 | Camera/input | Controls remain usable at zoom limits and after resize. |
| **MVP-03** | Select colonists/buildings and inspect them | MVP pp. 1–2 | Picking, UI | Nearest visible clicked object opens the correct popup; colonists inside a dome are selected from its occupant list. |
| **MVP-04** | Place all 13 building types, and the corridors that join the domes | MVP p. 1; team decision 27 Nov 2026 | Build menu, placement, Engineer construction | Valid paid blueprints are completed by Engineers; invalid placements explain rejection. |
| **MVP-05** | Colonists move autonomously and take nearest free eligible jobs | MVP p. 1 | Navigation, reservations, AI | Workers route around obstacles and never exceed job capacity. |
| **MVP-06** | Assign Engineer, Miner or Farmer through colonist popup | MVP p. 1 | UI commands, task reassignment | Changing role releases the previous task and updates appearance/status. |
| **MVP-07** | Hunger, Thirst and Oxygen trigger refill at 20; zero is fatal | MVP p. 1 | Needs, services, death | Workers interrupt work, seek valid services and die if a lethal need reaches zero. |
| **MVP-08** | Electricity, water and oxygen availability affect operation | MVP p. 1; GDD pp. 3–7 | Utility accounting | Power/water shortage stops dependent systems and appears in HUD/status. |
| **MVP-09** | Staffed powered mines add ore directly to shared Storage | MVP p. 1 | Deposits, mining, inventory | No output without a present Miner/power/storage capacity; no hauling required. |
| **MVP-10** | Miners process iron→Steel, copper→Components, then Steel+Components→Aurite | MVP core loop; GDD pp. 3, 5–6 | Recipes, processing | Inputs are consumed exactly once; required staff and power gate production. |
| **MVP-11** | Farmers grow vegetables in powered, watered Greenhouses | MVP p. 1; GDD p. 5 | Farming, food supply | Vegetables replenish Storage and are consumed by hungry colonists. |
| **MVP-12** | Landing Pad action brings 10 colonists | MVP p. 1 | Arrival command, spawn placement | One activation adds one batch; new colonists enter normal simulation. |
| **MVP-13** | Complete Beacon with 300 Aurite and reach 100 living colonists to win | MVP p. 1 | Construction, outcome state | Either ordering of the two conditions produces victory. |
| **MVP-14** | Lose when every surface colonist is dead | MVP p. 1 | Death, outcome state | Final death shows defeat and stops simulation. |
| **MVP-15** | Build menu, resource bar, building popup and colonist need bars | MVP p. 2 | UI | All named panels are interactive and reflect current state. |

### B2. Outside the gameplay MVP

Rest, Happiness, injuries, Medic/Hospital, medicinal plants, planting slots, storms, day/night, batteries, wind turbines, repair/cleaning, manual hauling, priorities, scouting, robot charging, hidden/finite deposits, roof fading and lore presentation are deferred by MVP p. 2.

Savegames, multiplayer, a general editor, navmesh generation, a physics engine and advanced graphics are also unnecessary for the first playable version.

Basic restart, help, loading feedback, sound and packaging belong to the **academic delivery gate**, described in section E.

## C. Proposed Architecture

### C1. Responsibilities and data flow

```mermaid
flowchart TD
    SDL[SDL event loop - main.cpp] --> Game[Game - application coordinator]
    Game --> UI[ColonyUI]
    Game --> Camera[StrategyCamera]
    UI --> Commands[GameCommand queue]
    Commands --> Sim[ColonySimulation - headless]
    Clock[FixedStepClock - 1/30 s steps] --> Sim
    Loaders[AssetCatalog / SceneParser / ScenarioLoader / ColonistCatalog / BuildingCatalog] --> Sim
    Sim --> Nav[NavigationGrid]
    Sim --> State[Colonists / Buildings / Inventory / Utilities]
    Sim -. read-only syncVisuals .-> World[ColonyWorld - views only]
    Loaders --> World
    World --> Views[EntityMesh groups: static scene, dynamic views, debug overlay]
    Views --> GL[Existing Mesh / Material / Shader]
```

**`Game`** remains the application coordinator. It owns, by value, the data catalogs, the `FixedStepClock`, the `ColonySimulation` and the `ColonyWorld`, and from P04 the strategy camera and `ColonyUI`. Each frame it routes input, applies the queued commands, advances the simulation in fixed steps and asks the world to sync and render.

**`ColonySimulation`** owns the gameplay records, the `NavigationGrid` and the deterministic updates. It performs no resource loading, drawing or SDL polling, and it is compiled into the headless `arkfall_tests` target.

**`NavigationGrid`** owns occupancy, the inside/outside zones, door crossings and the BFS scratch space.

**`ColonyWorld`** owns the render views only: instanced static scene groups, dynamic views (colonists, later buildings and blueprints) addressed by `DynamicViewId`, the visual floor-height map and the debug overlay layers. It reads the simulation through `syncVisuals(const ColonySimulation&, alpha)` and never modifies it. In P03 this sync code still lives in `Game`; P04 moves it into `ColonyWorld`.

**`EntityMesh : Entity`** is one asset/material group with any number of instances, static or moved every frame. It stores `Material` by value and the cache-returned `Mesh*` as a borrowed pointer.

**`AssetCatalog`** maps asset IDs to meshes/materials and normalization transforms. `load()` validates `assets.json`/`materials.json` without OpenGL; `loadReferencedAssets()` (a separate source file) compiles the shaders and loads only the meshes that the data references.

**Data loaders** — `SceneParser` (`scene.json`), `ScenarioLoader` (`scenario.json` plus the scene-blocker cross-check), `ColonistCatalog` (`colonists.json`) and, from P05, `BuildingCatalog` (`buildings.json`) — produce typed records, share the `json_data` helpers and report errors as file + JSON pointer + message.

**`ColonyUI`** owns panel layout, selected IDs, build-mode state and input hit testing. It emits commands; drawing never changes simulation state.

### C2. Domain records and contracts

Use compact records and stable integer IDs. Append records during a run; retain dead colonist records until restart. Avoid vector-element pointers.

Proposed central types:

- `ColonistId`, `BuildingId`: integer aliases; zero is invalid.
- `Job`: `Engineer`, `Miner`, `Farmer`.
- `NeedType`: `Hunger`, `Thirst`, `Oxygen`.
- `ResourceType`: `IronOre`, `CopperOre`, `Steel`, `Components`, `Vegetables`, `Aurite`.
- `BuildingType`: the 13 MVP types plus `Corridor` (P05B).
- `ConstructionState`: `Blueprint`, `Complete`.
- `ColonistState`: `Idle`, `MovingToWork`, `Working`, `MovingToService`, `Refilling`, `Dead`.
- `RunState`: `Playing`, `Won`, `Lost`.
- `Cell`, `Footprint`, `ResourceAmounts`, `BuildingDefinition`, `Recipe`, `UtilitySnapshot`, `GameCommand`.

Key proposed contracts:

```cpp
bool NavigationGrid::findPath(
    Cell start, Cell goal, std::vector<Cell>& out_path) const;

bool NavigationGrid::findNearest(
    Cell start, const std::vector<Cell>& targets,
    Cell& out_target, std::vector<Cell>& out_path) const;

bool ColonySimulation::initialize(const ScenarioDefinition& scenario,
    const GameDefinitions& definitions, std::string& error);
void ColonySimulation::tick(float dt);
CommandResult ColonySimulation::apply(const GameCommand& command);

PlacementResult ColonySimulation::validatePlacement(
    BuildingType type, Cell origin, unsigned quarter_turns) const;

void ColonyWorld::syncVisuals(const ColonySimulation& simulation, float interpolation_alpha);
void ColonyWorld::render(Camera* camera);

bool ColonyUI::handlePointer(const PointerEvent& event);
void ColonyUI::render(const ColonySimulation& simulation);
```

`findPath` clears its output on every call and returns `false` for unreachable targets. Start-equals-goal returns a successful one-cell path.

Expose read-only simulation queries for UI/rendering; UI must not obtain mutable inventory or worker containers.

`GameDefinitions` groups the loaded catalogs (`ColonistCatalog`, and from P05 `BuildingCatalog`) so the `initialize` signature stays stable as catalogs are added; P03 passes the `ColonistCatalog` directly. The shared types already implemented in `arkfall_types.h` are the IDs, `Cell`, `Zone`, `DoorPortal`, `DepositType`/`DepositDefinition`, `Job`, `ColonistState` and `Route`.

| Record | Relevant members |
|---|---|
| Colonist | ID, name, job, state, position, yaw, three needs, alive flag, target building/service ID, reserved slot, route, waypoint index, navigation revision, retry timer, current dome (building ID or none, P05B). |
| Building | ID, type, grid origin, quarter turns, construction state/progress, enabled flag, access cells (for domes: entrance candidates and current entrances), reserved/present worker IDs, production accumulator, utility status. |
| Deposit | Resource type, anchor cell, occupying mine ID; discovery/remaining yield are future extensions. |
| Inventory | Six item amounts, capacity, atomic affordability/transaction operations. |
| UtilitySnapshot | Power produced/demanded, water produced/allocated, indoor oxygen capacity, indoor population and per-building operation reasons. |
| GameCommand | Command kind and value payload: placement, role assignment, rocket call, restart; IDs instead of pointers. |

### C3. Ownership and lifetime

| Object | Owner | Lifetime/release |
|---|---|---|
| SDL window/context | `main` | Entire application; released after game/resources. |
| Existing `Game::camera` | `Game` | Delete in proposed destructor. |
| Simulation records/grid | `ColonySimulation`, owned by `Game` by value | One run; reset together. |
| Visual entities | `ColonyWorld`, `unique_ptr` containers | One run. |
| `Entity::children`/`parent` | Borrowed relationships | Detach before destroying visual entities. |
| Cached meshes/textures/shaders | Existing global managers | Application lifetime; remain loaded across restart. |
| Per-entity `Material` | Entity, by value | Entity lifetime; resource pointers are borrowed. |
| Debug overlay meshes | `ColonyWorld`, `unique_ptr` | One run. Every terrain/building visual is an OBJ asset; there is no procedural mesh generation. |
| Selection and job targets | IDs | Resolve before use; clear/release on death/reset. |

Do not make both `Entity` and `ColonyWorld` delete children. This plan leaves existing `Entity` ownership unchanged.

At shutdown:

1. Stop simulation and clear UI selections.
2. Destroy world views and overlay meshes.
3. Stop audio; delete cached audio objects before `BASS_Free`.
4. Delete each unique cached mesh, then textures and shaders; clear manager maps.
5. Delete camera and clear static pointers.
6. Destroy GL context/window and quit SDL.

Any cache cleanup function described here is **new work**, not an existing framework API.

### C4. Lifecycle

**Initialization**

- Create SDL/OpenGL/Input as currently.
- Load the selected asset catalog and shaders.
- Initialize scenario and simulation.
- Build visual views.
- Display title/help before starting simulation.

**Each frame**

1. Capture input/events; let UI consume pointer actions first.
2. Update strategy camera using real frame time.
3. Apply queued gameplay commands once, in FIFO order, before this frame's ticks — also while paused or when the frame runs zero ticks, so player orders never wait for time to pass.
4. Advance simulation through fixed ticks of `1/30 s`.
5. Synchronize views once (`ColonyWorld::syncVisuals`), interpolating between the last two ticks.
6. Render world, placement/selection overlays, HUD and text.
7. Swap buffers once.

Clamp accumulated frame input to 0.25 seconds and allow at most eight simulation ticks per frame. Pause stops simulation accumulation; camera and UI remain responsive.

`Game::time` is currently wall-clock-derived: do not use it for production, needs or victory timing. Maintain simulation time separately.

### C5. Navigation and base representation

Use a **64×64 XZ grid with 1 m cells** as the MVP world coordinate system. The grid covers 64×64 m. One cell is the movement/placement unit; it is not a demand that every visual mesh occupy exactly one cell. This supersedes the earlier 2 m proposal: the supplied pack contains 1 m, 2 m and sub-meter visual modules, and a 1 m cell reduces the mismatch between logical blockers and the small machine meshes.

- All movement occurs on XZ at one gameplay elevation.
- Four-way connectivity avoids diagonal corner cutting. Movement is continuous between cell centers, while pathfinding and occupancy are cell based.
- Buildings occupy rectangular grid footprints declared per building in `buildings.json`; footprint size is independent of visual mesh bounds.
- A footprint stores width/height at 0° with origin at its minimum-cell corner. Quarter-turns are `0..3`; odd turns swap width/height. Rotate access offsets by the same integer transform around that origin, then validate them against the rotated footprint. The preview and commit call the same pure transform/validation functions.
- Quarter-turn transform (one shared pure function): for a footprint `w×h` at 0° and a cell or access offset `(dx, dz)` in that frame, `q=1 → (h−1−dz, dx)`, `q=2 → (w−1−dx, h−1−dz)`, `q=3 → (dz, w−1−dx)`; odd `q` gives an `h×w` footprint. The visual rotates by `q×90°` about the footprint centre, with the `world_transform` yaw convention (a +90° turn maps +X to +Z).
- Each building definition includes its visual composition (asset, offset, yaw, scale multiplier) and its walkable service/access offsets; the asset's own scale, pivot and forward axis come from `assets.json`. A visual may be smaller than its logical footprint, but unexplained invisible blocking beyond one 1 m safety margin is not allowed.
- Access/service cells are walkable cells adjacent to footprints and are reserved/validated with the building footprint.
- **Inside cells are built, not fixed** (base layout change of 27 Nov 2026). Every cell starts outside. When a Corridor or an Exit Door completes, the cells listed in its `insideOffsets` (C9.1) become inside: the Corridor's own cell, or the two chamber rows of the Exit Door. The MVP has no demolition, so a cell never returns outside.
- The boundary is modelled on cell **edges**, not cells: every cell is classified as inside or outside, and a step between an inside and an outside cell is allowed only through an open Exit Door crossing. Corridor walls are drawn by the view on these edges and are visual only; they never remove inside or outside cells. Neighbouring inside cells always connect, so two corridors laid side by side form one wider corridor. This is harmless because air, power and water are global.
- An **Exit Door is an airlock building** with a 2×3 walkable footprint, 2 cells wide like the corridors. At 0°, row `z = 0` is the outside apron, and rows `z = 1..2` are the chamber; every offset rotates with the shared quarter-turn transform. When the door completes, the chamber becomes inside and `NavigationGrid` registers the two apron-to-chamber edges, `(0,0)→(0,1)` and `(1,0)→(1,1)`, as the door's crossings. The far end of the chamber (row 2) opens onto a corridor. Only a completed, enabled door permits crossing; power and base oxygen only gate the suit refill on inward crossing (C6), never passage.
- A **Corridor** record is one walkable 1×1 cell; corridors are laid as **2-cell-wide strips** (P07), which fit the 1.10 m astronaut (C5.2). A Corridor cell must be 4-adjacent to the base network (a completed or planned Corridor or Exit Door chamber cell), or to an earlier cell of the same placed strip that is.
- **Domes** are the interior buildings (Storage, Oxygenator, Greenhouse and the three Processors). They stand on outside cells. **Walkable domes (team decision, P06):** when a dome completes, its footprint cells become inside cells of a *room* (room id = building id) that colonists may cross, so a base can chain door → corridor → dome → corridor → dome. A step into or out of a room is allowed only through a room opening, the edge between an entrance candidate and its footprint neighbour; a corridor running along a dome wall therefore never leaks into it, and an outside cell never leads in. A colonist crossing a dome is hidden and listed as its occupant; the inside is still not simulated as space. A corridor joins the network next to a corridor or a chamber, or on a dome entrance candidate. A dome entrance may not lie on another dome (`access_blocked`). For the corridor view the dome cells count as not inside, so walls stay along the dome except at its entrances. A dome blueprint (P07) keeps its footprint blocked until it completes. Their access offsets are **entrance candidates**: a candidate on an inside cell is an entrance. A dome needs at least one candidate on the base network when it is placed. **Two-cell doors (team decision, 29 Nov 2026):** two neighbouring entrance candidates form one door, 2 cells wide like the corridors; a corridor may cover a door only with both cells (refused `half_door` otherwise, also inside a dragged strip), and a dome may be placed only if each of its doors touches the network with both cells or with none. Corridors join each other (and an Exit Door chamber) only with their whole 2-cell width: every contact between a new passage cell and an existing one must be part of a 2 × 2 square of passage cells, so staggered joints are refused (`narrow_joint`). An Exit Door chamber joins the base only beyond its far end, never on its sides: corridors, dome doors and other airlock chambers that would touch a chamber side are refused (`airlock_side`). Work and services use entrances only, and construction may use any walkable candidate. A colonist present at an entrance is inside the dome and hidden (C6).
- Exterior buildings keep their footprint and access cells on outside cells that are not Corridor or Exit Door cells.
- Decorative objects only block navigation when explicitly marked.

This preserves the GDD's Exit Door rule without simulating air volumes, dome interiors or a physics engine.

On blueprint placement, validate a temporary occupancy change before committing it:

- Footprint and access cells are valid.
- No existing entity is trapped under the footprint.
- Required service/job access remains reachable.
- Network restrictions (Corridor adjacency, dome entrance on the network, exterior buildings off the network) and deposit match hold.
- Colonists retain a path to the appropriate side of an Exit Door.
- **Not enclosed:** after the change, the outside cells that hold exterior targets (deposits, access cells of exterior buildings, the outer cell of every Exit Door, Landing Pad spawn cells and colonists outside) still form one connected outside region. A corridor ring around a deposit is therefore rejected.
- The candidate cells stay inside the map and do not overlap other buildings, static blockers, door-crossing cells or reserved spawn cells. They do not overlap deposits either, except for a mine: its footprint must contain exactly one free deposit of its required resource, and that deposit cell becomes part of the mine's footprint.
- Every service point and every occupied job slot has a walkable access cell after placement.

Increment a navigation revision after committed changes. Replan paths affected by a revision; never continue through newly blocked cells. A worker already in a newly blocked cell is moved only by an explicit recovery rule: cancel its route, select the nearest unblocked adjacent cell that preserves its zone, or report a deterministic stuck error and retry after the next revision. Never teleport through a wall or door.

Colonists may share a grid cell and visually overlap in the MVP. They must not cross solid structure cells. Crowd avoidance and character-to-character collision are deferred. Deposit props, scenery and decorative models block navigation only when their scene record explicitly sets `blocksNavigation`; their visual mesh bounds never silently become gameplay collision.

### C5.1 Asset-to-grid contract

The framework's game coordinate convention is Y-up, with movement on XZ. Convert model bounds once during asset-catalog load and store a normalized visual transform; do not infer gameplay footprints at runtime from rendered triangles. Keep the grid origin and cell-center conversion in `NavigationGrid` and use the same conversion for placement previews, picking, spawn points and scene transforms.

Known pack measurements establish useful anchors: `terrain.obj` spans 1×1 m in XZ; `platform_small.obj` is 1×1 m; `platform_large.obj` is 2×2 m and 0.1 m high; `gate_simple.obj` is about 1 m wide; `astronautA.obj` is about 0.793 m tall before the proposed ~2.269 uniform scale to 1.8 m. Machines and rocks have varying sub-meter to ~1.3 m bounds. The base modules (airlock, corridor floor, wall, arch and junction) are team-authored at true metre scale (C5.2), so their `assets.json` scale is 1. Keep each building's grid footprint, access offsets and visual composition together in `buildings.json`, and each model's scale, ground-contact/pivot offset and semantic forward axis in `assets.json`.

For every selected OBJ, P02 must record tested bounds, MTL/material runs, semantic facing, foot contact and loader result. Define a world-space picking proxy and navigation footprint separately. Do not use `Mesh::testSphereCollision` as the building-placement system; use grid occupancy. Ray picking uses the visual proxy followed by mesh ray testing only where needed.

Default scenario coordinates use grid indices `[0,63]` in each dimension and world XZ origin `[-32,-32]`; cell `(x,z)` center is `(-32+x+0.5, -32+z+0.5)`. There is no predefined base region: the crew builds the base from an Exit Door, corridors and domes (rules above). Leave the area around the map centre `(32,32)` free so it has room; this is a scenario layout choice, not a C++ constraint. Start all colonists at the exterior landing cluster centered on `(18,31)` using unique, prevalidated free cells. Rocket arrivals (P09) appear instead on the free access cells around the Landing Pad that was called. Put the iron deposit at `(8,12)` and copper deposit at `(55,12)` so both are visible from the start and neither overlaps the base or spawn cluster. These coordinates are initial scenario data, not constants in C++.

`scene.json` renders the terrain across the navigable map and the markers/models for both deposits only. Corridor floors, walls and arches, doors and domes are runtime building visuals (C9.1). Corridors have an open arched roof; domes are closed shells. The first Exit Door is built from its outer side before any inside cell exists.

### C5.2 Base module dimensions and view rules

**Team decision (27 Nov 2026).** The astronaut is 1.10 m wide, 1.80 m tall and 0.75 m deep (`astronautA.obj` at scale 2.269). The base modules are sized around it; their source is `tools/blender/build_base_modules.py`, which regenerates the OBJ/MTL files, the `.blend` and preview renders.

| Module (asset id) | Logical footprint | Visual dimensions |
|---|---|---|
| Exit Door (`airlock`) | 2×3 walkable: apron row + 2 chamber rows | 2.0 m wide, 3.0 m deep, rounded roof to 2.97 m (3.19 m with roof equipment); outer door 1.40 × 2.10 m; chamber 1.76 m wide, 2.32 m high; a second, visual-only door frame inside the chamber |
| Corridor floor (`corridor_floor`) | one per corridor cell | 1 × 1 m, top at 0.10 m (walkable surface, same height as the airlock floor) |
| Corridor wall (`corridor_wall_frame`) | one per wall edge | 1 m long, 0.12 m thick on the inner side of the edge, 2.42 m high; lower panel, orange band, one post in the middle and a top rail at 2.30–2.42 m |
| Corridor arch (`corridor_arch`) | one per straight 2-cell row | spans 2.0 m, 0.08 m thick, from the rail to 2.92 m |
| Corridor junction (`corridor_junction`) | one per 2×2 junction block | four corner posts, a ring beam at rail height and two crossed diagonal arches to 3.02 m |

A 2-cell corridor therefore gives a 1.76 m clear width and 2.20 m clear height under the rail, the same profile as the airlock chamber. The view builds every corridor visual from the inside cells; `tools/base_layout_rules.py` is the reference implementation that the C++ view must match in P05B:

- **Floors:** one `corridor_floor` per Corridor cell.
- **Walls:** one `corridor_wall_frame` per edge between a Corridor cell and a cell that is not inside. In P05B the C++ view also leaves the edge between a dome entrance and its dome open; the reference script has no domes yet. The asset is authored on the local −X face of its cell and turned with the scene generator's yaws (west 0°, east 180°, south 90°, north −90°).
- **Arches:** one `corridor_arch` per row where the cross-section through two neighbouring Corridor cells is exactly "not inside | corridor | corridor | not inside". It sits on the two wall posts of that row.
- **Junctions:** one `corridor_junction` per 2×2 block of Corridor cells that no arch covers (L corner, T or cross), chosen in cell order without overlapping. It stands on its own posts, so it fits whichever sides are open. Wider areas and single cells get neither arch nor cap, so no rib is ever left hanging.
- **Colonists on the passage axis:** colonists move between cell centres, which in a 2-cell passage are 0.5 m off its axis; drawn there, a 1.10 m astronaut cuts into the walls and the 1.40 m door frame. The view therefore draws a colonist standing on, or walking between, Exit Door cells and arch-covered Corridor cells with a 0.5 m sideways offset towards the passage axis, and on a junction block towards the block centre. The offset is visual only and interpolated between cells; the simulation keeps cell centres.

Domes must be modelled at the same scale. The current `greenhouse_dome.obj` is only 1.26 m tall at its catalog scale, so the dome shells (A5) are made to stand clearly above a colonist, about 2.5–3 m.

### C6. Work and needs

A worker reserves a job slot **before walking to it**. A reserved slot is occupied for scheduling purposes, but production counts only workers physically present.

Eligible jobs must have a compatible role, a free slot, reachable access, required resources/utilities and space for the next output transaction.

**Demand-based work (team decision, 29 Nov 2026).** The nearest free job alone sent every worker to the same building. Now `colonists.json` `work` gives each item a stock target (ore 20, Steel and Components 40, Aurite no limit, vegetables 2 per living colonist) and, every `planSeconds` (10 s) or at once after a structural change, each workplace gets a worker target: the role's workers (Engineers holding a blueprint excluded) are handed out one by one to the building with the highest need ÷ (assigned + 1) (D'Hondt), where need = (target − stock) ÷ target of its output, capped by its slots and by the workers its input stock can feed for `horizonSeconds`. A colonist takes the job that lacks the most workers, the nearest among equals; a building above its target lets its highest-ID worker go; a higher target applies at once, a lower one when two plans agree. Between periodic plans, an **event plan** runs in the tick after a workplace becomes able to run or can use a different number of workers (`startSeconds`: a processor counts only once its input feeds one worker for 15 s); it only raises targets, and a building starting from 0 with nobody of its role idle takes one worker from the building with the most workers above its plan. Engineers still build first. Without the `work` section the nearest-job rule applies.

Choose minimum route length; break ties by building ID. Keep an accepted job until interrupted or invalidated rather than reevaluating every tick.

Needs interrupt work at `<=20`. Retain the refill task until the need reaches 100 or the service becomes unavailable.

Service rules:

- Hunger: visit an entrance of a completed dome that offers the `eat` service (MVP: Storage); one vegetable restores Hunger to 100 after the eating time in C8.
- Thirst: visit an entrance of a completed dome that offers the `drink` service (MVP: Storage, which taps the global water flow); refill over time while water is allocated (C7).
- Oxygen outside: consume suit oxygen.
- Oxygen inside: maintain Oxygen only when operational Oxygenators cover **all indoor living colonists**.
- Oxygen in a powered mine: maintain Oxygen for Miners actively working there.
- Suit refill: only on inward crossing of a powered Exit Door with operational base oxygen supply.

At low oxygen, returning to the base takes precedence over starting work. Reject an outdoor task when the predicted outbound/return trip would exhaust the suit reserve.

If several needs are urgent, choose the service with the shortest estimated time until death after accounting for travel. Use Oxygen, Thirst, Hunger as deterministic tie order.

At zero in any lethal need: mark dead, release reservations immediately and exclude the colonist from work/population. Remove its active visual after iteration.

Unavailable services must not produce busy loops. Release stale reservations, keep needs draining, and retry after a short simulation-time interval or relevant world revision.

Idle: a colonist with no eligible task and no urgent need walks to the nearest reachable entrance of a completed dome and waits there, inside that dome. With no completed dome it waits on the nearest reachable inside cell that is not a door cell; with no reachable inside cell (no door yet) it waits where it stands. Either way it does not drain its suit outside. Colonists may share cells (C5).

**Presence in domes (base layout change of 27 Nov 2026).** A colonist standing at an entrance of a completed dome while `Working` there, `Refilling` there or idle-waiting there is inside that dome. The simulation stores that dome's ID per colonist and exposes `occupants(BuildingId)`. The view hides such colonists and they cannot be picked; the dome popup lists them with their activity, and selecting a name opens their popup. The colonist is visible again as soon as it leaves the entrance. Being in a dome changes nothing else: the colonist is on an inside cell, so it counts as indoor for oxygen coverage like any colonist in a corridor. **Exterior buildings (team decision, 27 Nov 2026, P06):** a colonist `Working` at an access cell of a complete exterior building (a mine) is also inside that building: hidden, not pickable and listed in its popup, which shows the workers still on their way on one line. It stays outside for oxygen (the mine's local supply applies), and it is visible again as soon as it stops working there.

#### C6.1 Deterministic colonist state transitions

At each fixed tick, apply this precedence: `Dead` is terminal; validate the current reservation/job and utilities; evaluate lethal needs; continue an active service; continue a valid work task; otherwise choose a new eligible task or remain `Idle`. A need at or below 20 interrupts work immediately. Release the work reservation before selecting a service. Retain the service target until that need reaches 100 or the service becomes unavailable. On job change, death, building disable/removal, role change or failed route, release all reservations and clear stale targets exactly once.

Allowed transitions: `Idle -> MovingToWork`; `MovingToWork -> Working | MovingToService | Idle`; `Working -> MovingToService | MovingToWork | Idle`; `MovingToService -> Refilling | Idle | MovingToWork`; `Refilling -> MovingToWork | Idle`; any live state -> `Dead`. Reaching a waypoint advances movement only; entering a job/service access cell changes state only after checking the destination is still available. Production counts only workers in `Working` physically at the building. Never reserve a slot based only on visual proximity.

When several needs are <=20, estimate seconds to zero using current drain and reachable service/refill rate; choose the smallest estimate, with Oxygen, Thirst, Hunger as deterministic tie order. If no service exists, keep the need draining, expose the exact unavailable reason, and retry after 2 simulation seconds or a relevant utility/map revision. Do not recreate a full path every tick.

Suit oxygen is a 0–100 need meter. Outside without a local mine supply, it drains at the C8 unsupplied rate. At <=20 the colonist abandons work and returns to the nearest valid inward portal; do not start an outdoor job unless the estimated outbound work interruption plus return travel can reach a powered, operational refill portal before the meter reaches zero. Refilling occurs only after crossing inward through an operational Exit Door while base oxygen coverage is active; it restores to 100 at the configured refill rate. A door that is not complete or is disabled blocks crossing; an unpowered door, or one without base oxygen coverage, can still be crossed but does not refill the suit. A powered, staffed Miner in an operating mine receives local oxygen while physically working there; this local service never increases base indoor capacity or refills other colonists.

Use reservations keyed by `(target ID, slot index)` for job, construction and service tasks. Each slot has at most one owner; each colonist has at most one active reservation. `releaseReservation(id)` is idempotent. Commands are applied once per frame, before that frame's ticks (C4), and return structured results (`accepted`, reason code, user-facing detail); several commands are processed FIFO against the state resulting from earlier commands.

### C7. Utilities and resource transactions

Keep **items**, **flows** and **capacity** separate:

- Items: six stored resources.
- Electricity: current generation versus connected demand.
- Water: produced/used units per second, with no MVP reservoir.
- Oxygen: indoor population capacity plus contextual mine/suit rules.

Power policy: completed enabled consumers receive power only if generation covers their total demand. Solar Panels generate independently and never consume power. If demand exceeds generation, all powered consumers are unpowered for that tick; show generation, demand and deficit, and list each stopped building. Blueprint progress does not require power; operational services and production do. Recompute after construction/removal/enable changes and every tick. This all-or-nothing policy is the MVP contract, not an unspecified priority algorithm.

Water evaluation (water is a continuous flow resource in normalized units; it is not an inventory item and has no stored reservoir in this MVP):

1. Determine powered extractors and gross flow.
2. Allocate drinking demand first.
3. Allocate Oxygenator demand.
4. Allocate Greenhouse demand.
5. Stop consumers that cannot receive their full required flow.

Colonist drinking is allocated after powered-extractor gross production and before building consumers. One restored Thirst point costs 0.01 water; each active drinker restores at the C8 rate (therefore uses 0.2 water/second at the proposed 20 need-points/second). If flow cannot support every active drinker, allocate to the colonist with the lowest estimated seconds-to-zero; tie by colonist ID. Allocate only actual used flow, never reserve future water. Then allocate Oxygenators and Greenhouses in building-ID order; a building runs only if its full listed flow demand is available. Record produced/allocated/used flow and each consumer stop reason in `UtilitySnapshot`.

All utility snapshots are computed once per simulation tick after commands/construction changes and before needs, task scheduling and production. Every subsystem in the tick reads the same snapshot; newly completed buildings become operational next tick. Items use integer units; flows and need meters use finite nonnegative floats. Use exact integer checks for items and one documented epsilon for flow comparisons.

Production uses atomic transactions:

```text
if building has required present workers and utilities:
    accumulate production time
    while enough time for a cycle:
        compute inventory after consuming inputs and adding output
        if inputs missing or resulting inventory exceeds capacity:
            stop; retain at most one ready cycle
        commit all input/output changes together
        subtract cycle duration
```

Do not consume inputs when production cannot commit its output.

Use **100 total integer item units per completed Storage**, shared across all six item types. Display current/maximum occupancy and explain that accumulating 300 Aurite requires multiple Storages. This is the locked MVP interpretation of GDD p. 5; tune neither its meaning nor the inventory model in code.

### C8. Explicit provisional tuning

These values are implementation starting points, not documented game requirements.

| Parameter | Proposed value |
|---|---|
| Initial population | 12: four Engineers, six Miners, two Farmers |
| Ark passengers remaining | 188 |
| Initial needs | 100 each |
| Initial cargo | 60 Steel, 20 Components, 20 Vegetables |
| Temporary cargo capacity | 100; replaced by normal Storage capacity when first Storage completes |
| Colonist speed | 1.8 m/s (`colonists.json`, `moveSpeed` per role) |
| Drain per second | Hunger 0.10, Thirst 0.12, unsupplied Oxygen 0.10 |
| Thirst refill | 20 need units/s; consumes 0.01 water per restored unit |
| Hunger refill | One vegetable restores Hunger to 100 after 3 s of eating |
| Eat/drink points | Entrances of completed domes offering the `eat`/`drink` service (MVP: Storage) |
| Oxygenator capacity | 25 indoor colonists |
| Mine slots | Five Miners |
| Processor/Greenhouse slots | One compatible worker |
| Construction slots | One Engineer |
| Rocket batch | `min(10, passengers_remaining)` |
| Rocket cooldown/animation | None initially; one batch per explicit activation |
| Deposits | Infinite for MVP; type and position still explicit |

Starting cargo can fund construction immediately, but eating and drinking require a constructed Storage (and drinking also a powered Water Extractor). There is no prebuilt base. The initial needs give about 11 minutes before Thirst reaches 20 and about 13 minutes before Hunger and suit Oxygen do, which is the window for the bootstrap chain in E3 (Solar Panel, Water Extractor, Exit Door, the first corridor cells, Oxygenator, Storage).

Proposed building definitions (zones and footprints follow the base layout change of 27 Nov 2026):

| Type | Zone | Footprint | Cost | Build seconds | Power demand | Water/s | Operation |
|---|---|---|---|---:|---|---:|---|
| Exit Door | Network (airlock) | 2×3 walkable | 5 Steel | 10 | 1 | 0 | Inside/outside passage through 2 crossings; power is needed only for the suit refill |
| Corridor | Network | 1×1 walkable | 1 Steel | 3 | 0 | 0 | Its cell becomes inside; laid as 2-cell-wide strips, one record per cell (2 Steel per metre) |
| Storage | Interior (dome) | 2×2 | 5 Steel | 10 | 0 | 0 | +100 item capacity; `eat` and `drink` service point |
| Oxygenator | Interior (dome) | 2×2 | 5 Steel, 2 Components | 15 | 2 | 0.02 | Capacity 25 |
| Greenhouse | Interior (dome) | 3×3 | 8 Steel, 2 Components | 20 | 2 | 0.05 | One vegetable/10 s |
| Iron Processor | Interior (dome) | 2×2 | 5 Steel, 2 Components | 15 | 3 | 0 | One ore→one Steel/5 s |
| Copper Processor | Interior (dome) | 2×2 | 5 Steel, 2 Components | 15 | 3 | 0 | One ore→one Component/5 s |
| Aurite Processor | Interior (dome) | 2×2 | 10 Steel, 5 Components | 20 | 3 | 0 | One Steel + one Component→one Aurite/5 s |
| Iron Mine | Exterior/iron | 2×2 | 5 Steel | 15 | 4 | 0 | One ore per present Miner/5 s |
| Copper Mine | Exterior/copper | 2×2 | 5 Steel | 15 | 4 | 0 | Same, copper |
| Water Extractor | Exterior | 2×2 | 5 Steel, 2 Components | 15 | 2 | 0 | Produces two water/s |
| Solar Panel | Exterior | 2×2 | 5 Steel, 1 Component | 10 | Generates 20 | 0 | Constant generation |
| Landing Pad | Exterior | 4×4 | 10 Steel, 5 Components | 20 | 1 | 0 | Arrival service |
| Haven Beacon | Exterior | 4×4 | **300 Aurite** | 60 | 0 | 0 | Victory building; no operating function, so no power draw |

Operational staffing is fixed as follows: Iron Mine and Copper Mine accept up to five Miners each, producing one ore per present Miner per cycle; Iron, Copper and Aurite Processors each require one Miner; Greenhouse requires one Farmer; Exit Door, Corridor, Storage, Oxygenator, Water Extractor, Solar Panel, Landing Pad and Haven Beacon require no operational worker. Construction of every building requires one Engineer in its construction slot. These assignments are data in `buildings.json`; there are no implicit compatibility rules in C++.

Storage needs no worker and produces nothing; it only adds capacity and serves food and water. All rates, costs, dimensions, utility demands, access cells, services and visual mappings are loaded from `buildings.json`, which exists from P05 on; no C++ definition table is ever written. The values in C8 are the default dataset for that file and remain provisional only until the economy scenarios in E3 pass.

### C9. Proposed file structure

`[E]` exists unchanged, `[M]` is modified, `[N]` is new.

```text
TJE_Framework/
├── CMakeLists.txt                         [M: game + headless arkfall_tests/CTest — done]
├── README.md                              [M: build, tests, debug keys — done]
├── src/
│   ├── main.cpp                           [M: unified shutdown — done P01; --scenario done P05; --scene done 27 Nov]
│   ├── game/
│   │   ├── game.h / game.cpp               [M: application coordination]
│   │   ├── arkfall_types.h                 [N: IDs, Cell, Zone, DoorPortal, Job, states, commands — done]
│   │   ├── game_definitions.h              [N: catalog grouping — done P04; buildings P05]
│   │   ├── data_load_error.h               [N: file + JSON pointer + message — done]
│   │   ├── json_data.h / .cpp              [N: shared JSON helpers — done]
│   │   ├── asset_catalog.h / .cpp          [N: assets/materials JSON, headless — done]
│   │   ├── asset_catalog_resources.cpp     [N: shaders and meshes, needs GL — done]
│   │   ├── scene_parser.h / .cpp           [M: scene.json → static instances — done]
│   │   ├── scenario_loader.h / .cpp        [N: scenario.json + scene blocker check — done P03]
│   │   ├── colonist_catalog.h / .cpp       [N: colonists.json roles — done P03; names done P05]
│   │   ├── building_catalog.h / .cpp       [N: buildings.json, 13 types, quarter-turn transform — done P05; Corridor and airlock P05B]
│   │   ├── inventory.h                     [N: shared item capacity, atomic transactions — done P05]
│   │   ├── navigation_grid.h / .cpp        [N: zones, doors, BFS — done P03; per-cell zones P05B]
│   │   ├── colony_simulation.h / .cpp      [N: gameplay records and ticks — P03 onward]
│   │   ├── fixed_step_clock.h              [N: 1/30 s accumulator — done]
│   │   ├── world_transform.h / .cpp        [N: matrix and yaw conventions — done]
│   │   ├── surface_height_map.h / .cpp     [N: visual floor height — done]
│   │   ├── colony_world.h / .cpp           [N: EntityMesh, views, overlays, syncVisuals, picking — done P04]
│   │   ├── strategy_camera.h / .cpp        [N: orbit camera — done P04]
│   │   ├── picking.h / .cpp                [N: ray/box/plane tests — done P04]
│   │   ├── colony_ui.h / .cpp              [N: HUD state, layout, hit testing (headless) — P04 onward]
│   │   └── colony_ui_render.h / .cpp       [N: HUD drawing (OpenGL) — P04 onward]
│   ├── framework/
│   │   ├── entities/entity.h / .cpp         [E]
│   │   ├── input.cpp                       [M: wheel reset — done]
│   │   ├── utils.h / .cpp                  [M: measureTextWidth — done P04]
│   │   └── audio.cpp                       [M: cleanup/failure handling — P11]
│   └── graphics/
│       └── mesh.cpp                        [M: bounded MTL/OBJ handling — done]
├── libraries/
│   └── nlohmann_json/                       [N: pinned header + license — done]
├── data/
│   ├── arkfall/
│   │   ├── scene.json                      [N: terrain and deposits, generated from scenario.json]
│   │   ├── scenario.json                   [N: grid, deposits, start state; base block removed P05B]
│   │   ├── assets.json                     [N: asset paths/transforms/shaders]
│   │   ├── buildings.json                  [N: 13 building definitions — done P05; Corridor P05B]
│   │   ├── colonists.json                  [N: role visuals/speed — P03; names done P05; need tuning done P06]
│   │   ├── materials.json                  [N: semantic palette/tints]
│   │   ├── dev/*.json                      [N: dev/test scenarios — production.json done P05; base_layout, p03_navigation done P05B; survival done P06]
│   │   ├── models/*.obj / *.mtl             [N: selected runtime copies]
│   │   └── License.txt                     [N: copied asset license]
│   ├── shaders/
│   │   ├── basic.vs, instanced.vs          [E]
│   │   ├── arkfall_lit.fs                  [N: MTL-coloured lighting — done]
│   │   └── flat.fs                         [E: debug overlay]
│   └── audio/*.wav                         [N: delivery gate — P11]
├── tools/
│   ├── generate_arkfall_scene.py           [N: scene.json from scenario.json — done]
│   ├── base_layout_rules.py                [N: corridor wall/arch/junction view rules — done 27 Nov]
│   └── blender/                            [N: build_base_modules.py + arkfall_base_modules.blend — done 27 Nov]
└── tests/                                  [N: headless arkfall_tests]
    ├── test_harness.h / test_main.cpp      [N: done]
    ├── json_data, world_transform, timing_and_surface,
    │   shipped_data tests                  [N: done]
    ├── navigation, scenario, simulation tests [N: done P03]
    ├── camera_and_picking, ui tests        [N: done P04]
    ├── building, production tests          [N: done P05]
    ├── base_layout tests                   [N: done P05B]
    ├── survival tests                      [N: done P06]
    └── construction, economy
        and outcome tests                   [N: P07–P11]
```

Keep new gameplay sources directly in `src/game`, which existing CMake already scans. The separate `arkfall_tests` target compiles only the headless sources listed in `ARKFALL_HEADLESS_SOURCES`; every new headless source is added there together with its tests. Pin and vendor the single-header `nlohmann/json` dependency under `libraries/nlohmann_json/`, record its exact version and license, and include it through CMake. Do not hand-roll JSON tokenization or use the framework `TextParser` for JSON.

#### C9.1 Data and scene loading contract

The exact replacement API is `SceneLoadResult SceneParser::parse(const std::filesystem::path& path, const AssetCatalog& assets) const`. `SceneLoadResult` contains either validated `StaticSceneInstance` records or an error with filename, JSON pointer and message. `ColonyWorld::buildStaticViews(const SceneLoadResult&)` creates/owns render entities. Replace the existing `bool parse(const char*, Entity*)` signature consistently; the parser returns data and never creates GL objects, changes the simulation or owns the cache.

`SceneParser` is required in P02. Modify the existing `TJE_Framework/src/game/scene_parser.*` implementation so it parses `data/arkfall/scene.json` through the pinned JSON library and produces static scene records for `ColonyWorld`. It must not create simulation state or own the asset cache. `AssetCatalog` resolves asset IDs to loaded meshes/materials; `ColonyWorld` creates and owns render views. Remove the unfinished `@tag` branch and implicit `"data/" + name` path construction. Use the exact replacement API specified below; there must be exactly one scene-loading contract.

`scenario.json` is loaded by `ScenarioLoader`. Implemented in P03: `grid` (width, height, cellSize, originXZ), `deposits[]` (id, resource, cell), `staticBlockers[]` (id, inclusive cell rectangle), `initialColonists[]` (id, job, cell, needs) and the optional temporary `debugRoute`. P03 also added `base.interior` (rectangle) and `base.exitDoors[]` (door sockets); P05B removes that `base` block, because inside cells are built (C5). Added later, each together with its loader: `initialInventory`, `cargoCapacity` and `initialBuildings[]` (type, origin, quarter turns; empty in the shipped scenario) in P05; corridor strips in `initialBuildings` (`{"type": "corridor", "from": [x, z], "to": [x, z]}`: the inclusive rectangle between the two cells, which must be exactly 2 cells wide and straight) in P05B; `arkPassengers` and `arrivalDefaultJob` in P09. The schema version stays 1 during development because every scenario file is updated in the same commit as its loader. The shipped scenario starts with no constructed buildings. Runtime buildings and colonists are spawned from simulation state, not duplicated as static entries in `scene.json`. Dev and test scenarios live in `data/arkfall/dev/` and are selected with `--scenario <path>`.

`arrivalDefaultJob` (MVP default `engineer`) sets the job of rocket arrivals. The shipped start uses the fixed cast in F3 (12 colonists: four Engineers, six Miners, two Farmers). That cast is checked by `shipped_data_tests`, not by the loader, so dev and test scenarios may use other casts.

`scene.json` contains every static visual instance present in the shipped map: terrain, deposits and decorative props. Since P05B it has no boundary walls, interior floor or door gates; those are runtime building visuals. It is generated from `scenario.json` and `assets.json` by `tools/generate_arkfall_scene.py` and is not edited by hand. It does not contain unused library assets or dynamic colonists/buildings. `assets.json` is the registry of every asset allowed in the build; unused assets are not loaded. The scene stores stable `assetId`, transform, optional material override and `blocksNavigation` flag. `assets.json` holds the shader paths (standard, instanced, lit fragment, debug fragment) and, per asset ID: OBJ and MTL paths under `data/arkfall/models/`, material ID, uniform default scale, pivot offset, semantic forward axis, picking bounds, `walkableSurface` and whether load failure is fatal. `buildings.json` contains exactly the 13 MVP types plus Corridor (P05B): id, label, zone (`interior` for domes, `exterior`, `network` for Exit Door and Corridor), placement (`footprint`, `airlock` or `corridor`; `doorSocket` is removed in P05B), footprint `[w, h]` at 0° (walkable for `airlock` and `corridor`, blocked otherwise), `insideOffsets` (footprint cells that become inside on completion; `[]` for every type but Corridor and Exit Door), door `crossings` `[{outside, inside}]` (Exit Door only, otherwise `[]`), required deposit, cost, construction role/slots/seconds, operating role/slots, access offsets at 0° (entrance candidates for domes), services (`eat`, `drink`), power demand/output, water demand/output, oxygen capacity, storage capacity, recipe and visual composition (asset, offset, yaw, scale multiplier). Absent features are explicit `null`/`0`, never missing keys. `colonists.json` defines one role per job (visual asset, role tint material, `moveSpeed`) and, from P05, the unique name pool; role/building compatibility lives only in `buildings.json`. `materials.json` defines semantic color/tint IDs; OBJ/MTL remains the source of mesh material properties unless an explicit override is defined. `scenario.json` overrides starting records only; it must not duplicate building or role definitions.

JSON validation happens before creating the GL scene or starting simulation. Errors identify file, JSON path (for example `buildings[3].footprint[1]`) and expected/actual value. Reject duplicate IDs, missing references, unknown enum strings, non-finite numbers, negative costs/rates, invalid footprints, out-of-grid coordinates, missing model/MTL files, paths escaping `data/`, invalid portal pairs, impossible spawn counts and scenario references to undefined types/assets. Fatal load errors show one useful startup message and exit through unified cleanup; never run a partially loaded game. Gameplay-critical fields have no implicit defaults: missing fields are errors.

Final MVP startup order is fixed: (1) parse and schema-check the six JSON files; (2) cross-validate IDs, paths, grid, portal, spawn, footprints and blockers; (3) load referenced meshes/materials/shaders into `AssetCatalog`; (4) build static views with `ColonyWorld::buildStaticViews` from the `SceneParser` result; (5) build `NavigationGrid` and inventory from `scenario.json`; (6) initialize `ColonySimulation` with explicit initial records; (7) spawn dynamic views and show title/help. During earlier phases, the asset preview may load only `assets.json`, `materials.json` and `scene.json`; it must not start partial gameplay. Any failure unwinds already created views/resources in reverse ownership order and exits through P01's common shutdown path. Simulation must remain callable headlessly without loading the GL scene.

`map.txt` is removed from the implementation contract. Grid geometry/start state lives in `scenario.json`; renderable static placements live in `scene.json`; reusable type constants live in catalog JSON files. This keeps logical topology, visual layout and definitions distinct while making runtime content data-driven.

Example `buildings.json` fragment (illustrative values; all production values come from the JSON files):

```json
{
  "schemaVersion": 1,
  "buildings": [
    {
      "id": "storage", "label": "Storage", "zone": "interior", "placement": "footprint",
      "footprint": [2, 2], "insideOffsets": [], "crossings": [], "requiredDeposit": null, "cost": {"steel": 5},
      "construction": {"role": "engineer", "slots": 1, "seconds": 10},
      "operation": null,
      "accessOffsets": [[-1, 0], [2, 0], [0, -1], [1, -1]],
      "services": ["eat", "drink"],
      "power": {"demand": 0, "output": 0}, "water": {"demand": 0, "output": 0},
      "oxygenCapacity": 0, "storageCapacity": 100, "recipe": null,
      "visuals": [{"assetId": "dome_shell_2x2", "offset": [0, 0, 0], "yawDegrees": 0, "scale": 1},
                  {"assetId": "storage_barrels", "offset": [0, 1.2, 0], "yawDegrees": 0, "scale": 0.4}]
    },
    {
      "id": "corridor", "label": "Corridor", "zone": "network", "placement": "corridor",
      "footprint": [1, 1], "insideOffsets": [[0, 0]], "crossings": [], "requiredDeposit": null, "cost": {"steel": 1},
      "construction": {"role": "engineer", "slots": 1, "seconds": 3},
      "operation": null,
      "accessOffsets": [[-1, 0], [1, 0], [0, -1], [0, 1]], "services": [],
      "power": {"demand": 0, "output": 0}, "water": {"demand": 0, "output": 0},
      "oxygenCapacity": 0, "storageCapacity": 0, "recipe": null,
      "visuals": [{"assetId": "corridor_floor", "offset": [0, 0, 0], "yawDegrees": 0, "scale": 1}]
    },
    {
      "id": "exit_door", "label": "Exit Door", "zone": "network", "placement": "airlock",
      "footprint": [2, 3], "insideOffsets": [[0, 1], [1, 1], [0, 2], [1, 2]],
      "crossings": [{"outside": [0, 0], "inside": [0, 1]}, {"outside": [1, 0], "inside": [1, 1]}],
      "requiredDeposit": null, "cost": {"steel": 5},
      "construction": {"role": "engineer", "slots": 1, "seconds": 10},
      "operation": null,
      "accessOffsets": [[0, -1], [1, -1], [-1, 0], [2, 0]], "services": [],
      "power": {"demand": 1, "output": 0}, "water": {"demand": 0, "output": 0},
      "oxygenCapacity": 0, "storageCapacity": 0, "recipe": null,
      "visuals": [{"assetId": "airlock", "offset": [0, 0, 0], "yawDegrees": 0, "scale": 1}]
    },
    {
      "id": "iron_mine", "label": "Iron Mine", "zone": "exterior", "placement": "footprint",
      "footprint": [2, 2], "insideOffsets": [], "crossings": [], "requiredDeposit": "iron", "cost": {"steel": 5},
      "construction": {"role": "engineer", "slots": 1, "seconds": 15},
      "operation": {"role": "miner", "slots": 5},
      "accessOffsets": [[-1, 0], [2, 1]], "services": [],
      "power": {"demand": 4, "output": 0}, "water": {"demand": 0, "output": 0},
      "oxygenCapacity": 0, "storageCapacity": 0,
      "recipe": {"inputs": {}, "outputs": {"ironOre": 1}, "seconds": 5, "perPresentWorker": true},
      "visuals": [{"assetId": "iron_mine_machine", "offset": [0, 0, 0], "yawDegrees": 0, "scale": 1}]
    }
  ]
}
```

Example `scenario.json` for the shipped start after P09, with one of the 12 initial colonists shown (initial actors/resources are explicit, never hidden in C++; there is no `base` block since P05B, and `debugRoute` lives only in `dev/p03_navigation.json`):

```json
{
  "schemaVersion": 1,
  "grid": {"width": 64, "height": 64, "cellSize": 1.0, "originXZ": [-32, -32]},
  "deposits": [{"id": "iron_deposit", "resource": "iron", "cell": [8, 12]},
               {"id": "copper_deposit", "resource": "copper", "cell": [55, 12]}],
  "staticBlockers": [],
  "initialColonists": [{"id": 1, "job": "engineer", "cell": [18, 31],
    "needs": {"hunger": 100, "thirst": 100, "oxygen": 100}}],
  "initialInventory": {"steel": 60, "components": 20, "vegetables": 20},
  "cargoCapacity": 100,
  "initialBuildings": [],
  "arkPassengers": 188,
  "arrivalDefaultJob": "engineer"
}
```

Example `scene.json` fragment (only static visible instances; transforms are world-space):

```json
{
  "schemaVersion": 1,
  "instances": [{"id": "ground_0_0", "assetId": "terrain_tile",
  "position": [0, 0, 0], "rotationYDegrees": 0,
  "scale": [1, 1, 1], "blocksNavigation": false}]
}
```

The loader resolves arrays into typed records and checks cross-file invariants: footprint rotation preserves dimensions/access offsets; each building visual asset/material exists; scenario spawn cells are safe and reachable; scene instances fit map bounds; and every blocking scene cell matches a corresponding scenario blocker. JSON is versioned; reject unsupported schema versions rather than silently interpreting them.

Static scene instances with the same asset/material are grouped into one instanced render entity. The full 64×64 terrain is a single generated/instanced terrain group with 4,096 transforms and one draw call per compatible material; never create 4,096 `Entity` nodes or draw calls. P02 acceptance includes verifying this bound in the framework's draw-call counter. Scene-parser grouping is required for repeated models; P11 may add further instancing only after profiling.

Initial colonist names are selected deterministically from the unique-name pool in `colonists.json` in stable colonist-ID order. If the pool has fewer unique names than the initial colonists plus `arkPassengers` (200 for the shipped scenario), data validation fails; do not silently duplicate a display name. Role/job compatibility and operational worker assignments are the exact C8 matrix loaded into `buildings.json`.

### C9.2 Required use of theory code and concepts

**Mandatory rule:** before implementing a system, inspect the relevant theory code/example and reuse or adapt it whenever its algorithm or pattern fits the framework and MVP. Record in the implementation PR/step notes: lecture/page or snippet name, target source file, what is reused, and any API adaptation. If no snippet applies or reuse would conflict with current code, record the concrete reason and use the smallest compatible implementation. Never paste a slide signature without checking the current header; preserve the framework's ownership, matrix, GL-state and C++20 conventions.

| System | Theory material to inspect and adapt | Plan application / compatibility note |
|---|---|---|
| Scene and entities | T08: scene graph traversal, transform hierarchy, explicit ownership/deferred destruction and scene serialization/loading examples. | Adapt to existing `Entity`, `getGlobalMatrix()` and current `SceneParser::parse`; implement missing renderable entity and JSON loading. Slide `parseScene`/`EntityMesh` signatures are not current APIs. |
| Grid, modular world | T10: grid environments, modular tile/terrain composition and world rendering. | Apply to 1 m grid / 1 m–2 m tiles; keep gameplay footprint separate from visual bounds. |
| Mesh materials and transforms | T07: transform matrices, material/texture/shader examples; T20: lighting/fog visual treatments. | Reuse uniform/shader concepts only after matching actual shader uniforms and MTL contract. Keep advanced lighting deferred if it threatens MVP. |
| Camera | T11: camera/controller separation and indirect control. | Adapt to existing `Camera`, do not duplicate projection math without reason. |
| Picking/collision | T12: ray generation and mesh/bounds picking. | Use current `Camera::getRayDirection` and `Mesh::testRayCollision`; grid occupancy handles construction/navigation. Do not invent missing `Collision`/`EntityCollider` APIs. |
| AI and navigation | T13: state-machine transition pattern, goal selection and pathfinding. | Adapt the state-machine pattern. Prefer the specified four-neighbor BFS over the broken/stale A* integration; do not call absent `AStarFindPathNoTieDiag`. |
| UI | T16: orthographic HUD, pointer hit testing and render order/state handling. | Adapt to the existing `Camera::setOrthographic`, `drawText` and SDL input; restore GL state explicitly. |
| Asset ingestion | T14: placeholders, asset preparation and integration workflow. | Verify each selected OBJ/MTL in the actual loader and keep licenses with runtime copies. |
| Performance | T09: culling, batching/instancing and profiling. | Static scene groups (terrain) and colonist views are instanced by design (C9.1); any further batching or culling only after profiling (P11). |
| Audio and delivery | T17: audio initialization/playback/lifecycle; T19: menu, help, loading, outcome and packaging checklist; T22: scope/maintainability. | Follow at H5; inspect BASS headers/runtime DLL availability and course submission requirements rather than assuming historical slide details. |

Do not add features solely because a lecture contains a snippet. Reuse is mandatory where applicable; feature scope still follows MVP/GDD precedence.

## D. Implementation Steps

### Shared build and validation procedure

Run from `repo_compartido/TJE_Framework` (the same commands as the framework README):

```powershell
cmake -S . -B build
cmake --build build --config Debug --target TJE_Framework arkfall_tests
ctest --test-dir build -C Debug --output-on-failure
python tools/generate_arkfall_scene.py --check
.\build\Debug\TJE_Framework.exe
```

Run the game from the framework directory so the relative `data/...` paths resolve.

After each step: build Debug, run `arkfall_tests` (every step adds its headless tests), run the scene/scenario check when data changed, execute the step's focused acceptance scenario, and inspect the console for missing assets, GL errors and unexpected state transitions. Add Release validation at integration milestones and in P11.

### P01 — Establish a dependable application boundary

**Covers:** foundation for every requirement.  
**Dependencies:** none.  
**Status:** done. Escape still quits the game; P04 turns it into cancel/close and P10 adds the menu.

**Files:** existing `TJE_Framework/src/main.cpp`, `TJE_Framework/src/game/game.h`, `TJE_Framework/src/game/game.cpp`, `TJE_Framework/src/framework/input.cpp`; CMake only as necessary for build/test configuration.

**Changes, in order:**

1. Configure/build the untouched baseline and record its result.
2. Replace early SDL quit return with a common exit path.
3. Add proposed `Game::~Game()` and explicit startup failure reporting.
4. Move window/context destruction to one owner after game destruction.
5. Reset `mouse_wheel_delta` every frame.
6. Reserve Escape for cancel/menu behavior; move shader reload to a debug-only key that does not conflict with GDD controls.

**Acceptance:** Escape and window-close each release the game before GL teardown; one wheel event affects one frame.

**Risk:** resource destructors call GL. Never destroy the context first.

### P02 — Prove selected assets and a renderable scene

**Covers:** MVP-01 foundation.  
**Dependencies:** P01.  
**Status:** done; see [P02_asset_report.md](steps_reports/P02_asset_report.md), including the 24 Nov corrections.

**Files:** new `TJE_Framework/src/game/asset_catalog.h/.cpp`, `TJE_Framework/src/game/colony_world.h/.cpp`; modified existing `TJE_Framework/src/game/scene_parser.h/.cpp`, `TJE_Framework/src/game/game.cpp`, `TJE_Framework/src/graphics/mesh.cpp` and CMake for the pinned JSON header; new `TJE_Framework/data/arkfall/{assets,materials,scene}.json`, selected runtime model copies and `TJE_Framework/data/shaders/arkfall_lit.fs`.

**Contracts/data:** proposed `EntityMesh::render(Camera*)`; borrowed `Mesh*`, value `Material`, explicit normalization/pivot transform; `AssetCatalog::load()` returns structured success/error results; `SceneParser::parse(path, catalog)` returns `SceneLoadResult`, then `ColonyWorld::buildStaticViews(result)` creates views. Asset definitions are not hard-coded in `asset_catalog.cpp`.

**Changes:**

1. Implement `EntityMesh` with `getGlobalMatrix()`.
2. Upload `u_model` and verified `u_viewprojection`.
3. Add a fragment shader using MTL `u_Kd`, ambient/directional lighting and an instance tint.
4. Handle missing texture maps through `u_maps`; never require a diffuse texture for colored MTL assets.
5. Initialize MTL material fields deterministically.
6. Add parser bounds checks for material runs and fixed-size names; release temporary parse buffers.
7. Implement strict `assets.json` and `scene.json` loading through the pinned JSON library; validate IDs, paths, transforms, materials and `blocksNavigation` before creating GL resources.
8. Complete and use `SceneParser` to load the static map scene into `ColonyWorld`; runtime colonists/buildings remain simulation views, not static scene entries.
9. Load only assets referenced by the catalogs/scene/buildings; do not load the full pack.
10. Render a terrain tile, astronaut, doorway and machine together; verify each selected asset's scale, pivot, face direction and MTL colors.

Use uniform asset scaling initially; this keeps the existing basic vertex shader's normal transformation adequate.

**Acceptance:** distinct MTL colors remain visible; astronaut is approximately 1.8 m; all static instances listed in `scene.json` appear at their specified transforms; malformed JSON, missing asset, invalid reference or invalid matrix produces a useful startup error with file/path; no scene object creates gameplay collision except an explicit `blocksNavigation` entry.

**Risks:** ignored OBJ groups, material-run overflow, incorrect facing and binary-cache staleness. Validate source OBJ loading before trusting generated `.mbin` caches.

### P03 — Prove navigation through the Exit Door

**Covers:** MVP-01, MVP-05 foundation.  
**Dependencies:** P02.  
**Status:** done; see [P03_navigation_report.md](steps_reports/P03_navigation_report.md).

**Files:** new `TJE_Framework/src/game/arkfall_types.h`, `TJE_Framework/src/game/navigation_grid.h/.cpp`, `TJE_Framework/src/game/scenario_loader.h/.cpp`, `TJE_Framework/src/game/colony_simulation.h/.cpp`, `TJE_Framework/data/arkfall/scenario.json`; modified `TJE_Framework/src/game/colony_world.h/.cpp`.

**First observable result:** one colonist walks between a mine access point, the Exit Door and Storage. This follows the risk-first instruction in MVP p. 2.

**Prepared before P03 (24 Nov 2026; all of it is now implemented):**

- `data/arkfall/scenario.json` (schema 1) exists and is the source of truth for the grid (`64×64`, 1 m, origin `[-32,-32]`), the interior rectangle, `base.exitDoors[]` (id, `openAtStart`, `crossings[]` of `{outside, inside}` cells), `deposits[]` (id, resource, cell — deposit cells block), `staticBlockers[]` (id, inclusive `min`/`max` cell rectangle), `initialColonists[]` (id, job, cell, needs) and the temporary `debugRoute` (colonist id, `loop`, labelled stop cells). P03 writes the strict C++ `ScenarioLoader` for exactly this schema using `json_data` (`readCell`, `readInt`, `readEnum`, `readFloatInRange`, `requireArray`, `validateKeys`, `checkSchemaVersion`) and the shared types in `arkfall_types.h` (`Cell`, `Zone`, `DoorPortal`, `DepositDefinition`, `ColonistState`, `Route`).
- Scripted route stops: iron mine access `(9,12)` (east of the iron deposit `(8,12)`), door crossing `(23,31)→(24,31)`, Storage access `(32,33)` (west of the 2×2 `storage_preview` footprint `(33..34, 32..33)`). The colonist starts at `(18,31)`.
- Static blockers are only the two deposits and the two placeholder machines; their scene instances are centred on their footprints. `tools/generate_arkfall_scene.py` regenerates `scene.json` from `scenario.json` + `assets.json`, re-checks these rules and runs a BFS over the debug route; `--check` fails if the files diverge.
- `scene.json` contains no colonist. Spawn colonists with `ColonyWorld::createDynamicView(assetId, materialId)` after adding the colonist asset to the set passed to `AssetCatalog::loadReferencedAssets()`; move them every frame with `setDynamicViewPose(id, gameplayPosition, yaw)` and remove them with `destroyDynamicView(id)`. Views sharing asset/material are drawn as one instanced group. `setDynamicViewPose` adds the visual floor height (0.1 m indoors) from `walkableSurface` assets; gameplay stays at y = 0.
- Use `world_transform::yawFromDirection(dx, dz)` for facing; `forwardAxis` from `assets.json` is applied automatically.
- `Game::update` runs the camera on real time and calls `Game::fixedUpdate(1/30 s)` 0–8 times per frame through `FixedStepClock` (0.25 s clamp, backlog dropped, pause support). Put `ColonySimulation::tick` in `fixedUpdate` and the view sync after the step loop in `update`; use `simulation_clock.getSimulationTime()` for gameplay time.
- The `arkfall_tests` target compiles only headless sources listed in `ARKFALL_HEADLESS_SOURCES`; add `navigation_grid.cpp`, `scenario_loader.cpp` and `colony_simulation.cpp` there and put the navigation checks in `tests/navigation_tests.cpp`.

**Changes:**

1. Implement strict `scenario.json` parsing/validation and one shared cell↔world coordinate conversion for grid, camera picking, placement preview and visuals.
2. Build the indoor boundary and one completed debug doorway.
3. Implement four-neighbor BFS and route reconstruction.
4. Add a temporary scripted route through the three locations.
5. Move using a distance budget; snap exactly to reached waypoints.
6. Derive yaw from travel direction; keep scale independent of movement.
7. Add a debug occupancy/path overlay.

Movement pseudocode:

```text
remaining = speed * dt
while remaining > 0 and route has next point:
    distance = length(next - position)
    if distance <= remaining:
        position = next
        remaining -= distance
        advance waypoint
    else:
        position += normalized(next - position) * remaining
        remaining = 0
```

**Acceptance:** an obstructed route detours; a sealed boundary cannot be crossed; failed searches return empty routes; movement does not overshoot.

**Navigation contract:** `NavigationGrid` holds per-cell `blocked` and `zone` (inside/outside) plus the door crossings; `canStep(a, b)` requires both cells in bounds and unblocked, and when the zones differ the edge must be a crossing of an open door. A closed door seals the boundary; no wall cell is ever blocked.

**Data acceptance:** loading rejects wrong schema versions, duplicate/out-of-bounds cells, missing portals, non-adjacent or non-contiguous door crossings, crossings whose `outside`/`inside` zones are wrong, impossible spawn cells, and any scene blocker inconsistent with scenario occupancy. Scenario load failure leaves no partial simulation/world.

**Automated checks:** start=goal, unreachable goal, narrow doorway, obstacle detour and repeated searches.

### P04 — Add camera, selection and minimal command UI

**Covers:** MVP-02, MVP-03, MVP-15 foundation.  
**Dependencies:** P03.  
**Status:** done; see [P04_camera_ui_report.md](steps_reports/P04_camera_ui_report.md). `ColonyUI` is split into a headless `ColonyUI` (state, layout, hit testing) and an OpenGL `ColonyUIRenderer`.

**Files:** new `TJE_Framework/src/game/strategy_camera.h/.cpp`, `TJE_Framework/src/game/colony_ui.h/.cpp`; modified `TJE_Framework/src/game/game.h/.cpp`, `TJE_Framework/src/game/colony_world.h/.cpp` (view sync and picking), `TJE_Framework/src/game/colony_simulation.h/.cpp` (command queue), `TJE_Framework/src/game/arkfall_types.h` (`GameCommand`, `CommandResult`).

**Changes:**

1. Track focus position, yaw, pitch and orbit distance.
2. Default to approximately 50° downward view, framing the base and both deposits (GDD 3.2).
3. Implement WASD pan, Q/E rotation, middle-drag rotation and wheel zoom with distance limits; add optional edge scrolling (GDD 3.3) behind a toggle.
4. Remove the framework example controls still in `Game`: left-drag camera rotation and the middle-click mouse lock. Keep the cursor unlocked during normal play.
5. Recalculate view/projection before picking.
6. Generate rays using verified `Camera::getRayDirection`.
7. Pick nearest positive hit; use bounds first, mesh intersection when necessary. Picking returns simulation IDs (`ColonistId`, later `BuildingId`): each dynamic instance keeps its ID and is tested with its transformed picking bounds.
8. Consume UI clicks before world selection.
9. Add build-button shell, object popup and debug resource display.
10. Add the `GameCommand` queue and `ColonySimulation::apply`, applied once per frame before the ticks (C4); route the P03 debug keys through it.
11. Move the per-frame view sync and the debug overlay out of `Game` into `ColonyWorld::syncVisuals(simulation, alpha)`.
12. Add a pause toggle through `FixedStepClock::setPaused` (GDD: −/+ for pause and speed; a speed multiplier is optional). Escape cancels or closes the current mode or popup and no longer quits; until the P10 menu exists, quit with the window close button.

**Input contract:** UI hit testing uses drawable/logical coordinate conversion after resize; UI receives pointer input first. In world mode, left-click selects the nearest positive ray hit; equal-distance ties resolve by stable entity ID. In build mode, the ray intersects the y=0 placement plane, snaps to a 1 m cell center and updates the ghost. R rotates the ghost by 90°; left-click commits only when server-side/simulation-side `validatePlacement` returns valid; right-click or Escape cancels the unplaced ghost. Invalid ghosts show a concise reason, not color alone. UI buttons capture mouse-down and mouse-up consistently so dragging from a button into the world cannot place a building.

**Acceptance:** clicking UI does not select objects behind it; left click never rotates the camera; camera still works while simulation is paused; selection survives camera rotation and resize; the initial view shows the base and both deposits; Escape never quits the game.

Use the current `Camera::getRayDirection` implementation and verify whether the returned direction is normalized and in world space before computing distances. Convert SDL logical mouse coordinates to drawable pixels when high-DPI scaling is active. Recompute view/projection before ray generation. Selection is visual picking only; grid occupancy remains authoritative for movement/building collision.

**Risks:** mouse Y inversion, drawable versus logical window dimensions, picking against previous-frame matrices.

### P05 — Establish inventory and the first playable production loop

**Covers:** MVP-06, MVP-09 and part of MVP-10.  
**Dependencies:** P04.  
**Status:** done (25 Nov 2026), see [P05_production_report.md](steps_reports/P05_production_report.md). Its door socket, `base.interior` and interior-zone placement rule are replaced in P05B (base layout change of 27 Nov 2026).

**Files:** new `TJE_Framework/src/game/building_catalog.h/.cpp`, `TJE_Framework/data/arkfall/buildings.json`, `TJE_Framework/data/arkfall/dev/production.json`, `TJE_Framework/tests/building_tests.cpp`, `TJE_Framework/tests/production_tests.cpp`; modified `TJE_Framework/src/game/arkfall_types.h`, `TJE_Framework/src/game/colony_simulation.h/.cpp`, `TJE_Framework/src/game/scenario_loader.h/.cpp`, `TJE_Framework/src/game/colony_world.h/.cpp`, `TJE_Framework/src/game/colony_ui.h/.cpp`, `TJE_Framework/src/game/game.cpp`, `TJE_Framework/src/main.cpp` (`--scenario`), `TJE_Framework/data/arkfall/{assets,colonists,scenario}.json`, the needed building model copies and `TJE_Framework/tools/generate_arkfall_scene.py`.

Use a **temporary developer scenario** (`data/arkfall/dev/production.json`) with completed mine, Storage and Iron Processor; this is not the shipped starting scenario.

**Changes:**

1. Create `buildings.json` with all 13 definitions and the C8 values, and a strict `BuildingCatalog` loader (schema in C9.1). Every later step reads these definitions; no C++ table of building values is ever written.
2. Add building records with stable `BuildingId`s. Footprints block their cells in `NavigationGrid` (bumping the revision) and access cells are validated. An Exit Door building completes onto a door socket and opens it.
3. Extend `scenario.json` with `initialInventory`, `cargoCapacity` and `initialBuildings` (empty in the shipped scenario). `Game` takes the scenario path from `--scenario <path>` (default `data/arkfall/scenario.json`); tests load dev scenarios directly.
4. Spawn building views from their `buildings.json` visuals (copy the needed OBJ/MTL into `data/arkfall/models` and register them in `assets.json`). Remove the P02/P03 placeholder blockers (`oxygenator_preview`, `storage_preview`) from `scenario.json` and regenerate `scene.json`.
5. Add colonist names from a unique pool in `colonists.json`, and role assignment commands.
6. Implement item inventory and capacity queries, including the temporary cargo capacity used until the first Storage completes.
7. Add work-slot reservation/release.
8. Assign nearest reachable eligible jobs.
9. Produce ore only from physically present Miners.
10. Add iron→Steel atomic processing.
11. Make full capacity and missing inputs invalidate production jobs.
12. Display current task, workers present/reserved and blocking reason.

**Acceptance:** a Miner travels to work, produces ore, and eventually staffs an available processor; changing role releases the old slot. Full Storage never deletes resources.

**Test:** two Miners competing for the last slot; repeated job changes; processing while inventory is exactly full; `buildings.json` rejection cases (missing type, duplicate id, unknown role or deposit, invalid footprint or access offset, unknown visual asset).

### P05B — Build the base from domes and corridors

**Covers:** the base layout change of 27 Nov 2026; foundations of MVP-03, MVP-04 and MVP-05.  
**Dependencies:** P05. **Must come before P06**, whose oxygen, suit-refill and idle rules depend on which cells are inside.  
**Already done (27 Nov 2026):** the `airlock`, `corridor_floor`, `corridor_wall_frame`, `corridor_arch` and `corridor_junction` models and their `assets.json` entries, the reference view rules in `tools/base_layout_rules.py`, and the `--scene` option with a static preview (C5.2). P05B turns them into simulation-driven buildings and views.  
**Status:** done (27 Nov 2026), see [P05B_base_layout_report.md](steps_reports/P05B_base_layout_report.md). The static preview was removed (replaced by `dev/base_layout.json`); dome shells move to P07.

**Files:** `TJE_Framework/src/game/navigation_grid.h/.cpp`, `TJE_Framework/src/game/arkfall_types.h`, `TJE_Framework/src/game/building_catalog.h/.cpp`, `TJE_Framework/src/game/scenario_loader.h/.cpp`, `TJE_Framework/src/game/colony_simulation.h/.cpp`, `TJE_Framework/src/game/colony_world.h/.cpp`, `TJE_Framework/src/game/colony_ui.h/.cpp`, `TJE_Framework/src/game/colony_ui_render.cpp`, `TJE_Framework/tools/generate_arkfall_scene.py`, `TJE_Framework/data/arkfall/{assets,buildings,materials,scenario,scene}.json`, `TJE_Framework/data/arkfall/dev/production.json`, new `TJE_Framework/data/arkfall/dev/{base_layout,p03_navigation}.json`, the dome-shell models, new `TJE_Framework/tests/base_layout_tests.cpp`, and the navigation, scenario, building and production tests that assume the fixed rectangle.

**Changes:**

1. **No fixed interior.** Remove `base.interior` and `base.exitDoors` from `scenario.json`, `ScenarioLoader` and the scene generator. Every cell starts outside. `scene.json` keeps the terrain and the deposits only; regenerate it. `NavigationGrid` gains `setZone(Cell, Zone)`, which bumps the revision.
2. **Corridor type.** Add `BuildingType::Corridor` and its `buildings.json` definition (C8): placement `corridor`, footprint 1×1, walkable, `insideOffsets` `[[0, 0]]`. `initialBuildings` accepts corridor strips `{"type": "corridor", "from": [x, z], "to": [x, z]}`: the inclusive rectangle between the two cells must be straight and exactly 2 cells wide, and it expands to one record per cell, row by row from `from`.
3. **Exit Door as an airlock.** Placement `airlock`, walkable 2×3 footprint, `insideOffsets` for the two chamber rows and two `crossings` in `buildings.json` (C5, C9.1). In `initialBuildings` it takes `origin` + `quarterTurns` like any building; `socket` is removed. When it completes, its chamber becomes inside and both crossings are registered as one door with `NavigationGrid::addDoor(…, true)`.
4. **Completion effects.** A completed Corridor or Exit Door turns its `insideOffsets` cells inside. Inside cells never return outside, because the MVP has no demolition. Every zone change bumps the grid revision, so routes replan.
5. **Placement rules (C5).** Update `validatePlacement` with the new codes: `needs_network` (a corridor not adjacent to the base network or its own strip, or a dome without an entrance candidate on it) and `on_network` (a footprint, or an exterior building's access cell, on a corridor or door cell). Remove `wrong_zone` for domes and the socket codes (`socket_taken`, `door_cells`, `unknown_socket`) for doors. The `enclosed` check is added in P07 with the other connectivity checks.
6. **Dome entrances.** For a dome, the access offsets are entrance candidates, and the entrances are the candidates that are inside cells. Recompute them whenever the zone map changes. Work slots, and from P06 the services, use entrances only. Construction may use any walkable candidate.
7. **Hidden presence.** Add a per-colonist current dome (building ID or none). It is set while the colonist is present at an entrance of a completed dome in `Working` (P06 adds `Refilling` and idle waiting) and cleared when the colonist leaves. Add the read-only query `occupants(BuildingId)`.
8. **Views.** `ColonyWorld` skips hidden colonists when drawing and picking. Corridor floors, walls, arches and junction caps follow the C5.2 rules (port `tools/base_layout_rules.py` to a headless C++ helper and test it against the same layouts), and colonists on Exit Door and corridor cells are drawn on the passage axis (C5.2). Rebuild the corridor views when the grid revision changes. The Exit Door uses the `airlock` visual; domes use their closed shell visuals from `buildings.json`.
9. **Popups.** A dome's building popup lists its occupants (name and activity); clicking a name opens that colonist's popup. A hidden colonist's popup says "Inside <building> #id". Corridor cells get a minimal popup (type and construction state).
10. **Scenarios.** Rewrite `dev/production.json` with an Exit Door, a corridor and the domes along it. Add `dev/base_layout.json` (an Exit Door, an L-shaped corridor, a Storage and an Iron Processor, an Iron Mine and Miners outside) for the acceptance below. The P03 `debugRoute` crosses the old fixed door, so it moves now (earlier than planned in P07) to `dev/p03_navigation.json`, which starts with a completed Exit Door and corridor that the route crosses. The shipped scenario loses `debugRoute` and keeps no buildings.

**Acceptance:** in `dev/base_layout.json`, a Miner walks from the outside through the airlock and along the corridor in view. The Miner disappears at the processor dome when it starts working, is listed in that dome's popup, and is visible again when it leaves. Colonists outside walk around the corridors and never step between a corridor and the outside except through the door. The P05 production results still hold in the rewritten `dev/production.json`.

**Tests:** zones change only on completion; both crossings are registered only when the door completes; corridor adjacency (accepted, rejected, chained through its own strip); a dome with and without an entrance candidate on the network; entrances recomputed after a new corridor; an exterior access cell on a corridor is rejected; wall, arch and junction placement for straight, L, T and cross layouts (same results as `tools/base_layout_rules.py`); the passage-axis offset for straight, junction and airlock cells; the hidden flag and occupants are set and cleared; corridor strips in `initialBuildings` (diagonal, 1-wide, 3-wide or out-of-bounds strips rejected); deterministic replay.

**Risks:** a dome whose only entrance candidate is a corridor blueprint that never completes (its workers then have no entrance: report "no entrance" in the popup); a colonist standing on a cell that becomes inside (allowed: that colonist is simply indoors); idle colonists piling up at one entrance (allowed: colonists may share cells, C5).

### P06 — Add survival and utility dependencies

**Covers:** MVP-07, MVP-08, MVP-11 and MVP-14 foundation.  
**Dependencies:** P05B.  
**Status:** done (27 Nov 2026), see [P06_survival_report.md](steps_reports/P06_survival_report.md). Decisions made there: the need tuning lives in `colonists.json` (`needs`); the suit refill point is the airlock chamber of a powered door while the base has oxygen; with no service available a colonist keeps its task.

**Files:** `TJE_Framework/src/game/colony_simulation.h/.cpp`, `TJE_Framework/src/game/arkfall_types.h`, `TJE_Framework/src/game/building_catalog.h/.cpp`, `TJE_Framework/src/game/colony_ui.h/.cpp`, `TJE_Framework/src/game/scenario_loader.h/.cpp`, `TJE_Framework/data/arkfall/{buildings,colonists,scenario}.json`, `TJE_Framework/data/arkfall/dev/survival.json`, `TJE_Framework/tests/survival_tests.cpp`.

**Changes:**

1. Add the three needs and per-tick decay.
2. Add power snapshot evaluation.
3. Add water flow and allocation.
4. Add indoor oxygen coverage, mine oxygen, suit consumption and the suit refill on inward crossing of a powered door with base oxygen coverage (an unpowered door stays passable).
5. Implement service navigation and refill states using the `eat`/`drink` services declared in `buildings.json` (MVP: Storage, used at its entrances), plus the idle rule of C6. Extend the P05B hidden presence to `Refilling` and to idle colonists waiting at a dome entrance.
6. Implement Farmer occupancy and vegetable production.
7. Add interruption/release/retry handling.
8. Mark deaths, release tasks and update living population.

**Update order:**

```text
apply commands and completed construction changes
calculate utilities
decay needs and mark deaths
interrupt/select/reserve tasks
advance movement and door crossings
perform services and production
evaluate outcome
```

A building completed during a tick becomes operational on the next tick. Use this rule consistently.

**Acceptance:** no Farmer means no vegetables; no power means no mine production; insufficient indoor oxygen drains everyone indoors, in domes and corridors alike; powered working Miners retain mine oxygen; disabled services do not refill needs; a colonist eating or drinking at a Storage is hidden and listed in its popup.

**Risks:** urgent-task oscillation, use of unavailable services, mine oxygen accidentally supplying the base, dead workers retaining slots.

### P07 — Implement paid construction and the real starting scenario

**Covers:** MVP-04 and completes its integration with MVP-05/08.  
**Dependencies:** P06.  
**Status:** done (28 Nov 2026), see [P07_construction_report.md](steps_reports/P07_construction_report.md).

**Files:** `TJE_Framework/src/game/colony_simulation.h/.cpp`, `TJE_Framework/src/game/navigation_grid.h/.cpp`, `TJE_Framework/src/game/colony_ui.h/.cpp`, `TJE_Framework/src/game/colony_world.h/.cpp`, `TJE_Framework/src/game/scenario_loader.h/.cpp`, `TJE_Framework/data/arkfall/{assets,buildings,colonists,materials,scenario,scene}.json`, `TJE_Framework/data/arkfall/models/*` (all building visuals), `TJE_Framework/tools/generate_arkfall_scene.py`, `TJE_Framework/tests/construction_tests.cpp`, `TJE_Framework/tests/shipped_data_tests.cpp`.

**Changes:**

1. Use the 14 `buildings.json` definitions (the 13 MVP types plus Corridor, P05B) for placement; any missing field is added to that file and its loader, never to C++.
2. Add Base (Exit Door, Corridor and the domes) and Exterior build tabs.
3. Preview footprint, orientation and validity.
4. Rotate footprints in 90° increments with R.
5. Validate location, resource cost, deposit type and connectivity, using the P05B placement rules plus the `enclosed` check of C5: corridors and footprints must never cut the outside into separate regions that hold exterior targets.
6. Commit cost, occupancy and blueprint atomically.
7. Assign one nearest Engineer to its construction access.
8. Accumulate progress only while that Engineer is present.
9. Preserve progress when interrupted.
10. Switch to the JSON-defined no-base, 12-colonist starting scenario and validate its full bootstrap build order before release. `shipped_data_tests` checks the 12-colonist cast (4/6/2), cargo and passenger values; the loader does not.
11. Corridor placement: press and drag from the network to lay a straight 2-cell-wide strip (axis locked to the larger drag direction; R picks which side of the cursor the second lane goes). The preview shows every cell's validity, the arches and junction caps it will create (C5.2) and the total cost. Each valid cell becomes its own blueprint, row by row from the start of the drag, so the strip grows outwards from the network. The whole strip is rejected when it cannot be paid in full.
12. The Exit Door is placed like any other building (no socket). The first Exit Door is built from its outer side and creates the first inside cell. Corridors and domes are then built from the inside cells next to them.
13. Mines: the footprint must contain exactly one free deposit of the required resource (C5). Switch the copper deposit visual to `rock_crystals.obj` so the two deposit types are easy to tell apart.
14. Copy and register the remaining building visuals (A5), including the dome shells (moved here from P05B); the Solar Panel uses a small team-authored OBJ/MTL instead of generated geometry.

Construction payment occurs once at placement. Canceling the unplaced ghost is free. For MVP, placed blueprints cannot be demolished/canceled; say this in the UI rather than implying a refund mechanic.

**Acceptance:** all 13 types and corridors can be constructed; mines require matching deposits; no placement encloses an exterior target, blocks the only door or traps a worker. Initial cargo can establish the first life-support and production chain without cheats.

**Suit check for construction (team decision, 27 Nov 2026).** Construction jobs go through the same outdoor-job suit check as work (P06 `suitAllowsOutdoorJob`): an Engineer does not walk to an outside construction access cell when its suit cannot last the trip there and back to a refill point above the threshold. Unlike P06 work selection, the check depends on the **cell**, not the building type: a dome built from an outside candidate is an outdoor job too. **Exception:** the check is skipped when staying inside would not save the colonist, i.e. the base has no oxygen coverage (`UtilitySnapshot::oxygen_covered` is false), so the suit drains at the same rate inside and out. Without it, a base whose Oxygenators lost power could deadlock: the Solar Panel that fixes it is an outdoor job no Engineer below 20 would accept. A dome blueprint prefers an inside entrance candidate as its construction cell when one is reachable. Tests: an Engineer with Oxygen below 20 refuses an outdoor blueprint while the base is covered, accepts it while the base has no coverage, and builds a dome from an inside candidate when both exist.

**Risk:** a blueprint blocks its own builder. Access cells must be outside occupied footprints. A corridor ring can enclose a deposit or a mine, which the `enclosed` check must reject before payment. The first Exit Door must be constructible from its outer side before any inside cell exists.

### P08 — Complete copper, Aurite and storage progression

**Covers:** MVP-09, MVP-10, MVP-13 foundation.  
**Dependencies:** P07.  
**Status:** done (29 Nov 2026), see [P08_economy_report.md](steps_reports/P08_economy_report.md). Decisions made there: the Exit Door, Storage and Solar Panel cannot be switched off; switching off releases the workers at once and keeps the progress; storage saturation is solved by the player (switch, more Storages), and the dev scenario deadlocks at 255 Aurite without it.

**Files:** `TJE_Framework/src/game/colony_simulation.h/.cpp`, `TJE_Framework/src/game/building_catalog.h/.cpp` (only if a new field is needed), `TJE_Framework/src/game/colony_ui.h/.cpp`, `TJE_Framework/data/arkfall/{buildings,scenario}.json` and dev scenarios, `TJE_Framework/tests/economy_tests.cpp`.

**Changes:**

1. Add copper extraction and processing.
2. Add Aurite's two-input recipe.
3. Ensure eligibility considers inventory after the whole transaction.
4. Add additional Storage construction/capacity.
5. Expose production-blocked reasons and storage occupancy.
6. Verify the scheduler eventually staffs processors when mines cannot output.
7. Add a simple enabled/disabled control for every building with an operating cost (producers and consumers). It resolves storage saturation and lets the player recover from an all-or-nothing brownout (C7); keep it separate from deferred priority mechanics.

**Acceptance:** 300 Aurite can be accumulated through normal mining/processing; no raw ore can pay a Steel/Component construction cost.

**Tests:** missing either Aurite input, simultaneous producers competing for inputs, capacity boundary, interrupted workers and long deterministic runs.

**Risk:** an apparently functioning economy can deadlock because all capacity is occupied by unwanted ore. Treat this as an economy failure, not merely a UI inconvenience.

### P09 — Add arrivals and definitive outcomes

**Covers:** MVP-12, MVP-13, MVP-14.  
**Dependencies:** P08.

**Status:** done (30 Nov 2026), see [P09_outcome_report.md](steps_reports/P09_outcome_report.md). Decisions made there: the batch size and the victory population are also `scenario.json` data (`rocketBatchSize`, `victoryPopulation`); a call needs a completed Exit Door, and arrivals land only on cells that can walk to its outer cell; after an outcome `tick()` does nothing and every command is refused with `game_over`.

**Files:** `TJE_Framework/src/game/colony_simulation.h/.cpp`, `TJE_Framework/src/game/colony_ui.h/.cpp`, `TJE_Framework/src/game/colony_world.h/.cpp`, `TJE_Framework/src/game/scenario_loader.h/.cpp` (`arkPassengers`, `arrivalDefaultJob`), `TJE_Framework/data/arkfall/scenario.json`, `TJE_Framework/tests/outcome_tests.cpp`.

**Changes:**

1. Add a “Call rocket” button to the popup of a completed, powered Landing Pad and the GDD shortcut (select the pad, press L); selection alone must not trigger repeated arrivals.
2. Spawn the batch on the free access cells around the called Landing Pad, then on the nearest free exterior cells found by BFS from the pad; check that every arrival has a route to the outer cell of a completed Exit Door before committing.
3. Commit passenger decrement and spawn batch together.
4. Spawn each colonist with full needs and the `arrivalDefaultJob` specified in `scenario.json` (MVP default: Engineer); choose names deterministically from the colonist catalog.
5. Require role reassignment through the existing popup.
6. Evaluate defeat when living population is zero.
7. Evaluate victory when any Beacon is complete and living population is at least 100.
8. Stop simulation on either outcome; keep UI responsive.

Retain total passenger accounting: initial 12 plus 188 aboard, with deaths never replenishing the pool. The last call may contain fewer than 10; expose that number before activation.

**Acceptance:** each call produces exactly one batch; repeated frames do not duplicate it; the final partial batch is correct; Beacon-first and population-first both win; population is not consumed.

### P10 — Complete the gameplay UI and restart

**Covers:** MVP-03, MVP-06, MVP-15; delivery completeness foundation.  
**Dependencies:** P09.

**Status:** done (1 Dec 2026), see [P10_ui_restart_report.md](steps_reports/P10_ui_restart_report.md). Decisions made there: the title, help and pause screens are modal (no camera, world clicks or simulation steps behind them); the outcome panel is not modal, so the frozen colony can still be inspected; Restart re-initialises the simulation from the scenario kept at startup and never reloads assets; the colony numbers moved from the top bar to the resource bar and a new objectives box tracks the Beacon, its Aurite and the population.

**Files:** `TJE_Framework/src/game/colony_ui.h/.cpp`, `TJE_Framework/src/game/game.h/.cpp`, `TJE_Framework/src/game/colony_simulation.h/.cpp`, `TJE_Framework/src/game/colony_world.h/.cpp`.

**Changes:**

1. Finish the resource bar: six items, capacity, power, water, oxygen coverage, living population and ark passengers.
2. Add three need bars, role controls and current task to colonist popup.
3. Add construction progress, occupancy, operation and blocking reason to building popup.
4. Show objective progress: Beacon, Aurite and population.
5. Implement contextual Escape/right-click cancellation.
6. Add a minimal title/menu screen (Start, Help, Quit) and outcome panels with Restart and Menu buttons. Escape, when there is nothing to cancel, opens an in-game pause menu with Quit.
7. Reset simulation, reservations, paths, selections, command queues and timing accumulator together.
8. Reuse application resource caches across restart.

Render 3D first, then UI quads and text. `drawText` changes GL depth/culling state; restore explicit UI state between text and quad batches.

**Acceptance:** restart produces the same clean initial scenario; dead targets never leave dangling popup references; every rejected player action gives a visible reason.

### P11 — Validate performance, resource lifetime and delivery

**Covers:** all requirements; academic delivery gate.  
**Dependencies:** P10.

**Status:** implemented (1 Dec 2026), see [P11_delivery_report.md](steps_reports/P11_delivery_report.md); still to do by the team on Windows: Debug and Release play-throughs, `tools/package_release.ps1` and the package test on another machine (items 2 and 9). Decisions made there: the dev tools (F1/F2) join the P03 debug keys as Debug-only; the action sounds are synthesised by `tools/generate_sounds.py`; frustum rejection works per view (the box around all instances of an asset/material group); no extra batching, because the simulation costs well under 1 ms per tick at 200 colonists and the render cost must first be measured in the game.

**Files:** `TJE_Framework/tests/*`, `TJE_Framework/CMakeLists.txt`, `TJE_Framework/README.md`, `TJE_Framework/src/framework/audio.cpp`, `TJE_Framework/data/audio/`; rendering changes only where profiling justifies them.

**Changes:**

1. Extend the headless suites started in P02–P03 with economy, outcome and long-run determinism tests (E2).
2. Build and play through Debug and Release.
3. Profile at 100 and 200 living colonists.
4. Add frustum rejection for fully outside bounds.
5. Keep mandatory scene/terrain instance groups from P02; batch or instance other repeated meshes only if measured rendering cost warrants it.
6. Add help/loading feedback (the title/menu exists since P10) and action sounds; keep the P03 debug keys in Debug builds only.
7. Correct audio failure/cache cleanup before using it.
8. Package executable, runtime DLLs, data, license and instructions.
9. Test the package outside Visual Studio and on another machine.

Do not copy example shader/picking signatures from the slides without checking current headers.

**Acceptance:** a full win and deliberate defeat are possible without debug commands; multiple restarts remain stable; missing audio hardware does not prevent gameplay; Release package resolves all assets through relative paths.

## E. Milestones and Validation

### E1. Dependency milestones

| Milestone | Steps | Executable result |
|---|---|---|
| **H0 — Stable foundation** | P01–P02 | Correctly colored scene and dependable startup/shutdown. |
| **H1 — Navigation proof** | P03–P04 | One colonist crosses the Exit Door; camera and selection work. |
| **H2 — Playable colony slice** | P05, P05B, P06 | Autonomous work in a base of domes and corridors, food/water/oxygen, production and death. |
| **H3 — Construction economy** | P07–P08 | Start from cargo and build the resource chain through Aurite. |
| **H4 — Complete gameplay MVP** | P09–P10 | Grow population, win, lose and restart through UI. |
| **H5 — Academic delivery** | P11 | Sound, completeness, Release validation and distributable package. |

**Status (1 Dec 2026):** H0–H4 complete (P01–P10, including P05B): the gameplay MVP can be won, lost and restarted through the UI. H5 (P11): the code, tests, audio, profiler and package rules are in place; the Windows Release play-through and the package test on another machine remain.

**Critical path:** navigation → reservations/task interruption → survival/services → construction → complete economy → population/outcomes.

Asset detailing, richer animation and advanced rendering must not delay H1–H4.

### E2. Automated checks worth implementing

Use a separate test executable with explicit failure reporting; do not rely only on `assert`, which may be disabled in Release. Implemented: `arkfall_tests` (CTest), 119 cases after P06, covering data loading, shipped data, transforms/timing, navigation, P03 movement, commands, camera, picking, UI input, building data, placement, reservations, production and transactions.

| Test group | Essential cases |
|---|---|
| Data loading | Valid files; missing file/key; duplicate IDs; unknown references/enums; invalid/non-finite numbers; unsupported schema; path traversal; wrong array lengths; invalid rotated footprint; scene blocker/grid mismatch; no partial startup after failure. |
| Scene/assets | `SceneParser` groups instances by asset; correct world transform/pivot; bad MTL/model diagnostics; repeated instance parity; no accidental load of unused assets; all selected models within renderer limits. |
| Navigation | Unreachable route, repeated searches, doorway-only crossing, occupancy revision, shortest route; cells turn inside only when their Corridor or Exit Door completes; the door crossing exists only after completion. |
| Movement/collision | Cell-center conversion round trip; continuous motion budget at multiple speeds/dt; no overshoot; no diagonal corner cut; no wall/closed portal crossing; newly blocked route replan/stuck recovery; actors may share cells; objects block only when flagged. |
| Reservations | Last-slot competition, release on need/death/job change, no overstaffing. |
| Transactions | No negative inventory, no partial recipes, capacity boundaries, cost paid once. |
| Needs | Threshold interruption, refill hysteresis, zero death, service failure during travel. |
| Utilities | Exact power boundary; zero generation; all-or-nothing brownout; water shortage/tie order/consumer priority; oxygen capacity 25/26; local mine oxygen isolation; snapshot stable throughout a tick. |
| State machine | Every allowed transition and rejected transition; simultaneous need thresholds; invalid service/building; role change; death during travel; no stale target/reservation; deterministic replay of same commands. |
| Construction | Mine without its deposit or on the wrong deposit, non-mine overlapping a deposit or spawn cell, rotated footprint and access cells (all four quarter turns), trapped access, airlock rotation, corridor not adjacent to the network, dome without an entrance on the network, exterior access cell on a corridor, corridor ring enclosing a deposit, corridor strip that is not 2 cells wide, corridor strip partly unaffordable, disconnected service, insufficient cost, interrupted Engineer, invalid ghost cancellation, atomic cost/occupancy. |
| Dome presence | Hidden flag and occupant list set on arrival at an entrance and cleared on leaving, death or role change; hidden colonists cannot be picked; occupants count as indoor for oxygen. |
| Economy scenarios | Exact JSON bootstrap order; live population 12→100; water/food/power demand at 100/200; multiple Storage capacity; Aurite throughput to 300; storage saturation recovery; deliberate unrecoverable shortage to defeat. |
| Arrivals/outcomes | One batch per action, final partial batch, no passenger replenishment, full spawn cells rollback, both victory orders, defeat precedence if last death and Beacon complete in one tick. |
| UI/input | UI consumes world click; left/right/Escape build behavior; R rotation; resize/high-DPI conversion; camera controls in/past placement mode; reason shown for each rejected command. |
| Reset/lifetime | No prior IDs, reservations, queued commands, accumulated time, child entities, GL cache double-free or stale popup references after repeated restarts. |

Keep the simulation callable without creating a window or loading GPU assets. This makes long economy runs and outcome tests practical.

### E3. Manual integration tests

1. **Bootstrap:** from the exact `scenario.json` inventory and spawn cells, construct the Exit Door, the first corridor cells, Storage, Solar Panel, Water Extractor and Oxygenator before suit reserves fail; repeat from a fresh run at least 20 deterministic seeds if any scenario randomness is added (MVP default is fixed/no randomness).
2. **Production:** staff both mines and all three processor types; verify each input/output.
3. **Survival:** deliberately remove each supply independently and observe interruption, attempted recovery and eventual death.
4. **Population:** reach 100 and then 200 living colonists while maintaining the required Oxygenators, food, water and power; report the actual number of each service building.
5. **Capacity:** accumulate 300 Aurite with the configured Storage count, full resource production and no resource deletion, negative stock or irreversible saturation.
6. **Controls:** build, rotate, drag a 2-cell corridor strip, select, cancel and zoom at window corners and after resize; select a hidden colonist from a dome's occupant list.
7. **Lifecycle:** win, restart, lose, restart, return to menu and close the window.
8. **Deployment:** launch from the packaged directory without developer paths.

T19 p. 14 additionally calls for a developer win, an external player win and a non-gamer surviving five minutes. Use those as delivery playtests.

### E4. Performance criteria

Proposed targets, to be measured on an identified reference machine:

- At least 30 FPS at the chosen presentation resolution with 100 colonists.
- Simulation tick p95 below 5 ms at 200 colonists.
- No route search every frame for every worker.
- No disk resource loading during ordinary production or movement.
- No steadily increasing entity/resource count over ten restarts.
- Record draw calls, triangles and CPU frame/tick times before introducing instancing.

The performance report must record CPU model/core count, RAM, GPU/driver, OS, build configuration, resolution, graphics settings, scene population, building count, route-search count and sample duration. Run at least 60 seconds after warm-up; report median and p95 for frame and simulation tick, plus worst tick. A target without this environment record is not a comparable acceptance result.

For frustum tests, reject **only `CLIP_OUTSIDE`**. Do not discard objects merely because they intersect the frustum boundary.

### E5. Academic delivery versus gameplay scope

T19 pp. 7–9 requires completeness beyond the internal MVP:

- Title/intro presentation.
- Initial menu and help/tutorial.
- Loading feedback.
- Clear objectives.
- Ending and restart/menu flow.

T19 pp. 8 and 17 also evaluates audio. Add basic feedback and ambience at H5, while keeping storms, logistics and other deferred mechanics outside the MVP.

The slides' historical runtime/deadline details should be checked against the actual course submission instructions before delivery; they were not verified as the current schedule.

### E6. Final completion checklist

- [ ] Clean Debug and Release builds succeed from the current source location.
- [ ] MVP-01: one roofless map, visible iron and copper.
- [ ] MVP-02: pan, orbit and zoom work after resize.
- [ ] MVP-03: correct world picking and popup selection.
- [ ] MVP-04: all 13 buildings and the corridors can be paid for, placed and completed.
- [ ] The base is built as domes joined by 2-cell corridors; colonists are visible in corridors, walk on the passage axis without cutting through walls or the door frame, are hidden inside domes and are listed in each dome's popup.
- [ ] MVP-05: autonomous navigation and nearest eligible job assignment work.
- [ ] MVP-06: all three roles can be assigned through UI.
- [ ] MVP-07: all three needs interrupt/refill at threshold and kill at zero.
- [ ] MVP-08: power, water and contextual oxygen govern operation.
- [ ] MVP-09: staffed powered mines deliver ore directly to Storage.
- [ ] MVP-10: Steel, Components and Aurite recipes work atomically.
- [ ] MVP-11: staffed powered watered Greenhouses supply vegetables.
- [ ] MVP-12: explicit Landing Pad activation adds one legal batch.
- [ ] MVP-13: Beacon costs 300 Aurite and both victory orders work.
- [ ] MVP-14: the final living colonist's death triggers defeat.
- [ ] MVP-15: build menu, resource bar, building popup and need bars work.
- [ ] Normal starting cargo reaches a sustainable colony without cheats.
- [ ] At least one full normal run reaches victory.
- [ ] A deliberate shortage run reaches defeat.
- [ ] Restart clears all run state while reusing shared resources.
- [ ] No trapped construction access or navigation through solid footprints.
- [ ] No item loss, negative inventory or duplicate arrival/payment transactions.
- [ ] 100/200-colonist performance checks meet the agreed reference targets.
- [ ] Selected assets, shader uniforms and licenses are valid in the package.
- [ ] All six JSON inputs validate; no gameplay type/value is duplicated as a C++ source of truth.
- [ ] `SceneParser` loads the authored static `scene.json`; `ScenarioLoader` creates the exact authored grid/start state.
- [ ] Every placed model has verified bounds, pivot, forward axis, scale, MTL path and grid/access mapping.
- [ ] The theory reuse table has been followed and adaptations/omissions recorded at the implementation steps.
- [ ] Title/help/loading, outcome/restart and basic audio delivery requirements pass.
- [ ] Release package runs outside the IDE and on another machine.

## F. Traceability and Pending Decisions

### F1. Requirement traceability

File names below refer to the proposed tree in C9.

| Requirement | Source | Steps | Files/systems | Acceptance evidence |
|---|---|---|---|---|
| MVP-01 | MVP p. 1 | P02, P03, P07 | Map, catalog, world | Roofless map with visible deposits. |
| MVP-02 | MVP p. 1; GDD p. 9 | P04 | Strategy camera, Game | Pan/orbit/zoom and resize test. |
| MVP-03 | MVP pp. 1–2 | P04, P05B, P10 | World picking, UI | Correct nearest selection; UI consumes clicks; dome occupants selectable from the popup. |
| MVP-04 | MVP p. 1 | P05B, P07 | Definitions, simulation, navigation, UI | All 13 buildings and corridors constructed legally. |
| MVP-05 | MVP p. 1 | P03, P05, P05B, P06, P07 | Navigation, scheduler, reservations | Reachable nearest job; no slot overflow. |
| MVP-06 | MVP p. 1 | P05, P10 | Commands, UI, simulation | Role change releases/reassigns task. |
| MVP-07 | MVP p. 1 | P06 | Needs, services, movement | Threshold interruption/refill/death tests. |
| MVP-08 | MVP p. 1; GDD pp. 3–7 | P06, P07 | Utilities, building status | Shortage behavior matches HUD. |
| MVP-09 | MVP p. 1 | P05, P08 | Mining, inventory | Staff/power/capacity-gated direct ore output. |
| MVP-10 | MVP p. 1; GDD pp. 3, 5–6 | P05, P08 | Recipes, inventory, jobs | Verified Steel/Components/Aurite chain. |
| MVP-11 | MVP p. 1; GDD p. 5 | P06 | Farming, inventory, needs | Staffed Greenhouse supplies consumed food. |
| MVP-12 | MVP p. 1 | P09 | Arrivals, UI, navigation | Correct single arrival batch. |
| MVP-13 | MVP p. 1; GDD p. 8 | P08, P09 | Beacon construction, outcome | 300 Aurite charged; both victory orders pass. |
| MVP-14 | MVP p. 1 | P06, P09 | Death, outcome | Final surface death triggers defeat. |
| MVP-15 | MVP p. 2 | P04, P10 | Colony UI | Required menus, bars and popups complete. |

### F2. Extension path to the full GDD

The proposed architecture accommodates the final design through specific additions:

| Deferred design | Existing boundary to extend |
|---|---|
| Rest/Happiness | Need records, interruption policy and new service tasks. |
| Health/Hospital/Medic | Separate Health state, Medic role and treatment reservations. |
| Planting slots | Per-Greenhouse crop records and panel controls. |
| Storms/day/night | Environment state modifies generation, decay and damage. |
| Batteries/water storage | Utility snapshot gains stored quantities and charge/discharge rules. |
| Wind Turbine/Radar | Building definitions plus environment interactions. |
| Repairs/cleaning | Engineer task types using the existing reservation mechanism. |
| Manual hauling | Replace direct deposit into global inventory with local bins and transport tasks. |
| Priorities | Extend candidate ranking before route-distance comparison. |
| Robot/Charge Pad | Separate robot record/controller with battery and exploration tasks. |
| Hidden/finite deposits | Discovery state and remaining-yield fields. |
| Roof fading / visible dome interiors | Replace the hidden-presence rule with walkable dome interiors (blocked machine cells plus walls between structures) and a separate roof render group; occupants are already tracked per dome. |
| Animated colonists | Replace rigid visual adapter with `Animator`-driven views. |
| Final rocket behavior | Arrival service changes batch size/timing/animation. |
| Final victory | Replace living-count predicate with Healthy-count predicate. |

This supports extension without claiming that later mechanics are already implemented or require no integration work.

### F3. Locked MVP defaults and verification gates

| Decision | MVP contract | Affected work |
|---|---|---|
| Storage capacity | 100 total integer item units per completed Storage; capacity is shared across all six stored item types. Blueprint/storage mesh provides no capacity until complete. | P05, P08, E2/E3 |
| Starting population/cargo | 12 surface colonists (4 Engineers, 6 Miners, 2 Farmers), needs 100, no buildings, 60 Steel, 20 Components, 20 Vegetables, passenger pool 188. These values live only in `scenario.json`. | P06–P09 |
| Arrivals | One explicit Landing Pad action spawns up to 10 passengers on the pad's free access cells; final partial batch allowed. Population cap is available exterior spawn cells and simulation stability, not an arbitrary hidden cap. | P09 |
| Power shortage | All-or-nothing consumer allocation for MVP; report deficit and stopped consumers. | P06, HUD |
| Water | Continuous flow, no reservoir/item; use allocation order and costs specified in C7. | P06, HUD |
| Base layout | Separate domes joined by 2-cell corridors with an open arched roof (27 Nov 2026). Inside cells come only from completed Corridors and Exit Door chambers. Module sizes and view rules are fixed in C5.2. Colonists at a dome entrance, crossing a dome or working at an exterior building are hidden and listed in its popup; completed domes are walkable rooms entered only through their entrances (P06). | P05B–P07 |
| Exit Door | 2×3 walkable airlock placed anywhere outside, 2 cells wide, two crossings, no socket. A completed, enabled door gives passage; power plus base oxygen coverage only enable the suit refill. | P05B, P06, P07 |
| Food and water points | Storage entrances (`eat`/`drink` services in `buildings.json`). | P06 |
| Building data | `buildings.json` with the 13 MVP definitions from P05 plus Corridor from P05B; never a C++ table. | P05–P08 |
| Grid | 64×64, 1 m cells, XZ world, 1 m cell centers; deposits and start cluster from C5 in `scenario.json`; no predefined base region. | P03, P05B, P07 |
| Building placement | Integer-cell rectangular footprints `[w, h]` and access offsets at 0° in `buildings.json`, rotated by the shared quarter-turn transform of C5; Corridor and Exit Door footprints are walkable, all others block; mines must contain their deposit; corridors must not enclose exterior targets; grid is collision authority. | P05, P05B, P07 |
| Content source | `assets.json`, `buildings.json`, `colonists.json`, `materials.json`, `scenario.json`, `scene.json` are authoritative (`scene.json` is generated from `scenario.json` by `tools/generate_arkfall_scene.py`); no duplicated C++ constants. | P02–P07 |
| Scene parser | Complete and use `src/game/scene_parser.*` for static `scene.json`; `ScenarioLoader` handles simulation/map state. | P02, P03 |
| Initial balance | C8 values are starting JSON values. Tune JSON only (not architecture) until bootstrap, 100-colonist, Aurite and defeat scenarios pass E3. | P05–P09 |
| Art/animation | Rigid supplied placeholders through H4; polish at H5. | P02, P11 |
| Academic completeness | Apply menu/help/loading/outcome/audio/package gate at H5, following current course submission instructions if supplied. | P10–P11 |

These are decisions, not open questions. Tests may justify changing numeric JSON values; such changes must update this table and preserve the contracts above.

**Open verification gaps (24 Nov 2026):** Debug builds, the headless tests and the P02/P03 scenes have been verified. Release builds, gameplay balance (E3) and the course submission requirements/date have not; the H2–H4 gates and P11 resolve them, and the submission requirements remain an external delivery check.

The first implementation gate is **one colonist reliably navigating through the Exit Door, reserving work, and interrupting it to survive**. No new phase may depend on undocumented default values: update the relevant JSON contract and acceptance scenario first.
