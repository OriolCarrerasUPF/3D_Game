# P08 — Copper, Aurite and storage progression

**Goal (plan P08):** the whole resource chain up to Aurite works with normal mining and processing, several Storages add up their capacity, the building popup says why production is blocked and how full the storage is, and the player can switch off any building with an operating cost to recover from storage saturation or a brownout.

## What was built

| Piece | Files | Notes |
|---|---|---|
| Copper chain and Aurite | `data/arkfall/buildings.json` (unchanged), `src/game/colony_simulation.*` | Already data-driven since P05: Copper Mine → Copper ore → Copper Processor → Components, and the Aurite Processor's two-input recipe (1 Steel + 1 Components → 1 Aurite). P08 checks it with tests. Job eligibility and every cycle use `Inventory::check(inputs, outputs)`, i.e. the inventory **after the whole transaction**: net-zero recipes run at full capacity, Aurite (net −1) always fits, mines stop when full. |
| On/Off switch | `src/game/arkfall_types.h`, `building_catalog.h`, `colony_simulation.*` | New command `SetBuildingEnabled(building, flag)`. Results: `ok`, `unknown_building`, `not_complete` (blueprint), `not_toggleable`, `same_state`. Switchable = `BuildingDefinition::canBeDisabled()`: a footprint building with workers, power demand or water demand (mines, processors, Greenhouse, Oxygenator, Water Extractor, Landing Pad). Off: its workers are released **at once** ("Iron Mine #59 was switched off"), it leaves the next utility snapshot (no power, no water), it produces nothing and its cycle progress is kept for when it is switched on again. |
| Blocked reasons | `colony_simulation.*` (`explainBlocker`, `powerShortage`) | The building popup gives the reason and the fix: `Storage full, 400/400 items (build a Storage or switch a producer off)`, `no power (demand 24 > generation 20; switch a consumer off or build a Solar Panel)`, `missing Components`, `switched off`. Colonists' idle reasons keep the short form. |
| Storage occupancy | `colony_simulation.*` (`countStorages`), `colony_ui_render.cpp` | Storage popup: `Colony storage: 186/400 items in 4 Storages`, a fill bar and the list of what is stored. The resource bar adds `FULL` when the capacity is reached. |
| UI | `src/game/colony_ui.*`, `colony_ui_render.cpp`, `game.cpp` | New `UiButton::ToggleBuilding` in the title row of the building popup, left of the close button. Shown only when Game says the selected building is switchable (`setBuildingToggleAvailable`, refreshed every frame). Label "Switch off", or "Switch on" (highlighted) while off. The click queues `GameCommand::setBuildingEnabled`. |
| Dev scenario | `data/arkfall/dev/economy.json` | The whole chain built: Exit Door, a 24-cell corridor, 4 Storages (400), Oxygenator, Greenhouse, the three processors, both mines, Water Extractor, 2 Solar Panels (40 power for 24 demand). 13 Miners, 2 Engineers, 1 Farmer. Start with `--scenario data/arkfall/dev/economy.json`. |

## Rules decided in this step

- **The Exit Door cannot be switched off.** A disabled door would close the only way in or out (C5), and its power only feeds the suit refill. Storage and Solar Panel have no operating cost, so they cannot be switched off either (a Storage could otherwise delete capacity while full).
- **Switching off releases workers in the same command**, not on the next tick, so the slots and hidden occupants are freed at once and the next snapshot already has the lower demand.
- **Progress is kept** while a building is off, like construction progress.
- **Storage saturation is the player's job.** Without anyone using the switch, `dev/economy.json` deadlocks at 255 Aurite: the 400 units are filled with Aurite, Steel and vegetables, no ore fits, and the Aurite Processor has no Components. The way out is the one the plan describes: switch producers off before it happens, or build another Storage (paid in Steel, which also frees 5 units). The acceptance test plays like this.

## Acceptance

**Automated:** `arkfall_tests` had **153 cases, all passing** before the two-cell door change (155 after it) (Windows, Debug). New `tests/economy_tests.cpp` (13 cases) and one UI case:

