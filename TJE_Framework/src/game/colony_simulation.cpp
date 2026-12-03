#include "colony_simulation.h"

#include "world_transform.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace
{
	std::string cellText(Cell cell)
	{
		return "(" + std::to_string(cell.x) + ", " + std::to_string(cell.z) + ")";
	}

	const char* roleName(Job job)
	{
		switch (job)
		{
		case Job::Engineer: return "Engineer";
		case Job::Miner: return "Miner";
		case Job::Farmer: return "Farmer";
		}
		return "colonist";
	}

	bool containsCell(const std::vector<Cell>& cells, Cell cell)
	{
		return std::find(cells.begin(), cells.end(), cell) != cells.end();
	}

	// Work-seconds slack when comparing accumulated production time with a cycle, so
	// 150 ticks of 1/30 s complete a 5 s cycle despite float rounding.
	constexpr float production_epsilon = 1e-4f;
	// The one documented epsilon for flow comparisons (power and water, plan C7).
	constexpr float flow_epsilon = 1e-4f;

	constexpr NeedType need_order[need_type_count] = { NeedType::Oxygen, NeedType::Thirst, NeedType::Hunger };

	float& needRef(NeedValues& needs, NeedType need)
	{
		switch (need)
		{
		case NeedType::Hunger: return needs.hunger;
		case NeedType::Thirst: return needs.thirst;
		case NeedType::Oxygen: break;
		}
		return needs.oxygen;
	}

	std::string formatFlow(float value)
	{
		char text[32];
		std::snprintf(text, sizeof(text), "%.2f", value);
		return text;
	}

	// Power values are whole numbers in buildings.json: "12" (one decimal otherwise).
	std::string formatPower(float value)
	{
		char text[32];
		if (std::fabs(value - std::round(value)) < 1e-3f)
			std::snprintf(text, sizeof(text), "%.0f", value);
		else
			std::snprintf(text, sizeof(text), "%.1f", value);
		return text;
	}

	// "5 Steel, 2 Components" ("nothing" when empty).
	std::string costText(const ResourceAmounts& cost)
	{
		std::string text;
		for (std::size_t i = 0; i < resource_type_count; ++i)
		{
			const ResourceType type = static_cast<ResourceType>(i);
			if (cost[type] > 0)
				text += (text.empty() ? "" : ", ") + std::to_string(cost[type]) + " " + BuildingCatalog::resourceLabel(type);
		}
		return text.empty() ? std::string("nothing") : text;
	}

	bool areNeighbours(Cell a, Cell b)
	{
		return std::abs(a.x - b.x) + std::abs(a.z - b.z) == 1;
	}

	// The cells just beyond the far end of an Exit Door chamber (team decision, 29 Nov 2026):
	// the only cells through which the chamber may join the network. The inward direction
	// comes from the crossings (outside apron -> chamber).
	std::vector<Cell> airlockEndCells(const std::vector<Cell>& chamber, const std::vector<DoorPortal>& crossings)
	{
		std::vector<Cell> ends;
		if (crossings.empty())
			return ends;
		const Cell d{ crossings.front().inside.x - crossings.front().outside.x, crossings.front().inside.z - crossings.front().outside.z };
		for (Cell cell : chamber)
		{
			const Cell beyond{ cell.x + d.x, cell.z + d.z };
			if (!containsCell(chamber, beyond))
				ends.push_back(beyond);
		}
		return ends;
	}

	// Two-cell doors (team decision, 29 Nov 2026): a dome entrance candidate and the other
	// candidate next to it form one door, 2 cells wide like the corridors. Returns false
	// for a candidate without a partner.
	bool doorPartner(const std::vector<Cell>& access_cells, Cell cell, Cell& out_partner)
	{
		for (Cell other : access_cells)
			if (areNeighbours(other, cell))
			{
				out_partner = other;
				return true;
			}
		return false;
	}
}

std::vector<Cell> corridorDragCells(Cell start, Cell cursor, bool along_x, int side)
{
	// The player-chosen axis; the cursor is projected on it. One row per step along it,
	// each row = the cell on the drag line and its neighbour on `side`.
	const int dx = cursor.x - start.x;
	const int dz = cursor.z - start.z;
	const int length = std::min(along_x ? std::abs(dx) : std::abs(dz), max_corridor_drag_rows - 1);
	const int step = (along_x ? dx : dz) < 0 ? -1 : 1;
	const int lane = side < 0 ? -1 : 1;
	std::vector<Cell> cells;
	for (int i = 0; i <= length; ++i)
	{
		const Cell first = along_x ? Cell{ start.x + i * step, start.z } : Cell{ start.x, start.z + i * step };
		const Cell second = along_x ? Cell{ first.x, first.z + lane } : Cell{ first.x + lane, first.z };
		cells.push_back(first);
		cells.push_back(second);
	}
	return cells;
}

void ColonySimulation::reset()
{
	scenario = ScenarioDefinition();
	definitions = GameDefinitions();
	grid = NavigationGrid();
	colonists.clear();
	buildings.clear();
	inventory = Inventory();
	uses_cargo_capacity = true;
	infinite_resources = false;
	infinite_needs = false;
	god_mode = false;
	next_building_id = 1;
	work_revision = 0;
	utilities = UtilitySnapshot();
	utility_signature = 0;
	debug_obstacles.clear();
	simulation_time = 0.0;
	plan_timer = 0.0f;
	plan_dirty = true;
	runnable_signature = 0;
	ark_passengers = 0;
	outcome = Outcome::Playing;
	outcome_time = 0.0;
	outcome_detail.clear();
	initialized = false;
}

bool ColonySimulation::initialize(const ScenarioDefinition& definition, const GameDefinitions& game_definitions, std::string& error)
{
	reset();
	const ColonistCatalog& roles = game_definitions.colonists;
	std::vector<ColonistRecord> new_colonists;
	for (const InitialColonistDefinition& initial : definition.initial_colonists)
	{
		const ColonistRoleDefinition* role = roles.findRole(initial.job);
		if (!role)
		{
			error = "colonist " + std::to_string(initial.id) + " has a job without a role definition";
			return false;
		}
		ColonistRecord colonist;
		colonist.id = initial.id;
		colonist.job = initial.job;
		colonist.needs = initial.needs;
		colonist.move_speed = role->move_speed;
		colonist.last_cell = initial.cell;
		colonist.status = "idle";
		new_colonists.push_back(colonist);
	}

	// Display names: one unique name per colonist, handed out in stable ID order (C9.1). The
	// pool must also cover every Ark passenger (P09), who take the next names when they land.
	std::sort(new_colonists.begin(), new_colonists.end(),
		[](const ColonistRecord& a, const ColonistRecord& b) { return a.id < b.id; });
	const std::vector<std::string>& names = roles.getNames();
	const std::size_t names_needed = new_colonists.size() + static_cast<std::size_t>(std::max(definition.ark_passengers, 0));
	if (names.size() < names_needed)
	{
		error = "colonists.json: the name pool has " + std::to_string(names.size()) +
			" names but the scenario needs " + std::to_string(names_needed) + " (" + std::to_string(new_colonists.size()) +
			" colonists + " + std::to_string(definition.ark_passengers) + " Ark passengers)";
		return false;
	}
	if (definition.ark_passengers > 0 && !roles.findRole(definition.arrival_default_job))
	{
		error = std::string("/arrivalDefaultJob: ") + roleName(definition.arrival_default_job) + " has no role definition in colonists.json";
		return false;
	}
	for (std::size_t i = 0; i < new_colonists.size(); ++i)
		new_colonists[i].name = names[i];

	scenario = definition;
	definitions = game_definitions;
	grid = buildNavigationGrid(scenario);
	colonists.swap(new_colonists);
	for (ColonistRecord& colonist : colonists)
	{
		colonist.position = grid.cellCenter(colonist.last_cell);
		colonist.previous_position = colonist.position;
		colonist.has_debug_route = scenario.debug_route && scenario.debug_route->colonist_id == colonist.id;
		colonist.work_cell = colonist.last_cell;
	}

	// Initial (complete) buildings, validated with the same placement rules as P07. A
	// corridor strip is placed cell by cell, row by row from `from`, so each cell joins
	// the network through the door or an earlier cell of the strip (C5).
	for (std::size_t i = 0; i < scenario.initial_buildings.size(); ++i)
	{
		const InitialBuildingDefinition& initial = scenario.initial_buildings[i];
		const std::string pointer = "/initialBuildings/" + std::to_string(i);
		const BuildingDefinition* def = definitions.buildings.findById(initial.type_id);
		if (!def)
		{
			error = pointer + "/type: unknown building type '" + initial.type_id + "' (not in buildings.json)";
			reset();
			return false;
		}
		if (initial.is_strip && def->placement != PlacementKind::Corridor)
		{
			error = pointer + ": '" + def->id + "' is not a corridor (give origin + quarterTurns)";
			reset();
			return false;
		}
		std::vector<std::pair<Cell, int>> placements;
		std::vector<Cell> strip_cells;
		if (initial.is_strip)
			for (Cell cell : corridorStripCells(initial.strip_from, initial.strip_to))
			{
				placements.push_back({ cell, 0 });
				strip_cells.push_back(cell);
			}
		else
			placements.push_back({ initial.origin, initial.quarter_turns });
		for (const auto& [origin, quarter_turns] : placements)
		{
			const PlacementResult placement = validatePlacement(def->type, origin, quarter_turns, nullptr,
				initial.is_strip ? &strip_cells : nullptr);
			if (!placement.valid)
			{
				error = pointer + ": " + def->label + " at " + cellText(origin) + " cannot be placed: " + placement.reason;
				reset();
				return false;
			}
			addCompleteBuilding(def->type, placement, quarter_turns, origin);
		}
	}

	// The scripted debug route must be walkable now that the doors and corridors exist.
	if (scenario.debug_route)
	{
		const DebugRouteDefinition& route = *scenario.debug_route;
		const ColonistRecord* walker = findColonist(route.colonist_id);
		if (!walker)
		{
			error = "/debugRoute/colonistId: unknown colonist id " + std::to_string(route.colonist_id);
			reset();
			return false;
		}
		Cell from = walker->last_cell;
		const std::size_t legs = route.stops.size() + (route.loop ? 1 : 0);
		for (std::size_t leg = 0; leg < legs; ++leg)
		{
			const std::size_t stop_index = leg % route.stops.size();
			const Cell to = route.stops[stop_index].cell;
			if (!grid.findPath(from, to, path_scratch))
			{
				error = "/debugRoute/stops/" + std::to_string(stop_index) + "/cell: no 4-neighbour path from " +
					cellText(from) + " to " + cellText(to);
				reset();
				return false;
			}
			from = to;
		}
	}

	inventory = Inventory(scenario.initial_inventory, 0);
	recomputeCapacity();
	if (inventory.getTotal() > inventory.getCapacity())
	{
		error = "/initialInventory: " + std::to_string(inventory.getTotal()) + " items do not fit in the starting capacity of " +
			std::to_string(inventory.getCapacity());
		reset();
		return false;
	}
	ark_passengers = scenario.ark_passengers;
	initialized = true;
	return true;
}

const ColonistRecord* ColonySimulation::findColonist(ColonistId id) const
{
	for (const ColonistRecord& colonist : colonists)
		if (colonist.id == id)
			return &colonist;
	return nullptr;
}

ColonistRecord* ColonySimulation::findColonistMutable(ColonistId id)
{
	for (ColonistRecord& colonist : colonists)
		if (colonist.id == id)
			return &colonist;
	return nullptr;
}

const BuildingRecord* ColonySimulation::findBuilding(BuildingId id) const
{
	for (const BuildingRecord& building : buildings)
		if (building.id == id)
			return &building;
	return nullptr;
}

BuildingRecord* ColonySimulation::findBuildingMutable(BuildingId id)
{
	for (BuildingRecord& building : buildings)
		if (building.id == id)
			return &building;
	return nullptr;
}

std::string ColonySimulation::describeBuilding(BuildingId id) const
{
	const BuildingRecord* building = findBuilding(id);
	const BuildingDefinition* def = building ? findDefinition(building->type) : nullptr;
	if (!def)
		return "building #" + std::to_string(id);
	return def->label + " #" + std::to_string(id);
}

// ---------------------------------------------------------------------------- economy (P08)

bool ColonySimulation::canToggle(const BuildingRecord& building) const
{
	const BuildingDefinition* def = findDefinition(building.type);
	return def && building.isComplete() && def->canBeDisabled();
}

int ColonySimulation::countStorages() const
{
	int count = 0;
	for (const BuildingRecord& building : buildings)
	{
		const BuildingDefinition* def = findDefinition(building.type);
		if (def && building.isComplete() && building.enabled && def->storage_capacity > 0)
			++count;
	}
	return count;
}

std::string ColonySimulation::powerShortage() const
{
	if (utilities.powered)
		return "";
	return "demand " + formatPower(utilities.power_demand) + " > generation " + formatPower(utilities.power_generated);
}

std::string ColonySimulation::airlockSideProblem(Cell cell, Cell neighbour) const
{
	// `cell` (a new corridor cell or a dome cell) would join `neighbour`. If the neighbour is
	// the chamber of an Exit Door (complete or planned), it must be one of the cells beyond
	// the chamber's far end: never its sides.
	for (const BuildingRecord& building : buildings)
	{
		const BuildingDefinition* def = findDefinition(building.type);
		if (!def || def->placement != PlacementKind::Airlock || !containsCell(building.inside_cells, neighbour) ||
			containsCell(building.inside_cells, cell))
			continue;
		if (!containsCell(airlockEndCells(building.inside_cells, building.crossings), cell))
			return "the chamber of " + describeBuilding(building.id) +
				" only joins the base at its far end, not on its sides (" + cellText(cell) + ")";
	}
	return "";
}

std::string ColonySimulation::narrowJoint(Cell cell, const std::vector<Cell>* planned, const std::vector<Cell>* order_cells) const
{
	// Two-cell corridors (team decision, 29 Nov 2026): wherever `cell` touches another
	// passage cell, the two cells beside them on one side must be passage cells too, so the
	// contact is a 2 x 2 square. A staggered joint (one-cell contact) fails.
	auto passage = [&](Cell c) {
		return isPassageCell(c) || (planned && containsCell(*planned, c)) || (order_cells && containsCell(*order_cells, c));
	};
	// Only contacts with existing or accepted (`planned`) cells are checked; the rest of the
	// same order may only complete a square (a cell of it may still be refused, and the
	// strip preview checks the final cells again).
	const Cell directions[] = { Cell{ 1, 0 }, Cell{ -1, 0 }, Cell{ 0, 1 }, Cell{ 0, -1 } };
	for (Cell d : directions)
	{
		const Cell neighbour{ cell.x + d.x, cell.z + d.z };
		if (!isPassageCell(neighbour) && !(planned && containsCell(*planned, neighbour)))
			continue;
		bool square = false;
		for (int sign : { 1, -1 })
		{
			const Cell side{ d.z * sign, d.x * sign };   // perpendicular to d
			square = square || (passage(Cell{ cell.x + side.x, cell.z + side.z }) &&
				passage(Cell{ neighbour.x + side.x, neighbour.z + side.z }));
		}
		// The two lanes of a row that is exactly 2 cells wide (nothing beyond either lane in
		// that direction) are the corridor's own width, not a joint: a single 2-cell row, for
		// example in front of a dome door, is valid. A staggered strip still fails on its
		// other contact, whose row continues beyond the two cells.
		const bool lane_pair = !passage(Cell{ cell.x - d.x, cell.z - d.z }) &&
			!passage(Cell{ neighbour.x + d.x, neighbour.z + d.z });
		if (!square && !lane_pair)
			return "corridors are 2 cells wide and must join with their whole width (staggered joint at " +
				cellText(cell) + " - " + cellText(neighbour) + ")";
	}
	return "";
}

std::string ColonySimulation::explainBlocker(BuildingStatus status, const std::string& blocker) const
{
	// Building popup text (plan P08 item 5): the reason plus what the player can do. The
	// colonists' idle reasons keep the short form.
	switch (status)
	{
	case BuildingStatus::NoPower:
		return "no power (" + powerShortage() + "; switch a consumer off or build a Solar Panel)";
	case BuildingStatus::StorageFull:
		return "Storage full, " + std::to_string(inventory.getTotal()) + "/" + std::to_string(inventory.getCapacity()) +
			" items (build a Storage or switch a producer off)";
	default:
		return blocker;
	}
}

void ColonySimulation::tick(float dt)
{
	// P09: after victory or defeat the colony is frozen (the UI stays responsive).
	if (!initialized || !(dt > 0.0f) || outcome != Outcome::Playing)
		return;
	// 1. One utility snapshot for the whole tick (plan C7): buildings completed during
	//    this tick become operational on the next one.
	computeUtilities();
	// 1b. Demand-based work plan (29 Nov 2026): every planSeconds, or at once after a
	//     structural change (building completed or switched, role changed, death, power).
	//     Between them, an event plan as soon as a workplace becomes able to run (or can use
	//     a different number of workers), so a processor is staffed when its input arrives.
	if (getWorkRules().enabled)
	{
		plan_timer -= dt;
		if (plan_dirty || plan_timer <= 0.0f)
		{
			planWork(plan_dirty ? PlanMode::Structural : PlanMode::Periodic);
			plan_dirty = false;
			plan_timer = getWorkRules().plan_seconds;
			runnable_signature = runnableSignature();
		}
		else
		{
			const std::uint64_t signature = runnableSignature();
			if (signature != runnable_signature)
			{
				runnable_signature = signature;
				planWork(PlanMode::Event);
			}
		}
	}
	// 2. Needs decay; a need at zero kills and releases the colonist's slot at once.
	for (ColonistRecord& colonist : colonists)
		decayNeeds(colonist, dt);
	// 3. Colonists in ID order: work/service validation, interruption, job or idle
	//    spot choice, movement, arrival.
	for (ColonistRecord& colonist : colonists)
		updateColonist(colonist, dt);
	// 4. Services, then production from the workers present now (building-ID order).
	performServices(dt);
	for (BuildingRecord& building : buildings)
		updateProduction(building, dt);
	// P07: construction progress from the Engineers present now (building-ID order). Index
	// loop: completing a building releases its builders but never adds records.
	for (std::size_t i = 0; i < buildings.size(); ++i)
		if (!buildings[i].isComplete())
			updateConstruction(buildings[i], dt);
	simulation_time += dt;
	// 5. P09 outcome: a completed Beacon or the last death ends the game.
	evaluateOutcome();
}

