// P07 paid construction (headless): build orders pay once at placement, blueprints block
// their footprint, one Engineer builds while present and keeps the progress when
// interrupted, mines need their deposit, corridors are dragged as 2-cell strips that grow
// from the network, no placement encloses part of the outside, the construction suit
// check, and the shipped 12-colonist start can bootstrap its base without cheats.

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

	ScenarioDefinition loadScenario(const char* path)
	{
		const ScenarioLoadResult loaded = ScenarioLoader().load(path);
		if (!loaded)
			test::fail(__FILE__, __LINE__, loaded.error->describe());
		return loaded.scenario;
	}

	bool start(ColonySimulation& simulation, const ScenarioDefinition& scenario)
	{
		std::string error;
		if (!simulation.initialize(scenario, shippedDefinitions(), error))
		{
			test::fail(__FILE__, __LINE__, error);
			return false;
		}
		return true;
	}

	bool startShipped(ColonySimulation& simulation)
	{
		return start(simulation, loadScenario("data/arkfall/scenario.json"));
	}

	void run(ColonySimulation& simulation, float seconds)
	{
		const int ticks = static_cast<int>(seconds * 30.0f + 0.5f);
		for (int i = 0; i < ticks; ++i)
			simulation.tick(dt);
	}

	bool runUntilComplete(ColonySimulation& simulation, BuildingId id, float max_seconds)
	{
		const int ticks = static_cast<int>(max_seconds * 30.0f);
		for (int i = 0; i < ticks; ++i)
		{
			const BuildingRecord* building = simulation.findBuilding(id);
			if (building && building->isComplete())
				return true;
			simulation.tick(dt);
		}
		const BuildingRecord* building = simulation.findBuilding(id);
		return building && building->isComplete();
	}

	BuildingId placeOk(ColonySimulation& simulation, BuildingType type, Cell origin, int turns)
	{
		const CommandResult result = simulation.apply(GameCommand::placeBuilding(type, origin, turns));
		if (!result.accepted || result.buildings.size() != 1)
		{
			test::fail(__FILE__, __LINE__, "placement refused: " + result.detail);
			return INVALID_BUILDING;
		}
		return result.buildings.front();
	}

	const ColonistRecord* builderOf(const ColonySimulation& simulation, BuildingId id)
	{
		for (const ColonistRecord& colonist : simulation.getColonists())
			if (colonist.reservation.active() && colonist.reservation.construction && colonist.reservation.building == id)
				return &colonist;
		return nullptr;
	}
}

TEST_CASE("construction: corridor drag cells follow the chosen orientation and lane side")
{
	// Horizontal (R even): along X, lanes stacked in Z; the cursor is projected on X.
	const std::vector<Cell> along_x = corridorDragCells(Cell{ 10, 10 }, Cell{ 13, 11 }, true, 1);
	CHECK_EQ(along_x.size(), static_cast<std::size_t>(8));
	CHECK(along_x[0] == (Cell{ 10, 10 }));
	CHECK(along_x[1] == (Cell{ 10, 11 }));
	CHECK(along_x[6] == (Cell{ 13, 10 }));
	CHECK(along_x[7] == (Cell{ 13, 11 }));
	// Vertical (R odd): along Z, lanes side by side in X, second lane on -X.
	const std::vector<Cell> along_z = corridorDragCells(Cell{ 10, 10 }, Cell{ 9, 7 }, false, -1);
	CHECK_EQ(along_z.size(), static_cast<std::size_t>(8));
	CHECK(along_z[0] == (Cell{ 10, 10 }));
	CHECK(along_z[1] == (Cell{ 9, 10 }));
	CHECK(along_z[7] == (Cell{ 9, 7 }));
	// The orientation wins over the drag direction: a mostly sideways drag on a vertical
	// strip only uses its Z component.
	const std::vector<Cell> sideways = corridorDragCells(Cell{ 10, 10 }, Cell{ 20, 12 }, false, 1);
	CHECK_EQ(sideways.size(), static_cast<std::size_t>(6));
	CHECK(sideways[1] == (Cell{ 11, 10 }));
	CHECK(sideways[4] == (Cell{ 10, 12 }));
	// Before dragging: one 2-cell row, one above the other or left and right.
	const std::vector<Cell> row_h = corridorDragCells(Cell{ 5, 5 }, Cell{ 5, 5 }, true, 1);
	const std::vector<Cell> row_v = corridorDragCells(Cell{ 5, 5 }, Cell{ 5, 5 }, false, 1);
	CHECK_EQ(row_h.size(), static_cast<std::size_t>(2));
	CHECK(row_h[1] == (Cell{ 5, 6 }));
	CHECK(row_v[1] == (Cell{ 6, 5 }));
}

