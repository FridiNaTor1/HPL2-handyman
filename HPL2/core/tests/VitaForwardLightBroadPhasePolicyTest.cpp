/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "graphics/VitaForwardLightBroadPhasePolicy.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#ifndef HPL2_VITA_FORWARD_SOURCE_PATH
#error HPL2_VITA_FORWARD_SOURCE_PATH must identify RendererVitaForward.cpp
#endif

namespace
{
	int gFailures = 0;

	void Check(bool abCondition, const char *apMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << apMessage << '\n';
		++gFailures;
	}

	std::string ReadRendererSource()
	{
		std::ifstream input(HPL2_VITA_FORWARD_SOURCE_PATH,
			std::ios::in | std::ios::binary);
		std::ostringstream source;
		source << input.rdbuf();
		Check(input.good() || input.eof(),
			"RendererVitaForward.cpp can be read");
		return source.str();
	}

	void TestConservativeBounds()
	{
		using namespace hpl;
		int stableIdentity = 7;
		const cVitaForwardLightBroadPhaseEntry entry =
			VitaForwardMakeLightBroadPhaseEntry(&stableIdentity,
				2.0f, 3.0f, 4.0f, 5.0f, 11);
		Check(entry.mpStableId == &stableIdentity &&
			entry.mlStableOrder == 11,
			"light identity and authored order are retained");
		Check(entry.mfMinX == -3.0f && entry.mfMaxX == 7.0f &&
			entry.mfMinY == -2.0f && entry.mfMaxY == 8.0f &&
			entry.mfMinZ == -1.0f && entry.mfMaxZ == 9.0f,
			"radius sphere produces a conservative three-axis AABB");
		Check(VitaForwardLightBroadPhaseMayIntersectObject(entry,
			7.0f, 9.0f, 8.0f, 10.0f, 9.0f, 11.0f),
			"touching bounds are retained for the exact intersection test");
		Check(!VitaForwardLightBroadPhaseMayIntersectObject(entry,
			7.01f, 9.0f, -1.0f, 1.0f, -1.0f, 1.0f),
			"a disjoint X interval is rejected");
		Check(!VitaForwardLightBroadPhaseMayIntersectObject(entry,
			0.0f, 1.0f, 8.01f, 10.0f, 0.0f, 1.0f),
			"a disjoint Y interval is rejected");
		Check(!VitaForwardLightBroadPhaseMayIntersectObject(entry,
			0.0f, 1.0f, 0.0f, 1.0f, 9.01f, 11.0f),
			"a disjoint Z interval is rejected");

		const cVitaForwardLightBroadPhaseEntry clamped =
			VitaForwardMakeLightBroadPhaseEntry(&stableIdentity,
				1.0f, 2.0f, 3.0f, -4.0f, 0);
		Check(clamped.mfMinX == 1.0f && clamped.mfMaxX == 1.0f,
			"negative radii fail closed to a point envelope");
	}

	void TestSpatialSortAndStableRestoration()
	{
		using namespace hpl;
		int identities[4] = { 0, 1, 2, 3 };
		std::vector<cVitaForwardLightBroadPhaseEntry> entries;
		entries.push_back(VitaForwardMakeLightBroadPhaseEntry(
			&identities[0], 8.0f, 0.0f, 0.0f, 1.0f, 0));
		entries.push_back(VitaForwardMakeLightBroadPhaseEntry(
			&identities[1], 1.0f, 0.0f, 0.0f, 2.0f, 1));
		entries.push_back(VitaForwardMakeLightBroadPhaseEntry(
			&identities[2], 2.0f, 30.0f, 0.0f, 2.0f, 2));
		entries.push_back(VitaForwardMakeLightBroadPhaseEntry(
			&identities[3], 0.0f, 0.0f, 0.0f, 1.0f, 3));
		std::sort(entries.begin(), entries.end(),
			cVitaForwardLightBroadPhaseMinXLess());

		std::vector<const cVitaForwardLightBroadPhaseEntry*> candidates;
		for(size_t i = 0; i < entries.size(); ++i)
		{
			if(VitaForwardLightBroadPhaseStartsAfterObject(entries[i], 2.5f))
				break;
			if(VitaForwardLightBroadPhaseMayIntersectObject(entries[i],
				0.5f, 2.5f, -1.0f, 1.0f, -1.0f, 1.0f))
				candidates.push_back(&entries[i]);
		}
		Check(candidates.size() == 2,
			"X cutoff plus Y/Z rejection retain only conservative candidates");
		std::sort(candidates.begin(), candidates.end(),
			cVitaForwardLightBroadPhaseStableOrderLess());
		Check(candidates.size() == 2 &&
			candidates[0]->mlStableOrder == 1 &&
			candidates[1]->mlStableOrder == 3,
			"candidate processing restores the world's authored order");
	}

	void TestRendererIntegration()
	{
		const std::string source = ReadRendererSource();
		const std::string::size_type build =
			source.find("void cRendererVitaForward::BuildFrameLightLists");
		const std::string::size_type score =
			source.find("float cRendererVitaForward::CalculateLightScore", build);
		const std::string buildBody =
			build != std::string::npos && score != std::string::npos
				? source.substr(build, score - build) : std::string();
		Check(buildBody.find("LightPotentialRadius(pLight)") !=
				std::string::npos &&
			buildBody.find("VitaForwardMakeLightBroadPhaseEntry") !=
				std::string::npos &&
			buildBody.find("cVitaForwardLightBroadPhaseMinXLess") !=
				std::string::npos,
			"frame setup builds and sorts conservative potential envelopes");

		const std::string::size_type select =
			source.find("void cRendererVitaForward::SelectLightsForObject");
		const std::string::size_type upload =
			source.find("void cRendererVitaForward::UploadObjectLights", select);
		const std::string selectBody =
			select != std::string::npos && upload != std::string::npos
				? source.substr(select, upload - select) : std::string();
		const std::string::size_type broadReject = selectBody.find(
			"VitaForwardLightBroadPhaseMayIntersectObject");
		const std::string::size_type stableSort = selectBody.find(
			"cVitaForwardLightBroadPhaseStableOrderLess");
		const std::string::size_type exactTest = selectBody.find(
			"LightSelectionIntersects(pLight, apObject)");
		Check(broadReject != std::string::npos &&
			stableSort != std::string::npos && exactTest != std::string::npos &&
			broadReject < stableSort && stableSort < exactTest,
			"broad candidates restore stable order before the unchanged exact test");
		Check(selectBody.find("pBroadPhaseEntry->mlStableOrder") !=
			std::string::npos,
			"light-slot tie breaking retains original world order");
	}
}

int main()
{
	TestConservativeBounds();
	TestSpatialSortAndStableRestoration();
	TestRendererIntegration();
	if(gFailures != 0)
	{
		std::cerr << gFailures <<
			" Vita forward light broad-phase policy test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita forward light broad-phase policy tests passed\n";
	return EXIT_SUCCESS;
}