- dev scenario: the whole chain, 4 Storages = 400 capacity, powered and covered;
- copper ore becomes Components, and every Component and copper ore is accounted for by completed cycles;
- Aurite needs both inputs: with only Steel or only Components nobody takes the job and nothing is consumed, the reason names the missing item; 4 Steel + 6 Components give exactly 4 Aurite;
- **two Aurite Processors competing** for 7 + 7 inputs: both work, never a negative amount, exactly 7 Aurite in total, then both report the missing input and their workers leave;
- **capacity boundary**: at 398/400 the mines make exactly 2 ore and stop with "Storage full, 400/400", their workers leave, the processors convert at full capacity; a net-negative Aurite recipe runs while full and the total never exceeds the capacity;
- a Storage blueprint adds nothing, the completed fifth Storage brings 500;
- **no raw ore pays a cost**: with 200 ore and nothing else, a Storage and a corridor are refused with nothing taken;
- command results of the switch, and which buildings are switchable;
- **switching a mine off** frees its five workers at once, removes its 4 power from the next snapshot, keeps its progress (no cycle while off); switched on again, Miners return and finish the cycle (**interrupted workers**);
- **brownout recovery**: with one Solar Panel the demand is 24 for 20 generation ("demand 24 > generation 20" in the Oxygenator popup); switching the Copper Mine off powers everything again;
- **saturation recovery**: from a store full of Steel and vegetables (copper chain stuck, no Aurite), switching the Greenhouse and Iron Mine off and building a fifth Storage restarts the copper chain and Aurite;
- **acceptance: 300 Aurite** in `dev/economy.json` with a simple player who keeps the iron and copper chains balanced and the vegetables under 40 with the switch: reached at **1545 s (about 26 min)**, never over capacity, all 16 colonists alive, and the Haven Beacon can then be paid;
- **long deterministic runs**: two 600 s runs with the same player give the same inventory, colonist cells and states, and cycles;
- UI: the On/Off button shows only for a switchable building, sits inside the popup left of the close button, fires `ToggleBuilding` and keeps the selection.

A deliberate mutation (not releasing the workers when switching off) fails the switch test.

**Manual:** the game starts with `dev/economy.json` (16 colonists, 63 buildings, 50/400 items) and loads all models. Not checked by hand yet: the On/Off button and the storage lines in the popup on screen.

## Two-cell doors (change after review)

Team decision (29 Nov 2026): a corridor used to join a dome as soon as **one** of its cells was on an entrance candidate, so a 2-cell strip could meet a door with one lane and leave the other lane against the wall. Now every dome door is 2 cells wide, like the corridors, and must be met by both corridor cells.

- **Doors:** two neighbouring entrance candidates of a dome form one door (the two middle cells of each side of a 4 × 4 dome).
- **Corridors** (`validatePlacement`, new `order_cells` argument): a corridor cell on a door is valid only if the other door cell is already a corridor (complete or planned) or part of the same order. In a dragged strip (`previewCorridorStrip`) a door cell whose partner cannot be built is refused with `half_door` ("a corridor must cover both cells of the door of …") and the strip is checked again without it; the other cells are still placed. Scenario corridor strips (`initialBuildings`) use the same rule.
- **Domes:** a dome is refused with `half_door` if one of its doors would touch the network with only one cell; it needs at least one whole door on a corridor or an Exit Door chamber ("needs a door (both cells) …").
- All dev scenarios and the shipped bootstrap test already used whole doors and still load.
- Tests: `construction: two-cell doors - a corridor covers both door cells or neither` (the screenshot case: a strip stopping one row short loses its door cell, one row longer is fully valid) and `construction: two-cell doors - a dome needs a whole door on the corridor`; three older checks that joined with one cell now expect `half_door`. **155/155 pass.**

## Corridors always 2 cells wide (change after review)

Team decision (29 Nov 2026), same idea as the doors: corridors could be joined staggered, one strip touching another with a single cell. Now they join with their whole width.

- **Rule** (`ColonySimulation::narrowJoint`): wherever a new corridor cell touches an existing passage cell (corridor or Exit Door chamber, complete or planned), the two cells beside them on one side must be passage cells too, so the contact is a 2 × 2 square. Straight continuations, T junctions, crosses and L corners that meet with both lanes pass; a strip shifted by one cell, or a corner overlapping the end by one cell, is refused with `narrow_joint` ("corridors are 2 cells wide and must join with their whole width …"). A new Exit Door whose chamber touches the network checks the same rule.
- **In a dragged strip** only contacts with existing or already accepted cells count; the rest of the strip may complete a square. After the passes, the accepted cells are checked again one at a time from the far end of the drag (a refused cell no longer takes its neighbours with it), so what is placed never has a staggered joint or a half door. A cell left alone after its row partner is refused (e.g. next to a half door) is refused too.
- Tests: `construction: corridors join with their whole 2-cell width, never staggered` (shifted strip refused, aligned strip and T branch valid, staggered corner refused, single cell valid only with its row partner); the vertical strip test now starts on the chamber's full end (12 cells) and checks that one row lower is refused; the door test also expects the lone cell next to the half door to be refused. Dev scenarios, `scene.json` check and the bootstrap test are unchanged. **155/155 pass.**

