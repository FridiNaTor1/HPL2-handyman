/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "graphics/VitaRenderListSortPolicy.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#ifndef HPL2_RENDER_LIST_SOURCE_PATH
#error HPL2_RENDER_LIST_SOURCE_PATH must identify RenderList.cpp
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

	struct cTestKey
	{
		int mpObject;
		int mpProgram;
		int mvTextures[8];
		int mpVertexBuffer;
		int mpModelMatrix;

		bool operator==(const cTestKey& aOther) const
		{
			return hpl::VitaRenderListDiffuseKeyMatches<8>(*this, aOther);
		}
	};

	cTestKey MakeKey(int alObject)
	{
		cTestKey key;
		key.mpObject = alObject;
		key.mpProgram = alObject + 10;
		for(int i = 0; i < 8; ++i)
			key.mvTextures[i] = alObject * 16 + i;
		key.mpVertexBuffer = alObject + 20;
		key.mpModelMatrix = alObject + 30;
		return key;
	}

	std::string ReadRenderListSource()
	{
		std::ifstream input(HPL2_RENDER_LIST_SOURCE_PATH,
			std::ios::in | std::ios::binary);
		std::ostringstream source;
		source << input.rdbuf();
		Check(input.good() || input.eof(), "RenderList.cpp can be read");
		return source.str();
	}

	void TestExactSequenceAdmission()
	{
		using namespace hpl;
		std::vector<cTestKey> cached;
		std::vector<cTestKey> current;
		Check(!VitaRenderListExactKeySequenceMatches(cached, current, false),
			"an uncompiled empty cache cannot be reused");
		Check(VitaRenderListExactKeySequenceMatches(cached, current, true),
			"a compiled empty sequence is reusable");

		cached.push_back(MakeKey(1));
		cached.push_back(MakeKey(2));
		current = cached;
		Check(VitaRenderListExactKeySequenceMatches(cached, current, true),
			"an exact source sequence and all comparator inputs are reusable");
		std::swap(current[0], current[1]);
		Check(!VitaRenderListExactKeySequenceMatches(cached, current, true),
			"source-order changes force an ordinary compile");

		current = cached;
		current[1].mpProgram++;
		Check(!VitaRenderListExactKeySequenceMatches(cached, current, true),
			"program changes invalidate the cached order");
		current = cached;
		current[1].mvTextures[7]++;
		Check(!VitaRenderListExactKeySequenceMatches(cached, current, true),
			"every material texture unit participates in validation");
		current = cached;
		current[1].mpVertexBuffer++;
		Check(!VitaRenderListExactKeySequenceMatches(cached, current, true),
			"vertex-buffer changes invalidate the cached order");
		current = cached;
		current[1].mpModelMatrix++;
		Check(!VitaRenderListExactKeySequenceMatches(cached, current, true),
			"model-matrix identity changes invalidate the cached order");
		current.pop_back();
		Check(!VitaRenderListExactKeySequenceMatches(cached, current, true),
			"membership changes force an ordinary compile");
	}

	void TestExactComparatorPrecedence()
	{
		using namespace hpl;
		cTestKey left = MakeKey(4);
		cTestKey right = left;
		right.mpProgram++;
		Check(VitaRenderListDiffuseKeyLess<8>(left, right) &&
			!VitaRenderListDiffuseKeyLess<8>(right, left),
			"program identity is the first diffuse ordering key");

		right = left;
		right.mvTextures[7]++;
		Check(VitaRenderListDiffuseKeyLess<8>(left, right),
			"all eight texture units retain lexicographic precedence");
		right = left;
		right.mpVertexBuffer++;
		Check(VitaRenderListDiffuseKeyLess<8>(left, right),
			"vertex-buffer identity follows material state");
		right = left;
		right.mpModelMatrix++;
		Check(VitaRenderListDiffuseKeyLess<8>(left, right),
			"model-matrix identity follows vertex-buffer identity");
		right = left;
		right.mpObject++;
		Check(VitaRenderListDiffuseKeyLess<8>(left, right),
			"object identity remains the final deterministic tie-breaker");
		Check(!VitaRenderListDiffuseKeyLess<8>(left, left),
			"an identical key never compares less than itself");

		// Earlier keys must dominate every deliberately inverted later key.
		right = left;
		right.mpProgram = left.mpProgram + 1;
		for(int i = 0; i < 8; ++i)
			right.mvTextures[i] = left.mvTextures[i] - 100;
		right.mpVertexBuffer = left.mpVertexBuffer - 100;
		right.mpModelMatrix = left.mpModelMatrix - 100;
		right.mpObject = left.mpObject - 100;
		Check(VitaRenderListDiffuseKeyLess<8>(left, right),
			"later keys cannot override the original program precedence");
	}

	void TestVitaIntegrationIsScoped()
	{
		const std::string source = ReadRenderListSource();
		Check(source.find("#if defined(HPL2_VITA)\n\t\tif(aType == "
			"eRenderListType_Diffuse)") != std::string::npos,
			"the fast path is Vita-only and diffuse-only");
		Check(source.find("mvVitaDiffuseCachedSourceKeys.swap(") !=
			std::string::npos,
			"cache commits retain allocation without copying all keys");
		Check(source.find("std::sort(mvVitaDiffuseSortIndices.begin()") !=
			std::string::npos,
			"cache misses sort compact indices rather than wide material keys");
	}
}

int main()
{
	TestExactSequenceAdmission();
	TestExactComparatorPrecedence();
	TestVitaIntegrationIsScoped();
	if(gFailures != 0)
	{
		std::cerr << gFailures << " Vita render-list sort policy test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita render-list sort policy tests passed\n";
	return EXIT_SUCCESS;
}
