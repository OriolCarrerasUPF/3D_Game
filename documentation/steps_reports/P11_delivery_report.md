# P11 — Validate performance, resource lifetime and delivery

**Goal (plan P11):** the academic delivery gate. The game can be won and lost without debug commands, survives repeated restarts and missing audio hardware, is profiled at 100 and 200 colonists, frees its resources cleanly, has loading feedback and action sounds, and ships as a Release folder that runs anywhere through relative paths.

**Status:** everything that can be built and checked headless is done. Still to be done by the team on Windows:

- the Debug and Release play-throughs (item 2);
- building the package with `tools/package_release.ps1`;
- testing it outside Visual Studio and on another machine (item 9).

The checklist is at the end.

## What was built

| Plan item | Files | What |
|---|---|---|
| 1. Headless suites | `tests/delivery_tests.cpp` (new, 6 cases) | **Full win with player orders only** (`dev/arrivals.json`): the colony makes Aurite by itself, the Beacon is placed when 300 Aurite can pay it (925.6 s), an Engineer completes it (1017.3 s), and nine rocket calls bring the population to exactly 100, so victory follows at once. **Deliberate defeat:** the shipped start left alone loses everyone at 333.3 s. **Long-run determinism:** the whole win played twice gives the same times, colonist cells and inventory. **Six restarts** with different play in between each give the same clean start. **200 colonists:** 19 calls, 60 s, every name unique, nobody on a blocked cell, all alive. **Frustum bounds:** a rotated, scaled box. |
| 2. Debug and Release | — | To do on Windows (see the checklist). Everything compiles; the headless suite was built and run with g++ on Linux. |
| 3. Profiling | `tools/profile/arkfall_profile.cpp` (new), `CMakeLists.txt` (`arkfall_profile` target) | Headless profiler of `ColonySimulation::tick()` at 12, 100 and 200 living colonists (results below). In the game, F3 shows fps, GPU statistics and the new "Views drawn N, culled N". |
| 4. Frustum rejection | `src/game/colony_world.*`, `src/game/world_transform.*` | `EntityMesh::isOutsideFrustum` keeps one world box around all the instances of a view; the box is recomputed only after the instances change. `ColonyWorld::render` skips a view whose box is fully outside the camera frustum (`Camera::testBoxInFrustum`) and counts drawn and culled views. `world_transform::transformBounds` (headless, tested) transforms a box. |
| 5. Instance groups | — | Kept as they are: terrain, colonists and buildings are already instanced per asset and material. No new batching, because nothing measured asks for it (see "Performance"). |
| 6. Help, loading, sounds | `src/game/game.*`, `src/main.cpp`, `data/audio/*.wav`, `tools/generate_sounds.py` (new) | **Loading feedback:** three frames ("Loading data...", "Loading models and shaders...", "Preparing the colony...") before the title appears. The help screen has existed since P10. **Action sounds:** button click, blueprint placed, order refused, rocket landing, colonist death, victory, defeat. They are synthesised by `tools/generate_sounds.py`, so they need no licence. **Debug keys:** F1/F2 (dev tools) and the P03 keys F4/F6/F7 exist only in **Debug** builds (`#ifndef NDEBUG`), so a Release game is won or lost without them. F3 (overlay) and F8 (edge scrolling) stay. The window title is now "ARKFALL". |
| 7. Audio fixes | `src/framework/audio.*` | Fixed before first use: a failed `BASS_Init` (no device or driver) leaves the game silent instead of breaking it; `Play` returns 0. A missing file was retried, and leaked an `Audio` object, on every play; it is now remembered once. `Destroy` frees every sample before `BASS_Free` and can be called twice. `ChangeVolume` and `Stop` compared BASS's TRUE/FALSE with the error code `BASS_OK` and always returned false. |
| Resource caches | `src/graphics/mesh.*`, `shader.*`, `texture.*`, `src/main.cpp` | New `Mesh::ReleaseAll`, `Texture::ReleaseAll` and `Shader::ReleaseAll` delete each cached object once, even one registered under two names. `main()` calls them, then `Audio::Destroy`, after the Game is gone and **before** the GL context is deleted. Every exit, including a startup error, goes through this path. Restart keeps reusing the caches (P10). |
| 8. Package | `CMakeLists.txt` (install rules), `tools/package_release.ps1`, `PLAY.txt`, `.gitignore` (`/dist/`) | `cmake --install` puts in one folder: the executable, `bass.dll`, `SDL2.dll`, the Visual C++ runtime (`InstallRequiredSystemLibraries`), `data/arkfall`, `data/shaders`, `data/textures` and `data/audio` (without `.mbin` caches), `PLAY.txt` (how to start, goal, controls, credits and licences) and `licenses/SDL2_LICENSE.txt`. The script builds Release, installs to `dist/ARKFALL` and zips it. A post-build step copies `bass.dll` next to the executable. |
| Relative paths | `src/main.cpp` (`findDataFolder`) | Every file is still read through relative `data/...` paths. If `data/arkfall` is not in the working folder (a double click, a shortcut), the game switches to the executable's folder, or the nearest parent that holds `data/arkfall`. The package and the build output therefore both start by double click. |
| Docs | `README.md`, `documentation/ARKFALL_MVP_Implementation_Plan.md` | Packaging, profiler, audio and Debug-only keys; P11 status. |

