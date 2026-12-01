// P10 gameplay UI and restart (headless): the title, help and pause screens (modal, their
// buttons and the Escape chain), the outcome panel's Restart / Main menu buttons, the
// layout of the new panels, the UI reset on restart, the objectives progress and a
// simulation restart that gives exactly the same clean start as a fresh one.

#include "test_harness.h"

#include "game/colony_simulation.h"
#include "game/colony_ui.h"

#include <initializer_list>

namespace
{
	using json_data::Json;
	constexpr float dt = 1.0f / 30.0f;

	UiPointerResult click(ColonyUI& ui, const UiRect& rect)
	{
		const float x = rect.x + rect.w * 0.5f, y = rect.y + rect.h * 0.5f;
		ui.handlePointer(PointerEvent{ PointerType::Down, PointerButton::Left, x, y });
		return ui.handlePointer(PointerEvent{ PointerType::Up, PointerButton::Left, x, y });
	}

	bool inside(const UiRect& inner, const UiRect& outer)
	{
		return inner.x >= outer.x && inner.y >= outer.y && inner.x + inner.w <= outer.x + outer.w + 1e-3f &&
			inner.y + inner.h <= outer.y + outer.h + 1e-3f;
	}

	bool overlap(const UiRect& a, const UiRect& b)
	{
		return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
	}

	const UiButton hud_buttons[] = { UiButton::Pause, UiButton::SlowDown, UiButton::SpeedUp, UiButton::Build, UiButton::Overlay };
	const UiButton title_buttons[] = { UiButton::MenuStart, UiButton::MenuHelp, UiButton::MenuQuit };
	const UiButton pause_buttons[] = { UiButton::PauseResume, UiButton::PauseHelp, UiButton::PauseRestart,
		UiButton::PauseMainMenu, UiButton::PauseQuit };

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
			if (!loaded.colonists.load("data/arkfall/colonists.json"))
				test::fail(__FILE__, __LINE__, "colonists.json");
			if (!loaded.buildings.load("data/arkfall/buildings.json"))
				test::fail(__FILE__, __LINE__, "buildings.json");
			return loaded;
		}();
		return definitions;
	}

	ScenarioDefinition scenarioFrom(const Json& document)
	{
		const ScenarioLoadResult loaded = ScenarioLoader().parse(document, "scenario.json");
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

	void run(ColonySimulation& simulation, float seconds)
	{
		const int steps = static_cast<int>(seconds / dt + 0.5f);
		for (int i = 0; i < steps; ++i)
			simulation.tick(dt);
	}

	// Everything a fresh start defines, compared field by field.
	void expectSameState(const ColonySimulation& a, const ColonySimulation& b)
	{
		CHECK_NEAR(a.getSimulationTime(), b.getSimulationTime(), 1e-9);
		CHECK(a.getOutcome() == b.getOutcome());
		CHECK_EQ(a.getArkPassengers(), b.getArkPassengers());
		CHECK(a.getInventory().getAmounts() == b.getInventory().getAmounts());
		CHECK_EQ(a.getInventory().getCapacity(), b.getInventory().getCapacity());
		CHECK_EQ(a.getBuildings().size(), b.getBuildings().size());
		CHECK_EQ(a.getGrid().getRevision(), b.getGrid().getRevision());
		CHECK_EQ(a.getGrid().getDoorCount(), b.getGrid().getDoorCount());
		CHECK_EQ(a.getWorkRevision(), b.getWorkRevision());
		CHECK_EQ(a.hasInfiniteResources(), b.hasInfiniteResources());
		CHECK_EQ(a.hasInfiniteNeeds(), b.hasInfiniteNeeds());
		CHECK_EQ(a.getDebugObstacles().size(), b.getDebugObstacles().size());
		CHECK_EQ(a.getColonists().size(), b.getColonists().size());
		if (a.getColonists().size() != b.getColonists().size())
			return;
		for (std::size_t i = 0; i < a.getColonists().size(); ++i)
		{
			const ColonistRecord& x = a.getColonists()[i];
			const ColonistRecord& y = b.getColonists()[i];
			CHECK_EQ(x.id, y.id);
			CHECK_EQ(x.name, y.name);
			CHECK(x.job == y.job);
			CHECK(x.state == y.state);
			CHECK(x.last_cell == y.last_cell);
			CHECK_NEAR(x.position.x, y.position.x, 1e-6);
			CHECK_NEAR(x.position.z, y.position.z, 1e-6);
			CHECK_NEAR(x.needs.hunger, y.needs.hunger, 1e-6);
			CHECK_NEAR(x.needs.thirst, y.needs.thirst, 1e-6);
			CHECK_NEAR(x.needs.oxygen, y.needs.oxygen, 1e-6);
			CHECK_EQ(x.reservation.active(), y.reservation.active());
			CHECK_EQ(x.route.cells.size(), y.route.cells.size());
			CHECK_EQ(x.in_service, y.in_service);
			CHECK_EQ(x.current_dome, y.current_dome);
			CHECK_EQ(x.status, y.status);
		}
	}
}

