#include "rocket_landing.h"

#include <algorithm>
#include <cmath>

namespace rocket_landing
{
	float descentHeight(float t)
	{
		// Cubic ease-out: h = H (1 - s)^3, so the vertical speed 3H(1 - s)^2 / T reaches 0
		// exactly on the deck.
		const float s = std::clamp(t / descent_seconds, 0.0f, 1.0f);
		const float r = 1.0f - s;
		return start_height * r * r * r;
	}

	float ascentHeight(float t)
	{
		// Engines spool up on the deck, then the shuttle accelerates away (ease-in).
		const float s = std::clamp((t - spool_seconds) / ascent_seconds, 0.0f, 1.0f);
		return start_height * s * s * s;
	}

	float engineVolume(const Pose& pose)
	{
		if (!pose.visible || pose.throttle <= 0.0f)
			return 0.0f;
		const float h = std::max(pose.height, 0.0f) / audible_height;
		const float proximity = 1.0f / (1.0f + h * h);   // 1 on the deck, ~0.04 at 70 m
		return std::clamp(pose.throttle, 0.0f, 1.0f) * (0.06f + 0.94f * proximity);
	}

	float enginePitch(const Pose& pose)
	{
		return 0.75f + 0.35f * std::clamp(pose.throttle, 0.0f, 1.0f);
	}

	bool Flight::start(BuildingId pad_id, const Vector3& centre)
	{
		if (isActive())
			return false;
		phase = Phase::Descending;
		time = 0.0f;
		pad = pad_id;
		pad_centre = centre;
		return true;
	}

	bool Flight::advance(float dt)
	{
		if (!isActive() || dt <= 0.0f)
			return false;
		time += dt;
		bool touchdown = false;
		if (phase == Phase::Descending && time >= descent_seconds)
		{
			phase = Phase::Landed;
			time -= descent_seconds;
			touchdown = true;
		}
		if (phase == Phase::Landed && time >= landed_seconds)
		{
			phase = Phase::Ascending;
			time -= landed_seconds;
		}
		if (phase == Phase::Ascending && time >= spool_seconds + ascent_seconds)
			reset();
		return touchdown;
	}

	Pose Flight::pose() const
	{
		Pose result;
		if (!isActive())
			return result;
		result.visible = true;
		float height = 0.0f;
		switch (phase)
		{
		case Phase::Descending:
		{
			height = descentHeight(time);
			// The landing burn grows as the shuttle brakes near the deck.
			const float s = std::clamp(time / descent_seconds, 0.0f, 1.0f);
			result.throttle = 0.55f + 0.45f * s;
			break;
		}
		case Phase::Landed:
		{
			// Gradual wind-down (eased), so the plume and the roar die out together.
			const float r = std::max(0.0f, 1.0f - time / shutdown_seconds);
			result.throttle = r * r;
			break;
		}
		case Phase::Ascending:
			height = ascentHeight(time);
			result.throttle = std::min(1.0f, time / spool_seconds);
			break;
		case Phase::Idle:
			break;
		}
		result.height = height;
		result.position.set(pad_centre.x, pad_centre.y + pad_deck_height + height, pad_centre.z);
		return result;
	}
}