bool ColonySimulation::planRoute(ColonistRecord& colonist, Cell goal)
{
	const Cell old_next = colonist.route.finished() ? colonist.last_cell : colonist.route.cells[colonist.route.next_index];
	if (!grid.findPath(colonist.last_cell, goal, path_scratch))
	{
		colonist.route.clear();
		colonist.route_failed = true;
		colonist.failed_revision = grid.getRevision();
		colonist.retry_timer = route_retry_seconds;
		colonist.state = ColonistState::Idle;
		colonist.status = "no route from " + cellText(colonist.last_cell) + " to " + cellText(goal);
		return false;
	}

	colonist.route.cells = path_scratch;
	colonist.route_goal = goal;
	colonist.route_revision = grid.getRevision();
	colonist.route_failed = false;

	// The path starts at last_cell. If the colonist already stands on it, skip it;
	// if it was walking toward the same next cell, keep going forward; otherwise it
	// walks back to the centre of last_cell first (never through a blocked cell).
	const Vector3 last_center = grid.cellCenter(colonist.last_cell);
	const float dx = colonist.position.x - last_center.x;
	const float dz = colonist.position.z - last_center.z;
	const bool at_last_cell = dx * dx + dz * dz < 1e-8f;
	if (at_last_cell || (colonist.route.cells.size() > 1 && colonist.route.cells[1] == old_next))
		colonist.route.next_index = 1;
	else
		colonist.route.next_index = 0;

	colonist.state = colonist.route.finished() ? ColonistState::Idle : ColonistState::MovingToWork;
	colonist.status = "walking to " + cellText(goal);
	return true;
}

bool ColonySimulation::isRemainingRouteValid(const ColonistRecord& colonist) const
{
	const Route& route = colonist.route;
	Cell previous = colonist.last_cell;
	for (std::size_t i = route.next_index; i < route.cells.size(); ++i)
	{
		const Cell cell = route.cells[i];
		if (cell == previous)
		{
			if (!grid.isWalkable(cell))
				return false;
			continue;
		}
		if (!grid.canStep(previous, cell))
			return false;
		previous = cell;
	}
	return true;
}

void ColonySimulation::advanceAlongRoute(ColonistRecord& colonist, float distance_budget)
{
	Route& route = colonist.route;
	float remaining = distance_budget;
	while (remaining > 0.0f && !route.finished())
	{
		const Cell next_cell = route.cells[route.next_index];
		const Vector3 target = grid.cellCenter(next_cell);
		const float dx = target.x - colonist.position.x;
		const float dz = target.z - colonist.position.z;
		const float distance = std::sqrt(dx * dx + dz * dz);
		if (distance > 1e-6f)
			colonist.yaw = world_transform::yawFromDirection(dx, dz);

		if (distance <= remaining)
		{
			colonist.position = target; // snap exactly to the waypoint
			remaining -= distance;
			colonist.last_cell = next_cell;
			++route.next_index;
		}
		else
		{
			colonist.position.x += dx / distance * remaining;
			colonist.position.z += dz / distance * remaining;
			remaining = 0.0f;
		}
	}
}

void ColonySimulation::onRouteFinished(ColonistRecord& colonist)
{
	colonist.route.clear();
	colonist.state = ColonistState::Idle;
	if (!colonist.has_debug_route || !scenario.debug_route)
	{
		colonist.status = "idle";
		return;
	}
	const DebugRouteDefinition& route = *scenario.debug_route;
	colonist.status = "at " + route.stops[colonist.stop_index].label;
	colonist.wait_timer = route.dwell_seconds;
	++colonist.stop_index;
	if (colonist.stop_index >= route.stops.size())
	{
		if (route.loop)
			colonist.stop_index = 0;
		else
			colonist.debug_route_done = true;
	}
}

void ColonySimulation::updateColonist(ColonistRecord& colonist, float dt)
{
	colonist.previous_position = colonist.position;
	colonist.previous_yaw = colonist.yaw;
	if (colonist.state == ColonistState::Dead)
		return;
	// A colonist with the temporary P03 debugRoute follows its script and never takes jobs.
	if (colonist.has_debug_route)
		updateScriptedColonist(colonist, dt);
	else
		updateWorker(colonist, dt);
	updatePresence(colonist);
}

void ColonySimulation::updateScriptedColonist(ColonistRecord& colonist, float dt)
{
	// 1. A navigation change (door, obstacle) may invalidate the current route.
	if (!colonist.route.empty() && !colonist.route.finished() && colonist.route_revision != grid.getRevision())
	{
		if (isRemainingRouteValid(colonist))
			colonist.route_revision = grid.getRevision();
		else
			planRoute(colonist, colonist.route_goal);
	}

	// 2. Without a route: wait at the stop, retry a failed route, or start the next leg.
	if (colonist.route.empty() || colonist.route.finished())
	{
		if (colonist.route_failed)
		{
			colonist.retry_timer -= dt;
			if (colonist.retry_timer > 0.0f && colonist.failed_revision == grid.getRevision())
				return;
			if (!planRoute(colonist, colonist.route_goal))
				return;
		}
		else
		{
			if (colonist.wait_timer > 0.0f)
			{
				colonist.wait_timer -= dt;
				return;
			}
			if (!colonist.has_debug_route || colonist.debug_route_done || !scenario.debug_route)
				return;
			colonist.route_goal = scenario.debug_route->stops[colonist.stop_index].cell;
			if (!planRoute(colonist, colonist.route_goal))
				return;
		}
		if (colonist.route.finished())
		{
			onRouteFinished(colonist); // already standing on the goal
			return;
		}
	}

	// 3. Move along the route with this tick's distance budget.
	advanceAlongRoute(colonist, colonist.move_speed * dt);
	if (colonist.route.finished())
		onRouteFinished(colonist);
}

bool ColonySimulation::isDoorCell(Cell cell) const
{
	for (std::size_t door = 0; door < grid.getDoorCount(); ++door)
		for (const DoorPortal& portal : grid.getDoorPortals(door))
			if (portal.inside == cell || portal.outside == cell)
				return true;
	return false;
}

bool ColonySimulation::isPassageCell(Cell cell) const
{
	for (const BuildingRecord& building : buildings)
		if (containsCell(building.inside_cells, cell))
			return true;
	return false;
}

bool ColonySimulation::isNetworkCell(Cell cell) const
{
	if (isPassageCell(cell))
		return true;
	const BuildingRecord* building = buildingAt(cell);
	const BuildingDefinition* def = building ? findDefinition(building->type) : nullptr;
	return def && def->isDome();
}

const BuildingRecord* ColonySimulation::buildingAt(Cell cell) const
{
	for (const BuildingRecord& building : buildings)
		if (containsCell(building.footprint_cells, cell))
			return &building;
	return nullptr;
}

const BuildingRecord* ColonySimulation::mineOnDeposit(std::size_t index) const
{
	for (const BuildingRecord& building : buildings)
		if (building.deposit_index && *building.deposit_index == index)
			return &building;
	return nullptr;
}

const char* ColonySimulation::depositLabel(DepositType type)
{
	return type == DepositType::Iron ? "Iron Deposit" : "Copper Deposit";
}

ResourceType ColonySimulation::depositOre(DepositType type)
{
	return type == DepositType::Iron ? ResourceType::IronOre : ResourceType::CopperOre;
}

bool ColonySimulation::isUsableAccess(const BuildingRecord& building, Cell cell) const
{
	// A dome is entered only from the base: its access cells are entrance candidates and
	// count once they are inside (a corridor or an airlock chamber was built there).
	const BuildingDefinition* def = findDefinition(building.type);
	if (def && def->isDome())
		return grid.getZone(cell) == Zone::Inside;
	return true;
}

std::vector<Cell> ColonySimulation::usableAccessCells(const BuildingRecord& building) const
{
	std::vector<Cell> cells;
	for (Cell cell : building.access_cells)
		if (isUsableAccess(building, cell))
			cells.push_back(cell);
	return cells;
}

std::vector<ColonistId> ColonySimulation::occupants(BuildingId dome) const
{
	std::vector<ColonistId> ids;
	if (dome == INVALID_BUILDING)
		return ids;
	for (const ColonistRecord& colonist : colonists)
		if (colonist.state != ColonistState::Dead && colonist.current_dome == dome)
			ids.push_back(colonist.id);
	return ids;
}

void ColonySimulation::updatePresence(ColonistRecord& colonist)
{
	// Present inside a building: working, refilling or idle-waiting at a dome entrance, or
	// working at an exterior building's access cell. Anything else is visible.
	// Crossing a walkable dome: hidden inside it while standing in its footprint.
	if (colonist.state != ColonistState::Dead)
	{
		Cell standing;
		if (grid.worldToCell(colonist.position.x, colonist.position.z, standing))
			if (const BuildingRecord* room = findBuilding(grid.getRoom(standing)))
				if (room->isComplete())
				{
					colonist.current_dome = room->id;
					return;
				}
	}
	BuildingId candidate = INVALID_BUILDING;
	if (colonist.state != ColonistState::Dead && colonist.route.finished())
	{
		if (colonist.state == ColonistState::Working && colonist.reservation.active())
			candidate = colonist.reservation.building;
		else if (colonist.state == ColonistState::Refilling && colonist.in_service)
			candidate = colonist.service_building;
		else if (colonist.state == ColonistState::Idle && colonist.has_idle_target && colonist.last_cell == colonist.idle_cell)
			candidate = colonist.idle_dome;
	}
	BuildingId dome = INVALID_BUILDING;
	const BuildingRecord* building = findBuilding(candidate);
	const BuildingDefinition* def = building ? findDefinition(building->type) : nullptr;
	if (building && def && building->isComplete() && containsCell(building->access_cells, colonist.last_cell))
	{
		// Domes are entered from the base (an inside entrance). A worker at an exterior
		// building (a mine) is inside it too, but only while working there.
		if (def->isDome() ? grid.getZone(colonist.last_cell) == Zone::Inside
			: colonist.state == ColonistState::Working && !def->hasWalkableFootprint())
			dome = building->id;
	}
	colonist.current_dome = dome;
}

bool ColonySimulation::isCellReservedByColonist(Cell cell) const
{
	for (const ColonistRecord& colonist : colonists)
	{
		if (colonist.last_cell == cell || colonist.route_goal == cell)
			return true;
		if (!colonist.route.finished() && colonist.route.cells[colonist.route.next_index] == cell)
			return true;
		Cell standing;
		if (grid.worldToCell(colonist.position.x, colonist.position.z, standing) && standing == cell)
			return true;
	}
	if (scenario.debug_route)
		for (const RouteStopDefinition& stop : scenario.debug_route->stops)
			if (stop.cell == cell)
				return true;
	return false;
}

bool ColonySimulation::toggleDebugObstacle(Cell cell, std::string& reason)
{
	const std::pair<int, int> key{ cell.x, cell.z };
	if (debug_obstacles.count(key))
	{
		debug_obstacles.erase(key);
		grid.setBlocked(cell, false);
		return true;
	}
	if (!grid.isWalkable(cell))
	{
		reason = "cell " + cellText(cell) + " is outside the grid or already blocked by scenario data";
		return false;
	}
	if (isDoorCell(cell))
	{
		reason = "door crossing cells cannot be blocked";
		return false;
	}
	if (isCellReservedByColonist(cell))
	{
		reason = "a colonist stands on, enters or targets cell " + cellText(cell);
		return false;
	}
	debug_obstacles.insert(key);
	grid.setBlocked(cell, true);
	return true;
}

bool ColonySimulation::placeDebugObstacleAhead(ColonistId id, Cell& out_cell, std::string& reason)
{
	const ColonistRecord* colonist = findColonist(id);
	if (!colonist)
	{
		reason = "unknown colonist";
		return false;
	}
	const Route& route = colonist->route;
	if (route.finished())
	{
		reason = "the colonist is not walking right now";
		return false;
	}
	// Prefer a cell a few steps ahead so the detour is visible.
	for (std::size_t i = route.next_index + 2; i + 1 < route.cells.size(); ++i)
	{
		const Cell cell = route.cells[i];
		std::string ignored;
		if (!debug_obstacles.count({ cell.x, cell.z }) && toggleDebugObstacle(cell, ignored))
		{
			out_cell = cell;
			return true;
		}
	}
	reason = "no free cell ahead on the route (too close to the goal or the door)";
	return false;
}

void ColonySimulation::clearDebugObstacles()
{
	for (const auto& [x, z] : debug_obstacles)
		grid.setBlocked(Cell{ x, z }, false);
	debug_obstacles.clear();
}

CommandResult ColonySimulation::apply(const GameCommand& command)
{
	CommandResult result;
	auto finish = [&result](bool accepted, const std::string& code, const std::string& detail) {
		result.accepted = accepted;
		result.code = code;
		result.detail = detail;
		return result;
	};
	if (!initialized)
		return finish(false, "not_initialized", "the simulation has not started");
	// P09: the colony is frozen after victory or defeat; nothing changes it any more.
	if (outcome != Outcome::Playing)
		return finish(false, "game_over", std::string(outcome == Outcome::Victory ? "Victory" : "Defeat") +
			": the game is over (" + outcome_detail + ")");

	switch (command.kind)
	{
	case CommandKind::PlaceDebugObstacleAhead:
	{
		if (!findColonist(command.colonist))
			return finish(false, "unknown_colonist", "unknown colonist " + std::to_string(command.colonist));
		std::string reason;
		Cell cell;
		if (!placeDebugObstacleAhead(command.colonist, cell, reason))
			return finish(false, "no_free_cell", "no obstacle placed: " + reason);
		result.cell = cell;
		return finish(true, "ok", "debug obstacle at " + cellText(cell) + ": the colonist must detour");
	}
	case CommandKind::ToggleDebugObstacle:
	{
		result.cell = command.cell;
		const bool was_obstacle = debug_obstacles.count({ command.cell.x, command.cell.z }) != 0;
		std::string reason;
		if (!toggleDebugObstacle(command.cell, reason))
			return finish(false, "cell_refused", reason);
		return finish(true, "ok", (was_obstacle ? "debug obstacle removed at " : "debug obstacle at ") + cellText(command.cell));
	}
	case CommandKind::ClearDebugObstacles:
	{
		const std::size_t count = debug_obstacles.size();
		clearDebugObstacles();
		return finish(true, "ok", std::to_string(count) + " debug obstacle(s) removed");
	}
	case CommandKind::SetDoorOpen:
	{
		if (!setDoorOpen(command.index, command.flag))
			return finish(false, "unknown_door", "unknown Exit Door " + std::to_string(command.index));
		return finish(true, "ok", command.flag ? "Exit Door opened" : "Exit Door closed: the base is sealed");
	}
	case CommandKind::AssignJob:
	{
		ColonistRecord* colonist = findColonistMutable(command.colonist);
		if (!colonist)
			return finish(false, "unknown_colonist", "unknown colonist " + std::to_string(command.colonist));
		if (colonist->state == ColonistState::Dead)
			return finish(false, "colonist_dead", colonist->name + " is dead");
		if (colonist->job == command.job)
			return finish(false, "same_job", colonist->name + " is already a " + roleName(command.job));
		const ColonistRoleDefinition* role = definitions.colonists.findRole(command.job);
		if (!role)
			return finish(false, "unknown_role", std::string("no role definition for ") + roleName(command.job));
		// Release first (C6.1): the old slot is free before the new role looks for work. A
		// colonist on its way to (or at) a service keeps refilling: it holds no work slot.
		if (!colonist->in_service)
			releaseReservation(*colonist, "role changed");
		colonist->job = command.job;
		colonist->move_speed = role->move_speed;
		plan_dirty = true;
		colonist->job_retry_timer = 0.0f;
		if (!colonist->in_service)
			colonist->status = std::string("new role: ") + roleName(command.job);
		++work_revision;
		return finish(true, "ok", colonist->name + " is now a " + roleName(command.job));
	}
	case CommandKind::SetInfiniteResources:
		infinite_resources = command.flag;
		++work_revision;
		return finish(true, "ok", command.flag ? "DEV: infinite resources on (building is free)" : "DEV: infinite resources off");
	case CommandKind::SetInfiniteNeeds:
		infinite_needs = command.flag;
		if (infinite_needs)
			for (ColonistRecord& colonist : colonists)
				if (colonist.state != ColonistState::Dead)
					colonist.needs = NeedValues();
		++work_revision;
		return finish(true, "ok", command.flag ? "DEV: colonists keep food, water and oxygen at 100" : "DEV: needs drain again");
	case CommandKind::SetGodMode:
		god_mode = command.flag;
		++work_revision;
		return finish(true, "ok", command.flag ? "GOD MODE on: building is free and instant (H: colonists, V: win)" : "GOD MODE off");
	case CommandKind::GodFillPopulation:
		return godFillPopulation();
	case CommandKind::GodWin:
		return godWin();
	case CommandKind::SetBuildingEnabled:
	{
		// P08 (plan P08 item 7): the player's on/off switch for a building with an operating
		// cost. Off: its workers leave at once (the slots free now, not next tick), its power
		// and water demand leave the next snapshot, and its cycle progress is kept.
		BuildingRecord* building = findBuildingMutable(command.building);
		if (!building)
			return finish(false, "unknown_building", "unknown building " + std::to_string(command.building));
		const std::string name = describeBuilding(building->id);
		if (!building->isComplete())
			return finish(false, "not_complete", name + " is still a blueprint");
		if (!canToggle(*building))
			return finish(false, "not_toggleable", name + " has no operating cost to switch off");
		if (building->enabled == command.flag)
			return finish(false, "same_state", name + (command.flag ? " is already on" : " is already off"));
		building->enabled = command.flag;
		plan_dirty = true;
		if (!command.flag)
		{
			for (ColonistRecord& colonist : colonists)
				if (colonist.reservation.active() && !colonist.reservation.construction && colonist.reservation.building == building->id)
					releaseReservation(colonist, name + " was switched off");
			building->status = BuildingStatus::Disabled;
			building->status_text = "switched off";
		}
		++work_revision;
		recomputeCapacity();
		return finish(true, "ok", name + (command.flag ? " switched on" : " switched off: no workers, no power or water used"));
	}
	case CommandKind::PlaceBuilding:
		return placeBuilding(command.building_type, command.cell, command.quarter_turns);
	case CommandKind::PlaceCorridorStrip:
		return placeCorridorStrip(command.cell, command.cell_to, command.along_x, command.side);
	case CommandKind::CallRocket:
		return callRocket(command.building);
	}
	return finish(false, "unknown_command", "unknown command");
}

