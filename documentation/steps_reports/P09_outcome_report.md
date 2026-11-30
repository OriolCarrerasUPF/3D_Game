# P09 — Arrivals and definitive outcomes

**Goal (plan P09):** a completed, powered Landing Pad brings one batch of Ark passengers per call; arrivals land around the pad and join the colony; the game ends in **victory** (a completed Haven Beacon and 100 living colonists, in either order) or **defeat** (nobody alive), and the simulation stops while the UI keeps working (MVP-12, MVP-13, MVP-14).

## What was built

| Piece | Files | Notes |
|---|---|---|
| Ark data | `src/game/scenario_loader.*`, `data/arkfall/scenario.json`, every `data/arkfall/dev/*.json` | Four new **required** keys: `arkPassengers` (0..100000), `arrivalDefaultJob` (`engineer` / `miner` / `farmer`), `rocketBatchSize` (≥ 1) and `victoryPopulation` (≥ 1). Shipped start: **188** passengers, Engineers, batches of **10**, **100** to win (plan C8: 12 + 188 = 200). The dev scenarios have 0 passengers, except the new `dev/arrivals.json`. |
| Name pool | `src/game/colony_simulation.cpp` (`initialize`) | The pool must cover the initial colonists **plus every passenger** (plan C9.1): with 189 passengers the shipped start is refused ("the name pool has 200 names but the scenario needs 201 ..."). Arrivals take the next names in ID order, so names are never duplicated. |
| Rocket call | `src/game/arkfall_types.h`, `src/game/colony_simulation.*` | New command `CallRocket(building)`. `rocketCallProblem(pad)` gives the reason a pad cannot be called. Result codes: `ok`, `unknown_building`, `not_landing_pad`, `not_complete`, `switched_off`, `no_power`, `no_passengers`, `no_exit_door`, `no_room`, `game_over`. `CommandResult::colonists` lists the arrivals. |
| Landing cells | `ColonySimulation::arrivalCells` | Free outside cells around the pad. "Free" means: outside zone, no dome room, walkable, not on any footprint (blueprints included) or door, and no living colonist there. **Access cells first** (the 24 cells around the 6 × 6 pad, in `buildings.json` order), then the nearest cells by BFS from them. A second BFS from the outer cells of every completed Exit Door keeps only cells that **can walk into the base** (plan P09 item 2). Neighbour order +X, −X, +Z, −Z keeps it deterministic. |
| Atomic batch | `ColonySimulation::callRocket` | All landing cells are chosen first. Only then are the passengers decremented and the whole batch spawned (plan P09 item 3); a refusal changes nothing. Batch = `min(rocketBatchSize, passengers)`, so the last call may bring fewer. Arrivals get the next IDs, full needs, `arrivalDefaultJob`, the role's speed and the status "arrived by rocket at Landing Pad #N". The work plan runs again at once (`plan_dirty`). |
| Outcome | `src/game/arkfall_types.h` (`Outcome`), `ColonySimulation::evaluateOutcome` | Evaluated at the end of every tick (step 5) and right after every accepted call. **Defeat:** `countLiving() == 0`. **Victory:** any Haven Beacon complete **and** living ≥ `victoryPopulation`. Both conditions are checked every time, so Beacon-first and population-first both win; nobody is consumed. The outcome, its simulation time and a sentence are kept. |
| Frozen colony | `ColonySimulation::tick`, `apply` | After an outcome `tick()` returns at once (time, needs, production and the Ark stop), and `apply()` refuses every command with `game_over`. Camera, selection and popups keep working (plan P09 item 8). |
| Building status | `ColonySimulation::updateProduction` | Landing Pad: "rocket ready: the next call brings 10 colonists (184 aboard the Ark)", or the reason it cannot be called. Haven Beacon: "guiding the Meridian: 16/100 living colonists needed to land it". |
| UI | `src/game/colony_ui.*`, `src/game/colony_ui_render.cpp`, `src/game/game.*` | **Call rocket button** (`UiButton::CallRocket`, `UiAction::CallRocket`) along the bottom of the popup, shown only for a **completed** Landing Pad. Its label shows the batch before activation: "Call rocket (L): 10 colonists", or "No passengers left". **L key** (GDD shortcut) with the pad selected; key repeats are ignored. Selecting the pad never calls it. The pad popup lists the passengers aboard, what the next rocket brings and, in red, why it cannot be called now. Top bar: "Colonists N  Ark N". Help line: "L call rocket (Landing Pad)". **Outcome panel** in the middle of the screen: VICTORY / DEFEAT, the reason, time, living colonists, Ark and Beacon state, and "Close the window to quit (Restart and Menu arrive in P10)". On the outcome Game prints one console line, shows a message and closes build mode. |
| Dev scenario | `data/arkfall/dev/arrivals.json` (new) | `dev/economy.json` plus a powered Landing Pad at (14, 34), 84 passengers aboard: 16 + 84 = 100, exactly the victory population. Start with `--scenario data/arkfall/dev/arrivals.json`; press F1 to build the Haven Beacon for free and try a victory. |
| Docs | `TJE_Framework/README.md`, `documentation/ARKFALL_MVP_Implementation_Plan.md` | Controls, dev scenarios and scenario keys; P09 marked done. |

