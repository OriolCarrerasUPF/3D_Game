#include "colony_ui.h"

#include <algorithm>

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

	// Role buttons along the bottom of the colonist popup: [Engineer][Miner][Farmer].
	const float job_gap = 6.0f;
	const float job_w = (popup.w - 24.0f - 2.0f * job_gap) / 3.0f;
	const float job_y = popup.y + popup.h - job_button_height - 10.0f;
	const UiButton jobs[] = { UiButton::JobEngineer, UiButton::JobMiner, UiButton::JobFarmer };
	for (int i = 0; i < 3; ++i)
		buttons[static_cast<int>(jobs[i])] = UiRect{ popup.x + 12.0f + i * (job_w + job_gap), job_y, job_w, job_button_height };
	// P09 "Call rocket" along the bottom of the Landing Pad popup (a pad has no occupant rows).
	buttons[static_cast<int>(UiButton::CallRocket)] = UiRect{ popup.x + 12.0f, job_y, popup.w - 24.0f, job_button_height };

	const float panel_w = std::min(build_panel_width, width - 20.0f);
	build_panel = UiRect{ (width - panel_w) * 0.5f, height - help_bar_height - build_panel_height - 8.0f, panel_w, build_panel_height };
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
	if (button == UiButton::ClosePopup)
		return isPopupVisible();
	if (button == UiButton::JobEngineer || button == UiButton::JobMiner || button == UiButton::JobFarmer)
		return selected_colonist != INVALID_COLONIST;
	if (button == UiButton::ToggleBuilding)
		return isBuildingToggleAvailable();
	if (button == UiButton::CallRocket)
		return isRocketCallAvailable();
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
	for (int row = 0; row < getVisibleOccupantRows(); ++row)
		if (getOccupantRowRect(row).contains(x, y))
			return row;
	return -1;
}

UiButton ColonyUI::buttonAt(float x, float y) const
{
	for (int i = 0; i < static_cast<int>(UiButton::Count); ++i)
	{
		const UiButton button = static_cast<UiButton>(i);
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
	if (!build_mode)
		return -1;
	for (int tab = 0; tab < build_tab_count; ++tab)
		if (getBuildTabRect(tab).contains(x, y))
			return tab;
	return -1;
}

int ColonyUI::buildItemAt(float x, float y) const
{
	if (!build_mode)
		return -1;
	const std::vector<int> visible = getVisibleBuildItems();
	for (std::size_t slot = 0; slot < visible.size(); ++slot)
		if (getBuildItemRect(static_cast<int>(slot)).contains(x, y))
			return visible[slot];
	return -1;
}

bool ColonyUI::isPointerOverUi(float x, float y) const
{
	return top_bar.contains(x, y) || resource_bar.contains(x, y) || help_bar.contains(x, y) ||
		(isPopupVisible() && popup.contains(x, y)) ||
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

ColonyUI::CancelResult ColonyUI::cancel()
{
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
	case UiButton::JobEngineer: return "Engineer";
	case UiButton::JobMiner: return "Miner";
	case UiButton::JobFarmer: return "Farmer";
	case UiButton::ToggleBuilding: return "Switch off";
	case UiButton::CallRocket: return "Call rocket (L)";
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
	case UiButton::JobEngineer: return UiAction::AssignEngineer;
	case UiButton::JobMiner: return UiAction::AssignMiner;
	case UiButton::JobFarmer: return UiAction::AssignFarmer;
	case UiButton::ToggleBuilding: return UiAction::ToggleBuilding;
	case UiButton::CallRocket: return UiAction::CallRocket;
	default: return UiAction::None;
	}
}

UiButton ColonyUI::jobButton(Job job)
{
	switch (job)
	{
	case Job::Engineer: return UiButton::JobEngineer;
	case Job::Miner: return UiButton::JobMiner;
	case Job::Farmer: return UiButton::JobFarmer;
	}
	return UiButton::None;
}

bool ColonyUI::jobForAction(UiAction action, Job& out_job)
{
	switch (action)
	{
	case UiAction::AssignEngineer: out_job = Job::Engineer; return true;
	case UiAction::AssignMiner: out_job = Job::Miner; return true;
	case UiAction::AssignFarmer: out_job = Job::Farmer; return true;
	default: return false;
	}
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
		"ui_panel", "ui_button", "ui_button_hover", "ui_button_active", "ui_bar_back",
		"ui_need_hunger", "ui_need_thirst", "ui_need_oxygen",
		// World markers drawn by ColonyWorld
		"ui_selection", "ui_ghost_valid", "ui_ghost_invalid", "ui_progress", "ui_access", "ui_blueprint",
		"debug_blocked", "debug_door_open", "debug_door_closed", "debug_path" };
	return ids;
}
