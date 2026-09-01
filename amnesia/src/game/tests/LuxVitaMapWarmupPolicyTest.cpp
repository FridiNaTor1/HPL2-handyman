/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxVitaMapWarmupPolicy.h"

#include <cstring>

#define CHECK(aCondition) do { if(!(aCondition)) return __LINE__; } while(false)

int main()
{
	const char* rainyHall = LuxVitaMapEntryParticleWarmup(
		"00_rainy_hall", false);
	CHECK(rainyHall != NULL);
	CHECK(std::strcmp(rainyHall, "ps_rose_petals.ps") == 0);

	CHECK(LuxVitaMapEntryParticleWarmup("00_rainy_hall", true) == NULL);
	CHECK(LuxVitaMapEntryParticleWarmup("01_old_archives", false) == NULL);
	CHECK(LuxVitaMapEntryParticleWarmup("00_Rainy_Hall", false) == NULL);

	const char* sound = LuxVitaMapEntrySoundDescriptorWarmup(
		"00_rainy_hall", false, 0);
	CHECK(sound != NULL);
	CHECK(std::strcmp(sound, "react_sigh.snt") == 0);
	sound = LuxVitaMapEntrySoundDescriptorWarmup(
		"00_rainy_hall", false, 1);
	CHECK(sound != NULL);
	CHECK(std::strcmp(sound, "player_climb.snt") == 0);
	sound = LuxVitaMapEntrySoundDescriptorWarmup(
		"00_rainy_hall", false, 2);
	CHECK(sound != NULL);
	CHECK(std::strcmp(sound, "general_thunder.snt") == 0);

	CHECK(LuxVitaMapEntrySoundDescriptorWarmup(
		"00_rainy_hall", false, 3) == NULL);
	CHECK(LuxVitaMapEntrySoundDescriptorWarmup(
		"00_rainy_hall", true, 0) == NULL);
	CHECK(LuxVitaMapEntrySoundDescriptorWarmup(
		"01_old_archives", false, 0) == NULL);
	CHECK(LuxVitaMapEntrySoundDescriptorWarmup(
		"00_Rainy_Hall", false, 0) == NULL);

	return 0;
}
