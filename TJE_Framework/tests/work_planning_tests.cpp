// Demand-based work planning (team decision, 29 Nov 2026), headless. Every planSeconds
// each workplace gets a worker target: the workers of a role are handed out one by one
// (D'Hondt) to the building with the highest need / (assigned + 1), where need is how far
// the stock of what it produces is below its target (colonists.json "work"), and no
// building gets more than its slots or than its inputs can feed. Colonists take the job
// that lacks the most workers (nearest among equals) and a building above its target lets
// workers go one at a time.

#include "test_harness.h"

#include "game/colony_simulation.h"

#include <filesystem>
#include <fstream>

namespace
{
	constexpr float dt = 1.0f / 30.0f;

	GameDefinitions shippedDefinitions()
	{
		GameDefinitions definitions;
		const ColonistCatalogLoadResult colonists = definitions.colonists.load("data/arkfall/colonists.json");
		if (!colonists)
			test::fail(__FILE__, __LINE__, colonists.error->describe());
		const BuildingCatalogLoadResult buildings = definitions.buildings.load("data/arkfall/buildings.json");
		if (!buildings)
			test::fail(__FILE__, __LINE__, buildings.error->describe());
		return definitions;
	}

	// The economy tests here are about work, not survival: needs never drain.
	GameDefinitions economyDefinitions()
	{
		GameDefinitions definitions = shippedDefinitions();
		NeedRules needs = definitions.colonists.getNeedRules();
		needs.hunger_drain = needs.thirst_drain = needs.oxygen_drain = 0.0f;
		definitions.colonists.setNeedRules(needs);
		return definitions;
	}

	ScenarioDefinition economyScenario(std::initializer_list<std::pair<ResourceType, int>> items)
	{
		const ScenarioLoadResult loaded = ScenarioLoader().load("data/arkfall/dev/economy.json");
		if (!loaded)
			test::fail(__FILE__, __LINE__, loaded.error->describe());
		ScenarioDefinition scenario = loaded.scenario;
		scenario.initial_inventory = ResourceAmounts();
		for (const auto& item : items)
			scenario.initial_inventory[item.first] = item.second;
		return scenario;
	}

	bool start(ColonySimulation& simulation, const ScenarioDefinition& scenario)
	{
		std::string error;
		if (!simulation.initialize(scenario, economyDefinitions(), error))
		{
			test::fail(__FILE__, __LINE__, error);
			return false;
		}
		return true;
	}

	void run(ColonySimulation& simulation, float seconds)
	{
		const int ticks = static_cast<int>(seconds * 30.0f + 0.5f);
		for (int i = 0; i < ticks; ++i)
			simulation.tick(dt);
	}

	const BuildingRecord* first(const ColonySimulation& simulation, BuildingType type)
	{
		for (const BuildingRecord& building : simulation.getBuildings())
			if (building.type == type)
				return &building;
		return nullptr;
	}

	void switchOff(ColonySimulation& simulation, BuildingType type)
	{
		CHECK(simulation.apply(GameCommand::setBuildingEnabled(first(simulation, type)->id, false)).accepted);
	}
}

TEST_CASE("work plan: shipped colonists.json has the work section")
{
	const GameDefinitions definitions = shippedDefinitions();
	const WorkRules& rules = definitions.colonists.getWorkRules();
	CHECK(rules.enabled);
	CHECK_NEAR(rules.plan_seconds, 10.0, 1e-6);
	CHECK_NEAR(rules.horizon_seconds, 30.0, 1e-6);
	CHECK_NEAR(rules.start_seconds, 15.0, 1e-6);
	CHECK_EQ(rules.stock_targets[ResourceType::IronOre], 20);
	CHECK_EQ(rules.stock_targets[ResourceType::CopperOre], 20);
	CHECK_EQ(rules.stock_targets[ResourceType::Steel], 40);
	CHECK_EQ(rules.stock_targets[ResourceType::Components], 40);
	CHECK_EQ(rules.stock_targets[ResourceType::Aurite], 0);   // no limit: always needed
	CHECK_NEAR(rules.vegetables_per_colonist, 2.0, 1e-6);
}

