#include "colony_ui.h"

#include <algorithm>
#include <initializer_list>

namespace
{
	constexpr float button_height = 24.0f;
	constexpr float button_gap = 6.0f;
	constexpr float bar_padding = 8.0f;
	constexpr float popup_width = 300.0f;
	constexpr float popup_height = 320.0f;
	constexpr float job_button_height = 24.0f;
	constexpr float popup_margin = 10.0f;
	constexpr float close_size = 22.0f;
	constexpr float toggle_width = 84.0f;
	constexpr float build_panel_width = 880.0f;
	constexpr float build_panel_height = 112.0f;   // tabs + title, item row, ghost status
	constexpr float build_tab_width = 86.0f;
	constexpr float build_row_height = 22.0f;
	constexpr float build_item_height = 40.0f;
	constexpr float build_gap = 6.0f;
	// P10 screens.
	constexpr float objectives_width = 270.0f;
	constexpr float objectives_height = 74.0f;
	constexpr float menu_panel_width = 360.0f;
	constexpr float menu_panel_height = 360.0f;
	constexpr float tutorial_width = 300.0f;
	constexpr float tutorial_height = 196.0f;
	constexpr float tutorial_button_height = 24.0f;
	constexpr float menu_button_height = 34.0f;
	constexpr float menu_button_gap = 10.0f;
	constexpr float help_panel_width = 780.0f;
	constexpr float help_panel_height = 480.0f;
	constexpr float outcome_panel_width = 560.0f;
	constexpr float outcome_panel_height = 200.0f;
	constexpr float crew_panel_width = 340.0f;
	constexpr float crew_panel_height = 236.0f;
	constexpr float crew_row_height = 34.0f;
	constexpr float crew_step_size = 30.0f;

	float buttonWidth(UiButton button)
	{
		switch (button)
		{
		case UiButton::Pause: return 86.0f;
		case UiButton::SlowDown: return 28.0f;
		case UiButton::SpeedUp: return 28.0f;
		case UiButton::Build: return 86.0f;
		case UiButton::Overlay: return 96.0f;
		default: return 0.0f;
		}
	}
}

ColonyUI::ColonyUI()
{
	layout(800.0f, 600.0f);
}

