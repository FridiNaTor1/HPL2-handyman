/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "resources/FileSearcherPathPolicy.h"

#include <cstdlib>
#include <iostream>
#include <string>

namespace
{
	int gFailures = 0;

	void Check(bool abCondition, const char* apMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << apMessage << '\n';
		++gFailures;
	}

	void CheckCanonical(const std::string& asInput,
		const std::string& asExpected, const char* apMessage)
	{
		std::string sActual;
		const bool bValid =
			hpl::FileSearcherPathPolicy::CanonicalizeResourceQuery(
				asInput, sActual);
		Check(bValid, apMessage);
		Check(sActual == asExpected, apMessage);
	}

	void CheckMissing(const std::string& asInput, const char* apMessage)
	{
		std::string sActual("sentinel");
		const bool bValid =
			hpl::FileSearcherPathPolicy::CanonicalizeResourceQuery(
				asInput, sActual);
		Check(!bValid, apMessage);
		Check(sActual.empty(), apMessage);
	}

	void TestCanonicalQueries()
	{
		std::string sTraversal;
		for(int i = 0; i < 779; ++i) sTraversal += "../";
		sTraversal +=
			"custom_stories/Simulacrum/sounds/amb/ambience_swoop.snt";
		CheckCanonical(sTraversal,
			"custom_stories/Simulacrum/sounds/amb/ambience_swoop.snt",
			"779 leading traversals collapse to the resource suffix");

		CheckCanonical(
			"custom_stories/Simulacrum/particles/./temporary/../portal.ps",
			"custom_stories/Simulacrum/particles/portal.ps",
			"current and internal parent components collapse");
		CheckCanonical("textures\\decals//blood/../blood_pool01.mat",
			"textures/decals/blood_pool01.mat",
			"mixed and repeated separators normalize");
		CheckCanonical("sounds/ambience/ambience_voice_3d.snt",
			"sounds/ambience/ambience_voice_3d.snt",
			"normal resource paths remain unchanged");

		CheckCanonical(
			"C:\\Program Files (x86)\\GalaxyClient\\Games\\Amnesia - The Dark Descent\\lights\\death_01.png",
			"C:/Program Files (x86)/GalaxyClient/Games/Amnesia - The Dark Descent/lights/death_01.png",
			"absolute Windows development paths retain their suffix");
		CheckCanonical(
			"/Applications/Amnesia.app/Contents/Resources/custom_stories/Simulacrum/maps/01_Interior.map",
			"/Applications/Amnesia.app/Contents/Resources/custom_stories/Simulacrum/maps/01_Interior.map",
			"absolute macOS development paths remain absolute");

		CheckMissing("../../../../", "traversal-only query is missing");
		CheckMissing("../../foo/..", "query ending at a parent directory is missing");
		CheckMissing("folder/.", "query ending at the current directory is missing");
		CheckMissing("folder/", "query with no basename is missing");
		CheckMissing("C:/", "drive root has no basename");
		CheckMissing("", "empty query is missing");
	}

	void TestMetadataFiltering()
	{
		using hpl::FileSearcherPathPolicy::IsMetadataJunkDirectoryName;
		using hpl::FileSearcherPathPolicy::IsMetadataJunkFileName;

		Check(IsMetadataJunkFileName(std::string("._mesh.ent")),
			"AppleDouble file is filtered");
		Check(IsMetadataJunkFileName(std::string("assets/._mesh.ent")),
			"AppleDouble leaf in a path is filtered");
		Check(IsMetadataJunkFileName(std::string(".DS_Store")),
			"Finder metadata file is filtered");
		Check(!IsMetadataJunkFileName(std::string(".DS_Store.png")),
			"ordinary similarly named file is retained");
		Check(!IsMetadataJunkFileName(std::string("mesh._backup.ent")),
			"AppleDouble marker must begin the leaf");

		Check(IsMetadataJunkDirectoryName(std::string("__MACOSX")),
			"archive metadata directory is filtered");
		Check(IsMetadataJunkDirectoryName(std::wstring(L"archive/__MACOSX/")),
			"wide metadata directory path is filtered");
		Check(!IsMetadataJunkDirectoryName(std::string("__MACOSX_assets")),
			"ordinary similarly named directory is retained");
		Check(!IsMetadataJunkFileName(std::wstring(L"regular.mat")),
			"wide ordinary file name is retained");
	}
}

int main()
{
	TestCanonicalQueries();
	TestMetadataFiltering();
	if(gFailures != 0)
	{
		std::cerr << gFailures <<
			" FileSearcher path policy test(s) failed\n";
		return EXIT_FAILURE;
	}

	std::cout << "FileSearcher path policy tests passed\n";
	return EXIT_SUCCESS;
}
