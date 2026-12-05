#pragma once

// HUD state, layout and pointer hit testing (plan P04, T16), headless.
//
// ColonyUI owns what the player is doing with the interface: the selected colonist or
// building (P05), build mode and its ghost rotation, the pressed button and the toast
// message. It
// P07: the build panel has two tabs (Base: Exit Door, Corridor and the domes; Exterior)
// whose items Game fills from buildings.json; the selected item is what build mode places.
// receives pointer events BEFORE the world (UI first), says whether it consumed them
// and returns a UiAction for Game to execute. It never touches the simulation:
// gameplay changes go through GameCommand. Drawing lives in ColonyUIRenderer
// (colony_ui_render.cpp) so this class is testable without OpenGL.
//
// P10: screens and menus. The game opens on the Title screen (Start, Help, Quit); Help is
// a full panel reached from the title or the pause menu; Escape with nothing to cancel
// opens the in-game pause menu (Resume, Help, Restart, Main menu, Quit); the P09 outcome
// panel gets Restart and Main menu buttons. The title, help and pause screens are modal:
// they take every pointer event and hide the HUD buttons. ColonyUI only changes its own
// screen state; Game restarts the simulation and quits.
//
// Coordinates are logical window pixels (SDL window size, origin top-left), the same
// space as SDL mouse events. The renderer maps them to the drawable size.

#include "arkfall_types.h"

#include <cstdint>
#include <string>
#include <vector>

struct UiRect
{
	float x = 0.0f;
	float y = 0.0f;
	float w = 0.0f;
	float h = 0.0f;

