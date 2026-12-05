#include "game.h"
#include "framework/utils.h"
#include "graphics/shader.h"
#include "graphics/mesh.h"
#include "framework/input.h"
#include "framework/audio.h"
#include "colony_ui_render.h"
#include "scene_parser.h"
#include "scenario_loader.h"

#include <algorithm>
#include <limits>
#include <cmath>
#include <set>
#include <stdexcept>

namespace
{
	constexpr float camera_near_plane = 0.1f;
	constexpr float camera_far_plane = 1000.0f;
	constexpr float click_slop_pixels = 6.0f;   // a press that moves farther is not a click
	constexpr float frame_padding_metres = 2.0f;
	constexpr float camera_terrain_clearance = 6.0f;  // metres kept between the eye and the relief
	constexpr const char* terrain_path = "data/arkfall/terrain.json";
}

Game* Game::instance = NULL;

Game::Game(int window_width, int window_height, SDL_Window* window, const std::string& scenario_path,
	const std::string& scene_path)
	: window(window)
	, window_width(window_width)
	, window_height(window_height)
	, frame(0)
	, time(0.0f)
	, elapsed_time(0.0f)
	, fps(0)
	, max_fps(60) // (0 = uncapped)
	, must_exit(false)
	, camera(nullptr)
	, mouse_locked(false)
	, asset_catalog()
	, definitions()
	, colony_world(asset_catalog, definitions)
	, simulation_clock()
	, simulation()
	, strategy_camera()
	, ui()
	, scene_stats_logged(false)
{
	if (!window)
		throw std::runtime_error("Cannot start the game without an SDL window.");
	if (window_width <= 0 || window_height <= 0)
		throw std::runtime_error("Cannot start the game with an empty window size.");

	// P11 loading feedback: a few frames tell the player what is being loaded.
	showLoading("Loading data...");
	AssetCatalogLoadResult catalog_result = asset_catalog.load(
		"data/arkfall/assets.json", "data/arkfall/materials.json");
	if (!catalog_result)
		throw std::runtime_error(catalog_result.error->describe());
	for (const std::string& material_id : ColonyUI::requiredMaterialIds())
		if (!asset_catalog.findMaterial(material_id))
			throw std::runtime_error("data/arkfall/materials.json: missing HUD/marker material '" + material_id + "'");

	// Startup order (plan C9.1): validate every JSON file and the cross-file rules
	// before any OpenGL resource is created; then build views, then the simulation.
	SceneParser scene_parser;
	SceneLoadResult scene_result = scene_parser.parse(scene_path, asset_catalog);
	if (!scene_result)
		throw std::runtime_error(scene_result.error->describe());

	ScenarioLoader scenario_loader;
	ScenarioLoadResult scenario_result = scenario_loader.load(scenario_path);
	if (!scenario_result)
		throw std::runtime_error(scenario_result.error->describe());
	DataLoadError blocker_error;
	if (!ScenarioLoader::validateSceneBlockers(scenario_result.scenario, scene_result.instances,
		scene_path, blocker_error))
		throw std::runtime_error(blocker_error.describe());

	ColonistCatalogLoadResult colonist_result = definitions.colonists.load("data/arkfall/colonists.json");
	if (!colonist_result)
		throw std::runtime_error(colonist_result.error->describe());
	colonist_result = definitions.colonists.validateVisuals(asset_catalog);
	if (!colonist_result)
		throw std::runtime_error(colonist_result.error->describe());

	// P05: the 13 building definitions (the only source of building values).
	BuildingCatalogLoadResult building_result = definitions.buildings.load("data/arkfall/buildings.json");
	if (!building_result)
		throw std::runtime_error(building_result.error->describe());
	building_result = definitions.buildings.validateVisuals(asset_catalog);
	if (!building_result)
		throw std::runtime_error(building_result.error->describe());

	TerrainLoadResult terrain_result = loadTerrainDefinition(terrain_path);
	if (!terrain_result)
		throw std::runtime_error(terrain_result.error->describe());

	// Only assets referenced by data are loaded: the static scene, the role visuals used
	// for colonist views and the building visuals of buildings.json.
	std::set<std::string> referenced_assets;
	for (const StaticSceneInstance& instance : scene_result.instances)
		referenced_assets.insert(instance.asset_id);
	for (const auto& [job, role] : definitions.colonists.getRoles())
	{
		(void)job;
		referenced_assets.insert(role.asset_id);
		if (role.parts)
			referenced_assets.insert({ role.parts->body, role.parts->leg_left, role.parts->leg_right,
				role.parts->arm_left, role.parts->arm_right });
	}
	for (const BuildingDefinition& building : definitions.buildings.getDefinitions())
		for (const BuildingVisualDefinition& visual : building.visuals)
			referenced_assets.insert(visual.asset_id);
	// P05B: corridor walls, arches and junction caps placed by the view rules (plan C5.2).
	for (const char* piece : { base_layout::wall_asset_id, base_layout::arch_asset_id, base_layout::junction_asset_id })
		referenced_assets.insert(piece);
	// The shuttle that lands on the Landing Pad and its plume.
	for (const char* piece : { ColonyWorld::rocket_asset_id, ColonyWorld::rocket_flame_outer_asset_id,
		ColonyWorld::rocket_flame_inner_asset_id })
		referenced_assets.insert(piece);

	// Validate all authored JSON and references before creating any OpenGL assets.
	showLoading("Loading models and shaders...");
	AssetCatalogLoadResult resource_result = asset_catalog.loadReferencedAssets(referenced_assets);
	if (!resource_result)
		throw std::runtime_error(resource_result.error->describe());

	showLoading("Building the terrain...");
	{
		// The relief is centred on the playable grid and kept flat inside it.
		const ScenarioDefinition& scenario = scenario_result.scenario;
		PlayArea play_area;
		play_area.min_x = scenario.grid.origin_x;
		play_area.min_z = scenario.grid.origin_z;
		play_area.max_x = scenario.grid.origin_x + scenario.grid.width * scenario.grid.cell_size;
		play_area.max_z = scenario.grid.origin_z + scenario.grid.height * scenario.grid.cell_size;
		std::string terrain_error;
		if (!terrain.load(terrain_result.definition, play_area, terrain_error))
			throw std::runtime_error(terrain_error);
	}

	showLoading("Preparing the colony...");
	DataLoadError scene_build_error;
	if (!colony_world.buildStaticViews(scene_result, scene_build_error))
		throw std::runtime_error(scene_build_error.describe());

	std::string simulation_error;
	start_scenario = scenario_result.scenario;   // P10: Restart starts this again
	if (!simulation.initialize(start_scenario, definitions, simulation_error))
		throw std::runtime_error(scenario_path + ": " + simulation_error);
	colony_world.syncVisuals(simulation, 0.0f);
	std::cout << " + Scenario " << scenario_path << ": " << simulation.getColonists().size() << " colonists, "
		<< simulation.getBuildings().size() << " buildings, " << simulation.getInventory().getTotal() << "/"
		<< simulation.getInventory().getCapacity() << " items" << std::endl;

	ui_renderer = std::make_unique<ColonyUIRenderer>(asset_catalog);
	buildMenuFromDefinitions();

	// OpenGL flags
	glEnable(GL_CULL_FACE);
	glEnable(GL_DEPTH_TEST);

	// Create our camera after fallible resource loading so construction failures need no GL cleanup here.
	camera = new Camera();
	updateViewport(window_width, window_height);
	frameInitialView();

	// ARKFALL keeps the cursor visible and free (strategy controls).
	SDL_ShowCursor(SDL_ENABLE);
	SDL_SetRelativeMouseMode(SDL_FALSE);
	instance = this;
	// P10: the game opens on the title screen (Start, Help, Quit); the world is drawn behind it.
	ui.showTitle();
	// Background music from the title screen on, looped for the whole session. It is never
	// paused or restarted: effects (and the rocket engine) play on top of it.
	music_channel = Audio::PlayStream(music_path, music_volume, true);

	std::cout << " + Controls: WASD/arrows pan, Q/E or middle-drag rotate, wheel zoom, left-click select, "
		"B build mode (click to place, drag corridors), R rotate / corridor direction, Shift+R corridor side, Space pause, -/+ speed, "
		"Esc/right-click cancel; building popup: Switch off/on; "
		"Landing Pad selected: Call rocket button or L" << std::endl;
	std::cout << " + Keys: G God Mode (H colonists, V victory), F3 overlay; Debug builds: F4 obstacle ahead of the colonist, F6 clear obstacles, "
		"F7 open/close Exit Door; F8 edge scrolling" << std::endl;
}

