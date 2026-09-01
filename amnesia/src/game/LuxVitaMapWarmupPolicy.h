/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_VITA_MAP_WARMUP_POLICY_H
#define LUX_VITA_MAP_WARMUP_POLICY_H

#include <string>

/**
 * Returns at most one small particle resource whose authored first use is
 * known to happen during visible gameplay. This is deliberately a closed
 * retail-map allowlist: broad script scanning or Custom Story preloading can
 * retain an unbounded amount of material and texture data on Vita.
 */
inline const char* LuxVitaMapEntryParticleWarmup(
	const std::string& asMapName, bool abCustomStory)
{
	if(abCustomStory) return NULL;
	if(asMapName == "00_rainy_hall") return "ps_rose_petals.ps";
	return NULL;
}

/**
 * Returns the bounded set of retail sound-entity descriptors first referenced
 * by Rainy Hall's visible wake-up timers. The caller deliberately loads only
 * the .snt descriptor. It does not decode or retain the selected Ogg data, so
 * this warm-up cannot retain decoded PCM or a decoder buffer per variant.
 */
inline const char* LuxVitaMapEntrySoundDescriptorWarmup(
	const std::string& asMapName, bool abCustomStory, unsigned int alIndex)
{
	if(abCustomStory || asMapName != "00_rainy_hall") return NULL;

	static const char* const kRainyHallSoundDescriptors[] =
	{
		"react_sigh.snt",
		"player_climb.snt",
		"general_thunder.snt"
	};
	static const unsigned int kDescriptorCount =
		sizeof(kRainyHallSoundDescriptors) /
		sizeof(kRainyHallSoundDescriptors[0]);
	return alIndex < kDescriptorCount
		? kRainyHallSoundDescriptors[alIndex] : NULL;
}

#endif // LUX_VITA_MAP_WARMUP_POLICY_H
