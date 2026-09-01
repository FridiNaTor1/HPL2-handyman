/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "sound/VitaSoundStreamingPolicy.h"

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

#if defined(HPL2_LUX_HELP_FUNCS_SOURCE_PATH) && \
	defined(HPL2_SOUND_ENTITY_DATA_SOURCE_PATH) && \
	defined(HPL2_SOUND_MANAGER_SOURCE_PATH)
	std::string ReadFile(const char* asPath)
	{
		std::ifstream file(asPath);
		std::ostringstream contents;
		contents << file.rdbuf();
		return contents.str();
	}
#endif
}

int main()
{
	using namespace hpl;

	if(!Expect(VitaShouldStreamSound(true, true, false, 1, 1, 1),
		"authored streams must remain streams")) return 1;
	if(!Expect(VitaShouldStreamSound(true, true, true, 1, 1, 1),
		"authored looping streams must remain streams")) return 1;
	if(!Expect(!VitaShouldStreamSound(false, false, false, 9,
		1024UL * 1024UL, 8UL * 1024UL * 1024UL),
		"non-Ogg samples must retain sample playback")) return 1;
	if(!Expect(!VitaShouldStreamSound(false, true, false, 1,
		kVitaSoundStreamCompressedByteThreshold - 1,
		kVitaSoundStreamCompressedByteThreshold - 1),
		"small one-shot Ogg samples must remain resident")) return 1;
	if(!Expect(VitaShouldStreamSound(false, true, false, 1,
		kVitaSoundStreamCompressedByteThreshold,
		kVitaSoundStreamCompressedByteThreshold),
		"large one-shot Ogg sounds must stream")) return 1;
	if(!Expect(!VitaShouldStreamSound(false, true, true, 1,
		kVitaSoundStreamCompressedByteThreshold,
		kVitaSoundStreamCompressedByteThreshold),
		"undeclared looping Ogg sounds must remain resident")) return 1;
	if(!Expect(VitaShouldStreamSound(false, true, false,
		kVitaSoundStreamOneShotVariantThreshold,
		kVitaSoundStreamVariantFileByteFloor,
		kVitaSoundStreamVariantGroupByteThreshold),
		"substantial multi-variant one-shots must avoid aggregate eager decoding"))
		return 1;
	if(!Expect(!VitaShouldStreamSound(false, true, false,
		kVitaSoundStreamOneShotVariantThreshold, 8UL * 1024UL,
		256UL * 1024UL),
		"tiny repeated impacts must remain resident despite a large variant set"))
		return 1;
	if(!Expect(!VitaShouldStreamSound(false, true, true,
		kVitaSoundStreamOneShotVariantThreshold,
		kVitaSoundStreamVariantFileByteFloor,
		kVitaSoundStreamVariantGroupByteThreshold),
		"small looping variant sets must not create many persistent streams"))
		return 1;
	if(!Expect(VitaShouldStreamDirectSound(true) &&
		!VitaShouldStreamDirectSound(false),
		"direct Ogg files must stream without changing other formats")) return 1;

#if defined(HPL2_LUX_HELP_FUNCS_SOURCE_PATH) && \
	defined(HPL2_SOUND_ENTITY_DATA_SOURCE_PATH) && \
	defined(HPL2_SOUND_MANAGER_SOURCE_PATH)
	const std::string helpSource = ReadFile(HPL2_LUX_HELP_FUNCS_SOURCE_PATH);
	if(!Expect(helpSource.find("ShouldStreamSound(aSoundType, sSoundName, false)") !=
		std::string::npos && helpSource.find("PlayGuiStream(sSoundName") !=
		std::string::npos,
		"Vita .snt GUI helpers must honor the shared streaming policy")) return 1;
	const std::string dataSource = ReadFile(HPL2_SOUND_ENTITY_DATA_SOURCE_PATH);
	if(!Expect(dataSource.find("mbLoop &&") != std::string::npos &&
		dataSource.find("mfInterval == 0.0f") != std::string::npos,
		"interval sound preload policy must match non-looping playback")) return 1;
	if(!Expect(dataSource.find("ResolveSoundPath(") != std::string::npos &&
		dataSource.find("SetFileExt(sName, \"ogg\")") == std::string::npos &&
		dataSource.find("SetFileExt(asSoundName, \"ogg\")") ==
			std::string::npos,
		"Vita stream classification must use playback's resolved sound path"))
		return 1;
	const std::string managerSource = ReadFile(HPL2_SOUND_MANAGER_SOURCE_PATH);
	if(!Expect(managerSource.find("cSoundManager::ResolveSoundPath") !=
			std::string::npos &&
		managerSource.find("it = mlstFileFormats.begin()") !=
			std::string::npos &&
		managerSource.find("cString::SetFileExt(asName, *it)") !=
			std::string::npos &&
		managerSource.find("mpFileSearcher->GetFilePath(sCandidate)") !=
			std::string::npos &&
		managerSource.find("if(!ResolveSoundPath(asName, asFilePath))") !=
			std::string::npos &&
		managerSource.find("ResolveSoundPath(asName, asFilePath);") !=
			std::string::npos,
		"sample and stream playback must share one ordered file resolver"))
		return 1;
#endif

	return 0;
}