Game::~Game()
{
	Audio::StopStream(music_channel);
	music_channel = 0;
	if (Camera::current == camera)
		Camera::current = nullptr;
	delete camera;
	camera = nullptr;

	if (instance == this)
		instance = nullptr;
}

// ---------------------------------------------------------------------------- viewport and camera

void Game::updateViewport(int logical_width, int logical_height)
{
	window_width = std::max(logical_width, 1);
	window_height = std::max(logical_height, 1);
	// High-DPI: GL works in drawable pixels; UI, mouse and picking stay in logical pixels.
	int drawable_width = window_width;
	int drawable_height = window_height;
	SDL_GL_GetDrawableSize(window, &drawable_width, &drawable_height);
	glViewport(0, 0, std::max(drawable_width, 1), std::max(drawable_height, 1));
	ui.layout(static_cast<float>(window_width), static_cast<float>(window_height));
	if (camera)
		applyCameraToFramework();
}

void Game::frameInitialView()
{
	// Frame the base (its buildings), the deposits and the colonists (GDD 3.2: show the
	// base and the nearest mines), computed from scenario data instead of fixed coordinates.
	const ScenarioDefinition& scenario = simulation.getScenario();
	const NavigationGrid& grid = simulation.getGrid();
	const float cell = grid.getCellSize();
	float min_x = std::numeric_limits<float>::max(), min_z = std::numeric_limits<float>::max();
	float max_x = std::numeric_limits<float>::lowest(), max_z = std::numeric_limits<float>::lowest();
	auto include = [&](Cell c) {
		const Vector3 p = grid.cellCenter(c);
		min_x = std::min(min_x, p.x - cell * 0.5f); max_x = std::max(max_x, p.x + cell * 0.5f);
		min_z = std::min(min_z, p.z - cell * 0.5f); max_z = std::max(max_z, p.z + cell * 0.5f);
		};
	for (const BuildingRecord& building : simulation.getBuildings())
		for (Cell c : building.footprint_cells)
			include(c);
	for (const DepositDefinition& deposit : scenario.deposits)
		for (Cell cell : deposit.cells())
			include(cell);
	for (const InitialColonistDefinition& colonist : scenario.initial_colonists)
		include(colonist.cell);
	if (min_x > max_x)
		include(Cell{ grid.getWidth() / 2, grid.getHeight() / 2 });

	strategy_camera.setBounds(grid.getOriginX(), grid.getOriginZ(),
		grid.getOriginX() + grid.getWidth() * cell, grid.getOriginZ() + grid.getHeight() * cell);
	strategy_camera.frame(min_x - frame_padding_metres, min_z - frame_padding_metres,
		max_x + frame_padding_metres, max_z + frame_padding_metres,
		window_width / static_cast<float>(window_height));
	applyCameraToFramework();
}

void Game::applyCameraToFramework()
{
	// The map is flat, but the eye can swing out over the relief around it: lift it so it
	// never ends up inside a mountain (it keeps looking at the same focus).
	Vector3 eye = strategy_camera.getEye();
	eye.y = std::max(eye.y, terrain.heightAt(eye.x, eye.z) + camera_terrain_clearance);
	camera->lookAt(eye, strategy_camera.getFocus(), Vector3(0.0f, 1.0f, 0.0f));
	camera->setPerspective(strategy_camera.getSettings().vertical_fov_degrees,
		window_width / static_cast<float>(window_height), camera_near_plane, camera_far_plane);
}

