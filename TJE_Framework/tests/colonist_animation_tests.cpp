#include "test_harness.h"

#include "game/colonist_animation.h"

#include <cmath>

using namespace colonist_animation;

namespace
{
	constexpr float pi = 3.14159265f;

	State walkingAt(float phase)
	{
		State state;
		state.walk_phase = phase;
		state.walk_weight = 1.0f;
		return state;
	}
}

TEST_CASE("colonist animation: a pose of zero rebuilds the whole model")
{
	const Pose rest;
	const Vector3 foot(hip_x, 0.0f, 0.1f);
	const Vector3 hand(-shoulder_x, 0.6f, 0.0f);
	const Vector3 helmet(0.0f, 1.8f, 0.0f);
	const Vector3 moved_foot = legMatrix(rest, Side::Right) * foot;
	const Vector3 moved_hand = armMatrix(rest, Side::Left) * hand;
	const Vector3 moved_helmet = bodyMatrix(rest) * helmet;
	CHECK((moved_foot - foot).length() < 1e-5f);
	CHECK((moved_hand - hand).length() < 1e-5f);
	CHECK((moved_helmet - helmet).length() < 1e-5f);
}

TEST_CASE("colonist animation: positive angles swing limbs forward (+Z) about their joint")
{
	Pose pose;
	pose.leg_right = 0.5f;
	pose.arm_left = 0.5f;
	const Vector3 foot = legMatrix(pose, Side::Right) * Vector3(hip_x, 0.0f, 0.0f);
	CHECK(foot.z > 0.2f);
	CHECK(foot.y > 0.0f);                                   // the foot rises as it swings
	const Vector3 hip = legMatrix(pose, Side::Right) * Vector3(hip_x, hip_y, 0.0f);
	CHECK(std::fabs(hip.z) < 1e-5f);                        // the joint itself does not move
	const Vector3 hand = armMatrix(pose, Side::Left) * Vector3(-shoulder_x, 0.6f, 0.0f);
	CHECK(hand.z > 0.2f);
}

TEST_CASE("colonist animation: a positive lean tips the helmet forward and carries the arms")
{
	Pose pose;
	pose.lean = 0.3f;
	const Vector3 helmet = bodyMatrix(pose) * Vector3(0.0f, 1.8f, 0.0f);
	CHECK(helmet.z > 0.2f);
	const Vector3 shoulder = armMatrix(pose, Side::Right) * Vector3(shoulder_x, shoulder_y, 0.0f);
	const Vector3 body_shoulder = bodyMatrix(pose) * Vector3(shoulder_x, shoulder_y, 0.0f);
	CHECK((shoulder - body_shoulder).length() < 1e-5f); // the arm stays on the torso
}

TEST_CASE("colonist animation: walking keeps the lower foot on the ground")
{
	const Pose pose = evaluate(walkingAt(pi * 0.5f)); // widest stride
	CHECK(std::fabs(pose.leg_right + pose.leg_left) < 1e-5f); // legs in opposition
	CHECK(pose.arm_right * pose.leg_right < 0.0f);             // arm opposite to its leg
	const float right_foot = (legMatrix(pose, Side::Right) * Vector3(hip_x, 0.0f, 0.0f)).y;
	const float left_foot = (legMatrix(pose, Side::Left) * Vector3(-hip_x, 0.0f, 0.0f)).y;
	CHECK(std::fabs(std::min(right_foot, left_foot)) < 1e-4f);
}

TEST_CASE("colonist animation: the walk phase follows distance, not time")
{
	State state;
	advance(state, 1.0f, 0.0f, true, false);
	CHECK(state.walk_phase == 0.0f);                        // standing still: no stepping
	advance(state, 0.0f, stride_length * 0.25f, true, false);
	CHECK(std::fabs(state.walk_phase - pi * 0.5f) < 1e-4f); // a quarter stride = a quarter cycle
}

TEST_CASE("colonist animation: weights blend smoothly and freeze while paused")
{
	State state;
	advance(state, 0.0f, 0.0f, false, true);
	CHECK(state.build_weight == 0.0f);                      // paused: nothing changes
	advance(state, 0.05f, 0.0f, false, true);
	CHECK(state.build_weight > 0.0f);
	CHECK(state.build_weight < 0.5f);                       // no snap into the pose
	for (int i = 0; i < 60; ++i)
		advance(state, 1.0f / 30.0f, 0.0f, false, true);
	CHECK(state.build_weight > 0.99f);
}

TEST_CASE("colonist animation: the hammer winds up slowly and strikes fast")
{
	const float rest = hammerAngle(0.0f);
	const float top = hammerAngle(0.55f);
	const float hit = hammerAngle(hammer_impact);
	CHECK(top > rest + 1.0f);
	CHECK(hit < rest);
	CHECK(std::fabs(hammerAngle(0.999f) - rest) < 0.01f);  // the cycle loops without a jump
	const float windup_speed = (top - rest) / 0.55f;
	const float strike_speed = (top - hit) / (hammer_impact - 0.55f);
	CHECK(strike_speed > 3.0f * windup_speed);
}
