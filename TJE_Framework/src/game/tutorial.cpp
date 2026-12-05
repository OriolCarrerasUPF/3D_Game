#include "tutorial.h"

#include "colony_simulation.h"

#include <algorithm>
#include <iterator>

namespace
{
	using Goal = TutorialStep::Goal;

	TutorialStep eventStep(const char* title, const char* text, TutorialEvent event, bool highlight_build = false)
	{
		TutorialStep step;
		step.title = title;
		step.text = text;
		step.goal = Goal::Event;
		step.event = event;
		step.highlight_build_button = highlight_build;
		return step;
	}

	TutorialStep buildStep(const char* title, const char* text, BuildingType type, int count = 1, Goal goal = Goal::Placed)
	{
		TutorialStep step;
		step.title = title;
		step.text = text;
		step.goal = goal;
		step.has_building = true;
		step.building = type;
		step.count = count;
		return step;
	}

	// The life-support buildings the "Let the Engineers work" step waits for.
	const BuildingType base_buildings[] = { BuildingType::SolarPanel, BuildingType::WaterExtractor, BuildingType::ExitDoor,
		BuildingType::Oxygenator, BuildingType::Storage, BuildingType::Greenhouse };

	constexpr int step_count = 19;

	const TutorialStep* steps()
	{
		static const TutorialStep list[] = {
			eventStep("Look around",
				"Pan with WASD or the arrow keys, rotate with Q/E (or drag with the middle mouse button) and zoom with the "
				"mouse wheel. Move the camera to continue.",
				TutorialEvent::CameraMoved),
			eventStep("Meet your colonists",
				"Twelve colonists have just landed, breathing from their suits. Click one to see its Hunger, Thirst and "
				"Oxygen and its role: Engineers build, Miners mine, Farmers grow food.",
				TutorialEvent::ColonistSelected),
			eventStep("Open the build menu",
				"Press B or click Build (top right). Buildings are placed from this panel: a blueprint is paid when you "
				"place it and an Engineer walks there to build it.",
				TutorialEvent::BuildMenuOpened, true),
			buildStep("Power: Solar Panel",
				"Everything runs on power. In the Exterior tab pick the Solar Panel and click on open ground (R rotates). "
				"One panel gives 20 power.",
				BuildingType::SolarPanel),
			buildStep("Water: Water Extractor",
				"Colonists drink at the Storage and the water comes from a Water Extractor. Place one outside, near where "
				"your base will be.",
				BuildingType::WaterExtractor),
			buildStep("The way in: Exit Door",
				"The base starts at an Exit Door (Base tab): the airlock between outside and inside, where suits are "
				"refilled while it has power. Place it on open ground.",
				BuildingType::ExitDoor),
			buildStep("Corridors",
				"Pick Corridor, then press and drag from the inner side of the Exit Door. Corridors are 2 cells wide and "
				"join every dome of the base (R: direction, Shift+R: side).",
				BuildingType::Corridor, 2),
			buildStep("Air: Oxygenator",
				"Inside the base colonists breathe from the Oxygenator. Place the dome with its entrance on the corridor: "
				"the ghost is green where it fits.",
				BuildingType::Oxygenator),
			buildStep("Food and water: Storage",
				"Storage holds the colony's items and is where colonists eat and drink. Attach it to the corridor too "
				"(drag the corridor longer if you need room).",
				BuildingType::Storage),
			buildStep("Food: Greenhouse",
				"You only brought 20 vegetables. Farmers grow more in the Greenhouse, so attach one to the base early.",
				BuildingType::Greenhouse),
			[] {
				TutorialStep step;
				step.title = "Let the Engineers work";
				step.text = "Engineers build one blueprint at a time. Wait until the six buildings are complete (+ speeds the "
					"game up). More Engineers build faster: rockets bring new ones.";
				step.goal = Goal::BaseReady;
				return step;
			}(),
			buildStep("Steel: Iron Mine",
				"Most buildings cost Steel. Build an Iron Mine on the iron deposit (click the deposit to see its area).",
				BuildingType::IronMine),
			buildStep("Steel: Iron Processor",
				"Miners carry the ore into the base, where the Iron Processor turns Iron Ore into Steel. Attach it to the "
				"corridor.",
				BuildingType::IronProcessor),
			buildStep("More power",
				"Every building uses power: the resource bar shows Power used/generated. Place a second Solar Panel before "
				"the colony runs short.",
				BuildingType::SolarPanel, 2),
			buildStep("Components: Copper Mine",
				"Components come from copper. Build a Copper Mine on the copper deposit.",
				BuildingType::CopperMine),
			buildStep("Components: Copper Processor",
				"The Copper Processor dome turns Copper Ore into Components. Attach it to the base.",
				BuildingType::CopperProcessor),
			buildStep("Aurite: Aurite Processor",
				"Engineers make Aurite from Steel and Components in the Aurite Processor. The Haven Beacon needs 300 Aurite.",
				BuildingType::AuriteProcessor),
			[] {
				TutorialStep step = buildStep("More colonists: Landing Pad",
					"You need 100 living colonists. Build a Landing Pad outside; once it is complete and powered, select it "
					"and press L (or Call rocket), choose the roles of the 10 passengers of the Ark and press Launch.",
					BuildingType::LandingPad);
				step.goal = Goal::Event;
				step.event = TutorialEvent::RocketCalled;
				return step;
			}(),
			[] {
				TutorialStep step = buildStep("Final goal",
					"Collect 300 Aurite and build the Haven Beacon (Exterior tab). Keep calling rockets and keep everyone fed, "
					"watered and breathing. You win when the Beacon is complete and 100 colonists are alive. Good luck!",
					BuildingType::HavenBeacon);
				step.goal = Goal::Final;
				return step;
			}(),
		};
		static_assert(sizeof(list) / sizeof(list[0]) == step_count, "update step_count with the step list");
		return list;
	}

}