void Game::updateCamera(float real_dt)
{
	CameraInput input;
	if (Input::isKeyPressed(SDL_SCANCODE_W) || Input::isKeyPressed(SDL_SCANCODE_UP)) input.pan_forward += 1.0f;
	if (Input::isKeyPressed(SDL_SCANCODE_S) || Input::isKeyPressed(SDL_SCANCODE_DOWN)) input.pan_forward -= 1.0f;
	if (Input::isKeyPressed(SDL_SCANCODE_D) || Input::isKeyPressed(SDL_SCANCODE_RIGHT)) input.pan_right += 1.0f;
	if (Input::isKeyPressed(SDL_SCANCODE_A) || Input::isKeyPressed(SDL_SCANCODE_LEFT)) input.pan_right -= 1.0f;
	if (Input::isKeyPressed(SDL_SCANCODE_E)) input.rotate += 1.0f;
	if (Input::isKeyPressed(SDL_SCANCODE_Q)) input.rotate -= 1.0f;

	// Input::mouse_delta accumulates -xrel/-yrel, so the motion is its negation.
	if (middle_dragging)
		input.drag_pixels.set(-Input::mouse_delta.x, -Input::mouse_delta.y);

	input.zoom_notches = pending_zoom_notches;
	pending_zoom_notches = 0.0f;

	const Vector2 pointer = Input::mouse_position;
	if (edge_scroll_enabled && !ui.isPointerOverUi(pointer.x, pointer.y) && !middle_dragging)
	{
		float edge_forward = 0.0f, edge_right = 0.0f;
		StrategyCamera::edgeScrollAxes(pointer, static_cast<float>(window_width), static_cast<float>(window_height),
			strategy_camera.getSettings().edge_scroll_margin_pixels, edge_forward, edge_right);
		input.pan_forward += edge_forward;
		input.pan_right += edge_right;
	}

	// Tutorial: the first step asks the player to move the camera.
	if (input.pan_forward != 0.0f || input.pan_right != 0.0f || input.rotate != 0.0f || input.zoom_notches != 0.0f ||
		input.drag_pixels.x != 0.0f || input.drag_pixels.y != 0.0f)
		tutorial.notify(TutorialEvent::CameraMoved);
	strategy_camera.update(input, real_dt);
	applyCameraToFramework();
}

picking::Ray Game::makePointerRay(float x, float y) const
{
	picking::Ray ray;
	ray.origin = camera->eye;
	ray.direction = camera->getRayDirection(static_cast<int>(x), static_cast<int>(y),
		static_cast<float>(window_width), static_cast<float>(window_height));
	return ray;
}

// ---------------------------------------------------------------------------- frame update

void Game::update(double seconds_elapsed)
{
	const float real_dt = static_cast<float>(seconds_elapsed);

	// 1. UI hover, then the camera on real time (also while paused). The title, help and
	//    pause screens (P10) are modal: no camera movement, world clicks or build ghost.
	ui.handlePointer(PointerEvent{ PointerType::Move, PointerButton::None, Input::mouse_position.x, Input::mouse_position.y });
	const bool modal = ui.isModal();
	if (!modal)
		updateCamera(real_dt);

	// 2. World clicks are resolved with this frame's camera matrices.
	if (!modal)
	{
		processWorldClick();
		updatePlacementGhost();
	}
	else
	{
		pending_world_click = false;
		corridor_dragging = corridor_release_pending = false;
		ghost_visible = false;
		colony_world.setPlacementPreview(PlacementPreview());
	}

	// 3. The rocket flies on game time (stopped while paused or behind a menu); its
	//    touchdown queues the arrival. Then the player/debug commands, once per frame,
	//    before the ticks (plan C4).
	updateRocketFlight(modal || simulation_clock.isPaused()
		? 0.0f : real_dt * static_cast<float>(simulation_clock.getTimeScale()));
	applyQueuedCommands();

	// 4. Gameplay advances only in fixed steps, and only while playing (not on the title,
	//    help or pause screens; the accumulator keeps its fraction of a step).
	if (!modal)
	{
		const int steps = simulation_clock.advance(seconds_elapsed);
		for (int i = 0; i < steps; ++i)
			fixedUpdate(simulation_clock.getStepSeconds());
	}

	// P09: victory or defeat stops the simulation; the camera, selection and popups keep
	// working. Build mode closes, because no order is accepted any more.
	if (simulation.isGameOver() && !outcome_announced)
	{
		outcome_announced = true;
		const bool victory = simulation.getOutcome() == Outcome::Victory;
		std::cout << (victory ? " + VICTORY: " : " - DEFEAT: ") << simulation.getOutcomeDetail() << std::endl;
		ui.setBuildMode(false);
		corridor_dragging = corridor_release_pending = false;
		ui.showMessage(victory ? "Victory! The Meridian can land." : "Defeat: the colony is lost.", 8.0f);
		playSound(victory ? "victory" : "defeat");
	}
	// P11: a short sound when a colonist dies (not on the final defeat, which has its own).
	{
		const int living = simulation.countLiving();
		if (last_living >= 0 && living < last_living && !simulation.isGameOver())
			playSound("death");
		last_living = living;
	}

	// 5. Views follow the simulation once per frame, interpolated between fixed steps.
	if (ui.getSelectedColonist() != INVALID_COLONIST)
	{
		const ColonistRecord* selected = simulation.findColonist(ui.getSelectedColonist());
		if (!selected || selected->state == ColonistState::Dead)
			ui.clearSelection();
	}
	if (ui.getSelectedBuilding() != INVALID_BUILDING && !simulation.findBuilding(ui.getSelectedBuilding()))
		ui.clearSelection();
	// P05B: the dome popup lists the colonists inside it; the rows are clickable.
	ui.setOccupants(simulation.occupants(ui.getSelectedBuilding()));
	// P08: the On/Off switch is offered only for buildings with an operating cost.
	{
		const BuildingRecord* selected_building = simulation.findBuilding(ui.getSelectedBuilding());
		ui.setBuildingToggleAvailable(selected_building && simulation.canToggle(*selected_building));
	}
	// P09: the Call rocket button is offered on a completed Landing Pad (the reason a call is
	// refused is shown in the popup and in the command result).
	ui.setRocketCallAvailable(selectedLandingPad() != nullptr);
	// The crew panel belongs to the selected pad: it closes when the pad is no longer
	// selected, a shuttle is already flying or the game is over.
	if (ui.isCrewPanelOpen() && (!selectedLandingPad() || rocket_flight.isActive() || simulation.isGameOver()))
		ui.closeCrewPanel();
	// P10: the outcome panel (with Restart and Main menu) shows once the game is over.
	ui.setOutcomeVisible(simulation.isGameOver());
	updateTutorial(real_dt);
	colony_world.setSelectedColonist(ui.getSelectedColonist());
	colony_world.setSelectedBuilding(ui.getSelectedBuilding());
	colony_world.setSelectedDeposit(ui.getSelectedDeposit());
	// Colonist animations run on game time: stopped while paused or after the outcome,
	// faster at higher speeds.
	const float animation_dt = simulation_clock.isPaused() || simulation.isGameOver()
		? 0.0f : real_dt * static_cast<float>(simulation_clock.getTimeScale());
	colony_world.syncVisuals(simulation, static_cast<float>(simulation_clock.getInterpolationAlpha()), animation_dt);
	colony_world.setRocket(rocket_flight.pose(), modal || simulation_clock.isPaused()
		? 0.0f : real_dt * static_cast<float>(simulation_clock.getTimeScale()));
	updateRocketSound(real_dt, modal || simulation_clock.isPaused());
	ui.update(real_dt);
}

