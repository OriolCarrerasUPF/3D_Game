#include "colonist_catalog.h"

#include "asset_catalog.h"
#include "building_catalog.h"
#include "json_data.h"

#include <set>

ColonistCatalogLoadResult ColonistCatalog::load(const std::filesystem::path& path)
{
	using json_data::Json;
	using json_data::childPointer;

	static const std::map<std::string, Job> job_names{ { "engineer", Job::Engineer }, { "miner", Job::Miner }, { "farmer", Job::Farmer } };

	roles.clear();
	names.clear();
	need_rules = NeedRules();
	work_rules = WorkRules();
	source_path = path;
	ColonistCatalogLoadResult result;
	DataLoadError error;
	Json document;
	if (!json_data::loadJson(path, document, error) ||
		!json_data::validateKeys(document, {"schemaVersion", "roles", "names", "needs"}, {"work"}, path, "", error) ||
		!json_data::checkSchemaVersion(document, 1, path, error) ||
		!json_data::requireArray(document["roles"], 1, path, "/roles", error))
	{
		result.error = error;
		return result;
	}

	std::map<Job, ColonistRoleDefinition> parsed;
	for (std::size_t i = 0; i < document["roles"].size(); ++i)
	{
		const Json& item = document["roles"][i];
		const std::string pointer = childPointer("/roles", i);
		ColonistRoleDefinition role;
		if (!json_data::validateKeys(item, {"job", "assetId", "materialId", "moveSpeed"}, {"parts"}, path, pointer, error) ||
			!json_data::readEnum(item["job"], job_names, role.job, path, childPointer(pointer, "job"), error) ||
			!json_data::readString(item["assetId"], role.asset_id, path, childPointer(pointer, "assetId"), error) ||
			!json_data::readString(item["materialId"], role.material_id, path, childPointer(pointer, "materialId"), error) ||
			!json_data::readFloatInRange(item["moveSpeed"], 0.1f, 20.0f, role.move_speed, path, childPointer(pointer, "moveSpeed"), error))
		{
			result.error = error;
			return result;
		}
		if (item.contains("parts"))
		{
			const Json& parts = item["parts"];
			const std::string parts_pointer = childPointer(pointer, "parts");
			ColonistRoleDefinition::Parts out;
			if (!json_data::validateKeys(parts, {"body", "legLeft", "legRight", "armLeft", "armRight"}, {}, path, parts_pointer, error) ||
				!json_data::readString(parts["body"], out.body, path, childPointer(parts_pointer, "body"), error) ||
				!json_data::readString(parts["legLeft"], out.leg_left, path, childPointer(parts_pointer, "legLeft"), error) ||
				!json_data::readString(parts["legRight"], out.leg_right, path, childPointer(parts_pointer, "legRight"), error) ||
				!json_data::readString(parts["armLeft"], out.arm_left, path, childPointer(parts_pointer, "armLeft"), error) ||
				!json_data::readString(parts["armRight"], out.arm_right, path, childPointer(parts_pointer, "armRight"), error))
			{
				result.error = error;
				return result;
			}
			role.parts = out;
		}
		if (!parsed.emplace(role.job, role).second)
		{
			result.error = json_data::makeError(path, childPointer(pointer, "job"), "duplicate role");
			return result;
		}
	}
	for (const auto& [name, job] : job_names)
	{
		if (!parsed.count(job))
		{
			result.error = json_data::makeError(path, "/roles", "missing role '" + name + "'");
			return result;
		}
	}

	// Name pool: unique, non-empty. Whether it is large enough depends on the scenario
	// (initial colonists, later + arkPassengers), so ColonySimulation checks the count.
	std::vector<std::string> parsed_names;
	std::set<std::string> seen;
	if (!json_data::requireArray(document["names"], 1, path, "/names", error))
	{
		result.error = error;
		return result;
	}
	for (std::size_t i = 0; i < document["names"].size(); ++i)
	{
		std::string name;
		if (!json_data::readString(document["names"][i], name, path, childPointer("/names", i), error))
		{
			result.error = error;
			return result;
		}
		if (!seen.insert(name).second)
		{
			result.error = json_data::makeError(path, childPointer("/names", i), "duplicate name '" + name + "'");
			return result;
		}
		parsed_names.push_back(name);
	}
	// Need tuning (plan C8). Every key is required; rates must be finite and positive.
	NeedRules rules;
	const Json& needs = document["needs"];
	const std::string np = "/needs";
	if (!json_data::validateKeys(needs, {"refillThreshold", "drainPerSecond", "drinkPerSecond", "waterPerThirstPoint",
			"eatSeconds", "vegetablesPerMeal", "suitRefillPerSecond", "serviceRetrySeconds"}, {}, path, np, error) ||
		!json_data::readFloatInRange(needs["refillThreshold"], 1.0f, 99.0f, rules.refill_threshold, path, np + "/refillThreshold", error) ||
		!json_data::validateKeys(needs["drainPerSecond"], {"hunger", "thirst", "oxygen"}, {}, path, np + "/drainPerSecond", error) ||
		!json_data::readFloatInRange(needs["drainPerSecond"]["hunger"], 0.001f, 100.0f, rules.hunger_drain, path, np + "/drainPerSecond/hunger", error) ||
		!json_data::readFloatInRange(needs["drainPerSecond"]["thirst"], 0.001f, 100.0f, rules.thirst_drain, path, np + "/drainPerSecond/thirst", error) ||
		!json_data::readFloatInRange(needs["drainPerSecond"]["oxygen"], 0.001f, 100.0f, rules.oxygen_drain, path, np + "/drainPerSecond/oxygen", error) ||
		!json_data::readFloatInRange(needs["drinkPerSecond"], 0.1f, 1000.0f, rules.drink_per_second, path, np + "/drinkPerSecond", error) ||
		!json_data::readFloatInRange(needs["waterPerThirstPoint"], 0.0f, 10.0f, rules.water_per_thirst_point, path, np + "/waterPerThirstPoint", error) ||
		!json_data::readFloatInRange(needs["eatSeconds"], 0.0f, 600.0f, rules.eat_seconds, path, np + "/eatSeconds", error) ||
		!json_data::readInt(needs["vegetablesPerMeal"], rules.vegetables_per_meal, 1, 100, path, np + "/vegetablesPerMeal", error) ||
		!json_data::readFloatInRange(needs["suitRefillPerSecond"], 0.1f, 1000.0f, rules.suit_refill_per_second, path, np + "/suitRefillPerSecond", error) ||
		!json_data::readFloatInRange(needs["serviceRetrySeconds"], 0.1f, 600.0f, rules.service_retry_seconds, path, np + "/serviceRetrySeconds", error))
	{
		result.error = error;
		return result;
	}

	// Work planning (optional): every key of the section is required; vegetables have a
	// per-colonist target instead of a fixed one.
	WorkRules work;
	if (document.contains("work"))
	{
		const Json& section = document["work"];
		const std::string wp = "/work";
		if (!json_data::validateKeys(section, {"planSeconds", "horizonSeconds", "startSeconds", "stockTargets", "vegetablesPerColonist"}, {}, path, wp, error) ||
			!json_data::readFloatInRange(section["planSeconds"], 1.0f, 600.0f, work.plan_seconds, path, wp + "/planSeconds", error) ||
			!json_data::readFloatInRange(section["horizonSeconds"], 1.0f, 3600.0f, work.horizon_seconds, path, wp + "/horizonSeconds", error) ||
			!json_data::readFloatInRange(section["startSeconds"], 0.0f, 3600.0f, work.start_seconds, path, wp + "/startSeconds", error) ||
			!BuildingCatalog::readResourceAmounts(section["stockTargets"], 100000, work.stock_targets, path, wp + "/stockTargets", error) ||
			!json_data::readFloatInRange(section["vegetablesPerColonist"], 0.0f, 100.0f, work.vegetables_per_colonist, path, wp + "/vegetablesPerColonist", error))
		{
			result.error = error;
			return result;
		}
		if (work.stock_targets[ResourceType::Vegetables] != 0)
		{
			result.error = json_data::makeError(path, wp + "/stockTargets/vegetables", "use vegetablesPerColonist for the vegetable target");
			return result;
		}
		work.enabled = true;
	}

	roles.swap(parsed);
	names.swap(parsed_names);
	need_rules = rules;
	work_rules = work;
	return result;
}