bool ColonySimulation::setDoorOpen(std::size_t door_index, bool open)
{
	if (door_index >= grid.getDoorCount())
		return false;
	grid.setDoorOpen(door_index, open);
	return true;
}

bool ColonySimulation::assignJob(ColonistId id, Job job, std::string& reason)
{
	const CommandResult result = apply(GameCommand::assignJob(id, job));
	reason = result.detail;
	return result.accepted;
}

// ---------------------------------------------------------------------------- work (P05)

bool ColonySimulation::isWorkplaceFor(const BuildingRecord& building, Job job) const
{
	const BuildingDefinition* def = findDefinition(building.type);
	return def && building.isComplete() && building.enabled && def->has_operation && def->operation_role == job;
}

bool ColonySimulation::isConstructionSiteFor(const BuildingRecord& building, Job job) const
{
	const BuildingDefinition* def = findDefinition(building.type);
	return def && !building.isComplete() && def->construction_slots > 0 && def->construction_role == job;
}

bool ColonySimulation::isReservationValid(const ColonistRecord& colonist) const
{
	const BuildingRecord* building = findBuilding(colonist.reservation.building);
	if (!building)
		return false;
	const std::vector<ColonistId>& owners = colonist.reservation.construction ? building->builders : building->slots;
	const int slot = colonist.reservation.slot;
	if (slot < 0 || slot >= static_cast<int>(owners.size()) || owners[static_cast<std::size_t>(slot)] != colonist.id)
		return false;
	return colonist.reservation.construction ? isConstructionSiteFor(*building, colonist.job) : isWorkplaceFor(*building, colonist.job);
}

std::vector<Cell> ColonySimulation::constructionCells(const BuildingRecord& building) const
{
	// Walkable access cells outside the footprint. A dome blueprint is built from an inside
	// entrance candidate when it has one (plan P07), otherwise from any walkable candidate.
	const BuildingDefinition* def = findDefinition(building.type);
	std::vector<Cell> cells;
	std::vector<Cell> inside;
	for (Cell cell : building.access_cells)
	{
		if (!grid.isWalkable(cell) || containsCell(building.footprint_cells, cell))
			continue;
		cells.push_back(cell);
		if (grid.getZone(cell) == Zone::Inside)
			inside.push_back(cell);
	}
	if (def && def->isDome() && !inside.empty())
		return inside;
	return cells;
}

int ColonySimulation::countReservedBuilders(const BuildingRecord& building) const
{
	int count = 0;
	for (ColonistId owner : building.builders)
		count += owner != INVALID_COLONIST ? 1 : 0;
	return count;
}

int ColonySimulation::countPresentBuilders(const BuildingRecord& building) const
{
	// Progress counts only Engineers physically at a construction cell (plan P07).
	int count = 0;
	for (const ColonistRecord& colonist : colonists)
		if (colonist.state == ColonistState::Working && colonist.reservation.construction &&
			colonist.reservation.building == building.id && colonist.route.finished() &&
			containsCell(building.access_cells, colonist.last_cell))
			++count;
	return count;
}

std::string ColonySimulation::productionBlocker(const BuildingRecord& building, BuildingStatus* out_status) const
{
	const BuildingDefinition* def = findDefinition(building.type);
	if (!def || !def->recipe)
		return "";
	// P06: production needs power and its full water flow (this tick's snapshot).
	if (def->power_demand > 0.0f && !building.powered)
	{
		if (out_status)
			*out_status = BuildingStatus::NoPower;
		return "no power";
	}
	if (def->water_demand > 0.0f && !building.water_supplied)
	{
		if (out_status)
			*out_status = BuildingStatus::NoWater;
		return "no water";
	}
	const RecipeDefinition& recipe = *def->recipe;
	switch (inventory.check(recipe.inputs, recipe.outputs))
	{
	case Inventory::Refusal::MissingInput:
	{
		std::string missing;
		for (std::size_t i = 0; i < resource_type_count; ++i)
		{
			const ResourceType type = static_cast<ResourceType>(i);
			if (inventory.get(type) < recipe.inputs[type])
				missing += (missing.empty() ? "" : ", ") + std::string(BuildingCatalog::resourceLabel(type));
		}
		if (out_status)
			*out_status = BuildingStatus::MissingInput;
		return "missing " + missing;
	}
	case Inventory::Refusal::NoSpace:
		if (out_status)
			*out_status = BuildingStatus::StorageFull;
		return "Storage full";
	case Inventory::Refusal::None:
		break;
	}
	return "";
}

int ColonySimulation::countReservedWorkers(const BuildingRecord& building) const
{
	int count = 0;
	for (ColonistId owner : building.slots)
		count += owner != INVALID_COLONIST ? 1 : 0;
	return count;
}

int ColonySimulation::countPresentWorkers(const BuildingRecord& building) const
{
	// Physically present: Working, holding a slot here and standing on an access cell.
	int count = 0;
	for (const ColonistRecord& colonist : colonists)
	{
		if (colonist.state == ColonistState::Working && colonist.reservation.building == building.id &&
			!colonist.reservation.construction && colonist.route.finished() &&
			containsCell(building.access_cells, colonist.last_cell))
			++count;
	}
	return count;
}

void ColonySimulation::reserveSlot(ColonistRecord& colonist, BuildingRecord& building, int slot, Cell access_cell)
{
	(colonist.reservation.construction ? building.builders : building.slots)[static_cast<std::size_t>(slot)] = colonist.id;
	colonist.reservation.building = building.id;
	colonist.reservation.slot = slot;
	colonist.work_cell = access_cell;
}

void ColonySimulation::releaseReservation(ColonistRecord& colonist, const std::string& reason)
{
	if (colonist.reservation.active())
	{
		BuildingRecord* building = findBuildingMutable(colonist.reservation.building);
		const int slot = colonist.reservation.slot;
		if (building)
		{
			std::vector<ColonistId>& owners = colonist.reservation.construction ? building->builders : building->slots;
			if (slot >= 0 && slot < static_cast<int>(owners.size()) && owners[static_cast<std::size_t>(slot)] == colonist.id)
				owners[static_cast<std::size_t>(slot)] = INVALID_COLONIST;
		}
		colonist.reservation = WorkReservation();
		++work_revision; // a slot became free: idle colonists may now take it
	}
	if (colonist.state != ColonistState::Dead)
		colonist.state = ColonistState::Idle;
	colonist.current_dome = INVALID_BUILDING;
	colonist.has_idle_target = false;
	colonist.job_retry_timer = job_retry_seconds;
	colonist.status = "idle: " + reason;
	stopAtCellCentre(colonist);
}

void ColonySimulation::stopAtCellCentre(ColonistRecord& colonist)
{
	// Stop at a cell centre: finish the step in progress if it is still legal, otherwise
	// walk back to the last reached cell. Never stop between two cells.
	const Vector3 last_center = grid.cellCenter(colonist.last_cell);
	const float dx = colonist.position.x - last_center.x;
	const float dz = colonist.position.z - last_center.z;
	if (dx * dx + dz * dz < 1e-8f)
	{
		colonist.route.clear();
		return;
	}
	Cell stop = colonist.last_cell;
	if (!colonist.route.finished())
	{
		const Cell next = colonist.route.cells[colonist.route.next_index];
		if (grid.canStep(colonist.last_cell, next))
			stop = next;
	}
	colonist.route.cells = { colonist.last_cell };
	colonist.route.next_index = 0;
	if (stop != colonist.last_cell)
	{
		colonist.route.cells.push_back(stop);
		colonist.route.next_index = 1;
	}
	colonist.route_goal = stop;
	colonist.route_revision = grid.getRevision();
}

BuildingRecord* ColonySimulation::findJob(const ColonistRecord& colonist, bool construction, Cell& found)
{
	// Eligible: compatible role, a free slot, the next cycle can commit (inputs present,
	// output fits) and a walkable access cell. `construction`: only blueprints whose
	// construction role matches (P07), otherwise only operating jobs.
	// Demand-based work (29 Nov 2026): with work planning on, an operating job is eligible
	// only while its building has fewer workers than its target; the buildings that lack the
	// most workers are searched first, and the distance only decides among them.
	const bool planning = !construction && getWorkRules().enabled;
	std::vector<Cell> targets;
	std::vector<BuildingId> owners;
	std::vector<int> levels;   // workers missing at the owner (0 without planning)
	for (const BuildingRecord& building : buildings)
	{
		if (isConstructionSiteFor(building, colonist.job))
		{
			if (!construction || countReservedBuilders(building) >= static_cast<int>(building.builders.size()))
				continue;
			for (Cell cell : constructionCells(building))
			{
				targets.push_back(cell);
				owners.push_back(building.id);
				levels.push_back(0);
			}
			continue;
		}
		if (construction || !isWorkplaceFor(building, colonist.job) ||
			countReservedWorkers(building) >= static_cast<int>(building.slots.size()))
			continue;
		if (!productionBlocker(building).empty())
			continue;
		const int missing = planning ? building.work_target - countReservedWorkers(building) : 0;
		if (planning && missing <= 0)
			continue;
		for (Cell access : building.access_cells)
		{
			if (grid.isWalkable(access) && isUsableAccess(building, access))
			{
				targets.push_back(access);
				owners.push_back(building.id);
				levels.push_back(missing);
			}
		}
	}

	// Within one level the nearest target wins (ties: first listed = lowest building ID,
	// C6); an outdoor job the suit cannot last is dropped (with every other access cell of
	// that building) and the search repeats (plan C6).
	auto nearest = [&](std::vector<Cell> group, std::vector<BuildingId> group_owners) -> BuildingRecord* {
		while (!group.empty())
		{
			if (!grid.findNearest(colonist.last_cell, group, found, path_scratch))
				return nullptr;
			BuildingId owner = INVALID_BUILDING;
			for (std::size_t i = 0; i < group.size(); ++i)
				if (group[i] == found)
				{
					owner = group_owners[i];
					break;
				}
			BuildingRecord* building = findBuildingMutable(owner);
			if (!building)
				return nullptr;
			const BuildingDefinition* def = findDefinition(building->type);
			if (!building->isComplete())
			{
				// Construction (team decision, 27 Nov 2026): the check depends on the cell, and
				// is skipped while the base has no oxygen coverage (the suit drains anyway).
				if (grid.getZone(found) == Zone::Inside || !utilities.oxygen_covered || suitAllowsOutdoorJob(colonist, found, path_scratch))
					return building;
			}
			else if (!def || def->isDome() || suitAllowsOutdoorJob(colonist, found, path_scratch))
				return building;
			std::vector<Cell> kept;
			std::vector<BuildingId> kept_owners;
			for (std::size_t i = 0; i < group.size(); ++i)
				if (group_owners[i] != owner)
				{
					kept.push_back(group[i]);
					kept_owners.push_back(group_owners[i]);
				}
			group.swap(kept);
			group_owners.swap(kept_owners);
		}
		return nullptr;
	};

	std::vector<int> order = levels;
	std::sort(order.begin(), order.end(), std::greater<int>());
	order.erase(std::unique(order.begin(), order.end()), order.end());
	for (int level : order)
	{
		std::vector<Cell> group;
		std::vector<BuildingId> group_owners;
		for (std::size_t i = 0; i < targets.size(); ++i)
			if (levels[i] == level)
			{
				group.push_back(targets[i]);
				group_owners.push_back(owners[i]);
			}
		if (BuildingRecord* building = nearest(group, group_owners))
			return building;
	}
	return nullptr;
}

// ---------------------------------------------------------------------------- work planning

const WorkRules& ColonySimulation::getWorkRules() const
{
	return definitions.colonists.getWorkRules();
}

int ColonySimulation::stockTarget(ResourceType type) const
{
	const WorkRules& rules = getWorkRules();
	if (type == ResourceType::Vegetables)
		return static_cast<int>(std::ceil(rules.vegetables_per_colonist * static_cast<float>(countLiving())));
	return rules.stock_targets[type];
}

int ColonySimulation::usefulWorkers(const BuildingRecord& building, bool start_threshold) const
{
	// How many workers the building can use now: 0 when it cannot run (blocked, no
	// entrance); otherwise its slots (1 when extra workers add nothing), limited by the
	// workers its input stock can feed for horizon_seconds. With `start_threshold` (event
	// plans), a building with inputs needs enough of them for one worker for start_seconds.
	const WorkRules& rules = getWorkRules();
	const BuildingDefinition* def = findDefinition(building.type);
	if (!def || !def->recipe || !productionBlocker(building).empty() || usableAccessCells(building).empty())
		return 0;
	const RecipeDefinition& recipe = *def->recipe;
	int useful = static_cast<int>(building.slots.size());
	if (!recipe.per_present_worker)
		useful = std::min(useful, 1);
	int cycles_in_stock = std::numeric_limits<int>::max();
	for (std::size_t i = 0; i < resource_type_count; ++i)
	{
		const ResourceType type = static_cast<ResourceType>(i);
		if (recipe.inputs[type] > 0)
			cycles_in_stock = std::min(cycles_in_stock, inventory.get(type) / recipe.inputs[type]);
	}
	if (cycles_in_stock == std::numeric_limits<int>::max())
		return useful;   // no inputs (mines, Greenhouse)
	if (start_threshold && static_cast<float>(cycles_in_stock) * recipe.seconds + 1e-4f < rules.start_seconds)
		return 0;
	const float per_worker = std::max(1.0f, rules.horizon_seconds / recipe.seconds);
	return std::min(useful, std::max(1, static_cast<int>(std::ceil(static_cast<float>(cycles_in_stock) / per_worker))));
}

std::uint64_t ColonySimulation::runnableSignature() const
{
	// Which workplaces can run now and how many workers they can use (with the start
	// threshold). Stock levels alone (Steel 38/40 -> 39/40) do not change it.
	std::uint64_t signature = 1469598103934665603ull;
	auto mix = [&signature](std::uint64_t value) { signature = (signature ^ value) * 1099511628211ull; };
	for (const BuildingRecord& building : buildings)
	{
		const BuildingDefinition* def = findDefinition(building.type);
		if (!def || !def->has_operation || !isWorkplaceFor(building, def->operation_role))
			continue;
		mix(building.id);
		mix(static_cast<std::uint64_t>(usefulWorkers(building, true)));
	}
	return signature;
}

void ColonySimulation::planWork(PlanMode mode)
{
	// Demand-based work (team decision, 29 Nov 2026). For each role: every workplace gets a
	// need (how far the stock of what it produces is below its target, 0..1) and a useful
	// worker count (usefulWorkers). The role's workers (minus Engineers holding a blueprint)
	// are handed out one by one to the building with the highest need / (assigned + 1)
	// (D'Hondt), ties by building ID.
	//   Periodic:   a higher target applies at once, a lower one when two plans agree.
	//   Structural: everything applies at once (building completed/switched, role, death, power).
	//   Event:      a workplace became able to run (start threshold): only higher targets
	//               apply; and a building starting from 0 with nobody idle to take it gets
	//               one worker from the building with the most workers above its plan.
	const WorkRules& rules = getWorkRules();
	if (!rules.enabled)
		return;
	const bool event = mode == PlanMode::Event;
	for (Job role : { Job::Engineer, Job::Miner, Job::Farmer })
	{
		int available = 0;
		int idle = 0;
		for (const ColonistRecord& colonist : colonists)
		{
			if (colonist.state == ColonistState::Dead || colonist.job != role || colonist.has_debug_route ||
				(colonist.reservation.active() && colonist.reservation.construction))
				continue;
			++available;
			if (!colonist.reservation.active() && !colonist.in_service)
				++idle;
		}

		struct Candidate { BuildingRecord* building; float need; int useful; int assigned; std::string note; };
		std::vector<Candidate> candidates;
		for (BuildingRecord& building : buildings)
		{
			if (!isWorkplaceFor(building, role))
				continue;
			const BuildingDefinition* def = findDefinition(building.type);
			Candidate candidate{ &building, 0.0f, usefulWorkers(building, event), 0, "" };
			const std::string blocker = productionBlocker(building);
			if (!def || !def->recipe)
				candidate.note = "no recipe";
			else if (!blocker.empty())
				candidate.note = blocker;
			else if (usableAccessCells(building).empty())
				candidate.note = "no entrance";
			else
			{
				// Need: the most needed of its outputs (target 0 = always needed).
				const RecipeDefinition& recipe = *def->recipe;
				for (std::size_t i = 0; i < resource_type_count; ++i)
				{
					const ResourceType type = static_cast<ResourceType>(i);
					if (recipe.outputs[type] <= 0)
						continue;
					const int target = stockTarget(type);
					const int stock = inventory.get(type);
					const float need = target <= 0 ? 1.0f
						: std::clamp(static_cast<float>(target - stock) / static_cast<float>(target), 0.0f, 1.0f);
					const std::string label = BuildingCatalog::resourceLabel(type);
					const std::string text = target <= 0 ? label + " (no limit)"
						: label + " " + std::to_string(stock) + "/" + std::to_string(target);
					if (candidate.note.empty() || need > candidate.need)
					{
						candidate.need = need;
						candidate.note = text;
					}
				}
			}
			candidates.push_back(candidate);
		}

		// D'Hondt: one worker at a time to the highest need / (assigned + 1).
		for (int seat = 0; seat < available; ++seat)
		{
			Candidate* best = nullptr;
			float best_quotient = 0.0f;
			for (Candidate& candidate : candidates)
			{
				if (candidate.need <= 0.0f || candidate.assigned >= candidate.useful)
					continue;
				const float quotient = candidate.need / static_cast<float>(candidate.assigned + 1);
				if (quotient > best_quotient + 1e-6f)
				{
					best = &candidate;
					best_quotient = quotient;
				}
			}
			if (!best)
				break;
			++best->assigned;
		}

		std::vector<Candidate*> started;   // event: buildings going from 0 to a target
		for (Candidate& candidate : candidates)
		{
			BuildingRecord& building = *candidate.building;
			building.work_need = candidate.need;
			building.work_note = candidate.note;
			const int computed = candidate.assigned;
			if (event)
			{
				// Only higher targets; the periodic two-plan rule for lower ones is untouched.
				if (computed > building.work_target)
				{
					if (building.work_target == 0)
						started.push_back(&candidate);
					building.work_target = computed;
				}
				continue;
			}
			if (mode == PlanMode::Structural || computed >= building.work_target || computed == building.work_pending)
				building.work_target = computed;
			building.work_pending = computed;
		}

		// Start rule: the first worker of an empty building is worth the most (need / 1), so
		// when nobody of the role is idle, the building with the most workers above what this
		// plan computed for it lets one go now (ties: lowest ID); updateWorker releases it.
		for (Candidate* new_building : started)
		{
			if (idle > 0)
			{
				--idle;
				continue;
			}
			Candidate* donor = nullptr;
			int donor_excess = 0;
			for (Candidate& candidate : candidates)
			{
				if (&candidate == new_building)
					continue;
				const int excess = countReservedWorkers(*candidate.building) - candidate.assigned;
				if (excess > donor_excess)
				{
					donor = &candidate;
					donor_excess = excess;
				}
			}
			if (!donor)
				continue;
			BuildingRecord& building = *donor->building;
			building.work_target = std::min(building.work_target, countReservedWorkers(building) - 1);
		}
	}
	// Buildings that are no workplace any more (switched off, a role changed) need nobody.
	for (BuildingRecord& building : buildings)
	{
		const BuildingDefinition* def = findDefinition(building.type);
		if (!def || !def->has_operation || !isWorkplaceFor(building, def->operation_role))
		{
			building.work_target = 0;
			building.work_pending = 0;
		}
	}
	++work_revision;   // targets changed: idle colonists look again
}