void Game::fixedUpdate(double fixed_dt)
{
	// Gameplay timing uses simulation time, never the wall-clock Game::time.
	simulation.tick(static_cast<float>(fixed_dt));
}

void Game::processWorldClick()
{
	if (!pending_world_click)
		return;
	pending_world_click = false;
	if (ui.isBuildMode())
	{
		// P07: a click places the selected building at the ghost (corridors are dragged).
		const BuildMenuItem* item = ui.getSelectedBuildItem();
		if (!item)
			ui.showMessage("Select a building in the build panel");
		else if (!isCorridorSelected() && ghost_visible)
			queueCommand(GameCommand::placeBuilding(item->type, ghost_origin, ui.getGhostQuarterTurns()));
		else if (!isCorridorSelected())
			ui.showMessage("Point at the ground to place the " + item->label);   // P10: never a silent refusal
		return;
	}
	// The nearest hit wins; a colonist standing in front of a building or a deposit is
	// preferred on a tie, then a building (a mine blueprint over its deposit).
	const picking::Ray ray = makePointerRay(pending_click_position.x, pending_click_position.y);
	ColonistId colonist_id = INVALID_COLONIST;
	BuildingId building_id = INVALID_BUILDING;
	int deposit_index = ColonyUI::no_deposit;
	float colonist_distance = 0.0f, building_distance = 0.0f, deposit_distance = 0.0f;
	const bool hit_colonist = colony_world.pickColonist(ray, colonist_id, colonist_distance);
	const bool hit_building = colony_world.pickBuilding(ray, building_id, building_distance);
	const bool hit_deposit = colony_world.pickDeposit(ray, deposit_index, deposit_distance);
	if (hit_colonist && (!hit_building || colonist_distance <= building_distance) &&
		(!hit_deposit || colonist_distance <= deposit_distance))
		ui.select(colonist_id);
	else if (hit_building && (!hit_deposit || building_distance <= deposit_distance))
		ui.selectBuilding(building_id);
	else if (hit_deposit)
		ui.selectDeposit(deposit_index);
	else
		ui.clearSelection();
}

void Game::buildMenuFromDefinitions()
{
	// Base tab: the Exit Door, the Corridor and the domes; Exterior tab: everything else.
	std::vector<BuildMenuItem> items;
	auto add = [&items](const BuildingDefinition& def) {
		BuildMenuItem item;
		item.type = def.type;
		item.label = def.label;
		item.tab = def.zone == BuildingZone::Exterior ? ColonyUI::exterior_tab : ColonyUI::base_tab;
		for (std::size_t i = 0; i < resource_type_count; ++i)
		{
			const ResourceType type = static_cast<ResourceType>(i);
			if (def.cost[type] > 0)
				item.cost += (item.cost.empty() ? "" : " ") + std::to_string(def.cost[type]) + " " + BuildingCatalog::resourceLabel(type);
		}
		items.push_back(item);
	};
	const std::vector<BuildingDefinition>& definitions_list = definitions.buildings.getDefinitions();
	for (const PlacementKind kind : { PlacementKind::Airlock, PlacementKind::Corridor })
		for (const BuildingDefinition& def : definitions_list)
			if (def.placement == kind)
				add(def);
	for (const BuildingDefinition& def : definitions_list)
		if (def.placement == PlacementKind::Footprint)
			add(def);
	ui.setBuildMenu(items);
}

bool Game::isCorridorSelected() const
{
	const BuildMenuItem* item = ui.getSelectedBuildItem();
	const BuildingDefinition* def = item ? simulation.findDefinition(item->type) : nullptr;
	return def && def->placement == PlacementKind::Corridor;
}

bool Game::pointerCell(float x, float y, Cell& out_cell) const
{
	Vector3 point;
	return colony_world.pickGround(makePointerRay(x, y), point) && simulation.getGrid().worldToCell(point.x, point.z, out_cell);
}

void Game::updatePlacementGhost()
{
	// P07 preview: the same validation as the build order (validateConstruction for a
	// building, previewCorridorStrip for a dragged corridor), so preview and commit agree.
	ghost_visible = false;
	ghost_valid = false;
	PlacementPreview preview;
	const Vector2 pointer = Input::mouse_position;
	const BuildMenuItem* item = ui.getSelectedBuildItem();
	Cell cursor;
	const bool has_cursor = ui.isBuildMode() && item && (corridor_dragging || !ui.isPointerOverUi(pointer.x, pointer.y)) &&
		pointerCell(pointer.x, pointer.y, cursor);
	if (!ui.isBuildMode())
		corridor_dragging = corridor_release_pending = false;

	if (has_cursor && isCorridorSelected())
	{
		// Before the press: the 2-cell row under the cursor; while dragging: the whole strip.
		const Cell start = corridor_dragging ? corridor_drag_start : cursor;
		const bool along_x = ui.isCorridorAlongX();
		const int side = ui.getCorridorSide();
		const CorridorStripPreview strip = simulation.previewCorridorStrip(start, cursor, along_x, side);
		for (std::size_t i = 0; i < strip.cells.size(); ++i)
			(strip.results[i].valid ? preview.valid_cells : preview.invalid_cells).push_back(strip.cells[i]);
		preview.new_corridor_cells = strip.valid_cells;
		preview.visible = true;
		ghost_visible = true;
		ghost_cell = cursor;
		ghost_valid = strip.valid;
		ghost_status = corridor_dragging ? strip.reason : "press and drag from the base: " + strip.reason;
		if (corridor_release_pending)
			queueCommand(GameCommand::placeCorridorStrip(start, cursor, along_x, side));
	}
	else if (has_cursor)
	{
		const BuildingDefinition* def = simulation.findDefinition(item->type);
		if (def)
		{
			const int q = ui.getGhostQuarterTurns();
			int width = 0, height = 0;
			footprint::rotatedSize(def->footprint_width, def->footprint_height, q, width, height);
			ghost_origin = Cell{ cursor.x - (width - 1) / 2, cursor.z - (height - 1) / 2 };
			const PlacementResult placement = simulation.validateConstruction(item->type, ghost_origin, q);
			preview.visible = true;
			(placement.valid ? preview.valid_cells : preview.invalid_cells) = placement.footprint_cells;
			preview.access_cells = placement.access_cells;
			preview.show_arrow = true;
			preview.arrow_cell = cursor;
			preview.quarter_turns = q;
			ghost_visible = true;
			ghost_cell = cursor;
			ghost_valid = placement.valid;
			ghost_status = placement.reason;
		}
	}
	if (corridor_release_pending && !has_cursor)
		ui.showMessage("Release the corridor drag over the ground");
	if (corridor_release_pending)
		corridor_dragging = corridor_release_pending = false;
	colony_world.setPlacementPreview(preview);
}

