// ARKFALL headless profiler (plan P11 item 3): simulation cost per fixed tick at 12, 100
// and 200 living colonists. No window: it measures ColonySimulation::tick() only (the
// rendering cost is read in the game: F3 shows fps, GPU stats and culled views).
//
// Build:  cmake --build build --config Release --target arkfall_profile
// Run from TJE_Framework/:  build/Release/arkfall_profile [seconds]   (default 120)
//
// Scenarios: the shipped start (12 colonists, nothing built) and data/arkfall/dev/
// arrivals.json (the dev economy base) after landing every passenger: 16 + 84 = 100, and
// with the Ark raised to 184 passengers, 16 + 184 = 200 (the whole name pool).

#include "game/colony_simulation.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace
{
	constexpr float dt = 1.0f / 30.0f;

	struct Result
	{
		std::string name;
		int colonists_start = 0;
		int colonists_end = 0;
		double mean_ms = 0.0;
		double p99_ms = 0.0;
		double max_ms = 0.0;
	};

	bool run(const char* name, const char* path, int passengers, float seconds, const GameDefinitions& definitions, Result& out)
	{
		ScenarioLoadResult loaded = ScenarioLoader().load(path);
		if (!loaded)
		{
			std::fprintf(stderr, "%s\n", loaded.error->describe().c_str());
			return false;
		}
		if (passengers >= 0)
			loaded.scenario.ark_passengers = passengers;
		ColonySimulation simulation;
		std::string error;
		if (!simulation.initialize(loaded.scenario, definitions, error))
		{
			std::fprintf(stderr, "%s: %s\n", path, error.c_str());
			return false;
		}
		simulation.tick(dt);   // first utility snapshot powers the Landing Pad
		BuildingId pad = INVALID_BUILDING;
		for (const BuildingRecord& building : simulation.getBuildings())
			if (building.type == BuildingType::LandingPad)
				pad = building.id;
		while (pad != INVALID_BUILDING && simulation.getArkPassengers() > 0)
			if (!simulation.apply(GameCommand::callRocket(pad)).accepted)
				break;
		out.name = name;
		out.colonists_start = simulation.countLiving();
		std::vector<double> samples;
		const int steps = static_cast<int>(seconds / dt);
		samples.reserve(static_cast<std::size_t>(steps));
		for (int i = 0; i < steps; ++i)
		{
			const auto start = std::chrono::steady_clock::now();
			simulation.tick(dt);
			const auto end = std::chrono::steady_clock::now();
			samples.push_back(std::chrono::duration<double, std::milli>(end - start).count());
		}
		out.colonists_end = simulation.countLiving();
		double sum = 0.0;
		for (double sample : samples)
			sum += sample;
		out.mean_ms = samples.empty() ? 0.0 : sum / static_cast<double>(samples.size());
		std::sort(samples.begin(), samples.end());
		out.p99_ms = samples.empty() ? 0.0 : samples[static_cast<std::size_t>(0.99 * (samples.size() - 1))];
		out.max_ms = samples.empty() ? 0.0 : samples.back();
		return true;
	}
}

int main(int argc, char** argv)
{
	const float seconds = argc > 1 ? static_cast<float>(std::atof(argv[1])) : 120.0f;
	GameDefinitions definitions;
	if (!definitions.colonists.load("data/arkfall/colonists.json") || !definitions.buildings.load("data/arkfall/buildings.json"))
	{
		std::fprintf(stderr, "Run from TJE_Framework/ (data/arkfall not found)\n");
		return EXIT_FAILURE;
	}
	std::printf("Simulation cost per fixed tick (1/30 s), %.0f simulated seconds each:\n", seconds);
	std::printf("%-34s %9s %9s %9s %9s\n", "scenario", "colonists", "mean ms", "p99 ms", "max ms");
	const struct { const char* name; const char* path; int passengers; } cases[] = {
		{ "shipped start", "data/arkfall/scenario.json", -1 },
		{ "dev/arrivals, every passenger", "data/arkfall/dev/arrivals.json", -1 },
		{ "dev/arrivals, 184 passengers", "data/arkfall/dev/arrivals.json", 184 } };
	for (const auto& c : cases)
	{
		Result result;
		if (!run(c.name, c.path, c.passengers, seconds, definitions, result))
			return EXIT_FAILURE;
		std::printf("%-34s %4d->%-4d %9.3f %9.3f %9.3f\n", result.name.c_str(), result.colonists_start, result.colonists_end,
			result.mean_ms, result.p99_ms, result.max_ms);
	}
	std::printf("Budget: one frame at 60 fps is 16.7 ms and holds 2 ticks at normal speed, up to 8 at x3 after a slow frame.\n");
	return EXIT_SUCCESS;
}
