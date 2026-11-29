// P08 economy (headless): the copper chain, Aurite's two-input recipe checked against the
// inventory after the whole transaction, simultaneous producers competing for the same
// inputs, the shared capacity of several Storages, the player's on/off switch (workers
// leave, power demand drops, progress kept, brownout and saturation recovery), and the
// acceptance run: 300 Aurite accumulated through normal mining and processing in
// data/arkfall/dev/economy.json.

#include "test_harness.h"

#include "game/colony_simulation.h"

#include <algorithm>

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

	ScenarioDefinition economyScenario()
	{
		const ScenarioLoadResult loaded = ScenarioLoader().load("data/arkfall/dev/economy.json");
		if (!loaded)
			test::fail(__FILE__, __LINE__, loaded.error->describe());
		return loaded.scenario;
	}

	// `planning` false: the nearest-job choice of P05 instead of the demand-based work plan.
	bool start(ColonySimulation& simulation, const ScenarioDefinition& scenario, bool planning = true)
	{
		std::string error;
		GameDefinitions definitions = shippedDefinitions();
		if (!planning)
			definitions.colonists.setWorkRules(WorkRules());
		if (!simulation.initialize(scenario, definitions, error))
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

	ResourceAmounts amounts(std::initializer_list<std::pair<ResourceType, int>> items)
	{
		ResourceAmounts result;
		for (const auto& item : items)
			result[item.first] = item.second;
		return result;
	}

	// The first building of a type (economy.json has one of each but Storage/Solar Panel).
	const BuildingRecord* first(const ColonySimulation& simulation, BuildingType type)
	{
		for (const BuildingRecord& building : simulation.getBuildings())
			if (building.type == type)
				return &building;
		return nullptr;
	}

	BuildingId idOf(const ColonySimulation& simulation, BuildingType type)
	{
		const BuildingRecord* building = first(simulation, type);
		return building ? building->id : INVALID_BUILDING;
	}

	bool setEnabled(ColonySimulation& simulation, BuildingType type, bool enabled)
	{
		return simulation.apply(GameCommand::setBuildingEnabled(idOf(simulation, type), enabled)).accepted;
	}

	int reservedAt(const ColonySimulation& simulation, BuildingId id)
	{
		int count = 0;
		for (const ColonistRecord& colonist : simulation.getColonists())
			if (colonist.reservation.active() && !colonist.reservation.construction && colonist.reservation.building == id)
				++count;
		return count;
	}

	// Only the Aurite Processor runs: mines and the two ore processors are switched off.
	void isolateAurite(ColonySimulation& simulation)
	{
		for (BuildingType type : { BuildingType::IronMine, BuildingType::CopperMine, BuildingType::IronProcessor, BuildingType::CopperProcessor })
			CHECK(setEnabled(simulation, type, false));
	}
}

TEST_CASE("economy: dev scenario has the whole chain, four Storages and enough power")
{
	ColonySimulation simulation;
	if (!start(simulation, economyScenario()))
		return;
	CHECK_EQ(simulation.countStorages(), 4);
	CHECK_EQ(simulation.getInventory().getCapacity(), 400);
	CHECK(!simulation.usesCargoCapacity());
	for (BuildingType type : { BuildingType::IronMine, BuildingType::CopperMine, BuildingType::IronProcessor,
			BuildingType::CopperProcessor, BuildingType::AuriteProcessor, BuildingType::Greenhouse, BuildingType::Oxygenator })
		CHECK(first(simulation, type) != nullptr);
	simulation.tick(dt);
	CHECK(simulation.getUtilities().powered);
	CHECK(simulation.getUtilities().oxygen_covered);
	CHECK(simulation.powerShortage().empty());
	// Both mines sit on their deposits.
	CHECK(first(simulation, BuildingType::CopperMine)->deposit_index.has_value());
}

