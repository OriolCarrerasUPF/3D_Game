#pragma once

// Colonist role archetypes and the display-name pool from data/arkfall/colonists.json
// (schema 1), headless. Each role has its visual (asset + role tint, GDD 3.1: Engineer
// orange, Miner yellow, Farmer green) and walking speed. P05 adds `names`: a pool of
// unique display names handed out in stable colonist-ID order (plan C9.1). P06 adds
// `needs`: the need thresholds, drain and refill rates of plan C8 (no C++ constants).
// 29 Nov 2026 adds the optional `work` section: demand-based work planning (stock
// targets per item, plan interval). Without it colonists take the nearest job (P05).
// Role/building compatibility is NOT here: buildings.json is its only source.

#include "arkfall_types.h"
#include "data_load_error.h"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

class AssetCatalog;

struct ColonistRoleDefinition
{
	Job job = Job::Engineer;
	std::string asset_id;
	std::string material_id;
	float move_speed = 0.0f; // metres per second
	// Optional animated pieces (theory 18, submesh animation): the same suit split into
	// body, legs and arms, all in the coordinates of asset_id (pivot between the feet).
	// When present the view draws them posed by colonist_animation; asset_id still gives
	// the picking box. Empty = the whole asset_id is drawn without animation.
	struct Parts
	{
		std::string body, leg_left, leg_right, arm_left, arm_right;
	};
	std::optional<Parts> parts;
};

// Need tuning (plan C6/C8), read from colonists.json "needs". Rates are need points
// (0-100) per second.
struct NeedRules
{
	float refill_threshold = 20.0f;        // a need at or below this interrupts work
	float hunger_drain = 0.0f;
	float thirst_drain = 0.0f;
	float oxygen_drain = 0.0f;             // suit oxygen outside, or inside without coverage
	float drink_per_second = 0.0f;         // Thirst restored per second while water is allocated
	float water_per_thirst_point = 0.0f;   // water units used per restored Thirst point
	float eat_seconds = 0.0f;              // one meal restores Hunger to 100 after this time
	int vegetables_per_meal = 0;
	float suit_refill_per_second = 0.0f;   // Oxygen restored per second at a suit refill point
	float service_retry_seconds = 0.0f;    // retry interval when no service is available

	float drainFor(NeedType need) const;
};

// Demand-based work planning (team decision, 29 Nov 2026), read from colonists.json "work".
// Every plan_seconds the simulation gives each workplace a worker target: the workers of a
// role are handed out one by one (D'Hondt) to the building with the highest
// need / (assigned + 1), where need = (target - stock) / target of what it produces and a
// building never gets more workers than its slots or than its inputs can feed for
// horizon_seconds.
struct WorkRules
{
	bool enabled = false;                 // false: no "work" section, nearest job (P05)
	float plan_seconds = 10.0f;           // interval between plans
	float horizon_seconds = 30.0f;        // input stock a worker should have to be useful
	// Start threshold of the event plan: an empty processor is staffed between periodic
	// plans only once its inputs feed one worker for this long (one ore alone moves nobody).
	float start_seconds = 15.0f;
	ResourceAmounts stock_targets;        // per item; 0 = no limit (always needed)
	float vegetables_per_colonist = 2.0f; // vegetable target = this x living colonists
};

struct ColonistCatalogLoadResult
{
	std::optional<DataLoadError> error;
	explicit operator bool() const { return !error.has_value(); }
};

class ColonistCatalog
{
public:
	// Exactly one entry per Job is required.
	ColonistCatalogLoadResult load(const std::filesystem::path& path);
	// Checks that every role's asset and material exist in the asset catalog.
	ColonistCatalogLoadResult validateVisuals(const AssetCatalog& assets) const;

	const ColonistRoleDefinition* findRole(Job job) const;
	const std::map<Job, ColonistRoleDefinition>& getRoles() const { return roles; }
	// Unique, non-empty display names in file order.
	const std::vector<std::string>& getNames() const { return names; }
	const NeedRules& getNeedRules() const { return need_rules; }
	const WorkRules& getWorkRules() const { return work_rules; }
	// Tests replace the planning rules (or switch them off) without writing a file.
	void setWorkRules(const WorkRules& rules) { work_rules = rules; }
	// Tests that are only about the economy stop the needs from draining the same way.
	void setNeedRules(const NeedRules& rules) { need_rules = rules; }

private:
	std::filesystem::path source_path;
	std::map<Job, ColonistRoleDefinition> roles;
	std::vector<std::string> names;
	NeedRules need_rules;
	WorkRules work_rules;
};
