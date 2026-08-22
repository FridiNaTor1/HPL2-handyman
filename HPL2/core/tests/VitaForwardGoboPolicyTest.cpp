/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "graphics/VitaForwardGoboPolicy.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#ifndef HPL2_LIGHT_SPOT_SOURCE_PATH
#error HPL2_LIGHT_SPOT_SOURCE_PATH must identify LightSpot.cpp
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

	hpl::cVitaForwardGoboEligibilityMetadata EligibleMetadata()
	{
		hpl::cVitaForwardGoboEligibilityMetadata metadata;
		metadata.mLightKind = hpl::eVitaForwardGoboLightKind_Spot;
		metadata.mTextureKind = hpl::eVitaForwardGoboTextureKind_2D;
		metadata.mbLightVisible = true;
		metadata.mbSelectedForObject = true;
		metadata.mbProjectionReady = true;
		metadata.mbTextureReady = true;
		metadata.mbProgramReady = true;
		return metadata;
	}

	void TestTextureUnitBudget()
	{
		using namespace hpl;
		Check(kVitaForwardGoboTextureUnit == 7,
			"the gobo occupies the last engine texture unit");
		Check(kVitaForwardGoboRequiredTextureUnits == 8,
			"the gobo path declares all eight required units");
		Check(!VitaForwardGoboSupported(-1) &&
			!VitaForwardGoboSupported(7) && VitaForwardGoboSupported(8) &&
			VitaForwardGoboSupported(16),
			"capability admission rejects fewer than eight fragment units");
	}

	void TestEligibilityFailsClosed()
	{
		using namespace hpl;
		cVitaForwardGoboEligibilityMetadata metadata;
		Check(!VitaForwardSpotGoboEligible(metadata, 8),
			"default metadata is ineligible");

		metadata = EligibleMetadata();
		Check(VitaForwardSpotGoboEligible(metadata, 8),
			"complete selected spotlight metadata is eligible");
		Check(!VitaForwardSpotGoboEligible(metadata, 7),
			"complete metadata still respects the sampler budget");

		metadata = EligibleMetadata();
		metadata.mLightKind = eVitaForwardGoboLightKind_Point;
		Check(!VitaForwardSpotGoboEligible(metadata, 8),
			"point-light cubemap projection is excluded from the first slice");
		metadata = EligibleMetadata();
		metadata.mTextureKind = eVitaForwardGoboTextureKind_Cube;
		Check(!VitaForwardSpotGoboEligible(metadata, 8),
			"a cube texture cannot enter the 2D projected sampler contract");

		metadata = EligibleMetadata();
		metadata.mbLightVisible = false;
		Check(!VitaForwardSpotGoboEligible(metadata, 8),
			"an invisible light is ineligible");
		metadata = EligibleMetadata();
		metadata.mbSelectedForObject = false;
		Check(!VitaForwardSpotGoboEligible(metadata, 8),
			"an unselected object light is ineligible");
		metadata = EligibleMetadata();
		metadata.mbProjectionReady = false;
		Check(!VitaForwardSpotGoboEligible(metadata, 8),
			"a stale or absent projection is ineligible");
		metadata = EligibleMetadata();
		metadata.mbTextureReady = false;
		Check(!VitaForwardSpotGoboEligible(metadata, 8),
			"a failed texture load is ineligible");
		metadata = EligibleMetadata();
		metadata.mbProgramReady = false;
		Check(!VitaForwardSpotGoboEligible(metadata, 8),
			"an unavailable shader permutation is ineligible");
	}

	void TestProjectionOwnerSelection()
	{
		using namespace hpl;
		const bool eligible[4] = { false, true, true, false };
		Check(VitaForwardChooseSpotGoboIndex(eligible, 4, -1) == 1,
			"without a shadow the first stable eligible light owns projection");
		Check(VitaForwardChooseSpotGoboIndex(eligible, 4, 2) == 2,
			"a shadow light may share its projection with its own gobo");
		Check(VitaForwardChooseSpotGoboIndex(eligible, 4, 0) == -1,
			"another gobo never steals a live shadow projection");
		Check(VitaForwardChooseSpotGoboIndex(NULL, 4, -1) == -1 &&
			VitaForwardChooseSpotGoboIndex(eligible, 0, -1) == -1 &&
			VitaForwardChooseSpotGoboIndex(eligible, 4, 8) == -1,
			"invalid candidate arrays, counts and shadow indices fail closed");
	}

	std::string ReadLightSpotSource()
	{
		std::ifstream input(HPL2_LIGHT_SPOT_SOURCE_PATH,
			std::ios::in | std::ios::binary);
		std::ostringstream source;
		source << input.rdbuf();
		Check(input.good() || input.eof(), "LightSpot.cpp can be read");
		return source.str();
	}

	void TestAnimatedTextureFailureGuard()
	{
		const std::string source = ReadLightSpotSource();
		const std::string::size_type functionStart = source.find(
			"void cLightSpot::ExtraXMLProperties");
		const std::string::size_type functionEnd = source.find(
			"void cLightSpot::UpdateBoundingVolume", functionStart);
		const std::string::size_type createAnimation = source.find(
			"pTex = mpTextureManager->CreateAnim", functionStart);
		const std::string::size_type successGuard = source.find(
			"if(pTex)", createAnimation);
		const std::string::size_type setMode = source.find(
			"pTex->SetAnimMode", createAnimation);
		const std::string::size_type setFrameTime = source.find(
			"pTex->SetFrameTime", createAnimation);
		const std::string::size_type installTexture = source.find(
			"SetGoboTexture(pTex)", createAnimation);

		Check(functionStart != std::string::npos &&
			functionEnd != std::string::npos &&
			createAnimation != std::string::npos &&
			successGuard != std::string::npos && setMode != std::string::npos &&
			setFrameTime != std::string::npos &&
			installTexture != std::string::npos &&
			createAnimation < successGuard && successGuard < setMode &&
			setMode < setFrameTime && setFrameTime < installTexture &&
			installTexture < functionEnd,
			"animated gobo configuration and installation stay behind the load-success guard");
	}
}

int main()
{
	TestTextureUnitBudget();
	TestEligibilityFailsClosed();
	TestProjectionOwnerSelection();
	TestAnimatedTextureFailureGuard();
	if(gFailures != 0)
	{
		std::cerr << gFailures << " Vita forward gobo test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita forward gobo policy tests passed\n";
	return EXIT_SUCCESS;
}
