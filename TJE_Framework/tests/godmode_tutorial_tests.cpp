// Extra features after P11 (headless): God Mode (free and instant building, colonists up to
// the victory population, instant victory) and the interactive tutorial (steps that move on
// as the player plays, and its panel and buttons in ColonyUI).

#include "test_harness.h"

#include "game/colony_simulation.h"
#include "game/colony_ui.h"
#include "game/tutorial.h"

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

	bool startShipped(ColonySimulation& simulation)
	{
		Json document;
		DataLoadError error;
		if (!json_data::loadJson("data/arkfall/scenario.json", document, error))
		{
			test::fail(__FILE__, __LINE__, error.describe());
			return false;
		}
		const ScenarioLoadResult loaded = ScenarioLoader().parse(document, "scenario.json");
		if (!loaded)
		{
			test::fail(__FILE__, __LINE__, loaded.error->describe());
			return false;
		}
		std::string message;
		const bool ok = simulation.initialize(loaded.scenario, shippedDefinitions(), message);
		if (!ok)
			test::fail(__FILE__, __LINE__, message);
		return ok;
	}

	UiPointerResult click(ColonyUI& ui, const UiRect& rect)
	{
		const float x = rect.x + rect.w * 0.5f, y = rect.y + rect.h * 0.5f;
		ui.handlePointer(PointerEvent{ PointerType::Down, PointerButton::Left, x, y });
		return ui.handlePointer(PointerEvent{ PointerType::Up, PointerButton::Left, x, y });
	}

	bool overlap(const UiRect& a, const UiRect& b)
	{
		return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
	}

	const BuildingRecord* lastBuilding(const ColonySimulation& simulation)
	{
		return simulation.getBuildings().empty() ? nullptr : &simulation.getBuildings().back();
	}
}

TEST_CASE("god mode: building is free and instant while on, normal again when off")
{
	ColonySimulation simulation;
	if (!startShipped(simulation))
		return;
	CHECK(!simulation.hasGodMode());
	const int steel = simulation.getInventory().get(ResourceType::Steel);

	CHECK(simulation.apply(GameCommand::setGodMode(true)).accepted);
	CHECK(simulation.hasGodMode());
	CHECK(simulation.isBuildingFree());
	const CommandResult free_panel = simulation.apply(GameCommand::placeBuilding(BuildingType::SolarPanel, Cell{ 52, 48 }, 0));
	CHECK(free_panel.accepted);
	const BuildingRecord* panel = lastBuilding(simulation);
	CHECK(panel && panel->type == BuildingType::SolarPanel && panel->isComplete());
	CHECK_EQ(simulation.getInventory().get(ResourceType::Steel), steel);

	// Something the colony could never afford at the start is free too.
	bool beacon = false;
	for (int z = 2; z < 50 && !beacon; z += 4)
		for (int x = 2; x < 50 && !beacon; x += 4)
			beacon = simulation.apply(GameCommand::placeBuilding(BuildingType::HavenBeacon, Cell{ x, z }, 0)).accepted;
	CHECK(beacon);
	CHECK(simulation.hasCompleteBeacon());
	CHECK(simulation.getOutcome() == Outcome::Playing);   // 12 colonists are not enough

	CHECK(simulation.apply(GameCommand::setGodMode(false)).accepted);
	CHECK(!simulation.isBuildingFree());
	const CommandResult paid = simulation.apply(GameCommand::placeBuilding(BuildingType::SolarPanel, Cell{ 52, 54 }, 0));
	CHECK(paid.accepted);
	const BuildingRecord* blueprint = lastBuilding(simulation);
	CHECK(blueprint && !blueprint->isComplete());
	CHECK(simulation.getInventory().get(ResourceType::Steel) < steel);
}

TEST_CASE("god mode: H and V are refused while it is off")
{
	ColonySimulation simulation;
	if (!startShipped(simulation))
		return;
	CHECK_EQ(simulation.apply(GameCommand::godFillPopulation()).code, std::string("god_mode_off"));
	CHECK_EQ(simulation.apply(GameCommand::godWin()).code, std::string("god_mode_off"));
	CHECK_EQ(simulation.countLiving(), 12);
}

TEST_CASE("god mode: colonists up to the victory population, then a free Beacon wins")
{
	ColonySimulation simulation;
	if (!startShipped(simulation))
		return;
	const int ark = simulation.getArkPassengers();
	CHECK(simulation.apply(GameCommand::setGodMode(true)).accepted);
	const CommandResult filled = simulation.apply(GameCommand::godFillPopulation());
	CHECK(filled.accepted);
	const int needed = simulation.getScenario().victory_population;
	CHECK_EQ(simulation.countLiving(), needed);
	CHECK_EQ(static_cast<int>(filled.colonists.size()), needed - 12);
	CHECK_EQ(simulation.getArkPassengers(), ark - (needed - 12));
	CHECK(simulation.getOutcome() == Outcome::Playing);   // no Beacon yet

	// Every new colonist stands on its own walkable cell outside the domes.
	for (ColonistId id : filled.colonists)
	{
		const ColonistRecord* colonist = simulation.findColonist(id);
		CHECK(colonist && simulation.getGrid().isWalkable(colonist->last_cell));
		CHECK(colonist && colonist->state != ColonistState::Dead);
	}
	// The simulation keeps running with them.
	for (int i = 0; i < 30; ++i)
		simulation.tick(dt);

	// Placing the (free, instant) Beacon wins at once.
	CHECK(simulation.apply(GameCommand::godWin()).accepted);
	CHECK(simulation.getOutcome() == Outcome::Victory);
	CHECK(simulation.hasCompleteBeacon());
}