TEST_CASE("work plan: the work section is optional, strict and has no fixed vegetable target")
{
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "arkfall_work_rules_test.json";
	auto write = [&path](const std::string& work) {
		std::ofstream out(path);
		out << R"({ "schemaVersion": 1,
			"roles": [
				{ "job": "engineer", "assetId": "astronaut", "materialId": "crew", "moveSpeed": 1.8 },
				{ "job": "miner", "assetId": "astronaut", "materialId": "crew", "moveSpeed": 1.8 },
				{ "job": "farmer", "assetId": "astronaut", "materialId": "crew", "moveSpeed": 1.8 } ],
			"needs": { "refillThreshold": 20, "drainPerSecond": { "hunger": 0.10, "thirst": 0.12, "oxygen": 0.10 },
				"drinkPerSecond": 20, "waterPerThirstPoint": 0.01, "eatSeconds": 3, "vegetablesPerMeal": 1,
				"suitRefillPerSecond": 20, "serviceRetrySeconds": 2 },
			"names": [ "Solo" ])" << work << " }";
	};
	ColonistCatalog catalog;
	write("");
	CHECK(catalog.load(path));
	CHECK(!catalog.getWorkRules().enabled);   // no section: nearest job (P05)
	write(R"(, "work": { "planSeconds": 5, "horizonSeconds": 20, "startSeconds": 10, "stockTargets": { "steel": 10 }, "vegetablesPerColonist": 1 })");
	CHECK(catalog.load(path));
	CHECK(catalog.getWorkRules().enabled);
	CHECK_EQ(catalog.getWorkRules().stock_targets[ResourceType::Steel], 10);
	write(R"(, "work": { "planSeconds": 5, "horizonSeconds": 20, "startSeconds": 10, "stockTargets": { "vegetables": 10 }, "vegetablesPerColonist": 1 })");
	const ColonistCatalogLoadResult vegetables = catalog.load(path);
	CHECK(!vegetables);
	CHECK(vegetables.error && vegetables.error->describe().find("vegetablesPerColonist") != std::string::npos);
	write(R"(, "work": { "planSeconds": 5, "stockTargets": {}, "vegetablesPerColonist": 1 })");
	CHECK(!catalog.load(path));   // every key of the section is required
	std::error_code ec;
	std::filesystem::remove(path, ec);
}

TEST_CASE("work plan: equal needs split the Miners evenly, not by distance")
{
	// Six Miners, no ore anywhere: both mines are needed as much (need 1) and the
	// processors have no input. The nearest-job rule would put 5 at the nearer mine.
	ScenarioDefinition scenario = economyScenario({ { ResourceType::Vegetables, 20 } });
	for (InitialColonistDefinition& colonist : scenario.initial_colonists)
		if (colonist.id >= 7 && colonist.id <= 13)
			colonist.job = Job::Farmer;
	ColonySimulation simulation;
	if (!start(simulation, scenario))
		return;
	switchOff(simulation, BuildingType::AuriteProcessor);
	simulation.tick(dt);
	const BuildingRecord* iron = first(simulation, BuildingType::IronMine);
	const BuildingRecord* copper = first(simulation, BuildingType::CopperMine);
	CHECK_EQ(iron->work_target, 3);
	CHECK_EQ(copper->work_target, 3);
	CHECK_EQ(first(simulation, BuildingType::IronProcessor)->work_target, 0);
	run(simulation, 2.0f);
	CHECK_EQ(simulation.countReservedWorkers(*iron), 3);
	CHECK_EQ(simulation.countReservedWorkers(*copper), 3);
}

TEST_CASE("work plan: workers follow the bottleneck and never exceed what the inputs feed")
{
	// No iron ore (need 1), 15 copper ore (need 0.25), no Steel or Components. 13 Miners:
	// the iron processor has no input (0), the copper processor can feed 3 workers for 30 s
	// (15 cycles / 6 per worker), the mines take the rest.
	ColonySimulation simulation;
	if (!start(simulation, economyScenario({ { ResourceType::CopperOre, 15 }, { ResourceType::Vegetables, 20 } })))
		return;
	switchOff(simulation, BuildingType::AuriteProcessor);
	simulation.tick(dt);
	const BuildingRecord* iron_processor = first(simulation, BuildingType::IronProcessor);
	const BuildingRecord* copper_processor = first(simulation, BuildingType::CopperProcessor);
	CHECK_EQ(iron_processor->work_target, 0);
	CHECK_EQ(copper_processor->work_target, 3);
	CHECK(copper_processor->work_note.find("Components 0/40") != std::string::npos);
	CHECK_EQ(first(simulation, BuildingType::IronMine)->work_target, 5);
	int total = 0;
	for (const BuildingRecord& building : simulation.getBuildings())
		total += building.work_target;
	CHECK(total <= 13 + 2);   // Miners plus the two Engineers' Aurite target (switched off: 0)
	// The copper processor is staffed first (most missing) even though the mines are needed.
	run(simulation, 1.0f);
	CHECK_EQ(simulation.countReservedWorkers(*copper_processor), 3);
}