TEST_CASE("construction: placement pays once, blocks the footprint and leaves a blueprint")
{
	ColonySimulation simulation;
	if (!startShipped(simulation))
		return;
	const NavigationGrid& grid = simulation.getGrid();
	const std::uint64_t revision = grid.getRevision();
	const BuildingId panel = placeOk(simulation, BuildingType::SolarPanel, Cell{ 12, 36 }, 0);
	const BuildingRecord* record = simulation.findBuilding(panel);
	CHECK(record && !record->isComplete());
	CHECK_EQ(simulation.getInventory().get(ResourceType::Steel), 55);
	CHECK_EQ(simulation.getInventory().get(ResourceType::Components), 19);
	CHECK(grid.isBlocked(Cell{ 12, 36 }) && grid.isBlocked(Cell{ 13, 37 }));
	CHECK(grid.getRevision() != revision);
	// A blueprint generates nothing yet.
	simulation.tick(dt);
	CHECK_EQ(simulation.getUtilities().power_generated, 0.0f);

	// Same place again: occupied, nothing paid.
	const CommandResult again = simulation.apply(GameCommand::placeBuilding(BuildingType::SolarPanel, Cell{ 12, 36 }, 0));
	CHECK(!again.accepted);
	CHECK_EQ(again.code, std::string("occupied"));
	CHECK_EQ(simulation.getInventory().get(ResourceType::Steel), 55);

	// The Haven Beacon costs 300 Aurite: refused before anything changes.
	const CommandResult beacon = simulation.apply(GameCommand::placeBuilding(BuildingType::HavenBeacon, Cell{ 40, 40 }, 0));
	CHECK(!beacon.accepted);
	CHECK_EQ(beacon.code, std::string("cannot_afford"));
	CHECK(!grid.isBlocked(Cell{ 40, 40 }));

	// A footprint on a colonist is refused.
	const CommandResult crowd = simulation.apply(GameCommand::placeBuilding(BuildingType::Storage, Cell{ 16, 30 }, 0));
	CHECK(!crowd.accepted);
}

TEST_CASE("construction: one Engineer builds while present; the building works from the next tick")
{
	ColonySimulation simulation;
	if (!startShipped(simulation))
		return;
	const BuildingId panel = placeOk(simulation, BuildingType::SolarPanel, Cell{ 12, 36 }, 0);
	simulation.tick(dt);
	const ColonistRecord* builder = builderOf(simulation, panel);
	CHECK(builder != nullptr);
	if (!builder)
		return;
	CHECK(builder->job == Job::Engineer);
	// Exactly one construction slot: no other colonist holds it.
	int holders = 0;
	for (const ColonistRecord& colonist : simulation.getColonists())
		holders += colonist.reservation.building == panel ? 1 : 0;
	CHECK_EQ(holders, 1);
	CHECK_EQ(simulation.findBuilding(panel)->construction_progress, 0.0f); // still walking

	CHECK(runUntilComplete(simulation, panel, 60.0f));
	const BuildingRecord* record = simulation.findBuilding(panel);
	CHECK(record->isComplete());
	CHECK(!builderOf(simulation, panel));
	CHECK(simulation.getUtilities().power_generated == 0.0f); // snapshot taken before completion
	simulation.tick(dt);
	CHECK_EQ(simulation.getUtilities().power_generated, 20.0f);
}

