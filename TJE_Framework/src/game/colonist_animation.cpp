#include "colonist_animation.h"

#include <algorithm>
#include <cmath>

namespace colonist_animation
{
	namespace
	{
		constexpr float two_pi = 6.28318530718f;

		float smoothstep(float t)
		{
			t = std::clamp(t, 0.0f, 1.0f);
			return t * t * (3.0f - 2.0f * t);
		}

		float approach(float value, float target, float dt)
		{
			const float k = 1.0f - std::exp(-blend_rate * std::max(dt, 0.0f));
			return value + (target - value) * k;
		}

		Matrix44 translation(float x, float y, float z)
		{
			Matrix44 m;
			m.setTranslation(x, y, z);
			return m;
		}

		// Rotates about the X axis through `joint`; positive angles move what hangs below
		// the joint forward (+Z). Row-vector order: first to the joint, rotate, back.
		Matrix44 swing(const Vector3& joint, float angle)
		{
			Matrix44 rotation;
			rotation.setRotation(angle, Vector3(1.0f, 0.0f, 0.0f));
			return translation(-joint.x, -joint.y, -joint.z) * rotation * translation(joint.x, joint.y, joint.z);
		}

		float sideSign(Side side) { return side == Side::Right ? 1.0f : -1.0f; }

		Matrix44 upperBody(const Pose& pose)
		{
			// The torso is above its joint: swinging what hangs below forward would tip it
			// back, so a forward lean is the opposite angle.
			return swing(Vector3(0.0f, hip_y, 0.0f), -pose.lean) * translation(0.0f, pose.lift, 0.0f);
		}
	}

	void advance(State& state, float dt, float walked, bool walking, bool building)
	{
		dt = std::max(dt, 0.0f);
		state.walk_weight = approach(state.walk_weight, walking ? 1.0f : 0.0f, dt);
		state.build_weight = approach(state.build_weight, building ? 1.0f : 0.0f, dt);
		state.walk_phase = std::fmod(state.walk_phase + std::max(walked, 0.0f) / stride_length * two_pi, two_pi);
		if (building || state.build_weight > 0.01f)
			state.build_time = std::fmod(state.build_time + dt, hammer_period);
		else
			state.build_time = 0.0f; // the next job starts with a wind-up
	}

	float hammerAngle(float cycle)
	{
		constexpr float rest = 0.6f;  // wrench held in front
		constexpr float top = 2.0f;   // raised above the helmet line
		constexpr float hit = 0.4f;   // wrench head on the work
		constexpr float windup_end = 0.55f;
		cycle = cycle - std::floor(cycle);
		if (cycle < windup_end)
			return rest + (top - rest) * smoothstep(cycle / windup_end);
		if (cycle < hammer_impact)
		{
			const float t = (cycle - windup_end) / (hammer_impact - windup_end);
			return top + (hit - top) * t * t; // accelerates into the blow
		}
		return hit + (rest - hit) * smoothstep((cycle - hammer_impact) / (1.0f - hammer_impact));
	}

	Pose evaluate(const State& state)
	{
		const float s = std::sin(state.walk_phase);
		const float walk = state.walk_weight * (1.0f - state.build_weight);
		const float build = state.build_weight;

		Pose pose;
		pose.leg_right = walk * leg_swing * s + build * -0.20f;
		pose.leg_left = walk * -leg_swing * s + build * 0.30f;
		pose.arm_right = walk * -arm_swing * s + build * hammerAngle(state.build_time / hammer_period);
		pose.arm_left = walk * arm_swing * s + build * 0.55f;
		pose.lean = build * 0.22f;
		// Rigid legs rotated about the hip lift the feet: drop the body so the lower foot
		// stays on the ground.
		const float widest = std::max(std::fabs(pose.leg_left), std::fabs(pose.leg_right));
		pose.lift = -hip_y * (1.0f - std::cos(widest));
		return pose;
	}

	Matrix44 bodyMatrix(const Pose& pose)
	{
		return upperBody(pose);
	}

	Matrix44 legMatrix(const Pose& pose, Side side)
	{
		const float angle = side == Side::Right ? pose.leg_right : pose.leg_left;
		return swing(Vector3(sideSign(side) * hip_x, hip_y, 0.0f), angle) * translation(0.0f, pose.lift, 0.0f);
	}

	Matrix44 armMatrix(const Pose& pose, Side side)
	{
		const float angle = side == Side::Right ? pose.arm_right : pose.arm_left;
		return swing(Vector3(sideSign(side) * shoulder_x, shoulder_y, 0.0f), angle) * upperBody(pose);
	}
}