void Game::queueCommand(const GameCommand& command)
{
	command_queue.push_back(command);
}

void Game::applyQueuedCommands()
{
	// FIFO against the state left by the previous command; applied even while paused.
	std::vector<GameCommand> pending;
	pending.swap(command_queue);
	for (const GameCommand& command : pending)
	{
		const CommandResult result = simulation.apply(command);
		ui.showMessage(result.detail);
		std::cout << (result.accepted ? " + " : " - ") << result.detail << std::endl;
		// P11 action sounds: refused orders, blueprints placed, a rocket landing.
		if (!result.accepted)
			playSound("refused");
		else if (command.kind == CommandKind::PlaceBuilding || command.kind == CommandKind::PlaceCorridorStrip)
			playSound("build");
		else if (command.kind == CommandKind::CallRocket)
			tutorial.notify(TutorialEvent::RocketCalled);   // the engines were heard on the way down
		else if (command.kind == CommandKind::GodFillPopulation || command.kind == CommandKind::GodWin)
			playSound("rocket");
	}
}

// ---------------------------------------------------------------------------- speed, cancel, actions

void Game::setSpeedLevel(int level)
{
	speed_level = std::clamp(level, 0, max_speed_level);
	if (speed_level > 0)
		resume_speed_level = speed_level;
	simulation_clock.setPaused(speed_level == 0);
	simulation_clock.setTimeScale(static_cast<double>(std::max(speed_level, 1)));
}

void Game::togglePause()
{
	setSpeedLevel(speed_level == 0 ? resume_speed_level : 0);
}

void Game::cancelCurrent(bool from_escape)
{
	// A corridor drag in progress is cancelled first (nothing is placed or paid).
	if (corridor_dragging)
	{
		corridor_dragging = corridor_release_pending = false;
		ui.showMessage("Corridor cancelled");
		return;
	}
	// Then the innermost open thing (help, pause menu, build mode, popup). Escape with
	// nothing open opens the pause menu (P10); a right click never does.
	const ColonyUI::CancelResult result = ui.cancel();
	if (result == ColonyUI::CancelResult::Nothing && from_escape && ui.getScreen() == UiScreen::Playing)
		ui.openPauseMenu();
}

void Game::restartGame()
{
	// Plan P10 items 7-8: everything that belongs to one play session is reset together.
	// Queued orders and pointer state belong to the old session and are dropped.
	command_queue.clear();
	rocket_flight.reset();   // its views go with clearSimulationViews() below
	rocket_crew = RocketCrew();
	stopRocketSound();
	pending_world_click = false;
	world_press_active = false;
	middle_dragging = false;
	pending_zoom_notches = 0.0f;
	corridor_dragging = corridor_release_pending = false;
	ghost_visible = false;
	ghost_valid = false;
	ghost_status.clear();
	outcome_announced = false;
	last_living = -1;
	// Timing: accumulator, step count, pause and speed.
	simulation_clock.reset();
	speed_level = 1;
	resume_speed_level = 1;
	setSpeedLevel(1);
	// UI: selection, build mode, menus, outcome panel and message.
	ui.resetForRestart();
	// Views of the old colonists and buildings; the static scene and every loaded mesh,
	// shader and material stay (no reload).
	colony_world.clearSimulationViews();
	colony_world.setSelectedColonist(INVALID_COLONIST);
	colony_world.setSelectedBuilding(INVALID_BUILDING);
	colony_world.setSelectedDeposit(ColonyUI::no_deposit);
	colony_world.setPlacementPreview(PlacementPreview());
	// The simulation from the same scenario: colonists, reservations, routes, inventory,
	// buildings, the Ark, dev tools and the outcome all start again.
	std::string error;
	if (!simulation.initialize(start_scenario, definitions, error))
		throw std::runtime_error("restart: " + error);   // the same data loaded at startup
	colony_world.syncVisuals(simulation, 0.0f);
	frameInitialView();
	std::cout << " + Restart: " << simulation.getColonists().size() << " colonists, "
		<< simulation.getBuildings().size() << " buildings" << std::endl;
}

void Game::handleUiAction(UiAction action)
{
	if (action != UiAction::None)
		playSound("ui_click");
	switch (action)
	{
	case UiAction::TogglePause: togglePause(); break;
	case UiAction::SlowDown: setSpeedLevel(speed_level - 1); break;
	case UiAction::SpeedUp: setSpeedLevel(speed_level + 1); break;
	case UiAction::ToggleOverlay: colony_world.setDebugOverlayVisible(!colony_world.isDebugOverlayVisible()); break;
	case UiAction::ToggleBuilding:    // P08 building popup: switch on/off through the command queue
		if (const BuildingRecord* building = simulation.findBuilding(ui.getSelectedBuilding()))
			queueCommand(GameCommand::setBuildingEnabled(building->id, !building->enabled));
		break;
	case UiAction::CallRocket:        // P09 Landing Pad popup: choose the crew first
		openCrewPanelFromSelection();
		break;
	case UiAction::LaunchRocket:      // crew panel: one launch = one queued command = one batch
		// The player sets every role; the roles must add up to the batch.
		if (!ui.isCrewComplete())
		{
			ui.showMessage("The crew must have a total of " + std::to_string(ui.getCrewBatch()) + " colonists (now " +
				std::to_string(ui.getRocketCrew().total()) + ")");
			playSound("refused");
			break;
		}
		callRocketFromSelection(ui.getRocketCrew());
		break;
	// P10 screens and menus (ColonyUI already switched its screen where it owns it).
	case UiAction::StartGame:
		tutorial.stop();
		ui.showMessage("Build an Exit Door, power and life support before the suits run out. Help: Esc > Help", 6.0f);
		break;
	case UiAction::StartTutorial:   // ColonyUI already switched to Playing; the colony is the fresh title one
		tutorial.start();
		ui.showMessage("Tutorial: follow the steps on the left. It moves on as you play.", 5.0f);
		break;
	case UiAction::TutorialNext:
		tutorial.skipStep();
		break;
	case UiAction::TutorialEnd:
		tutorial.stop();
		ui.showMessage("Tutorial ended. The rules are in Esc > Help.");
		break;
	case UiAction::RestartGame:
		restartGame();
		if (tutorial.isActive())
			tutorial.start();   // a restarted tutorial game starts the tutorial again
		ui.showMessage("Restarted");
		break;
	case UiAction::OpenMainMenu:
		tutorial.stop();
		restartGame();
		ui.showTitle();
		break;
	case UiAction::QuitGame:
		must_exit = true;
		break;
	case UiAction::ShowHelp:
	case UiAction::CloseHelp:
	case UiAction::ResumeGame:
		break;
	case UiAction::SelectOccupant:    // P05B dome popup: open the clicked occupant's popup
		if (ui.getClickedOccupant() != INVALID_COLONIST)
			ui.select(ui.getClickedOccupant());
		break;
	case UiAction::SelectBuildTab:
	{
		// A new tab selects its first item unless the selection is already on it.
		const BuildMenuItem* item = ui.getSelectedBuildItem();
		const std::vector<int> visible = ui.getVisibleBuildItems();
		if ((!item || item->tab != ui.getBuildTab()) && !visible.empty())
			ui.selectBuildItem(visible.front());
		break;
	}
	case UiAction::SelectBuildItem:
		if (const BuildMenuItem* item = ui.getSelectedBuildItem())
			ui.showMessage(item->label + " (" + item->cost + "): " +
				(isCorridorSelected() ? "press and drag from the base, R flips the second lane" : "click to place, R rotates"));
		break;
	case UiAction::ToggleBuildMode:   // ColonyUI already switched the mode
	case UiAction::CloseSelection:    // ColonyUI already cleared the selection
	case UiAction::None:
		break;
	}
}