bool ColonySimulation::selectJob(ColonistRecord& colonist)
{
	// Construction first (team decision, 29 Nov 2026): Engineers also run the Aurite
	// Processor, and a blueprint must never wait for them. The nearest reachable blueprint
	// wins over any operating job; without one, the nearest operating job (C6).
	Cell found;
	BuildingRecord* building = findJob(colonist, true, found);
	if (!building)
		building = findJob(colonist, false, found);
	if (!building)
		return false;
	const bool construction = !building->isComplete();
	const std::vector<ColonistId>& slot_owners = construction ? building->builders : building->slots;
	int slot = 0;
	while (slot < static_cast<int>(slot_owners.size()) && slot_owners[static_cast<std::size_t>(slot)] != INVALID_COLONIST)
		++slot;

	// Reserve BEFORE walking (C6): the slot counts as taken for everyone else from now.
	colonist.has_idle_target = false;
	colonist.reservation.construction = construction;
	reserveSlot(colonist, *building, slot, found);
	if (!planRoute(colonist, found))
	{
		releaseReservation(colonist, "no route to " + describeBuilding(building->id));
		return false;
	}
	colonist.status = std::string(construction ? "walking to build " : "walking to ") + describeBuilding(building->id);
	if (colonist.route.finished())
		arriveAtWork(colonist); // already standing on the access cell
	return true;
}

std::string ColonySimulation::idleReason(const ColonistRecord& colonist) const
{
	bool any_workplace = false;
	bool any_free_slot = false;
	std::string blocked;
	for (const BuildingRecord& building : buildings)
	{
		if (isConstructionSiteFor(building, colonist.job))
		{
			// P07 construction sites.
			any_workplace = true;
			if (countReservedBuilders(building) >= static_cast<int>(building.builders.size()))
				continue;
			any_free_slot = true;
			const std::vector<Cell> cells = constructionCells(building);
			if (cells.empty())
			{
				if (blocked.empty())
					blocked = describeBuilding(building.id) + ": no free cell to build from";
				continue;
			}
			Cell cell;
			if (grid.findNearest(colonist.last_cell, cells, cell, return_scratch))
			{
				const std::vector<Cell> path = return_scratch;
				if (grid.getZone(cell) == Zone::Outside && utilities.oxygen_covered && !suitAllowsOutdoorJob(colonist, cell, path))
					return "suit oxygen too low to build " + describeBuilding(building.id);
			}
			return "no route to build " + describeBuilding(building.id);
		}
		if (!isWorkplaceFor(building, colonist.job))
			continue;
		any_workplace = true;
		if (countReservedWorkers(building) >= static_cast<int>(building.slots.size()))
			continue;
		any_free_slot = true;
		const std::string blocker = productionBlocker(building);
		if (!blocker.empty())
		{
			if (blocked.empty())
				blocked = describeBuilding(building.id) + ": " + blocker;
			continue;
		}
		if (usableAccessCells(building).empty())
		{
			if (blocked.empty())
				blocked = describeBuilding(building.id) + ": no entrance (connect it to a corridor)";
			continue;
		}
		if (getWorkRules().enabled && countReservedWorkers(building) >= building.work_target)
		{
			// Demand-based work: enough workers there for what is needed now.
			if (blocked.empty())
				blocked = "not needed now: " + describeBuilding(building.id) + " has its " +
					std::to_string(building.work_target) + " worker(s) (" + building.work_note + ")";
			continue;
		}
		const BuildingDefinition* def = findDefinition(building.type);
		Cell access;
		if (def && !def->isDome() && grid.findNearest(colonist.last_cell, usableAccessCells(building), access, return_scratch))
		{
			const std::vector<Cell> path = return_scratch;
			if (!suitAllowsOutdoorJob(colonist, access, path))
				return "suit oxygen too low for " + describeBuilding(building.id);
		}
		return "no route to " + describeBuilding(building.id);
	}
	if (!any_workplace)
		return colonist.job == Job::Engineer ? std::string("nothing to build (place blueprints in Build mode)")
			: std::string("no workplace for ") + roleName(colonist.job) + "s yet";
	if (!any_free_slot)
		return std::string("every ") + roleName(colonist.job) + " slot is taken";
	return blocked;
}

void ColonySimulation::arriveAtWork(ColonistRecord& colonist)
{
	colonist.route.clear();
	// Entering the access cell changes state only if the job is still available (C6.1).
	const BuildingRecord* building = findBuilding(colonist.reservation.building);
	if (colonist.reservation.construction)
	{
		if (!building || !isReservationValid(colonist) || !(colonist.last_cell == colonist.work_cell) ||
			!containsCell(constructionCells(*building), colonist.work_cell))
		{
			releaseReservation(colonist, "the construction site is no longer available");
			return;
		}
		colonist.state = ColonistState::Working;
		colonist.status = "building " + describeBuilding(building->id);
		return;
	}
	if (!building || !isWorkplaceFor(*building, colonist.job) || !(colonist.last_cell == colonist.work_cell))
	{
		releaseReservation(colonist, "the job is no longer available");
		return;
	}
	const std::string blocker = productionBlocker(*building);
	if (!blocker.empty())
	{
		releaseReservation(colonist, describeBuilding(building->id) + ": " + blocker);
		return;
	}
	colonist.state = ColonistState::Working;
	colonist.status = "working at " + describeBuilding(building->id);
}

void ColonySimulation::updateWorker(ColonistRecord& colonist, float dt)
{
	const NeedRules& rules = getNeedRules();

	// 1. Validate the current reservation and job (C6.1 precedence after Dead).
	if (colonist.reservation.active() && colonist.reservation.construction)
	{
		// P07: the blueprint must still need this Engineer (completion releases it too).
		if (!isReservationValid(colonist))
			releaseReservation(colonist, "the construction site is no longer available");
	}
	else if (colonist.reservation.active())
	{
		const BuildingRecord* building = findBuilding(colonist.reservation.building);
		if (!building || !isReservationValid(colonist))
			releaseReservation(colonist, "the job is no longer available");
		else
		{
			const std::string blocker = productionBlocker(*building);
			if (!blocker.empty())
				releaseReservation(colonist, describeBuilding(building->id) + ": " + blocker);
		}
	}

	// 1b. Construction first: a worker at an operating job leaves it for a blueprint of its
	//     role that it can reach (checked when the work revision changes or every
	//     job_retry_seconds, never every tick). Production progress stays in the building.
	if (colonist.reservation.active() && !colonist.reservation.construction && !colonist.in_service)
	{
		colonist.construction_check_timer -= dt;
		if (colonist.construction_check_timer <= 0.0f || colonist.construction_check_revision != work_revision)
		{
			colonist.construction_check_timer = job_retry_seconds;
			colonist.construction_check_revision = work_revision;
			Cell site;
			if (const BuildingRecord* blueprint = findJob(colonist, true, site))
				releaseReservation(colonist, "called away to build " + describeBuilding(blueprint->id));
			else if (getWorkRules().enabled)
			{
				// Demand-based work: a building with more workers than its target lets one go
				// at a time (the highest colonist ID); it then takes the job that lacks workers.
				const BuildingRecord* building = findBuilding(colonist.reservation.building);
				if (building && countReservedWorkers(*building) > building->work_target)
				{
					ColonistId last = INVALID_COLONIST;
					for (ColonistId owner : building->slots)
						if (owner != INVALID_COLONIST && (last == INVALID_COLONIST || owner > last))
							last = owner;
					if (last == colonist.id)
						releaseReservation(colonist, "not needed at " + describeBuilding(building->id) + " (target " +
							std::to_string(building->work_target) + ": " + building->work_note + ")");
				}
			}
		}
	}

	// 2. An active service must still exist (Storage disabled, water gone, door unpowered
	//    or no base oxygen); otherwise it ends and the need keeps draining.
	if (colonist.in_service && !isServiceStillValid(colonist))
		endService(colonist, false, std::string("the ") + needLabel(colonist.service_need) + " service stopped");

	// 3. A need at or below the threshold interrupts work for the best reachable service
	//    (C6.1). Without any service the colonist keeps its task, the need keeps draining
	//    and the search is retried after serviceRetrySeconds or a relevant revision.
	bool urgent = false;
	for (NeedType need : need_order)
		urgent = urgent || needValue(colonist.needs, need) <= rules.refill_threshold;
	if (!urgent)
	{
		colonist.need_alert.clear();
		colonist.service_retry_timer = 0.0f;
	}
	else if (!colonist.in_service)
	{
		colonist.service_retry_timer -= dt;
		if (colonist.service_retry_timer <= 0.0f || colonist.service_work_revision != work_revision ||
			colonist.service_grid_revision != grid.getRevision())
		{
			colonist.service_retry_timer = rules.service_retry_seconds;
			colonist.service_work_revision = work_revision;
			colonist.service_grid_revision = grid.getRevision();
			std::string reason;
			if (startService(colonist, reason))
				colonist.need_alert.clear();
			else
				colonist.need_alert = reason;
		}
	}

	// 4. A map change (door, obstacle, new building) may invalidate the current walk.
	if (!colonist.route.finished() && colonist.route_revision != grid.getRevision())
	{
		if (isRemainingRouteValid(colonist))
			colonist.route_revision = grid.getRevision();
		else if (colonist.reservation.active() && colonist.state == ColonistState::MovingToWork)
		{
			if (!planRoute(colonist, colonist.work_cell))
				releaseReservation(colonist, "no route to " + describeBuilding(colonist.reservation.building));
			else
				colonist.status = "walking to " + describeBuilding(colonist.reservation.building);
		}
		else if (colonist.in_service)
		{
			if (planRoute(colonist, colonist.service_cell))
				colonist.state = colonist.route.finished() ? ColonistState::Idle : ColonistState::MovingToService;
			else
				endService(colonist, false, "no route to " + describeBuilding(colonist.service_building));
			if (colonist.in_service && colonist.route.finished())
				arriveAtService(colonist);
		}
		else
		{
			// Idle walk (or the short stop step after a release): same goal or stop.
			if (planRoute(colonist, colonist.route_goal))
				colonist.state = ColonistState::Idle;
			else
			{
				colonist.has_idle_target = false;
				stopAtCellCentre(colonist);
			}
		}
	}

	// 5. Idle (no work, no service): the nearest eligible job when something relevant
	//    changed or every job_retry_seconds (no per-tick busy loop), otherwise wait inside
	//    (idle rule, plan C6).
	if (!colonist.reservation.active() && !colonist.in_service)
	{
		colonist.job_retry_timer -= dt;
		if (colonist.job_retry_timer <= 0.0f || colonist.evaluated_work_revision != work_revision ||
			colonist.evaluated_grid_revision != grid.getRevision())
		{
			colonist.job_retry_timer = job_retry_seconds;
			colonist.evaluated_work_revision = work_revision;
			colonist.evaluated_grid_revision = grid.getRevision();
			if (!selectJob(colonist))
			{
				colonist.state = ColonistState::Idle;
				updateIdleTarget(colonist, idleReason(colonist));
			}
		}
	}

	// 6. Move; arriving at the reserved access cell starts work, at the service cell refilling.
	if (!colonist.route.finished())
	{
		advanceAlongRoute(colonist, colonist.move_speed * dt);
		if (colonist.route.finished())
		{
			if (colonist.reservation.active() && colonist.state == ColonistState::MovingToWork)
				arriveAtWork(colonist);
			else if (colonist.in_service && colonist.state == ColonistState::MovingToService)
				arriveAtService(colonist);
			else
			{
				colonist.route.clear();
				if (colonist.has_idle_target && colonist.last_cell == colonist.idle_cell)
					updateIdleTarget(colonist, idleReason(colonist));
			}
		}
	}
}

// ---------------------------------------------------------------------------- needs and utilities (P06)

float ColonySimulation::needValue(const NeedValues& needs, NeedType need)
{
	switch (need)
	{
	case NeedType::Hunger: return needs.hunger;
	case NeedType::Thirst: return needs.thirst;
	case NeedType::Oxygen: break;
	}
	return needs.oxygen;
}

const char* ColonySimulation::needLabel(NeedType need)
{
	switch (need)
	{
	case NeedType::Hunger: return "food";
	case NeedType::Thirst: return "water";
	case NeedType::Oxygen: break;
	}
	return "oxygen";
}

int ColonySimulation::countLiving() const
{
	int living = 0;
	for (const ColonistRecord& colonist : colonists)
		living += colonist.state != ColonistState::Dead ? 1 : 0;
	return living;
}

void ColonySimulation::computeUtilities()
{
	// Plan C7, once per tick before needs, tasks and production: all-or-nothing power;
	// water from powered extractors allocated to drinkers first (lowest Thirst first, then
	// colonist ID), then Oxygenators, then the other consumers (Greenhouses), each in
	// building-ID order and only with its full flow; oxygen capacity of the operational
	// Oxygenators against every living colonist on an inside cell.
	const NeedRules& rules = getNeedRules();
	UtilitySnapshot snapshot;
	for (BuildingRecord& building : buildings)
	{
		building.powered = false;
		building.water_supplied = false;
		building.operational = false;
		const BuildingDefinition* def = findDefinition(building.type);
		if (!def || !building.isComplete() || !building.enabled)
			continue;
		snapshot.power_generated += def->power_output;
		snapshot.power_demand += def->power_demand;
	}
	snapshot.powered = snapshot.power_demand <= snapshot.power_generated + flow_epsilon;
	for (BuildingRecord& building : buildings)
	{
		const BuildingDefinition* def = findDefinition(building.type);
		if (!def || !building.isComplete() || !building.enabled)
			continue;
		building.powered = def->power_demand <= 0.0f || snapshot.powered;
		if (!building.powered)
			snapshot.stopped.push_back(building.id);
		else
			snapshot.water_produced += def->water_output;
	}

	float remaining = snapshot.water_produced;
	const float drink_flow = rules.drink_per_second * rules.water_per_thirst_point;
	std::vector<ColonistRecord*> drinkers;
	for (ColonistRecord& colonist : colonists)
	{
		colonist.water_allocated = false;
		if (colonist.state == ColonistState::Refilling && colonist.in_service && colonist.service_need == NeedType::Thirst)
			drinkers.push_back(&colonist);
	}
	std::stable_sort(drinkers.begin(), drinkers.end(), [](const ColonistRecord* a, const ColonistRecord* b) {
		if (a->needs.thirst != b->needs.thirst)
			return a->needs.thirst < b->needs.thirst;
		return a->id < b->id;
	});
	for (ColonistRecord* drinker : drinkers)
	{
		if (remaining + flow_epsilon >= drink_flow)
		{
			drinker->water_allocated = true;
			remaining -= drink_flow;
			snapshot.water_for_drinking += drink_flow;
			++snapshot.drinkers_served;
		}
		else
			++snapshot.drinkers_waiting;
	}
	for (int pass = 0; pass < 2; ++pass)
	{
		for (BuildingRecord& building : buildings)
		{
			const BuildingDefinition* def = findDefinition(building.type);
			if (!def || !building.isComplete() || !building.enabled || !building.powered || def->water_demand <= 0.0f)
				continue;
			if ((pass == 0) != (def->oxygen_capacity > 0))
				continue;
			if (remaining + flow_epsilon >= def->water_demand)
			{
				building.water_supplied = true;
				remaining -= def->water_demand;
				snapshot.water_for_buildings += def->water_demand;
			}
			else
				snapshot.stopped.push_back(building.id);
		}
	}

	std::uint64_t signature = 1469598103934665603ull;
	auto mix = [&signature](std::uint64_t value) { signature = (signature ^ value) * 1099511628211ull; };
	for (BuildingRecord& building : buildings)
	{
		const BuildingDefinition* def = findDefinition(building.type);
		if (!def || !building.isComplete() || !building.enabled)
			continue;
		if (def->water_demand <= 0.0f)
			building.water_supplied = true;
		building.operational = building.powered && building.water_supplied;
		if (building.operational)
			snapshot.oxygen_capacity += def->oxygen_capacity;
		mix(building.id);
		mix(building.operational ? 1u : 0u);
	}
	for (const ColonistRecord& colonist : colonists)
		if (colonist.state != ColonistState::Dead && grid.getZone(colonist.last_cell) == Zone::Inside)
			++snapshot.indoor_population;
	snapshot.oxygen_covered = snapshot.oxygen_capacity > 0 && snapshot.indoor_population <= snapshot.oxygen_capacity;
	mix(snapshot.oxygen_covered ? 1u : 0u);
	mix(snapshot.water_produced > flow_epsilon ? 1u : 0u);
	utilities = snapshot;
	// Operation changes can make jobs and services (in)eligible: idle colonists re-evaluate.
	if (signature != utility_signature)
	{
		utility_signature = signature;
		plan_dirty = true;
		++work_revision;
	}
}