TEST_CASE("construction: progress is kept when the Engineer is interrupted")
{
	ColonySimulation simulation;
	if (!startShipped(simulation))
		return;
	const BuildingId door = placeOk(simulation, BuildingType::ExitDoor, Cell{ 22, 30 }, 3);
	// Walk there and build for a while.
	float progress = 0.0f;
	for (int i = 0; i < 30 * 60 && progress < 4.0f; ++i)
	{
		simulation.tick(dt);
		progress = simulation.findBuilding(door)->construction_progress;
	}
	CHECK(progress >= 4.0f);
	const ColonistRecord* builder = builderOf(simulation, door);
	CHECK(builder != nullptr);
	if (!builder)
		return;
	const ColonistId first = builder->id;
	// Role change releases the slot (C6.1): the progress stays on the blueprint.
	CHECK(simulation.apply(GameCommand::assignJob(first, Job::Miner)).accepted);
	CHECK(!builderOf(simulation, door) || builderOf(simulation, door)->id != first);
	CHECK_NEAR(simulation.findBuilding(door)->construction_progress, progress, 1e-4);
	simulation.tick(dt);
	CHECK(simulation.findBuilding(door)->construction_progress >= progress - 1e-4f);
	// Another Engineer finishes it; the zones change only now.
	CHECK(simulation.getGrid().getZone(Cell{ 23, 30 }) == Zone::Outside);
	CHECK_EQ(simulation.getGrid().getDoorCount(), static_cast<std::size_t>(0));
	CHECK(runUntilComplete(simulation, door, 60.0f));
	CHECK(simulation.getGrid().getZone(Cell{ 23, 30 }) == Zone::Inside);
	CHECK_EQ(simulation.getGrid().getDoorCount(), static_cast<std::size_t>(1));
}

TEST_CASE("construction: mines must cover a free deposit of their resource")
{
	ColonySimulation simulation;
	if (!startShipped(simulation))
		return;
	CHECK_EQ(simulation.validateConstruction(BuildingType::IronMine, Cell{ 54, 11 }, 0).code, std::string("wrong_deposit"));
	CHECK_EQ(simulation.validateConstruction(BuildingType::IronMine, Cell{ 30, 50 }, 0).code, std::string("needs_deposit"));
	CHECK_EQ(simulation.validateConstruction(BuildingType::SolarPanel, Cell{ 7, 11 }, 0).code, std::string("deposit_in_the_way"));
	CHECK(simulation.validateConstruction(BuildingType::CopperMine, Cell{ 55, 12 }, 0).valid);
	placeOk(simulation, BuildingType::IronMine, Cell{ 8, 12 }, 0);
	// The deposit is taken by the first mine, even as a blueprint.
	CHECK(!simulation.validateConstruction(BuildingType::IronMine, Cell{ 8, 12 }, 0).valid);
}

TEST_CASE("construction: deposits cover 4 x 4 cells and a mine must cover all of them")
{
	ColonySimulation simulation;
	if (!startShipped(simulation))
		return;
	// Iron deposit anchored at (8, 12): cells (8..11, 12..15) are blocked.
	const DepositDefinition& iron = simulation.getScenario().deposits.front();
	CHECK_EQ(iron.cells().size(), static_cast<std::size_t>(16));
	for (Cell cell : iron.cells())
		CHECK(simulation.getGrid().isBlocked(cell));
	CHECK(!simulation.getGrid().isBlocked(Cell{ 12, 12 }));
	CHECK(iron.contains(Cell{ 11, 15 }) && !iron.contains(Cell{ 12, 15 }));
	// A 4 x 4 mine must sit exactly on the deposit: one cell off covers only part of it.
	const PlacementResult half = simulation.validateConstruction(BuildingType::IronMine, Cell{ 9, 12 }, 0);
	CHECK_EQ(half.code, std::string("needs_deposit"));
	CHECK(half.reason.find("whole") != std::string::npos);
	CHECK_EQ(simulation.validateConstruction(BuildingType::SolarPanel, Cell{ 11, 15 }, 0).code, std::string("deposit_in_the_way"));
	CHECK(simulation.validateConstruction(BuildingType::IronMine, Cell{ 8, 12 }, 0).valid);

	// The info popup reads who mines it.
	CHECK_EQ(std::string(ColonySimulation::depositLabel(DepositType::Iron)), std::string("Iron Deposit"));
	CHECK(ColonySimulation::depositOre(DepositType::Copper) == ResourceType::CopperOre);
	CHECK(simulation.mineOnDeposit(0) == nullptr);
	const BuildingId mine = placeOk(simulation, BuildingType::IronMine, Cell{ 8, 12 }, 0);
	CHECK(simulation.mineOnDeposit(0) && simulation.mineOnDeposit(0)->id == mine);
	CHECK(simulation.mineOnDeposit(1) == nullptr);
}

