/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#ifndef HPL2_WORLD_HEADER_PATH
#error HPL2_WORLD_HEADER_PATH must name World.h
#endif
#ifndef HPL2_WORLD_SOURCE_PATH
#error HPL2_WORLD_SOURCE_PATH must name World.cpp
#endif
#ifndef HPL2_MAIN_MENU_SOURCE_PATH
#error HPL2_MAIN_MENU_SOURCE_PATH must name LuxMainMenu.cpp
#endif

namespace
{
	bool Expect(bool abCondition, const char* apMessage)
	{
		if(abCondition) return true;
		std::cerr << apMessage << '\n';
		return false;
	}

	std::string ReadFile(const char* apPath)
	{
		std::ifstream file(apPath, std::ios::in | std::ios::binary);
		std::ostringstream contents;
		contents << file.rdbuf();
		return contents.str();
	}

	size_t CountOccurrences(const std::string& asText,
		const std::string& asNeedle)
	{
		size_t count = 0;
		std::string::size_type position = 0;
		while((position = asText.find(asNeedle, position)) !=
			std::string::npos)
		{
			++count;
			position += asNeedle.size();
		}
		return count;
	}
}

int main()
{
	const std::string worldHeader = ReadFile(HPL2_WORLD_HEADER_PATH);
	const std::string worldSource = ReadFile(HPL2_WORLD_SOURCE_PATH);
	const std::string menuSource = ReadFile(HPL2_MAIN_MENU_SOURCE_PATH);
	const std::string menuDisableCall =
		"mpBgWorld->SetPhysicsUpdateActive(false);";
	const std::string::size_type menuDisablePosition =
		menuSource.find(menuDisableCall);
	const std::string::size_type menuConditionPosition =
		menuDisablePosition == std::string::npos ? std::string::npos :
		menuSource.rfind("if(", menuDisablePosition);
	const std::string menuCondition =
		menuConditionPosition == std::string::npos ||
		menuDisablePosition - menuConditionPosition > 256 ? std::string() :
		menuSource.substr(menuConditionPosition,
			menuDisablePosition - menuConditionPosition);

	if(!Expect(worldHeader.find("SetPhysicsUpdateActive(bool abActive)") !=
			std::string::npos &&
		worldHeader.find("bool mbPhysicsUpdateActive;") != std::string::npos,
		"Vita worlds must expose a per-world physics update gate")) return 1;
	if(!Expect(worldSource.find("mbPhysicsUpdateActive = true;") !=
			std::string::npos &&
		CountOccurrences(worldSource,
			"&& mbPhysicsUpdateActive") == 2,
		"normal and pre-update physics must default on and share the gate"))
		return 1;
	if(!Expect(worldSource.find("UpdateEntities(afTimeStep);") !=
			std::string::npos &&
		worldSource.find("UpdateParticles(afTimeStep);") !=
			std::string::npos &&
		worldSource.find("UpdateLights(afTimeStep);") != std::string::npos &&
		worldSource.find("UpdateSoundEntities(afTimeStep);") !=
			std::string::npos,
		"the physics gate must not pause visible or audible world animation"))
		return 1;
	if(!Expect(CountOccurrences(menuSource, menuDisableCall) == 1 &&
		menuDisablePosition != std::string::npos &&
		menuCondition.find("gpBase->mbPTestActivated == false") !=
			std::string::npos &&
		menuCondition.find(
			"cString::ToLowerCase(sBGWorldFile) == \"menu_bg.map\"") !=
			std::string::npos,
		"only the verified retail main-menu background should disable Vita physics"))
		return 1;

	return 0;
}