TEST_CASE("economy: copper ore becomes Components (copper extraction and processing)")
{
	ColonySimulation simulation;
	if (!start(simulation, economyScenario()))
		return;
	// Only the copper chain: the iron processor's 5 slots would otherwise take every spare
	// Miner first (it is nearer).
	CHECK(setEnabled(simulation, BuildingType::AuriteProcessor, false));
	CHECK(setEnabled(simulation, BuildingType::IronMine, false));
	CHECK(setEnabled(simulation, BuildingType::IronProcessor, false));
	run(simulation, 150.0f);
	const BuildingRecord* mine = first(simulation, BuildingType::CopperMine);
	const BuildingRecord* processor = first(simulation, BuildingType::CopperProcessor);
	CHECK(mine->cycles_completed > 0);
	CHECK(processor->cycles_completed > 0);
	// Every Component above the start came from one Copper Processor cycle, and every
	// copper ore that is not in the inventory went through it.
	CHECK_EQ(simulation.getInventory().get(ResourceType::Components), 10 + static_cast<int>(processor->cycles_completed));
	CHECK_EQ(simulation.getInventory().get(ResourceType::CopperOre),
		static_cast<int>(mine->cycles_completed - processor->cycles_completed));
}

TEST_CASE("economy: Aurite needs both inputs and consumes exactly one of each")
{
	{
		// Steel but no Components: nobody takes the job and nothing is consumed.
		ScenarioDefinition scenario = economyScenario();
		scenario.initial_inventory = amounts({ { ResourceType::Steel, 10 } });
		ColonySimulation simulation;
		if (!start(simulation, scenario))
			return;
		isolateAurite(simulation);
		run(simulation, 30.0f);
		const BuildingRecord* processor = first(simulation, BuildingType::AuriteProcessor);
		CHECK_EQ(processor->cycles_completed, 0LL);
		CHECK_EQ(reservedAt(simulation, processor->id), 0);
		CHECK(processor->status == BuildingStatus::MissingInput);
		CHECK(processor->status_text.find("Components") != std::string::npos);
		CHECK(processor->status_text.find("Steel") == std::string::npos);
		CHECK_EQ(simulation.getInventory().get(ResourceType::Steel), 10);
	}
	{
		// Components but no Steel.
		ScenarioDefinition scenario = economyScenario();
		scenario.initial_inventory = amounts({ { ResourceType::Components, 10 } });
		ColonySimulation simulation;
		if (!start(simulation, scenario))
			return;
		isolateAurite(simulation);
		run(simulation, 30.0f);
		const BuildingRecord* processor = first(simulation, BuildingType::AuriteProcessor);
		CHECK_EQ(processor->cycles_completed, 0LL);
		CHECK(processor->status_text.find("Steel") != std::string::npos);
		CHECK_EQ(simulation.getInventory().get(ResourceType::Components), 10);
	}
	{
		// 4 Steel and 6 Components: exactly 4 Aurite, then "missing Steel".
		ScenarioDefinition scenario = economyScenario();
		scenario.initial_inventory = amounts({ { ResourceType::Steel, 4 }, { ResourceType::Components, 6 } });
		ColonySimulation simulation;
		if (!start(simulation, scenario))
			return;
		isolateAurite(simulation);
		run(simulation, 90.0f);
		const Inventory& inventory = simulation.getInventory();
		CHECK_EQ(inventory.get(ResourceType::Aurite), 4);
		CHECK_EQ(inventory.get(ResourceType::Steel), 0);
		CHECK_EQ(inventory.get(ResourceType::Components), 2);
		CHECK_EQ(first(simulation, BuildingType::AuriteProcessor)->cycles_completed, 4LL);
		CHECK(first(simulation, BuildingType::AuriteProcessor)->status == BuildingStatus::MissingInput);
	}
}

