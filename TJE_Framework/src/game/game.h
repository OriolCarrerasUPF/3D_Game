/*  by Javi Agenjo 2013 UPF  javi.agenjo@gmail.com
	This class encapsulates the game, is in charge of creating the game, getting the user input, process the update and render.
	ARKFALL: Game is the application coordinator (plan C1). It owns the data catalogs,
	the headless ColonySimulation, the ColonyWorld views, the strategy camera and the UI,
	routes input UI-first, applies queued commands once per frame and advances the
	simulation in fixed steps.
*/

#pragma once

#include "framework/includes.h"
#include "framework/camera.h"
#include "framework/utils.h"
#include "framework/audio.h"
#include "asset_catalog.h"
#include "colony_simulation.h"
#include "colony_ui.h"
#include "colony_world.h"
#include "fixed_step_clock.h"
#include "game_definitions.h"
#include "picking.h"
#include "rocket_landing.h"
#include "strategy_camera.h"
#include "terrain_renderer.h"
#include "tutorial.h"

#include <memory>
#include <string>
#include <vector>

class ColonyUIRenderer;
struct HudInfo;

class Game
{
public:
	static Game* instance;

	//window
	SDL_Window* window;
	int window_width;   // logical (SDL window) size: UI layout, mouse and picking
	int window_height;

	//some globals
	long frame;
	float time;
	float elapsed_time;
	int fps;
	int max_fps;   // FPS cap applied by mainLoop(); 0 or negative = uncapped
	bool must_exit;

	//some vars
	Camera* camera; //our global camera
	bool mouse_locked; // framework field; ARKFALL keeps the cursor free (always false)

	AssetCatalog asset_catalog;
	GameDefinitions definitions;
	ColonyWorld colony_world;
	// Outdoor relief, ground colour, fog and skybox around the flat map (theory 10).
	TerrainRenderer terrain;
	// Fixed 1/30 s simulation steps; frame time clamped to 0.25 s, max 8 steps per frame.
	FixedStepClock simulation_clock;
	ColonySimulation simulation;
	StrategyCamera strategy_camera;
	ColonyUI ui;
	Tutorial tutorial;   // extra: interactive tutorial started from the title screen
	std::unique_ptr<ColonyUIRenderer> ui_renderer;
	bool scene_stats_logged;

	// scenario_path: scenario.json to start (main.cpp: --scenario <path>, P05). The
	// default is the shipped start; dev/test scenarios live in data/arkfall/dev/.
	// scene_path: static visual scene (main.cpp: --scene <path>); dev scenes, such as
	// the base-module preview, also live in data/arkfall/dev/.
	static constexpr const char* default_scenario_path = "data/arkfall/scenario.json";
	static constexpr const char* default_scene_path = "data/arkfall/scene.json";
	Game(int window_width, int window_height, SDL_Window* window, const std::string& scenario_path = default_scenario_path,
		const std::string& scene_path = default_scene_path);
	~Game();

	//main functions
	void render(void);
	// Called once per frame with real (wall-clock) frame time.
	void update(double dt);
	// Called 0..8 times per frame with the fixed simulation step (seconds).
	void fixedUpdate(double fixed_dt);

	void setMouseLocked(bool must_lock);

	//events
	void onKeyDown(SDL_KeyboardEvent event);
	void onKeyUp(SDL_KeyboardEvent event);
	void onMouseButtonDown(SDL_MouseButtonEvent event);
	void onMouseButtonUp(SDL_MouseButtonEvent event);
	void onMouseWheel(SDL_MouseWheelEvent event);
	void onGamepadButtonDown(SDL_JoyButtonEvent event);
	void onGamepadButtonUp(SDL_JoyButtonEvent event);
	void onResize(int width, int height);

private:
	static constexpr int max_speed_level = 3;

