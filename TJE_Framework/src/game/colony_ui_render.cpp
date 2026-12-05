#include "colony_ui_render.h"

#include "asset_catalog.h"
#include "building_catalog.h"
#include "colony_simulation.h"

#include "framework/utils.h"
#include "graphics/mesh.h"
#include "graphics/shader.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <vector>

namespace
{
	constexpr float text_scale = 1.5f;
	constexpr float small_text_scale = 1.25f;
	constexpr float glyph_height = 7.0f; // stb_easy_font cap height at scale 1

	const Vector3 text_white(0.95f, 0.96f, 0.98f);
	const Vector3 text_dim(0.68f, 0.72f, 0.78f);
	const Vector3 text_accent(1.0f, 0.72f, 0.35f);
	const Vector3 text_good(0.45f, 0.95f, 0.55f);
	const Vector3 text_bad(1.0f, 0.45f, 0.4f);

	struct TextItem
	{
		float x;
		float y;
		std::string text;
		Vector3 color;
		float scale;
	};

	// Quads grouped by material, drawn in insertion order of the groups.
	class QuadBatch
	{
	public:
		void add(const std::string& material, const UiRect& rect)
		{
			if (rect.w <= 0.0f || rect.h <= 0.0f)
				return;
			if (!groups.count(material))
				order.push_back(material);
			std::vector<Vector3>& v = groups[material];
			const Vector3 a(rect.x, rect.y, 0.0f), b(rect.x + rect.w, rect.y, 0.0f);
			const Vector3 c(rect.x + rect.w, rect.y + rect.h, 0.0f), d(rect.x, rect.y + rect.h, 0.0f);
			v.insert(v.end(), { a, b, c, a, c, d });
		}
		std::vector<std::string> order;
		std::map<std::string, std::vector<Vector3>> groups;
	};

	std::string formatTime(double seconds)
	{
		const long long total = static_cast<long long>(seconds);
		char buffer[32];
		std::snprintf(buffer, sizeof(buffer), "%02lld:%02lld", total / 60, total % 60);
		return buffer;
	}

	// Cuts text so it fits `max_width` pixels at `scale`.
	std::string fitText(const std::string& text, float max_width, float scale)
	{
		if (measureTextWidth(text, scale) <= max_width)
			return text;
		std::string cut = text;
		while (!cut.empty() && measureTextWidth(cut + "...", scale) > max_width)
			cut.pop_back();
		return cut + "...";
	}

	// Greedy word wrap into at most max_lines lines; the last line is cut with "..." if needed.
	std::vector<std::string> wrapText(const std::string& text, float max_width, float scale, std::size_t max_lines)
	{
		std::vector<std::string> lines;
		std::string line;
		std::size_t start = 0;
		while (start < text.size())
		{
			std::size_t end = text.find(' ', start);
			if (end == std::string::npos)
				end = text.size();
			const std::string word = text.substr(start, end - start);
			const std::string candidate = line.empty() ? word : line + " " + word;
			if (!line.empty() && measureTextWidth(candidate, scale) > max_width)
			{
				lines.push_back(line);
				line = word;
			}
			else
				line = candidate;
			start = end + 1;
		}
		if (!line.empty())
			lines.push_back(line);
		if (lines.size() > max_lines)
		{
			lines.resize(max_lines);
			lines.back() += " ...";
		}
		for (std::string& l : lines)
			l = fitText(l, max_width, scale);
		return lines;
	}

	float centeredTextY(const UiRect& rect, float scale)
	{
		return rect.y + (rect.h - glyph_height * scale) * 0.5f;
	}

	// P10: buttons of the title, help and pause screens and of the outcome panel, drawn in
	// the screen pass above the HUD.
	bool isScreenButton(UiButton button)
	{
		switch (button)
		{
		case UiButton::MenuStart: case UiButton::MenuTutorial: case UiButton::MenuHelp: case UiButton::MenuQuit:
		case UiButton::PauseResume: case UiButton::PauseHelp: case UiButton::PauseRestart:
		case UiButton::PauseMainMenu: case UiButton::PauseQuit: case UiButton::HelpBack:
		case UiButton::OutcomeRestart: case UiButton::OutcomeMenu:
		case UiButton::CrewEngineerLess: case UiButton::CrewEngineerMore: case UiButton::CrewMinerLess:
		case UiButton::CrewMinerMore: case UiButton::CrewFarmerLess: case UiButton::CrewFarmerMore:
		case UiButton::CrewLaunch: case UiButton::CrewCancel:
			return true;
		default:
			return false;
		}
	}
}

ColonyUIRenderer::ColonyUIRenderer(const AssetCatalog& assets)
	: assets(&assets)
	, quad_mesh(std::make_unique<Mesh>())
{
}

ColonyUIRenderer::~ColonyUIRenderer() = default;