const BuildingRecord* Game::selectedLandingPad() const
{
	const BuildingRecord* building = simulation.findBuilding(ui.getSelectedBuilding());
	return building && building->type == BuildingType::LandingPad && building->isComplete() ? building : nullptr;
}

void Game::openCrewPanelFromSelection()
{
	// Plan P09 item 1: the button and the L key (GDD shortcut) open the crew panel once per
	// press; selecting the pad never does, and key repeats are ignored in onKeyDown.
	const BuildingRecord* pad = selectedLandingPad();
	if (!pad)
	{
		ui.showMessage("Select a completed Landing Pad, then press L (or its Call rocket button)");
		playSound("refused");
		return;
	}
	if (rocket_flight.isActive())
	{
		ui.showMessage("The shuttle is already on its way: wait until it has left the pad");
		playSound("refused");
		return;
	}
	// A call the simulation would refuse now (no power, no Exit Door, no passengers, no
	// room around the pad...) is sent at once, so the player hears and reads why.
	const int batch = simulation.nextRocketBatch();
	if (batch <= 0 || !simulation.rocketCallProblem(*pad).empty() ||
		static_cast<int>(simulation.arrivalCells(*pad, batch).size()) < batch)
	{
		queueCommand(GameCommand::callRocket(pad->id));
		return;
	}
	ui.openCrewPanel(batch);
}

void Game::callRocketFromSelection(const RocketCrew& crew)
{
	ui.closeCrewPanel();
	const BuildingRecord* pad = selectedLandingPad();
	if (!pad)
	{
		ui.showMessage("Select a completed Landing Pad, then press L (or its Call rocket button)");
		playSound("refused");
		return;
	}
	if (rocket_flight.isActive())
	{
		ui.showMessage("The shuttle is already on its way: wait until it has left the pad");
		playSound("refused");
		return;
	}
	// A call the simulation would refuse now (no power, no Exit Door, no room around the
	// pad...) is sent at once, so the player hears and reads why. An accepted one sends the
	// shuttle down first: the colonists arrive when it touches the deck.
	const int batch = simulation.nextRocketBatch();
	if (!simulation.rocketCallProblem(*pad).empty() ||
		static_cast<int>(simulation.arrivalCells(*pad, batch).size()) < batch)
	{
		queueCommand(GameCommand::callRocket(pad->id, crew));
		return;
	}
	rocket_crew = crew;
	Vector3 centre;
	for (Cell cell : pad->footprint_cells)
		centre = centre + simulation.getGrid().cellCenter(cell);
	centre = centre * (1.0f / static_cast<float>(std::max<std::size_t>(pad->footprint_cells.size(), 1)));
	centre.y = 0.0f;
	rocket_flight.start(pad->id, centre);
	ui.showMessage("Shuttle from the Ark on approach: " + std::to_string(batch) + " colonists aboard");
}

void Game::updateRocketFlight(float game_dt)
{
	const BuildingId pad = rocket_flight.getPad();
	if (rocket_flight.advance(game_dt) && simulation.findBuilding(pad))
		queueCommand(GameCommand::callRocket(pad, rocket_crew));   // touchdown: the batch lands now
}

void Game::updateRocketSound(float real_dt, bool silenced)
{
	constexpr float max_volume = 0.85f;
	constexpr float rise_rate = 5.0f;   // 1/s: how fast the volume follows a louder target
	constexpr float fall_rate = 2.0f;   // 1/s: slower when it gets quieter (no abrupt cut)
	constexpr float engine_sample_rate = 22050.0f;   // tools/generate_sounds.py RATE
	const rocket_landing::Pose pose = rocket_flight.pose();
	const float target = silenced ? 0.0f : max_volume * rocket_landing::engineVolume(pose);

	if (target > 0.0f && !rocket_engine_channel)
	{
		rocket_engine_volume = 0.0f;
		rocket_engine_channel = Audio::Play("data/audio/rocket_engine.wav", 0.0f, BASS_SAMPLE_LOOP);
	}
	if (!rocket_engine_channel)
		return;
	const float rate = target > rocket_engine_volume ? rise_rate : fall_rate;
	rocket_engine_volume += (target - rocket_engine_volume) * (1.0f - std::exp(-rate * std::max(real_dt, 0.0f)));
	Audio::ChangeVolume(rocket_engine_channel, rocket_engine_volume);
	BASS_ChannelSetAttribute(rocket_engine_channel, BASS_ATTRIB_FREQ, engine_sample_rate * rocket_landing::enginePitch(pose));
	// Once the flight is over (or the engines are off on the pad) and the roar has faded out.
	if (target <= 0.0f && rocket_engine_volume < 0.003f && !silenced)
		stopRocketSound();
}

void Game::stopRocketSound()
{
	if (rocket_engine_channel)
		Audio::Stop(rocket_engine_channel);
	rocket_engine_channel = 0;
	rocket_engine_volume = 0.0f;
}

void Game::playSound(const char* name)
{
	// Silent when there is no audio device or the file is missing (plan P11 item 7).
	Audio::Play(std::string("data/audio/") + name + ".wav", 0.6f);
}