void ColonyUI::layout(float new_width, float new_height)
{
	width = std::max(new_width, 1.0f);
	height = std::max(new_height, 1.0f);

	top_bar = UiRect{ 0.0f, 0.0f, width, top_bar_height };
	resource_bar = UiRect{ 0.0f, top_bar_height, width, resource_bar_height };
	help_bar = UiRect{ 0.0f, height - help_bar_height, width, help_bar_height };

	// Top-bar buttons, right aligned: [Pause][-][+]  [Build]  [Debug F3]
	const UiButton order[] = { UiButton::Pause, UiButton::SlowDown, UiButton::SpeedUp, UiButton::Build, UiButton::Overlay };
	float total = 0.0f;
	for (UiButton button : order)
		total += buttonWidth(button) + button_gap;
	float x = std::max(width - bar_padding - total + button_gap, bar_padding);
	const float y = (top_bar_height - button_height) * 0.5f;
	for (UiButton button : order)
	{
		buttons[static_cast<int>(button)] = UiRect{ x, y, buttonWidth(button), button_height };
		x += buttonWidth(button) + button_gap;
	}

	const float popup_w = std::min(popup_width, width - 2.0f * popup_margin);
	const float popup_top = top_bar_height + resource_bar_height + popup_margin;
	const float popup_h = std::max(std::min(popup_height, height - help_bar_height - popup_top - popup_margin), 120.0f);
	popup = UiRect{ width - popup_w - popup_margin, popup_top, popup_w, popup_h };
	buttons[static_cast<int>(UiButton::ClosePopup)] =
		UiRect{ popup.x + popup.w - close_size - 6.0f, popup.y + 6.0f, close_size, close_size };
	// P08 On/Off switch in the building popup's title row, left of the close button.
	buttons[static_cast<int>(UiButton::ToggleBuilding)] =
		UiRect{ popup.x + popup.w - close_size - 12.0f - toggle_width, popup.y + 6.0f, toggle_width, close_size };

	// P09 "Call rocket" along the bottom of the Landing Pad popup (a pad has no occupant rows).
	const float rocket_y = popup.y + popup.h - job_button_height - 10.0f;
	buttons[static_cast<int>(UiButton::CallRocket)] = UiRect{ popup.x + 12.0f, rocket_y, popup.w - 24.0f, job_button_height };

	const float panel_w = std::min(build_panel_width, width - 20.0f);
	build_panel = UiRect{ (width - panel_w) * 0.5f, height - help_bar_height - build_panel_height - 8.0f, panel_w, build_panel_height };

	// P10 objectives box under the resource bar, on the left (the popup is on the right).
	objectives_panel = UiRect{ 10.0f, top_bar_height + resource_bar_height + 10.0f, std::min(objectives_width, width * 0.4f), objectives_height };
	// Tutorial panel under it, with [Next] [End tutorial] along its bottom.
	{
		const float tutorial_y = objectives_panel.y + objectives_panel.h + 8.0f;
		const float tutorial_h = std::max(std::min(tutorial_height, height - help_bar_height - tutorial_y - 8.0f), 60.0f);
		tutorial_panel = UiRect{ 10.0f, tutorial_y, std::min(tutorial_width, width * 0.42f), tutorial_h };
		const float gap = 8.0f;
		const float button_w = (tutorial_panel.w - 24.0f - gap) * 0.5f;
		const float button_y = tutorial_panel.y + tutorial_panel.h - tutorial_button_height - 8.0f;
		buttons[static_cast<int>(UiButton::TutorialNext)] = UiRect{ tutorial_panel.x + 12.0f, button_y, button_w, tutorial_button_height };
		buttons[static_cast<int>(UiButton::TutorialEnd)] =
			UiRect{ tutorial_panel.x + 12.0f + button_w + gap, button_y, button_w, tutorial_button_height };
	}

	// P10 title and pause menus share one centred panel; buttons are stacked in it.
	const float menu_w = std::min(menu_panel_width, width - 40.0f);
	const float menu_h = std::min(menu_panel_height, height - 40.0f);
	menu_panel = UiRect{ (width - menu_w) * 0.5f, (height - menu_h) * 0.5f, menu_w, menu_h };
	const float menu_button_w = std::min(240.0f, menu_w - 40.0f);
	auto stack = [&](std::initializer_list<UiButton> list, float first_y) {
		float button_y = first_y;
		for (UiButton button : list)
		{
			buttons[static_cast<int>(button)] = UiRect{ menu_panel.x + (menu_w - menu_button_w) * 0.5f, button_y, menu_button_w, menu_button_height };
			button_y += menu_button_height + menu_button_gap;
		}
	};
	stack({ UiButton::MenuStart, UiButton::MenuTutorial, UiButton::MenuHelp, UiButton::MenuQuit }, menu_panel.y + std::min(130.0f, menu_h * 0.36f));
	stack({ UiButton::PauseResume, UiButton::PauseHelp, UiButton::PauseRestart, UiButton::PauseMainMenu, UiButton::PauseQuit },
		menu_panel.y + std::min(64.0f, menu_h * 0.18f));

	// P10 help screen with a Back button at the bottom.
	const float help_w = std::min(help_panel_width, width - 40.0f);
	const float help_h = std::min(help_panel_height, height - 40.0f);
	help_panel = UiRect{ (width - help_w) * 0.5f, (height - help_h) * 0.5f, help_w, help_h };
	buttons[static_cast<int>(UiButton::HelpBack)] =
		UiRect{ help_panel.x + (help_w - 160.0f) * 0.5f, help_panel.y + help_h - menu_button_height - 14.0f, 160.0f, menu_button_height };

	// Crew panel, centred: one row per role ([-] count [+]), Launch and Cancel at the bottom.
	{
		const float crew_w = std::min(crew_panel_width, width - 40.0f);
		const float crew_h = std::min(crew_panel_height, height - 40.0f);
		crew_panel_rect = UiRect{ (width - crew_w) * 0.5f, (height - crew_h) * 0.5f, crew_w, crew_h };
		const float minus_x = crew_panel_rect.x + crew_w - 24.0f - 2.0f * crew_step_size - 48.0f;
		for (int row = 0; row < 3; ++row)
		{
			const Job job = RocketCrew::jobs[row];
			const float row_y = crew_panel_rect.y + 64.0f + row * crew_row_height;
			buttons[static_cast<int>(crewButton(job, false))] = UiRect{ minus_x, row_y, crew_step_size, crew_step_size - 4.0f };
			buttons[static_cast<int>(crewButton(job, true))] =
				UiRect{ minus_x + crew_step_size + 48.0f, row_y, crew_step_size, crew_step_size - 4.0f };
		}
		const float gap = 12.0f;
		const float button_w = (crew_w - 32.0f - gap) * 0.5f;
		const float button_y = crew_panel_rect.y + crew_h - menu_button_height - 14.0f;
		buttons[static_cast<int>(UiButton::CrewLaunch)] = UiRect{ crew_panel_rect.x + 16.0f, button_y, button_w, menu_button_height };
		buttons[static_cast<int>(UiButton::CrewCancel)] =
			UiRect{ crew_panel_rect.x + 16.0f + button_w + gap, button_y, button_w, menu_button_height };
	}

	// P09 outcome panel, P10 Restart / Main menu buttons along its bottom.
	const float outcome_w = std::min(outcome_panel_width, width - 40.0f);
	outcome_panel = UiRect{ (width - outcome_w) * 0.5f, height * 0.5f - outcome_panel_height * 0.5f, outcome_w, outcome_panel_height };
	const float outcome_button_w = std::min(180.0f, (outcome_w - 48.0f) * 0.5f);
	const float outcome_button_y = outcome_panel.y + outcome_panel_height - menu_button_height - 14.0f;
	buttons[static_cast<int>(UiButton::OutcomeRestart)] =
		UiRect{ outcome_panel.x + outcome_w * 0.5f - outcome_button_w - 8.0f, outcome_button_y, outcome_button_w, menu_button_height };
	buttons[static_cast<int>(UiButton::OutcomeMenu)] =
		UiRect{ outcome_panel.x + outcome_w * 0.5f + 8.0f, outcome_button_y, outcome_button_w, menu_button_height };
}