void ColonyUIRenderer::render(const ColonyUI& ui, const ColonySimulation& simulation, const HudInfo& hud)
{
	Shader* shader = assets->getDebugShader();
	if (!shader || !shader->compiled)
		return;

	const float width = ui.getWidth();
	const float height = ui.getHeight();
	QuadBatch quads;
	std::vector<TextItem> texts;
	// Tutorial highlight: a pulsing yellow frame around a button, tab or build item.
	const float pulse = 2.0f + 1.5f * (0.5f + 0.5f * std::sin(hud.real_time * 6.0f));
	auto outline = [&quads, pulse](const UiRect& rect) {
		quads.add("ui_selection", UiRect{ rect.x - pulse, rect.y - pulse, rect.w + 2.0f * pulse, pulse });
		quads.add("ui_selection", UiRect{ rect.x - pulse, rect.y + rect.h, rect.w + 2.0f * pulse, pulse });
		quads.add("ui_selection", UiRect{ rect.x - pulse, rect.y, pulse, rect.h });
		quads.add("ui_selection", UiRect{ rect.x + rect.w, rect.y, pulse, rect.h });
	};

	// ---- panels -------------------------------------------------------------------
	quads.add("ui_panel", ui.getTopBar());
	quads.add("ui_panel", ui.getResourceBar());
	quads.add("ui_panel", ui.getHelpBar());

	// Top bar: time, speed, door and dev tools; the colony numbers are in the resource bar (P10).
	std::string status = "ARKFALL";
	texts.push_back({ 10.0f, centeredTextY(ui.getTopBar(), text_scale), status, text_accent, text_scale });
	const float status_x = 10.0f + measureTextWidth(status, text_scale) + 14.0f;
	// FPS goes first so fitText never cuts it off on narrow windows ("58/60 fps" when capped).
	std::string line = std::to_string(hud.fps) +
		(hud.max_fps > 0 ? "/" + std::to_string(hud.max_fps) : std::string()) + " fps  |  " +
		formatTime(hud.simulation_seconds) + "  " +
		(hud.paused ? std::string("PAUSED") : "x" + std::to_string(hud.speed_level));
	if (hud.has_door)
		line += std::string("  |  Door ") + (hud.door_open ? "open" : "closed");
	// God Mode (presentation tool) is always announced while on.
	if (simulation.hasGodMode())
		line = "GOD MODE (G)  |  " + line;
	const float status_room = ui.getButtonRect(UiButton::Pause).x - status_x - 8.0f;
	texts.push_back({ status_x, centeredTextY(ui.getTopBar(), text_scale), fitText(line, status_room, text_scale),
		simulation.hasGodMode() ? text_good : hud.paused ? text_bad : text_white, text_scale });

	// Resource bar (plan P10 item 1): the six stored items on the left; on the right power,
	// water, indoor oxygen coverage, living colonists, Ark passengers and the item capacity.
	{
		const Inventory& inventory = simulation.getInventory();
		const UtilitySnapshot& utilities = simulation.getUtilities();
		const UiRect& bar = ui.getResourceBar();
		const float bar_y = centeredTextY(bar, small_text_scale);
		const bool full = inventory.getTotal() >= inventory.getCapacity();
		const bool oxygen_low = !(utilities.oxygen_covered || utilities.indoor_population == 0);
		char power[64], water[64], oxygen[64];
		std::snprintf(power, sizeof(power), "Power %.0f/%.0f%s", utilities.power_demand, utilities.power_generated,
			utilities.powered ? "" : " SHORT");
		std::snprintf(water, sizeof(water), "Water %.2f/%.2f", utilities.waterUsed(), utilities.water_produced);
		std::snprintf(oxygen, sizeof(oxygen), "O2 %d/%d%s", utilities.indoor_population, utilities.oxygen_capacity,
			oxygen_low ? " LOW" : "");
		const struct { std::string text; Vector3 color; } segments[] = {
			{ power, utilities.powered ? text_white : text_bad },
			{ water, text_white },
			{ oxygen, oxygen_low ? text_bad : text_white },
			{ "Colonists " + std::to_string(simulation.countLiving()), text_white },
			{ "Ark " + std::to_string(simulation.getArkPassengers()), text_dim },
			{ "Items " + std::to_string(inventory.getTotal()) + "/" + std::to_string(inventory.getCapacity()) +
				(simulation.usesCargoCapacity() ? " (cargo)" : "") + (full ? " FULL" : ""), full ? text_bad : text_accent } };
		// Right-aligned, from the capacity leftwards.
		float right = width - 10.0f;
		for (auto it = std::rbegin(segments); it != std::rend(segments); ++it)
		{
			right -= measureTextWidth(it->text, small_text_scale);
			texts.push_back({ right, bar_y, it->text, it->color, small_text_scale });
			right -= 16.0f;
		}
		std::string items;
		for (std::size_t i = 0; i < resource_type_count; ++i)
		{
			const ResourceType type = static_cast<ResourceType>(i);
			items += (items.empty() ? "" : "  ") + std::string(BuildingCatalog::resourceLabel(type)) + " " + std::to_string(inventory.get(type));
		}
		texts.push_back({ 10.0f, bar_y, fitText(items, std::max(right - 20.0f, 40.0f), small_text_scale), text_white, small_text_scale });
	}

	// Objectives (plan P10 item 4): the Haven Beacon, the Aurite it costs and the colonists.
	{
		const ObjectiveProgress goal = simulation.objectiveProgress();
		const UiRect& box = ui.getObjectivesRect();
		quads.add("ui_panel", box);
		const float x = box.x + 8.0f;
		const float label_w = std::min(150.0f, box.w * 0.6f);
		const float bar_x = x + label_w;
		const float bar_w = box.x + box.w - 8.0f - bar_x;
		float y = box.y + 6.0f;
		texts.push_back({ x, y, "OBJECTIVES", text_accent, small_text_scale });
		y += 15.0f;
		auto row = [&](const std::string& label, float fraction, bool done) {
			texts.push_back({ x, y, fitText(label, label_w - 6.0f, small_text_scale), done ? text_good : text_white, small_text_scale });
			quads.add("ui_bar_back", UiRect{ bar_x, y, bar_w, 9.0f });
			quads.add("ui_progress", UiRect{ bar_x, y, bar_w * std::clamp(fraction, 0.0f, 1.0f), 9.0f });
			y += 17.0f;
		};
		char percent[32];
		std::snprintf(percent, sizeof(percent), "%d%%", static_cast<int>(std::lround(goal.beacon_fraction * 100.0f)));
		row(goal.beacon_complete ? std::string("Beacon: complete") : goal.beacon_placed ? std::string("Beacon: ") + percent + " built"
			: std::string("Beacon: not built"), goal.beacon_fraction, goal.beacon_complete);
		const float aurite_fraction = goal.beacon_placed ? 1.0f
			: goal.aurite_needed > 0 ? static_cast<float>(goal.aurite) / static_cast<float>(goal.aurite_needed) : 1.0f;
		row(goal.beacon_placed ? "Aurite: paid (" + std::to_string(goal.aurite_needed) + ")"
			: "Aurite " + std::to_string(goal.aurite) + "/" + std::to_string(goal.aurite_needed),
			aurite_fraction, goal.beacon_placed || goal.aurite >= goal.aurite_needed);
		row("Colonists " + std::to_string(goal.living) + "/" + std::to_string(goal.population_needed),
			goal.population_needed > 0 ? static_cast<float>(goal.living) / static_cast<float>(goal.population_needed) : 1.0f,
			goal.living >= goal.population_needed);
	}

	// Tutorial panel (extra): the current step, what to do, its progress and the last step done.
	if (hud.tutorial_active && ui.isTutorialVisible())
	{
		const UiRect& box = ui.getTutorialRect();
		quads.add("ui_panel", box);
		const float x = box.x + 10.0f;
		const float inner = box.w - 20.0f;
		const float bottom = ui.getButtonRect(UiButton::TutorialEnd).y - 4.0f;
		float y = box.y + 7.0f;
		texts.push_back({ x, y, "TUTORIAL  " + std::to_string(hud.tutorial_step + 1) + "/" + std::to_string(hud.tutorial_steps),
			text_accent, small_text_scale });
		y += 15.0f;
		texts.push_back({ x, y, fitText(hud.tutorial_title, inner, text_scale), text_white, text_scale });
		y += glyph_height * text_scale + 8.0f;
		const std::size_t room = static_cast<std::size_t>(std::max(0.0f, (bottom - y - (hud.tutorial_progress.empty() ? 0.0f : 15.0f) -
			(hud.tutorial_done.empty() ? 0.0f : 15.0f)) / 13.0f));
		for (const std::string& text_line : wrapText(hud.tutorial_text, inner, small_text_scale, std::max<std::size_t>(room, 1)))
		{
			if (y + 12.0f > bottom)
				break;
			texts.push_back({ x, y, text_line, text_white, small_text_scale });
			y += 13.0f;
		}
		if (!hud.tutorial_progress.empty() && y + 12.0f <= bottom)
		{
			y += 2.0f;
			texts.push_back({ x, y, fitText(hud.tutorial_progress, inner, small_text_scale), text_accent, small_text_scale });
			y += 13.0f;
		}
		if (!hud.tutorial_done.empty() && y + 12.0f <= bottom)
		{
			y += 2.0f;
			texts.push_back({ x, y, fitText("Done: " + hud.tutorial_done, inner, small_text_scale), text_good, small_text_scale });
		}
		// Point at what to use next: the Build button while the build panel is closed.
		if (hud.tutorial_highlight_build || (hud.tutorial_has_building && !ui.isBuildMode()))
			outline(ui.getButtonRect(UiButton::Build));
	}

	const ColonistRecord* selected_colonist = simulation.findColonist(ui.getSelectedColonist());
	const BuildingRecord* selected_building_record = simulation.findBuilding(ui.getSelectedBuilding());

	// Buttons.
	for (int i = 0; i < static_cast<int>(UiButton::Count); ++i)
	{
		const UiButton button = static_cast<UiButton>(i);
		if (!ui.isButtonVisible(button) || isScreenButton(button))
			continue;
		const bool active = (button == UiButton::Pause && hud.paused) ||
			(button == UiButton::ToggleBuilding && selected_building_record && !selected_building_record->enabled) ||
			(button == UiButton::Build && ui.isBuildMode()) ||
			(button == UiButton::Overlay && hud.debug_overlay);
		const bool hot = ui.getHoveredButton() == button || ui.getPressedButton() == button;
		const UiRect& rect = ui.getButtonRect(button);
		if (button != UiButton::ClosePopup)
			quads.add(active ? "ui_button_active" : hot ? "ui_button_hover" : "ui_button", rect);
		std::string label = button == UiButton::Pause && hud.paused ? "Resume" : ColonyUI::buttonLabel(button);
		if (button == UiButton::ToggleBuilding && selected_building_record && !selected_building_record->enabled)
			label = "Switch on";
		// P09: the batch the call would bring is visible before activation (plan P09).
		if (button == UiButton::CallRocket && simulation.nextRocketBatch() > 0)
			label = "Call rocket (L): " + std::to_string(simulation.nextRocketBatch()) + " colonists";
		else if (button == UiButton::CallRocket)
			label = "No passengers left";
		const float label_width = measureTextWidth(label, text_scale);
		texts.push_back({ rect.x + (rect.w - label_width) * 0.5f, centeredTextY(rect, text_scale), label,
			hot ? text_accent : text_white, text_scale });
	}

	// Help line.
	const std::string help = ui.isBuildMode()
		? std::string(simulation.hasGodMode() ? "GOD MODE: free and instant  " : "") +
		  "Click: place  Drag: corridor from the base  R: rotate / corridor direction  Shift+R: corridor side  Right-click/Esc: cancel  "
		  "Blueprints are paid at placement and cannot be cancelled"
		: simulation.hasGodMode()
		? "GOD MODE: building is free and instant  H: add colonists up to the victory population  V: instant victory  G: God Mode off"
		: "WASD pan  Q/E or middle-drag rotate  Wheel zoom  Click colonist/building  B build  "
		  "L call rocket (Landing Pad)  Space/-/+ speed  Esc cancel / menu  F3 debug  G God Mode";
	texts.push_back({ 8.0f, centeredTextY(ui.getHelpBar(), small_text_scale),
		fitText(help, width - 16.0f, small_text_scale), text_dim, small_text_scale });

	// ---- colonist / building popup --------------------------------------------------
	if (ui.isPopupVisible())
	{
		const UiRect& popup = ui.getPopupRect();
		quads.add("ui_panel", popup);
		float y = popup.y + 10.0f;
		const float x = popup.x + 12.0f;
		const float inner = popup.w - 24.0f;
		const float line_room = inner - 26.0f; // keep clear of the close button on the title line
		const BuildingRecord* building = simulation.findBuilding(ui.getSelectedBuilding());
		if (selected_colonist)
		{
			const ColonistRecord* colonist = selected_colonist;
			texts.push_back({ x, y, fitText(colonist->name + "  #" + std::to_string(colonist->id), line_room, text_scale), text_accent, text_scale });
			y += 22.0f;
			texts.push_back({ x, y, std::string("Job: ") + ColonyUI::jobName(colonist->job), text_white, text_scale });
			y += 18.0f;
			texts.push_back({ x, y, std::string("State: ") + ColonyUI::stateName(colonist->state), text_white, text_scale });
			y += 18.0f;
			// Current task / why it is idle (P05), wrapped so the reason is never cut off.
			// P06: an urgent need without a service is shown even while the colonist works.
			std::string task = colonist->status;
			if (!colonist->need_alert.empty() && task.find(colonist->need_alert) == std::string::npos)
				task = colonist->need_alert + "; " + task;
			for (const std::string& line : wrapText("Task: " + task, inner, small_text_scale, 2))
			{
				texts.push_back({ x, y, line, text_dim, small_text_scale });
				y += 13.0f;
			}
			y += 3.0f;
			const NavigationGrid& grid = simulation.getGrid();
			const Cell cell = colonist->last_cell;
			// P05B: a colonist inside a dome is hidden in the world; say where it is.
			const std::string where = colonist->current_dome != INVALID_BUILDING
				? "Inside " + simulation.describeBuilding(colonist->current_dome)
				: std::string(grid.getZone(cell) == Zone::Inside ? "In the base" : "Outside");
			texts.push_back({ x, y, fitText(where + "  -  cell (" + std::to_string(cell.x) + ", " + std::to_string(cell.z) + ")",
				inner, small_text_scale), colonist->current_dome != INVALID_BUILDING ? text_accent : text_dim, small_text_scale });
			y += 22.0f;

			const struct { const char* label; float value; const char* material; } needs[] = {
				{ "Hunger", colonist->needs.hunger, "ui_need_hunger" },
				{ "Thirst", colonist->needs.thirst, "ui_need_thirst" },
				{ "Oxygen", colonist->needs.oxygen, "ui_need_oxygen" } };
			const float bar_x = x + 70.0f;
			const float bar_w = inner - 70.0f - 40.0f;
			for (const auto& need : needs)
			{
				texts.push_back({ x, y + 1.0f, need.label, text_white, text_scale });
				const UiRect back{ bar_x, y, bar_w, 12.0f };
				quads.add("ui_bar_back", back);
				const float fill = std::clamp(need.value / 100.0f, 0.0f, 1.0f);
				quads.add(need.material, UiRect{ bar_x, y, bar_w * fill, 12.0f });
				char value[16];
				std::snprintf(value, sizeof(value), "%d", static_cast<int>(std::lround(need.value)));
				texts.push_back({ bar_x + bar_w + 8.0f, y + 1.0f, value, need.value <= 20.0f ? text_bad : text_white, text_scale });
				y += 22.0f;
			}
		}
		else if (building)
		{
			const BuildingDefinition* def = simulation.findDefinition(building->type);
			const std::string label = def ? def->label : std::string("Building");
			const float title_room = ui.isButtonVisible(UiButton::ToggleBuilding)
				? ui.getButtonRect(UiButton::ToggleBuilding).x - x - 6.0f : line_room;
			texts.push_back({ x, y, fitText(label + "  #" + std::to_string(building->id), title_room, text_scale), text_accent, text_scale });
			y += 22.0f;
			const std::string where = std::to_string(building->width) + "x" + std::to_string(building->height) + " at (" +
				std::to_string(building->origin.x) + ", " + std::to_string(building->origin.z) + "), " +
				std::to_string(building->quarter_turns * 90) + " deg";
			texts.push_back({ x, y, fitText(std::string(building->isComplete() ? "Complete" : "Blueprint") + ", " + where, inner, small_text_scale),
				text_dim, small_text_scale });
			y += 20.0f;

			if (def && !building->isComplete())
			{
				// P07 blueprint: who builds it and how far it is.
				texts.push_back({ x, y, std::string("Construction: 1 ") + ColonyUI::jobName(def->construction_role), text_white, text_scale });
				y += 18.0f;
				for (const std::string& line : wrapText(building->status_text, inner, small_text_scale, 2))
				{
					texts.push_back({ x, y, line, text_accent, small_text_scale });
					y += 13.0f;
				}
				y += 5.0f;
				const float bar_w = inner - 60.0f;
				const float fraction = def->construction_seconds > 0.0f
					? std::clamp(building->construction_progress / def->construction_seconds, 0.0f, 1.0f) : 0.0f;
				quads.add("ui_bar_back", UiRect{ x, y, bar_w, 10.0f });
				quads.add("ui_progress", UiRect{ x, y, bar_w * fraction, 10.0f });
				char percent[16];
				std::snprintf(percent, sizeof(percent), "%d%%", static_cast<int>(std::lround(fraction * 100.0f)));
				texts.push_back({ x + bar_w + 8.0f, y, percent, text_white, small_text_scale });
				y += 20.0f;
				for (const std::string& line : wrapText("Paid at placement. Blueprints cannot be cancelled or refunded in this version.",
						inner, small_text_scale, 3))
				{
					texts.push_back({ x, y, line, text_dim, small_text_scale });
					y += 13.0f;
				}
			}
			else if (def && def->has_operation)
			{
				const int present = simulation.countPresentWorkers(*building);
				const int reserved = simulation.countReservedWorkers(*building);
				texts.push_back({ x, y, std::to_string(building->slots.size()) + " " + ColonyUI::jobName(def->operation_role) +
					" slot" + (building->slots.size() == 1 ? "" : "s") + ":", text_white, text_scale });
				y += 16.0f;
				texts.push_back({ x, y, std::to_string(present) + " present, " + std::to_string(reserved) + " reserved",
					present > 0 ? text_good : text_white, small_text_scale });
				y += 15.0f;
				// Demand-based work: how many workers the plan wants here and why.
				if (simulation.getWorkRules().enabled && building->isComplete())
				{
					texts.push_back({ x, y, fitText("Target: " + std::to_string(building->work_target) + " worker" +
						(building->work_target == 1 ? "" : "s") + (building->work_note.empty() ? std::string() : " (" + building->work_note + ")"),
						inner, small_text_scale), text_accent, small_text_scale });
					y += 15.0f;
				}
				// Workers present are inside the building and listed at the bottom (clickable);
				// here only the ones still on their way.
				std::string on_the_way;
				for (ColonistId id : building->slots)
				{
					const ColonistRecord* owner = simulation.findColonist(id);
					if (owner && owner->current_dome != building->id)
						on_the_way += (on_the_way.empty() ? "" : ", ") + owner->name;
				}
				if (!on_the_way.empty())
				{
					texts.push_back({ x, y, fitText("  on the way: " + on_the_way, inner, small_text_scale), text_white, small_text_scale });
					y += 14.0f;
				}
				y += 4.0f;
			}
			else
			{
				texts.push_back({ x, y, "No operating workers", text_dim, text_scale });
				y += 18.0f;
			}

			const bool running = building->status == BuildingStatus::Running || building->status == BuildingStatus::Idle;
			for (const std::string& line : building->isComplete() ? wrapText("Status: " + building->status_text, inner, text_scale, 2)
				: std::vector<std::string>())
			{
				texts.push_back({ x, y, line, running ? text_good : text_bad, text_scale });
				y += 16.0f;
			}
			y += 4.0f;
			if (def && def->recipe && building->isComplete())
			{
				const RecipeDefinition& recipe = *def->recipe;
				auto list = [](const ResourceAmounts& amounts) {
					std::string out;
					for (std::size_t i = 0; i < resource_type_count; ++i)
					{
						const ResourceType type = static_cast<ResourceType>(i);
						if (amounts[type] > 0)
							out += (out.empty() ? "" : " + ") + std::to_string(amounts[type]) + " " + BuildingCatalog::resourceLabel(type);
					}
					return out.empty() ? std::string("nothing") : out;
				};
				char seconds[16];
				std::snprintf(seconds, sizeof(seconds), "%.0f", recipe.seconds);
				const std::string inputs = recipe.inputs.empty() ? std::string() : list(recipe.inputs) + " -> ";
				for (const std::string& line : wrapText("Recipe: " + inputs + list(recipe.outputs) + " every " + seconds + " s" +
						(recipe.per_present_worker ? " per present worker" : ""), inner, small_text_scale, 2))
				{
					texts.push_back({ x, y, line, text_dim, small_text_scale });
					y += 13.0f;
				}
				y += 5.0f;
				const float bar_w = inner - 60.0f;
				quads.add("ui_bar_back", UiRect{ x, y, bar_w, 10.0f });
				quads.add("ui_progress", UiRect{ x, y, bar_w * std::clamp(building->production_progress / recipe.seconds, 0.0f, 1.0f), 10.0f });
				texts.push_back({ x + bar_w + 8.0f, y, std::to_string(building->cycles_completed) + " made", text_white, small_text_scale });
				y += 18.0f;
			}
			if (building->type == BuildingType::LandingPad && building->isComplete())
			{
				// P09: the Ark and what the next call brings, before the player activates it.
				const int batch = simulation.nextRocketBatch();
				texts.push_back({ x, y, "Ark: " + std::to_string(simulation.getArkPassengers()) + " passengers aboard", text_white, text_scale });
				y += 16.0f;
				const std::string next = batch > 0
					? "Next rocket: " + std::to_string(batch) + " colonists, arriving as " +
						ColonyUI::jobName(simulation.getScenario().arrival_default_job) + "s around the pad"
					: std::string("Every passenger has landed");
				for (const std::string& line : wrapText(next, inner, small_text_scale, 2))
				{
					texts.push_back({ x, y, line, text_dim, small_text_scale });
					y += 13.0f;
				}
				const std::string problem = simulation.rocketCallProblem(*building);
				if (!problem.empty())
					for (const std::string& line : wrapText("Cannot call: " + problem, inner, small_text_scale, 2))
					{
						texts.push_back({ x, y, line, text_bad, small_text_scale });
						y += 13.0f;
					}
			}
			if (def && def->storage_capacity > 0 && building->isComplete())
			{
				for (const std::string& line : wrapText("Adds " + std::to_string(def->storage_capacity) +
						" item capacity; colonists eat and drink at its entrances", inner, small_text_scale, 2))
				{
					texts.push_back({ x, y, line, text_dim, small_text_scale });
					y += 13.0f;
				}
				// P08 storage occupancy: the shared capacity of every Storage and what fills it.
				const Inventory& inventory = simulation.getInventory();
				const int storages = simulation.countStorages();
				const bool full = inventory.getTotal() >= inventory.getCapacity();
				y += 3.0f;
				texts.push_back({ x, y, fitText("Colony storage: " + std::to_string(inventory.getTotal()) + "/" +
					std::to_string(inventory.getCapacity()) + " items (cargo hold + " + std::to_string(storages) +
					(storages == 1 ? " Storage)" : " Storages)"), inner, small_text_scale), full ? text_bad : text_white, small_text_scale });
				y += 14.0f;
				const float bar_w = inner - 60.0f;
				const float fraction = inventory.getCapacity() > 0
					? std::clamp(static_cast<float>(inventory.getTotal()) / static_cast<float>(inventory.getCapacity()), 0.0f, 1.0f) : 1.0f;
				quads.add("ui_bar_back", UiRect{ x, y, bar_w, 8.0f });
				quads.add("ui_progress", UiRect{ x, y, bar_w * fraction, 8.0f });
				y += 12.0f;
				std::string contents;
				for (std::size_t i = 0; i < resource_type_count; ++i)
				{
					const ResourceType type = static_cast<ResourceType>(i);
					if (inventory.get(type) > 0)
						contents += (contents.empty() ? "" : ", ") + std::to_string(inventory.get(type)) + " " + BuildingCatalog::resourceLabel(type);
				}
				for (const std::string& line : wrapText(contents.empty() ? std::string("empty") : contents, inner, small_text_scale, 2))
				{
					texts.push_back({ x, y, line, text_dim, small_text_scale });
					y += 13.0f;
				}
			}

			// Who is inside (hidden in the world): a dome's occupants (P05B) or the workers of
			// an exterior building (P06); each row opens that colonist.
			if (def && (def->isDome() || def->has_operation) && building->isComplete())
			{
				const std::vector<ColonistId>& inside = ui.getOccupants();
				const UiRect first_row = ui.getOccupantRowRect(0);
				texts.push_back({ x, first_row.y - 16.0f, "Inside (" + std::to_string(inside.size()) + "):", text_white, text_scale });
				if (inside.empty())
					texts.push_back({ x, first_row.y + 2.0f, "nobody", text_dim, small_text_scale });
				for (int row = 0; row < ui.getVisibleOccupantRows(); ++row)
				{
					const ColonistRecord* occupant = simulation.findColonist(inside[static_cast<std::size_t>(row)]);
					if (!occupant)
						continue;
					const UiRect rect = ui.getOccupantRowRect(row);
					const bool hot = ui.getHoveredOccupantRow() == row;
					if (hot)
						quads.add("ui_button_hover", rect);
					std::string text = occupant->name + " (" + ColonyUI::jobName(occupant->job) + ") - " + ColonyUI::stateName(occupant->state);
					if (row == ColonyUI::max_occupant_rows - 1 && inside.size() > static_cast<std::size_t>(ColonyUI::max_occupant_rows))
						text += "  +" + std::to_string(inside.size() - ColonyUI::max_occupant_rows) + " more";
					texts.push_back({ rect.x + 4.0f, rect.y + 2.0f, fitText(text, rect.w - 8.0f, small_text_scale),
						hot ? text_accent : text_white, small_text_scale });
				}
			}
		}
		else if (ui.getSelectedDeposit() >= 0 &&
			static_cast<std::size_t>(ui.getSelectedDeposit()) < simulation.getScenario().deposits.size())
		{
			// Resource deposit: what it gives, who mines it, and where the ore goes.
			const std::size_t index = static_cast<std::size_t>(ui.getSelectedDeposit());
			const DepositDefinition& deposit = simulation.getScenario().deposits[index];
			const ResourceType ore = ColonySimulation::depositOre(deposit.type);
			const std::string ore_name = BuildingCatalog::resourceLabel(ore);
			texts.push_back({ x, y, fitText(ColonySimulation::depositLabel(deposit.type), line_room, text_scale), text_accent, text_scale });
			y += 22.0f;
			texts.push_back({ x, y, "Resource deposit, " + std::to_string(DepositDefinition::deposit_size) + "x" +
				std::to_string(DepositDefinition::deposit_size) + " at (" + std::to_string(deposit.cell.x) + ", " +
				std::to_string(deposit.cell.z) + ")", text_dim, small_text_scale });
			y += 18.0f;
			texts.push_back({ x, y, "Gives: " + ore_name, text_white, text_scale });
			y += 16.0f;
			texts.push_back({ x, y, "Never runs out", text_dim, small_text_scale });
			y += 20.0f;

			// The mine type that extracts it (from buildings.json).
			const BuildingDefinition* mine_def = nullptr;
			for (const BuildingDefinition& def : simulation.getDefinitions().buildings.getDefinitions())
				if (def.required_deposit && *def.required_deposit == deposit.type)
					mine_def = &def;
			const BuildingRecord* mine = simulation.mineOnDeposit(index);
			if (!mine)
			{
				texts.push_back({ x, y, "Free: no mine yet", text_good, text_scale });
				y += 18.0f;
				if (mine_def)
					for (const std::string& line : wrapText(std::string(mine_def->label.find_first_of("AEIOU") == 0 ? "Build an " : "Build a ") + mine_def->label + " (" + std::to_string(mine_def->footprint_width) +
							"x" + std::to_string(mine_def->footprint_height) + ", Exterior tab) over the whole deposit to extract " + ore_name + ".",
							inner, small_text_scale, 3))
					{
						texts.push_back({ x, y, line, text_dim, small_text_scale });
						y += 13.0f;
					}
			}
			else
			{
				const BuildingDefinition* def = simulation.findDefinition(mine->type);
				const std::string mine_name = (def ? def->label : std::string("Mine")) + " #" + std::to_string(mine->id);
				if (!mine->isComplete())
				{
					texts.push_back({ x, y, fitText(mine_name + " under construction", inner, text_scale), text_accent, text_scale });
					y += 18.0f;
					if (def && def->construction_seconds > 0.0f)
					{
						char percent[32];
						std::snprintf(percent, sizeof(percent), "%d%% built",
							static_cast<int>(std::lround(std::clamp(mine->construction_progress / def->construction_seconds, 0.0f, 1.0f) * 100.0f)));
						texts.push_back({ x, y, percent, text_dim, small_text_scale });
						y += 14.0f;
					}
				}
				else
				{
					texts.push_back({ x, y, fitText("Mined by " + mine_name, inner, text_scale), text_good, text_scale });
					y += 18.0f;
					if (def)
					{
						texts.push_back({ x, y, std::to_string(simulation.countPresentWorkers(*mine)) + " of " +
							std::to_string(mine->slots.size()) + " " + ColonyUI::jobName(def->operation_role) + "s at work",
							text_white, small_text_scale });
						y += 14.0f;
					}
					for (const std::string& line : wrapText("Mine: " + mine->status_text, inner, small_text_scale, 2))
					{
						texts.push_back({ x, y, line, mine->operational ? text_dim : text_bad, small_text_scale });
						y += 13.0f;
					}
				}
			}
			y += 6.0f;
			if (mine_def && mine_def->recipe)
			{
				char rate[96];
				std::snprintf(rate, sizeof(rate), "Mining rate: %d %s every %.0f s per Miner at work",
					mine_def->recipe->outputs[ore], ore_name.c_str(), mine_def->recipe->seconds);
				for (const std::string& line : wrapText(rate, inner, small_text_scale, 2))
				{
					texts.push_back({ x, y, line, text_dim, small_text_scale });
					y += 13.0f;
				}
			}
			// Where the ore goes next: the buildings whose recipe takes it.
			for (const BuildingDefinition& def : simulation.getDefinitions().buildings.getDefinitions())
			{
				if (!def.recipe || def.recipe->inputs[ore] <= 0)
					continue;
				std::string outputs;
				for (std::size_t i = 0; i < resource_type_count; ++i)
				{
					const ResourceType type = static_cast<ResourceType>(i);
					if (def.recipe->outputs[type] > 0)
						outputs += (outputs.empty() ? "" : " + ") + std::string(BuildingCatalog::resourceLabel(type));
				}
				for (const std::string& line : wrapText("Used by the " + def.label + " to make " + outputs + ".", inner, small_text_scale, 2))
				{
					texts.push_back({ x, y, line, text_dim, small_text_scale });
					y += 13.0f;
				}
			}
		}
	}

	// ---- build mode panel (P07) ------------------------------------------------------
	if (ui.isBuildMode())
	{
		const UiRect& panel = ui.getBuildPanelRect();
		quads.add("ui_panel", panel);
		for (int tab = 0; tab < ColonyUI::build_tab_count; ++tab)
		{
			const UiRect rect = ui.getBuildTabRect(tab);
			const bool active = ui.getBuildTab() == tab;
			const bool hot = ui.getHoveredBuildTab() == tab;
			quads.add(active ? "ui_button_active" : hot ? "ui_button_hover" : "ui_button", rect);
			if (hud.tutorial_active && hud.tutorial_has_building && !active)
				for (const BuildMenuItem& item : ui.getBuildMenu())
					if (item.type == hud.tutorial_building && item.tab == tab)
						outline(rect);
			const std::string label = ColonyUI::buildTabLabel(tab);
			texts.push_back({ rect.x + (rect.w - measureTextWidth(label, text_scale)) * 0.5f, centeredTextY(rect, text_scale), label,
				hot ? text_accent : text_white, text_scale });
		}
		const UiRect last_tab = ui.getBuildTabRect(ColonyUI::build_tab_count - 1);
		const char* rotations[] = { "0", "90", "180", "270" };
		const BuildMenuItem* selected = ui.getSelectedBuildItem();
		const BuildingDefinition* selected_def = selected ? simulation.findDefinition(selected->type) : nullptr;
		std::string title = "BUILD";
		if (selected_def)
		{
			title += "  " + selected_def->label + "  -  ";
			if (selected_def->placement == PlacementKind::Corridor)
				title += std::string("drag a 2-cell strip, ") + (ui.isCorridorAlongX() ? "horizontal" : "vertical") +
					" (R)  -  second lane " + (ui.getCorridorSide() > 0 ? "+" : "-") + " (Shift+R)";
			else
				title += std::string("R rotate (") + rotations[ui.getGhostQuarterTurns()] + " deg)";
		}
		const float title_x = last_tab.x + last_tab.w + 12.0f;
		texts.push_back({ title_x, centeredTextY(last_tab, text_scale), fitText(title, panel.x + panel.w - 12.0f - title_x, text_scale),
			text_accent, text_scale });

		const std::vector<BuildMenuItem>& items = ui.getBuildMenu();
		const std::vector<int> visible = ui.getVisibleBuildItems();
		for (std::size_t slot = 0; slot < visible.size(); ++slot)
		{
			const int index = visible[slot];
			const BuildMenuItem& item = items[static_cast<std::size_t>(index)];
			const UiRect rect = ui.getBuildItemRect(static_cast<int>(slot));
			const bool active = ui.getSelectedBuildIndex() == index;
			const bool hot = ui.getHoveredBuildItem() == index;
			quads.add(active ? "ui_button_active" : hot ? "ui_button_hover" : "ui_button", rect);
			const BuildingDefinition* def = simulation.findDefinition(item.type);
			const bool affordable = def && (simulation.isBuildingFree() || simulation.getInventory().has(def->cost));
			if (hud.tutorial_active && hud.tutorial_has_building && item.type == hud.tutorial_building)
				outline(rect);
			texts.push_back({ rect.x + 5.0f, rect.y + 6.0f, fitText(item.label, rect.w - 10.0f, small_text_scale),
				hot ? text_accent : text_white, small_text_scale });
			texts.push_back({ rect.x + 5.0f, rect.y + 23.0f, fitText(item.cost, rect.w - 10.0f, small_text_scale),
				affordable ? text_dim : text_bad, small_text_scale });
		}

		std::string ghost = selected ? "Point at the ground" : "Select a building";
		Vector3 ghost_color = text_dim;
		if (hud.ghost_visible)
		{
			ghost = "(" + std::to_string(hud.ghost_cell.x) + ", " + std::to_string(hud.ghost_cell.z) + ") " +
				(hud.ghost_inside ? "inside" : "outside") + ": " + hud.ghost_status;
			ghost_color = hud.ghost_valid ? text_good : text_bad;
		}
		const UiRect first_item = ui.getBuildItemRect(0);
		texts.push_back({ panel.x + 12.0f, first_item.y + first_item.h + 8.0f, fitText(ghost, panel.w - 24.0f, small_text_scale),
			ghost_color, small_text_scale });
	}

	// ---- toast message and debug lines --------------------------------------------
	if (ui.hasMessage())
	{
		const float message_width = std::min(measureTextWidth(ui.getMessage(), text_scale), width - 40.0f);
		// Below the top bar and the resource bar, with a gap, so it never mixes with them.
		const UiRect box{ (width - message_width) * 0.5f - 10.0f,
			ColonyUI::top_bar_height + ColonyUI::resource_bar_height + 24.0f, message_width + 20.0f, 24.0f };
		quads.add("ui_panel", box);
		texts.push_back({ box.x + 10.0f, centeredTextY(box, text_scale), fitText(ui.getMessage(), message_width, text_scale),
			text_white, text_scale });
	}
	if (hud.debug_overlay)
	{
		const float y = height - ColonyUI::help_bar_height - 20.0f;
		texts.push_back({ 8.0f, y, fitText(hud.gpu_stats, width - 16.0f, small_text_scale), text_white, small_text_scale });
		texts.push_back({ 8.0f, y - 16.0f, fitText("Nav revision " + std::to_string(hud.navigation_revision) +
			"  |  Views drawn " + std::to_string(hud.drawn_views) + ", culled " + std::to_string(hud.culled_views) +
			"  |  Debug build: F4 obstacle  F6 clear  F7 door  |  F8 edge scroll: " + (hud.edge_scroll ? "on" : "off"),
			width - 16.0f, small_text_scale), text_dim, small_text_scale });
	}

	// ---- draw ------------------------------------------------------------------------
	// Two passes (plan P10): the HUD, then the screens above it (outcome panel, pause menu,
	// title, help). Each pass draws all its quads, then all its text; drawText changes the
	// depth and culling state, so the quad state is set again at the start of every pass.
	Matrix44 projection;
	projection.ortho(0.0f, width, height, 0.0f, -1.0f, 1.0f);
	auto flush = [&](QuadBatch& batch, const std::vector<TextItem>& items) {
		glDisable(GL_DEPTH_TEST);
		glDisable(GL_CULL_FACE);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		shader->enable();
		shader->setUniform("u_viewprojection", projection);
		shader->setUniform("u_model", Matrix44());
		for (const std::string& material_id : batch.order)
		{
			const SemanticMaterial* material = assets->findMaterial(material_id);
			shader->setUniform("u_color", material ? material->tint : Vector4(1.0f, 0.0f, 1.0f, 1.0f));
			quad_mesh->vertices = batch.groups[material_id];
			quad_mesh->render(GL_TRIANGLES);
		}
		shader->disable();
		glDisable(GL_BLEND);
		for (const TextItem& item : items)
			drawText(item.x, item.y, item.text, item.color, item.scale);
	};
	// The HUD is hidden behind the title and help screens (the world is still drawn).
	if (ui.getScreen() == UiScreen::Playing)
		flush(quads, texts);

	// ---- P10 screens -------------------------------------------------------------------
	QuadBatch screen_quads;
	std::vector<TextItem> screen_texts;
	const UiRect whole{ 0.0f, 0.0f, width, height };
	auto addButton = [&](UiButton button) {
		if (!ui.isButtonVisible(button))
			return;
		const UiRect& rect = ui.getButtonRect(button);
		const bool hot = ui.getHoveredButton() == button || ui.getPressedButton() == button;
		screen_quads.add(hot ? "ui_button_hover" : "ui_button", rect);
		const std::string label = ColonyUI::buttonLabel(button);
		screen_texts.push_back({ rect.x + (rect.w - measureTextWidth(label, text_scale)) * 0.5f, centeredTextY(rect, text_scale), label,
			hot ? text_accent : text_white, text_scale });
	};
	auto centered = [&](const UiRect& panel, const std::string& text, float y, float scale, const Vector3& color) {
		const std::string shown = fitText(text, panel.w - 24.0f, scale);
		screen_texts.push_back({ panel.x + (panel.w - measureTextWidth(shown, scale)) * 0.5f, y, shown, color, scale });
	};

	// Crew panel: the roles of the next rocket batch. Each role changes on its own; the
	// total line turns green when the roles add up to the batch (Launch needs that).
	// A [-] at 0 or a [+] at the batch size is drawn dimmed.
	if (ui.isCrewPanelOpen())
	{
		const UiRect& panel = ui.getCrewPanelRect();
		const RocketCrew& crew = ui.getRocketCrew();
		screen_quads.add("ui_panel", panel);
		centered(panel, "ROCKET CREW", panel.y + 12.0f, 2.0f, text_accent);
		const int batch = ui.getCrewBatch();
		centered(panel, std::to_string(batch) + " colonists aboard: choose their roles (fixed for life)",
			panel.y + 40.0f, small_text_scale, text_dim);
		const char* hints[] = { "builds, runs the Aurite Processor", "mines and processes ore", "grows vegetables" };
		for (int row = 0; row < 3; ++row)
		{
			const Job job = RocketCrew::jobs[row];
			const UiRect& less = ui.getButtonRect(ColonyUI::crewButton(job, false));
			const UiRect& more = ui.getButtonRect(ColonyUI::crewButton(job, true));
			screen_texts.push_back({ panel.x + 16.0f, less.y + 1.0f, ColonyUI::jobName(job), text_white, text_scale });
			screen_texts.push_back({ panel.x + 16.0f, less.y + 15.0f, fitText(hints[row], less.x - panel.x - 24.0f, small_text_scale),
				text_dim, small_text_scale });
			const std::string count = std::to_string(crew.count(job));
			const float count_scale = 2.0f;
			screen_texts.push_back({ less.x + less.w + (more.x - less.x - less.w - measureTextWidth(count, count_scale)) * 0.5f,
				centeredTextY(less, count_scale), count, text_accent, count_scale });
			const bool can_less = crew.count(job) > 0;
			const bool can_more = crew.count(job) < batch;
			for (const auto& [button, enabled] : { std::pair{ ColonyUI::crewButton(job, false), can_less },
					std::pair{ ColonyUI::crewButton(job, true), can_more } })
			{
				const UiRect& rect = ui.getButtonRect(button);
				const bool hot = enabled && (ui.getHoveredButton() == button || ui.getPressedButton() == button);
				screen_quads.add(hot ? "ui_button_hover" : "ui_button", rect);
				const std::string label = ColonyUI::buttonLabel(button);
				screen_texts.push_back({ rect.x + (rect.w - measureTextWidth(label, count_scale)) * 0.5f, centeredTextY(rect, count_scale),
					label, !enabled ? text_dim : hot ? text_accent : text_white, count_scale });
			}
		}
		const bool complete = ui.isCrewComplete();
		const UiRect& launch = ui.getButtonRect(UiButton::CrewLaunch);
		centered(panel, "Total: " + std::to_string(crew.total()) + " / " + std::to_string(batch) +
			(complete ? "" : "  (must be " + std::to_string(batch) + ")"), launch.y - 24.0f, text_scale, complete ? text_good : text_bad);
		addButton(UiButton::CrewLaunch);
		addButton(UiButton::CrewCancel);
	}

	// Outcome panel (P09) with Restart and Main menu (P10). Hidden while the pause menu is open.
	if (ui.isOutcomeVisible() && !ui.isPauseMenuOpen())
	{
		const UiRect& panel = ui.getOutcomePanelRect();
		const bool victory = simulation.getOutcome() == Outcome::Victory;
		screen_quads.add("ui_panel", panel);
		const float title_scale = 4.0f;
		centered(panel, victory ? "VICTORY" : "DEFEAT", panel.y + 14.0f, title_scale, victory ? text_good : text_bad);
		float y = panel.y + 14.0f + glyph_height * title_scale + 14.0f;
		std::string detail = simulation.getOutcomeDetail();
		if (!detail.empty())
			detail[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(detail[0])));
		for (const std::string& line : wrapText(detail + ".", panel.w - 32.0f, text_scale, 2))
		{
			screen_texts.push_back({ panel.x + 16.0f, y, line, text_white, text_scale });
			y += 18.0f;
		}
		screen_texts.push_back({ panel.x + 16.0f, y, fitText("Time " + formatTime(simulation.getOutcomeTime()) + "  |  Living colonists " +
			std::to_string(simulation.countLiving()) + "  |  Ark " + std::to_string(simulation.getArkPassengers()) +
			"  |  Haven Beacon " + (simulation.hasCompleteBeacon() ? "complete" : "not built"), panel.w - 32.0f, small_text_scale),
			text_dim, small_text_scale });
		y += 16.0f;
		screen_texts.push_back({ panel.x + 16.0f, y, fitText("The colony is frozen; you can still look around.",
			panel.w - 32.0f, small_text_scale), text_dim, small_text_scale });
		addButton(UiButton::OutcomeRestart);
		addButton(UiButton::OutcomeMenu);
	}

	// In-game pause menu (Escape with nothing to cancel).
	if (ui.isPauseMenuOpen())
	{
		const UiRect& panel = ui.getMenuPanelRect();
		screen_quads.add("ui_dim", whole);
		screen_quads.add("ui_panel", panel);
		centered(panel, "PAUSED", panel.y + 18.0f, 3.0f, text_accent);
		for (UiButton button : { UiButton::PauseResume, UiButton::PauseHelp, UiButton::PauseRestart, UiButton::PauseMainMenu, UiButton::PauseQuit })
			addButton(button);
		centered(panel, "Esc: resume", panel.y + panel.h - 22.0f, small_text_scale, text_dim);
	}

	// Title screen: the starting map is drawn behind it.
	if (ui.getScreen() == UiScreen::Title)
	{
		const UiRect& panel = ui.getMenuPanelRect();
		screen_quads.add("ui_dim", whole);
		screen_quads.add("ui_panel", panel);
		centered(panel, "ARKFALL", panel.y + 26.0f, 5.0f, text_accent);
		centered(panel, "Bring the Meridian's colonists down to Tharsa.", panel.y + 82.0f, small_text_scale, text_white);
		centered(panel, "Build the Haven Beacon and keep 100 alive.", panel.y + 98.0f, small_text_scale, text_white);
		for (UiButton button : { UiButton::MenuStart, UiButton::MenuTutorial, UiButton::MenuHelp, UiButton::MenuQuit })
			addButton(button);
		centered(panel, "Enter: start  |  New here? Try the Tutorial", panel.y + panel.h - 22.0f, small_text_scale, text_dim);
	}

	// Help screen: the goal, how the colony works and the controls.
	if (ui.getScreen() == UiScreen::Help)
	{
		const UiRect& panel = ui.getHelpPanelRect();
		screen_quads.add("ui_dim", whole);
		screen_quads.add("ui_panel", panel);
		centered(panel, "HOW TO PLAY", panel.y + 16.0f, 3.0f, text_accent);
		const char* paragraphs[] = {
			"Goal: build the Haven Beacon (300 Aurite) and have 100 living colonists at the same time. You lose when everyone is dead.",
			"Colonists work on their own: Engineers build blueprints, Miners mine and process ore, Farmers grow vegetables. A colonist's role is fixed: it arrives with it.",
			"Survival: Hunger, Thirst and Oxygen drop over time; at 20 a colonist stops to refill, at 0 they die. Storage is the food and water point (water needs a Water Extractor), the Oxygenator gives air inside the base, and suits are refilled in a powered Exit Door. Solar Panels power everything.",
			"Economy: mines on the iron and copper deposits feed the Iron and Copper Processors (Steel, Components); the Aurite Processor makes Aurite from both. The landing cargo holds 100 items and each Storage adds 100 more. Switch buildings off in their popup to save power or stop filling the storage.",
			"Build (B): pick a building in the panel, click to place, R rotates. Corridors are dragged from the base (R direction, Shift+R side). Blueprints are paid at placement and cannot be refunded.",
			"Population: select a powered Landing Pad and press Call rocket (or L). Set how many of the 10 passengers are Engineers, Miners and Farmers (they must add up to 10), then Launch: they land next to the pad.",
			"Camera: WASD or arrows pan, Q/E or middle-drag rotate, mouse wheel zoom. Click colonists, buildings and deposits for details. Space pause, -/+ speed, Esc cancel or pause menu, F3 debug overlay, F8 edge scrolling.",
			"New player? Choose Tutorial on the title screen: it guides you step by step while you play. Presenting? G toggles God Mode (free, instant building; H adds colonists, V wins at once)." };
		float y = panel.y + 52.0f;
		const float bottom = ui.getButtonRect(UiButton::HelpBack).y - 8.0f;
		for (const char* paragraph : paragraphs)
		{
			for (const std::string& line : wrapText(paragraph, panel.w - 40.0f, small_text_scale, 4))
			{
				if (y + 12.0f > bottom)
					break;
				screen_texts.push_back({ panel.x + 20.0f, y, line, text_white, small_text_scale });
				y += 13.0f;
			}
			y += 7.0f;
		}
		addButton(UiButton::HelpBack);
	}
	flush(screen_quads, screen_texts);

	// drawText leaves depth test and culling enabled; the scene pass sets its own state.
	glEnable(GL_DEPTH_TEST);
}