/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_VITA_AUDIO_POLICY_H
#define LUX_VITA_AUDIO_POLICY_H

// Keep this policy independent of engine and VitaSDK headers so its persisted
// configuration values can be checked by the host-side policy test.
struct cLuxVitaAudioSettings
{
	cLuxVitaAudioSettings()
		: mlStreamBufferCount(2), mlStreamBufferSize(64 * 1024),
		  mbScriptSoundPreloadEnabled(false)
	{
	}

	int mlStreamBufferCount;
	int mlStreamBufferSize;
	bool mbScriptSoundPreloadEnabled;
};

inline cLuxVitaAudioSettings LuxVitaFixedAudioSettings()
{
	return cLuxVitaAudioSettings();
}

#endif
