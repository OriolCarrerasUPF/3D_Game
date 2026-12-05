// P09 arrivals and outcomes (headless): the Ark fields of scenario.json, the name pool,
// Landing Pad calls (one batch per call, landing cells, atomic passenger accounting, the
// final partial batch, refusals that change nothing), arrivals joining the colony,
// defeat, victory in both orders, the frozen simulation after an outcome and the
// "Call rocket" button. Most cases use data/arkfall/dev/arrivals.json: the dev economy
// base (16 colonists) with a powered Landing Pad at (14, 34) and 84 passengers aboard,
// so 16 + 84 = 100 colonists is exactly the victory population.

#include "test_harness.h"

#include "game/colony_simulation.h"
#include "game/colony_ui.h"

#include <algorithm>
#include <set>

namespace
{
	using json_data::Json;
	constexpr float dt = 1.0f / 30.0f;

	Json loadDoc(const char* path)
	{
		Json document;
		DataLoadError error;
		if (!json_data::loadJson(path, document, error))
			test::fail(__FILE__, __LINE__, error.describe());
		return document;
	}

	const GameDefinitions& shippedDefinitions()
	{
		static const GameDefinitions definitions = [] {
			GameDefinitions loaded;
			const ColonistCatalogLoadResult colonists = loaded.colonists.load("data/arkfall/colonists.json");
			if (!colonists)
				test::fail(__FILE__, __LINE__, colonists.error->describe());
			const BuildingCatalogLoadResult buildings = loaded.buildings.load("data/arkfall/buildings.json");
			if (!buildings)
				test::fail(__FILE__, __LINE__, buildings.error->describe());
			return loaded;
		}();
		return definitions;
	}

	bool start(ColonySimulation& simulation, const Json& document, std::string* error_out = nullptr)
	{
		const ScenarioLoadResult loaded = ScenarioLoader().parse(document, "scenario.json");
		if (!loaded)
		{
			test::fail(__FILE__, __LINE__, loaded.error->describe());
			return false;
		}
		std::string error;
		const bool ok = simulation.initialize(loaded.scenario, shippedDefinitions(), error);
		if (error_out)
			*error_out = error;
		else if (!ok)
			test::fail(__FILE__, __LINE__, error);
		return ok;
	}

	Json arrivalsDoc() { return loadDoc("data/arkfall/dev/arrivals.json"); }

	const BuildingRecord* first(const ColonySimulation& simulation, BuildingType type)
	{
		for (const BuildingRecord& building : simulation.getBuildings())
			if (building.type == type)
				return &building;
		return nullptr;
	}

	BuildingId padId(const ColonySimulation& simulation)
	{
		const BuildingRecord* pad = first(simulation, BuildingType::LandingPad);
		return pad ? pad->id : INVALID_BUILDING;
	}

	void run(ColonySimulation& simulation, float seconds)
	{
		const int steps = static_cast<int>(seconds / dt + 0.5f);
		for (int i = 0; i < steps; ++i)
			simulation.tick(dt);
	}

	bool contains(const std::vector<Cell>& cells, Cell cell)
	{
		return std::find(cells.begin(), cells.end(), cell) != cells.end();
	}

	std::vector<Cell> doorOuterCells(const ColonySimulation& simulation)
	{
		std::vector<Cell> cells;
		for (const BuildingRecord& building : simulation.getBuildings())
			if (building.isComplete() && building.door_index)
				for (const DoorPortal& crossing : building.crossings)
					cells.push_back(crossing.outside);
		return cells;
	}

	// The first origin (z, then x) where a building of `type` passes validatePlacement.
	bool findOrigin(const ColonySimulation& simulation, BuildingType type, Cell& out_origin)
	{
		for (int z = 0; z < simulation.getGrid().getHeight(); ++z)
			for (int x = 0; x < simulation.getGrid().getWidth(); ++x)
				if (simulation.validatePlacement(type, Cell{ x, z }, 0).valid)
				{
					out_origin = Cell{ x, z };
					return true;
				}
		return false;
	}