## The airlock joins the base only at its far end (change after review)

Team decision (29 Nov 2026): corridors could be built along the sides of an Exit Door chamber. Now the chamber (the two rows behind the outer apron) joins the network only through the cells just beyond its far end, the row opposite the apron.

- `airlockEndCells` (from the chamber cells and the inward direction of the crossings) and `ColonySimulation::airlockSideProblem`; refusal code `airlock_side` ("the chamber of Exit Door #1 only joins the base at its far end, not on its sides").
- Applies to: a corridor cell next to a chamber side; a dome whose door would open on a chamber side; a new Exit Door whose chamber side would touch a corridor or another chamber. Corridors and domes beyond the far end are unchanged.
- In a dragged strip, a cell refused for a reason the rest of the strip cannot change (occupied, `airlock_side`, ...) leaves the strip at once, so it never completes a square or a door for a neighbour.
- Test: `construction: an Exit Door chamber joins the base only at its far end` (side strip refused, strip from the far end placed, side strip next to it keeps only the cells away from the chamber, dome on the side refused and beyond the end accepted, second airlock touching the corridor with its side refused). Every existing scenario already used the far end. **156/156 pass.**

## Five-slot processors and Engineers on Aurite (data change, 29 Nov 2026)

The team changed `buildings.json`: the Greenhouse and the three processors have **5 operating slots** (was 1), and the **Aurite Processor is run by Engineers** (was Miners). The simulation reads roles and slots from the data, so no C++ named them; what changed:

- **Construction first** (`ColonySimulation::findJob`, `selectJob`, `updateWorker` step 1b). Engineers both build and process Aurite, and with 5 slots they could all sit at the processor while blueprints wait forever (checked: without this rule a new Storage blueprint is never built). Now `selectJob` looks for a reachable blueprint of the colonist's role first (same nearest-target search and suit check as before) and only then for an operating job. A worker at an operating job checks for such a blueprint when the work revision changes or every 2 s (never every tick) and, if it can reach one, leaves with "called away to build …"; the processor keeps its cycle progress. Only as many leave as there are free builder slots, and a blueprint nobody can reach (door closed) calls nobody away.
- **Every worker counts:** processors and the Greenhouse now have `perPresentWorker: true` (team decision), so each present worker adds a cycle, like the mines: a processor with 5 workers makes 1 per second, a Greenhouse with 5 Farmers 0.5 vegetables per second. Recipes stay atomic per cycle (inputs and outputs together).
- **With 5 processor slots** the spare Miners all go to the nearest processor; the copper test switches the iron chain off to isolate the copper chain.
- Tests updated: shipped values (5 slots, Aurite role Engineer); the full-Storage test accepts Miners moving to the processor; the two-Aurite-Processors test turns six Miners into Engineers. New: `Engineers run the Aurite Processor, Miners never do`, `construction first - an Engineer leaves the Aurite Processor for a blueprint and comes back`, `an Engineer that cannot reach a blueprint keeps processing`. The acceptance run reaches 300 Aurite at **901 s** (was 1577 s, all 16 alive); a new check confirms two present Engineers make two Aurite every 5 s and the shipped bootstrap test passes. **159/159 pass.**

## Demand-based work planning (change after review)

Team decision (29 Nov 2026): colonists no longer take simply the nearest free job, which sent every Miner to the same building while others stayed empty.

