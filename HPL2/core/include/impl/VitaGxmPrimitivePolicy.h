/* Portable primitive and U16-index rules for the native Vita GXM path. */

#ifndef HPL_VITA_GXM_PRIMITIVE_POLICY_H
#define HPL_VITA_GXM_PRIMITIVE_POLICY_H

#include <stddef.h>
#include <stdint.h>

namespace hpl {

	enum eVitaGxmPrimitiveTopology
	{
		eVitaGxmPrimitiveTopology_TriangleList,
		eVitaGxmPrimitiveTopology_QuadList,
		eVitaGxmPrimitiveTopology_Count
	};

	// HPL's native Vita path deliberately leaves the top of the U16 range
	// unused so that its largest generated quad batch still ends at index 63999.
	static const uint32_t kVitaGxmPrimitiveMaximumVertexCount = 64000;

	inline bool VitaGxmPrimitiveTopologyIsValid(
		eVitaGxmPrimitiveTopology aTopology)
	{
		return aTopology == eVitaGxmPrimitiveTopology_TriangleList ||
			aTopology == eVitaGxmPrimitiveTopology_QuadList;
	}

	/**
	 * Maps an engine source element count to the number of U16 indices needed
	 * by GXM's canonical triangle list. Zero elements are a valid empty draw.
	 * The output is changed only on success.
	 */
	inline bool VitaGxmTryCanonicalPrimitiveIndexCount(
		eVitaGxmPrimitiveTopology aTopology, uint32_t alSourceElementCount,
		uint32_t& alCanonicalIndexCount)
	{
		uint32_t canonicalIndexCount = 0;
		switch(aTopology)
		{
		case eVitaGxmPrimitiveTopology_TriangleList:
			if((alSourceElementCount % 3u) != 0) return false;
			canonicalIndexCount = alSourceElementCount;
			break;
		case eVitaGxmPrimitiveTopology_QuadList:
			if((alSourceElementCount % 4u) != 0) return false;
			if((alSourceElementCount / 4u) > UINT32_MAX / 6u)
				return false;
			canonicalIndexCount = (alSourceElementCount / 4u) * 6u;
			break;
		default:
			return false;
		}
		alCanonicalIndexCount = canonicalIndexCount;
		return true;
	}

	/**
	 * Validates an active source prefix against its complete source buffer.
	 * Both counts must end on a complete primitive and the prefix must fit.
	 */
	inline bool VitaGxmPrimitiveSourcePrefixIsValid(
		eVitaGxmPrimitiveTopology aTopology,
		uint32_t alSourcePrefixElementCount,
		uint32_t alAvailableSourceElementCount)
	{
		if(alSourcePrefixElementCount > alAvailableSourceElementCount)
			return false;
		uint32_t ignoredIndexCount = 0;
		return VitaGxmTryCanonicalPrimitiveIndexCount(aTopology,
			alAvailableSourceElementCount, ignoredIndexCount) &&
			VitaGxmTryCanonicalPrimitiveIndexCount(aTopology,
				alSourcePrefixElementCount, ignoredIndexCount);
	}

	/**
	 * Returns one past the maximum vertex referenced by a primitive prefix.
	 * This is the smallest vertex prefix that must be uploaded. An empty draw
	 * returns zero. The output is changed only after complete validation.
	 */
	inline bool VitaGxmTryGetPrimitiveReferencedVertexCount(
		eVitaGxmPrimitiveTopology aTopology, const uint32_t* apSourceIndices,
		uint32_t alSourceElementCount, uint32_t alVertexCount,
		uint32_t& alReferencedVertexCount)
	{
		uint32_t ignoredIndexCount = 0;
		if(!VitaGxmTryCanonicalPrimitiveIndexCount(aTopology,
			alSourceElementCount, ignoredIndexCount) || alVertexCount == 0 ||
			alVertexCount > kVitaGxmPrimitiveMaximumVertexCount)
			return false;
		if(alSourceElementCount == 0)
		{
			alReferencedVertexCount = 0;
			return true;
		}
		if(apSourceIndices == NULL) return false;

		uint32_t maximumIndex = 0;
		for(uint32_t i = 0; i < alSourceElementCount; ++i)
		{
			if(apSourceIndices[i] >= alVertexCount) return false;
			if(apSourceIndices[i] > maximumIndex)
				maximumIndex = apSourceIndices[i];
		}
		alReferencedVertexCount = maximumIndex + 1u;
		return true;
	}

	/**
	 * Converts HPL's U32 indices into the U16 triangle list consumed by GXM.
	 * Quad source groups [a,b,c,d] expand to [a,b,c,c,d,a]. Every argument,
	 * index and output size is validated before the destination is touched.
	 */
	inline bool VitaGxmTryConvertPrimitiveIndicesToU16(
		eVitaGxmPrimitiveTopology aTopology, const uint32_t* apSourceIndices,
		uint32_t alSourceElementCount, uint32_t alVertexCount,
		uint16_t* apDestinationIndices, uint32_t alDestinationIndexCapacity)
	{
		uint32_t canonicalIndexCount = 0;
		if(!VitaGxmTryCanonicalPrimitiveIndexCount(aTopology,
			alSourceElementCount, canonicalIndexCount) || alVertexCount == 0 ||
			alVertexCount > kVitaGxmPrimitiveMaximumVertexCount ||
			alDestinationIndexCapacity < canonicalIndexCount)
			return false;
		if(alSourceElementCount == 0) return true;
		if(apSourceIndices == NULL || apDestinationIndices == NULL)
			return false;

		uint32_t ignoredReferencedVertexCount = 0;
		if(!VitaGxmTryGetPrimitiveReferencedVertexCount(aTopology,
			apSourceIndices, alSourceElementCount, alVertexCount,
			ignoredReferencedVertexCount))
			return false;

		if(aTopology == eVitaGxmPrimitiveTopology_TriangleList)
		{
			for(uint32_t i = 0; i < alSourceElementCount; ++i)
				apDestinationIndices[i] =
					static_cast<uint16_t>(apSourceIndices[i]);
			return true;
		}

		for(uint32_t source = 0, destination = 0;
			source < alSourceElementCount; source += 4u, destination += 6u)
		{
			const uint16_t a = static_cast<uint16_t>(apSourceIndices[source]);
			const uint16_t b =
				static_cast<uint16_t>(apSourceIndices[source + 1u]);
			const uint16_t c =
				static_cast<uint16_t>(apSourceIndices[source + 2u]);
			const uint16_t d =
				static_cast<uint16_t>(apSourceIndices[source + 3u]);
			apDestinationIndices[destination] = a;
			apDestinationIndices[destination + 1u] = b;
			apDestinationIndices[destination + 2u] = c;
			apDestinationIndices[destination + 3u] = c;
			apDestinationIndices[destination + 4u] = d;
			apDestinationIndices[destination + 5u] = a;
		}
		return true;
	}
}

#endif // HPL_VITA_GXM_PRIMITIVE_POLICY_H