TEST_CASE("work plan: a mine stops at its stock target instead of filling the Storage")
{
	ColonySimulation simulation;
	if (!start(simulation, economyScenario({ { ResourceType::Vegetables, 20 } })))
		return;
	for (BuildingType type : { BuildingType::IronProcessor, BuildingType::CopperProcessor, BuildingType::AuriteProcessor })
		switchOff(simulation, type);
	run(simulation, 300.0f);
	const Inventory& inventory = simulation.getInventory();
	const BuildingRecord* mine = first(simulation, BuildingType::IronMine);
	// 20 is the target; a few more arrive while the plan confirms the lower target.
	CHECK(inventory.get(ResourceType::IronOre) >= 20);
	CHECK(inventory.get(ResourceType::IronOre) < 60);
	CHECK(inventory.getTotal() < inventory.getCapacity());
	CHECK_EQ(mine->work_target, 0);
	CHECK_EQ(simulation.countReservedWorkers(*mine), 0);
	bool explained = false;
	for (const ColonistRecord& colonist : simulation.getColonists())
		explained = explained || (colonist.job == Job::Miner && colonist.status.find("not needed now") != std::string::npos);
	CHECK(explained);
}

TEST_CASE("work plan: nobody stays above a target, and a released worker takes the missing job")
{
	ColonySimulation simulation;
	if (!start(simulation, economyScenario({ { ResourceType::Steel, 20 }, { ResourceType::Components, 10 }, { ResourceType::Vegetables, 20 } })))
		return;
	run(simulation, 30.0f);
	for (int second = 0; second < 600; ++second)
	{
		run(simulation, 1.0f);
		for (const BuildingRecord& building : simulation.getBuildings())
			if (building.isComplete() && !building.slots.empty())
				CHECK(simulation.countReservedWorkers(building) <= building.work_target);
	}
	// Every Miner that is idle is idle for a reason the plan gives.
	for (const ColonistRecord& colonist : simulation.getColonists())
		if (colonist.job == Job::Miner && !colonist.reservation.active() && colonist.state == ColonistState::Idle)
			CHECK(!colonist.status.empty());
}

TEST_CASE("work plan: without any player action the economy reaches 300 Aurite and never jams")
{
	// The same dev scenario that jammed at 255 Aurite with nearest-job choice (P08 report).
	const ScenarioLoadResult loaded = ScenarioLoader().load("data/arkfall/dev/economy.json");
	ColonySimulation simulation;
	std::string error;
	if (!loaded || !simulation.initialize(loaded.scenario, shippedDefinitions(), error))
	{
		test::fail(__FILE__, __LINE__, error);
		return;
	}
	const Inventory& inventory = simulation.getInventory();
	double reached = -1.0;
	int full_seconds = 0;
	for (int second = 0; second < 3600 && reached < 0.0; ++second)
	{
		run(simulation, 1.0f);
		full_seconds += inventory.getTotal() >= inventory.getCapacity() ? 1 : 0;
		if (inventory.get(ResourceType::Aurite) >= 300)
			reached = simulation.getSimulationTime();
	}
	std::cerr << "    300 Aurite without a player at " << reached << " s; Storage full for " << full_seconds
		<< " s; " << simulation.countLiving() << " alive" << std::endl;
	CHECK(reached > 0.0);
	CHECK_EQ(simulation.countLiving(), 16);
}

TEST_CASE("work plan: the plan is deterministic")
{
	ColonySimulation a;
	ColonySimulation b;
	const ScenarioDefinition scenario = economyScenario({ { ResourceType::Steel, 20 }, { ResourceType::Components, 10 } });
	if (!start(a, scenario) || !start(b, scenario))
		return;
	run(a, 400.0f);
	run(b, 400.0f);
	for (std::size_t i = 0; i < a.getBuildings().size(); ++i)
	{
		CHECK_EQ(a.getBuildings()[i].work_target, b.getBuildings()[i].work_target);
		CHECK_EQ(a.getBuildings()[i].cycles_completed, b.getBuildings()[i].cycles_completed);
	}
	for (std::size_t i = 0; i < a.getColonists().size(); ++i)
		CHECK(a.getColonists()[i].reservation.building == b.getColonists()[i].reservation.building);
}

namespace
{
	// Ten Miners (the rest Farmers) and the shipped rules with a plan interval so long that
	// only structural and event plans happen during the test.
	bool startEventOnly(ColonySimulation& simulation)
	{
		ScenarioDefinition scenario = economyScenario({ { ResourceType::Vegetables, 20 } });
		for (InitialColonistDefinition& colonist : scenario.initial_colonists)
			if (colonist.id >= 11 && colonist.id <= 13)
				colonist.job = Job::Farmer;
		GameDefinitions definitions = economyDefinitions();
		WorkRules rules = definitions.colonists.getWorkRules();
		rules.plan_seconds = 600.0f;
		definitions.colonists.setWorkRules(rules);
		std::string error;
		if (!simulation.initialize(scenario, definitions, error))
		{
			test::fail(__FILE__, __LINE__, error);
			return false;
		}
		CHECK(simulation.apply(GameCommand::setBuildingEnabled(first(simulation, BuildingType::AuriteProcessor)->id, false)).accepted);
		return true;
	}