TEST_CASE("economy: two Aurite Processors competing for the same inputs never overdraw")
{
	ScenarioDefinition scenario = economyScenario();
	// A second Aurite Processor on the free slot of the north side of the corridor.
	for (InitialBuildingDefinition& building : scenario.initial_buildings)
		if (building.type_id == "oxygenator")
			building.origin = Cell{ 46, 32 };
	InitialBuildingDefinition second;
	second.type_id = "aurite_processor";
	second.origin = Cell{ 46, 26 };
	scenario.initial_buildings.push_back(second);
	scenario.initial_inventory = amounts({ { ResourceType::Steel, 7 }, { ResourceType::Components, 7 } });
	ColonySimulation simulation;
	if (!start(simulation, scenario))
		return;
	isolateAurite(simulation);
	// Engineers run the Aurite Processor (5 slots): six more Engineers, so the first
	// processor fills up and the second one is staffed too.
	for (ColonistId id = 1; id <= 6; ++id)
		CHECK(simulation.apply(GameCommand::assignJob(id, Job::Engineer)).accepted);
	std::vector<const BuildingRecord*> processors;
	for (const BuildingRecord& building : simulation.getBuildings())
		if (building.type == BuildingType::AuriteProcessor)
			processors.push_back(&building);
	CHECK_EQ(processors.size(), static_cast<std::size_t>(2));
	bool both_worked = false;
	for (int second_count = 0; second_count < 120; ++second_count)
	{
		run(simulation, 1.0f);
		const Inventory& inventory = simulation.getInventory();
		CHECK(inventory.get(ResourceType::Steel) >= 0 && inventory.get(ResourceType::Components) >= 0);
		// Conservation: every Aurite took one Steel and one Component.
		CHECK_EQ(inventory.get(ResourceType::Aurite) + inventory.get(ResourceType::Steel), 7);
		CHECK_EQ(inventory.get(ResourceType::Aurite) + inventory.get(ResourceType::Components), 7);
		both_worked = both_worked || (simulation.countPresentWorkers(*processors[0]) > 0 && simulation.countPresentWorkers(*processors[1]) > 0);
	}
	CHECK(both_worked);
	CHECK_EQ(simulation.getInventory().get(ResourceType::Aurite), 7);
	CHECK_EQ(processors[0]->cycles_completed + processors[1]->cycles_completed, 7LL);
	// Once the inputs are gone both report it and their workers leave.
	CHECK(processors[0]->status == BuildingStatus::MissingInput && processors[1]->status == BuildingStatus::MissingInput);
	CHECK_EQ(reservedAt(simulation, processors[0]->id) + reservedAt(simulation, processors[1]->id), 0);
}

TEST_CASE("economy: capacity boundary - mines stop at full, processors keep converting")
{
	ScenarioDefinition scenario = economyScenario();
	// 398 of 400: room for two more ore.
	scenario.initial_inventory = amounts({ { ResourceType::Vegetables, 380 }, { ResourceType::Steel, 9 }, { ResourceType::Components, 9 } });
	ColonySimulation simulation;
	if (!start(simulation, scenario))
		return;
	CHECK(setEnabled(simulation, BuildingType::Greenhouse, false));
	CHECK(setEnabled(simulation, BuildingType::AuriteProcessor, false));
	run(simulation, 200.0f);
	const Inventory& inventory = simulation.getInventory();
	CHECK_EQ(inventory.getTotal(), 400);
	CHECK(inventory.getTotal() <= inventory.getCapacity());
	const BuildingRecord* iron_mine = first(simulation, BuildingType::IronMine);
	const BuildingRecord* copper_mine = first(simulation, BuildingType::CopperMine);
	CHECK_EQ(iron_mine->cycles_completed + copper_mine->cycles_completed, 2LL);
	CHECK(iron_mine->status == BuildingStatus::StorageFull);
	CHECK(iron_mine->status_text.find("400/400") != std::string::npos);
	CHECK(iron_mine->status_text.find("switch a producer off") != std::string::npos);
	CHECK_EQ(reservedAt(simulation, iron_mine->id), 0);
	// The ore that got in was converted at full capacity (net-zero recipes).
	CHECK_EQ(inventory.get(ResourceType::IronOre) + inventory.get(ResourceType::CopperOre), 0);
	CHECK_EQ(inventory.get(ResourceType::Steel) + inventory.get(ResourceType::Components), 20);

	// A net-negative recipe still runs while full: Aurite frees one unit per cycle, which a
	// mine fills again. Nothing ever exceeds the capacity.
	CHECK(setEnabled(simulation, BuildingType::AuriteProcessor, true));
	for (int i = 0; i < 120; ++i)
	{
		run(simulation, 1.0f);
		CHECK(simulation.getInventory().getTotal() <= simulation.getInventory().getCapacity());
	}
	CHECK(inventory.get(ResourceType::Aurite) > 0);
}

