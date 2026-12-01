# P10 — Complete the gameplay UI and restart

**Goal (plan P10):** the whole MVP is reachable through the UI. A title screen (Start, Help, Quit), a pause menu on Escape, outcome panels with Restart and Main menu, a complete resource bar and an objectives box. Restart brings back exactly the same clean start without reloading anything (MVP-03, MVP-06, MVP-15).

## What was built

| Piece | Files | Notes |
|---|---|---|
| Screens | `src/game/colony_ui.*` | `UiScreen` (`Title`, `Help`, `Playing`) plus the pause menu (open while playing). **Title**: Start, Help, Quit. **Help**: Back, which returns to the title or to the still-open pause menu. **Pause menu**: Resume, Help, Restart, Main menu, Quit. **Outcome panel**: Restart and Main menu. Eleven new `UiButton`s and seven `UiAction`s. ColonyUI changes only its own screen (`StartGame`, `ShowHelp`, `CloseHelp`, `ResumeGame`); Game restarts or quits. |
| Modal screens | same | Title, help and pause menu are **modal** (`isModal()`): they take every pointer event and hide every HUD button, and the popup, build panel and occupant rows do not react. The **outcome panel is not modal**: the frozen colony can still be panned, zoomed and clicked (P09 rule), and only the panel itself consumes clicks. |
| Escape chain (item 5) | `ColonyUI::cancel`, `Game::cancelCurrent` | Escape closes the innermost open thing: help (back), pause menu (resume), corridor drag, build mode, popup. With nothing open it **opens the pause menu**; a right click never does. On the title Escape does nothing and **Enter** starts. On modal screens every other key is ignored. |
| Restart (items 7–8) | `Game::restartGame`, `ColonyUI::resetForRestart` | Everything that belongs to one play session is reset together. **Commands and input:** the command queue, pending clicks and presses, corridor drag, middle drag, zoom notches and build ghost. **Timing:** `FixedStepClock::reset()` (accumulator, steps, pause, speed) and speed x1. **UI:** selection, build mode, menus, outcome panel, message and button capture. **Views:** the colonist, building and corridor views and overlays (`ColonyWorld::clearSimulationViews`). **Simulation:** `initialize()` again from the scenario kept at startup (`Game::start_scenario`), which resets reservations, routes, inventory, buildings, the Ark, dev tools and the outcome. The asset catalog, meshes, shaders, materials, static scene and the three JSON catalogs are **reused**; nothing is reloaded. Main menu = restart + title screen. |
| Simulation pause | `Game::update` | No fixed steps, camera movement, world clicks or build ghost while a modal screen is open; the clock keeps its fraction of a step. Quit sets `must_exit` (the main loop's normal exit path). |
| Resource bar (item 1) | `src/game/colony_ui_render.cpp` | Left: the six items. Right, aligned from the edge: `Power demand/generation` (red, `SHORT`), `Water used/produced`, `O2 indoors/capacity` (red, `LOW`), `Colonists N`, `Ark N`, and `Items used/capacity` (`(cargo)`, `FULL` in red). The top bar keeps fps, time, speed, door and dev tools. |
| Objectives (item 4) | `ColonySimulation::objectiveProgress` (new `ObjectiveProgress`), renderer | Box under the resource bar, top left, with three rows and progress bars: Beacon (not built / N% built / complete), Aurite N/300 ("paid" once the Beacon is placed) and Colonists N/100. The Aurite cost comes from `buildings.json` and the population from `scenario.json`; complete rows turn green. |
| Popups (items 2–3) | already in place since P05–P09 | The colonist popup has need bars, role buttons and current task. The building popup has construction progress, workers present/reserved and the occupant list, the operation (recipe, cycle bar, storage, Ark) and the blocking reason with its fix. Checked; no change needed. |
| Rendering | `src/game/colony_ui_render.cpp`, `data/arkfall/materials.json` | **Two passes:** the HUD, then the screens above it (outcome, pause menu, title, help). Each pass draws its quads, then its text, and sets the GL quad state again, because `drawText` changes depth and culling (the plan's note). The HUD is hidden behind the title and help screens; the world is still drawn behind them. New material `ui_dim` (black, 55 %) dims the world behind the modal screens; it is in `ColonyUI::requiredMaterialIds()`. The help screen explains the goal, the roles, survival, the economy, building, the Ark and the controls. |
| Visible reasons | `Game::processWorldClick` | A click in build mode that does not hit the ground now says "Point at the ground to place the …". Every other refused action already showed its reason: command results, the L key, the corridor drag release. |
| Docs | `TJE_Framework/README.md`, `documentation/ARKFALL_MVP_Implementation_Plan.md` | Controls and menus; P10 marked done, H4 complete. |

## Rules decided in this step

- **Only the title, help and pause screens stop the game.** The outcome panel does not, because the simulation is already frozen after an outcome and the player may want to look around.
- **Restart reuses the scenario loaded at startup**, including a `--scenario` dev scenario. Main menu also restarts first, so Start always begins a fresh game.
- **Speed resets to x1 on restart**, and the dev tools (F1/F2) are off again, because the simulation resets them.
- **Escape never quits.** Quit is in the title and pause menus (or close the window).
- **The objectives box always shows**, while playing. It takes clicks like every other HUD panel and sits left of the popup, so they never overlap.

## Deviations from the plan text

- `colony_world.*` (named in the plan's file list) needed **no change**: `clearSimulationViews()`, prepared by the team, already drops every simulation view and restores the static floor heights.
- New material `ui_dim` in `materials.json`.
- New test file `tests/menu_tests.cpp`. The plan does not name one; the existing `ui_tests.cpp` stays as it is.

## Theory reuse (plan C9.2)

| Lecture | Reused in | Adaptation |
|---|---|---|
| T16 GUI and HUDs (HUD after the 3D pass, ortho quads then text, button capture, modal layers) | `ColonyUI`, `ColonyUIRenderer` | Same press/release capture for every menu button. Modal screens take all input, and the screen pass is drawn after the HUD pass. |
| T19 Final project (title/menu, help, outcome screens, restart) | title, help, pause and outcome screens | Minimal screens in the HUD style; P11 adds loading feedback and audio. |
| T13 AI / plan C4 (deterministic fixed steps) | restart test | A restarted simulation and a fresh one are equal field by field, and stay equal for two more minutes. |

## Acceptance

**Automated:** new `tests/menu_tests.cpp`, **9 cases, all passing** (built headless with g++ 11 on Linux, the same sources as `arkfall_tests`):

- **title:**
  - modal: only Start, Help and Quit are visible, and every click is consumed;
  - Escape does nothing there; Quit fires `QuitGame`;
  - Start switches to playing, the HUD buttons come back, and world clicks pass again.
- **help:** Back (or Escape) returns to the title, or to the pause menu, which is still open underneath.
- **Escape chain:**
  - build mode, then the popup, then nothing;
  - the pause menu is modal; Escape closes it again;
  - Restart, Main menu, Quit and Resume fire their actions;
  - opening it closes build mode, and it cannot open over the title.
- **outcome panel:** Restart and Main menu only after an outcome, both inside the panel without overlap. The panel takes clicks but the rest of the world does not; the buttons hide while the pause menu is open.
- **UI reset:**
  - restart clears the selection, the Call rocket and On/Off buttons, build mode with its rotation and corridor side, the outcome panel, the message and the button capture;
  - a press from the old session does not become a click in the new one.
- **layout** at 1280 × 720, 800 × 600 and 640 × 480: every new panel fits the window, the menu buttons are inside their panels and never overlap, and the objectives box sits under the resource bar without touching the popup.
- **objectives:**
  - shipped start: no Beacon, 0/300 Aurite (the value from `buildings.json`), 12/100 colonists;
  - with a Beacon blueprint, the build fraction only grows until complete (1.0);
  - with only 16 colonists a complete Beacon does not win.
- **restart = fresh start:**
  - after 90 s of play in `dev/arrivals.json` (dev tools on, a rocket, a role change, a new Solar Panel, colonists walking and working), `initialize()` again gives a state equal to a fresh simulation;
  - field by field: time, outcome, Ark, inventory and capacity, buildings, grid and work revisions, doors, dev tools, debug obstacles; and per colonist the ID, name, job, state, cell, position, needs, reservation, route, service, dome and status;
  - two more minutes later both runs are still equal.
- **restart after defeat:** the game is playing again with 12 colonists at time 0, and orders are accepted again.

A deliberate mutation was caught: not resetting the outcome in `ColonySimulation::reset()` fails the restart-after-defeat case.

**Pre-existing failures (unchanged, not caused by P10):** the full suite has **183/192 passing**. The 9 failures are the same ones reported in P09. The P08 commit retuned `colonists.json` (need drains and `vegetablesPerColonist`), and 7 survival cases, one work-plan case and the cargo bootstrap acceptance still expect the old C8 values. That needs a team decision: update the tests or restore the tuning.

**Manual (still to do on Windows):**

1. Start the game. The title screen should show over the map, with Start, Help and Quit; Enter also starts.
2. Read Help from the title and come back.
3. Play:
   - the resource bar should show items, power, water, O2, colonists, Ark and capacity;
   - the objectives box should show at the top left;
   - Escape should close the build mode or popup first, then open the pause menu, which pauses the game (time stops).
4. From the pause menu:
   - Help, and back to the menu;
   - Restart: a clean start at 00:00, nothing selected;
   - Main menu: the title again;
   - Quit: the application closes normally.
5. Lose (shipped start, wait) or win (`--scenario data/arkfall/dev/arrivals.json`, F1, Beacon, rockets). On the outcome panel, check that Restart gives a fresh colony and Main menu goes to the title.
6. Resize the window and check that the panels stay inside it.

This environment could not open a window, so `game.cpp` and `colony_ui_render.cpp` were compile-checked but not run.

## Left for later steps

- **P11:** loading feedback, audio, Release packaging, performance and resource-lifetime checks over several restarts (the plan's "multiple restarts remain stable").
- The 9 pre-existing test failures from the P08 retuning (team decision).