void Game::showLoading(const std::string& step)
{
	// Drawn before the first real frame, while the data and models load (plan P11 item 6).
	int drawable_width = window_width, drawable_height = window_height;
	SDL_GL_GetDrawableSize(window, &drawable_width, &drawable_height);
	glViewport(0, 0, std::max(drawable_width, 1), std::max(drawable_height, 1));
	glClearColor(0.05f, 0.04f, 0.05f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	// drawText reads the window size through Game::instance, which is set only once the
	// game has loaded; point it here for these frames and restore it.
	Game* previous = instance;
	instance = this;
	const float title_scale = 5.0f, text_scale = 2.0f;
	const std::string title = "ARKFALL";
	drawText((window_width - measureTextWidth(title, title_scale)) * 0.5f, window_height * 0.5f - 60.0f, title,
		Vector3(1.0f, 0.72f, 0.35f), title_scale);
	drawText((window_width - measureTextWidth(step, text_scale)) * 0.5f, window_height * 0.5f + 10.0f, step,
		Vector3(0.85f, 0.87f, 0.9f), text_scale);
	instance = previous;
	SDL_GL_SwapWindow(window);
	SDL_PumpEvents();
}

ColonistId Game::getDebugColonist() const
{
	if (ui.getSelectedColonist() != INVALID_COLONIST)
		return ui.getSelectedColonist();
	const ScenarioDefinition& scenario = simulation.getScenario();
	if (scenario.debug_route)
		return scenario.debug_route->colonist_id;
	return simulation.getColonists().empty() ? INVALID_COLONIST : simulation.getColonists().front().id;
}

void Game::updateTutorial(float real_dt)
{
	// Extra: the tutorial panel follows what the player does. Actions count only while
	// playing (not behind the menus); the colony's buildings are read from the simulation.
	ui.setTutorialVisible(tutorial.isActive(), tutorial.isActive() && tutorial.isFinalStep());
	if (!tutorial.isActive() || ui.isModal())
		return;
	if (ui.getSelectedColonist() != INVALID_COLONIST)
		tutorial.notify(TutorialEvent::ColonistSelected);
	if (ui.isBuildMode())
		tutorial.notify(TutorialEvent::BuildMenuOpened);
	if (tutorial.update(simulation, real_dt) > 0)
		playSound("ui_click");
	ui.setTutorialVisible(true, tutorial.isFinalStep());
	// A new step opens the build-panel tab of the building it asks for (highlighted there).
	if (tutorial.takeStepChanged() && tutorial.getStep().has_building)
		for (const BuildMenuItem& item : ui.getBuildMenu())
			if (item.type == tutorial.getStep().building)
			{
				ui.setBuildTab(item.tab);
				break;
			}
}

HudInfo Game::makeHudInfo() const
{
	HudInfo hud;
	hud.real_time = time;
	if (tutorial.isActive())
	{
		const TutorialStep& step = tutorial.getStep();
		hud.tutorial_active = true;
		hud.tutorial_step = tutorial.getStepIndex();
		hud.tutorial_steps = Tutorial::getStepCount();
		hud.tutorial_title = step.title;
		hud.tutorial_text = step.text;
		hud.tutorial_progress = tutorial.getProgress(simulation);
		if (tutorial.getRecentlyCompletedSeconds() > 0.0f)
			hud.tutorial_done = tutorial.getRecentlyCompleted();
		hud.tutorial_has_building = step.has_building;
		hud.tutorial_building = step.building;
		hud.tutorial_highlight_build = step.highlight_build_button;
	}
	hud.simulation_seconds = simulation.getSimulationTime();
	hud.paused = speed_level == 0;
	hud.speed_level = std::max(speed_level, 1);
	for (const ColonistRecord& colonist : simulation.getColonists())
		hud.colonists_alive += colonist.state != ColonistState::Dead ? 1 : 0;
	hud.has_door = simulation.getGrid().getDoorCount() > 0;
	hud.door_open = hud.has_door && simulation.getGrid().isDoorOpen(0);
	hud.fps = fps;
	hud.max_fps = max_fps;
	hud.drawn_views = colony_world.getDrawnViewCount();
	hud.culled_views = colony_world.getCulledViewCount();
	hud.debug_overlay = colony_world.isDebugOverlayVisible();
	hud.edge_scroll = edge_scroll_enabled;
	hud.navigation_revision = simulation.getGrid().getRevision();
	if (hud.debug_overlay)
		hud.gpu_stats = getGPUStats();
	hud.ghost_visible = ghost_visible;
	hud.ghost_cell = ghost_cell;
	hud.ghost_inside = ghost_visible && simulation.getGrid().getZone(ghost_cell) == Zone::Inside;
	hud.ghost_valid = ghost_valid;
	hud.ghost_status = ghost_status;
	return hud;
}

// ---------------------------------------------------------------------------- render

//what to do when the image has to be draw
void Game::render(void)
{
	// Set the clear color (the background color)
	glClearColor(0.0, 0.0, 0.0, 1.0);

	// Clear the window and the depth buffer
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

	// Set the camera as default
	camera->enable();

	// Set flags
	glDisable(GL_BLEND);
	glEnable(GL_DEPTH_TEST);
	glDisable(GL_CULL_FACE);

	// Theory 10: sky first (no depth), then the terrain, then the colony on top of it.
	terrain.renderSky(camera);
	terrain.renderTerrain(camera);

	const long draw_calls_before_scene = Mesh::num_meshes_rendered;
	colony_world.render(camera);
#ifndef NDEBUG
	if (!scene_stats_logged)
	{
		std::cout << " + Static scene: " << colony_world.getInstanceCount() << " instances, "
			<< colony_world.getStaticViewCount() << " asset/material groups ("
			<< colony_world.getInstancedViewCount() << " instanced); frame scene draw calls="
			<< (Mesh::num_meshes_rendered - draw_calls_before_scene) << std::endl;
		scene_stats_logged = true;
	}
#endif

	// HUD after the 3D scene.
	ui_renderer->render(ui, simulation, makeHudInfo());

	// Swap between front buffer and back buffer
	SDL_GL_SwapWindow(this->window);
}

// ---------------------------------------------------------------------------- events

//Keyboard event handler (sync input)
void Game::onKeyDown(SDL_KeyboardEvent event)
{
	if (event.repeat)
		return; // toggles react once per press
	// P10: on the title, help and pause screens only Escape works (back / resume); Enter
	// starts the game from the title.
	if (ui.isModal())
	{
		if (event.keysym.sym == SDLK_ESCAPE)
			cancelCurrent(true);
		else if (ui.getScreen() == UiScreen::Title && (event.keysym.sym == SDLK_RETURN || event.keysym.sym == SDLK_KP_ENTER))
		{
			ui.resetForRestart();
			handleUiAction(UiAction::StartGame);
		}
		return;
	}
	switch (event.keysym.sym)
	{
	case SDLK_ESCAPE: cancelCurrent(true); break; // cancel/close; with nothing open: pause menu (P10)
	case SDLK_b: ui.setBuildMode(!ui.isBuildMode()); break;
	case SDLK_r:
		if (ui.isBuildMode())
		{
			// Buildings: R rotates 90 deg. Corridors: R switches horizontal / vertical (lanes
			// one above the other or left and right); Shift+R flips the second lane's side.
			if (isCorridorSelected() && (event.keysym.mod & KMOD_SHIFT))
				ui.flipCorridorSide();
			else
				ui.rotateGhost();
		}
		break;
	case SDLK_l:   // P09: GDD shortcut, Landing Pad selected: opens the crew panel, then launches
		if (ui.isCrewPanelOpen())
			handleUiAction(UiAction::LaunchRocket);
		else
			openCrewPanelFromSelection();
		break;
	case SDLK_RETURN: case SDLK_KP_ENTER:
		if (ui.isCrewPanelOpen())
			handleUiAction(UiAction::LaunchRocket);
		break;
		// God Mode (presentation tool, every build): G toggles it; while on, building is free
		// and instant, H adds colonists up to the victory population and V wins at once.
	case SDLK_g: queueCommand(GameCommand::setGodMode(!simulation.hasGodMode())); break;
	case SDLK_h: queueCommand(GameCommand::godFillPopulation()); break;
	case SDLK_v: queueCommand(GameCommand::godWin()); break;
	case SDLK_SPACE: togglePause(); break;
	case SDLK_MINUS: case SDLK_KP_MINUS: setSpeedLevel(speed_level - 1); break;
	case SDLK_PLUS: case SDLK_EQUALS: case SDLK_KP_PLUS: setSpeedLevel(speed_level + 1); break;
		// P03 navigation debug keys (the GDD controls leave F3-F8 free); gameplay
		// changes go through the command queue like any player order.
		// P11: the P03 navigation debug keys exist only in Debug builds. (The old F1/F2 dev
		// tools were replaced by God Mode, G.)
	case SDLK_F3: handleUiAction(UiAction::ToggleOverlay); break;
#ifndef NDEBUG
	case SDLK_F4: queueCommand(GameCommand::placeDebugObstacleAhead(getDebugColonist())); break;
	case SDLK_F6: queueCommand(GameCommand::clearDebugObstacles()); break;
	case SDLK_F7:
		if (simulation.getGrid().getDoorCount() > 0)
			queueCommand(GameCommand::setDoorOpen(0, !simulation.getGrid().isDoorOpen(0)));
		break;
#endif
	case SDLK_F8:
		edge_scroll_enabled = !edge_scroll_enabled;
		ui.showMessage(edge_scroll_enabled ? "Edge scrolling on" : "Edge scrolling off");
		break;
#ifndef NDEBUG
	case SDLK_F5: Shader::ReloadAll(); break;
#endif
	}
}

void Game::onKeyUp(SDL_KeyboardEvent event)
{

}

void Game::onMouseButtonDown(SDL_MouseButtonEvent event)
{
	const float x = static_cast<float>(event.x);
	const float y = static_cast<float>(event.y);
	if (event.button == SDL_BUTTON_LEFT)
	{
		const UiPointerResult result = ui.handlePointer(PointerEvent{ PointerType::Down, PointerButton::Left, x, y });
		handleUiAction(result.action);
		world_press_active = !result.consumed;
		world_press_position.set(x, y);
		// P07: in build mode a press on the ground starts a corridor drag.
		Cell cell;
		if (world_press_active && ui.isBuildMode() && isCorridorSelected() && pointerCell(x, y, cell))
		{
			corridor_dragging = true;
			corridor_release_pending = false;
			corridor_drag_start = cell;
		}
	}
	else if (event.button == SDL_BUTTON_MIDDLE)
	{
		// Middle-drag rotates the camera, unless the press starts on the UI.
		middle_dragging = !ui.handlePointer(PointerEvent{ PointerType::Down, PointerButton::Middle, x, y }).consumed;
	}
	else if (event.button == SDL_BUTTON_RIGHT)
	{
		// GDD 3.3: right click cancels construction or closes an open menu.
		ui.handlePointer(PointerEvent{ PointerType::Down, PointerButton::Right, x, y });
		cancelCurrent(false);
	}
}

void Game::onMouseButtonUp(SDL_MouseButtonEvent event)
{
	const float x = static_cast<float>(event.x);
	const float y = static_cast<float>(event.y);
	if (event.button == SDL_BUTTON_LEFT)
	{
		const UiPointerResult result = ui.handlePointer(PointerEvent{ PointerType::Up, PointerButton::Left, x, y });
		handleUiAction(result.action);
		if (corridor_dragging)
		{
			corridor_release_pending = true; // placed in update() with this frame's cursor cell
			world_press_active = false;
			return;
		}
		const float dx = x - world_press_position.x;
		const float dy = y - world_press_position.y;
		if (world_press_active && !result.consumed && dx * dx + dy * dy <= click_slop_pixels * click_slop_pixels)
		{
			pending_world_click = true; // resolved in update() after the camera moves
			pending_click_position.set(x, y);
		}
		world_press_active = false;
	}
	else if (event.button == SDL_BUTTON_MIDDLE)
	{
		middle_dragging = false;
	}
}

void Game::onMouseWheel(SDL_MouseWheelEvent event)
{
	if (event.y == 0)
		return;
	if (ui.isPointerOverUi(Input::mouse_position.x, Input::mouse_position.y))
		return;
	pending_zoom_notches += static_cast<float>(event.direction == SDL_MOUSEWHEEL_FLIPPED ? -event.y : event.y);
}

void Game::onGamepadButtonDown(SDL_JoyButtonEvent event)
{

}

void Game::onGamepadButtonUp(SDL_JoyButtonEvent event)
{

}

void Game::onResize(int width, int height)
{
	std::cout << "window resized: " << width << "," << height << std::endl;
	updateViewport(width, height);
}

void Game::setMouseLocked(bool must_lock)
{
	// Kept for the framework interface. ARKFALL needs a free cursor for selection and
	// the UI, so locking is refused (plan P04).
	(void)must_lock;
	mouse_locked = false;
	SDL_ShowCursor(SDL_ENABLE);
	SDL_SetRelativeMouseMode(SDL_FALSE);
}