TEST_CASE("economy: every completed Storage adds 100 capacity, a blueprint adds nothing")
{
	ColonySimulation simulation;
	if (!start(simulation, economyScenario()))
		return;
	CHECK(simulation.apply(GameCommand::setInfiniteNeeds(true)).accepted);
	const CommandResult placed = simulation.apply(GameCommand::placeBuilding(BuildingType::Storage, Cell{ 46, 32 }, 0));
	CHECK(placed.accepted);
	if (!placed.accepted)
		return;
	CHECK_EQ(simulation.getInventory().getCapacity(), 400);
	CHECK_EQ(simulation.countStorages(), 4);
	const BuildingId id = placed.buildings.front();
	for (int i = 0; i < 30 * 120 && !simulation.findBuilding(id)->isComplete(); ++i)
		simulation.tick(dt);
	CHECK(simulation.findBuilding(id)->isComplete());
	CHECK_EQ(simulation.getInventory().getCapacity(), 500);
	CHECK_EQ(simulation.countStorages(), 5);
}

TEST_CASE("economy: raw ore never pays a Steel or Components cost")
{
	ScenarioDefinition scenario = economyScenario();
	scenario.initial_inventory = amounts({ { ResourceType::IronOre, 100 }, { ResourceType::CopperOre, 100 } });
	ColonySimulation simulation;
	if (!start(simulation, scenario))
		return;
	const ResourceAmounts before = simulation.getInventory().getAmounts();
	const CommandResult storage = simulation.apply(GameCommand::placeBuilding(BuildingType::Storage, Cell{ 46, 32 }, 0));
	CHECK(!storage.accepted);
	CHECK_EQ(storage.code, std::string("cannot_afford"));
	const CommandResult corridor = simulation.apply(GameCommand::placeCorridorStrip(Cell{ 49, 30 }, Cell{ 51, 30 }, true, 1));
	CHECK(!corridor.accepted);
	for (std::size_t i = 0; i < resource_type_count; ++i)
		CHECK_EQ(simulation.getInventory().getAmounts().values[i], before.values[i]);
}

TEST_CASE("economy: switch on/off command results")
{
	ColonySimulation simulation;
	if (!start(simulation, economyScenario()))
		return;
	CHECK_EQ(simulation.apply(GameCommand::setBuildingEnabled(9999, false)).code, std::string("unknown_building"));
	CHECK_EQ(simulation.apply(GameCommand::setBuildingEnabled(idOf(simulation, BuildingType::Storage), false)).code,
		std::string("not_toggleable"));
	CHECK_EQ(simulation.apply(GameCommand::setBuildingEnabled(idOf(simulation, BuildingType::ExitDoor), false)).code,
		std::string("not_toggleable"));
	CHECK_EQ(simulation.apply(GameCommand::setBuildingEnabled(idOf(simulation, BuildingType::SolarPanel), false)).code,
		std::string("not_toggleable"));
	CHECK_EQ(simulation.apply(GameCommand::setBuildingEnabled(idOf(simulation, BuildingType::IronMine), true)).code,
		std::string("same_state"));
	// Every building with workers, power or water demand can be switched (not the door).
	for (const BuildingRecord& building : simulation.getBuildings())
	{
		const BuildingDefinition* def = simulation.findDefinition(building.type);
		const bool expected = def->placement == PlacementKind::Footprint &&
			(def->has_operation || def->power_demand > 0.0f || def->water_demand > 0.0f);
		CHECK_EQ(simulation.canToggle(building), expected);
	}
	// A blueprint cannot be switched.
	const CommandResult placed = simulation.apply(GameCommand::placeBuilding(BuildingType::Greenhouse, Cell{ 46, 32 }, 0));
	CHECK(placed.accepted);
	if (placed.accepted)
		CHECK_EQ(simulation.apply(GameCommand::setBuildingEnabled(placed.buildings.front(), false)).code, std::string("not_complete"));
}