TEST_CASE("menus: the title screen is modal and Start opens the game")
{
	ColonyUI ui;
	ui.layout(1280.0f, 720.0f);
	ui.select(3);
	ui.setBuildMode(true);
	ui.showTitle();
	CHECK(ui.getScreen() == UiScreen::Title);
	CHECK(ui.isModal());
	CHECK(!ui.isBuildMode());
	CHECK(!ui.isPopupVisible());
	for (UiButton button : title_buttons)
		CHECK(ui.isButtonVisible(button));
	for (UiButton button : hud_buttons)
		CHECK(!ui.isButtonVisible(button));
	CHECK(!ui.isButtonVisible(UiButton::PauseResume));
	// Every pointer event belongs to the screen: no click reaches the world.
	CHECK(ui.isPointerOverUi(640.0f, 600.0f));
	CHECK(ui.handlePointer(PointerEvent{ PointerType::Down, PointerButton::Left, 50.0f, 400.0f }).consumed);
	CHECK(ui.handlePointer(PointerEvent{ PointerType::Up, PointerButton::Left, 50.0f, 400.0f }).consumed);
	CHECK(ui.cancel() == ColonyUI::CancelResult::Nothing);   // Escape on the title does nothing
	CHECK(ui.getScreen() == UiScreen::Title);

	CHECK(click(ui, ui.getButtonRect(UiButton::MenuQuit)).action == UiAction::QuitGame);
	const UiPointerResult start = click(ui, ui.getButtonRect(UiButton::MenuStart));
	CHECK(start.action == UiAction::StartGame);
	CHECK(ui.getScreen() == UiScreen::Playing);
	CHECK(!ui.isModal());
	for (UiButton button : hud_buttons)
		CHECK(ui.isButtonVisible(button));
	for (UiButton button : title_buttons)
		CHECK(!ui.isButtonVisible(button));
	CHECK(!ui.handlePointer(PointerEvent{ PointerType::Down, PointerButton::Left, 640.0f, 400.0f }).consumed);
}

TEST_CASE("menus: Help goes back to the title or to the pause menu")
{
	ColonyUI ui;
	ui.layout(1280.0f, 720.0f);
	ui.showTitle();
	CHECK(click(ui, ui.getButtonRect(UiButton::MenuHelp)).action == UiAction::ShowHelp);
	CHECK(ui.getScreen() == UiScreen::Help);
	CHECK(ui.isButtonVisible(UiButton::HelpBack));
	CHECK(!ui.isButtonVisible(UiButton::MenuStart));
	CHECK(click(ui, ui.getButtonRect(UiButton::HelpBack)).action == UiAction::CloseHelp);
	CHECK(ui.getScreen() == UiScreen::Title);

	// From the pause menu, and back with Escape (cancel) this time.
	click(ui, ui.getButtonRect(UiButton::MenuStart));
	ui.openPauseMenu();
	CHECK(ui.isPauseMenuOpen());
	CHECK(click(ui, ui.getButtonRect(UiButton::PauseHelp)).action == UiAction::ShowHelp);
	CHECK(ui.getScreen() == UiScreen::Help);
	CHECK(!ui.isPauseMenuOpen());
	CHECK(ui.cancel() == ColonyUI::CancelResult::Help);
	CHECK(ui.getScreen() == UiScreen::Playing);
	CHECK(ui.isPauseMenuOpen());   // still paused underneath
}

