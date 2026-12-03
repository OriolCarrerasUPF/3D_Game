#pragma once

// Interactive tutorial (extra feature after P11), headless.
//
// The tutorial is a list of short steps shown in a panel on the left of the HUD while the
// player plays the normal game. Each step says what to do and why (which building to place
// next, in an order that gets a colony running) and completes by itself when the player has
// done it: an action reported by Game (camera moved, colonist selected, build menu opened,
// rocket called) or a state read from the simulation (buildings of a type placed or
// complete). Game draws the step, highlights the building to place in the build panel and
// offers "Next" (skip a step) and "End tutorial". Nothing here touches the simulation.

#include "arkfall_types.h"

#include <cstdint>
#include <string>

class ColonySimulation;

enum class TutorialEvent : std::uint8_t
{
	CameraMoved,
	ColonistSelected,
	BuildMenuOpened,
	RocketCalled,
	Count
};

struct TutorialStep
{
	enum class Goal : std::uint8_t
	{
		Event,      // the player did `event` during this step
		Placed,     // at least `count` buildings of `building` exist (blueprint or complete)
		Complete,   // at least `count` buildings of `building` are complete
		BaseReady,  // every life-support building of the first steps is complete
		Final       // never completes: the panel stays until "End tutorial"
	};

	const char* title = "";
	const char* text = "";
	Goal goal = Goal::Event;
	TutorialEvent event = TutorialEvent::CameraMoved;
	bool has_building = false;          // highlighted (and its tab opened) in the build panel
	BuildingType building = BuildingType::Storage;
	int count = 1;
	bool highlight_build_button = false;
};

class Tutorial
{
public:
	// Starts again at the first step (also used on Restart while the tutorial runs).
	void start();
	void stop();
	bool isActive() const { return active; }

	static int getStepCount();
	static const TutorialStep& getStepDefinition(int index);
	int getStepIndex() const { return step; }
	const TutorialStep& getStep() const { return getStepDefinition(step); }
	bool isFinalStep() const { return getStep().goal == TutorialStep::Goal::Final; }

	// Game reports player actions; only actions made during the current step count.
	void notify(TutorialEvent event);
	// Checks the current step against the simulation and moves past every completed step.
	// real_dt counts the "Done" line down. Returns how many steps were completed now.
	int update(const ColonySimulation& simulation, float real_dt);
	// "Next": moves on without doing the step (not past the final step).
	void skipStep();

	// "2/6 complete" style progress of the current step ("" when there is nothing to count).
	std::string getProgress(const ColonySimulation& simulation) const;
	// The title of the step just completed, shown for a few seconds ("" when none).
	const std::string& getRecentlyCompleted() const { return recent_title; }
	float getRecentlyCompletedSeconds() const { return recent_seconds; }
	// True once after the step changed (Game opens the build tab of the new step's building).
	bool takeStepChanged();

	static int countBuildings(const ColonySimulation& simulation, BuildingType type, bool complete_only);
	static bool isStepComplete(const TutorialStep& definition, const ColonySimulation& simulation, const bool* events);

private:
	void enterStep(int index);

	bool active = false;
	int step = 0;
	bool events[static_cast<int>(TutorialEvent::Count)] = {};
	bool step_changed = false;
	std::string recent_title;
	float recent_seconds = 0.0f;
};