TEST_CASE("economy: switching a mine off frees its workers at once and keeps its progress")
{
	// The switch itself, without the work plan (which would send nobody back to a mine whose
	// ore is already at its target).
	ColonySimulation simulation;
	if (!start(simulation, economyScenario(), false))
		return;
	CHECK(simulation.apply(GameCommand::setInfiniteNeeds(true)).accepted);
	const BuildingId mine_id = idOf(simulation, BuildingType::IronMine);
	const BuildingRecord* mine = simulation.findBuilding(mine_id);
	// Run until Miners are present and a cycle is under way.
	for (int i = 0; i < 30 * 120 && !(simulation.countPresentWorkers(*mine) > 0 && mine->production_progress > 1.0f); ++i)
		simulation.tick(dt);
	CHECK(simulation.countPresentWorkers(*mine) > 0);
	const float progress = mine->production_progress;
	const long long cycles = mine->cycles_completed;
	const float demand = simulation.getUtilities().power_demand;

	const CommandResult off = simulation.apply(GameCommand::setBuildingEnabled(mine_id, false));
	CHECK(off.accepted);
	CHECK(!mine->enabled);
	CHECK_EQ(reservedAt(simulation, mine_id), 0);
	CHECK_EQ(simulation.countReservedWorkers(*mine), 0);
	for (const ColonistRecord& colonist : simulation.getColonists())
		CHECK(colonist.current_dome != mine_id);
	simulation.tick(dt);
	CHECK_NEAR(simulation.getUtilities().power_demand, demand - 4.0f, 1e-4);
	CHECK(mine->status == BuildingStatus::Disabled);
	run(simulation, 20.0f);
	CHECK_EQ(simulation.countReservedWorkers(*mine), 0);
	CHECK_EQ(mine->cycles_completed, cycles);
	CHECK_NEAR(mine->production_progress, progress, 1e-4);

	// Back on: Miners return and the kept progress finishes the cycle.
	CHECK(simulation.apply(GameCommand::setBuildingEnabled(mine_id, true)).accepted);
	run(simulation, 60.0f);
	CHECK(simulation.countPresentWorkers(*mine) > 0);
	CHECK(mine->cycles_completed > cycles);
}

TEST_CASE("economy: switching consumers off ends an all-or-nothing brownout")
{
	ScenarioDefinition scenario = economyScenario();
	// One Solar Panel (20) for 24 units of demand.
	for (auto it = scenario.initial_buildings.begin(); it != scenario.initial_buildings.end(); ++it)
		if (it->type_id == "solar_panel")
		{
			scenario.initial_buildings.erase(it);
			break;
		}
	ColonySimulation simulation;
	if (!start(simulation, scenario))
		return;
	simulation.tick(dt);
	CHECK(!simulation.getUtilities().powered);
	CHECK_EQ(simulation.powerShortage(), std::string("demand 24 > generation 20"));
	run(simulation, 1.0f);
	const BuildingRecord* oxygenator = first(simulation, BuildingType::Oxygenator);
	CHECK(oxygenator->status == BuildingStatus::NoPower);
	CHECK(oxygenator->status_text.find("demand 24 > generation 20") != std::string::npos);
	CHECK(oxygenator->status_text.find("switch a consumer off") != std::string::npos);

	CHECK(setEnabled(simulation, BuildingType::CopperMine, false));
	simulation.tick(dt);
	CHECK(simulation.getUtilities().powered);
	CHECK(simulation.powerShortage().empty());
	CHECK_NEAR(simulation.getUtilities().power_demand, 20.0f, 1e-4);
	run(simulation, 1.0f);
	CHECK(oxygenator->operational);
	CHECK(first(simulation, BuildingType::IronMine)->powered);
}

TEST_CASE("economy: a saturated Storage recovers with a new Storage and the on/off switch")
{
	// Full of Steel and vegetables, no ore and no Components: the copper chain cannot start
	// and Aurite is stuck. This is the economy failure of plan P08's risk.
	ScenarioDefinition scenario = economyScenario();
	scenario.initial_inventory = amounts({ { ResourceType::Steel, 300 }, { ResourceType::Vegetables, 100 } });
	ColonySimulation simulation;
	if (!start(simulation, scenario))
		return;
	CHECK(simulation.apply(GameCommand::setInfiniteNeeds(true)).accepted);
	run(simulation, 60.0f);
	const Inventory& inventory = simulation.getInventory();
	CHECK_EQ(inventory.get(ResourceType::Aurite), 0);
	CHECK(first(simulation, BuildingType::CopperMine)->status == BuildingStatus::StorageFull);

	// The player switches the Greenhouse and the Iron Mine off and builds a fifth Storage
	// (paid with Steel, which also frees 5 units at once).
	CHECK(setEnabled(simulation, BuildingType::Greenhouse, false));
	CHECK(setEnabled(simulation, BuildingType::IronMine, false));
	const CommandResult placed = simulation.apply(GameCommand::placeBuilding(BuildingType::Storage, Cell{ 46, 32 }, 0));
	CHECK(placed.accepted);
	CHECK_EQ(inventory.getTotal(), 395);
	run(simulation, 240.0f);
	CHECK_EQ(simulation.countStorages(), 5);
	CHECK(first(simulation, BuildingType::CopperMine)->cycles_completed > 0);
	CHECK(first(simulation, BuildingType::CopperProcessor)->cycles_completed > 0);
	CHECK(inventory.get(ResourceType::Aurite) > 0);
	CHECK(inventory.getTotal() <= inventory.getCapacity());
}

