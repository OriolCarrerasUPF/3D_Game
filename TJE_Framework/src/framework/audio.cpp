#include "audio.h"

std::map<std::string, Audio*> Audio::sAudiosLoaded;
std::vector<HSTREAM> Audio::sStreams;
bool Audio::s_initialized = false;

Audio::Audio()
{
	sample = 0;
}

Audio::~Audio()
{
	if (sample && s_initialized)
		BASS_SampleFree(sample);
	sample = 0;
}

// Use "BASS_SAMPLE_LOOP" in flags to play audio as a loop
bool Audio::load(const std::string& filename, uint8_t flags)
{
	sample = BASS_SampleLoad(
		false,  				// From internal memory
		filename.c_str(),		// Filepath
		0,						// Offset
		0,						// Length
		3,						// Max playbacks
		flags					// Flags
	);

	return sample != 0;
}

HCHANNEL Audio::play(float volume)
{
	// Store sample channel in handler
	HCHANNEL channel = BASS_SampleGetChannel(sample, 0);
	if (!channel)
		return 0;

	// Change channel volume
	BASS_ChannelSetAttribute(channel, BASS_ATTRIB_VOL, volume);

	// Play channel
	if (!BASS_ChannelPlay(channel, true))
		return 0;

	return channel;
}

bool Audio::Init()
{
	if (s_initialized)
		return true;
	// No device, no driver or a device already in use: the game runs without sound.
	s_initialized = BASS_Init(-1, 44100, 0, 0, NULL) != FALSE;
	return s_initialized;
}

void Audio::Destroy()
{
	// Free the streams and samples while BASS is still running, then close it.
	if (s_initialized)
		for (HSTREAM stream : sStreams)
			BASS_StreamFree(stream);
	sStreams.clear();
	for (auto& entry : sAudiosLoaded)
		delete entry.second;   // nullptr entries (missing files) are fine to delete
	sAudiosLoaded.clear();
	if (s_initialized)
		BASS_Free();
	s_initialized = false;
}

Audio* Audio::Get(const std::string& filename, uint8_t flags)
{
	if (!s_initialized)
		return nullptr;

	std::map<std::string, Audio*>::iterator it = sAudiosLoaded.find(filename);
	if (it != sAudiosLoaded.end())
		return it->second;

	Audio* audio = new Audio();
	if (!audio->load(filename, flags))
	{
		std::cerr << "Audio: could not load '" << filename << "' (BASS error " << BASS_ErrorGetCode() << ")" << std::endl;
		delete audio;
		audio = nullptr;   // remembered: not searched again
	}
	sAudiosLoaded[filename] = audio;

	return audio;
}

HCHANNEL Audio::Play(const std::string& filename, float volume, uint8_t flags)
{
	Audio* audio = Audio::Get(filename, flags);

	if (!audio) {
		return 0;
	}

	return audio->play(volume);
}

// Make sure the sample has been loaded using "BASS_SAMPLE_3D" flag
HCHANNEL Audio::Play3D(const std::string& filename, Vector3 pos, float volume)
{
	Audio* audio = Audio::Get(filename, BASS_SAMPLE_3D);

	if (!audio) {
		return 0;
	}

	HCHANNEL channel = audio->play(volume);
	if (!channel)
		return 0;

	// Set audio position in space
	BASS_3DVECTOR bass_position = { pos.x, pos.y, pos.z };
	BASS_ChannelSet3DPosition(channel, &bass_position, NULL, NULL);

	// Apply changes to 3D system
	BASS_Apply3D();

	return channel;
}

bool Audio::ChangeVolume(HCHANNEL channel, float volume)
{
	return s_initialized && channel && BASS_ChannelSetAttribute(channel, BASS_ATTRIB_VOL, volume) != FALSE;
}

void Audio::UpdateListener3D(Vector3 position, Vector3 front, Vector3 up)
{
	if (!s_initialized)
		return;
	BASS_3DVECTOR b_pos(position.x, position.y, position.z);
	BASS_3DVECTOR b_front(front.x, front.y, front.z);
	BASS_3DVECTOR b_top(up.x, up.y, up.z);

	BASS_Set3DPosition(&b_pos, NULL, &b_front, &b_top);

	// Apply changes to 3D system
	BASS_Apply3D();
}

bool Audio::Stop(HCHANNEL channel)
{
	return s_initialized && channel && BASS_ChannelStop(channel) != FALSE;
}

HSTREAM Audio::PlayStream(const std::string& filename, float volume, bool loop)
{
	if (!s_initialized)
		return 0;
	// Read from the file while playing; BASS_SAMPLE_LOOP restarts it seamlessly at the end.
	const HSTREAM stream = BASS_StreamCreateFile(FALSE, filename.c_str(), 0, 0, loop ? BASS_SAMPLE_LOOP : 0);
	if (!stream)
	{
		std::cerr << "Audio: could not stream '" << filename << "' (BASS error " << BASS_ErrorGetCode() << ")" << std::endl;
		return 0;
	}
	BASS_ChannelSetAttribute(stream, BASS_ATTRIB_VOL, volume);
	if (!BASS_ChannelPlay(stream, FALSE))
	{
		BASS_StreamFree(stream);
		return 0;
	}
	sStreams.push_back(stream);
	return stream;
}

void Audio::StopStream(HSTREAM stream)
{
	if (!stream)
		return;
	for (std::size_t i = 0; i < sStreams.size(); ++i)
		if (sStreams[i] == stream)
		{
			if (s_initialized)
				BASS_StreamFree(stream);   // stops it too
			sStreams.erase(sStreams.begin() + static_cast<std::ptrdiff_t>(i));
			return;
		}
}
