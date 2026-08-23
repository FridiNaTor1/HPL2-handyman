/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "system/SerializeClassInputPolicy.h"

#include <cstdlib>
#include <cstring>
#include <iostream>

namespace
{
	int gFailures = 0;

	void Check(bool abCondition, const char *apMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << apMessage << '\n';
		++gFailures;
	}

	void TestScratchBoundsAndAlignment()
	{
		using namespace hpl::SerializeClassInputPolicy;
		size_t lAllocation = 123;
		Check(!ComputeScratchAllocationSize(0, lAllocation) &&
			lAllocation == 0, "empty XML input is rejected");
		Check(!ComputeScratchAllocationSize(kMaximumXmlFileBytes + 1u,
			lAllocation) && lAllocation == 0,
			"oversized XML input is rejected");

		Check(ComputeScratchAllocationSize(1, lAllocation) &&
			lAllocation == kKernelMemBlockAlignment,
			"small input receives one aligned block");
		Check(ComputeScratchAllocationSize(kKernelMemBlockAlignment - 1u,
			lAllocation) && lAllocation == kKernelMemBlockAlignment,
			"terminator fits at the end of an aligned block");
		Check(ComputeScratchAllocationSize(kKernelMemBlockAlignment,
			lAllocation) &&
			lAllocation == 2u * kKernelMemBlockAlignment,
			"aligned file size reserves another block for its terminator");
		Check(ComputeScratchAllocationSize(kMaximumXmlFileBytes,
			lAllocation) &&
			lAllocation == kMaximumXmlFileBytes + kKernelMemBlockAlignment,
			"maximum accepted input remains safely aligned");

		const size_t lSimulacrumMapBytes = 26806270u;
		Check(hpl::TinyXmlInputPolicy::ComputeScratchAllocationSize(
			lSimulacrumMapBytes,
			hpl::TinyXmlInputPolicy::kMaximumDocumentXmlFileBytes,
			lAllocation) && lAllocation > lSimulacrumMapBytes,
			"large Simulacrum map XML fits the document input policy");
		Check(!hpl::TinyXmlInputPolicy::ComputeScratchAllocationSize(
			hpl::TinyXmlInputPolicy::kMaximumDocumentXmlFileBytes + 1u,
			hpl::TinyXmlInputPolicy::kMaximumDocumentXmlFileBytes,
			lAllocation) && lAllocation == 0,
			"document XML above 64 MiB is rejected");

		const size_t lMaximumSize = static_cast<size_t>(-1);
		Check(!hpl::TinyXmlInputPolicy::ComputeScratchAllocationSize(
			lMaximumSize, lMaximumSize, lAllocation) && lAllocation == 0,
			"terminator addition cannot overflow size_t");
		Check(!hpl::TinyXmlInputPolicy::ComputeScratchAllocationSize(
			lMaximumSize - 1u, lMaximumSize, lAllocation) &&
			lAllocation == 0,
			"alignment rounding cannot overflow size_t");
		Check(hpl::TinyXmlInputPolicy::ComputeScratchAllocationSize(
			lMaximumSize -
				hpl::TinyXmlInputPolicy::kKernelMemBlockAlignment,
			lMaximumSize, lAllocation) &&
			lAllocation == lMaximumSize -
				(hpl::TinyXmlInputPolicy::kKernelMemBlockAlignment - 1u),
			"largest exactly aligned allocation remains accepted");
	}

	void TestDocumentScratchThreshold()
	{
		using namespace hpl::TinyXmlInputPolicy;
		Check(!ShouldUseKernelScratchForDocument(0),
			"empty documents do not select kernel scratch");
		Check(!ShouldUseKernelScratchForDocument(
			kDocumentKernelScratchThresholdBytes - 1u),
			"documents below 256 KiB retain TinyXML's ordinary loader");
		Check(ShouldUseKernelScratchForDocument(
			kDocumentKernelScratchThresholdBytes),
			"the 256 KiB boundary selects kernel scratch");
		Check(ShouldUseKernelScratchForDocument(
			kMaximumDocumentXmlFileBytes),
			"large map XML selects kernel scratch");
	}

	void TestTinyXmlCompatibleLineEndings()
	{
		char vMixed[] = "a\r\nb\rc\nd";
		const size_t lMixedLength = sizeof(vMixed) - 1u;
		const size_t lNormalized =
			hpl::SerializeClassInputPolicy::NormalizeXmlLineEndings(
				vMixed, lMixedLength);
		Check(lNormalized == std::strlen("a\nb\nc\nd") &&
			std::strcmp(vMixed, "a\nb\nc\nd") == 0,
			"CRLF and standalone CR normalize to LF");

		char vTrailingCr[] = {'x', '\r', '\0'};
		Check(hpl::SerializeClassInputPolicy::NormalizeXmlLineEndings(
			vTrailingCr, 2) == 2 &&
			vTrailingCr[0] == 'x' && vTrailingCr[1] == '\n' &&
			vTrailingCr[2] == '\0', "trailing CR normalizes safely");

		char vEmbeddedNull[] = {'a', '\r', '\0', 'b', '\r', '\0'};
		Check(hpl::SerializeClassInputPolicy::NormalizeXmlLineEndings(
			vEmbeddedNull, 5) == 2 &&
			vEmbeddedNull[0] == 'a' && vEmbeddedNull[1] == '\n' &&
			vEmbeddedNull[2] == '\0' && vEmbeddedNull[3] == 'b' &&
			vEmbeddedNull[4] == '\r',
			"embedded NUL preserves TinyXML truncation behavior");

		char vBom[] = {
			static_cast<char>(0xef), static_cast<char>(0xbb),
			static_cast<char>(0xbf), '<', 'x', '\r', '>', '\0'};
		Check(hpl::SerializeClassInputPolicy::NormalizeXmlLineEndings(
			vBom, 7) == 7 &&
			static_cast<unsigned char>(vBom[0]) == 0xefu &&
			static_cast<unsigned char>(vBom[1]) == 0xbbu &&
			static_cast<unsigned char>(vBom[2]) == 0xbfu &&
			vBom[5] == '\n',
			"UTF-8 BOM bytes are preserved for TinyXML encoding detection");

		char vEmpty[] = {'x'};
		Check(hpl::SerializeClassInputPolicy::NormalizeXmlLineEndings(
			vEmpty, 0) == 0 && vEmpty[0] == '\0',
			"zero-byte normalization only writes the terminator");
		Check(hpl::SerializeClassInputPolicy::NormalizeXmlLineEndings(
			NULL, 0) == 0, "null input is rejected without access");
	}
}

int main()
{
	TestScratchBoundsAndAlignment();
	TestDocumentScratchThreshold();
	TestTinyXmlCompatibleLineEndings();
	if(gFailures != 0)
	{
		std::cerr << gFailures <<
			" serialized-input policy test(s) failed\n";
		return EXIT_FAILURE;
	}

	std::cout << "SerializeClass input policy tests passed\n";
	return EXIT_SUCCESS;
}