	std::string loadError(Json document)
	{
		const ScenarioLoadResult result = ScenarioLoader().parse(document, "scenario.json");
		return result ? std::string() : result.error->describe();
	}
}

TEST_CASE("outcome: the Ark fields of scenario.json are required and checked")
{
	const Json shipped = loadDoc("data/arkfall/scenario.json");
	const ScenarioLoadResult loaded = ScenarioLoader().parse(shipped, "scenario.json");
	CHECK(loaded);
	if (!loaded)
		return;
	// Plan C8: 188 passengers aboard, batches of 10 Engineers, 100 living colonists to win.
	CHECK_EQ(loaded.scenario.ark_passengers, 188);
	CHECK(loaded.scenario.arrival_default_job == Job::Engineer);
	CHECK_EQ(loaded.scenario.rocket_batch_size, 10);
	CHECK_EQ(loaded.scenario.victory_population, 100);
	CHECK_EQ(static_cast<int>(loaded.scenario.initial_colonists.size()) + loaded.scenario.ark_passengers, 198);

	for (const char* key : { "arkPassengers", "arrivalDefaultJob", "rocketBatchSize", "victoryPopulation" })
	{
		Json missing = shipped;
		missing.erase(key);
		const std::string error = loadError(missing);
		CHECK(error.find(key) != std::string::npos && error.find("required field is missing") != std::string::npos);
	}
	Json doc = shipped;
	doc["arkPassengers"] = -1;
	CHECK(loadError(doc).find("/arkPassengers") != std::string::npos);
	doc = shipped;
	doc["arrivalDefaultJob"] = "pilot";
	CHECK(loadError(doc).find("/arrivalDefaultJob") != std::string::npos);
	doc = shipped;
	doc["rocketBatchSize"] = 0;
	CHECK(loadError(doc).find("/rocketBatchSize") != std::string::npos);
	doc = shipped;
	doc["victoryPopulation"] = 0;
	CHECK(loadError(doc).find("/victoryPopulation") != std::string::npos);
	doc = shipped;
	doc["arrivalDefaultJob"] = "farmer";
	const ScenarioLoadResult farmers = ScenarioLoader().parse(doc, "scenario.json");
	CHECK(farmers && farmers.scenario.arrival_default_job == Job::Farmer);
}

TEST_CASE("outcome: the name pool must cover the initial colonists and every passenger")
{
	CHECK(shippedDefinitions().colonists.getNames().size() >= 200u);
	ColonySimulation shipped;
	CHECK(start(shipped, loadDoc("data/arkfall/scenario.json")));
	CHECK_EQ(shipped.getArkPassengers(), 188);

	// 10 colonists + 191 passengers is one more than the 200 names: refused at start, nothing is left half built.
	Json doc = loadDoc("data/arkfall/scenario.json");
	doc["arkPassengers"] = 191;
	ColonySimulation too_many;
	std::string error;
	CHECK(!start(too_many, doc, &error));
	CHECK(error.find("name pool") != std::string::npos && error.find("191 Ark passengers") != std::string::npos);
	CHECK(!too_many.isInitialized());
}