namespace
{
	// A simple player: every 5 s, keep the iron and copper chains balanced and the
	// vegetables under 40 with the on/off switch (plan P08 item 7).
	void playerPolicy(ColonySimulation& simulation)
	{
		const Inventory& inventory = simulation.getInventory();
		const int iron = inventory.get(ResourceType::IronOre) + inventory.get(ResourceType::Steel);
		const int copper = inventory.get(ResourceType::CopperOre) + inventory.get(ResourceType::Components);
		const auto set = [&simulation](BuildingType type, bool on) {
			const BuildingRecord* building = first(simulation, type);
			if (building && building->enabled != on)
				simulation.apply(GameCommand::setBuildingEnabled(building->id, on));
		};
		set(BuildingType::IronMine, iron <= copper + 10);
		set(BuildingType::CopperMine, copper <= iron + 10);
		set(BuildingType::Greenhouse, inventory.get(ResourceType::Vegetables) < 40);
	}
}

TEST_CASE("economy: acceptance - 300 Aurite through normal mining and processing")
{
	ColonySimulation simulation;
	if (!start(simulation, economyScenario()))
		return;
	const Inventory& inventory = simulation.getInventory();
	double reached = -1.0;
	bool over_capacity = false;
	for (int second = 0; second < 3600 && reached < 0.0; ++second)
	{
		if (second % 5 == 0)
			playerPolicy(simulation);
		run(simulation, 1.0f);
		over_capacity = over_capacity || inventory.getTotal() > inventory.getCapacity();
		if (inventory.get(ResourceType::Aurite) >= 300)
			reached = simulation.getSimulationTime();
	}
	std::cerr << "    300 Aurite at " << reached << " s; " << simulation.countLiving() << " alive" << std::endl;
	CHECK(reached > 0.0);
	CHECK(!over_capacity);
	CHECK_EQ(simulation.countLiving(), 16);
	// The Haven Beacon can now be paid in Aurite.
	const CommandResult beacon = simulation.apply(GameCommand::placeBuilding(BuildingType::HavenBeacon, Cell{ 20, 44 }, 0));
	CHECK(beacon.accepted);
	if (!beacon.accepted)
		std::cerr << "    beacon: " << beacon.detail << std::endl;
}

TEST_CASE("economy: long runs are deterministic")
{
	ColonySimulation a;
	ColonySimulation b;
	if (!start(a, economyScenario()) || !start(b, economyScenario()))
		return;
	for (int second = 0; second < 600; ++second)
	{
		if (second % 5 == 0)
		{
			playerPolicy(a);
			playerPolicy(b);
		}
		run(a, 1.0f);
		run(b, 1.0f);
	}
	for (std::size_t i = 0; i < resource_type_count; ++i)
		CHECK_EQ(a.getInventory().getAmounts().values[i], b.getInventory().getAmounts().values[i]);
	CHECK_EQ(a.getColonists().size(), b.getColonists().size());
	for (std::size_t i = 0; i < a.getColonists().size(); ++i)
	{
		CHECK(a.getColonists()[i].last_cell == b.getColonists()[i].last_cell);
		CHECK(a.getColonists()[i].state == b.getColonists()[i].state);
	}
	for (std::size_t i = 0; i < a.getBuildings().size(); ++i)
		CHECK_EQ(a.getBuildings()[i].cycles_completed, b.getBuildings()[i].cycles_completed);
}