TEST_CASE("construction: corridor strips grow from the network and are paid in full")
{
	ColonySimulation simulation;
	if (!startShipped(simulation))
		return;
	// Not joined to anything: every cell is invalid.
	const CorridorStripPreview loose = simulation.previewCorridorStrip(Cell{ 40, 40 }, Cell{ 44, 40 }, true, 1);
	CHECK(!loose.valid);
	CHECK(loose.valid_cells.empty());
	CHECK_EQ(loose.code, std::string("needs_network"));

	// A planned Exit Door is part of the network: the strip may start next to its chamber.
	placeOk(simulation, BuildingType::ExitDoor, Cell{ 22, 30 }, 3);
	const CorridorStripPreview strip = simulation.previewCorridorStrip(Cell{ 25, 30 }, Cell{ 30, 30 }, true, 1);
	CHECK(strip.valid);
	CHECK_EQ(strip.valid_cells.size(), static_cast<std::size_t>(12));
	CHECK_EQ(strip.cost[ResourceType::Steel], 12);
	// The other direction from the chamber would cover the airlock itself.
	const CorridorStripPreview back = simulation.previewCorridorStrip(Cell{ 25, 30 }, Cell{ 20, 30 }, true, 1);
	CHECK(back.results[0].valid);
	CHECK(!back.results[2].valid);

	const int steel_before = simulation.getInventory().get(ResourceType::Steel);
	const CommandResult placed = simulation.apply(GameCommand::placeCorridorStrip(Cell{ 25, 30 }, Cell{ 30, 30 }, true, 1));
	CHECK(placed.accepted);
	CHECK_EQ(placed.buildings.size(), static_cast<std::size_t>(12));
	CHECK_EQ(simulation.getInventory().get(ResourceType::Steel), steel_before - 12);
	// Blueprints are walkable and still outside.
	CHECK(simulation.getGrid().isWalkable(Cell{ 27, 31 }));
	CHECK(simulation.getGrid().getZone(Cell{ 27, 31 }) == Zone::Outside);
	// A dome may now use a planned corridor cell as its entrance.
	CHECK(simulation.validateConstruction(BuildingType::Storage, Cell{ 26, 32 }, 0).valid);

	// Too expensive as a whole: rejected, nothing paid.
	ScenarioDefinition poor = loadScenario("data/arkfall/scenario.json");
	poor.initial_inventory = ResourceAmounts();
	poor.initial_inventory[ResourceType::Steel] = 8;
	ColonySimulation broke;
	if (!start(broke, poor))
		return;
	placeOk(broke, BuildingType::ExitDoor, Cell{ 22, 30 }, 3);   // 5 Steel, 3 left
	const CommandResult refused = broke.apply(GameCommand::placeCorridorStrip(Cell{ 25, 30 }, Cell{ 26, 30 }, true, 1));
	CHECK(!refused.accepted);
	CHECK_EQ(refused.code, std::string("cannot_afford"));
	CHECK_EQ(broke.getInventory().get(ResourceType::Steel), 3);
	CHECK(broke.apply(GameCommand::placeCorridorStrip(Cell{ 25, 30 }, Cell{ 25, 30 }, true, 1)).accepted); // 2 cells
	CHECK_EQ(broke.getInventory().get(ResourceType::Steel), 1);
}