TEST_CASE("outcome: one call lands exactly one batch around the Landing Pad")
{
	ColonySimulation simulation;
	if (!start(simulation, arrivalsDoc()))
		return;
	simulation.tick(dt);   // the first utility snapshot powers the pad
	const BuildingRecord* pad = first(simulation, BuildingType::LandingPad);
	CHECK(pad != nullptr);
	if (!pad)
		return;
	CHECK(pad->powered);
	CHECK_EQ(simulation.rocketCallProblem(*pad), std::string());
	CHECK_EQ(simulation.nextRocketBatch(), 10);
	CHECK(pad->status_text.find("next call brings 10 colonists") != std::string::npos);
	const std::size_t before = simulation.getColonists().size();

	const CommandResult result = simulation.apply(GameCommand::callRocket(pad->id));
	CHECK(result.accepted);
	CHECK_EQ(result.code, std::string("ok"));
	CHECK_EQ(result.colonists.size(), 10u);
	CHECK_EQ(simulation.getColonists().size(), before + 10);
	CHECK_EQ(simulation.countLiving(), 26);
	CHECK_EQ(simulation.getArkPassengers(), 74);

	// Next IDs and the next names of the pool, full needs, the scenario's arrival job.
	const std::vector<std::string>& names = shippedDefinitions().colonists.getNames();
	const std::vector<Cell> doors = doorOuterCells(simulation);
	std::set<std::pair<int, int>> cells;
	for (std::size_t i = 0; i < result.colonists.size(); ++i)
	{
		const ColonistRecord* arrival = simulation.findColonist(result.colonists[i]);
		CHECK(arrival != nullptr);
		if (!arrival)
			continue;
		CHECK_EQ(arrival->id, static_cast<ColonistId>(17 + i));
		CHECK_EQ(arrival->name, names[16 + i]);
		CHECK(arrival->job == Job::Engineer);
		CHECK(arrival->state == ColonistState::Idle);
		CHECK_NEAR(arrival->needs.hunger, 100.0, 1e-6);
		CHECK_NEAR(arrival->needs.thirst, 100.0, 1e-6);
		CHECK_NEAR(arrival->needs.oxygen, 100.0, 1e-6);
		// Free outside cells: the pad's access cells first (24 around a 6 x 6 pad) ...
		const Cell cell = arrival->last_cell;
		CHECK(cells.insert({ cell.x, cell.z }).second);
		CHECK(contains(pad->access_cells, cell));
		CHECK(simulation.getGrid().isWalkable(cell));
		CHECK(simulation.getGrid().getZone(cell) == Zone::Outside);
		CHECK(simulation.buildingAt(cell) == nullptr);
		// ... each with a walking route to the outer cell of the Exit Door.
		Cell door;
		std::vector<Cell> path;
		CHECK(simulation.getGrid().findNearest(cell, doors, door, path));
	}

	// Repeated frames never repeat the call: only another command does.
	run(simulation, 10.0f);
	CHECK_EQ(simulation.getColonists().size(), before + 10);
	CHECK_EQ(simulation.getArkPassengers(), 74);
}

TEST_CASE("outcome: arrivals join the colony")
{
	ColonySimulation simulation;
	if (!start(simulation, arrivalsDoc()))
		return;
	simulation.tick(dt);
	const CommandResult result = simulation.apply(GameCommand::callRocket(padId(simulation)));
	CHECK(result.accepted);
	if (!result.accepted)
		return;
	std::vector<Cell> spawn;
	for (ColonistId id : result.colonists)
		spawn.push_back(simulation.findColonist(id)->last_cell);

	run(simulation, 60.0f);
	int moved = 0, indoors = 0;
	for (std::size_t i = 0; i < result.colonists.size(); ++i)
	{
		const ColonistRecord* arrival = simulation.findColonist(result.colonists[i]);
		CHECK(arrival && arrival->state != ColonistState::Dead);
		if (!arrival)
			continue;
		moved += arrival->last_cell != spawn[i] ? 1 : 0;
		indoors += simulation.getGrid().getZone(arrival->last_cell) == Zone::Inside ? 1 : 0;
	}
	// Normal simulation: idle Engineers walk through the Exit Door to wait inside the base.
	CHECK(moved >= 9);
	CHECK(indoors >= 5);
}

