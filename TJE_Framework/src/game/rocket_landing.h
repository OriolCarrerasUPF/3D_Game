#pragma once

// Rocket landing (view only, headless): the Ark shuttle that brings each batch of
// colonists to a Landing Pad.
//
// Calling the rocket no longer drops the colonists at once: Game starts a Flight, the
// shuttle comes down from the sky on its engines and decelerates onto the pad deck; on
// touchdown Game queues the CallRocket command (the simulation then lands the batch as
// before), the engines cut, and after a short stay the shuttle lifts off again and leaves.
// The flight runs on game time (stopped while paused, faster at higher speeds). It only
// decides where the shuttle is and how hard its engines push; ColonyWorld draws it and
// animates the plume (rocket.obj, rocket_flame_*.obj from tools/blender/build_rocket.py).

#include "arkfall_types.h"
#include "framework/framework.h"

namespace rocket_landing
{
	// Timeline, seconds of game time.
	constexpr float descent_seconds = 5.0f;     // from start_height to the deck
	constexpr float landed_seconds = 3.0f;      // engines off on the pad
	constexpr float spool_seconds = 0.8f;       // engines light up before lift-off
	constexpr float ascent_seconds = 4.0f;      // from the deck back to start_height
	constexpr float start_height = 70.0f;       // metres above the deck
	constexpr float shutdown_seconds = 0.5f;    // engines wind down after touchdown
	constexpr float audible_height = 14.0f;     // engine sound: half volume at this height

	// Geometry mirrored from the exporters.
	constexpr float pad_deck_height = 0.28f;    // build_exterior.py build_landing_pad: top
	constexpr float main_exit_y = 0.55f;        // build_rocket.py MAIN_EXIT_Y
	constexpr float main_exit_radius = 0.46f;   // build_rocket.py MAIN_EXIT_R
	constexpr float vernier_radius = 0.62f;     // build_rocket.py VERNIER_R (on the diagonals)
	constexpr float vernier_exit_y = 0.85f;     // build_rocket.py VERNIER_EXIT_Y
	constexpr float vernier_exit_radius = 0.15f;// build_rocket.py VERNIER_EXIT_R

	enum class Phase { Idle, Descending, Landed, Ascending };

	// What ColonyWorld needs this frame.
	struct Pose
	{
		bool visible = false;
		Vector3 position;        // world position of the pivot (between the landing feet)
		float height = 0.0f;     // metres above the pad deck (0 on the pad)
		float throttle = 0.0f;   // 0 = engines off, 1 = full thrust (plume length)
	};

	class Flight
	{
	public:
		// Starts a flight to `pad_centre` (centre of the pad footprint, on the ground).
		// Ignored while another flight is under way.
		bool start(BuildingId pad, const Vector3& pad_centre);
		// Advances by `dt` seconds of game time; true exactly once, on the frame the shuttle
		// touches the deck (the moment the colonists arrive).
		bool advance(float dt);
		void reset() { *this = Flight(); }

		bool isActive() const { return phase != Phase::Idle; }
		Phase getPhase() const { return phase; }
		BuildingId getPad() const { return pad; }
		float getPhaseTime() const { return time; }
		Pose pose() const;

	private:
		Phase phase = Phase::Idle;
		float time = 0.0f;          // seconds into the current phase
		BuildingId pad = INVALID_BUILDING;
		Vector3 pad_centre;
	};

	// Engine sound volume in [0, 1] for a pose: the thrust, attenuated with the height so a
	// shuttle high in the sky is a faint rumble that swells as it comes down (never fully
	// silent while the engines burn). 0 when the engines are off.
	float engineVolume(const Pose& pose);
	// Playback rate of the engine sound relative to the recording: deeper at low thrust.
	float enginePitch(const Pose& pose);

	// Height above the deck during the descent at `t` seconds (start_height -> 0, with the
	// speed falling to zero at touchdown, like a powered landing burn).
	float descentHeight(float t);
	// Height above the deck `t` seconds after the ascent starts (0 during the spool-up).
	float ascentHeight(float t);
}