int Tutorial::getStepCount()
{
	return step_count;
}

const TutorialStep& Tutorial::getStepDefinition(int index)
{
	return steps()[std::clamp(index, 0, step_count - 1)];
}

void Tutorial::start()
{
	active = true;
	recent_title.clear();
	recent_seconds = 0.0f;
	enterStep(0);
}

void Tutorial::stop()
{
	active = false;
	step = 0;
	step_changed = false;
	recent_title.clear();
	recent_seconds = 0.0f;
	std::fill(std::begin(events), std::end(events), false);
}

void Tutorial::enterStep(int index)
{
	step = std::clamp(index, 0, step_count - 1);
	std::fill(std::begin(events), std::end(events), false);
	step_changed = true;
}

void Tutorial::notify(TutorialEvent event)
{
	if (active && event != TutorialEvent::Count)
		events[static_cast<int>(event)] = true;
}

int Tutorial::countBuildings(const ColonySimulation& simulation, BuildingType type, bool complete_only)
{
	int count = 0;
	for (const BuildingRecord& building : simulation.getBuildings())
		if (building.type == type && (!complete_only || building.isComplete()))
			++count;
	return count;
}

bool Tutorial::isStepComplete(const TutorialStep& definition, const ColonySimulation& simulation, const bool* step_events)
{
	switch (definition.goal)
	{
	case Goal::Event:
		return step_events && step_events[static_cast<int>(definition.event)];
	case Goal::Placed:
		return countBuildings(simulation, definition.building, false) >= definition.count;
	case Goal::Complete:
		return countBuildings(simulation, definition.building, true) >= definition.count;
	case Goal::BaseReady:
		for (BuildingType type : base_buildings)
			if (countBuildings(simulation, type, true) < 1)
				return false;
		return true;
	case Goal::Final:
		return false;
	}
	return false;
}

int Tutorial::update(const ColonySimulation& simulation, float real_dt)
{
	if (recent_seconds > 0.0f)
		recent_seconds = std::max(0.0f, recent_seconds - std::max(real_dt, 0.0f));
	if (!active)
		return 0;
	int completed = 0;
	// Several steps may already be done (the player built ahead): skip them all at once.
	while (step < step_count - 1 && isStepComplete(getStep(), simulation, events))
	{
		recent_title = getStep().title;
		recent_seconds = 4.0f;
		enterStep(step + 1);
		++completed;
	}
	return completed;
}

void Tutorial::skipStep()
{
	if (active && step < step_count - 1)
		enterStep(step + 1);
}

std::string Tutorial::getProgress(const ColonySimulation& simulation) const
{
	const TutorialStep& definition = getStep();
	switch (definition.goal)
	{
	case Goal::Placed:
	case Goal::Complete:
		if (definition.count > 1)
			return std::to_string(std::min(countBuildings(simulation, definition.building, definition.goal == Goal::Complete),
				definition.count)) + "/" + std::to_string(definition.count) + (definition.goal == Goal::Complete ? " complete" : " placed");
		return "";
	case Goal::BaseReady:
	{
		int done = 0;
		for (BuildingType type : base_buildings)
			done += countBuildings(simulation, type, true) > 0 ? 1 : 0;
		return std::to_string(done) + "/" + std::to_string(static_cast<int>(std::size(base_buildings))) + " complete";
	}
	case Goal::Final:
	{
		const ObjectiveProgress goal = simulation.objectiveProgress();
		return "Aurite " + std::to_string(goal.aurite) + "/" + std::to_string(goal.aurite_needed) + "  |  Colonists " +
			std::to_string(goal.living) + "/" + std::to_string(goal.population_needed);
	}
	case Goal::Event:
		break;
	}
	return "";
}

bool Tutorial::takeStepChanged()
{
	const bool changed = step_changed;
	step_changed = false;
	return changed;
}