TEST_CASE("outcome: the last call brings the remaining passengers, then the Ark is empty")
{
	ColonySimulation simulation;
	if (!start(simulation, arrivalsDoc()))
		return;
	simulation.tick(dt);
	const BuildingId pad = padId(simulation);
	for (int call = 0; call < 8; ++call)
	{
		CHECK_EQ(simulation.nextRocketBatch(), 10);
		const CommandResult result = simulation.apply(GameCommand::callRocket(pad));
		CHECK(result.accepted);
		CHECK_EQ(result.colonists.size(), 10u);
	}
	CHECK_EQ(simulation.getArkPassengers(), 4);
	// The final partial batch is visible before the call ...
	CHECK_EQ(simulation.nextRocketBatch(), 4);
	const CommandResult last = simulation.apply(GameCommand::callRocket(pad));
	CHECK(last.accepted);
	CHECK_EQ(last.colonists.size(), 4u);
	CHECK_EQ(simulation.getArkPassengers(), 0);
	CHECK_EQ(simulation.countLiving(), 100);
	CHECK_EQ(simulation.getColonists().back().id, 100u);
	CHECK_EQ(simulation.getColonists().back().name, shippedDefinitions().colonists.getNames()[99]);
	// ... and then nothing more arrives. No Beacon: 100 colonists alone do not win.
	const CommandResult empty = simulation.apply(GameCommand::callRocket(pad));
	CHECK(!empty.accepted);
	CHECK_EQ(empty.code, std::string("no_passengers"));
	CHECK_EQ(simulation.nextRocketBatch(), 0);
	CHECK_EQ(simulation.countLiving(), 100);
	CHECK(!simulation.isGameOver());

	// Every landing cell was used once.
	std::set<std::pair<int, int>> cells;
	for (const ColonistRecord& colonist : simulation.getColonists())
		if (colonist.id > 16)
			CHECK(cells.insert({ colonist.last_cell.x, colonist.last_cell.z }).second);
}

TEST_CASE("outcome: refused calls change nothing")
{
	auto expectRefused = [](ColonySimulation& simulation, BuildingId id, const char* code) {
		const std::size_t colonists = simulation.getColonists().size();
		const int passengers = simulation.getArkPassengers();
		const CommandResult result = simulation.apply(GameCommand::callRocket(id));
		CHECK(!result.accepted);
		CHECK_EQ(result.code, std::string(code));
		CHECK(result.colonists.empty());
		CHECK_EQ(simulation.getColonists().size(), colonists);
		CHECK_EQ(simulation.getArkPassengers(), passengers);
	};

	ColonySimulation simulation;
	if (!start(simulation, arrivalsDoc()))
		return;
	simulation.tick(dt);
	expectRefused(simulation, 9999, "unknown_building");
	expectRefused(simulation, first(simulation, BuildingType::Storage)->id, "not_landing_pad");
	const BuildingId pad = padId(simulation);
	CHECK(simulation.apply(GameCommand::setBuildingEnabled(pad, false)).accepted);
	simulation.tick(dt);
	expectRefused(simulation, pad, "switched_off");
	CHECK(simulation.apply(GameCommand::setBuildingEnabled(pad, true)).accepted);
	simulation.tick(dt);
	CHECK(simulation.apply(GameCommand::callRocket(pad)).accepted);

	// No power: without the Solar Panels nothing is generated.
	Json dark = arrivalsDoc();
	Json kept = Json::array();
	for (const Json& building : dark["initialBuildings"])
		if (building["type"] != "solar_panel")
			kept.push_back(building);
	dark["initialBuildings"] = kept;
	ColonySimulation unpowered;
	if (start(unpowered, dark))
	{
		unpowered.tick(dt);
		expectRefused(unpowered, padId(unpowered), "no_power");
		CHECK(first(unpowered, BuildingType::LandingPad)->status_text.find("no power") != std::string::npos);
	}

	// Nobody aboard.
	Json empty = arrivalsDoc();
	empty["arkPassengers"] = 0;
	ColonySimulation no_passengers;
	if (start(no_passengers, empty))
	{
		no_passengers.tick(dt);
		expectRefused(no_passengers, padId(no_passengers), "no_passengers");
	}

	// A blueprint pad cannot be called (placed and paid, but not built yet).
	Json no_pad = arrivalsDoc();
	no_pad["initialBuildings"].erase(no_pad["initialBuildings"].size() - 1);
	ColonySimulation blueprint;
	if (start(blueprint, no_pad))
	{
		const CommandResult placed = blueprint.apply(GameCommand::placeBuilding(BuildingType::LandingPad, Cell{ 14, 34 }, 0));
		CHECK(placed.accepted && placed.buildings.size() == 1);
		if (placed.accepted)
			expectRefused(blueprint, placed.buildings.front(), "not_complete");
	}

	// No Exit Door: the arrivals would have no way into a base.
	Json no_door = loadDoc("data/arkfall/scenario.json");
	no_door["initialBuildings"] = Json::parse(R"([ { "type": "solar_panel", "origin": [40, 50], "quarterTurns": 0 },
		{ "type": "landing_pad", "origin": [14, 40], "quarterTurns": 0 } ])");
	ColonySimulation outside_only;
	if (start(outside_only, no_door))
	{
		outside_only.tick(dt);
		expectRefused(outside_only, padId(outside_only), "no_exit_door");
		CHECK(outside_only.rocketCallProblem(*first(outside_only, BuildingType::LandingPad)).find("Exit Door") != std::string::npos);
	}
}

