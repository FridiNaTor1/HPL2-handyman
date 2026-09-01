/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_VITA_GXM_UNIFORM_BUFFER_POLICY_H
#define HPL_VITA_GXM_UNIFORM_BUFFER_POLICY_H

#include <stddef.h>
#include <stdint.h>

namespace hpl {

	/*
	 * Portable description of one F32 parameter in GXM's default-uniform
	 * buffer.  GXM stores a float3 array (and therefore a float3x3 matrix) at
	 * an eight-byte-aligned element stride; all other F32 shapes used by the
	 * forward renderer are tightly packed.  Keeping the packing rule here,
	 * rather than open-coding it in the Vita adapter, makes direct default-
	 * buffer writes independently testable on the host.
	 */
	struct cVitaGxmPackedUniformLayout
	{
		cVitaGxmPackedUniformLayout()
			: mlResourceIndex(0), mlComponentCount(0), mlArraySize(0),
			  mlValueCount(0), mlElementStrideFloats(0),
			  mlStorageExtentFloats(0)
		{
		}

		uint32_t mlResourceIndex;
		uint32_t mlComponentCount;
		uint32_t mlArraySize;
		uint32_t mlValueCount;
		uint32_t mlElementStrideFloats;
		uint32_t mlStorageExtentFloats;
	};

	inline bool VitaGxmBuildPackedF32UniformLayout(
		uint32_t alResourceIndex, uint32_t alComponentCount,
		uint32_t alArraySize, uint32_t alBufferFloatCount,
		cVitaGxmPackedUniformLayout& aLayout)
	{
		aLayout = cVitaGxmPackedUniformLayout();
		if(alComponentCount == 0 || alComponentCount > 4 ||
			alArraySize == 0 || alBufferFloatCount == 0 ||
			alResourceIndex >= alBufferFloatCount ||
			alArraySize > UINT32_MAX / alComponentCount)
			return false;

		uint32_t stride = alComponentCount;
		if(alArraySize > 1 && alComponentCount > 1)
		{
			/* F32 vectors in arrays are aligned to an eight-byte boundary. */
			stride = (alComponentCount + 1u) & ~1u;
		}
		if(alArraySize - 1u >
			(UINT32_MAX - alComponentCount) / stride)
			return false;
		const uint32_t extent =
			(alArraySize - 1u) * stride + alComponentCount;
		if(extent > alBufferFloatCount - alResourceIndex)
			return false;

		aLayout.mlResourceIndex = alResourceIndex;
		aLayout.mlComponentCount = alComponentCount;
		aLayout.mlArraySize = alArraySize;
		aLayout.mlValueCount = alComponentCount * alArraySize;
		aLayout.mlElementStrideFloats = stride;
		aLayout.mlStorageExtentFloats = extent;
		return true;
	}

	inline bool VitaGxmGetPackedF32UniformOffset(
		const cVitaGxmPackedUniformLayout& aLayout,
		uint32_t alValueIndex, uint32_t& alBufferOffset)
	{
		if(aLayout.mlComponentCount == 0 ||
			aLayout.mlComponentCount > 4 || aLayout.mlArraySize == 0 ||
			aLayout.mlElementStrideFloats < aLayout.mlComponentCount ||
			alValueIndex >= aLayout.mlValueCount)
			return false;
		const uint32_t element =
			alValueIndex / aLayout.mlComponentCount;
		const uint32_t component =
			alValueIndex % aLayout.mlComponentCount;
		if(element >= aLayout.mlArraySize ||
			aLayout.mlResourceIndex > UINT32_MAX - component ||
			element > (UINT32_MAX - aLayout.mlResourceIndex - component) /
				aLayout.mlElementStrideFloats)
			return false;
		alBufferOffset = aLayout.mlResourceIndex +
			element * aLayout.mlElementStrideFloats + component;
		return true;
	}