TEST_CASE("menus: Escape closes the innermost thing, then opens the pause menu")
{
	ColonyUI ui;
	ui.layout(1280.0f, 720.0f);
	ui.selectBuilding(4);
	ui.setBuildMode(true);
	CHECK(ui.cancel() == ColonyUI::CancelResult::BuildMode);
	CHECK(ui.cancel() == ColonyUI::CancelResult::Selection);
	CHECK(ui.cancel() == ColonyUI::CancelResult::Nothing);   // Game opens the pause menu now
	ui.openPauseMenu();
	CHECK(ui.isPauseMenuOpen());
	CHECK(ui.isModal());
	for (UiButton button : pause_buttons)
		CHECK(ui.isButtonVisible(button));
	for (UiButton button : hud_buttons)
		CHECK(!ui.isButtonVisible(button));
	CHECK(ui.handlePointer(PointerEvent{ PointerType::Down, PointerButton::Left, 50.0f, 400.0f }).consumed);
	ui.handlePointer(PointerEvent{ PointerType::Up, PointerButton::Left, 50.0f, 400.0f });
	CHECK(ui.cancel() == ColonyUI::CancelResult::PauseMenu);   // Escape again resumes
	CHECK(!ui.isPauseMenuOpen());

	ui.openPauseMenu();
	CHECK(click(ui, ui.getButtonRect(UiButton::PauseRestart)).action == UiAction::RestartGame);
	CHECK(click(ui, ui.getButtonRect(UiButton::PauseMainMenu)).action == UiAction::OpenMainMenu);
	CHECK(click(ui, ui.getButtonRect(UiButton::PauseQuit)).action == UiAction::QuitGame);
	CHECK(click(ui, ui.getButtonRect(UiButton::PauseResume)).action == UiAction::ResumeGame);
	CHECK(!ui.isPauseMenuOpen());
	// Opening the pause menu closes build mode; it cannot open over the title.
	ui.setBuildMode(true);
	ui.openPauseMenu();
	CHECK(!ui.isBuildMode());
	ui.showTitle();
	ui.openPauseMenu();
	CHECK(!ui.isPauseMenuOpen());
}

TEST_CASE("menus: the outcome panel offers Restart and Main menu")
{
	ColonyUI ui;
	ui.layout(1280.0f, 720.0f);
	CHECK(!ui.isButtonVisible(UiButton::OutcomeRestart));
	ui.setOutcomeVisible(true);
	CHECK(ui.isOutcomeVisible());
	CHECK(!ui.isModal());   // the camera and the popups keep working after the game is over
	const UiRect& panel = ui.getOutcomePanelRect();
	for (UiButton button : { UiButton::OutcomeRestart, UiButton::OutcomeMenu })
	{
		CHECK(ui.isButtonVisible(button));
		CHECK(inside(ui.getButtonRect(button), panel));
	}
	CHECK(!overlap(ui.getButtonRect(UiButton::OutcomeRestart), ui.getButtonRect(UiButton::OutcomeMenu)));
	CHECK(ui.isPointerOverUi(panel.x + 5.0f, panel.y + 5.0f));
	CHECK(!ui.isPointerOverUi(100.0f, 600.0f));
	CHECK(click(ui, ui.getButtonRect(UiButton::OutcomeRestart)).action == UiAction::RestartGame);
	CHECK(click(ui, ui.getButtonRect(UiButton::OutcomeMenu)).action == UiAction::OpenMainMenu);
	// The pause menu hides the outcome buttons while it is open.
	ui.openPauseMenu();
	CHECK(!ui.isButtonVisible(UiButton::OutcomeRestart));
}