TEST_CASE("outcome: deaths never refill the Ark")
{
	Json doc = loadDoc("data/arkfall/scenario.json");
	doc["initialColonists"][0]["needs"]["oxygen"] = 0.1;   // no base: the suit runs out at once
	ColonySimulation simulation;
	if (!start(simulation, doc))
		return;
	run(simulation, 2.0f);
	CHECK(simulation.findColonist(1)->state == ColonistState::Dead);
	CHECK_EQ(simulation.countLiving(), 9);
	CHECK_EQ(simulation.getArkPassengers(), 188);
	CHECK(!simulation.isGameOver());
}

TEST_CASE("outcome: defeat when the last colonist dies, then the colony is frozen")
{
	Json doc = loadDoc("data/arkfall/scenario.json");
	for (Json& colonist : doc["initialColonists"])
		colonist["needs"]["oxygen"] = 1.0;
	doc["initialColonists"][9]["needs"]["oxygen"] = 3.0;   // the last survivor lasts a little longer
	ColonySimulation simulation;
	if (!start(simulation, doc))
		return;
	// Outside without a base the suit drains at the colonists.json rate.
	const float drain = simulation.getNeedRules().oxygen_drain;
	CHECK(drain > 0.0f);
	if (!(drain > 0.0f))
		return;
	const float first_deaths = 1.0f / drain + 0.5f;   // everyone but the survivor
	const float last_death = 3.0f / drain;
	run(simulation, first_deaths);
	// Not over while one colonist lives.
	CHECK_EQ(simulation.countLiving(), 1);
	CHECK(simulation.getOutcome() == Outcome::Playing);
	run(simulation, last_death - first_deaths + 1.0f);
	CHECK(simulation.getOutcome() == Outcome::Defeat);
	CHECK_EQ(simulation.countLiving(), 0);
	CHECK(simulation.getOutcomeDetail().find("everyone") != std::string::npos);
	CHECK(simulation.getOutcomeTime() > first_deaths && simulation.getOutcomeTime() < last_death + 1.0);

	// The simulation stops: time, needs and the Ark no longer change; orders are refused.
	const double time = simulation.getSimulationTime();
	run(simulation, 5.0f);
	CHECK_NEAR(simulation.getSimulationTime(), time, 1e-9);
	const CommandResult refused = simulation.apply(GameCommand::setGodMode(true));
	CHECK(!refused.accepted);
	CHECK_EQ(refused.code, std::string("game_over"));
	CHECK(!simulation.hasGodMode());
	CHECK_EQ(simulation.getArkPassengers(), 188);
}