const UiRect& ColonyUI::getButtonRect(UiButton button) const
{
	static const UiRect empty;
	const int index = static_cast<int>(button);
	if (index < 0 || index >= static_cast<int>(UiButton::Count))
		return empty;
	return buttons[index];
}

bool ColonyUI::isButtonVisible(UiButton button) const
{
	switch (button)
	{
	case UiButton::MenuStart: case UiButton::MenuTutorial: case UiButton::MenuHelp: case UiButton::MenuQuit:
		return screen == UiScreen::Title;
	case UiButton::PauseResume: case UiButton::PauseHelp: case UiButton::PauseRestart:
	case UiButton::PauseMainMenu: case UiButton::PauseQuit:
		return isPauseMenuOpen();
	case UiButton::HelpBack:
		return screen == UiScreen::Help;
	case UiButton::OutcomeRestart: case UiButton::OutcomeMenu:
		return isOutcomeVisible() && !pause_menu;
	case UiButton::CrewEngineerLess: case UiButton::CrewEngineerMore: case UiButton::CrewMinerLess:
	case UiButton::CrewMinerMore: case UiButton::CrewFarmerLess: case UiButton::CrewFarmerMore:
	case UiButton::CrewLaunch: case UiButton::CrewCancel:
		return isCrewPanelOpen();
	default:
		break;
	}
	// The HUD buttons are hidden behind the title, help and pause screens.
	if (isModal())
		return false;
	if (button == UiButton::ClosePopup)
		return isPopupVisible();
	if (button == UiButton::ToggleBuilding)
		return isBuildingToggleAvailable();
	if (button == UiButton::CallRocket)
		return isRocketCallAvailable();
	if (button == UiButton::TutorialNext)
		return isTutorialVisible() && !tutorial_final;
	if (button == UiButton::TutorialEnd)
		return isTutorialVisible();
	return static_cast<int>(button) < static_cast<int>(UiButton::Count);
}

void ColonyUI::setOccupants(const std::vector<ColonistId>& ids)
{
	if (selected_building == INVALID_BUILDING)
	{
		occupants.clear();
		return;
	}
	occupants = ids;
}

int ColonyUI::getVisibleOccupantRows() const
{
	if (selected_building == INVALID_BUILDING)
		return 0;
	return std::min(static_cast<int>(occupants.size()), max_occupant_rows);
}

UiRect ColonyUI::getOccupantRowRect(int row) const
{
	// Rows sit at the bottom of the building popup, below the building details.
	const float rows_top = popup.y + popup.h - 10.0f - max_occupant_rows * occupant_row_height;
	return UiRect{ popup.x + 12.0f, rows_top + row * occupant_row_height, popup.w - 24.0f, occupant_row_height };
}