float NeedRules::drainFor(NeedType need) const
{
	switch (need)
	{
	case NeedType::Hunger: return hunger_drain;
	case NeedType::Thirst: return thirst_drain;
	case NeedType::Oxygen: return oxygen_drain;
	}
	return 0.0f;
}

ColonistCatalogLoadResult ColonistCatalog::validateVisuals(const AssetCatalog& assets) const
{
	ColonistCatalogLoadResult result;
	for (const auto& [job, role] : roles)
	{
		(void)job;
		if (!assets.findAsset(role.asset_id))
		{
			result.error = json_data::makeError(source_path, "/roles", "unknown asset id '" + role.asset_id + "'");
			return result;
		}
		if (!assets.findMaterial(role.material_id))
		{
			result.error = json_data::makeError(source_path, "/roles", "unknown material id '" + role.material_id + "'");
			return result;
		}
		if (role.parts)
			for (const std::string* part : { &role.parts->body, &role.parts->leg_left, &role.parts->leg_right,
					&role.parts->arm_left, &role.parts->arm_right })
				if (!assets.findAsset(*part))
				{
					result.error = json_data::makeError(source_path, "/roles", "unknown part asset id '" + *part + "'");
					return result;
				}
	}
	return result;
}

const ColonistRoleDefinition* ColonistCatalog::findRole(Job job) const
{
	const auto it = roles.find(job);
	return it == roles.end() ? nullptr : &it->second;
}