TEST_CASE("outcome: Beacon first, then the 100th colonist wins")
{
	// The Haven Beacon stands complete from the start; the population arrives later.
	Json doc = arrivalsDoc();
	ColonySimulation probe;
	if (!start(probe, doc))
		return;
	Cell origin;
	CHECK(findOrigin(probe, BuildingType::HavenBeacon, origin));
	doc["initialBuildings"].push_back(Json{ { "type", "haven_beacon" }, { "origin", Json::array({ origin.x, origin.z }) }, { "quarterTurns", 0 } });
	ColonySimulation simulation;
	if (!start(simulation, doc))
		return;
	simulation.tick(dt);
	CHECK(simulation.hasCompleteBeacon());
	CHECK(simulation.getOutcome() == Outcome::Playing);   // 16 colonists
	CHECK(first(simulation, BuildingType::HavenBeacon)->status_text.find("16/100") != std::string::npos);
	const BuildingId pad = padId(simulation);
	for (int call = 0; call < 8; ++call)
	{
		CHECK(simulation.apply(GameCommand::callRocket(pad)).accepted);
		CHECK(!simulation.isGameOver());
	}
	CHECK_EQ(simulation.countLiving(), 96);
	// The last batch (4) reaches 100: victory at once, without another tick.
	CHECK(simulation.apply(GameCommand::callRocket(pad)).accepted);
	CHECK(simulation.getOutcome() == Outcome::Victory);
	CHECK(simulation.getOutcomeDetail().find("100 living colonists") != std::string::npos);
	// Population is a condition, not a cost: everybody is still there.
	run(simulation, 5.0f);
	CHECK_EQ(simulation.countLiving(), 100);
	CHECK_EQ(simulation.getColonists().size(), 100u);
	CHECK(simulation.getOutcome() == Outcome::Victory);
	CHECK_EQ(simulation.apply(GameCommand::callRocket(pad)).code, std::string("game_over"));
}

TEST_CASE("outcome: 100 colonists first, then the completed Beacon wins")
{
	ColonySimulation simulation;
	// The Beacon's 300 Aurite is given at the start, so this is only about the order of the
	// conditions (its blueprint still takes 60 s to build).
	Json rich = arrivalsDoc();
	rich["initialInventory"]["aurite"] = 300;
	if (!start(simulation, rich))
		return;
	simulation.tick(dt);
	const BuildingId pad = padId(simulation);
	while (simulation.getArkPassengers() > 0)
		if (!simulation.apply(GameCommand::callRocket(pad)).accepted)
			break;
	CHECK_EQ(simulation.countLiving(), 100);
	run(simulation, 5.0f);
	CHECK(simulation.getOutcome() == Outcome::Playing);   // no Beacon yet

	Cell origin;
	bool placed = false;
	for (int z = 0; z < simulation.getGrid().getHeight() && !placed; ++z)
		for (int x = 0; x < simulation.getGrid().getWidth() && !placed; ++x)
			if (simulation.validateConstruction(BuildingType::HavenBeacon, Cell{ x, z }, 0).valid)
			{
				origin = Cell{ x, z };
				placed = simulation.apply(GameCommand::placeBuilding(BuildingType::HavenBeacon, origin, 0)).accepted;
			}
	CHECK(placed);
	if (!placed)
		return;
	const BuildingRecord* beacon = first(simulation, BuildingType::HavenBeacon);
	CHECK(beacon && !beacon->isComplete());
	CHECK(!simulation.isGameOver());   // a blueprint is not enough
	for (int step = 0; step < 30 * 600 && !simulation.isGameOver(); ++step)
		simulation.tick(dt);
	CHECK(simulation.getOutcome() == Outcome::Victory);
	CHECK(simulation.hasCompleteBeacon());
	CHECK_EQ(simulation.countLiving(), 100);
	CHECK(simulation.getOutcomeTime() > 60.0);   // the 60 s construction happened first
}

TEST_CASE("outcome: arrivals are deterministic")
{
	auto play = [](std::vector<std::pair<int, int>>& cells, std::vector<std::string>& names) {
		ColonySimulation simulation;
		if (!start(simulation, arrivalsDoc()))
			return;
		for (int call = 0; call < 3; ++call)
		{
			run(simulation, 20.0f);
			simulation.apply(GameCommand::callRocket(padId(simulation)));
		}
		run(simulation, 30.0f);
		for (const ColonistRecord& colonist : simulation.getColonists())
		{
			cells.push_back({ colonist.last_cell.x, colonist.last_cell.z });
			names.push_back(colonist.name);
		}
	};
	std::vector<std::pair<int, int>> cells_a, cells_b;
	std::vector<std::string> names_a, names_b;
	play(cells_a, names_a);
	play(cells_b, names_b);
	CHECK_EQ(cells_a.size(), 46u);
	CHECK(cells_a == cells_b);
	CHECK(names_a == names_b);
}

