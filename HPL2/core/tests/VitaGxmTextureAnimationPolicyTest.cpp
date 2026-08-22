/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "impl/VitaGxmTextureAnimationPolicy.h"

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#ifndef HPL2_VITA_GXM_TEXTURE_SOURCE_PATH
#error HPL2_VITA_GXM_TEXTURE_SOURCE_PATH must identify TextureVitaGxm.cpp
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

	bool NearlyEqual(float afLeft, float afRight)
	{
		return std::fabs(afLeft - afRight) < 0.00001f;
	}

	std::string ReadTextureSource()
	{
		std::ifstream input(HPL2_VITA_GXM_TEXTURE_SOURCE_PATH,
			std::ios::in | std::ios::binary);
		std::ostringstream source;
		source << input.rdbuf();
		Check(input.good() || input.eof(), "TextureVitaGxm.cpp can be read");
		return source.str();
	}

	void TestFrameIndexAndSetTime()
	{
		using namespace hpl;
		cVitaGxmTextureAnimationState state;
		Check(VitaGxmTextureAnimationFrameIndex(state, 0) == 0 &&
			VitaGxmTextureAnimationFrameIndex(state, 4) == 0,
			"empty and reset clocks select frame zero");

		VitaGxmSetTextureAnimationTime(state, 4, 2.75f);
		Check(VitaGxmTextureAnimationFrameIndex(state, 4) == 2 &&
			NearlyEqual(VitaGxmTextureAnimationFraction(state), 0.75f),
			"fractional time selects its integral frame");
		VitaGxmSetTextureAnimationTime(state, 4, -8.0f);
		Check(NearlyEqual(state.mfTimeCount, 0.0f),
			"negative explicit time clamps to zero");
		VitaGxmSetTextureAnimationTime(state, 4, 99.0f);
		Check(state.mfTimeCount < 4.0f &&
			VitaGxmTextureAnimationFrameIndex(state, 4) == 3,
			"oversized explicit time clamps inside the last frame");
	}

	void TestLoopAndOscillate()
	{
		using namespace hpl;
		cVitaGxmTextureAnimationState loop;
		VitaGxmUpdateTextureAnimation(loop, 4, 0.5f,
			eVitaGxmTextureAnimationMode_Loop, 1.25f);
		Check(NearlyEqual(loop.mfTimeCount, 2.5f) &&
			VitaGxmTextureAnimationFrameIndex(loop, 4) == 2,
			"loop advances using seconds per frame");
		VitaGxmUpdateTextureAnimation(loop, 4, 0.5f,
			eVitaGxmTextureAnimationMode_Loop, 1.0f);
		Check(NearlyEqual(loop.mfTimeCount, 0.5f) &&
			VitaGxmTextureAnimationFrameIndex(loop, 4) == 0,
			"loop preserves positive overshoot through modulus");

		cVitaGxmTextureAnimationState oscillate;
		VitaGxmUpdateTextureAnimation(oscillate, 3, 1.0f,
			eVitaGxmTextureAnimationMode_Oscillate, 3.2f);
		Check(NearlyEqual(oscillate.mfTimeCount, 2.0f) &&
			NearlyEqual(oscillate.mfTimeDirection, -1.0f),
			"oscillation clamps at its last frame and reverses");
		VitaGxmUpdateTextureAnimation(oscillate, 3, 1.0f,
			eVitaGxmTextureAnimationMode_Oscillate, 0.5f);
		Check(NearlyEqual(oscillate.mfTimeCount, 1.5f) &&
			VitaGxmTextureAnimationFrameIndex(oscillate, 3) == 1,
			"oscillation walks backward through the middle frame");
		VitaGxmUpdateTextureAnimation(oscillate, 3, 1.0f,
			eVitaGxmTextureAnimationMode_Oscillate, 2.0f);
		Check(NearlyEqual(oscillate.mfTimeCount, 1.0f) &&
			NearlyEqual(oscillate.mfTimeDirection, 1.0f),
			"oscillation reverses to frame one at its lower boundary");
	}

	void TestManualSteppingAndStaticClock()
	{
		using namespace hpl;
		cVitaGxmTextureAnimationState state;
		VitaGxmPrevTextureAnimationFrame(state, 3,
			eVitaGxmTextureAnimationMode_Loop);
		Check(NearlyEqual(state.mfTimeCount, 2.0f),
			"loop previous wraps to the last frame");
		VitaGxmNextTextureAnimationFrame(state, 3,
			eVitaGxmTextureAnimationMode_Loop);
		Check(NearlyEqual(state.mfTimeCount, 0.0f),
			"loop next wraps to frame zero");
		VitaGxmPrevTextureAnimationFrame(state, 3,
			eVitaGxmTextureAnimationMode_Oscillate);
		Check(NearlyEqual(state.mfTimeCount, 0.0f),
			"oscillating previous clamps at frame zero");

		state.mfTimeCount = 0.25f;
		VitaGxmUpdateTextureAnimation(state, 1, 0.0f,
			eVitaGxmTextureAnimationMode_Loop, 200.0f);
		Check(NearlyEqual(state.mfTimeCount, 0.25f),
			"a single-frame texture has no animation clock work");
	}

	void TestNativeIntegrationSource()
	{
		const std::string source = ReadTextureSource();
		Check(source.find("CreateAnimFromBitmapVec") != std::string::npos &&
			source.find("kMaximumAnimatedTextureFrames") != std::string::npos &&
			source.find("VitaGxmUpdateTextureAnimation") != std::string::npos,
			"native texture owns bounded creation and the tested frame clock");
		Check(source.find("GetCurrentNativeTexture") != std::string::npos &&
			source.find("mvAnimationFrames[index - 1]") != std::string::npos,
			"sampling resolves the current immutable native frame");
		Check(source.find("Animated texture creation is not") ==
			std::string::npos,
			"the previous animation rejection stub is gone");
	}
}

int main()
{
	TestFrameIndexAndSetTime();
	TestLoopAndOscillate();
	TestManualSteppingAndStaticClock();
	TestNativeIntegrationSource();
	if(gFailures != 0)
	{
		std::cerr << gFailures <<
			" Vita GXM texture-animation test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita GXM texture-animation tests passed\n";
	return EXIT_SUCCESS;
}
