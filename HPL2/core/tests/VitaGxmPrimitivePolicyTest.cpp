/* Focused host tests for native Vita primitive canonicalization. */

#include "impl/VitaGxmPrimitivePolicy.h"

#include <cstdlib>
#include <iostream>
#include <string>

namespace {
	int gFailures = 0;

	void Check(bool abCondition, const std::string& asMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << asMessage << "\n";
		++gFailures;
	}

	bool AllEqual(const uint16_t* apValues, uint32_t alCount,
		uint16_t alExpected)
	{
		for(uint32_t i = 0; i < alCount; ++i)
		{
			if(apValues[i] != alExpected) return false;
		}
		return true;
	}

	bool Equal(const uint16_t* apLeft, const uint16_t* apRight,
		uint32_t alCount)
	{
		for(uint32_t i = 0; i < alCount; ++i)
		{
			if(apLeft[i] != apRight[i]) return false;
		}
		return true;
	}
}

int main()
{
	using namespace hpl;
	const eVitaGxmPrimitiveTopology invalidTopology =
		static_cast<eVitaGxmPrimitiveTopology>(
			eVitaGxmPrimitiveTopology_Count);
	Check(VitaGxmPrimitiveTopologyIsValid(
		eVitaGxmPrimitiveTopology_TriangleList) &&
		VitaGxmPrimitiveTopologyIsValid(
			eVitaGxmPrimitiveTopology_QuadList) &&
		!VitaGxmPrimitiveTopologyIsValid(invalidTopology),
		"only triangle-list and quad-list topologies are accepted");

	uint32_t canonicalCount = 99;
	Check(VitaGxmTryCanonicalPrimitiveIndexCount(
		eVitaGxmPrimitiveTopology_TriangleList, 0, canonicalCount) &&
		canonicalCount == 0,
		"an empty triangle prefix maps to an empty draw");
	Check(VitaGxmTryCanonicalPrimitiveIndexCount(
		eVitaGxmPrimitiveTopology_QuadList, 0, canonicalCount) &&
		canonicalCount == 0,
		"an empty quad prefix maps to an empty draw");
	Check(VitaGxmTryCanonicalPrimitiveIndexCount(
		eVitaGxmPrimitiveTopology_TriangleList, 6, canonicalCount) &&
		canonicalCount == 6,
		"triangle-list source indices map directly");
	Check(VitaGxmTryCanonicalPrimitiveIndexCount(
		eVitaGxmPrimitiveTopology_QuadList, 8, canonicalCount) &&
		canonicalCount == 12,
		"two source quads map to four canonical triangles");
	canonicalCount = 77;
	Check(!VitaGxmTryCanonicalPrimitiveIndexCount(
		eVitaGxmPrimitiveTopology_TriangleList, 4, canonicalCount) &&
		canonicalCount == 77,
		"a partial triangle is rejected without output mutation");
	Check(!VitaGxmTryCanonicalPrimitiveIndexCount(
		eVitaGxmPrimitiveTopology_QuadList, 6, canonicalCount) &&
		canonicalCount == 77,
		"a partial quad is rejected without output mutation");
	Check(!VitaGxmTryCanonicalPrimitiveIndexCount(invalidTopology, 0,
		canonicalCount) && canonicalCount == 77,
		"an unknown topology is rejected even for an empty draw");
	Check(!VitaGxmTryCanonicalPrimitiveIndexCount(
		eVitaGxmPrimitiveTopology_QuadList, UINT32_MAX - 3u,
		canonicalCount) && canonicalCount == 77,
		"quad expansion overflow is rejected before output mutation");

	Check(VitaGxmPrimitiveSourcePrefixIsValid(
		eVitaGxmPrimitiveTopology_TriangleList, 3, 6),
		"a complete triangle prefix within its source is valid");
	Check(VitaGxmPrimitiveSourcePrefixIsValid(
		eVitaGxmPrimitiveTopology_QuadList, 4, 8),
		"a complete quad prefix within its source is valid");
	Check(VitaGxmPrimitiveSourcePrefixIsValid(
		eVitaGxmPrimitiveTopology_QuadList, 0, 8),
		"a zero-length active prefix is a valid no-op");
	Check(!VitaGxmPrimitiveSourcePrefixIsValid(
		eVitaGxmPrimitiveTopology_TriangleList, 4, 6),
		"an active prefix cannot end inside a triangle");
	Check(!VitaGxmPrimitiveSourcePrefixIsValid(
		eVitaGxmPrimitiveTopology_QuadList, 8, 4),
		"an active prefix cannot exceed its source buffer");
	Check(!VitaGxmPrimitiveSourcePrefixIsValid(
		eVitaGxmPrimitiveTopology_QuadList, 4, 6),
		"the complete source buffer must also end on a primitive boundary");

	const uint32_t triangleSource[] = { 2, 0, 1, 3, 2, 1 };
	const uint16_t expectedTriangles[] = { 2, 0, 1, 3, 2, 1 };
	uint16_t triangleDestination[6] = {
		0xBEEF, 0xBEEF, 0xBEEF, 0xBEEF, 0xBEEF, 0xBEEF
	};
	Check(VitaGxmTryConvertPrimitiveIndicesToU16(
		eVitaGxmPrimitiveTopology_TriangleList, triangleSource, 6, 4,
		triangleDestination, 6) &&
		Equal(triangleDestination, expectedTriangles, 6),
		"triangle-list U32 indices convert directly to U16");

	const uint32_t quadSource[] = { 0, 1, 2, 3, 4, 5, 6, 7 };
	const uint16_t expectedQuads[] = {
		0, 1, 2, 2, 3, 0,
		4, 5, 6, 6, 7, 4
	};
	uint16_t quadDestination[12] = {
		0xBEEF, 0xBEEF, 0xBEEF, 0xBEEF, 0xBEEF, 0xBEEF,
		0xBEEF, 0xBEEF, 0xBEEF, 0xBEEF, 0xBEEF, 0xBEEF
	};
	Check(VitaGxmTryConvertPrimitiveIndicesToU16(
		eVitaGxmPrimitiveTopology_QuadList, quadSource, 8, 8,
		quadDestination, 12) && Equal(quadDestination, expectedQuads, 12),
		"each source quad expands to the canonical two-triangle winding");

	const uint32_t maximumIndexSource[] = { 0, 1, 63999 };
	uint16_t maximumIndexDestination[3] = { 0, 0, 0 };
	Check(VitaGxmTryConvertPrimitiveIndicesToU16(
		eVitaGxmPrimitiveTopology_TriangleList, maximumIndexSource, 3,
		kVitaGxmPrimitiveMaximumVertexCount, maximumIndexDestination, 3) &&
		maximumIndexDestination[2] == 63999,
		"the maximum policy index converts without truncation");

	uint32_t referencedVertexCount = 91;
	Check(VitaGxmTryGetPrimitiveReferencedVertexCount(
		eVitaGxmPrimitiveTopology_TriangleList, triangleSource, 6, 4,
		referencedVertexCount) && referencedVertexCount == 4,
		"the smallest referenced vertex prefix is max-index plus one");
	Check(VitaGxmTryGetPrimitiveReferencedVertexCount(
		eVitaGxmPrimitiveTopology_QuadList, NULL, 0, 8,
		referencedVertexCount) && referencedVertexCount == 0,
		"an empty draw references no vertex upload prefix");
	referencedVertexCount = 91;
	const uint32_t lateInvalidReference[] = { 0, 1, 2, 2, 3, 4 };
	Check(!VitaGxmTryGetPrimitiveReferencedVertexCount(
		eVitaGxmPrimitiveTopology_TriangleList, lateInvalidReference, 6, 4,
		referencedVertexCount) && referencedVertexCount == 91,
		"reference-prefix failure leaves its output unchanged");

	uint16_t untouched[12] = {
		0xCAFE, 0xCAFE, 0xCAFE, 0xCAFE, 0xCAFE, 0xCAFE,
		0xCAFE, 0xCAFE, 0xCAFE, 0xCAFE, 0xCAFE, 0xCAFE
	};
	const uint32_t lateInvalidQuad[] = { 0, 1, 2, 3, 4, 5, 6, 8 };
	Check(!VitaGxmTryConvertPrimitiveIndicesToU16(
		eVitaGxmPrimitiveTopology_QuadList, lateInvalidQuad, 8, 8,
		untouched, 12) && AllEqual(untouched, 12, 0xCAFE),
		"a late out-of-range index causes no partial destination writes");
	Check(!VitaGxmTryConvertPrimitiveIndicesToU16(
		eVitaGxmPrimitiveTopology_TriangleList, triangleSource, 6, 4,
		untouched, 5) && AllEqual(untouched, 12, 0xCAFE),
		"a short destination is rejected before any write");
	Check(!VitaGxmTryConvertPrimitiveIndicesToU16(
		eVitaGxmPrimitiveTopology_TriangleList, triangleSource, 4, 4,
		untouched, 12) && AllEqual(untouched, 12, 0xCAFE),
		"a partial source primitive is rejected before any write");
	Check(!VitaGxmTryConvertPrimitiveIndicesToU16(
		eVitaGxmPrimitiveTopology_TriangleList, NULL, 3, 4,
		untouched, 12) && AllEqual(untouched, 12, 0xCAFE),
		"a non-empty conversion requires a source buffer");
	Check(!VitaGxmTryConvertPrimitiveIndicesToU16(
		eVitaGxmPrimitiveTopology_TriangleList, triangleSource, 3, 4,
		NULL, 3) && AllEqual(untouched, 12, 0xCAFE),
		"a non-empty conversion requires a destination buffer");
	Check(!VitaGxmTryConvertPrimitiveIndicesToU16(
		eVitaGxmPrimitiveTopology_TriangleList, triangleSource, 3, 0,
		untouched, 12) && AllEqual(untouched, 12, 0xCAFE),
		"zero vertices are rejected");
	Check(!VitaGxmTryConvertPrimitiveIndicesToU16(
		eVitaGxmPrimitiveTopology_TriangleList, triangleSource, 3,
		kVitaGxmPrimitiveMaximumVertexCount + 1u, untouched, 12) &&
		AllEqual(untouched, 12, 0xCAFE),
		"vertex counts above 64000 are rejected");
	Check(VitaGxmTryConvertPrimitiveIndicesToU16(
		eVitaGxmPrimitiveTopology_QuadList, NULL, 0, 1, NULL, 0),
		"an empty conversion accepts null buffers as a no-op");
	Check(!VitaGxmTryConvertPrimitiveIndicesToU16(
		invalidTopology, NULL, 0, 1, NULL, 0),
		"an empty conversion still rejects an unknown topology");

	if(gFailures != 0)
	{
		std::cerr << gFailures <<
			" Vita GXM primitive policy test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita GXM primitive policy tests passed\n";
	return EXIT_SUCCESS;
}