TEST_CASE("ui: the Call rocket button is offered only on a completed Landing Pad")
{
	ColonyUI ui;
	ui.layout(1280.0f, 720.0f);
	CHECK(!ui.isButtonVisible(UiButton::CallRocket));
	ui.selectBuilding(7);
	CHECK(!ui.isButtonVisible(UiButton::CallRocket));   // Game has not said it is a pad
	ui.setRocketCallAvailable(true);
	CHECK(ui.isButtonVisible(UiButton::CallRocket));
	const UiRect button = ui.getButtonRect(UiButton::CallRocket);
	const UiRect& popup = ui.getPopupRect();
	CHECK(button.x >= popup.x && button.y >= popup.y && button.x + button.w <= popup.x + popup.w &&
		button.y + button.h <= popup.y + popup.h);
	const UiRect close = ui.getButtonRect(UiButton::ClosePopup);
	CHECK(button.y > close.y + close.h);

	// Press and release on the button: one CallRocket action, the selection stays.
	const float cx = button.x + button.w * 0.5f, cy = button.y + button.h * 0.5f;
	CHECK(ui.handlePointer(PointerEvent{ PointerType::Down, PointerButton::Left, cx, cy }).consumed);
	const UiPointerResult up = ui.handlePointer(PointerEvent{ PointerType::Up, PointerButton::Left, cx, cy });
	CHECK(up.consumed);
	CHECK(up.action == UiAction::CallRocket);
	CHECK_EQ(ui.getSelectedBuilding(), 7u);
	CHECK(ColonyUI::actionFor(UiButton::CallRocket) == UiAction::CallRocket);

	// Selecting another building hides it until Game confirms a pad again; a colonist never has it.
	ui.selectBuilding(8);
	CHECK(!ui.isButtonVisible(UiButton::CallRocket));
	ui.setRocketCallAvailable(true);
	ui.select(3);
	CHECK(!ui.isButtonVisible(UiButton::CallRocket));
}

TEST_CASE("crew: each role changes on its own")
{
	RocketCrew crew = RocketCrew::balanced(10);
	CHECK(crew == (RocketCrew{ { 4, 3, 3 } }));
	// + and - touch only their own role: the total follows.
	CHECK(crew.add(Job::Farmer, 10));
	CHECK(crew == (RocketCrew{ { 4, 3, 4 } }));
	CHECK_EQ(crew.total(), 11);
	CHECK(crew.remove(Job::Engineer));
	CHECK(crew.remove(Job::Engineer));
	CHECK(crew == (RocketCrew{ { 2, 3, 4 } }));
	CHECK_EQ(crew.total(), 9);
	// Limits: 0 and the batch size.
	for (int i = 0; i < 20; ++i)
		crew.add(Job::Miner, 10);
	CHECK_EQ(crew.count(Job::Miner), 10);
	CHECK(!crew.add(Job::Miner, 10));
	crew = RocketCrew();
	CHECK(!crew.remove(Job::Farmer));
	// A smaller last batch keeps the choice as far as it fits.
	crew = RocketCrew{ { 6, 2, 2 } };
	crew.fitTo(4);
	CHECK(crew == (RocketCrew{ { 2, 1, 1 } }));
}

TEST_CASE("outcome: the rocket brings the chosen roles")
{
	ColonySimulation simulation;
	if (!start(simulation, arrivalsDoc()))
		return;
	simulation.tick(dt);
	const CommandResult result = simulation.apply(GameCommand::callRocket(padId(simulation), RocketCrew{ { 2, 5, 3 } }));
	CHECK(result.accepted);
	CHECK_EQ(result.colonists.size(), static_cast<std::size_t>(10));
	int counts[3] = { 0, 0, 0 };
	for (ColonistId id : result.colonists)
		++counts[static_cast<int>(simulation.findColonist(id)->job)];
	CHECK_EQ(counts[0], 2);
	CHECK_EQ(counts[1], 5);
	CHECK_EQ(counts[2], 3);
	CHECK(result.detail.find("2 Engineers, 5 Miners, 3 Farmers arrived") != std::string::npos);
	CHECK_EQ(simulation.getArkPassengers(), 74);

	// A crew of the wrong size is fitted to the batch (always the batch size).
	const CommandResult second = simulation.apply(GameCommand::callRocket(padId(simulation), RocketCrew{ { 0, 0, 30 } }));
	CHECK(second.accepted);
	CHECK_EQ(second.colonists.size(), static_cast<std::size_t>(10));
	for (ColonistId id : second.colonists)
		CHECK(simulation.findColonist(id)->job == Job::Farmer);
}