int ColonyUI::occupantRowAt(float x, float y) const
{
	if (isModal() || isOverCrewPanel(x, y))
		return -1;
	for (int row = 0; row < getVisibleOccupantRows(); ++row)
		if (getOccupantRowRect(row).contains(x, y))
			return row;
	return -1;
}

UiButton ColonyUI::buttonAt(float x, float y) const
{
	// The crew panel is drawn over the HUD and the popup: only its buttons answer there.
	const bool over_crew = isOverCrewPanel(x, y);
	for (int i = 0; i < static_cast<int>(UiButton::Count); ++i)
	{
		const UiButton button = static_cast<UiButton>(i);
		if (over_crew && i < static_cast<int>(UiButton::CrewEngineerLess))
			continue;
		if (isButtonVisible(button) && buttons[i].contains(x, y))
			return button;
	}
	return UiButton::None;
}

void ColonyUI::setBuildMenu(const std::vector<BuildMenuItem>& items)
{
	build_items = items;
	if (selected_item >= static_cast<int>(build_items.size()))
		selected_item = -1;
	if (selected_item < 0)
	{
		const std::vector<int> visible = getVisibleBuildItems();
		selected_item = visible.empty() ? -1 : visible.front();
	}
}

void ColonyUI::setBuildTab(int tab)
{
	build_tab = std::clamp(tab, 0, build_tab_count - 1);
}

const char* ColonyUI::buildTabLabel(int tab)
{
	return tab == exterior_tab ? "Exterior" : "Base";
}

std::vector<int> ColonyUI::getVisibleBuildItems() const
{
	std::vector<int> visible;
	for (int i = 0; i < static_cast<int>(build_items.size()) && static_cast<int>(visible.size()) < max_build_items_per_tab; ++i)
		if (build_items[static_cast<std::size_t>(i)].tab == build_tab)
			visible.push_back(i);
	return visible;
}

UiRect ColonyUI::getBuildTabRect(int tab) const
{
	return UiRect{ build_panel.x + 12.0f + tab * (build_tab_width + build_gap), build_panel.y + 8.0f, build_tab_width, build_row_height };
}

UiRect ColonyUI::getBuildItemRect(int visible_slot) const
{
	const float inner = build_panel.w - 24.0f;
	const float item_w = (inner - (max_build_items_per_tab - 1) * build_gap) / max_build_items_per_tab;
	return UiRect{ build_panel.x + 12.0f + visible_slot * (item_w + build_gap), build_panel.y + 8.0f + build_row_height + 6.0f,
		item_w, build_item_height };
}

void ColonyUI::selectBuildItem(int index)
{
	if (index >= 0 && index < static_cast<int>(build_items.size()))
	{
		selected_item = index;
		build_tab = build_items[static_cast<std::size_t>(index)].tab;
	}
}

const BuildMenuItem* ColonyUI::getSelectedBuildItem() const
{
	if (selected_item < 0 || selected_item >= static_cast<int>(build_items.size()))
		return nullptr;
	return &build_items[static_cast<std::size_t>(selected_item)];
}

int ColonyUI::buildTabAt(float x, float y) const
{
	if (!build_mode || isModal() || isOverCrewPanel(x, y))
		return -1;
	for (int tab = 0; tab < build_tab_count; ++tab)
		if (getBuildTabRect(tab).contains(x, y))
			return tab;
	return -1;
}

int ColonyUI::buildItemAt(float x, float y) const
{
	if (!build_mode || isModal() || isOverCrewPanel(x, y))
		return -1;
	const std::vector<int> visible = getVisibleBuildItems();
	for (std::size_t slot = 0; slot < visible.size(); ++slot)
		if (getBuildItemRect(static_cast<int>(slot)).contains(x, y))
			return visible[slot];
	return -1;
}

bool ColonyUI::isPointerOverUi(float x, float y) const
{
	// Modal screens cover the whole window.
	if (isModal())
		return true;
	return top_bar.contains(x, y) || resource_bar.contains(x, y) || help_bar.contains(x, y) ||
		objectives_panel.contains(x, y) || (isOutcomeVisible() && outcome_panel.contains(x, y)) ||
		(isTutorialVisible() && tutorial_panel.contains(x, y)) ||
		(isPopupVisible() && popup.contains(x, y)) || isOverCrewPanel(x, y) ||
		(build_mode && build_panel.contains(x, y));
}