	int reservedAt(const ColonySimulation& simulation, BuildingType type)
	{
		return simulation.countReservedWorkers(*first(simulation, type));
	}
}

TEST_CASE("work plan: the first ore at the start threshold sends a Miner to the processor in the next tick")
{
	// No ore, no Steel: the ten Miners all go to the two mines (5 + 5), nobody is idle and
	// the iron processor has no input. With no periodic plan in sight, only the event plan
	// can staff the processor when ore arrives.
	ColonySimulation simulation;
	if (!startEventOnly(simulation))
		return;
	simulation.tick(dt);
	CHECK_EQ(first(simulation, BuildingType::IronMine)->work_target, 5);
	CHECK_EQ(first(simulation, BuildingType::CopperMine)->work_target, 5);
	CHECK_EQ(first(simulation, BuildingType::IronProcessor)->work_target, 0);
	const Inventory& inventory = simulation.getInventory();
	bool reached = false;
	for (int i = 0; i < 30 * 200 && !reached; ++i)
	{
		simulation.tick(dt);
		const int ore = inventory.get(ResourceType::IronOre);
		if (ore < 3)
		{
			// One or two ore (below 15 s of work for one Miner) move nobody.
			CHECK_EQ(first(simulation, BuildingType::IronProcessor)->work_target, 0);
			CHECK_EQ(reservedAt(simulation, BuildingType::IronProcessor), 0);
			continue;
		}
		reached = true;
		CHECK_EQ(reservedAt(simulation, BuildingType::IronProcessor), 0);
		simulation.tick(dt);   // the next tick: event plan, start rule, release, reservation
		CHECK_EQ(first(simulation, BuildingType::IronProcessor)->work_target, 1);
		CHECK_EQ(reservedAt(simulation, BuildingType::IronProcessor), 1);
		CHECK_EQ(reservedAt(simulation, BuildingType::IronMine), 4);
		bool moved = false;
		for (const ColonistRecord& colonist : simulation.getColonists())
			moved = moved || (colonist.reservation.building == first(simulation, BuildingType::IronProcessor)->id &&
				colonist.job == Job::Miner);
		CHECK(moved);
	}
	CHECK(reached);
}

TEST_CASE("work plan: an event plan only lowers a target through the start rule")
{
	ColonySimulation simulation;
	if (!startEventOnly(simulation))
		return;
	simulation.tick(dt);
	std::vector<int> before;
	for (const BuildingRecord& building : simulation.getBuildings())
		before.push_back(building.work_target);
	int starts = 0;
	for (int i = 0; i < 30 * 300; ++i)
	{
		simulation.tick(dt);
		const std::vector<BuildingRecord>& records = simulation.getBuildings();
		for (Job role : { Job::Miner, Job::Farmer })
		{
			int started = 0;
			int lowered = 0;
			for (std::size_t b = 0; b < records.size(); ++b)
			{
				const BuildingDefinition* def = simulation.findDefinition(records[b].type);
				if (!def || !def->has_operation || def->operation_role != role)
					continue;
				started += before[b] == 0 && records[b].work_target > 0 ? 1 : 0;
				lowered += before[b] > records[b].work_target ? before[b] - records[b].work_target : 0;
			}
			// Each lowering is one worker for one building that starts from 0.
			CHECK(lowered <= started);
			starts += started;
		}
		before.clear();
		for (const BuildingRecord& building : records)
			before.push_back(building.work_target);
	}
	CHECK(starts > 0);
}

TEST_CASE("work plan: event plans do not make colonists change workplace more often")
{
	// Full dev economy, no player: count how often a colonist's operating workplace changes.
	const ScenarioLoadResult loaded = ScenarioLoader().load("data/arkfall/dev/economy.json");
	ColonySimulation simulation;
	std::string error;
	if (!loaded || !simulation.initialize(loaded.scenario, shippedDefinitions(), error))
	{
		test::fail(__FILE__, __LINE__, error);
		return;
	}
	std::vector<BuildingId> last(simulation.getColonists().size() + 1, INVALID_BUILDING);
	int changes = 0;
	for (int i = 0; i < 30 * 820; ++i)
	{
		simulation.tick(dt);
		for (const ColonistRecord& colonist : simulation.getColonists())
		{
			if (!colonist.reservation.active() || colonist.reservation.construction)
				continue;
			BuildingId& previous = last[colonist.id];
			changes += previous != INVALID_BUILDING && previous != colonist.reservation.building ? 1 : 0;
			previous = colonist.reservation.building;
		}
	}
	std::cerr << "    workplace changes in 820 s: " << changes << " (173 with periodic plans only)" << std::endl;
	CHECK(changes <= 173);
}