bool ColonySimulation::isSuppliedByMine(const ColonistRecord& colonist) const
{
	// A Miner working at a powered mine breathes the mine's local supply; this never adds
	// base capacity or refills anyone else (plan C6.1).
	if (colonist.state != ColonistState::Working || !colonist.reservation.active() || !colonist.route.finished())
		return false;
	const BuildingRecord* building = findBuilding(colonist.reservation.building);
	const BuildingDefinition* def = building ? findDefinition(building->type) : nullptr;
	return building && def && def->required_deposit && building->operational &&
		containsCell(building->access_cells, colonist.last_cell);
}

float ColonySimulation::currentDrain(const ColonistRecord& colonist, NeedType need) const
{
	const NeedRules& rules = getNeedRules();
	if (need != NeedType::Oxygen)
		return rules.drainFor(need);
	if (grid.getZone(colonist.last_cell) == Zone::Inside)
		return utilities.oxygen_covered ? 0.0f : rules.oxygen_drain;
	return isSuppliedByMine(colonist) ? 0.0f : rules.oxygen_drain;
}

void ColonySimulation::decayNeeds(ColonistRecord& colonist, float dt)
{
	// The temporary P03 scripted walker has no needs.
	if (colonist.state == ColonistState::Dead || colonist.has_debug_route)
		return;
	// Dev tool (F2): needs stay full, so nothing ever becomes urgent.
	if (infinite_needs)
	{
		colonist.needs = NeedValues();
		return;
	}
	for (NeedType need : need_order)
	{
		float& value = needRef(colonist.needs, need);
		value = std::max(0.0f, value - currentDrain(colonist, need) * dt);
	}
	for (NeedType need : need_order)
		if (needValue(colonist.needs, need) <= 0.0f)
		{
			killColonist(colonist, need);
			return;
		}
}

void ColonySimulation::killColonist(ColonistRecord& colonist, NeedType cause)
{
	plan_dirty = true;
	needRef(colonist.needs, cause) = 0.0f;
	colonist.in_service = false;
	colonist.service_building = INVALID_BUILDING;
	colonist.meal_taken = false;
	colonist.water_allocated = false;
	releaseReservation(colonist, "dead"); // frees the slot at once (C6)
	colonist.state = ColonistState::Dead;
	colonist.route.clear();
	colonist.current_dome = INVALID_BUILDING;
	colonist.has_idle_target = false;
	colonist.need_alert.clear();
	colonist.death_cause = cause == NeedType::Oxygen ? "lack of oxygen" : cause == NeedType::Thirst ? "thirst" : "hunger";
	colonist.status = "dead (" + colonist.death_cause + ")";
	++work_revision;
}

bool ColonySimulation::doorRefillsSuits(const BuildingRecord& building) const
{
	return building.door_index && building.isComplete() && building.enabled && grid.isDoorOpen(*building.door_index) &&
		building.powered && utilities.oxygen_covered;
}

std::vector<Cell> ColonySimulation::serviceTargets(NeedType need, std::vector<BuildingId>* owners) const
{
	const NeedRules& rules = getNeedRules();
	std::vector<Cell> cells;
	auto add = [&](Cell cell, BuildingId id) {
		if (!grid.isWalkable(cell))
			return;
		cells.push_back(cell);
		if (owners)
			owners->push_back(id);
	};
	for (const BuildingRecord& building : buildings)
	{
		const BuildingDefinition* def = findDefinition(building.type);
		if (!def || !building.isComplete() || !building.enabled)
			continue;
		switch (need)
		{
		case NeedType::Oxygen:
			if (doorRefillsSuits(building))
				for (const DoorPortal& crossing : building.crossings)
					add(crossing.inside, building.id);
			break;
		case NeedType::Thirst:
			if (utilities.water_produced > flow_epsilon && def->offersService(ServiceType::Drink))
				for (Cell cell : usableAccessCells(building))
					add(cell, building.id);
			break;
		case NeedType::Hunger:
			if (inventory.get(ResourceType::Vegetables) >= rules.vegetables_per_meal && def->offersService(ServiceType::Eat))
				for (Cell cell : usableAccessCells(building))
					add(cell, building.id);
			break;
		}
	}
	return cells;
}

std::string ColonySimulation::serviceUnavailableReason(NeedType need) const
{
	if (!serviceTargets(need).empty())
		return "";
	if (need == NeedType::Oxygen)
	{
		bool any_door = false;
		for (const BuildingRecord& building : buildings)
			any_door = any_door || (building.door_index && building.isComplete());
		if (!any_door)
			return "no Exit Door to refill the suit";
		if (!utilities.powered)
			return "no suit refill: the Exit Door has no power";
		if (utilities.oxygen_capacity == 0)
			return "no suit refill: no working Oxygenator";
		if (!utilities.oxygen_covered)
			return "no suit refill: Oxygenators cover " + std::to_string(utilities.oxygen_capacity) + " of " +
				std::to_string(utilities.indoor_population) + " indoors";
		return "no suit refill: the Exit Door is closed";
	}
	const ServiceType service = need == NeedType::Thirst ? ServiceType::Drink : ServiceType::Eat;
	bool any_point = false;
	bool any_entrance = false;
	for (const BuildingRecord& building : buildings)
	{
		const BuildingDefinition* def = findDefinition(building.type);
		if (!def || !building.isComplete() || !building.enabled || !def->offersService(service))
			continue;
		any_point = true;
		any_entrance = any_entrance || !usableAccessCells(building).empty();
	}
	if (!any_point)
		return need == NeedType::Thirst ? "no Storage to drink at" : "no Storage to eat at";
	if (!any_entrance)
		return "the Storage has no entrance (connect it to a corridor)";
	if (need == NeedType::Thirst)
		return "no water (needs a powered Water Extractor)";
	return "no vegetables";
}

bool ColonySimulation::startService(ColonistRecord& colonist, std::string& reason)
{
	// Several urgent needs: the one with the shortest time to zero after travel wins, tie
	// order Oxygen, Thirst, Hunger (plan C6/C6.1).
	const NeedRules& rules = getNeedRules();
	bool found = false;
	NeedType best_need = NeedType::Oxygen;
	Cell best_cell;
	BuildingId best_owner = INVALID_BUILDING;
	float best_score = 0.0f;
	std::string missing;
	const float speed = std::max(colonist.move_speed, 0.01f);
	for (NeedType need : need_order)
	{
		const float value = needValue(colonist.needs, need);
		if (value > rules.refill_threshold)
			continue;
		std::vector<BuildingId> owners;
		const std::vector<Cell> targets = serviceTargets(need, &owners);
		Cell cell;
		if (targets.empty() || !grid.findNearest(colonist.last_cell, targets, cell, path_scratch))
		{
			const std::string why = targets.empty() ? serviceUnavailableReason(need)
				: std::string("no route to a ") + needLabel(need) + " point";
			missing += (missing.empty() ? "" : "; ") + std::string("needs ") + needLabel(need) + ": " + why;
			continue;
		}
		const float drain = currentDrain(colonist, need);
		const float travel = static_cast<float>(path_scratch.size() > 0 ? path_scratch.size() - 1 : 0) * grid.getCellSize() / speed;
		const float score = drain > 0.0f ? value / drain - travel : std::numeric_limits<float>::max();
		if (!found || score < best_score)
		{
			found = true;
			best_score = score;
			best_need = need;
			best_cell = cell;
			for (std::size_t i = 0; i < targets.size(); ++i)
				if (targets[i] == cell)
				{
					best_owner = owners[i];
					break;
				}
		}
	}
	if (!found)
	{
		reason = missing;
		return false;
	}

	// Release the work slot before going to the service (C6.1).
	if (colonist.reservation.active())
		releaseReservation(colonist, std::string("needs ") + needLabel(best_need));
	colonist.has_idle_target = false;
	colonist.in_service = true;
	colonist.service_need = best_need;
	colonist.service_building = best_owner;
	colonist.service_cell = best_cell;
	colonist.service_timer = 0.0f;
	colonist.meal_taken = false;
	colonist.water_allocated = false;
	if (!planRoute(colonist, best_cell))
	{
		reason = "no route to " + describeBuilding(best_owner);
		endService(colonist, false, reason);
		return false;
	}
	if (colonist.route.finished())
	{
		arriveAtService(colonist);
		return colonist.in_service;
	}
	colonist.state = ColonistState::MovingToService;
	const char* verb = best_need == NeedType::Oxygen ? "refill the suit" : best_need == NeedType::Thirst ? "drink" : "eat";
	colonist.status = std::string("going to ") + verb + " at " + describeBuilding(best_owner);
	return true;
}

bool ColonySimulation::isServiceStillValid(const ColonistRecord& colonist) const
{
	const BuildingRecord* building = findBuilding(colonist.service_building);
	const BuildingDefinition* def = building ? findDefinition(building->type) : nullptr;
	if (!building || !def || !building->isComplete() || !building->enabled)
		return false;
	switch (colonist.service_need)
	{
	case NeedType::Oxygen:
	{
		if (!doorRefillsSuits(*building))
			return false;
		for (const DoorPortal& crossing : building->crossings)
			if (crossing.inside == colonist.service_cell)
				return true;
		return false;
	}
	case NeedType::Thirst:
		return def->offersService(ServiceType::Drink) && utilities.water_produced > flow_epsilon &&
			containsCell(building->access_cells, colonist.service_cell) && isUsableAccess(*building, colonist.service_cell);
	case NeedType::Hunger:
		return def->offersService(ServiceType::Eat) && containsCell(building->access_cells, colonist.service_cell) &&
			isUsableAccess(*building, colonist.service_cell) &&
			(colonist.meal_taken || inventory.get(ResourceType::Vegetables) >= getNeedRules().vegetables_per_meal);
	}
	return false;
}

void ColonySimulation::arriveAtService(ColonistRecord& colonist)
{
	colonist.route.clear();
	// Entering the service cell changes state only if the service is still there (C6.1).
	if (!(colonist.last_cell == colonist.service_cell) || !isServiceStillValid(colonist))
	{
		endService(colonist, false, std::string("the ") + needLabel(colonist.service_need) + " service is no longer available");
		return;
	}
	if (colonist.service_need == NeedType::Hunger && !colonist.meal_taken)
	{
		ResourceAmounts meal;
		meal[ResourceType::Vegetables] = getNeedRules().vegetables_per_meal;
		if (inventory.apply(meal, ResourceAmounts()) != Inventory::Refusal::None)
		{
			endService(colonist, false, "no vegetables left");
			return;
		}
		colonist.meal_taken = true;
		++work_revision; // inventory changed
	}
	colonist.state = ColonistState::Refilling;
	const std::string where = describeBuilding(colonist.service_building);
	switch (colonist.service_need)
	{
	case NeedType::Oxygen: colonist.status = "refilling the suit at " + where; break;
	case NeedType::Thirst: colonist.status = "drinking at " + where; break;
	case NeedType::Hunger: colonist.status = "eating at " + where; break;
	}
}

void ColonySimulation::endService(ColonistRecord& colonist, bool finished, const std::string& reason)
{
	colonist.in_service = false;
	colonist.service_building = INVALID_BUILDING;
	colonist.service_timer = 0.0f;
	colonist.meal_taken = false;
	colonist.water_allocated = false;
	if (colonist.state != ColonistState::Dead)
		colonist.state = ColonistState::Idle;
	colonist.current_dome = INVALID_BUILDING;
	colonist.has_idle_target = false;
	colonist.job_retry_timer = 0.0f; // look for work (or the next need) at once
	colonist.service_retry_timer = finished ? 0.0f : getNeedRules().service_retry_seconds;
	colonist.status = finished ? reason : "idle: " + reason;
	stopAtCellCentre(colonist);
}

void ColonySimulation::performServices(float dt)
{
	const NeedRules& rules = getNeedRules();
	for (ColonistRecord& colonist : colonists)
	{
		if (colonist.state == ColonistState::Dead)
			continue;
		if (colonist.in_service && colonist.state == ColonistState::Refilling)
		{
			if (!isServiceStillValid(colonist))
			{
				endService(colonist, false, std::string("the ") + needLabel(colonist.service_need) + " service stopped");
				continue;
			}
			const std::string where = describeBuilding(colonist.service_building);
			switch (colonist.service_need)
			{
			case NeedType::Thirst:
				// Water flows only to drinkers allocated in this tick's snapshot (C7).
				if (colonist.water_allocated)
				{
					colonist.needs.thirst = std::min(100.0f, colonist.needs.thirst + rules.drink_per_second * dt);
					colonist.status = "drinking at " + where;
				}
				else
					colonist.status = "waiting for water at " + where;
				if (colonist.needs.thirst >= 100.0f - 1e-4f)
				{
					colonist.needs.thirst = 100.0f;
					endService(colonist, true, "finished drinking");
				}
				break;
			case NeedType::Hunger:
				colonist.service_timer += dt;
				if (colonist.service_timer + 1e-4f >= rules.eat_seconds)
				{
					colonist.needs.hunger = 100.0f;
					endService(colonist, true, "finished eating");
				}
				break;
			case NeedType::Oxygen:
				colonist.needs.oxygen = std::min(100.0f, colonist.needs.oxygen + rules.suit_refill_per_second * dt);
				if (colonist.needs.oxygen >= 100.0f - 1e-4f)
				{
					colonist.needs.oxygen = 100.0f;
					endService(colonist, true, "suit refilled");
				}
				break;
			}
			continue;
		}
		// Passing through the chamber of a powered airlock while the base has oxygen also
		// tops the suit up (the inward-crossing refill of plan C6.1).
		const BuildingRecord* building = buildingAt(colonist.last_cell);
		if (building && containsCell(building->inside_cells, colonist.last_cell) && doorRefillsSuits(*building))
			colonist.needs.oxygen = std::min(100.0f, colonist.needs.oxygen + rules.suit_refill_per_second * dt);
	}
}

bool ColonySimulation::suitAllowsOutdoorJob(const ColonistRecord& colonist, Cell job_cell, const std::vector<Cell>& path_to_job) const
{
	// Outside cells on the way out plus the way back to the nearest suit refill point must
	// leave the suit above the threshold (plan C6). Without any refill point the return
	// trip cannot be planned, so only the way out counts.
	const NeedRules& rules = getNeedRules();
	auto outsideCells = [this](const std::vector<Cell>& path) {
		int count = 0;
		for (std::size_t i = 1; i < path.size(); ++i)
			count += grid.getZone(path[i]) == Zone::Outside ? 1 : 0;
		return count;
	};
	int cells = outsideCells(path_to_job);
	const std::vector<Cell> refill = serviceTargets(NeedType::Oxygen);
	if (!refill.empty())
	{
		Cell target;
		if (!grid.findNearest(job_cell, refill, target, return_scratch))
			return false;
		cells += outsideCells(return_scratch);
	}
	const float seconds = static_cast<float>(cells) * grid.getCellSize() / std::max(colonist.move_speed, 0.01f);
	return colonist.needs.oxygen - rules.oxygen_drain * seconds > rules.refill_threshold;
}

bool ColonySimulation::isIdleTargetValid(const ColonistRecord& colonist) const
{
	if (!grid.isWalkable(colonist.idle_cell))
		return false;
	if (colonist.idle_dome != INVALID_BUILDING)
	{
		const BuildingRecord* dome = findBuilding(colonist.idle_dome);
		return dome && dome->isComplete() && containsCell(usableAccessCells(*dome), colonist.idle_cell);
	}
	return grid.getZone(colonist.idle_cell) == Zone::Inside && !isDoorCell(colonist.idle_cell);
}

void ColonySimulation::updateIdleTarget(ColonistRecord& colonist, const std::string& reason)
{
	// Idle rule (plan C6): wait at the nearest reachable entrance of a completed dome
	// (inside it, hidden); with no dome, on the nearest inside cell that is not a door
	// cell; with no reachable inside cell, where it stands.
	const bool heading_there = colonist.route.finished() ? colonist.last_cell == colonist.idle_cell
		: colonist.route_goal == colonist.idle_cell;
	const bool keep = colonist.has_idle_target && colonist.idle_grid_revision == grid.getRevision() &&
		heading_there && isIdleTargetValid(colonist);
	if (!keep)
	{
		colonist.has_idle_target = false;
		std::vector<Cell> targets;
		std::vector<BuildingId> owners;
		for (const BuildingRecord& building : buildings)
		{
			const BuildingDefinition* def = findDefinition(building.type);
			if (!def || !def->isDome() || !building.isComplete())
				continue;
			for (Cell cell : usableAccessCells(building))
				if (grid.isWalkable(cell))
				{
					targets.push_back(cell);
					owners.push_back(building.id);
				}
		}
		if (targets.empty())
			for (const BuildingRecord& building : buildings)
				for (Cell cell : building.inside_cells)
					if (grid.getZone(cell) == Zone::Inside && grid.isWalkable(cell) && !isDoorCell(cell) && !containsCell(targets, cell))
					{
						targets.push_back(cell);
						owners.push_back(INVALID_BUILDING);
					}
		Cell found;
		if (!targets.empty() && grid.findNearest(colonist.last_cell, targets, found, path_scratch))
		{
			colonist.has_idle_target = true;
			colonist.idle_cell = found;
			colonist.idle_dome = INVALID_BUILDING;
			for (std::size_t i = 0; i < targets.size(); ++i)
				if (targets[i] == found)
				{
					colonist.idle_dome = owners[i];
					break;
				}
			colonist.idle_grid_revision = grid.getRevision();
			if (!(colonist.route.finished() && colonist.last_cell == found) && !planRoute(colonist, found))
			{
				colonist.has_idle_target = false;
				stopAtCellCentre(colonist);
			}
			colonist.state = ColonistState::Idle;
		}
	}

	const std::string alert = colonist.need_alert.empty() ? std::string() : colonist.need_alert + "; ";
	if (!colonist.has_idle_target)
	{
		colonist.status = alert + "idle: " + reason;
		return;
	}
	const std::string where = colonist.idle_dome != INVALID_BUILDING ? describeBuilding(colonist.idle_dome) : std::string("the base");
	const bool arrived = colonist.route.finished() && colonist.last_cell == colonist.idle_cell;
	colonist.status = alert + "idle: " + reason + (arrived ? " - waiting in " : " - going to wait in ") + where;
}