	inline bool VitaGxmWritePackedF32Uniform(float *apBuffer,
		uint32_t alBufferFloatCount,
		const cVitaGxmPackedUniformLayout& aLayout,
		const float *apValues, uint32_t alValueCount)
	{
		if(apBuffer == NULL || apValues == NULL ||
			aLayout.mlComponentCount == 0 ||
			aLayout.mlComponentCount > 4 || aLayout.mlArraySize == 0 ||
			aLayout.mlElementStrideFloats < aLayout.mlComponentCount)
			return false;

		const uint64_t expectedValueCountWide =
			static_cast<uint64_t>(aLayout.mlComponentCount) *
			static_cast<uint64_t>(aLayout.mlArraySize);
		const uint64_t expectedExtentWide =
			static_cast<uint64_t>(aLayout.mlArraySize - 1u) *
				static_cast<uint64_t>(aLayout.mlElementStrideFloats) +
			static_cast<uint64_t>(aLayout.mlComponentCount);
		if(expectedValueCountWide > UINT32_MAX ||
			expectedExtentWide > UINT32_MAX)
			return false;

		const uint32_t expectedValueCount =
			static_cast<uint32_t>(expectedValueCountWide);
		const uint32_t expectedExtent =
			static_cast<uint32_t>(expectedExtentWide);
		if(aLayout.mlValueCount != expectedValueCount ||
			alValueCount != expectedValueCount ||
			aLayout.mlStorageExtentFloats != expectedExtent ||
			aLayout.mlResourceIndex >= alBufferFloatCount ||
			expectedExtent >
				alBufferFloatCount - aLayout.mlResourceIndex)
			return false;

		/* Copy one reflected array element at a time. Component count is bounded
		 * to four, so fixed copies avoid the integer division and modulo which a
		 * value-index-to-element conversion otherwise emits on ARM. Advancing the
		 * destination by the validated GXM stride preserves float3-array padding. */
		float *pDestination = apBuffer + aLayout.mlResourceIndex;
		const float *pSource = apValues;
		for(uint32_t element = 0; element < aLayout.mlArraySize; ++element)
		{
			switch(aLayout.mlComponentCount)
			{
			case 4:
				pDestination[0] = pSource[0];
				pDestination[1] = pSource[1];
				pDestination[2] = pSource[2];
				pDestination[3] = pSource[3];
				break;
			case 3:
				pDestination[0] = pSource[0];
				pDestination[1] = pSource[1];
				pDestination[2] = pSource[2];
				break;
			case 2:
				pDestination[0] = pSource[0];
				pDestination[1] = pSource[1];
				break;
			case 1:
				pDestination[0] = pSource[0];
				break;
			default:
				return false;
			}
			if(element + 1u < aLayout.mlArraySize)
			{
				pDestination += aLayout.mlElementStrideFloats;
				pSource += aLayout.mlComponentCount;
			}
		}
		return true;
	}

	/* Marks only written components, not alignment padding.  This permits a
	 * compiler to place another scalar in an otherwise unused vector lane while
	 * still rejecting two reflected uniforms that would overwrite each other. */
	inline bool VitaGxmReservePackedF32Uniform(
		uint8_t *apOccupiedFloats, uint32_t alBufferFloatCount,
		const cVitaGxmPackedUniformLayout& aLayout)
	{
		if(apOccupiedFloats == NULL || aLayout.mlValueCount == 0)
			return false;
		for(uint32_t i = 0; i < aLayout.mlValueCount; ++i)
		{
			uint32_t offset = 0;
			if(!VitaGxmGetPackedF32UniformOffset(aLayout, i, offset) ||
				offset >= alBufferFloatCount || apOccupiedFloats[offset] != 0)
				return false;
		}
		for(uint32_t i = 0; i < aLayout.mlValueCount; ++i)
		{
			uint32_t offset = 0;
			(void)VitaGxmGetPackedF32UniformOffset(aLayout, i, offset);
			apOccupiedFloats[offset] = 1;
		}
		return true;
	}
}

#endif // HPL_VITA_GXM_UNIFORM_BUFFER_POLICY_H
