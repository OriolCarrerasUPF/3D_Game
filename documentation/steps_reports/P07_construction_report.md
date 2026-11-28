# P07 — Paid construction and the real starting scenario

**Goal (plan P07):** every building is placed by the player, paid once at placement, and built by an Engineer; mines need their deposit; corridors are dragged as 2-cell strips; nothing may enclose part of the outside; the game starts from the real 12-colonist cargo start.

## What was built

| Piece | Files | Notes |
|---|---|---|
| Build orders | `src/game/arkfall_types.h`, `src/game/colony_simulation.*` | New commands `PlaceBuilding` (type, origin, quarter turns) and `PlaceCorridorStrip` (drag start, cursor cell, lane side). Both validate, pay and create blueprints atomically; `CommandResult::buildings` lists the new IDs. |
| Validation | same | `validateConstruction` = P05B `validatePlacement` + **`enclosed`** + cost (`cannot_afford`). The preview and the command call the same function. `validatePlacement` takes the corridor cells planned earlier in the same strip. |
| `enclosed` (C5) | same | `enclosureProblem(closed, extra_targets)`: flood fill of the open outside cells; every target (free deposits, access cells of exterior buildings, the outer cells of every Exit Door, living colonists outside, the new building's own access cells) must stay in one region. A ring of corridors around a deposit or a colonist is refused with "… would be cut off". |
| Blueprints | same | `addBlueprint`: a dome or exterior blueprint blocks its footprint at once (a dome stays blocked until it completes); corridor and airlock blueprints stay walkable and outside. `completeBuilding` applies the P05B effects (inside cells, door, walkable dome room) and releases the builder. Initial scenario buildings are a blueprint completed at once (free). |
| Construction work | same | One construction slot per blueprint (`builders`, from `buildings.json`). Engineers find construction sites in the same nearest-job search as work (ties by building ID). Progress accumulates only while the Engineer is present at a construction cell and is kept when it leaves (need, role change, death). Blueprints need no power. A building completed in a tick works from the next one. |
| Construction cells | same | Walkable access cells outside the footprint; a dome blueprint uses only its inside entrance candidates when it has any. |
| Suit check (team decision) | same | An outdoor construction cell goes through `suitAllowsOutdoorJob`, skipped while the base has no oxygen coverage. Idle text "suit oxygen too low to build …". |
| Corridor drag | same, `src/game/game.*` | `corridorDragCells(start, cursor, side)`: axis locked to the larger drag direction, second lane on `side`, row by row from the start, at most 40 rows. `previewCorridorStrip` validates every cell (repeating until nothing changes, so a row's first lane can join through its second lane); invalid cells are skipped, the whole strip is refused if it cannot be paid. |
| Build UI | `src/game/colony_ui.*`, `colony_ui_render.cpp`, `game.*` | Build panel with **Base** (Exit Door, Corridor, 6 domes) and **Exterior** (6) tabs filled from `buildings.json`, cost in red when unaffordable. Click places, R rotates (corridors: R flips the second lane), press-drag-release lays a corridor, Esc/right-click cancels the drag. Status line shows the validation reason and the cost. Help line says blueprints cannot be cancelled or refunded. |
| Preview and blueprints | `src/game/colony_world.*` | Ghost: footprint or every strip cell coloured by validity, access cells, facing arrow, and for corridors the new arches and junction caps as outline ribs. Blueprints: translucent footprint plus a progress bar; the models appear when the building completes. Blueprint popup: builder status, progress bar and the no-refund note. |
| Visuals | `tools/blender/build_domes.py`, `tools/blender/arkfall_domes.blend`, `data/arkfall/models/dome_*.obj/.mtl`, `rock_crystals.*`, `assets.json`, `buildings.json`, `tools/generate_arkfall_scene.py`, `scene.json` | **Six Blender domes, all on a 4 × 4 footprint** (team decision after review): Storage, Oxygenator, Greenhouse and the Iron, Copper and Aurite Processors. Same script conventions, palette and dimensions as the airlock/corridor modules: round drum with dark skirt, orange band at 0.95–1.10 m and rail at 2.42 m, dome roof up to 3.97 m, and an airlock-profile vestibule with a closed 1.40 × 2.10 m door in the middle of each side, where a 2-cell corridor meets the dome. Each type has its own colour and equipment (crates and crane; oxygen tanks and fan; glass roof and planters; chimneys with ore hoppers, wire spools or conductor pylons and an Aurite crystal). Previews: [dome_renders/](dome_renders/). The copper deposit uses `rock_crystals.obj`. |
| Real start | `data/arkfall/scenario.json` | 12 colonists (4 Engineers, 6 Miners, 2 Farmers) on the landing cluster (16–19, 30–32), 60 Steel / 20 Components / 20 Vegetables, cargo 100, no buildings. |

## Development tools (added after P07)

Two toggles for testing, applied as commands like any player order and shown in the top bar while on ("DEV: free build (F1) needs full (F2)"):

- **F1 — infinite resources:** build orders are free and never refused for their cost; the inventory is not touched (production recipes still use real items).
- **F2 — needs always full:** every living colonist keeps Hunger, Thirst and Oxygen at 100, so no service ever becomes urgent. Turning it off lets the needs drain again from 100.

Both are off at start. Test: `dev tools: F1 makes building free, F2 keeps every need at 100` (134 cases pass).

## Domes: 4 × 4 Blender models (change after review)

- The first version used procedural shells written by a Python script (`tools/build_dome_shells.py`) with the old machine model on top. It was removed: the domes are now Blender models made by `tools/blender/build_domes.py` (run like `build_base_modules.py`, see its header), which also saves `arkfall_domes.blend` and the renders.
- **Every dome is 4 × 4** in `buildings.json`, with 8 entrance candidates, two in the middle of each side: `[-1,1] [-1,2] [4,1] [4,2] [1,-1] [2,-1] [1,4] [2,4]`. A 2-cell corridor that ends at the middle of a side therefore opens straight into the dome's vestibule.
- Consequences: two domes on the same side of a corridor need one free column between them (each one's side candidates must stay free); `access_blocked` (a dome opening into another dome) can no longer happen, because such a placement always covers a candidate of the other dome first (`blocks_access`). The dev scenarios (`production`, `base_layout`, `dome_chain`, `survival`) and the tests were laid out again for 4 × 4 domes. The per-type `dome_*` tints were removed from `materials.json` (the colours are in the models).

## Exterior buildings: 4 × 4 Blender models, Landing Pad 6 × 6, Haven Beacon 10 × 10 (change after review)

- `tools/blender/build_exterior.py` (run like `build_domes.py`, see its header) builds the six exterior buildings with the same palette and parts as the domes and the base modules: foundation slab with hazard border, hull panels with dark skirt, orange band at 0.95–1.10 m, trim rails, green status lights. It saves `tools/blender/arkfall_exterior.blend`, the models `data/arkfall/models/exterior_*.obj/.mtl` and the previews in [exterior_renders/](exterior_renders/).
  - **Iron Mine:** drill derrick over a collar, conveyor to an ore hopper, control cabin.
  - **Copper Mine:** open cutting pit with copper crystals, gantry with a cutter wheel, ore cart on rails.
  - **Water Extractor:** water tank with ladder, ice drill and pump, melter with radiator fins, console on its access side (-X).
  - **Solar Panel:** one large panel (3.1 × 3.3 m) tilted 25° on three posts with struts, cable tray, inverter and sensor mast on its access side (-X).
  - **Landing Pad:** chamfered deck with hazard edge, landing target, edge lights and lamp posts, fuel connector.
  - **Haven Beacon (10 × 10, the goal of the game):** octagonal main station with airlock wings to doors in the middle of the -X and +X sides, a 14 m lattice mast with a service ring and the Aurite beacon on top (16.7 m), two large dishes and two Aurite power banks in the corners, lamp posts.
- `buildings.json`: Iron Mine, Copper Mine, Water Extractor and Solar Panel have a **4 × 4** footprint, the Landing Pad **6 × 6**, the Haven Beacon **10 × 10**. `BuildingCatalog::max_footprint_size` goes from 8 to 10.
  - Access cells: the mines have the 8 middle-of-side cells, like the domes. Water Extractor and Solar Panel have `[-1,1] [-1,2]`. Haven Beacon has the two middle cells of its -X and +X sides, `[-1,4] [-1,5] [10,4] [10,5]`. The Landing Pad has its 24 edge cells.
- `assets.json`: the `building_*` assets point to the new models at scale 1. The picking bounds are the footprint and the model height; the loader requires them to match the OBJ exactly.
- The old models (`iron_mine_rig`, `structure_detailed`, `water_extractor`, `solar_panel`, `satelliteDish_large`) were deleted later (see "Unused models removed").
- Tests updated: miner start cell next to the 4 × 4 mine, 16 footprint cells, new positions for the `on_network` and `ok` solar panel checks. New test `shipped data: exterior buildings are 4 x 4 Blender models, the Landing Pad 6 x 6, the Haven Beacon 10 x 10`; the beacon footprint check and the second beacon of the dev-tools test (now at (40,52)) were updated. **136/136 pass.**
- Checked in the game with a temporary scenario holding all six.
- **Deposit rocks under mines:** `ColonyWorld::syncDepositRocks` hides the deposit rock (a static scene instance of an asset `*_deposit`) once a **completed** mine covers its deposit. Its instance is collapsed to zero scale. While the mine is a blueprint the rock stays visible, and it comes back on restart. Checked on screen.

## Resource deposits: 4 × 4 rocks with an information popup (change after review)

- **4 × 4 deposits.** A deposit covers 4 × 4 cells from its anchor cell (`DepositDefinition::deposit_size`, `cells()`, `contains()`); all sixteen block navigation.
  - The scenario loader, the scene check and `generate_arkfall_scene.py` use those cells. The rock is centred on them.
  - A mine must cover the **whole** deposit, otherwise it is refused with `needs_deposit` ("must cover the whole 4 x 4 deposit"). Mines are 4 × 4 too, so a mine sits exactly on its deposit: Iron Mine at (8,12), Copper Mine at (55,12) on the shipped map.
  - Any other building touching a deposit cell gets `deposit_in_the_way`.
  - Test stops and mine origins that fell on the new cells were moved: (5,1) in the small test scenarios, (12,12) in `dev/p03_navigation.json`, mines at the deposit anchors in the tests.
- **New rocks (Blender).** `build_exterior.py` also exports `deposit_iron` and `deposit_copper`, saved with the exterior buildings. Preview: [exterior_renders/deposits.png](exterior_renders/deposits.png).
  - Both are laid out on a 2 × 2 plan and scaled ×2 across and ×1.6 up to fill 4 × 4 (about 1.6 m and 2 m high).
  - Both stand on a dark regolith patch with low-poly boulders.
  - **Iron:** iron ore chunks and rust veins.
  - **Copper:** copper and malachite crystals.
  - The `resource` / `resource_copper` tints are white now (the colours are in the models). `rock_crystals.obj` was removed; `rock.obj` was deleted later (see "Unused models removed").
- **Information popup.** A click on a deposit selects it like a building (`ColonyUI::selectDeposit`, `ColonyWorld::pickDeposit`), with a 4 × 4 selection outline. A deposit under a completed mine is not pickable; its mine is clicked instead.
  - The popup shows: name, cells, the ore it gives, and that it never runs out.
  - Then its state: *free* (with the mine to build, its size and tab), *mine under construction* (with progress), or *mined by* (Miners at work and the mine status).
  - Last, the mining rate and the building that uses the ore. These come from `buildings.json`.
  - `ColonySimulation::mineOnDeposit`, `depositLabel`, `depositOre` feed it.
- Tests: `construction: deposits cover 4 x 4 cells and a mine must cover all of them`, `ui: a resource deposit opens the popup and is selected alone`. **138/138 pass.** Checked on screen: both rocks, their outline and their popups on the shipped start.

## Colonists: Blender space suits, one per role (change after review)

- `tools/blender/build_colonists.py` (run like the other Blender scripts, see its header) builds the colonists in the game's style. It saves `tools/blender/arkfall_colonists.blend` and the previews in [colonist_renders/](colonist_renders/).
  - The suit: hull-white panels, dark joints and boots, the orange band across the chest at the height of the base modules' band, a big helmet with a dark visor and antenna light, a life-support pack with two oxygen tanks in the Oxygenator colour, and a status light.
  - Each role has its colour on the shoulders, the helmet crest and the pack lid, which reads well from the top-down camera, plus its own gear:
    - **Engineer:** orange; tool belt with a wrench.
    - **Miner:** yellow; helmet lamp and a rock drill.
    - **Farmer:** green; satchel with a sprout and a seed canister.
- **Same dimensions as before:** 1.80 m tall, 1.096 m wide, 0.75 m deep, the size of the old Kenney `astronautA` at ×2.269.
- Data:
  - `assets.json`: `astronaut` is the generic suit (`colonist.obj`); `astronaut_engineer`, `astronaut_miner` and `astronaut_farmer` are new.
  - `colonists.json`: each role uses its own asset.
  - The `crew_*` tints are white, because the colours are in the models.
  - The Blender scripts (`build_base_modules.py`, `build_domes.py`, `build_exterior.py`) now place the new `colonist.obj` (scale 1) in their previews for scale. `astronautA.obj` was deleted.
- New test `shipped data: every role has its own Blender colonist with the old dimensions`. **139/139 pass.** Checked on screen: the 12 colonists of the start, roles readable by colour.

## Unused models removed (cleanup after review)

Every model no asset used any more was deleted from `data/arkfall/models/` (`.obj` and `.mtl`), with its `assets.json` entry:

- **Old colonist:** `astronautA` (asset `astronaut` now points to `colonist.obj`).
- **Old buildings and rocks:** `barrels_rail`, `greenhouse_dome`, `machine_generatorLarge`, `machine_wirelessCable`, `machine_barrelLarge`, `gate_complex`, `iron_mine_rig`, `structure_detailed`, `water_extractor`, `solar_panel`, `satelliteDish_large`, `rock`. Their seven `building_*` asset entries for the old 2 × 2 machines and the old Exit Door were removed.
- **Old base:** `gate_simple` (`exit_gate`), `machine_barrel` (`oxygen_machine`), `platform_large` (`interior_floor`), `barrels` (`storage_barrels`), `corridor_wall` (`base_boundary`). Only a shipped-data test still names them, to check that the scene does not use them.

What remains: the Blender models (airlock, corridor pieces, domes, exterior buildings, deposits, colonists) and Kenney's `terrain.obj` for the ground tiles. `assets.json` has 24 entries, all in use. 139/139 tests pass, and the game loads with the shipped scenario and with `dev/survival.json`.

## Rules decided in this step

- **Corridors never reserve their neighbour cells** (the old rule only freed them after completion). A dome can stand next to a planned corridor; a corridor blueprint is built from any free neighbour, and its popup says when none is left.
- **The `enclosed` check only applies to player orders**, not to the buildings of a scenario file.
- **A strip skips invalid cells**: what is placed is exactly the green cells of the preview; the order is refused only if no cell is valid or the strip cannot be paid in full.
- **Corridor direction with R** (changed after playtest): R switches the strip between horizontal (along X, lanes one above the other) and vertical (along Z, lanes left and right); the drag is projected on that axis. Shift+R flips the side of the second lane.
- **The construction suit check** follows the cell (inside cells never need it), and is skipped without base oxygen coverage, so a brownout cannot deadlock the bootstrap.
- Note: the start inventory (100 items) fills the 100-unit cargo hold until the first payment or the first Storage.

## Acceptance

**Automated:** `arkfall_tests` has **133 cases, all passing** (134 with the dev tools test) (Windows, Debug); `generate_arkfall_scene.py --check` passes. New `tests/construction_tests.cpp` (11 cases): drag cells (axis lock, lane side, order); payment, blocked footprint, no double placement, unaffordable Haven Beacon refused with nothing changed, colonist in the way; one Engineer builds while present and the Solar Panel generates from the next tick; progress kept when the builder changes role, zones and the door appear only on completion; mines need a free deposit of their type; corridor strips need the network (a planned Exit Door counts), are paid in full or refused, and a dome may use a planned corridor as entrance; a strip beside a corridor keeps both lanes; enclosure of a deposit, of a colonist and of a new access cell; suit check refused with base oxygen and skipped without; a dome built from its inside candidate, blocked as a blueprint and a walkable room once complete; **bootstrap acceptance**: from the shipped start, Solar Panel, Water Extractor, Exit Door, 20 corridor cells, Oxygenator, Storage, Iron Mine and Iron Processor are paid from cargo (55 Steel, 7 Components), all complete within 10 minutes, Steel is produced again and all 12 colonists are alive after 17 more minutes. `shipped_data_tests` checks the 4/6/2 cast at full needs on unique cells, the copper model and a dome shell of the right size on every dome.

**Manual:** the game starts with the shipped scenario (12 colonists) and with `dev/survival.json`. Checked on screen: dome shells and markers, the build panel with tabs and costs, the red/green validation line, a corridor drag (11 cells placed and paid, then built cell by cell by the Engineer). Not checked by hand yet: a full bootstrap played with the mouse, the arch/junction preview ribs, and the blueprint popup.

## Left for later steps

- **P08:** copper and Aurite chain, extra Storages, enable/disable control.
- Passengers (`arkPassengers`) are P09; the shipped-data test only checks the cast and the cargo.
- No demolition or blueprint cancel in the MVP (said in the UI).