UiPointerResult ColonyUI::handlePointer(const PointerEvent& event)
{
	UiPointerResult result;
	hovered = buttonAt(event.x, event.y);
	hovered_row = hovered == UiButton::None ? occupantRowAt(event.x, event.y) : -1;
	hovered_tab = hovered == UiButton::None ? buildTabAt(event.x, event.y) : -1;
	hovered_item = hovered == UiButton::None ? buildItemAt(event.x, event.y) : -1;
	const bool over_ui = isPointerOverUi(event.x, event.y);

	if (event.type == PointerType::Move)
	{
		result.consumed = over_ui;
		return result;
	}

	if (event.button != PointerButton::Left)
	{
		// Right/middle buttons never trigger UI actions, but presses on the UI stay there.
		result.consumed = over_ui && event.type == PointerType::Down;
		return result;
	}

	if (event.type == PointerType::Down)
	{
		if (hovered != UiButton::None)
		{
			pressed = hovered;
			capture = Capture::Button;
			result.consumed = true;
		}
		else if (hovered_row >= 0)
		{
			pressed_row = hovered_row;
			capture = Capture::OccupantRow;
			result.consumed = true;
		}
		else if (hovered_tab >= 0)
		{
			pressed_tab = hovered_tab;
			capture = Capture::BuildTab;
			result.consumed = true;
		}
		else if (hovered_item >= 0)
		{
			pressed_item = hovered_item;
			capture = Capture::BuildItem;
			result.consumed = true;
		}
		else if (over_ui)
		{
			capture = Capture::Panel;
			result.consumed = true;
		}
		else
		{
			capture = Capture::World;
			result.consumed = false;
		}
		return result;
	}

	// Left button up.
	const Capture previous_capture = capture;
	const UiButton previous_pressed = pressed;
	const int previous_row = pressed_row;
	const int previous_tab = pressed_tab;
	const int previous_item = pressed_item;
	capture = Capture::None;
	pressed = UiButton::None;
	pressed_row = -1;
	pressed_tab = -1;
	pressed_item = -1;
	switch (previous_capture)
	{
	case Capture::BuildTab:
		result.consumed = true;
		if (hovered_tab == previous_tab && previous_tab >= 0)
		{
			setBuildTab(previous_tab);
			result.action = UiAction::SelectBuildTab;
		}
		return result;
	case Capture::BuildItem:
		result.consumed = true;
		if (hovered_item == previous_item && previous_item >= 0)
		{
			selectBuildItem(previous_item);
			result.action = UiAction::SelectBuildItem;
		}
		return result;
	case Capture::OccupantRow:
		result.consumed = true;
		if (hovered_row == previous_row && previous_row >= 0 && previous_row < static_cast<int>(occupants.size()))
		{
			clicked_occupant = occupants[static_cast<std::size_t>(previous_row)];
			result.action = UiAction::SelectOccupant;
		}
		return result;
	case Capture::Button:
		result.consumed = true;
		if (hovered == previous_pressed)
		{
			result.action = actionFor(previous_pressed);
			// UI-owned state changes happen here; Game handles the rest.
			if (result.action == UiAction::ToggleBuildMode)
				setBuildMode(!build_mode);
			else if (result.action == UiAction::CloseSelection)
				clearSelection();
			else if (result.action == UiAction::StartGame || result.action == UiAction::StartTutorial)
				screen = UiScreen::Playing;
			else if (result.action == UiAction::ShowHelp)
			{
				// Back returns to the title or to the pause menu (still open underneath).
				help_return = screen == UiScreen::Title ? UiScreen::Title : UiScreen::Playing;
				screen = UiScreen::Help;
			}
			else if (result.action == UiAction::CloseHelp)
				screen = help_return;
			else if (result.action == UiAction::ResumeGame)
				pause_menu = false;
			else if (result.action == UiAction::AdjustCrew)
			{
				Job job = Job::Engineer;
				bool more = false;
				if (crewButtonJob(previous_pressed, job, more))
					more ? crew.add(job, crew_batch) : crew.remove(job);
			}
			else if (result.action == UiAction::CancelCrew)
				crew_panel = false;
		}
		return result;
	case Capture::Panel:
		result.consumed = true;
		return result;
	case Capture::World:
	case Capture::None:
	default:
		// A world press released over the UI is swallowed (no click through panels).
		result.consumed = over_ui;
		return result;
	}
}