	void updateViewport(int logical_width, int logical_height);
	void frameInitialView();
	void updateCamera(float real_dt);
	void applyCameraToFramework();
	picking::Ray makePointerRay(float x, float y) const;
	void processWorldClick();
	void updatePlacementGhost();
	// P07: the build panel items from buildings.json (Base / Exterior tabs).
	void buildMenuFromDefinitions();
	bool pointerCell(float x, float y, Cell& out_cell) const;
	bool isCorridorSelected() const;
	void queueCommand(const GameCommand& command);
	void applyQueuedCommands();
	void handleUiAction(UiAction action);
	void cancelCurrent(bool from_escape);
	void setSpeedLevel(int level);
	void togglePause();
	ColonistId getDebugColonist() const;
	// P10: starts the loaded scenario again from scratch (plan P10 items 7-8): simulation,
	// reservations, paths, selection, command queue, input state and timing are reset
	// together; the asset/mesh/shader caches and the catalogs are reused.
	void restartGame();
	// P11: action sounds (data/audio/<name>.wav; silent without an audio device) and the
	// loading frames shown while the constructor loads data, models and the scene.
	void playSound(const char* name);
	void showLoading(const std::string& step);
	// P09: the selected building when it is a completed Landing Pad (popup button, L key).
	const BuildingRecord* selectedLandingPad() const;
	// Call rocket button / L: checks the pad and opens the crew panel (a call the simulation
	// would refuse is sent at once so the reason is shown). L with the panel open launches.
	void openCrewPanelFromSelection();
	// Crew panel Launch: sends the shuttle with the chosen roles (closes the panel).
	void callRocketFromSelection(const RocketCrew& crew);
	// Rocket landing: advances the shuttle on game time; on touchdown the CallRocket
	// command is queued (the colonists arrive then), on lift-off the engines roar again.
	void updateRocketFlight(float game_dt);
	// Engine roar of the shuttle: a looping sound whose volume follows the height and the
	// thrust (faint high up, loud on the deck, fading as the engines wind down) and whose
	// pitch follows the thrust. Silent while the game is paused or behind a menu.
	void updateRocketSound(float real_dt, bool silenced);
	void stopRocketSound();
	HudInfo makeHudInfo() const;
	void updateTutorial(float real_dt);

	std::vector<GameCommand> command_queue;
	rocket_landing::Flight rocket_flight;   // the shuttle on its way to / from a Landing Pad
	RocketCrew rocket_crew;                 // roles of the batch the shuttle brings (sent on touchdown)
	HCHANNEL rocket_engine_channel = 0;     // looping engine sound (0 = not playing)
	// Background music: streamed and looped for the whole session (title, play, menus,
	// restarts), mixed under the sound effects. 0 = no audio device or no file.
	static constexpr const char* music_path = "data/audio/music_ambient.ogg";
	static constexpr float music_volume = 0.25f;   // effects play at 0.6: they stay on top
	HSTREAM music_channel = 0;
	float rocket_engine_volume = 0.0f;      // smoothed volume of that channel
	// P10: the scenario as loaded at startup, used again by Restart and Main menu.
	ScenarioDefinition start_scenario;
	int speed_level = 1;          // 0 = paused, 1..3 = game speed
	int resume_speed_level = 1;   // speed restored when unpausing
	bool edge_scroll_enabled = false;
	bool middle_dragging = false;
	bool world_press_active = false;
	Vector2 world_press_position;
	bool pending_world_click = false;
	Vector2 pending_click_position;
	float pending_zoom_notches = 0.0f;
	// Build-mode ghost facts for the HUD.
	bool ghost_visible = false;
	Cell ghost_cell;
	Cell ghost_origin;            // footprint origin the next click places
	bool ghost_valid = false;
	std::string ghost_status;
	// P07 corridor drag: press on the ground, drag, release to place the strip.
	// P09: the outcome is announced once (console + message) when the simulation reaches it.
	bool outcome_announced = false;
	int last_living = -1;          // P11: living colonists last frame (death sound)
	bool corridor_dragging = false;
	bool corridor_release_pending = false;
	Cell corridor_drag_start;
};