TEST_CASE("menus: restart clears the whole UI session")
{
	ColonyUI ui;
	ui.layout(1280.0f, 720.0f);
	ui.selectBuilding(9);
	ui.setRocketCallAvailable(true);
	ui.setBuildingToggleAvailable(true);
	ui.setBuildMode(true);
	ui.rotateGhost();
	ui.flipCorridorSide();
	ui.setOutcomeVisible(true);
	ui.showMessage("old session");
	ui.handlePointer(PointerEvent{ PointerType::Down, PointerButton::Left, 640.0f, 400.0f });   // a press in progress
	ui.resetForRestart();
	CHECK(ui.getScreen() == UiScreen::Playing);
	CHECK(!ui.isPopupVisible());
	CHECK_EQ(ui.getSelectedBuilding(), INVALID_BUILDING);
	CHECK(!ui.isButtonVisible(UiButton::CallRocket));
	CHECK(!ui.isButtonVisible(UiButton::ToggleBuilding));
	CHECK(!ui.isBuildMode());
	CHECK_EQ(ui.getGhostQuarterTurns(), 0);
	CHECK_EQ(ui.getCorridorSide(), 1);
	CHECK(!ui.isOutcomeVisible());
	CHECK(!ui.hasMessage());
	CHECK(ui.getPressedButton() == UiButton::None);
	// The old press does not finish as a click in the new session.
	CHECK(ui.handlePointer(PointerEvent{ PointerType::Up, PointerButton::Left, 640.0f, 400.0f }).action == UiAction::None);
}

TEST_CASE("menus: the new panels fit the window and their buttons never overlap")
{
	for (const auto& size : { std::pair<float, float>(1280.0f, 720.0f), std::pair<float, float>(800.0f, 600.0f),
			std::pair<float, float>(640.0f, 480.0f) })
	{
		ColonyUI ui;
		ui.layout(size.first, size.second);
		const UiRect window{ 0.0f, 0.0f, size.first, size.second };
		for (const UiRect* panel : { &ui.getMenuPanelRect(), &ui.getHelpPanelRect(), &ui.getOutcomePanelRect(), &ui.getObjectivesRect() })
			CHECK(inside(*panel, window));
		// The objectives box sits under the resource bar, left of the popup.
		CHECK(ui.getObjectivesRect().y >= ColonyUI::top_bar_height + ColonyUI::resource_bar_height);
		CHECK(!overlap(ui.getObjectivesRect(), ui.getPopupRect()));
		for (const auto& group : { std::initializer_list<UiButton>{ UiButton::MenuStart, UiButton::MenuHelp, UiButton::MenuQuit },
				std::initializer_list<UiButton>{ UiButton::PauseResume, UiButton::PauseHelp, UiButton::PauseRestart,
					UiButton::PauseMainMenu, UiButton::PauseQuit } })
		{
			const UiButton* previous = nullptr;
			for (const UiButton& button : group)
			{
				CHECK(inside(ui.getButtonRect(button), ui.getMenuPanelRect()));
				if (previous)
					CHECK(!overlap(ui.getButtonRect(*previous), ui.getButtonRect(button)));
				previous = &button;
			}
		}
		CHECK(inside(ui.getButtonRect(UiButton::HelpBack), ui.getHelpPanelRect()));
	}
}