## Performance

Headless profiler, `arkfall_profile 120` (120 simulated seconds per scenario, built with `-O2` on the Linux test machine: 2 cores; numbers on a Windows Release build will differ but should be in the same range):

| Scenario | Colonists | Mean ms/tick | p99 ms | Max ms |
|---|---:|---:|---:|---:|
| Shipped start (no base yet) | 12 | 0.000 | 0.001 | 0.024 |
| `dev/arrivals.json`, every passenger landed | 100 | 0.037 | 0.251 | 1.597 |
| same, 184 passengers | 200 | 0.064 | 0.502 | 3.703 |

A frame at 60 fps (16.7 ms) runs 2 ticks at normal speed and at most 8 after a slow frame at x3. That is 8 × 3.7 ms ≈ 30 ms only if every tick were the worst one. The simulation is therefore not the bottleneck at 200 colonists. The worst ticks are the work plans and route searches when many colonists re-plan at once.

Rendering could not be measured here (no GPU window). Use F3 in a Release build with 100 and 200 colonists: `dev/arrivals.json`, call every rocket, and in a Debug build optionally F1 for a big base. Read fps and "Views drawn / culled", which shows how much frustum rejection saves when the camera is zoomed in. Plan item 5 says to batch more only if that measurement shows a need.

## Rules decided in this step

- **The dev tools are Debug-only**, like the P03 keys. The plan's acceptance ("a full win and deliberate defeat without debug commands") then holds by construction in Release.
- **Frustum rejection per view, not per instance.** Instances of a view share one draw call; rejecting single instances would mean rebuilding instance buffers every frame. The terrain group covers the map and is always drawn.
- **Sounds are synthesised**, not downloaded: no licence questions, and regenerable.
- **The package is self-contained:** runtime DLLs and the Visual C++ runtime are included, and the executable finds its data by itself.

## Acceptance

**Automated:** `arkfall_tests` **189/198** (headless, g++ 11, Linux). All 6 new delivery cases pass. Every P09, P10 and P11 case passes.

**Plan acceptance, item by item:**

- **A full win without debug commands:** headless from `dev/arrivals.json` (above). The full shipped game still has to be won by hand on Windows in Release, where F1/F2 do not exist.
- **A deliberate defeat:** headless from the shipped start (above). Check it by hand too.
- **Multiple restarts remain stable:** six simulation restarts in a row equal a fresh start (plus the P10 restart tests). In the game, restart several times from the pause menu and the outcome panel and watch memory in Task Manager.
- **Missing audio hardware does not prevent gameplay:** `Audio::Init` failing leaves every `Play` silent. Check it by disabling the sound device in Windows and starting the game.
- **The Release package resolves all assets through relative paths:** all paths are relative, and `findDataFolder` covers a different working folder. Check it with the zip on another machine.

**Pre-existing failures (unchanged):** the same 9 cases as in P09 and P10. The P08 commit retuned the needs in `colonists.json`, and the tests still expect the C8 values (team decision).

**Manual checklist (Windows):**

1. **Debug build:** `cmake --build build --config Debug --target TJE_Framework arkfall_tests`. Run the tests, then play the shipped start until you build the first corridor. Listen for clicks, the build sound and the refused sound.
2. **Release build:** `powershell -ExecutionPolicy Bypass -File tools/package_release.ps1`. Play from `dist/ARKFALL` by double click and check:
   - the loading frames, title, help and sounds;
   - that F1/F2/F4/F6/F7 do nothing;
   - win (long) or at least lose;
   - Restart three times, Main menu, Quit.
3. **Profile:** `build/release/Release/arkfall_profile.exe 120` from `TJE_Framework/`. Then, in the game, F3 at 100 and 200 colonists (`--scenario data/arkfall/dev/arrivals.json`).
4. **Other machine:** copy `dist/ARKFALL.zip` to a computer without Visual Studio, unzip it anywhere and play. Then disable its sound device and start the game again.
5. Start `TJE_Framework.exe` from another folder (for example `cd C:\` and run it with its full path) to check that it still finds its data.

This environment has no Windows, GPU or audio device: `main.cpp`, `game.cpp`, the renderer, `colony_world.cpp`, the framework caches and `audio.cpp` were compile-checked but not run. Watch especially the shutdown (no crash on Quit) and the loading frames.

## Left for later (after the MVP)

- The 9 pre-existing test failures (`colonists.json` tuning decision).
- More rendering work only if the F3 measurements ask for it (plan item 5).
- A rocket landing animation and music (not required by the MVP).