TEST_CASE("economy: Engineers run the Aurite Processor, Miners never do")
{
	ScenarioDefinition scenario = economyScenario();
	scenario.initial_inventory = amounts({ { ResourceType::Steel, 30 }, { ResourceType::Components, 30 } });
	ColonySimulation simulation;
	if (!start(simulation, scenario))
		return;
	CHECK(simulation.apply(GameCommand::setInfiniteNeeds(true)).accepted);
	isolateAurite(simulation);
	run(simulation, 60.0f);
	const BuildingRecord* processor = first(simulation, BuildingType::AuriteProcessor);
	CHECK(processor->cycles_completed > 0);
	int engineers = 0;
	for (ColonistId owner : processor->slots)
	{
		if (owner == INVALID_COLONIST)
			continue;
		const ColonistRecord* worker = simulation.findColonist(owner);
		CHECK(worker && worker->job == Job::Engineer);
		++engineers;
	}
	CHECK_EQ(engineers, 2);   // both Engineers of the scenario; Miners stay idle
	for (const ColonistRecord& colonist : simulation.getColonists())
		if (colonist.job == Job::Miner)
			CHECK(!colonist.reservation.active());
	// perPresentWorker: two present Engineers make two Aurite every 5 s.
	CHECK_EQ(simulation.countPresentWorkers(*processor), 2);
	const long long before = processor->cycles_completed;
	run(simulation, 20.0f);
	CHECK_NEAR(static_cast<double>(processor->cycles_completed - before), 8.0, 1.0);
}

TEST_CASE("economy: construction first - an Engineer leaves the Aurite Processor for a blueprint and comes back")
{
	ScenarioDefinition scenario = economyScenario();
	scenario.initial_inventory = amounts({ { ResourceType::Steel, 60 }, { ResourceType::Components, 60 } });
	ColonySimulation simulation;
	if (!start(simulation, scenario))
		return;
	CHECK(simulation.apply(GameCommand::setInfiniteNeeds(true)).accepted);
	isolateAurite(simulation);
	run(simulation, 40.0f);
	const BuildingRecord* processor = first(simulation, BuildingType::AuriteProcessor);
	CHECK_EQ(simulation.countPresentWorkers(*processor), 2);

	// A Storage blueprint: one Engineer is called away at once (same revision), the other keeps
	// processing.
	const CommandResult placed = simulation.apply(GameCommand::placeBuilding(BuildingType::Storage, Cell{ 46, 32 }, 0));
	CHECK(placed.accepted);
	if (!placed.accepted)
		return;
	const BuildingId blueprint = placed.buildings.front();
	processor = first(simulation, BuildingType::AuriteProcessor);   // placing reallocates the records
	run(simulation, 1.0f);
	const BuildingRecord* site = simulation.findBuilding(blueprint);
	CHECK_EQ(simulation.countReservedBuilders(*site), 1);
	CHECK_EQ(simulation.countReservedWorkers(*processor), 1);
	bool called = false;
	for (const ColonistRecord& colonist : simulation.getColonists())
		called = called || (colonist.reservation.construction && colonist.reservation.building == blueprint);
	CHECK(called);

	// It is built, then both Engineers are back at the processor.
	for (int i = 0; i < 30 * 120 && !site->isComplete(); ++i)
		simulation.tick(dt);
	CHECK(site->isComplete());
	run(simulation, 30.0f);
	CHECK_EQ(simulation.countPresentWorkers(*processor), 2);
}

TEST_CASE("economy: an Engineer that cannot reach a blueprint keeps processing")
{
	ScenarioDefinition scenario = economyScenario();
	scenario.initial_inventory = amounts({ { ResourceType::Steel, 60 }, { ResourceType::Components, 60 } });
	ColonySimulation simulation;
	if (!start(simulation, scenario))
		return;
	CHECK(simulation.apply(GameCommand::setInfiniteNeeds(true)).accepted);
	isolateAurite(simulation);
	run(simulation, 40.0f);
	const BuildingRecord* processor = first(simulation, BuildingType::AuriteProcessor);
	CHECK_EQ(simulation.countPresentWorkers(*processor), 2);
	// Close the only door: a Solar Panel blueprint outside cannot be reached, so nobody is
	// called away and production never stops (no release/re-take loop).
	CHECK(simulation.setDoorOpen(0, false));
	CHECK(simulation.apply(GameCommand::placeBuilding(BuildingType::SolarPanel, Cell{ 52, 50 }, 0)).accepted);
	processor = first(simulation, BuildingType::AuriteProcessor);   // placing reallocates the records
	const long long cycles = processor->cycles_completed;
	for (int second = 0; second < 30; ++second)
	{
		run(simulation, 1.0f);
		CHECK_EQ(simulation.countPresentWorkers(*processor), 2);
	}
	CHECK(processor->cycles_completed > cycles);
}