TEST_CASE("ui: the crew panel adjusts the roles, launches and closes")
{
	ColonyUI ui;
	ui.layout(1280.0f, 720.0f);
	ui.selectBuilding(7);
	ui.setRocketCallAvailable(true);
	CHECK(!ui.isCrewPanelOpen());
	CHECK(!ui.isButtonVisible(UiButton::CrewLaunch));
	ui.openCrewPanel(10);
	CHECK(ui.isCrewPanelOpen());
	CHECK(ui.getRocketCrew() == RocketCrew::balanced(10));
	const UiRect& panel = ui.getCrewPanelRect();
	for (int i = static_cast<int>(UiButton::CrewEngineerLess); i <= static_cast<int>(UiButton::CrewCancel); ++i)
	{
		const UiButton button = static_cast<UiButton>(i);
		CHECK(ui.isButtonVisible(button));
		const UiRect& r = ui.getButtonRect(button);
		CHECK(r.x >= panel.x && r.y >= panel.y && r.x + r.w <= panel.x + panel.w && r.y + r.h <= panel.y + panel.h);
	}
	auto click = [&ui](UiButton button) {
		const UiRect r = ui.getButtonRect(button);
		const float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
		ui.handlePointer(PointerEvent{ PointerType::Down, PointerButton::Left, cx, cy });
		return ui.handlePointer(PointerEvent{ PointerType::Up, PointerButton::Left, cx, cy });
	};
	CHECK_EQ(ui.getCrewBatch(), 10);
	CHECK(ui.isCrewComplete());
	// Each button changes only its own role; the player has to reach the total.
	CHECK(click(UiButton::CrewMinerMore).action == UiAction::AdjustCrew);
	CHECK(ui.getRocketCrew() == (RocketCrew{ { 4, 4, 3 } }));
	CHECK(!ui.isCrewComplete());
	CHECK(click(UiButton::CrewEngineerLess).action == UiAction::AdjustCrew);
	CHECK(click(UiButton::CrewEngineerLess).action == UiAction::AdjustCrew);
	CHECK(ui.getRocketCrew() == (RocketCrew{ { 2, 4, 3 } }));
	CHECK(!ui.isCrewComplete());
	click(UiButton::CrewFarmerMore);
	CHECK(ui.getRocketCrew() == (RocketCrew{ { 2, 4, 4 } }));
	CHECK(ui.isCrewComplete());
	CHECK(click(UiButton::CrewLaunch).action == UiAction::LaunchRocket);
	CHECK(ui.isCrewPanelOpen());   // Game closes it when it sends the shuttle
	ui.closeCrewPanel();

	// The choice is remembered; Cancel and Escape close the panel.
	ui.openCrewPanel(10);
	CHECK(ui.getRocketCrew() == (RocketCrew{ { 2, 4, 4 } }));
	CHECK(click(UiButton::CrewCancel).action == UiAction::CancelCrew);
	CHECK(!ui.isCrewPanelOpen());
	ui.openCrewPanel(10);
	CHECK(ui.cancel() == ColonyUI::CancelResult::CrewPanel);
	CHECK(!ui.isCrewPanelOpen());
	CHECK_EQ(ui.getSelectedBuilding(), 7u);   // the popup stays
	// The last batch is smaller: the crew shrinks to it.
	ui.openCrewPanel(4);
	CHECK_EQ(ui.getRocketCrew().total(), 4);
	// Restart forgets it.
	ui.resetForRestart();
	CHECK(!ui.isCrewPanelOpen());
	CHECK_EQ(ui.getRocketCrew().total(), 0);
}
