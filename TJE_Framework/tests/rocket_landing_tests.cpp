#include "test_harness.h"

#include "game/rocket_landing.h"

#include <cmath>

using namespace rocket_landing;

TEST_CASE("rocket landing: the shuttle comes down onto the deck and touches it once")
{
	Flight flight;
	CHECK(!flight.isActive());
	CHECK(!flight.pose().visible);
	CHECK(flight.start(7, Vector3(10.0f, 0.0f, -4.0f)));
	CHECK(!flight.start(8, Vector3()));            // one flight at a time
	CHECK(flight.getPad() == 7);

	Pose pose = flight.pose();
	CHECK(pose.visible);
	CHECK(std::fabs(pose.height - start_height) < 1e-4f);
	CHECK(pose.throttle > 0.5f);
	CHECK(std::fabs(pose.position.x - 10.0f) < 1e-5f);
	CHECK(std::fabs(pose.position.z + 4.0f) < 1e-5f);

	int touchdowns = 0;
	float last_height = pose.height;
	bool descending_monotonic = true;
	const float dt = 1.0f / 60.0f;
	while (flight.getPhase() == Phase::Descending)
	{
		touchdowns += flight.advance(dt) ? 1 : 0;
		const float height = flight.pose().height;
		descending_monotonic = descending_monotonic && height <= last_height + 1e-5f;
		last_height = height;
	}
	CHECK(descending_monotonic);
	CHECK(touchdowns == 1);
	CHECK(flight.getPhase() == Phase::Landed);
	pose = flight.pose();
	CHECK(std::fabs(pose.height) < 1e-5f);
	CHECK(std::fabs(pose.position.y - pad_deck_height) < 1e-5f);   // feet on the deck
}

TEST_CASE("rocket landing: the descent slows to a stop and the engines cut on the pad")
{
	// Speed near touchdown is far lower than at the start.
	const float early = descentHeight(0.0f) - descentHeight(0.1f);
	const float late = descentHeight(descent_seconds - 0.1f) - descentHeight(descent_seconds);
	CHECK(late < early * 0.01f);
	CHECK(descentHeight(descent_seconds) == 0.0f);

	Flight flight;
	flight.start(1, Vector3());
	flight.advance(descent_seconds + shutdown_seconds + 0.05f);
	CHECK(flight.getPhase() == Phase::Landed);
	CHECK(flight.pose().throttle == 0.0f);
}

TEST_CASE("rocket landing: after its stay the shuttle lifts off and the flight ends")
{
	Flight flight;
	flight.start(1, Vector3());
	CHECK(flight.advance(descent_seconds + 0.01f));                 // touchdown
	CHECK(!flight.advance(landed_seconds));                         // no second touchdown
	CHECK(flight.getPhase() == Phase::Ascending);
	CHECK(flight.pose().height == 0.0f);                            // engines spool up first
	flight.advance(spool_seconds + ascent_seconds * 0.5f);
	CHECK(flight.pose().height > 0.0f);
	CHECK(flight.pose().throttle == 1.0f);
	flight.advance(ascent_seconds);
	CHECK(!flight.isActive());
	CHECK(!flight.pose().visible);
}

TEST_CASE("rocket landing: a paused game (dt = 0) freezes the flight; reset drops it")
{
	Flight flight;
	flight.start(3, Vector3());
	flight.advance(1.0f);
	const float height = flight.pose().height;
	CHECK(!flight.advance(0.0f));
	CHECK(flight.pose().height == height);
	flight.reset();
	CHECK(!flight.isActive());
	CHECK(flight.getPad() == INVALID_BUILDING);
}

TEST_CASE("rocket landing: the engine sound swells as the shuttle comes down and fades on the pad")
{
	Flight flight;
	flight.start(1, Vector3());
	const float high = engineVolume(flight.pose());
	CHECK(high > 0.0f);                                  // audible, but faint, high up
	CHECK(high < 0.15f);
	float last = high;
	bool rising = true;
	for (int i = 0; i < 299; ++i)                        // the whole descent at 60 fps
	{
		flight.advance(1.0f / 60.0f);
		const float volume = engineVolume(flight.pose());
		rising = rising && volume >= last - 1e-5f;
		last = volume;
	}
	CHECK(rising);
	CHECK(last > 0.9f);                                  // loudest just above the deck
	flight.advance(0.02f);                               // touchdown
	float fading = engineVolume(flight.pose());
	bool falling = true;
	for (int i = 0; i < 90; ++i)
	{
		flight.advance(1.0f / 60.0f);
		const float volume = engineVolume(flight.pose());
		falling = falling && volume <= fading + 1e-5f;
		fading = volume;
	}
	CHECK(falling);
	CHECK(fading == 0.0f);                               // silent once the engines are off
	CHECK(engineVolume(Pose()) == 0.0f);
	CHECK(enginePitch(flight.pose()) < enginePitch(Pose{ true, Vector3(), 0.0f, 1.0f }));
}
