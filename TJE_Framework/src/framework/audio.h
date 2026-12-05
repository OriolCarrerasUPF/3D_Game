#pragma once

// BASS audio wrapper of the framework, corrected in P11 (plan P11 item 7):
// * Init() may fail (no audio device, missing driver): the game keeps running and every
//   Play() is a silent no-op that returns 0. isAvailable() says whether sound works.
// * A sample that cannot be loaded is remembered as missing, so a missing file is not
//   searched for again on every Play() and no Audio object leaks.
// * Destroy() frees every cached sample before BASS_Free(), so nothing is freed twice or
//   after BASS has shut down; it can be called more than once.
// * ChangeVolume() / Stop() report BASS's own TRUE/FALSE result (they used to compare it
//   with the BASS_OK error code and always returned false).
// Background music: PlayStream() streams a long file (WAV, MP3, OGG) from disk while it
// plays instead of decoding it all into memory like the short samples, optionally looped
// without a gap. Streams play mixed with every sample, so effects never interrupt music.

#include "framework/extra/bass.h"
#include "includes.h"
#include "framework.h"

#include <map>
#include <string>
#include <vector>

class Audio {
private:

	// Handler for BASS_SampleLoad
	HSAMPLE sample;

	// Load sample from disk
	bool load(const std::string& filename, uint8_t flags = 0);

	// Play audio and return the channel
	HCHANNEL play(float volume = 1.0f);

	// Map to store audios loaded (nullptr = the file could not be loaded)
	static std::map<std::string, Audio*> sAudiosLoaded;
	static std::vector<HSTREAM> sStreams;   // streams still open (freed by StopStream / Destroy)
	static bool s_initialized;

public:

	Audio();
	~Audio();
	Audio(const Audio&) = delete;
	Audio& operator=(const Audio&) = delete;

	// Initialize BASS (default device). False when there is no usable audio device.
	static bool Init();
	static bool isAvailable() { return s_initialized; }

	// Free every cached sample, then close BASS
	static void Destroy();

	// Get from manager map (nullptr if audio is unavailable or the file cannot be loaded)
	static Audio* Get(const std::string& filename, uint8_t flags = 0);

	// Play Manager API (0 when nothing is played)
	static HCHANNEL Play(const std::string& filename, float volume = 1.0f, uint8_t flags = 0);
	static HCHANNEL Play3D(const std::string& filename, Vector3 position, float volume = 1.0f);
	static bool ChangeVolume(HCHANNEL channel, float volume);
	static void UpdateListener3D(Vector3 position, Vector3 front, Vector3 up);

	// Stop sounds
	static bool Stop(HCHANNEL channel);

	// Streamed playback for music (0 when nothing is played: no device or missing file).
	static HSTREAM PlayStream(const std::string& filename, float volume = 1.0f, bool loop = true);
	// Stops and frees a stream returned by PlayStream (safe with 0).
	static void StopStream(HSTREAM stream);
};
