// P11 delivery gate (headless): a full win and a deliberate defeat with player orders only
// (no dev tools, no debug commands), repeated restarts, long-run determinism, a 200-colonist
// stress run and the bounds used by frustum rejection.

#include "test_harness.h"

#include "game/colony_simulation.h"
#include "game/world_transform.h"

#include <set>

namespace
{
	using json_data::Json;
	constexpr float dt = 1.0f / 30.0f;

	const GameDefinitions& shippedDefinitions()
	{
		static const GameDefinitions definitions = [] {
			GameDefinitions loaded;
			if (!loaded.colonists.load("data/arkfall/colonists.json"))
				test::fail(__FILE__, __LINE__, "colonists.json");
			if (!loaded.buildings.load("data/arkfall/buildings.json"))
				test::fail(__FILE__, __LINE__, "buildings.json");
			return loaded;
		}();
		return definitions;
	}

	ScenarioDefinition load(const char* path)
	{
		const ScenarioLoadResult loaded = ScenarioLoader().load(path);
		if (!loaded)
			test::fail(__FILE__, __LINE__, loaded.error->describe());
		return loaded.scenario;
	}

	bool start(ColonySimulation& simulation, const ScenarioDefinition& scenario)
	{
		std::string error;
		const bool ok = simulation.initialize(scenario, shippedDefinitions(), error);
		if (!ok)
			test::fail(__FILE__, __LINE__, error);
		return ok;
	}

	BuildingId first(const ColonySimulation& simulation, BuildingType type)
	{
		for (const BuildingRecord& building : simulation.getBuildings())
			if (building.type == type)
				return building.id;
		return INVALID_BUILDING;
	}

	// What a player does to win dev/arrivals.json without any dev tool: let the colony
	// make Aurite, place the Haven Beacon as soon as it can be paid, wait for an Engineer to
	// build it, then call every rocket. Every order is a normal player command.
	struct WinLog
	{
		double beacon_placed_at = -1.0;
		double beacon_complete_at = -1.0;
		int rocket_calls = 0;
		std::vector<std::pair<int, int>> final_cells;
	};

	void playToWin(ColonySimulation& simulation, WinLog& log)
	{
		const BuildingId pad = first(simulation, BuildingType::LandingPad);
		const int cost = shippedDefinitions().buildings.find(BuildingType::HavenBeacon)->cost[ResourceType::Aurite];
		for (int step = 0; step < 30 * 3000 && !simulation.isGameOver(); ++step)
		{
			simulation.tick(dt);
			if (log.beacon_placed_at < 0.0 && simulation.getInventory().get(ResourceType::Aurite) >= cost)
			{
				// The first origin (z, then x) where the Beacon can be built and paid now.
				for (int z = 0; z < simulation.getGrid().getHeight() && log.beacon_placed_at < 0.0; ++z)
					for (int x = 0; x < simulation.getGrid().getWidth() && log.beacon_placed_at < 0.0; ++x)
						if (simulation.validateConstruction(BuildingType::HavenBeacon, Cell{ x, z }, 0).valid &&
							simulation.apply(GameCommand::placeBuilding(BuildingType::HavenBeacon, Cell{ x, z }, 0)).accepted)
							log.beacon_placed_at = simulation.getSimulationTime();
			}
			if (log.beacon_complete_at < 0.0 && simulation.hasCompleteBeacon())
			{
				log.beacon_complete_at = simulation.getSimulationTime();
				while (simulation.getArkPassengers() > 0 && simulation.apply(GameCommand::callRocket(pad)).accepted)
					++log.rocket_calls;
			}
		}
		for (const ColonistRecord& colonist : simulation.getColonists())
			log.final_cells.push_back({ colonist.last_cell.x, colonist.last_cell.z });
	}
}

TEST_CASE("delivery: a full win with player orders only (dev/arrivals.json)")
{
	ColonySimulation simulation;
	if (!start(simulation, load("data/arkfall/dev/arrivals.json")))
		return;
	WinLog log;
	playToWin(simulation, log);
	std::cout << "    Beacon placed at " << log.beacon_placed_at << " s, complete at " << log.beacon_complete_at << " s, "
		<< log.rocket_calls << " rocket calls, outcome at " << simulation.getOutcomeTime() << " s" << std::endl;
	CHECK(log.beacon_placed_at > 0.0);
	CHECK(log.beacon_complete_at > log.beacon_placed_at);
	CHECK_EQ(log.rocket_calls, 9);
	CHECK(simulation.getOutcome() == Outcome::Victory);
	CHECK_EQ(simulation.countLiving(), 100);
	CHECK(!simulation.hasInfiniteResources() && !simulation.hasInfiniteNeeds());
}