- **Data** (`colonists.json` `work`, optional; `WorkRules` in `colonist_catalog.*`): `planSeconds` 10, `horizonSeconds` 30, `stockTargets` (iron and copper ore 20, Steel 40, Components 40, Aurite 0 = no limit) and `vegetablesPerColonist` 2. A fixed vegetable target is refused. Without the section the P05 nearest-job rule applies (the P05 mechanics tests run that way).
- **Plan** (`ColonySimulation::planWork`, every 10 s in `tick`, at once after a building completes or is switched, a role change, a death or a power/water change): per role, each workplace gets a need (0..1, the most needed of its outputs: (target − stock) ÷ target) and a useful worker count (slots; with inputs, the workers its stock can feed for 30 s; 0 if blocked or without an entrance). The role's workers (Engineers holding a blueprint excluded) are handed out one by one to the highest need ÷ (assigned + 1) (D'Hondt), ties by building ID. Result: `BuildingRecord::work_target`, `work_need`, `work_note` ("Steel 10/40"). A higher target applies at once, a lower one when two plans agree (`work_pending`), so workers do not walk back and forth.
- **Choice** (`findJob`): an operating job is eligible only while its building is below its target; the buildings missing the most workers are searched first, the nearest among them (suit check and construction first unchanged).
- **Rebalancing** (`updateWorker` step 1b): a building above its target lets its highest-ID worker go ("not needed at Iron Processor #56 (target 0: Steel 53/40)"), one at a time; it then takes the job that lacks workers or waits. Idle reason: "not needed now: … has its N worker(s) (…)". The building popup shows "Target: N workers (Steel 10/40)".
- **Effect:** the stock targets stop mines before the Storage fills. `dev/economy.json` **without any player action** now reaches 300 Aurite at 820 s with the Storage full for only 8 s (it jammed at 255 before); with the player of the acceptance test, 825 s. In that run 16 colonists changed workplace 173 times in 820 s (about once every 76 s each).
- **Tests:** new `tests/work_planning_tests.cpp` (8 cases): shipped values; optional and strict section; equal needs split 6 Miners 3/3 instead of 5/1; the bottleneck (no iron ore: iron processor 0, copper processor 3 = what 15 ore feeds, iron mine 5); a mine stops near its target and the Storage stays far from full; nobody stays above a target over 600 s; 300 Aurite without a player; deterministic plan. Existing mechanics tests (`production_tests`, the Greenhouse survival case, the switch test) run without the plan. **167/167 pass.**

**Fix (29 Nov 2026, found in play):** a single 2-cell row in front of a dome door was refused, because the contact between its two cells had no 2 × 2 square; its second cell failed with `narrow_joint` and the first then reported a half door. The two lanes of a row that is exactly 2 cells wide (no passage cell beyond either lane in that direction) now count as the corridor's own width. Staggered strips still fail on their other contact. Test: `construction: a single 2-cell row is a valid corridor, but never staggered`. **171/171 pass.**

## Event plans and the start rule (change after review)

Team decision (29 Nov 2026): with periodic plans only, the first ore could wait up to 10 s before anyone was sent to the processor, and up to 20 s more when every Miner was busy (a lower target needs two plans).

- **Event trigger** (`ColonySimulation::runnableSignature`, `tick` step 1b): each tick a hash of which workplaces can run and how many workers each can use (`usefulWorkers`, with the start threshold). Stock levels alone do not change it. When it changes, `planWork(PlanMode::Event)` runs at once.
- **Start threshold** (`colonists.json` `work.startSeconds` = 15, required in the section): for an event, a processor counts as able to run only when its input feeds one worker for 15 s (3 ore for a 5 s recipe), so one or two ore move nobody; the periodic plan works as before.
- **Three plan modes** (`PlanMode`): *Periodic* (every 10 s: raise at once, lower when two plans agree), *Structural* (building completed or switched, role change, death, power/water: everything at once), *Event* (only raises targets; the two-plan rule for lowering is untouched).
- **Start rule:** in an event plan, a building going from target 0 to more, when nobody of its role is idle, takes one worker from the building with the most workers above what that plan computed for it (ties: lowest ID); its target is lowered by one at once and the usual rebalancing releases its highest-ID worker, who takes the job that lacks the most workers. It is the only immediate lowering.
- **Effect:** with all ten Miners in the mines, the third iron ore puts a Miner on its way to the processor in the next tick (33 ms) instead of up to 20 s. Without a player the dev economy reaches 300 Aurite at 825 s; workplace changes in 820 s: 168 (173 with periodic plans only).
- **Tests** (`work_planning_tests.cpp`, 3 new): the third ore moves a Miner from the mine to the processor in the next tick while one or two ore move nobody; over 300 s an event never lowers a target except one worker per building started from 0; workplace changes do not increase. **170/170 pass.**

## Left for later steps

- **P09:** Landing Pad calls (`arkPassengers`), victory with the completed Haven Beacon and 100 colonists, defeat.
- No priorities and no way to throw items away (deferred, as the plan says): saturation is solved with the switch and more Storages.