// ---------------------------------------------------------------------------- buildings (P05)

PlacementResult ColonySimulation::validatePlacement(BuildingType type, Cell origin, int quarter_turns,
	const std::vector<Cell>* pending_corridors, const std::vector<Cell>* order_cells) const
{
	PlacementResult result;
	auto fail = [&result](const std::string& code, const std::string& reason) {
		result.valid = false;
		result.code = code;
		result.reason = reason;
		return result;
	};
	const BuildingDefinition* def = findDefinition(type);
	if (!def)
		return fail("unknown_type", "unknown building type");

	// Shared quarter-turn transform (C5): cells, access offsets, inside cells and door
	// crossings rotate together.
	const int q = footprint::normalizeQuarterTurns(quarter_turns);
	footprint::rotatedSize(def->footprint_width, def->footprint_height, q, result.width, result.height);
	auto place = [&](Cell offset) {
		const Cell rotated = footprint::rotateOffset(offset, def->footprint_width, def->footprint_height, q);
		return Cell{ origin.x + rotated.x, origin.z + rotated.z };
	};
	for (int dz = 0; dz < def->footprint_height; ++dz)
		for (int dx = 0; dx < def->footprint_width; ++dx)
			result.footprint_cells.push_back(place(Cell{ dx, dz }));
	for (Cell offset : def->inside_offsets)
		result.inside_cells.push_back(place(offset));
	for (const DoorPortal& crossing : def->crossings)
		result.crossings.push_back(DoorPortal{ place(crossing.outside), place(crossing.inside) });
	const bool walkable_footprint = def->hasWalkableFootprint();
	bool access_off_map = false;
	for (Cell access : def->access_offsets)
	{
		const Cell cell = place(access);
		if (!grid.inBounds(cell))
		{
			// A corridor keeps the neighbours that exist; other buildings need all of them.
			access_off_map = access_off_map || !walkable_footprint;
			continue;
		}
		result.access_cells.push_back(cell);
	}

	for (Cell cell : result.footprint_cells)
		if (!grid.inBounds(cell))
			return fail("out_of_bounds", "the footprint leaves the map");
	if (access_off_map)
		return fail("access_blocked", "an access cell is outside the map");

	// Deposits (4 x 4): only a mine may cover one, and it must cover the whole of exactly
	// one free deposit of its own resource; those cells become part of its footprint (C5).
	std::vector<std::size_t> covered;
	bool partial = false;
	for (std::size_t i = 0; i < scenario.deposits.size(); ++i)
	{
		int inside = 0;
		const std::vector<Cell> cells = scenario.deposits[i].cells();
		for (Cell cell : cells)
			inside += containsCell(result.footprint_cells, cell) ? 1 : 0;
		if (inside > 0)
			covered.push_back(i);
		if (inside > 0 && inside < static_cast<int>(cells.size()))
			partial = true;
	}
	if (def->required_deposit)
	{
		std::size_t matching = 0;
		for (std::size_t index : covered)
		{
			if (scenario.deposits[index].type != *def->required_deposit)
				return fail("wrong_deposit", def->label + " covers a deposit of the wrong resource");
			++matching;
			result.deposit_index = index;
		}
		if (matching != 1)
			return fail("needs_deposit", def->label + " must cover exactly one deposit of its resource");
		if (partial)
			return fail("needs_deposit", def->label + " must cover the whole 4 x 4 deposit");
		for (const BuildingRecord& other : buildings)
			if (other.deposit_index == result.deposit_index)
				return fail("deposit_taken", "that deposit already has " + describeBuilding(other.id));
	}
	else if (!covered.empty())
		return fail("deposit_in_the_way", "only a mine can be built on a deposit");

	for (Cell cell : result.footprint_cells)
	{
		if (const BuildingRecord* other = buildingAt(cell))
			return fail("occupied", "the footprint overlaps " + describeBuilding(other->id) + " at " + cellText(cell));
		if (pending_corridors && containsCell(*pending_corridors, cell))
			return fail("occupied", "the footprint overlaps a planned corridor at " + cellText(cell));
		for (const InitialColonistDefinition& spawn : scenario.initial_colonists)
			if (spawn.cell == cell && !walkable_footprint) // colonists may start in a corridor
				return fail("spawn_cell", "the footprint covers a colonist spawn cell " + cellText(cell));
		const bool own_deposit = result.deposit_index && scenario.deposits[*result.deposit_index].contains(cell);
		if (grid.isBlocked(cell) && !own_deposit)
			return fail("occupied", "the footprint overlaps a blocked cell at " + cellText(cell));
	}
	// Access cells of other buildings stay free, except that a corridor may run over a
	// dome's entrance candidates (that is how a dome gets its entrance). A corridor never
	// reserves its neighbours: a blueprint is built from any free neighbour (P07; the
	// popup says when none is left) and a completed one needs none.
	for (const BuildingRecord& other : buildings)
	{
		const BuildingDefinition* other_def = findDefinition(other.type);
		const bool other_corridor = other_def && other_def->placement == PlacementKind::Corridor;
		if (other_corridor)
			continue;
		const bool corridor_allowed = def->placement == PlacementKind::Corridor && other_def && (other_def->isDome() || other_corridor);
		for (Cell access : other.access_cells)
			if (containsCell(result.footprint_cells, access) && !corridor_allowed)
				return fail("blocks_access", "it would cover an access cell of " + describeBuilding(other.id));
	}
	if (!walkable_footprint)
		for (const ColonistRecord& colonist : colonists)
		{
			if (colonist.state == ColonistState::Dead)
				continue;
			if (containsCell(result.footprint_cells, colonist.last_cell) ||
				(!colonist.route.finished() && containsCell(result.footprint_cells, colonist.route.cells[colonist.route.next_index])))
				return fail("colonist_in_the_way", colonist.name + " is standing there");
		}

	// The base network (C5): corridors grow from the network, domes need an entrance
	// candidate on it, and everything else keeps its cells off it.
	auto onNetwork = [this](Cell cell) { return isNetworkCell(cell) || grid.getZone(cell) == Zone::Inside; };
	if (def->placement == PlacementKind::Corridor)
	{
		// It joins next to an Exit Door chamber or another corridor, or on an entrance
		// candidate of a dome (walkable domes, P06: the dome opens onto it).
		bool joined = false;
		const Cell cell = result.footprint_cells.front();
		for (const Cell neighbour : { Cell{ cell.x + 1, cell.z }, Cell{ cell.x - 1, cell.z }, Cell{ cell.x, cell.z + 1 }, Cell{ cell.x, cell.z - 1 } })
		{
			const std::string side = airlockSideProblem(cell, neighbour);
			if (!side.empty())
				return fail("airlock_side", side);
			joined = joined || isPassageCell(neighbour) || (pending_corridors && containsCell(*pending_corridors, neighbour));
		}
		for (const BuildingRecord& other : buildings)
		{
			const BuildingDefinition* other_def = findDefinition(other.type);
			if (!other_def || !other_def->isDome() || !containsCell(other.access_cells, cell))
				continue;
			// A corridor on a dome door covers both of its cells: the other one must be a
			// corridor already, or a cell of the same order.
			Cell partner;
			if (doorPartner(other.access_cells, cell, partner) && !isPassageCell(partner) &&
				!(pending_corridors && containsCell(*pending_corridors, partner)) &&
				!(order_cells && containsCell(*order_cells, partner)))
				return fail("half_door", "a corridor must cover both cells of the door of " + describeBuilding(other.id) +
					" (" + cellText(cell) + " and " + cellText(partner) + ")");
			joined = true;
		}
		if (!joined)
			return fail("needs_network", "a corridor must join the base: build it next to an Exit Door chamber, another corridor or a dome entrance");
		const std::string joint = narrowJoint(cell, pending_corridors, order_cells);
		if (!joint.empty())
			return fail("narrow_joint", joint);
	}
	else if (def->isDome())
	{
		bool entrance = false;
		for (Cell access : result.access_cells)
		{
			// A dome is entered from a corridor or a chamber, never from another dome.
			const BuildingRecord* other = buildingAt(access);
			const BuildingDefinition* other_def = other ? findDefinition(other->type) : nullptr;
			if (other && other_def && !other_def->hasWalkableFootprint())
				return fail("access_blocked", "an entrance of " + def->label + " would open into " + describeBuilding(other->id));
			if (!isPassageCell(access))
				continue;
			// The door may open onto an airlock chamber only beyond its far end.
			for (Cell cell : result.footprint_cells)
				if (areNeighbours(cell, access))
				{
					const std::string side = airlockSideProblem(cell, access);
					if (!side.empty())
						return fail("airlock_side", side);
				}
			// Two-cell doors: a door opens onto the base only with both cells on it.
			Cell partner;
			if (doorPartner(result.access_cells, access, partner) && !isPassageCell(partner))
				return fail("half_door", "a door of " + def->label + " would touch the corridor with one cell only at " +
					cellText(access) + ": both door cells must be on the corridor");
			entrance = true;
		}
		if (!entrance)
			return fail("needs_network", def->label + " needs a door (both cells) on a corridor or an Exit Door chamber");
	}
	else
	{
		// An airlock chamber that touches the network joins it with its whole width too.
		if (def->placement == PlacementKind::Airlock)
		{
			// ...and only through its far end: no corridor or other chamber along its sides.
			const std::vector<Cell> ends = airlockEndCells(result.inside_cells, result.crossings);
			for (Cell cell : result.inside_cells)
			{
				for (const Cell neighbour : { Cell{ cell.x + 1, cell.z }, Cell{ cell.x - 1, cell.z }, Cell{ cell.x, cell.z + 1 }, Cell{ cell.x, cell.z - 1 } })
				{
					if (containsCell(result.inside_cells, neighbour) || !isPassageCell(neighbour))
						continue;
					std::string side = containsCell(ends, neighbour) ? airlockSideProblem(cell, neighbour) : std::string();
					if (!containsCell(ends, neighbour))
						side = def->label + " would touch the base with a side of its chamber at " + cellText(cell) +
							": the chamber only joins the base at its far end";
					if (!side.empty())
						return fail("airlock_side", side);
				}
				const std::string joint = narrowJoint(cell, &result.inside_cells, nullptr);
				if (!joint.empty())
					return fail("narrow_joint", joint);
			}
		}
		// Exterior buildings and the airlock's own access cells stay outside the network.
		for (Cell access : result.access_cells)
			if (onNetwork(access))
				return fail("on_network", def->label + " must be reached from outside the base");
		if (def->zone == BuildingZone::Exterior)
			for (Cell cell : result.footprint_cells)
				if (onNetwork(cell))
					return fail("on_network", def->label + " must be built outside the base");
	}

	// Access cells must be walkable: every one for a blocked footprint, at least one for a
	// corridor or an airlock (built from any free neighbour).
	bool any_walkable = false;
	for (Cell access : result.access_cells)
	{
		const bool walkable = grid.isWalkable(access) && !containsCell(result.footprint_cells, access);
		any_walkable = any_walkable || walkable;
		if (!walkable && !walkable_footprint)
			return fail("access_blocked", "access cell " + cellText(access) + " is blocked");
	}
	if (!any_walkable)
		return fail("access_blocked", def->label + " has no free access cell");

	result.valid = true;
	result.code = "ok";
	result.reason = "valid placement";
	return result;
}

PlacementResult ColonySimulation::validateConstruction(BuildingType type, Cell origin, int quarter_turns) const
{
	PlacementResult result = validatePlacement(type, origin, quarter_turns);
	if (!result.valid)
		return result;
	const BuildingDefinition* def = findDefinition(type);
	result.cost = def->cost;
	// Plan C5 `enclosed`: the new cells must not cut the outside into separate regions that
	// hold exterior targets. Corridors and airlocks close only the cells that become inside
	// (the airlock apron stays outside); everything else closes its footprint.
	const std::vector<Cell>& closed = def->hasWalkableFootprint() ? result.inside_cells : result.footprint_cells;
	std::vector<Cell> extra_targets;
	if (def->zone == BuildingZone::Exterior)
		extra_targets = result.access_cells;
	for (const DoorPortal& crossing : result.crossings)
		extra_targets.push_back(crossing.outside);
	const std::string problem = enclosureProblem(closed, extra_targets);
	if (!problem.empty())
	{
		result.valid = false;
		result.code = "enclosed";
		result.reason = problem;
		return result;
	}
	// Paid once at placement (plan P07); the check uses the inventory after earlier orders.
	if (!isBuildingFree() && !inventory.has(def->cost))
	{
		result.valid = false;
		result.code = "cannot_afford";
		result.reason = def->label + " costs " + costText(def->cost) + ": not enough in the inventory";
		return result;
	}
	result.reason = god_mode ? "valid placement (free and instant: God Mode)"
		: infinite_resources ? "valid placement (free: infinite resources)" : "valid placement, costs " + costText(def->cost);
	if (isBuildingFree())
		result.cost = ResourceAmounts();
	return result;
}

std::string ColonySimulation::enclosureProblem(const std::vector<Cell>& closed, const std::vector<Cell>& extra_targets) const
{
	const int width = grid.getWidth();
	const int height = grid.getHeight();
	if (width <= 0 || height <= 0)
		return "";
	auto index = [width](Cell cell) { return static_cast<std::size_t>(cell.z * width + cell.x); };
	// Open outside cells: walkable, not a corridor/chamber cell (planned or complete), not
	// a dome footprint, not closed by this order. Free deposits are open: they are targets.
	std::vector<std::uint8_t> open(static_cast<std::size_t>(width * height), 0);
	for (int z = 0; z < height; ++z)
		for (int x = 0; x < width; ++x)
			open[index(Cell{ x, z })] = grid.isWalkable(Cell{ x, z }) ? 1 : 0;
	std::vector<std::uint8_t> deposit_taken(scenario.deposits.size(), 0);
	for (const BuildingRecord& building : buildings)
	{
		const BuildingDefinition* def = findDefinition(building.type);
		for (Cell cell : building.inside_cells)
			if (grid.inBounds(cell))
				open[index(cell)] = 0;
		if (def && def->isDome())
			for (Cell cell : building.footprint_cells)
				open[index(cell)] = 0;
		if (building.deposit_index && *building.deposit_index < deposit_taken.size())
			deposit_taken[*building.deposit_index] = 1;
	}

	std::vector<Cell> targets;
	std::vector<std::string> names;
	for (std::size_t i = 0; i < scenario.deposits.size(); ++i)
	{
		const Cell cell = scenario.deposits[i].cell;
		if (deposit_taken[i] || containsCell(closed, cell) || !grid.inBounds(cell))
			continue;
		for (Cell part : scenario.deposits[i].cells())
			if (grid.inBounds(part) && !containsCell(closed, part))
				open[index(part)] = 1;
		targets.push_back(cell);
		names.push_back(std::string("the ") + (scenario.deposits[i].type == DepositType::Iron ? "iron" : "copper") + " deposit");
	}
	for (Cell cell : closed)
		if (grid.inBounds(cell))
			open[index(cell)] = 0;
	for (const BuildingRecord& building : buildings)
	{
		const BuildingDefinition* def = findDefinition(building.type);
		if (def && def->zone == BuildingZone::Exterior)
			for (Cell cell : building.access_cells)
			{
				targets.push_back(cell);
				names.push_back("the access of " + describeBuilding(building.id));
			}
		for (const DoorPortal& crossing : building.crossings)
		{
			targets.push_back(crossing.outside);
			names.push_back("the outer side of " + describeBuilding(building.id));
		}
	}
	for (const ColonistRecord& colonist : colonists)
		if (colonist.state != ColonistState::Dead && grid.getZone(colonist.last_cell) == Zone::Outside)
		{
			targets.push_back(colonist.last_cell);
			names.push_back(colonist.name);
		}
	for (Cell cell : extra_targets)
	{
		targets.push_back(cell);
		names.push_back("the access of the new building");
	}

	// Flood the outside from the first open target; every open target must be reached.
	std::vector<std::uint8_t> reached(open.size(), 0);
	std::vector<Cell> frontier;
	for (Cell cell : targets)
		if (grid.inBounds(cell) && open[index(cell)])
		{
			reached[index(cell)] = 1;
			frontier.push_back(cell);
			break;
		}
	while (!frontier.empty())
	{
		const Cell cell = frontier.back();
		frontier.pop_back();
		for (const Cell next : { Cell{ cell.x + 1, cell.z }, Cell{ cell.x - 1, cell.z }, Cell{ cell.x, cell.z + 1 }, Cell{ cell.x, cell.z - 1 } })
		{
			if (!grid.inBounds(next) || !open[index(next)] || reached[index(next)])
				continue;
			reached[index(next)] = 1;
			frontier.push_back(next);
		}
	}
	for (std::size_t i = 0; i < targets.size(); ++i)
		if (grid.inBounds(targets[i]) && open[index(targets[i])] && !reached[index(targets[i])])
			return "it would enclose part of the outside: " + names[i] + " would be cut off";
	return "";
}