void ColonyUI::setBuildMode(bool enabled)
{
	build_mode = enabled;
	if (!enabled)
		ghost_quarter_turns = 0;
}

void ColonyUI::showTitle()
{
	resetForRestart();
	screen = UiScreen::Title;
}

void ColonyUI::openPauseMenu()
{
	if (screen != UiScreen::Playing)
		return;
	setBuildMode(false);
	pause_menu = true;
	capture = Capture::None;
	pressed = UiButton::None;
}

void ColonyUI::resetForRestart()
{
	clearSelection();
	setBuildMode(false);
	pause_menu = false;
	outcome_visible = false;
	screen = UiScreen::Playing;
	building_toggle = false;
	rocket_call = false;
	crew_panel = false;
	crew = RocketCrew();
	crew_batch = 0;
	corridor_side = 1;
	capture = Capture::None;
	pressed = UiButton::None;
	hovered = UiButton::None;
	pressed_row = pressed_tab = pressed_item = -1;
	hovered_row = hovered_tab = hovered_item = -1;
	clicked_occupant = INVALID_COLONIST;
	message.clear();
	message_seconds = 0.0f;
}

ColonyUI::CancelResult ColonyUI::cancel()
{
	if (screen == UiScreen::Help)
	{
		screen = help_return;
		return CancelResult::Help;
	}
	if (screen == UiScreen::Title)
		return CancelResult::Nothing;
	if (pause_menu)
	{
		pause_menu = false;
		return CancelResult::PauseMenu;
	}
	if (crew_panel)
	{
		crew_panel = false;
		return CancelResult::CrewPanel;
	}
	if (build_mode)
	{
		setBuildMode(false);
		return CancelResult::BuildMode;
	}
	if (isPopupVisible())
	{
		clearSelection();
		return CancelResult::Selection;
	}
	return CancelResult::Nothing;
}

void ColonyUI::showMessage(const std::string& text, float seconds)
{
	message = text;
	message_seconds = std::max(seconds, 0.0f);
}

void ColonyUI::update(float real_dt)
{
	if (message_seconds > 0.0f)
		message_seconds = std::max(0.0f, message_seconds - std::max(real_dt, 0.0f));
}

const char* ColonyUI::buttonLabel(UiButton button)
{
	switch (button)
	{
	case UiButton::Pause: return "Pause";
	case UiButton::SlowDown: return "-";
	case UiButton::SpeedUp: return "+";
	case UiButton::Build: return "Build (B)";
	case UiButton::Overlay: return "Debug (F3)";
	case UiButton::ClosePopup: return "x";
	case UiButton::ToggleBuilding: return "Switch off";
	case UiButton::CallRocket: return "Call rocket (L)";
	case UiButton::MenuStart: return "Start";
	case UiButton::MenuTutorial: return "Tutorial";
	case UiButton::MenuHelp: return "Help";
	case UiButton::MenuQuit: return "Quit";
	case UiButton::PauseResume: return "Resume";
	case UiButton::PauseHelp: return "Help";
	case UiButton::PauseRestart: return "Restart";
	case UiButton::PauseMainMenu: return "Main menu";
	case UiButton::PauseQuit: return "Quit";
	case UiButton::HelpBack: return "Back";
	case UiButton::OutcomeRestart: return "Restart";
	case UiButton::OutcomeMenu: return "Main menu";
	case UiButton::TutorialNext: return "Next step";
	case UiButton::TutorialEnd: return "End tutorial";
	case UiButton::CrewEngineerLess: case UiButton::CrewMinerLess: case UiButton::CrewFarmerLess: return "-";
	case UiButton::CrewEngineerMore: case UiButton::CrewMinerMore: case UiButton::CrewFarmerMore: return "+";
	case UiButton::CrewLaunch: return "Launch (L)";
	case UiButton::CrewCancel: return "Cancel";
	default: return "";
	}
}