TEST_CASE("construction: a strip dragged beside a corridor keeps both lanes")
{
	ScenarioDefinition scenario = loadScenario("data/arkfall/dev/survival.json");
	ColonySimulation simulation;
	if (!start(simulation, scenario))
		return;
	// The corridor runs x 25..38 on z 30..31. Dragging east on z 29 with the second lane on
	// z 30: the z 29 cell of each row joins through the z 30 cell of the same row.
	const CorridorStripPreview strip = simulation.previewCorridorStrip(Cell{ 39, 29 }, Cell{ 44, 29 }, true, 1);
	CHECK(strip.valid);
	CHECK_EQ(strip.valid_cells.size(), strip.cells.size());
	CHECK(!strip.valid_cells.empty() && strip.valid_cells.front() == (Cell{ 39, 29 }));
}

TEST_CASE("construction: nothing may enclose part of the outside that holds a target")
{
	ColonySimulation simulation;
	if (!startShipped(simulation))
		return;
	// A ring around the iron deposit (8, 12) cuts it off from the rest of the outside.
	std::vector<Cell> ring;
	for (int x = 6; x <= 10; ++x)
	{
		ring.push_back(Cell{ x, 10 });
		ring.push_back(Cell{ x, 14 });
	}
	for (int z = 11; z <= 13; ++z)
	{
		ring.push_back(Cell{ 6, z });
		ring.push_back(Cell{ 10, z });
	}
	CHECK(!simulation.enclosureProblem(ring, {}).empty());
	CHECK(simulation.enclosureProblem(ring, {}).find("cut off") != std::string::npos);
	// The same ring around empty ground encloses nothing that matters.
	std::vector<Cell> empty_ring;
	for (const Cell cell : ring)
		empty_ring.push_back(Cell{ cell.x + 30, cell.z + 30 });
	CHECK(simulation.enclosureProblem(empty_ring, {}).empty());
	// ... unless a new building's access cell would be inside it.
	CHECK(!simulation.enclosureProblem(empty_ring, { Cell{ 38, 42 } }).empty());
	// A colonist outside counts as a target too.
	std::vector<Cell> around_colonist;
	for (int x = 15; x <= 17; ++x)
	{
		around_colonist.push_back(Cell{ x, 29 });
		around_colonist.push_back(Cell{ x, 31 });
	}
	around_colonist.push_back(Cell{ 15, 30 });
	around_colonist.push_back(Cell{ 17, 30 });
	CHECK(!simulation.enclosureProblem(around_colonist, {}).empty());
}

TEST_CASE("construction: the suit check refuses outdoor blueprints only while the base has oxygen")
{
	// dev/survival.json has a covered base (powered Oxygenator with water).
	ScenarioDefinition covered = loadScenario("data/arkfall/dev/survival.json");
	for (InitialColonistDefinition& colonist : covered.initial_colonists)
		colonist.needs = NeedValues();
	covered.initial_colonists.back().needs.oxygen = 21.0f;   // the Engineer, outside
	ColonySimulation simulation;
	if (!start(simulation, covered))
		return;
	const BuildingId far_panel = placeOk(simulation, BuildingType::SolarPanel, Cell{ 50, 50 }, 0);
	simulation.tick(dt);
	CHECK(simulation.getUtilities().oxygen_covered);
	const ColonistRecord* engineer = simulation.findColonist(4);
	CHECK(!builderOf(simulation, far_panel));
	CHECK(engineer->status.find("suit oxygen too low to build") != std::string::npos);

	// Without base oxygen, staying inside would not save it: the check is skipped.
	ScenarioDefinition uncovered = covered;
	uncovered.initial_buildings.erase(std::remove_if(uncovered.initial_buildings.begin(), uncovered.initial_buildings.end(),
		[](const InitialBuildingDefinition& b) { return b.type_id == "oxygenator"; }), uncovered.initial_buildings.end());
	ColonySimulation no_air;
	if (!start(no_air, uncovered))
		return;
	const BuildingId panel = placeOk(no_air, BuildingType::SolarPanel, Cell{ 50, 50 }, 0);
	no_air.tick(dt);
	CHECK(!no_air.getUtilities().oxygen_covered);
	const ColonistRecord* builder = builderOf(no_air, panel);
	CHECK(builder != nullptr && builder->id == 4);
}

