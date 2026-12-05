#pragma once

// Procedural colonist animation (theory 18, "submesh animation"), headless.
//
// The colonist is drawn in five rigid pieces exported by tools/blender/build_colonists.py
// (body, two legs, two arms) that keep the coordinates of the whole model, pivot between
// the feet. Each piece is rotated about its joint by code:
//   * walking: legs and arms swing with sinusoids; the phase advances with the distance
//     walked (not with time) so the feet do not slide, and the body drops as the legs
//     open so the front foot stays on the ground;
//   * building (Engineer at a blueprint): forward lean, stance, left arm bracing and the
//     right arm hammering the wrench (slow wind-up, fast strike, short recoil).
// Both are blended with weights that move smoothly towards their targets (theory 18,
// "rigid animations": no sudden starts or stops). It is view-only: the simulation never
// reads it.

#include "framework/framework.h"

namespace colonist_animation
{
	// Joints in model coordinates; mirror HIP_JOINT / SHOULDER_JOINT in build_colonists.py.
	// x is the +X ("right") side; the left joint is mirrored.
	constexpr float hip_x = 0.16f;
	constexpr float hip_y = 0.62f;
	constexpr float shoulder_x = 0.45f;
	constexpr float shoulder_y = 1.10f;

	constexpr float stride_length = 1.4f;        // metres walked per full walk cycle (two steps)
	constexpr float leg_swing = 0.50f;           // radians at the peak of the stride
	constexpr float arm_swing = 0.40f;
	constexpr float blend_rate = 8.0f;           // 1/s: how fast the weights reach their target
	constexpr float hammer_period = 0.9f;        // seconds per hammer blow
	constexpr float hammer_impact = 0.70f;       // cycle fraction where the wrench lands

	enum class Side { Left, Right };

	// Per-colonist animation memory, kept by the view.
	struct State
	{
		float walk_phase = 0.0f;   // radians
		float walk_weight = 0.0f;  // 0..1
		float build_weight = 0.0f; // 0..1
		float build_time = 0.0f;   // seconds into the hammer cycles
	};

	// Joint angles in radians, positive = the limb swings forward (towards +Z, the way the
	// colonist faces); lean is the forward tilt of the upper body about the hips.
	struct Pose
	{
		float leg_left = 0.0f;
		float leg_right = 0.0f;
		float arm_left = 0.0f;
		float arm_right = 0.0f;
		float lean = 0.0f;
		float lift = 0.0f;         // vertical offset of the whole colonist (metres, <= 0)
	};

	// Advances the state by `dt` seconds of game time (0 while paused). `walked` is the
	// distance the view moved this frame; `walking` / `building` are the targets.
	void advance(State& state, float dt, float walked, bool walking, bool building);

	// Right-arm angle of the hammer blow at `cycle` in [0, 1).
	float hammerAngle(float cycle);

	Pose evaluate(const State& state);

	// Local matrices of each piece, applied before the colonist placement (row-vector
	// order, as world_transform: local * placement).
	Matrix44 bodyMatrix(const Pose& pose);
	Matrix44 legMatrix(const Pose& pose, Side side);
	Matrix44 armMatrix(const Pose& pose, Side side);
}