CorridorStripPreview ColonySimulation::previewCorridorStrip(Cell start, Cell cursor, bool along_x, int side) const
{
	CorridorStripPreview preview;
	preview.cells = corridorDragCells(start, cursor, along_x, side);
	const BuildingDefinition* def = findDefinition(BuildingType::Corridor);
	if (!def)
	{
		preview.code = "unknown_type";
		preview.reason = "no corridor definition";
		return preview;
	}
	// Each cell as if the other valid cells of the strip were already planned, so the strip
	// grows outwards from the network. Passes repeat until nothing changes: the first lane
	// of a row may join the network only through the second lane of the same row.
	// Two-cell doors: a cell on a dome door may count on the other door cell of the strip;
	// if that one ends up invalid, the first is refused too and the passes run again.
	preview.results.assign(preview.cells.size(), PlacementResult());
	std::vector<std::uint8_t> accepted(preview.cells.size(), 0);
	std::vector<Cell> candidates = preview.cells;   // strip cells that may still be placed
	std::vector<PlacementResult> late_refusals(preview.cells.size());
	for (bool restart = true; restart;)
	{
	restart = false;
	std::fill(accepted.begin(), accepted.end(), 0);
	preview.valid_cells.clear();
	preview.cost = ResourceAmounts();
	for (bool changed = true; changed;)
	{
		changed = false;
		for (std::size_t i = 0; i < preview.cells.size(); ++i)
		{
			if (accepted[i])
				continue;
			const Cell cell = preview.cells[i];
			if (!containsCell(candidates, cell))
			{
				preview.results[i] = late_refusals[i];   // refused after the other cells were settled
				continue;
			}
			PlacementResult result = validatePlacement(BuildingType::Corridor, cell, 0, &preview.valid_cells, &candidates);
			if (result.valid)
			{
				std::vector<Cell> closed = preview.valid_cells;
				closed.push_back(cell);
				const std::string problem = enclosureProblem(closed, {});
				if (!problem.empty())
				{
					result.valid = false;
					result.code = "enclosed";
					result.reason = problem;
				}
			}
			if (result.valid)
			{
				result.cost = def->cost;
				accepted[i] = 1;
				preview.valid_cells.push_back(cell);
				for (std::size_t r = 0; r < resource_type_count; ++r)
					preview.cost.values[r] += def->cost.values[r];
				changed = true;
			}
			else if (result.code != "needs_network" && result.code != "narrow_joint" && result.code != "half_door" &&
				result.code != "enclosed")
			{
				// Refused for a reason the rest of the strip cannot change (occupied, side of an
				// airlock ...): it leaves the strip, so it never completes a square or a door
				// for another cell.
				candidates.erase(std::remove(candidates.begin(), candidates.end(), cell), candidates.end());
				late_refusals[i] = result;
			}
			preview.results[i] = result;
		}
	}
	// A door cell whose partner was not accepted, or a cell whose joint is only one cell wide
	// once the refused cells are gone, is refused; then everything is redone. One cell per
	// round, from the far end of the drag, so one bad cell does not take its neighbours with it.
	for (std::size_t i = preview.cells.size(); i-- > 0 && !restart;)
	{
		if (!accepted[i])
			continue;
		const Cell cell = preview.cells[i];
		const std::string joint = narrowJoint(cell, &preview.valid_cells, nullptr);
		if (!joint.empty())
		{
			candidates.erase(std::remove(candidates.begin(), candidates.end(), cell), candidates.end());
			late_refusals[i].valid = false;
			late_refusals[i].code = "narrow_joint";
			late_refusals[i].reason = joint;
			restart = true;
			break;
		}
		for (const BuildingRecord& other : buildings)
		{
			const BuildingDefinition* other_def = findDefinition(other.type);
			Cell partner;
			if (!other_def || !other_def->isDome() || !containsCell(other.access_cells, cell) ||
				!doorPartner(other.access_cells, cell, partner) || isPassageCell(partner) || containsCell(preview.valid_cells, partner))
				continue;
			candidates.erase(std::remove(candidates.begin(), candidates.end(), cell), candidates.end());
			late_refusals[i].valid = false;
			late_refusals[i].code = "half_door";
			late_refusals[i].reason = "a corridor must cover both cells of the door of " + describeBuilding(other.id) +
				" (" + cellText(partner) + " cannot be built)";
			restart = true;
			break;
		}
	}
	}
	// Blueprints are created in drag order (row by row from the start).
	std::vector<Cell> ordered;
	for (std::size_t i = 0; i < preview.cells.size(); ++i)
		if (accepted[i])
			ordered.push_back(preview.cells[i]);
	preview.valid_cells.swap(ordered);
	if (isBuildingFree())
		preview.cost = ResourceAmounts();   // dev tool (F1) or God Mode: the strip is free
	preview.affordable = inventory.has(preview.cost);
	const std::size_t skipped = preview.cells.size() - preview.valid_cells.size();
	if (preview.valid_cells.empty())
	{
		preview.code = preview.results.empty() ? "empty" : preview.results.front().code;
		preview.reason = "no valid corridor cell: " + (preview.results.empty() ? std::string("empty strip") : preview.results.front().reason);
		return preview;
	}
	if (!preview.affordable)
	{
		preview.code = "cannot_afford";
		preview.reason = std::to_string(preview.valid_cells.size()) + " corridor cells cost " + costText(preview.cost) +
			": not enough in the inventory";
		return preview;
	}
	preview.valid = true;
	preview.code = "ok";
	preview.reason = std::to_string(preview.valid_cells.size()) + " corridor cells, cost " + costText(preview.cost) +
		(skipped > 0 ? " (" + std::to_string(skipped) + " invalid cells skipped)" : std::string());
	return preview;
}

CommandResult ColonySimulation::placeBuilding(BuildingType type, Cell origin, int quarter_turns)
{
	CommandResult result;
	result.cell = origin;
	const PlacementResult placement = validateConstruction(type, origin, quarter_turns);
	if (!placement.valid)
	{
		result.code = placement.code;
		result.detail = "cannot build here: " + placement.reason;
		return result;
	}
	// Cost, occupancy and blueprint commit together (plan P07): validated just above.
	if (inventory.apply(placement.cost, ResourceAmounts()) != Inventory::Refusal::None)
	{
		result.code = "cannot_afford";
		result.detail = "cannot build here: not enough in the inventory";
		return result;
	}
	const BuildingId id = addBlueprint(type, placement, quarter_turns, origin);
	result.accepted = true;
	result.code = "ok";
	result.buildings.push_back(id);
	if (god_mode)
	{
		completeBuilding(*findBuildingMutable(id));   // God Mode: no construction time
		result.detail = "GOD: " + describeBuilding(id) + " built instantly";
		evaluateOutcome();
		return result;
	}
	result.detail = describeBuilding(id) + " placed (paid " + costText(placement.cost) + "): waiting for an Engineer";
	return result;
}

CommandResult ColonySimulation::placeCorridorStrip(Cell start, Cell cursor, bool along_x, int side)
{
	CommandResult result;
	result.cell = start;
	const CorridorStripPreview preview = previewCorridorStrip(start, cursor, along_x, side);
	if (!preview.valid)
	{
		result.code = preview.code;
		result.detail = "cannot build the corridor: " + preview.reason;
		return result;
	}
	// The whole strip is paid at once or rejected (plan P07 item 11).
	if (inventory.apply(preview.cost, ResourceAmounts()) != Inventory::Refusal::None)
	{
		result.code = "cannot_afford";
		result.detail = "cannot build the corridor: not enough in the inventory";
		return result;
	}
	for (std::size_t i = 0; i < preview.cells.size(); ++i)
		if (preview.results[i].valid)
			result.buildings.push_back(addBlueprint(BuildingType::Corridor, preview.results[i], 0, preview.cells[i]));
	result.accepted = true;
	result.code = "ok";
	if (god_mode)
	{
		for (BuildingId id : result.buildings)   // God Mode: the whole strip completes at once, in drag order
			if (BuildingRecord* building = findBuildingMutable(id))
				completeBuilding(*building);
		result.detail = "GOD: " + std::to_string(result.buildings.size()) + " corridor cells built instantly";
		return result;
	}
	result.detail = std::to_string(result.buildings.size()) + " corridor blueprints placed (paid " + costText(preview.cost) + ")";
	return result;
}

BuildingId ColonySimulation::addBlueprint(BuildingType type, const PlacementResult& placement, int quarter_turns, Cell origin)
{
	const BuildingDefinition* def = findDefinition(type);
	BuildingRecord building;
	building.id = next_building_id++;
	building.type = type;
	building.construction = ConstructionState::Blueprint;
	building.construction_progress = 0.0f;
	building.origin = origin;
	building.quarter_turns = footprint::normalizeQuarterTurns(quarter_turns);
	building.width = placement.width;
	building.height = placement.height;
	building.footprint_cells = placement.footprint_cells;
	building.access_cells = placement.access_cells;
	building.inside_cells = placement.inside_cells;
	building.crossings = placement.crossings;
	building.deposit_index = placement.deposit_index;
	building.slots.assign(def && def->has_operation ? static_cast<std::size_t>(def->operation_slots) : 0u, INVALID_COLONIST);
	building.builders.assign(def ? static_cast<std::size_t>(std::max(def->construction_slots, 0)) : 0u, INVALID_COLONIST);
	building.status = BuildingStatus::Idle;
	building.status_text = "blueprint: waiting for an Engineer";

	// Occupancy commits with the blueprint: domes and exterior buildings block their
	// footprint at once (a dome blueprint stays blocked until it completes, plan C5);
	// corridors and airlocks stay walkable and change nothing until they complete.
	if (!def || !def->hasWalkableFootprint())
		for (Cell cell : building.footprint_cells)
			grid.setBlocked(cell, true);
	buildings.push_back(building);
	++work_revision;
	return building.id;
}

void ColonySimulation::completeBuilding(BuildingRecord& building)
{
	const BuildingDefinition* def = findDefinition(building.type);
	building.construction = ConstructionState::Complete;
	if (def)
		building.construction_progress = def->construction_seconds;

	// Completion effects (C5): exterior buildings keep their footprint blocked; corridors
	// and airlocks turn their inside cells inside, and an airlock registers its crossings as
	// one open door. Each change bumps the grid revision, so routes replan.
	if (def && def->isDome())
	{
		// Walkable domes (team decision, P06): a completed dome is an inside room that
		// colonists may cross, entered and left only through its entrances (room
		// openings between each entrance candidate and its footprint neighbour). Walking
		// through it is hidden; the inside is still not simulated as space.
		for (Cell cell : building.footprint_cells)
		{
			grid.setBlocked(cell, false);
			grid.setZone(cell, Zone::Inside);
			grid.setRoom(cell, building.id);
		}
		for (Cell access : building.access_cells)
			for (Cell cell : building.footprint_cells)
				if (areNeighbours(cell, access))
					grid.addRoomOpening(access, cell);
	}
	else if (!def || !def->hasWalkableFootprint())
		for (Cell cell : building.footprint_cells)
			grid.setBlocked(cell, true);
	for (Cell cell : building.inside_cells)
		grid.setZone(cell, Zone::Inside);
	if (!building.crossings.empty() && !building.door_index)
		building.door_index = grid.addDoor(building.crossings, true);

	// The construction slots are no longer needed: their Engineers look for the next job.
	const std::string finished = "finished building " + describeBuilding(building.id);
	for (ColonistRecord& colonist : colonists)
		if (colonist.reservation.active() && colonist.reservation.construction && colonist.reservation.building == building.id)
			releaseReservation(colonist, finished);
	std::fill(building.builders.begin(), building.builders.end(), INVALID_COLONIST);
	building.status = BuildingStatus::Idle;
	building.status_text = "complete";
	++work_revision;
	plan_dirty = true;
	recomputeCapacity();
}

BuildingId ColonySimulation::addCompleteBuilding(BuildingType type, const PlacementResult& placement, int quarter_turns, Cell origin)
{
	// Initial buildings (scenario data): placed for free and completed at once.
	const BuildingId id = addBlueprint(type, placement, quarter_turns, origin);
	completeBuilding(*findBuildingMutable(id));
	return id;
}

void ColonySimulation::updateConstruction(BuildingRecord& building, float dt)
{
	// Progress accumulates only while the reserved Engineer is present (plan P07) and is kept
	// when it leaves; blueprints need no power or water (plan C7).
	const BuildingDefinition* def = findDefinition(building.type);
	if (!def)
		return;
	const int present = countPresentBuilders(building);
	building.construction_progress += dt * static_cast<float>(present);
	if (present > 0 && building.construction_progress + production_epsilon >= def->construction_seconds)
	{
		completeBuilding(building);
		return;
	}
	building.status = BuildingStatus::Idle;
	char progress[48];
	std::snprintf(progress, sizeof(progress), " (%.0f/%.0f s)", building.construction_progress, def->construction_seconds);
	std::string builder;
	for (ColonistId id : building.builders)
		if (const ColonistRecord* owner = findColonist(id))
			builder = owner->name;
	if (present > 0)
		building.status_text = "being built by " + builder + progress;
	else if (!builder.empty())
		building.status_text = "blueprint: " + builder + " is on the way" + progress;
	else if (constructionCells(building).empty())
		building.status_text = "blueprint: no free cell to build from" + std::string(progress);
	else
		building.status_text = "blueprint: waiting for an Engineer" + std::string(progress);
}

void ColonySimulation::recomputeCapacity()
{
	// 100 item units per completed Storage (F3); the temporary cargo capacity applies only
	// until the first one completes. A lower capacity never deletes items.
	int storage_capacity = 0;
	for (const BuildingRecord& building : buildings)
	{
		const BuildingDefinition* def = findDefinition(building.type);
		if (def && building.isComplete() && building.enabled)
			storage_capacity += def->storage_capacity;
	}
	uses_cargo_capacity = storage_capacity == 0;
	inventory.setCapacity(uses_cargo_capacity ? scenario.cargo_capacity : storage_capacity);
}

void ColonySimulation::updateProduction(BuildingRecord& building, float dt)
{
	const BuildingDefinition* def = findDefinition(building.type);
	if (!def)
		return;
	if (!building.isComplete())
		return; // P07: updateConstruction owns the blueprint status
	if (!building.enabled)
	{
		building.status = BuildingStatus::Disabled;
		building.status_text = "switched off";
		return;
	}
	const bool no_entrance = def->isDome() && usableAccessCells(building).empty();
	if (!def->recipe)
	{
		building.status = BuildingStatus::Idle;
		if (!building.powered)
			building.status = BuildingStatus::NoPower;
		else if (!building.water_supplied)
			building.status = BuildingStatus::NoWater;
		const std::string shortage = !building.powered ? "no power (" + powerShortage() + "; switch a consumer off or build a Solar Panel)"
			: !building.water_supplied ? "no water" : "";
		std::string text;
		if (def->storage_capacity > 0)
			text = "+" + std::to_string(def->storage_capacity) + " item capacity; food and water point" +
				(no_entrance ? "; no entrance yet (connect it to a corridor)" : "");
		else if (building.door_index)
		{
			// An unpowered door stays passable; power and base oxygen only gate the refill.
			text = grid.isDoorOpen(*building.door_index) ? "door open" : "door closed";
			if (doorRefillsSuits(building))
				text += "; refills suits";
			else if (!building.powered)
				text += "; no suit refill (no power)";
			else if (!utilities.oxygen_covered)
				text += "; no suit refill (no base oxygen)";
		}
		else if (def->placement == PlacementKind::Corridor)
			text = "corridor (inside)";
		else if (!shortage.empty())
			text = shortage;
		else if (building.type == BuildingType::LandingPad)
		{
			// P09: what the next call brings, or why it cannot be called.
			const std::string problem = rocketCallProblem(building);
			text = problem.empty() ? "rocket ready: the next call brings " + std::to_string(nextRocketBatch()) + " colonists (" +
				std::to_string(ark_passengers) + " aboard the Ark)" : problem;
		}
		else if (building.type == BuildingType::HavenBeacon)
			text = "guiding the Meridian: " + std::to_string(countLiving()) + "/" + std::to_string(scenario.victory_population) +
				" living colonists needed to land it";
		else if (def->power_output > 0.0f)
			text = "generating " + formatFlow(def->power_output) + " power";
		else if (def->water_output > 0.0f)
			text = "pumping " + formatFlow(def->water_output) + " water/s";
		else if (def->oxygen_capacity > 0)
			text = "air for " + std::to_string(def->oxygen_capacity) + " colonists (" + std::to_string(utilities.indoor_population) +
				" indoors, capacity " + std::to_string(utilities.oxygen_capacity) + ")";
		else
			text = "complete";
		if (no_entrance && def->storage_capacity == 0)
			text += "; no entrance (connect it to a corridor)";
		building.status_text = text;
		return;
	}

	// C7 atomic production: accumulate work time from PRESENT workers only; commit each
	// cycle's inputs and outputs together, or keep at most one ready cycle and stop.
	const RecipeDefinition& recipe = *def->recipe;
	const int present = countPresentWorkers(building);
	const int rate = recipe.per_present_worker ? present : (present > 0 ? 1 : 0);
	BuildingStatus blocked_status = BuildingStatus::Running;
	const std::string blocker = productionBlocker(building, &blocked_status);
	if (!blocker.empty())
	{
		building.production_progress = std::min(building.production_progress + dt * static_cast<float>(rate), recipe.seconds);
		building.status = blocked_status;
		building.status_text = explainBlocker(blocked_status, blocker);
		return;
	}
	if (rate == 0)
	{
		building.status = BuildingStatus::NoWorkers;
		building.status_text = no_entrance ? std::string("no entrance (connect it to a corridor)")
			: std::string("no ") + roleName(def->operation_role) + " present";
		return;
	}

	building.status = BuildingStatus::Running;
	building.status_text = "running";
	building.production_progress += dt * static_cast<float>(rate);
	while (building.production_progress + production_epsilon >= recipe.seconds)
	{
		BuildingStatus status = BuildingStatus::Running;
		const std::string refused = productionBlocker(building, &status);
		if (!refused.empty() || inventory.apply(recipe.inputs, recipe.outputs) != Inventory::Refusal::None)
		{
			building.production_progress = recipe.seconds; // one ready cycle, nothing deleted
			building.status = status;
			building.status_text = refused.empty() ? "blocked" : explainBlocker(status, refused);
			break;
		}
		building.production_progress = std::max(0.0f, building.production_progress - recipe.seconds);
		++building.cycles_completed;
		++work_revision; // inventory changed: other jobs may have become eligible
	}
}

// ---------------------------------------------------------------------------- arrivals and outcome (P09)

