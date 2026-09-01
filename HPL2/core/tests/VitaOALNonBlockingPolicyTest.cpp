/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "../../dependencies/OALWrapper/include/OALWrapper/OAL_NonBlockingSourcePolicy.h"
#include "sound/VitaSoundStartPolicy.h"

#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace
{
	bool Expect(bool abCondition, const char* asMessage)
	{
		if(abCondition) return true;
		std::cerr << asMessage << '\n';
		return false;
	}

	std::string ReadFile(const char* apPath)
	{
		std::ifstream file(apPath, std::ios::in | std::ios::binary);
		std::ostringstream contents;
		contents << file.rdbuf();
		return contents.str();
	}

	std::size_t Count(const std::string& asText, const std::string& asNeedle)
	{
		std::size_t count = 0;
		std::size_t offset = 0;
		while((offset = asText.find(asNeedle, offset)) != std::string::npos)
		{
			++count;
			offset += asNeedle.size();
		}
		return count;
	}
}

int main()
{
	if(!Expect(OAL_ResolveNonBlockingIsPlaying(true, true),
		"a known playing source must remain playing")) return 1;
	if(!Expect(!OAL_ResolveNonBlockingIsPlaying(true, false),
		"a known stopped source must report stopped")) return 1;
	if(!Expect(OAL_ResolveNonBlockingIsPlaying(false, false) &&
		OAL_ResolveNonBlockingIsPlaying(false, true),
		"a contended source must conservatively defer teardown")) return 1;
	const int maximumRetries = hpl::VitaSoundStartMaximumRetryCount();
	if(!Expect(maximumRetries > 0 &&
		hpl::VitaSoundStartShouldRetry(true, false, true, 0) &&
		hpl::VitaSoundStartShouldRetry(
			true, false, true, maximumRetries - 1) &&
		!hpl::VitaSoundStartShouldRetry(
			true, false, true, maximumRetries) &&
		!hpl::VitaSoundStartShouldRetry(true, true, true, 0) &&
		!hpl::VitaSoundStartShouldRetry(false, false, true, 0) &&
		!hpl::VitaSoundStartShouldRetry(true, false, false, 0) &&
		!hpl::VitaSoundStartShouldRetry(true, false, true, -1),
		"only bounded unavailable-channel retries for non-looping main sounds may be deferred")) return 1;
	if(!Expect(hpl::VitaSoundStartRetryDelaySeconds() > 0.0f &&
		hpl::VitaSoundStartRetryDelaySeconds() <= 0.05f,
		"the deferred start retry must use a short, bounded backoff")) return 1;

	const std::string manager = ReadFile(HPL2_OAL_SOURCE_MANAGER_PATH);
	if(!Expect(manager.find("TryLockSourceForUpdate") != std::string::npos &&
		manager.find("pSource->TryLock()") != std::string::npos &&
		manager.find("pSource->GetRefCount()") != std::string::npos,
		"eventual updates must validate the packed handle under a nonblocking source lock"))
	{
		return 1;
	}
	const std::size_t allocationStart =
		manager.find("cOAL_SourceManager::TryLockAvailableSource");
	const std::size_t allocationEnd =
		manager.find("cOAL_SourceManager::TryLockSourceForUpdate", allocationStart);
	if(!Expect(allocationStart != std::string::npos &&
		allocationEnd != std::string::npos && allocationEnd > allocationStart,
		"the Vita allocator must have a distinct nonblocking implementation"))
	{
		return 1;
	}
	const std::string allocation = manager.substr(
		allocationStart, allocationEnd - allocationStart);
	if(!Expect(allocation.find("pCandidate->TryLock()") != std::string::npos &&
		allocation.find("pCandidate->GetSourceStatus()") != std::string::npos &&
		allocation.find("return pCandidate;") != std::string::npos &&
		allocation.find("pCandidate->Lock()") == std::string::npos,
		"availability scans must skip worker-owned sources and return the winner locked"))
	{
		return 1;
	}

	const std::string device = ReadFile(HPL2_OAL_DEVICE_SOURCE_PATH);
	if(!Expect(Count(device, "TryLockAvailableSource") == 2 &&
		Count(device, "if(!bSourceLocked)") == 2,
		"sample and stream starts must bind the prelocked source without reacquiring it"))
	{
		return 1;
	}

	const std::string playback = ReadFile(HPL2_OAL_PLAYBACK_SOURCE_PATH);
	if(!Expect(playback.find("OAL_Source_TrySetGain") != std::string::npos &&
		playback.find("OAL_Source_TrySetPitch") != std::string::npos &&
		playback.find("OAL_Source_TrySetAttributes") != std::string::npos &&
		playback.find("OAL_Source_TrySetPriority") != std::string::npos &&
		playback.find("OAL_Source_TrySetPaused") != std::string::npos &&
		playback.find("OAL_Source_TrySetLoop") != std::string::npos,
		"Vita eventual source mutations must use nonblocking wrappers"))
	{
		return 1;
	}

	const std::string channel = ReadFile(HPL2_OPENAL_CHANNEL_SOURCE_PATH);
	if(!Expect(channel.find("FlushVitaPendingState") != std::string::npos &&
		channel.find("OAL_Source_TrySetAttributes") != std::string::npos &&
		Count(channel, "OAL_Source_TrySetPaused") >= 2 &&
		Count(channel, "OAL_Source_TrySetLoop") >= 2 &&
		channel.find("mbVitaPausedApplied = true") != std::string::npos &&
		channel.find("mbVitaLoopingApplied = true") != std::string::npos &&
		channel.find("mbVitaPriorityApplied = true") != std::string::npos &&
		channel.find("mbVitaPriorityApplied = false") == std::string::npos &&
		channel.find("return mlVitaPriorityValue;") != std::string::npos &&
		channel.find("if(!bApplied) return") != std::string::npos,
		"post-bind Vita setup must remain nonblocking and pending for a later update"))
	{
		return 1;
	}
	if(!Expect(channel.find("OAL_Source_Stop ( mlChannel )") !=
			std::string::npos &&
		channel.find("OAL_Source_SetPaused ( mlChannel, abX )") !=
			std::string::npos,
		"lifetime teardown must remain blocking and desktop pause behavior unchanged"))
	{
		return 1;
	}
	const std::size_t pauseStart = channel.find(
		"void cOpenALSoundChannel::SetPaused(bool abX)");
	const std::size_t pauseEnd = channel.find(
		"void cOpenALSoundChannel::SetSpeed", pauseStart);
	if(!Expect(pauseStart != std::string::npos &&
		pauseEnd != std::string::npos && pauseEnd > pauseStart,
		"the channel pause implementation must be inspectable")) return 1;
	const std::string pause = channel.substr(
		pauseStart, pauseEnd - pauseStart);
	const std::size_t pendingUnpause = pause.find(
		"mbVitaPausedApplied = false");
	const std::size_t orderedFlush = pause.find(
		"FlushVitaPendingState()", pendingUnpause);
	if(!Expect(Count(pause, "mbPaused = abX;") == 1 &&
		pause.find("if(mbPaused)") != std::string::npos &&
		pause.find("OAL_Source_TrySetPaused(mlChannel, true)") !=
			std::string::npos &&
		pendingUnpause != std::string::npos &&
		orderedFlush != std::string::npos && orderedFlush > pendingUnpause,
		"pause must be urgent while unpause remains pending until the ordered flush"))
	{
		return 1;
	}

	const std::string entity = ReadFile(HPL2_SOUND_ENTITY_SOURCE_PATH);
	if(!Expect(entity.find("aType == eSoundEntityType_Main") !=
			std::string::npos &&
		entity.find("VitaSoundStartShouldRetry(") !=
			std::string::npos &&
		entity.find("++mlVitaSoundStartRetryCount") != std::string::npos &&
		entity.find("mlVitaSoundStartRetryCount = 0") != std::string::npos &&
		entity.find("mfSleepCount = VitaSoundStartRetryDelaySeconds()") !=
			std::string::npos,
		"temporarily unavailable Vita one-shots must use a resettable bounded retry"))
	{
		return 1;
	}

	return 0;
}