TEST_CASE("god mode: V wins from the very first second, and a restart turns it off")
{
	ColonySimulation simulation;
	if (!startShipped(simulation))
		return;
	const ResourceAmounts before = simulation.getInventory().getAmounts();
	CHECK(simulation.apply(GameCommand::setGodMode(true)).accepted);
	const CommandResult win = simulation.apply(GameCommand::godWin());
	CHECK(win.accepted);
	CHECK(simulation.getOutcome() == Outcome::Victory);
	CHECK(simulation.hasCompleteBeacon());
	CHECK(simulation.countLiving() >= simulation.getScenario().victory_population);
	CHECK(!win.buildings.empty());
	for (std::size_t i = 0; i < resource_type_count; ++i)
		CHECK_EQ(simulation.getInventory().get(static_cast<ResourceType>(i)), before[static_cast<ResourceType>(i)]);
	// The game is over: every order is refused, God Mode included.
	CHECK_EQ(simulation.apply(GameCommand::setGodMode(false)).code, std::string("game_over"));

	if (!startShipped(simulation))
		return;
	CHECK(!simulation.hasGodMode());
	CHECK(simulation.getOutcome() == Outcome::Playing);
}

TEST_CASE("god mode: a corridor strip is built at once")
{
	ColonySimulation simulation;
	if (!startShipped(simulation))
		return;
	CHECK(simulation.apply(GameCommand::setGodMode(true)).accepted);
	// Exit Door somewhere open, then a strip dragged from its inner side: try a few places.
	bool built = false;
	for (int z = 20; z < 50 && !built; z += 3)
		for (int x = 20; x < 50 && !built; x += 3)
		{
			if (!simulation.apply(GameCommand::placeBuilding(BuildingType::ExitDoor, Cell{ x, z }, 0)).accepted)
				continue;
			const BuildingRecord door = simulation.getBuildings().back();
			CHECK(door.isComplete());
			for (int dz = -3; dz <= 5 && !built; ++dz)
				for (int dx = -3; dx <= 4 && !built; ++dx)
				{
					const Cell start{ x + dx, z + dz };
					for (bool along_x : { true, false })
					{
						const Cell end = along_x ? Cell{ start.x + 4, start.z } : Cell{ start.x, start.z + 4 };
						const CommandResult strip = simulation.apply(GameCommand::placeCorridorStrip(start, end, along_x, 1));
						if (!strip.accepted)
							continue;
						built = true;
						for (BuildingId id : strip.buildings)
						{
							const BuildingRecord* cell = simulation.findBuilding(id);
							CHECK(cell && cell->isComplete());
						}
						break;
					}
				}
		}
	CHECK(built);
}

TEST_CASE("tutorial: steps move on with the player's actions and the colony's buildings")
{
	ColonySimulation simulation;
	if (!startShipped(simulation))
		return;
	Tutorial tutorial;
	CHECK(!tutorial.isActive());
	tutorial.notify(TutorialEvent::CameraMoved);   // ignored while it does not run
	tutorial.start();
	CHECK(tutorial.isActive());
	CHECK_EQ(tutorial.getStepIndex(), 0);
	CHECK(tutorial.takeStepChanged());
	CHECK(!tutorial.takeStepChanged());

	CHECK_EQ(tutorial.update(simulation, dt), 0);
	tutorial.notify(TutorialEvent::CameraMoved);
	CHECK_EQ(tutorial.update(simulation, dt), 1);
	CHECK_EQ(tutorial.getStepIndex(), 1);
	CHECK_EQ(tutorial.getRecentlyCompleted(), std::string(Tutorial::getStepDefinition(0).title));
	// An action of an earlier step does not count for the next one.
	tutorial.notify(TutorialEvent::BuildMenuOpened);
	CHECK_EQ(tutorial.update(simulation, dt), 0);
	tutorial.notify(TutorialEvent::ColonistSelected);
	CHECK_EQ(tutorial.update(simulation, dt), 1);
	tutorial.notify(TutorialEvent::BuildMenuOpened);
	CHECK_EQ(tutorial.update(simulation, dt), 1);
	CHECK(tutorial.getStep().has_building);
	CHECK(tutorial.getStep().building == BuildingType::SolarPanel);

	// Buildings placed ahead are counted: the Solar Panel and the Water Extractor steps pass together.
	CHECK(simulation.apply(GameCommand::setInfiniteResources(true)).accepted);
	CHECK(simulation.apply(GameCommand::placeBuilding(BuildingType::SolarPanel, Cell{ 52, 48 }, 0)).accepted);
	bool water = false;
	for (int z = 40; z < 60 && !water; z += 5)
		for (int x = 30; x < 50 && !water; x += 5)
			water = simulation.apply(GameCommand::placeBuilding(BuildingType::WaterExtractor, Cell{ x, z }, 0)).accepted;
	CHECK(water);
	CHECK_EQ(tutorial.update(simulation, dt), 2);
	CHECK(tutorial.getStep().building == BuildingType::ExitDoor);

	// Next skips; it never goes past the final step, which never completes by itself.
	for (int i = 0; i < Tutorial::getStepCount() + 3; ++i)
		tutorial.skipStep();
	CHECK_EQ(tutorial.getStepIndex(), Tutorial::getStepCount() - 1);
	CHECK(tutorial.isFinalStep());
	CHECK_EQ(tutorial.update(simulation, dt), 0);
	CHECK(!tutorial.getProgress(simulation).empty());

	tutorial.stop();
	CHECK(!tutorial.isActive());
	tutorial.start();
	CHECK_EQ(tutorial.getStepIndex(), 0);
}