int ColonySimulation::nextRocketBatch() const
{
	return std::max(0, std::min(scenario.rocket_batch_size, ark_passengers));
}

bool ColonySimulation::hasCompleteBeacon() const
{
	for (const BuildingRecord& building : buildings)
		if (building.type == BuildingType::HavenBeacon && building.isComplete())
			return true;
	return false;
}

ObjectiveProgress ColonySimulation::objectiveProgress() const
{
	ObjectiveProgress progress;
	progress.living = countLiving();
	progress.population_needed = scenario.victory_population;
	progress.aurite = inventory.get(ResourceType::Aurite);
	if (const BuildingDefinition* def = findDefinition(BuildingType::HavenBeacon))
	{
		progress.aurite_needed = def->cost[ResourceType::Aurite];
		for (const BuildingRecord& building : buildings)
		{
			if (building.type != BuildingType::HavenBeacon)
				continue;
			progress.beacon_placed = true;
			progress.beacon_complete = progress.beacon_complete || building.isComplete();
			const float fraction = building.isComplete() ? 1.0f
				: def->construction_seconds > 0.0f ? std::clamp(building.construction_progress / def->construction_seconds, 0.0f, 1.0f) : 0.0f;
			progress.beacon_fraction = std::max(progress.beacon_fraction, fraction);
		}
	}
	return progress;
}

std::string ColonySimulation::rocketCallProblem(const BuildingRecord& pad) const
{
	// Plan P09 item 1: only a completed, powered Landing Pad can be called; the reason is
	// shown before the player tries (pad popup, L key).
	const std::string name = describeBuilding(pad.id);
	if (outcome != Outcome::Playing)
		return "the game is over";
	if (pad.type != BuildingType::LandingPad)
		return name + " is not a Landing Pad";
	if (!pad.isComplete())
		return name + " is still a blueprint";
	if (!pad.enabled)
		return name + " is switched off";
	if (!pad.powered)
		return "no power for " + name + " (" + powerShortage() + ")";
	if (ark_passengers <= 0)
		return "no passengers left aboard the Ark";
	bool has_door = false;
	for (const BuildingRecord& building : buildings)
		has_door = has_door || (building.isComplete() && building.door_index.has_value());
	if (!has_door)
		return "build an Exit Door first: the new colonists need a way into the base";
	return "";
}

std::vector<Cell> ColonySimulation::arrivalCells(const BuildingRecord& pad, int count) const
{
	// Plan P09 item 2. An arrival cell is outside the base (outside zone, no dome room),
	// walkable, not part of any building footprint or door, and no living colonist stands
	// there. Two breadth-first searches over the same steps colonists may take (canStep):
	// 1) every outside cell that can walk to the outer cell of a completed Exit Door;
	// 2) from the pad's access cells (in their order) outwards; the first free cells of 1)
	//    in that order are taken. Neighbour order +X, -X, +Z, -Z keeps it deterministic.
	std::vector<Cell> chosen;
	const int width = grid.getWidth();
	const int height = grid.getHeight();
	if (count <= 0 || width <= 0 || height <= 0)
		return chosen;
	auto index = [width](Cell cell) { return cell.z * width + cell.x; };
	auto outside = [this](Cell cell) {
		return grid.isWalkable(cell) && grid.getZone(cell) == Zone::Outside && grid.getRoom(cell) == 0;
	};
	const Cell steps[] = { Cell{ 1, 0 }, Cell{ -1, 0 }, Cell{ 0, 1 }, Cell{ 0, -1 } };
	auto flood = [&](std::vector<Cell> frontier, std::vector<std::uint8_t>& seen, std::vector<Cell>* order) {
		for (std::size_t head = 0; head < frontier.size(); ++head)
		{
			const Cell cell = frontier[head];
			if (order)
				order->push_back(cell);
			for (Cell step : steps)
			{
				const Cell next{ cell.x + step.x, cell.z + step.z };
				if (!grid.inBounds(next) || seen[static_cast<std::size_t>(index(next))] || !outside(next) || !grid.canStep(cell, next))
					continue;
				seen[static_cast<std::size_t>(index(next))] = 1;
				frontier.push_back(next);
			}
		}
	};

	std::vector<std::uint8_t> reaches_door(static_cast<std::size_t>(width * height), 0);
	std::vector<Cell> door_cells;
	for (const BuildingRecord& building : buildings)
		if (building.isComplete() && building.door_index)
			for (const DoorPortal& crossing : building.crossings)
				if (outside(crossing.outside) && !reaches_door[static_cast<std::size_t>(index(crossing.outside))])
				{
					reaches_door[static_cast<std::size_t>(index(crossing.outside))] = 1;
					door_cells.push_back(crossing.outside);
				}
	flood(door_cells, reaches_door, nullptr);

	std::vector<std::uint8_t> seen(static_cast<std::size_t>(width * height), 0);
	std::vector<Cell> sources;
	for (Cell cell : pad.access_cells)
		if (outside(cell) && !seen[static_cast<std::size_t>(index(cell))])
		{
			seen[static_cast<std::size_t>(index(cell))] = 1;
			sources.push_back(cell);
		}
	std::vector<Cell> order;
	flood(sources, seen, &order);

	for (Cell cell : order)
	{
		if (static_cast<int>(chosen.size()) >= count)
			break;
		if (!reaches_door[static_cast<std::size_t>(index(cell))] || buildingAt(cell) || isPassageCell(cell) || isDoorCell(cell) ||
			containsCell(chosen, cell))
			continue;
		bool taken = false;
		for (const ColonistRecord& colonist : colonists)
			taken = taken || (colonist.state != ColonistState::Dead && colonist.last_cell == cell);
		if (!taken)
			chosen.push_back(cell);
	}
	return chosen;
}

CommandResult ColonySimulation::callRocket(BuildingId pad_id)
{
	CommandResult result;
	auto finish = [&result](bool accepted, const std::string& code, const std::string& detail) {
		result.accepted = accepted;
		result.code = code;
		result.detail = detail;
		return result;
	};
	const BuildingRecord* pad = findBuilding(pad_id);
	if (!pad)
		return finish(false, "unknown_building", "unknown building " + std::to_string(pad_id));
	const std::string problem = rocketCallProblem(*pad);
	if (!problem.empty())
	{
		std::string code = "no_exit_door";
		if (pad->type != BuildingType::LandingPad)
			code = "not_landing_pad";
		else if (!pad->isComplete())
			code = "not_complete";
		else if (!pad->enabled)
			code = "switched_off";
		else if (!pad->powered)
			code = "no_power";
		else if (ark_passengers <= 0)
			code = "no_passengers";
		return finish(false, code, "Rocket not called: " + problem);
	}

	// Plan P09 items 2-4: choose every landing cell first, then commit the passenger
	// decrement and the whole batch together (nothing changes if there is no room).
	const int batch = nextRocketBatch();
	const std::vector<Cell> cells = arrivalCells(*pad, batch);
	if (static_cast<int>(cells.size()) < batch)
		return finish(false, "no_room", "Rocket not called: only " + std::to_string(cells.size()) + " free cells around " +
			describeBuilding(pad_id) + " lead to an Exit Door, " + std::to_string(batch) + " are needed");
	const ColonistRoleDefinition* role = definitions.colonists.findRole(scenario.arrival_default_job);
	const std::vector<std::string>& names = definitions.colonists.getNames();
	if (!role || names.size() < colonists.size() + static_cast<std::size_t>(batch))
		return finish(false, "no_role", "Rocket not called: no role or names left for the arrivals"); // initialize() prevents this

	ColonistId next_id = INVALID_COLONIST;
	for (const ColonistRecord& colonist : colonists)
		next_id = std::max(next_id, colonist.id);
	std::string arrived;
	for (Cell cell : cells)
	{
		ColonistRecord colonist;
		colonist.id = ++next_id;
		colonist.name = names[colonists.size()];   // the next names of the pool, in ID order
		colonist.job = scenario.arrival_default_job;
		colonist.needs = NeedValues();              // full needs (plan P09 item 4)
		colonist.move_speed = role->move_speed;
		colonist.last_cell = cell;
		colonist.work_cell = cell;
		colonist.position = grid.cellCenter(cell);
		colonist.previous_position = colonist.position;
		colonist.status = "arrived by rocket at " + describeBuilding(pad_id);
		colonists.push_back(colonist);
		result.colonists.push_back(colonist.id);
		arrived += (arrived.empty() ? "" : ", ") + colonist.name;
	}
	ark_passengers -= batch;
	result.cell = cells.front();
	plan_dirty = true;     // more workers: plan again at once
	++work_revision;
	evaluateOutcome();     // population-first victory may happen right now
	return finish(true, "ok", "Rocket landed at " + describeBuilding(pad_id) + ": " + std::to_string(batch) + " " +
		roleName(scenario.arrival_default_job) + (batch == 1 ? "" : "s") + " arrived (" + arrived + "); " +
		std::to_string(ark_passengers) + " passengers left aboard the Ark");
}

void ColonySimulation::evaluateOutcome()
{
	// Plan P09 items 6-8 (MVP-13/14). Both victory conditions are checked every time, so the
	// Beacon-first and population-first orders both win; the colonists are never consumed.
	if (outcome != Outcome::Playing)
		return;
	const int living = countLiving();
	if (living == 0)
	{
		outcome = Outcome::Defeat;
		outcome_detail = "everyone on the surface is dead; nobody is left to guide the Meridian down";
	}
	else if (hasCompleteBeacon() && living >= scenario.victory_population)
	{
		outcome = Outcome::Victory;
		outcome_detail = "the Haven Beacon guides the Meridian down to " + std::to_string(living) + " living colonists";
	}
	else
		return;
	outcome_time = simulation_time;
	for (ColonistRecord& colonist : colonists)
		colonist.previous_position = colonist.position;   // nothing moves any more: no interpolation
}

// ---------------------------------------------------------------------------- God Mode (presentation tool)

std::vector<Cell> ColonySimulation::godSpawnCells(int count) const
{
	// Free walkable cells outside the domes, nearest first by a breadth-first search over
	// the steps colonists may take, starting at the completed Landing Pads' access cells,
	// the outer cells of the Exit Doors and the cells of living colonists outside a dome.
	std::vector<Cell> chosen;
	const int width = grid.getWidth();
	const int height = grid.getHeight();
	if (count <= 0 || width <= 0 || height <= 0)
		return chosen;
	auto index = [width](Cell cell) { return static_cast<std::size_t>(cell.z * width + cell.x); };
	auto open = [this](Cell cell) { return grid.inBounds(cell) && grid.isWalkable(cell) && grid.getRoom(cell) == 0; };
	std::vector<std::uint8_t> seen(static_cast<std::size_t>(width * height), 0);
	std::vector<std::uint8_t> taken(static_cast<std::size_t>(width * height), 0);
	for (const ColonistRecord& colonist : colonists)
		if (colonist.state != ColonistState::Dead && grid.inBounds(colonist.last_cell))
			taken[index(colonist.last_cell)] = 1;

	std::vector<Cell> frontier;
	auto seed = [&](Cell cell) {
		if (open(cell) && !seen[index(cell)])
		{
			seen[index(cell)] = 1;
			frontier.push_back(cell);
		}
	};
	for (const BuildingRecord& building : buildings)
		if (building.isComplete() && building.type == BuildingType::LandingPad)
			for (Cell cell : building.access_cells)
				seed(cell);
	for (const BuildingRecord& building : buildings)
		if (building.isComplete() && building.door_index)
			for (const DoorPortal& crossing : building.crossings)
				seed(crossing.outside);
	for (const ColonistRecord& colonist : colonists)
		if (colonist.state != ColonistState::Dead)
			seed(colonist.last_cell);
	if (frontier.empty())
		seed(Cell{ width / 2, height / 2 });

	const Cell steps[] = { Cell{ 1, 0 }, Cell{ -1, 0 }, Cell{ 0, 1 }, Cell{ 0, -1 } };
	for (std::size_t head = 0; head < frontier.size() && static_cast<int>(chosen.size()) < count; ++head)
	{
		const Cell cell = frontier[head];
		const BuildingRecord* building = buildingAt(cell);
		const BuildingDefinition* def = building ? findDefinition(building->type) : nullptr;
		const bool free_ground = !building || (def && def->hasWalkableFootprint());
		if (free_ground && !taken[index(cell)] && !isDoorCell(cell))
			chosen.push_back(cell);
		for (Cell step : steps)
		{
			const Cell next{ cell.x + step.x, cell.z + step.z };
			if (!open(next) || seen[index(next)] || !grid.canStep(cell, next))
				continue;
			seen[index(next)] = 1;
			frontier.push_back(next);
		}
	}
	return chosen;
}

CommandResult ColonySimulation::godFillPopulation()
{
	CommandResult result;
	auto finish = [&result](bool accepted, const std::string& code, const std::string& detail) {
		result.accepted = accepted;
		result.code = code;
		result.detail = detail;
		return result;
	};
	if (!god_mode)
		return finish(false, "god_mode_off", "God Mode is off (press G)");
	const int living = countLiving();
	const int needed = scenario.victory_population - living;
	if (needed <= 0)
	{
		evaluateOutcome();
		return finish(true, "ok", "GOD: " + std::to_string(living) + " colonists already live" +
			(hasCompleteBeacon() ? std::string() : std::string("; complete a Haven Beacon to win (V does both)")));
	}
	const std::vector<Cell> cells = godSpawnCells(needed);
	if (cells.empty())
		return finish(false, "no_room", "GOD: no free cell to place colonists");

	Job job = scenario.arrival_default_job;
	const ColonistRoleDefinition* role = definitions.colonists.findRole(job);
	if (!role)
	{
		job = Job::Engineer;
		role = definitions.colonists.findRole(job);
	}
	const std::vector<std::string>& names = definitions.colonists.getNames();
	ColonistId next_id = INVALID_COLONIST;
	for (const ColonistRecord& colonist : colonists)
		next_id = std::max(next_id, colonist.id);
	for (Cell cell : cells)
	{
		ColonistRecord colonist;
		colonist.id = ++next_id;
		colonist.name = colonists.size() < names.size() ? names[colonists.size()] : "Colonist " + std::to_string(colonist.id);
		colonist.job = job;
		colonist.needs = NeedValues();
		colonist.move_speed = role ? role->move_speed : 1.5f;
		colonist.last_cell = cell;
		colonist.work_cell = cell;
		colonist.position = grid.cellCenter(cell);
		colonist.previous_position = colonist.position;
		colonist.status = "placed by God Mode";
		colonists.push_back(colonist);
		result.colonists.push_back(colonist.id);
	}
	const int spawned = static_cast<int>(cells.size());
	ark_passengers -= std::min(spawned, std::max(ark_passengers, 0));   // they came from the Ark
	result.cell = cells.front();
	plan_dirty = true;
	++work_revision;
	evaluateOutcome();
	std::string detail = "GOD: " + std::to_string(spawned) + " colonists placed (" + std::to_string(countLiving()) + "/" +
		std::to_string(scenario.victory_population) + " living)";
	if (outcome == Outcome::Playing && !hasCompleteBeacon())
		detail += "; complete a Haven Beacon to win";
	return finish(true, "ok", detail);
}

CommandResult ColonySimulation::godWin()
{
	CommandResult result;
	if (!god_mode)
	{
		result.code = "god_mode_off";
		result.detail = "God Mode is off (press G)";
		return result;
	}
	std::vector<BuildingId> beacons;
	if (!hasCompleteBeacon())
	{
		// A Haven Beacon blueprint placed before God Mode: finish it.
		for (BuildingRecord& building : buildings)
			if (building.type == BuildingType::HavenBeacon && !building.isComplete())
			{
				completeBuilding(building);
				beacons.push_back(building.id);
				break;
			}
	}
	if (!hasCompleteBeacon())
	{
		// Otherwise place one on the first valid origin nearest to the colony's buildings.
		const BuildingDefinition* def = findDefinition(BuildingType::HavenBeacon);
		const int width = grid.getWidth();
		const int height = grid.getHeight();
		float cx = width * 0.5f;
		float cz = height * 0.5f;
		int counted = 0;
		float sx = 0.0f, sz = 0.0f;
		for (const BuildingRecord& building : buildings)
			if (building.isComplete())
			{
				sx += static_cast<float>(building.origin.x);
				sz += static_cast<float>(building.origin.z);
				++counted;
			}
		if (counted > 0)
		{
			cx = sx / counted;
			cz = sz / counted;
		}
		const int half_w = def ? def->footprint_width / 2 : 5;
		const int half_h = def ? def->footprint_height / 2 : 5;
		std::vector<std::pair<float, Cell>> candidates;
		candidates.reserve(static_cast<std::size_t>(std::max(width * height, 0)));
		for (int z = 0; z < height; ++z)
			for (int x = 0; x < width; ++x)
			{
				const float dx = static_cast<float>(x + half_w) - cx;
				const float dz = static_cast<float>(z + half_h) - cz;
				candidates.push_back({ dx * dx + dz * dz, Cell{ x, z } });
			}
		std::stable_sort(candidates.begin(), candidates.end(),
			[](const std::pair<float, Cell>& a, const std::pair<float, Cell>& b) { return a.first < b.first; });
		bool placed = false;
		for (const auto& candidate : candidates)
		{
			if (!validateConstruction(BuildingType::HavenBeacon, candidate.second, 0).valid)
				continue;
			const CommandResult beacon = placeBuilding(BuildingType::HavenBeacon, candidate.second, 0);
			if (beacon.accepted)
			{
				beacons.insert(beacons.end(), beacon.buildings.begin(), beacon.buildings.end());
				placed = true;
				break;
			}
		}
		if (!placed)
		{
			result.code = "no_room";
			result.detail = "GOD: no free area for a Haven Beacon: place one yourself (it is free) and press V again";
			return result;
		}
	}
	result = godFillPopulation();
	result.buildings.insert(result.buildings.begin(), beacons.begin(), beacons.end());
	if (outcome == Outcome::Victory)
	{
		result.accepted = true;
		result.code = "ok";
		result.detail = "GOD: Haven Beacon complete and " + std::to_string(countLiving()) + " colonists alive: victory";
	}
	return result;
}