UiAction ColonyUI::actionFor(UiButton button)
{
	switch (button)
	{
	case UiButton::Pause: return UiAction::TogglePause;
	case UiButton::SlowDown: return UiAction::SlowDown;
	case UiButton::SpeedUp: return UiAction::SpeedUp;
	case UiButton::Build: return UiAction::ToggleBuildMode;
	case UiButton::Overlay: return UiAction::ToggleOverlay;
	case UiButton::ClosePopup: return UiAction::CloseSelection;
	case UiButton::ToggleBuilding: return UiAction::ToggleBuilding;
	case UiButton::CallRocket: return UiAction::CallRocket;
	case UiButton::MenuStart: return UiAction::StartGame;
	case UiButton::MenuTutorial: return UiAction::StartTutorial;
	case UiButton::TutorialNext: return UiAction::TutorialNext;
	case UiButton::TutorialEnd: return UiAction::TutorialEnd;
	case UiButton::CrewEngineerLess: case UiButton::CrewEngineerMore: case UiButton::CrewMinerLess:
	case UiButton::CrewMinerMore: case UiButton::CrewFarmerLess: case UiButton::CrewFarmerMore:
		return UiAction::AdjustCrew;
	case UiButton::CrewLaunch: return UiAction::LaunchRocket;
	case UiButton::CrewCancel: return UiAction::CancelCrew;
	case UiButton::MenuHelp: return UiAction::ShowHelp;
	case UiButton::PauseHelp: return UiAction::ShowHelp;
	case UiButton::HelpBack: return UiAction::CloseHelp;
	case UiButton::PauseResume: return UiAction::ResumeGame;
	case UiButton::PauseRestart: return UiAction::RestartGame;
	case UiButton::OutcomeRestart: return UiAction::RestartGame;
	case UiButton::PauseMainMenu: return UiAction::OpenMainMenu;
	case UiButton::OutcomeMenu: return UiAction::OpenMainMenu;
	case UiButton::MenuQuit: return UiAction::QuitGame;
	case UiButton::PauseQuit: return UiAction::QuitGame;
	default: return UiAction::None;
	}
}

void ColonyUI::openCrewPanel(int batch)
{
	if (batch <= 0)
		return;
	if (crew.total() == 0)
		crew = RocketCrew::balanced(batch);
	else
		crew.fitTo(batch);
	setBuildMode(false);
	crew_batch = batch;
	crew_panel = true;
}

bool ColonyUI::crewButtonJob(UiButton button, Job& job, bool& more)
{
	switch (button)
	{
	case UiButton::CrewEngineerLess: job = Job::Engineer; more = false; return true;
	case UiButton::CrewEngineerMore: job = Job::Engineer; more = true; return true;
	case UiButton::CrewMinerLess: job = Job::Miner; more = false; return true;
	case UiButton::CrewMinerMore: job = Job::Miner; more = true; return true;
	case UiButton::CrewFarmerLess: job = Job::Farmer; more = false; return true;
	case UiButton::CrewFarmerMore: job = Job::Farmer; more = true; return true;
	default: return false;
	}
}

UiButton ColonyUI::crewButton(Job job, bool more)
{
	switch (job)
	{
	case Job::Engineer: return more ? UiButton::CrewEngineerMore : UiButton::CrewEngineerLess;
	case Job::Miner: return more ? UiButton::CrewMinerMore : UiButton::CrewMinerLess;
	case Job::Farmer: return more ? UiButton::CrewFarmerMore : UiButton::CrewFarmerLess;
	}
	return UiButton::None;
}

const char* ColonyUI::jobName(Job job)
{
	switch (job)
	{
	case Job::Engineer: return "Engineer";
	case Job::Miner: return "Miner";
	case Job::Farmer: return "Farmer";
	}
	return "Unknown";
}

const char* ColonyUI::stateName(ColonistState state)
{
	switch (state)
	{
	case ColonistState::Idle: return "Idle";
	case ColonistState::MovingToWork: return "Walking";
	case ColonistState::Working: return "Working";
	case ColonistState::MovingToService: return "Going to refill";
	case ColonistState::Refilling: return "Refilling";
	case ColonistState::Dead: return "Dead";
	}
	return "Unknown";
}

const std::vector<std::string>& ColonyUI::requiredMaterialIds()
{
	static const std::vector<std::string> ids{
		// HUD
		"ui_panel", "ui_dim", "ui_button", "ui_button_hover", "ui_button_active", "ui_bar_back",
		"ui_need_hunger", "ui_need_thirst", "ui_need_oxygen",
		// World markers drawn by ColonyWorld
		"ui_selection", "ui_ghost_valid", "ui_ghost_invalid", "ui_progress", "ui_access", "ui_blueprint",
		"debug_blocked", "debug_door_open", "debug_door_closed", "debug_path" };
	return ids;
}