TEST_CASE("tutorial: the base-ready step counts the six life-support buildings")
{
	ColonySimulation simulation;
	if (!startShipped(simulation))
		return;
	int base_step = -1;
	for (int i = 0; i < Tutorial::getStepCount(); ++i)
		if (Tutorial::getStepDefinition(i).goal == TutorialStep::Goal::BaseReady)
			base_step = i;
	CHECK(base_step > 0);
	Tutorial tutorial;
	tutorial.start();
	for (int i = 0; i < base_step; ++i)
		tutorial.skipStep();
	CHECK_EQ(tutorial.getProgress(simulation), std::string("0/6 complete"));
	CHECK(simulation.apply(GameCommand::setGodMode(true)).accepted);
	CHECK(simulation.apply(GameCommand::placeBuilding(BuildingType::SolarPanel, Cell{ 52, 48 }, 0)).accepted);
	CHECK_EQ(tutorial.getProgress(simulation), std::string("1/6 complete"));
	CHECK_EQ(tutorial.update(simulation, dt), 0);
	// Every step's text fits the panel's purpose: a title and an explanation.
	for (int i = 0; i < Tutorial::getStepCount(); ++i)
	{
		CHECK(std::string(Tutorial::getStepDefinition(i).title).size() > 0);
		CHECK(std::string(Tutorial::getStepDefinition(i).text).size() > 20);
	}
}

TEST_CASE("tutorial UI: title button, panel buttons and layout")
{
	ColonyUI ui;
	ui.layout(1280.0f, 720.0f);
	ui.showTitle();
	CHECK(ui.isButtonVisible(UiButton::MenuTutorial));
	CHECK(!overlap(ui.getButtonRect(UiButton::MenuStart), ui.getButtonRect(UiButton::MenuTutorial)));
	CHECK(!overlap(ui.getButtonRect(UiButton::MenuTutorial), ui.getButtonRect(UiButton::MenuHelp)));
	const UiPointerResult start = click(ui, ui.getButtonRect(UiButton::MenuTutorial));
	CHECK(start.action == UiAction::StartTutorial);
	CHECK(ui.getScreen() == UiScreen::Playing);

	// The panel and its buttons exist only while Game says the tutorial runs.
	CHECK(!ui.isButtonVisible(UiButton::TutorialNext));
	CHECK(!ui.isButtonVisible(UiButton::TutorialEnd));
	ui.setTutorialVisible(true);
	CHECK(ui.isButtonVisible(UiButton::TutorialNext));
	CHECK(ui.isButtonVisible(UiButton::TutorialEnd));
	const UiRect& panel = ui.getTutorialRect();
	CHECK(ui.isPointerOverUi(panel.x + panel.w * 0.5f, panel.y + 20.0f));
	CHECK(!overlap(panel, ui.getObjectivesRect()));
	CHECK(!overlap(panel, ui.getPopupRect()));
	CHECK(click(ui, ui.getButtonRect(UiButton::TutorialNext)).action == UiAction::TutorialNext);
	CHECK(click(ui, ui.getButtonRect(UiButton::TutorialEnd)).action == UiAction::TutorialEnd);
	ui.setTutorialVisible(true, true);   // final step: no Next
	CHECK(!ui.isButtonVisible(UiButton::TutorialNext));
	CHECK(ui.isButtonVisible(UiButton::TutorialEnd));
	// Hidden behind the pause menu.
	ui.openPauseMenu();
	CHECK(!ui.isButtonVisible(UiButton::TutorialEnd));
}