`colony_world.*` (named in the plan's file list) needed **no change**: `syncColonists` already creates a view for every new colonist record, so arrivals appear on the next frame with their role model.

## How it fits the free-placement base

Since P05B the player builds the base anywhere (Exit Doors, corridors and domes); there is no fixed base rectangle. P09 therefore never assumes where the base is:

- the Landing Pad is an ordinary exterior building placed anywhere through the P07 build orders;
- a call needs **a completed Exit Door somewhere**, and each landing cell must have a walking route to the outer cell of **any** completed Exit Door;
- arrivals are ordinary colonists, so the existing rules (idle rule, suit check, demand-based work plan, services) take them into whatever base exists. In `dev/arrivals.json` the ten new Engineers walk through the airlock and wait in a dome within a minute.

## Rules decided in this step

- **The batch size and the victory population are data**, like everything else in the scenario (`rocketBatchSize`, `victoryPopulation`). The plan names only `arkPassengers` and `arrivalDefaultJob`, but C8 lists 10 and 100 as tuning values, and data keeps small test scenarios possible.
- **No Exit Door, no rocket** (`no_exit_door`). The plan requires a route to "the outer cell of a completed Exit Door"; without a door that route cannot exist.
- **Not enough reachable free cells → the whole call is refused** (`no_room`), never a smaller batch. Accounting stays exact: passengers aboard only go down by what actually lands.
- **The pad must be powered** in the current utility snapshot. A pad that has just been completed or switched on can be called from the next tick, the same rule as every other building since P06.
- **No cooldown and no landing animation** (plan C8: "one batch per explicit activation").
- **Defeat ignores the passengers aboard.** As the plan says, defeat is "living population is zero". The Ark cannot land anyone without a crew on the surface.
- **The 100 colonists do not need to be "Healthy"** (MVP scope: Health arrives in a later phase) and are never consumed.

## Deviations from the plan text

- Two extra scenario keys (`rocketBatchSize`, `victoryPopulation`); see the first rule above.
- The outcome panel is text only, and the only way out is closing the window. Restart and Menu buttons belong to P10, as the plan says.
- New dev scenario `dev/arrivals.json`. `dev/economy.json` was not given a Landing Pad, because its brownout test depends on its exact power demand (24).
- `shipped_data_tests.cpp` now also starts `dev/economy.json` and `dev/arrivals.json` in "every dev scenario starts on the shipped map".

## Theory reuse (plan C9.2)

| Lecture | Reused in | Adaptation |
|---|---|---|
| T13 AI pp. 18–21, 31 (grid search, keep it 2D) | `arrivalCells` | Two breadth-first floods over the same `canStep` rule colonists use: one from the Exit Door aprons (which cells can walk into the base), one from the pad's access cells (nearest cells first). |
| T16 GUI and HUDs pp. 10–11, 17–18 (HUD after the 3D pass, button capture) | `ColonyUI`, `ColonyUIRenderer` | Same press/release capture as the P08 switch; the outcome panel is drawn in the HUD pass after the scene. |
| T19 Final project (menus, outcome screens) | outcome panel | Minimal end screen now; P10 adds the Restart and Menu buttons. |

## Acceptance

**Automated:** new `tests/outcome_tests.cpp`, **12 cases, all passing** (built headless with g++ 11 on Linux, the same sources as `arkfall_tests`; the Windows build still needs to be run by the team):

- **scenario data:** shipped values 188 / Engineer / 10 / 100 and 12 + 188 = 200. Each of the four keys is required, and bad values are rejected (−1 passengers, job "pilot", batch 0, victory 0).
- **name pool:** 189 passengers do not fit the 200 names, and the simulation stays uninitialised.
- **one call = one batch:**
  - 10 arrivals with IDs 17–26 and names 16–25 of the pool, Engineers, Idle, needs at 100;
  - every one on a different access cell of the pad, outside, walkable, off every footprint, with a route to the Exit Door's outer cell;
  - **10 s of frames afterwards add nobody** (repeated frames never duplicate a call).
- **arrivals join the colony:** a role change through the popup command works; after 60 s at least 9 of 10 have moved, at least 5 are inside the base, and none died.
- **final partial batch:** 8 calls of 10, then exactly 4 (shown by `nextRocketBatch()` before the call). Colonist #100 has the 100th name. The next call is refused with `no_passengers`. 100 colonists without a Beacon do not win.
- **refusals change nothing** (colonists and passengers unchanged): unknown building, a Storage, a switched-off pad (works again when switched on), no Solar Panels (`no_power`, also in the pad status), 0 passengers, a blueprint pad, no Exit Door.
- **deaths never refill the Ark:** a colonist dies and 188 passengers stay aboard.
- **defeat:** the game is not over while one colonist lives; it is over at the last death. Then time stops, nothing changes and commands return `game_over`.
- **Beacon first:** the Haven Beacon is complete from the start, 8 calls give 96 colonists, and the 9th call (4 arrivals) wins **at once**, without another tick. All 100 colonists remain, and later calls return `game_over`.
- **population first:** with F1/F2 (to isolate the order of the conditions), 100 colonists and no Beacon do not win. A Beacon blueprint does not win. Victory comes when an Engineer completes it (about 92 s after placement in `dev/arrivals.json`).
- **determinism:** two runs with three calls give the same 46 colonists on the same cells with the same names.
- **UI:**
  - the button shows only after Game confirms a completed pad;
  - it sits inside the popup, below the title row;
  - press and release fire exactly one `CallRocket` and keep the selection;
  - selecting another building or a colonist hides it.

Two deliberate mutations were caught, each on its own: not decrementing the passengers fails the batch-size, ID, name and empty-Ark checks, and not evaluating the outcome after a call fails the Beacon-first case (no victory without another tick). `generate_arkfall_scene.py --check` still passes.

**Pre-existing failures (not caused by P09):** the full suite has **174/183 passing**. The 9 failures were already there before any P09 change (**162/171** on the pulled `13c0e68`). The P08 commit retuned `colonists.json`: drains Hunger 0.20, Thirst 0.30 and Oxygen 0.20 (was 0.10 / 0.12 / 0.10), a drinking flow of 0.4 water/s (was 0.2), and `vegetablesPerColonist` 3 (was 2). These tests still expect the old values:

- 7 cases in `survival_tests.cpp`;
- `work plan: shipped colonists.json has the work section`;
- `construction: the shipped start bootstraps its base from cargo (acceptance)`. With the faster drains, only 8 of the 12 colonists survive the scripted bootstrap.

Either the tests should take their rates from `colonists.json`, or the tuning should go back to the C8 values. This is a team decision, so P09 does not change them. The bootstrap result also means the shipped start is now harder than the plan's E3 window ("about 11 minutes before Thirst reaches 20").

**Manual (still to do on Windows):**

1. `TJE_Framework.exe --scenario data/arkfall/dev/arrivals.json`.
2. Click the Landing Pad (west of the base). The popup should say "Ark: 84 passengers aboard", "Next rocket: 10 colonists ...", and the button should read "Call rocket (L): 10 colonists".
3. Press the button. Ten Engineers should appear around the pad, the top bar should show "Colonists 26  Ark 74", and the new colonists should walk into the base.
4. Press L with the pad selected: another batch. Hold L: only one batch.
5. Call until the Ark is empty: the last batch should be 4, and the button should then say "No passengers left".
6. Press F1 and build the Haven Beacon. The VICTORY panel should appear when it completes; check that the camera and popups still work and that orders are refused.
7. For defeat, use the shipped start and wait without building. The DEFEAT panel should appear at the last death.

This environment could not open a window, so `game.cpp` and `colony_ui_render.cpp` were compile-checked but not run. Watch in particular the button and panel positions on small windows.

## Left for later steps

- **P10:** Restart and Menu buttons on the outcome panel, and resetting the simulation. Resetting is straightforward: `ColonySimulation::reset()` already clears the Ark and the outcome. Also the full resource bar (P09 only adds "Ark N"), and objective progress (Beacon, Aurite, population).
- A landing animation or rocket model, if wanted (plan C8: none initially).