TEST_CASE("construction: a dome is built from an inside entrance candidate when it has one")
{
	ScenarioDefinition scenario = loadScenario("data/arkfall/dev/survival.json");
	for (InitialColonistDefinition& colonist : scenario.initial_colonists)
		colonist.needs = NeedValues();
	ColonySimulation simulation;
	if (!start(simulation, scenario))
		return;
	// Copper Processor (4 x 4) at (31, 26), south of the corridor: candidates (32, 30) and
	// (33, 30) on the corridor, the other six outside.
	const BuildingId dome = placeOk(simulation, BuildingType::CopperProcessor, Cell{ 31, 26 }, 0);
	const BuildingRecord* record = simulation.findBuilding(dome);
	CHECK(std::find(record->access_cells.begin(), record->access_cells.end(), Cell{ 35, 27 }) != record->access_cells.end());
	const std::vector<Cell> cells = simulation.constructionCells(*record);
	CHECK_EQ(cells.size(), static_cast<std::size_t>(2));
	CHECK(!cells.empty() && cells.front() == (Cell{ 32, 30 }));
	CHECK(simulation.getGrid().isBlocked(Cell{ 32, 27 }));   // blocked while a blueprint
	CHECK(runUntilComplete(simulation, dome, 120.0f));
	CHECK(!simulation.getGrid().isBlocked(Cell{ 32, 27 }));  // a walkable room once complete
	CHECK(simulation.getGrid().getZone(Cell{ 32, 27 }) == Zone::Inside);
}

TEST_CASE("construction: the shipped start bootstraps its base from cargo (acceptance)")
{
	ColonySimulation simulation;
	if (!startShipped(simulation))
		return;
	// Bootstrap order (plan E3): power, water, the airlock, a corridor, air, Storage, then
	// the iron chain. Every order is paid from the 60 Steel / 20 Components cargo.
	std::vector<BuildingId> ids;
	ids.push_back(placeOk(simulation, BuildingType::SolarPanel, Cell{ 12, 36 }, 0));
	ids.push_back(placeOk(simulation, BuildingType::WaterExtractor, Cell{ 12, 40 }, 0));
	ids.push_back(placeOk(simulation, BuildingType::ExitDoor, Cell{ 22, 30 }, 3));
	const CommandResult corridor = simulation.apply(GameCommand::placeCorridorStrip(Cell{ 25, 30 }, Cell{ 34, 30 }, true, 1));
	CHECK(corridor.accepted);
	ids.insert(ids.end(), corridor.buildings.begin(), corridor.buildings.end());
	ids.push_back(placeOk(simulation, BuildingType::Oxygenator, Cell{ 26, 26 }, 0));
	ids.push_back(placeOk(simulation, BuildingType::Storage, Cell{ 26, 32 }, 0));
	ids.push_back(placeOk(simulation, BuildingType::IronMine, Cell{ 8, 12 }, 0));
	ids.push_back(placeOk(simulation, BuildingType::IronProcessor, Cell{ 31, 32 }, 0));
	CHECK_EQ(simulation.getInventory().get(ResourceType::Steel), 5);
	CHECK_EQ(simulation.getInventory().get(ResourceType::Components), 13);

	// Four Engineers finish everything well before the first needs become urgent (~11 min).
	bool all_complete = false;
	float elapsed = 0.0f;
	while (!all_complete && elapsed < 600.0f)
	{
		run(simulation, 1.0f);
		elapsed += 1.0f;
		all_complete = std::all_of(ids.begin(), ids.end(), [&](BuildingId id) {
			const BuildingRecord* b = simulation.findBuilding(id);
			return b && b->isComplete();
		});
	}
	CHECK(all_complete);
	CHECK(elapsed < 600.0f);
	CHECK(!simulation.usesCargoCapacity());
	CHECK_EQ(simulation.getInventory().getCapacity(), 100);

	// The chain runs: power covers the demand, the base has air, and Steel is made again.
	run(simulation, 120.0f);
	CHECK(simulation.getUtilities().powered);
	CHECK(simulation.getUtilities().oxygen_capacity == 25);
	CHECK(simulation.getInventory().get(ResourceType::Steel) > 5);
	// Everyone survives the first thirst and hunger (Storage, water and vegetables exist).
	run(simulation, 900.0f);
	CHECK_EQ(simulation.countLiving(), 12);
}