	bool contains(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

enum class UiAction : std::uint8_t
{
	None,
	TogglePause,
	SlowDown,
	SpeedUp,
	ToggleBuildMode,
	ToggleOverlay,
	CloseSelection,
	SelectOccupant,   // P05B dome popup: a row of the occupant list (getClickedOccupant)
	SelectBuildTab,   // P07 build panel: ColonyUI already switched the tab
	SelectBuildItem,  // P07 build panel: ColonyUI already selected the item
	ToggleBuilding,   // P08 building popup: switch the selected building on/off (Game queues SetBuildingEnabled)
	CallRocket,       // P09 Landing Pad popup: Game opens the crew panel (openCrewPanel)
	AdjustCrew,       // crew panel -/+: ColonyUI already changed getRocketCrew()
	LaunchRocket,     // crew panel Launch: Game sends the shuttle with getRocketCrew()
	CancelCrew,       // crew panel Cancel: ColonyUI already closed the panel
	// P10 screens and menus. ColonyUI already switched its screen for StartGame, ShowHelp,
	// CloseHelp and ResumeGame; Game restarts the simulation for RestartGame / OpenMainMenu
	// and quits for QuitGame.
	StartGame,
	ShowHelp,
	CloseHelp,
	ResumeGame,
	RestartGame,
	OpenMainMenu,
	QuitGame,
	// Tutorial (extra): the title's Tutorial button starts a game with the tutorial panel
	// (ColonyUI already switched to Playing); Next skips the current step; End hides it.
	StartTutorial,
	TutorialNext,
	TutorialEnd
};

// P10: which full screen is shown. Playing is the game with its HUD (the pause menu and
// the outcome panel are drawn over it).
enum class UiScreen : std::uint8_t { Title, Help, Playing };

// One entry of the P07 build panel (Game fills them from buildings.json).
struct BuildMenuItem
{
	BuildingType type = BuildingType::Storage;
	std::string label;     // "Iron Mine"
	std::string cost;      // "5 Steel, 2 Components"
	int tab = 0;           // ColonyUI::base_tab or ColonyUI::exterior_tab
};

enum class PointerType : std::uint8_t { Move, Down, Up };
enum class PointerButton : std::uint8_t { None, Left, Middle, Right };

struct PointerEvent
{
	PointerType type = PointerType::Move;
	PointerButton button = PointerButton::None;
	float x = 0.0f;
	float y = 0.0f;
};

struct UiPointerResult
{
	bool consumed = false;   // true: the world must ignore this event
	UiAction action = UiAction::None;
};

enum class UiButton : std::uint8_t
{
	Pause, SlowDown, SpeedUp, Build, Overlay, ClosePopup,
	ToggleBuilding,                     // P08 building popup, only for buildings with an operating cost
	CallRocket,                         // P09 building popup, only for a completed Landing Pad
	MenuStart, MenuTutorial, MenuHelp, MenuQuit,   // P10 title screen (+ Tutorial)
	PauseResume, PauseHelp, PauseRestart, PauseMainMenu, PauseQuit,   // P10 pause menu
	HelpBack,                           // P10 help screen
	OutcomeRestart, OutcomeMenu,        // P10 outcome panel (victory / defeat)
	TutorialNext, TutorialEnd,          // tutorial panel (left, under the objectives)
	CrewEngineerLess, CrewEngineerMore, CrewMinerLess, CrewMinerMore, CrewFarmerLess, CrewFarmerMore,   // crew panel rows
	CrewLaunch, CrewCancel,             // crew panel bottom
	Count, None
};

class ColonyUI
{
public:
	static constexpr float top_bar_height = 34.0f;
	static constexpr float resource_bar_height = 22.0f;   // P05 inventory line under the top bar
	static constexpr float help_bar_height = 24.0f;

	ColonyUI();

	// Recomputes every rectangle for the logical window size (call on resize).
	void layout(float width, float height);
	float getWidth() const { return width; }
	float getHeight() const { return height; }

	// UI-first input. Left button: a press on a button captures it and the action fires
	// only if the release happens on the same button; presses on panels are consumed;
	// a world press released over the UI is swallowed. Right/middle presses over the UI
	// are consumed so they never reach the camera or the world.
	UiPointerResult handlePointer(const PointerEvent& event);
	bool isPointerOverUi(float x, float y) const;

	// Selection (IDs only; the popup reads the record from the simulation). A colonist and
	// a building are never selected at the same time.
	void select(ColonistId id) { selected_colonist = id; selected_building = INVALID_BUILDING; selected_deposit = no_deposit; occupants.clear(); }
	void selectBuilding(BuildingId id) { selected_building = id; selected_colonist = INVALID_COLONIST; selected_deposit = no_deposit; building_toggle = false; rocket_call = false; }
	// A resource deposit (index into the scenario deposits) opens its information popup.
	static constexpr int no_deposit = -1;
	void selectDeposit(int index) { selected_deposit = index; selected_colonist = INVALID_COLONIST; selected_building = INVALID_BUILDING; occupants.clear(); }
	int getSelectedDeposit() const { return selected_deposit; }
	void clearSelection() { selected_colonist = INVALID_COLONIST; selected_building = INVALID_BUILDING; selected_deposit = no_deposit; occupants.clear(); }

	// P05B: colonists inside the selected dome (Game refreshes this every frame). The
	// first max_occupant_rows are clickable rows at the bottom of the building popup; a
	// click returns UiAction::SelectOccupant and getClickedOccupant() names the colonist.
	static constexpr int max_occupant_rows = 4;
	static constexpr float occupant_row_height = 16.0f;
	void setOccupants(const std::vector<ColonistId>& ids);
	const std::vector<ColonistId>& getOccupants() const { return occupants; }
	int getVisibleOccupantRows() const;
	UiRect getOccupantRowRect(int row) const;
	int getHoveredOccupantRow() const { return hovered_row; }
	ColonistId getClickedOccupant() const { return clicked_occupant; }
	// P08: Game says every frame whether the selected building can be switched on/off; the
	// On/Off button in the popup's title row is shown only then.
	void setBuildingToggleAvailable(bool available) { building_toggle = available; }
	bool isBuildingToggleAvailable() const { return building_toggle && selected_building != INVALID_BUILDING; }
	// P09: Game says every frame whether the selected building is a completed Landing Pad; the
	// "Call rocket" button along the bottom of the popup is shown only then. Whether the call
	// can succeed (power, passengers, Exit Door) is the simulation's answer to the command.
	void setRocketCallAvailable(bool available) { rocket_call = available; }
	bool isRocketCallAvailable() const { return rocket_call && selected_building != INVALID_BUILDING; }
	// Crew panel: Call rocket opens it (Game checks the pad first). The player chooses the
	// roles of the `batch` arrivals; each -/+ changes only its own role (0..batch) and the
	// player must make them add up to `batch` (Game refuses Launch otherwise). The last
	// crew is remembered (fitted to a smaller last batch); the first is RocketCrew::balanced.
	void openCrewPanel(int batch);
	int getCrewBatch() const { return crew_batch; }
	bool isCrewComplete() const { return crew.total() == crew_batch; }
	void closeCrewPanel() { crew_panel = false; }
	bool isCrewPanelOpen() const { return crew_panel && screen == UiScreen::Playing && !pause_menu; }
	const RocketCrew& getRocketCrew() const { return crew; }
	const UiRect& getCrewPanelRect() const { return crew_panel_rect; }
	// The role and direction of a crew -/+ button (false for other buttons).
	static bool crewButtonJob(UiButton button, Job& job, bool& more);
	static UiButton crewButton(Job job, bool more);
	ColonistId getSelectedColonist() const { return selected_colonist; }
	BuildingId getSelectedBuilding() const { return selected_building; }

	// ---- P07 build panel ------------------------------------------------------------
	static constexpr int base_tab = 0;
	static constexpr int exterior_tab = 1;
	static constexpr int build_tab_count = 2;
	static constexpr int max_build_items_per_tab = 8;
	void setBuildMenu(const std::vector<BuildMenuItem>& items);
	const std::vector<BuildMenuItem>& getBuildMenu() const { return build_items; }
	void setBuildTab(int tab);
	int getBuildTab() const { return build_tab; }
	static const char* buildTabLabel(int tab);   // "Base", "Exterior"
	// Indices into getBuildMenu() of the current tab, in menu order (at most 8).
	std::vector<int> getVisibleBuildItems() const;
	UiRect getBuildTabRect(int tab) const;
	UiRect getBuildItemRect(int visible_slot) const;
	// Selection survives leaving build mode; -1 = nothing selected.
	void selectBuildItem(int index);
	int getSelectedBuildIndex() const { return selected_item; }
	const BuildMenuItem* getSelectedBuildItem() const;
	int getHoveredBuildItem() const { return hovered_item; }   // menu index or -1
	int getHoveredBuildTab() const { return hovered_tab; }

	// Build mode: ghost rotation in quarter turns (R key).
	void setBuildMode(bool enabled);
	bool isBuildMode() const { return build_mode; }
	void rotateGhost() { ghost_quarter_turns = (ghost_quarter_turns + 1) % 4; }
	int getGhostQuarterTurns() const { return ghost_quarter_turns; }
	// Corridors: R toggles the orientation (even quarter turns = along X, lanes one above
	// the other; odd = along Z, lanes left and right); Shift+R flips the second lane's side.
	bool isCorridorAlongX() const { return ghost_quarter_turns % 2 == 0; }
	void flipCorridorSide() { corridor_side = -corridor_side; }
	int getCorridorSide() const { return corridor_side; }

	// Escape / right click: closes the innermost open thing: the help screen (back to where
	// it was opened), the pause menu, build mode, then the popup. Nothing is returned when
	// nothing was open; Game then opens the pause menu for Escape (P10), never for a right click.
	enum class CancelResult : std::uint8_t { Nothing, BuildMode, Selection, Help, PauseMenu, CrewPanel };
	CancelResult cancel();

	// ---- P10 screens and menus -------------------------------------------------------
	UiScreen getScreen() const { return screen; }
	// Title screen: menus closed, nothing selected, build mode off.
	void showTitle();
	void openPauseMenu();
	void closePauseMenu() { pause_menu = false; }
	bool isPauseMenuOpen() const { return screen == UiScreen::Playing && pause_menu; }
	// Title, help or pause menu: the world and the HUD receive no input.
	bool isModal() const { return screen != UiScreen::Playing || pause_menu; }
	// Game says every frame whether the simulation reached an outcome (P09 panel + buttons).
	void setOutcomeVisible(bool visible) { outcome_visible = visible; }
	bool isOutcomeVisible() const { return outcome_visible && screen == UiScreen::Playing; }
	// Restart: selection, build mode, menus, outcome, drag/press capture and the message are
	// cleared together (plan P10 item 7). The build-panel tab and item are kept.
	void resetForRestart();
	// Panels of the modal screens and the outcome; the objectives box under the resource bar.
	const UiRect& getMenuPanelRect() const { return menu_panel; }
	const UiRect& getHelpPanelRect() const { return help_panel; }
	const UiRect& getOutcomePanelRect() const { return outcome_panel; }
	const UiRect& getObjectivesRect() const { return objectives_panel; }
	// Tutorial panel under the objectives box. Game says every frame whether the tutorial
	// runs and whether it is on its final step (no Next button there).
	void setTutorialVisible(bool visible, bool final_step = false) { tutorial_visible = visible; tutorial_final = final_step; }
	bool isTutorialVisible() const { return tutorial_visible && screen == UiScreen::Playing; }
	const UiRect& getTutorialRect() const { return tutorial_panel; }

	// Short feedback line (command results, hints). update() counts real time down.
	void showMessage(const std::string& text, float seconds = 4.0f);
	void update(float real_dt);
	const std::string& getMessage() const { return message; }
	bool hasMessage() const { return message_seconds > 0.0f && !message.empty(); }

	// Layout queries used by the renderer and the tests.
	const UiRect& getTopBar() const { return top_bar; }
	const UiRect& getResourceBar() const { return resource_bar; }
	const UiRect& getHelpBar() const { return help_bar; }
	const UiRect& getPopupRect() const { return popup; }
	const UiRect& getBuildPanelRect() const { return build_panel; }
	const UiRect& getButtonRect(UiButton button) const;
	bool isButtonVisible(UiButton button) const;
	UiButton getHoveredButton() const { return hovered; }
	UiButton getPressedButton() const { return pressed; }
	bool isPopupVisible() const { return selected_colonist != INVALID_COLONIST || selected_building != INVALID_BUILDING || selected_deposit != no_deposit; }

	static const char* buttonLabel(UiButton button);
	static UiAction actionFor(UiButton button);
	// Display names shared by the HUD (kept here so they are testable).
	static const char* jobName(Job job);
	static const char* stateName(ColonistState state);

	// Every materials.json colour the HUD and the world markers need; Game checks
	// them at startup and shipped_data_tests checks the shipped file.
	static const std::vector<std::string>& requiredMaterialIds();

private:
	enum class Capture : std::uint8_t { None, Button, OccupantRow, BuildTab, BuildItem, Panel, World };

	UiButton buttonAt(float x, float y) const;
	bool isOverCrewPanel(float x, float y) const { return isCrewPanelOpen() && crew_panel_rect.contains(x, y); }
	int occupantRowAt(float x, float y) const;
	int buildTabAt(float x, float y) const;
	int buildItemAt(float x, float y) const;   // menu index

	float width = 0.0f;
	float height = 0.0f;
	UiRect top_bar;
	UiRect resource_bar;
	UiRect help_bar;
	UiRect popup;
	UiRect build_panel;
	UiRect buttons[static_cast<int>(UiButton::Count)];

	ColonistId selected_colonist = INVALID_COLONIST;
	BuildingId selected_building = INVALID_BUILDING;
	int selected_deposit = no_deposit;
	std::vector<ColonistId> occupants;
	int hovered_row = -1;
	int pressed_row = -1;
	ColonistId clicked_occupant = INVALID_COLONIST;
	bool build_mode = false;
	bool building_toggle = false;
	bool rocket_call = false;
	bool crew_panel = false;
	RocketCrew crew;
	int crew_batch = 0;
	UiRect crew_panel_rect;
	UiScreen screen = UiScreen::Playing;   // Game shows the title at start; tests start playing
	UiScreen help_return = UiScreen::Title;
	bool pause_menu = false;
	bool outcome_visible = false;
	UiRect menu_panel;
	UiRect help_panel;
	UiRect outcome_panel;
	UiRect objectives_panel;
	UiRect tutorial_panel;
	bool tutorial_visible = false;
	bool tutorial_final = false;
	int ghost_quarter_turns = 0;
	int corridor_side = 1;
	std::vector<BuildMenuItem> build_items;
	int build_tab = base_tab;
	int selected_item = -1;
	int hovered_item = -1;
	int pressed_item = -1;
	int hovered_tab = -1;
	int pressed_tab = -1;
	UiButton hovered = UiButton::None;
	UiButton pressed = UiButton::None;
	Capture capture = Capture::None;
	std::string message;
	float message_seconds = 0.0f;
};