TEST_CASE("delivery: a deliberate defeat - the shipped start left alone")
{
	ColonySimulation simulation;
	if (!start(simulation, load("data/arkfall/scenario.json")))
		return;
	for (int step = 0; step < 30 * 1500 && !simulation.isGameOver(); ++step)
		simulation.tick(dt);
	std::cout << "    Defeat at " << simulation.getOutcomeTime() << " s" << std::endl;
	CHECK(simulation.getOutcome() == Outcome::Defeat);
	CHECK_EQ(simulation.countLiving(), 0);
	CHECK_EQ(simulation.getArkPassengers(), 188);
}

TEST_CASE("delivery: long runs are deterministic (the full win, twice)")
{
	ColonySimulation a, b;
	if (!start(a, load("data/arkfall/dev/arrivals.json")) || !start(b, load("data/arkfall/dev/arrivals.json")))
		return;
	WinLog log_a, log_b;
	playToWin(a, log_a);
	playToWin(b, log_b);
	CHECK_NEAR(log_a.beacon_placed_at, log_b.beacon_placed_at, 1e-9);
	CHECK_NEAR(log_a.beacon_complete_at, log_b.beacon_complete_at, 1e-9);
	CHECK_NEAR(a.getOutcomeTime(), b.getOutcomeTime(), 1e-9);
	CHECK(log_a.final_cells == log_b.final_cells);
	CHECK(a.getInventory().getAmounts() == b.getInventory().getAmounts());
}

TEST_CASE("delivery: many restarts stay clean")
{
	const ScenarioDefinition scenario = load("data/arkfall/dev/arrivals.json");
	ColonySimulation fresh;
	if (!start(fresh, scenario))
		return;
	ColonySimulation simulation;
	for (int round = 0; round < 6; ++round)
	{
		if (!start(simulation, scenario))
			return;
		CHECK_EQ(simulation.getColonists().size(), fresh.getColonists().size());
		CHECK_EQ(simulation.getBuildings().size(), fresh.getBuildings().size());
		CHECK_EQ(simulation.getGrid().getRevision(), fresh.getGrid().getRevision());
		CHECK_EQ(simulation.getArkPassengers(), fresh.getArkPassengers());
		CHECK(simulation.getInventory().getAmounts() == fresh.getInventory().getAmounts());
		CHECK(simulation.getOutcome() == Outcome::Playing);
		// Play a different amount each round, with a rocket every other round.
		simulation.tick(dt);
		if (round % 2 == 0)
			CHECK(simulation.apply(GameCommand::callRocket(first(simulation, BuildingType::LandingPad))).accepted);
		for (int step = 0; step < 30 * (5 + 7 * round); ++step)
			simulation.tick(dt);
	}
}

TEST_CASE("delivery: 200 colonists run without trouble")
{
	ScenarioDefinition scenario = load("data/arkfall/dev/arrivals.json");
	scenario.ark_passengers = 184;   // 16 + 184 = 200, the whole name pool
	ColonySimulation simulation;
	if (!start(simulation, scenario))
		return;
	simulation.tick(dt);
	const BuildingId pad = first(simulation, BuildingType::LandingPad);
	int calls = 0;
	while (simulation.getArkPassengers() > 0 && simulation.apply(GameCommand::callRocket(pad)).accepted)
		++calls;
	CHECK_EQ(calls, 19);   // 18 x 10 + 4
	CHECK_EQ(simulation.countLiving(), 200);
	for (int step = 0; step < 30 * 60; ++step)
		simulation.tick(dt);
	std::set<std::string> names;
	for (const ColonistRecord& colonist : simulation.getColonists())
	{
		names.insert(colonist.name);
		CHECK(simulation.getGrid().isWalkable(colonist.last_cell));
	}
	CHECK_EQ(names.size(), 200u);
	CHECK_EQ(simulation.countLiving(), 200);
}

TEST_CASE("delivery: frustum bounds cover every transformed corner")
{
	// A 2 x 1 x 4 box, rotated 90 degrees about +Y, scaled 2 and moved to (10, 0, -5).
	const Matrix44 model = world_transform::makeInstanceTransform(Vector3(10.0f, 0.0f, -5.0f), 1.5707963f, Vector3(2.0f, 2.0f, 2.0f));
	Vector3 lo, hi;
	world_transform::transformBounds(model, Vector3(-1.0f, 0.0f, -2.0f), Vector3(1.0f, 1.0f, 2.0f), lo, hi);
	CHECK_NEAR(lo.x, 6.0, 1e-4);   // the 4 m side now runs along X, doubled: 8 m wide
	CHECK_NEAR(hi.x, 14.0, 1e-4);
	CHECK_NEAR(lo.z, -7.0, 1e-4);
	CHECK_NEAR(hi.z, -3.0, 1e-4);
	CHECK_NEAR(lo.y, 0.0, 1e-4);
	CHECK_NEAR(hi.y, 2.0, 1e-4);
	// Identity keeps the box.
	world_transform::transformBounds(Matrix44(), Vector3(-1.0f, -2.0f, -3.0f), Vector3(1.0f, 2.0f, 3.0f), lo, hi);
	CHECK_NEAR(lo.x, -1.0, 1e-6);
	CHECK_NEAR(hi.z, 3.0, 1e-6);
}