TEST_CASE("dev tools: F1 makes building free, F2 keeps every need at 100")
{
	ColonySimulation simulation;
	if (!startShipped(simulation))
		return;
	// F1: the 300-Aurite Haven Beacon is placed without touching the inventory.
	CHECK(simulation.apply(GameCommand::setInfiniteResources(true)).accepted);
	CHECK(simulation.hasInfiniteResources());
	const ResourceAmounts before = simulation.getInventory().getAmounts();
	placeOk(simulation, BuildingType::HavenBeacon, Cell{ 40, 40 }, 0);
	placeOk(simulation, BuildingType::ExitDoor, Cell{ 22, 30 }, 3);
	CHECK(simulation.apply(GameCommand::placeCorridorStrip(Cell{ 25, 30 }, Cell{ 30, 30 }, true, 1)).accepted);
	CHECK(simulation.getInventory().getAmounts() == before);
	// Off again: costs apply.
	CHECK(simulation.apply(GameCommand::setInfiniteResources(false)).accepted);
	CHECK_EQ(simulation.apply(GameCommand::placeBuilding(BuildingType::HavenBeacon, Cell{ 40, 52 }, 0)).code, std::string("cannot_afford"));

	// F2: needs refill at once and never drain, outside included.
	ScenarioDefinition scenario = loadScenario("data/arkfall/scenario.json");
	scenario.initial_colonists.front().needs.thirst = 10.0f;
	ColonySimulation needs;
	if (!start(needs, scenario))
		return;
	CHECK(needs.apply(GameCommand::setInfiniteNeeds(true)).accepted);
	run(needs, 60.0f);
	for (const ColonistRecord& colonist : needs.getColonists())
	{
		CHECK_EQ(colonist.needs.hunger, 100.0f);
		CHECK_EQ(colonist.needs.thirst, 100.0f);
		CHECK_EQ(colonist.needs.oxygen, 100.0f);
	}
	CHECK(needs.apply(GameCommand::setInfiniteNeeds(false)).accepted);
	run(needs, 10.0f);
	CHECK(needs.getColonists().front().needs.thirst < 100.0f);
}

TEST_CASE("construction: a vertical corridor strip has its lanes left and right")
{
	ColonySimulation simulation;
	if (!startShipped(simulation))
		return;
	// Airlock at (22, 30) turned 270 deg: its chamber (23..24, 30..31) opens east at x = 25.
	placeOk(simulation, BuildingType::ExitDoor, Cell{ 22, 30 }, 3);
	// Vertical strip from the chamber's east side going south: lanes x 25 and 26.
	const CommandResult placed = simulation.apply(GameCommand::placeCorridorStrip(Cell{ 25, 30 }, Cell{ 25, 26 }, false, 1));
	CHECK(placed.accepted);
	CHECK_EQ(placed.buildings.size(), static_cast<std::size_t>(10));
	for (BuildingId id : placed.buildings)
	{
		const BuildingRecord* cell = simulation.findBuilding(id);
		CHECK(cell && (cell->origin.x == 25 || cell->origin.x == 26));
		CHECK(cell && cell->origin.z >= 26 && cell->origin.z <= 30);
	}
}