TEST_CASE("objectives: progress towards the Beacon, its Aurite and the population")
{
	ColonySimulation shipped;
	if (!start(shipped, scenarioFrom(loadDoc("data/arkfall/scenario.json"))))
		return;
	ObjectiveProgress goal = shipped.objectiveProgress();
	CHECK(!goal.beacon_placed && !goal.beacon_complete);
	CHECK_NEAR(goal.beacon_fraction, 0.0, 1e-6);
	CHECK_EQ(goal.aurite, 0);
	CHECK_EQ(goal.aurite_needed, shippedDefinitions().buildings.find(BuildingType::HavenBeacon)->cost[ResourceType::Aurite]);
	CHECK_EQ(goal.aurite_needed, 300);
	CHECK_EQ(goal.living, 12);
	CHECK_EQ(goal.population_needed, 100);

	// A Beacon blueprint, part built, then complete.
	ColonySimulation simulation;
	if (!start(simulation, scenarioFrom(loadDoc("data/arkfall/dev/arrivals.json"))))
		return;
	CHECK(simulation.apply(GameCommand::setInfiniteResources(true)).accepted);
	CHECK(simulation.apply(GameCommand::setInfiniteNeeds(true)).accepted);
	bool placed = false;
	for (int z = 0; z < simulation.getGrid().getHeight() && !placed; ++z)
		for (int x = 0; x < simulation.getGrid().getWidth() && !placed; ++x)
			if (simulation.validateConstruction(BuildingType::HavenBeacon, Cell{ x, z }, 0).valid)
				placed = simulation.apply(GameCommand::placeBuilding(BuildingType::HavenBeacon, Cell{ x, z }, 0)).accepted;
	CHECK(placed);
	goal = simulation.objectiveProgress();
	CHECK(goal.beacon_placed && !goal.beacon_complete);
	CHECK_EQ(goal.living, 16);
	float last = goal.beacon_fraction;
	bool grew = false;
	for (int step = 0; step < 30 * 300 && !simulation.objectiveProgress().beacon_complete; ++step)
	{
		simulation.tick(dt);
		const float now = simulation.objectiveProgress().beacon_fraction;
		CHECK(now + 1e-6f >= last);   // never goes back
		grew = grew || now > last;
		last = now;
	}
	goal = simulation.objectiveProgress();
	CHECK(grew);
	CHECK(goal.beacon_complete);
	CHECK_NEAR(goal.beacon_fraction, 1.0, 1e-6);
	CHECK(!simulation.isGameOver());   // 16 colonists: the population half is still missing
}

TEST_CASE("restart: a restarted simulation is exactly a fresh start")
{
	const ScenarioDefinition scenario = scenarioFrom(loadDoc("data/arkfall/dev/arrivals.json"));
	ColonySimulation played;
	if (!start(played, scenario))
		return;
	// A session with every kind of change: orders, dev tools, a rocket, a new building,
	// production and walking colonists (reservations and routes in progress).
	played.apply(GameCommand::setInfiniteResources(true));
	played.apply(GameCommand::setInfiniteNeeds(true));
	run(played, 1.0f);
	BuildingId pad = INVALID_BUILDING;
	for (const BuildingRecord& building : played.getBuildings())
		if (building.type == BuildingType::LandingPad)
			pad = building.id;
	CHECK(played.apply(GameCommand::callRocket(pad)).accepted);
	CHECK(played.apply(GameCommand::assignJob(1, Job::Farmer)).accepted);
	CHECK(played.apply(GameCommand::placeBuilding(BuildingType::SolarPanel, Cell{ 52, 48 }, 0)).accepted);
	run(played, 90.0f);
	CHECK(played.getColonists().size() == 26u);

	// Restart = initialize again from the same scenario (Game::restartGame).
	if (!start(played, scenario))
		return;
	ColonySimulation fresh;
	if (!start(fresh, scenario))
		return;
	expectSameState(played, fresh);
	CHECK_EQ(played.getColonists().size(), 16u);
	CHECK_EQ(played.getArkPassengers(), 84);
	// And it keeps behaving the same: two minutes later both runs still agree.
	run(played, 120.0f);
	run(fresh, 120.0f);
	expectSameState(played, fresh);
}

TEST_CASE("restart: after a defeat the colony starts again")
{
	Json doc = loadDoc("data/arkfall/scenario.json");
	const ScenarioDefinition clean = scenarioFrom(doc);
	for (Json& colonist : doc["initialColonists"])
		colonist["needs"]["oxygen"] = 0.5;
	ColonySimulation simulation;
	if (!start(simulation, scenarioFrom(doc)))
		return;
	run(simulation, 10.0f);
	CHECK(simulation.getOutcome() == Outcome::Defeat);
	CHECK_EQ(simulation.apply(GameCommand::setInfiniteNeeds(true)).code, std::string("game_over"));
	if (!start(simulation, clean))
		return;
	CHECK(simulation.getOutcome() == Outcome::Playing);
	CHECK_EQ(simulation.countLiving(), 12);
	CHECK_NEAR(simulation.getSimulationTime(), 0.0, 1e-9);
	CHECK(simulation.apply(GameCommand::setInfiniteNeeds(true)).accepted);   // orders work again
	run(simulation, 5.0f);
	CHECK(simulation.getSimulationTime() > 4.9);
}
