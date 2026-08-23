/* Portable sizing and arena rules shared by the native Vita GXM backend. */

#ifndef HPL_VITA_GXM_RESOURCE_POLICY_H
#define HPL_VITA_GXM_RESOURCE_POLICY_H

#include <stdint.h>
#include <stddef.h>

namespace hpl {

	static const uint32_t kVitaGxmMaximumLinearTextureDimension = 4096;
	static const uint32_t kVitaGxmMaximumQuadBatchQuads = 16000;
	static const uint32_t kVitaGxmMaximumQuadBatchVertices =
		kVitaGxmMaximumQuadBatchQuads * 4;
	static const uint32_t kVitaGxmMaximumQuadBatchIndices =
		kVitaGxmMaximumQuadBatchQuads * 6;
	// GXM's U16 index source requires referenced values to remain below 64000.
	static const uint32_t kVitaGxmMaximumStaticMeshVertices = 64000;
	// A bounded index upload prevents alignment arithmetic from wrapping and
	// keeps one preview resource below the Vita's practical mapped-memory budget.
	static const uint32_t kVitaGxmMaximumStaticMeshIndices = 3 * 1024 * 1024;

	inline bool VitaGxmStaticMeshBatchCanAppend(uint32_t alCurrentVertexCount,
		uint32_t alNextVertexCount)
	{
		return alCurrentVertexCount <= kVitaGxmMaximumStaticMeshVertices &&
			alNextVertexCount <= kVitaGxmMaximumStaticMeshVertices -
				alCurrentVertexCount;
	}
	static const uint32_t kVitaGxmTextureArenaSliceAlignment = 4 * 1024;
	static const uint32_t kVitaGxmTextureArenaDefaultPageSize =
		4 * 1024 * 1024;

	inline bool VitaGxmTryTextureArenaSliceLayout(uint32_t alByteSize,
		uint32_t& alAllocationSize, uint32_t& alPageSize)
	{
		if(alByteSize == 0 || alByteSize > UINT32_MAX -
			(kVitaGxmTextureArenaSliceAlignment - 1u))
			return false;
		alAllocationSize =
			(alByteSize + kVitaGxmTextureArenaSliceAlignment - 1u) &
			~(kVitaGxmTextureArenaSliceAlignment - 1u);
		alPageSize = alAllocationSize > kVitaGxmTextureArenaDefaultPageSize
			? alAllocationSize : kVitaGxmTextureArenaDefaultPageSize;
		return alAllocationSize >= alByteSize &&
			(alAllocationSize &
				(kVitaGxmTextureArenaSliceAlignment - 1u)) == 0 &&
			alPageSize >= alAllocationSize;
	}

	inline bool VitaGxmTryRgba8Layout(uint32_t alWidth, uint32_t alHeight,
		uint32_t alSourcePitch, uint32_t& alGpuPitch, uint32_t& alByteSize)
	{
		if(alWidth == 0 || alHeight == 0 ||
			alWidth > kVitaGxmMaximumLinearTextureDimension ||
			alHeight > kVitaGxmMaximumLinearTextureDimension)
			return false;
		const uint32_t sourceRowSize = alWidth * 4;
		if(alSourcePitch != 0 && alSourcePitch < sourceRowSize) return false;
		const uint32_t alignedWidth = (alWidth + 7u) & ~7u;
		alGpuPitch = alignedWidth * 4;
		alByteSize = alGpuPitch * alHeight;
		return true;
	}

	inline bool VitaGxmTryArenaAllocation(uint32_t alCurrentOffset,
		uint32_t alAllocationSize, uint32_t alCapacity, uint32_t alAlignment,
		uint32_t& alAllocationOffset, uint32_t& alNextOffset)
	{
		if(alAlignment == 0 || (alAlignment & (alAlignment - 1u)) != 0)
			return false;
		if(alCurrentOffset > alCapacity ||
			alCurrentOffset > UINT32_MAX - (alAlignment - 1u))
			return false;
		const uint32_t offset =
			(alCurrentOffset + alAlignment - 1u) & ~(alAlignment - 1u);
		if(offset > alCapacity || alAllocationSize > alCapacity - offset)
			return false;
		alAllocationOffset = offset;
		alNextOffset = offset + alAllocationSize;
		return true;
	}

	inline bool VitaGxmTryQuadBatchLayout(uint32_t alQuadCount,
		uint32_t alVertexStride, uint32_t& alVertexCount,
		uint32_t& alIndexCount, uint32_t& alVertexByteSize)
	{
		if(alQuadCount == 0 ||
			alQuadCount > kVitaGxmMaximumQuadBatchQuads ||
			alVertexStride == 0)
			return false;
		alVertexCount = alQuadCount * 4;
		alIndexCount = alQuadCount * 6;
		if(alVertexCount > UINT32_MAX / alVertexStride) return false;
		alVertexByteSize = alVertexCount * alVertexStride;
		return true;
	}

	inline uint16_t VitaGxmQuadBatchIndex(uint32_t alIndexOffset)
	{
		static const uint16_t gvPattern[6] = { 0, 1, 2, 2, 3, 0 };
		const uint32_t quad = alIndexOffset / 6;
		return static_cast<uint16_t>(quad * 4 + gvPattern[alIndexOffset % 6]);
	}

	inline bool VitaGxmTryStaticMeshLayout(uint32_t alVertexCount,
		uint32_t alIndexCount, uint32_t alVertexStride,
		uint32_t& alVertexByteSize, uint32_t& alIndexByteSize)
	{
		if(alVertexCount == 0 ||
			alVertexCount > kVitaGxmMaximumStaticMeshVertices ||
			alIndexCount < 3 ||
			alIndexCount > kVitaGxmMaximumStaticMeshIndices ||
			(alIndexCount % 3) != 0 || alVertexStride == 0)
			return false;
		if(alVertexCount > UINT32_MAX / alVertexStride ||
			alIndexCount > UINT32_MAX / static_cast<uint32_t>(sizeof(uint16_t)))
			return false;
		alVertexByteSize = alVertexCount * alVertexStride;
		alIndexByteSize = alIndexCount * static_cast<uint32_t>(sizeof(uint16_t));
		return true;
	}

	inline bool VitaGxmStaticMeshIndicesInRange(const uint16_t* apIndices,
		uint32_t alIndexCount, uint32_t alVertexCount)
	{
		if(apIndices == NULL || alIndexCount == 0 || alVertexCount == 0 ||
			alVertexCount > kVitaGxmMaximumStaticMeshVertices)
			return false;
		for(uint32_t i = 0; i < alIndexCount; ++i)
		{
			if(static_cast<uint32_t>(apIndices[i]) >= alVertexCount) return false;
		}
		return true;
	}

	inline bool VitaGxmTryDefaultViewportDepth(float afClipZ, float afClipW,
		float& afDepth)
	{
		if(afClipW == 0.0f) return false;
		// BeginFrame installs zScale=0.5 and zOffset=0.5.
		afDepth = (afClipZ / afClipW) * 0.5f + 0.5f;
		return true;
	}

	inline bool VitaGxmMeshShaderReflectionIsExpected(
		uint32_t alPositionComponents, uint32_t alTexcoordComponents,
		bool abHasVertexColorInput)
	{
		// The fixed MIT GXP reflects both authored float3/float2 attributes as
		// padded four-component registers. Its stream declaration still supplies
		// the authored 3/2 components, matching libvita2d's upstream binding.
		return alPositionComponents == 4 && alTexcoordComponents == 4 &&
			!abHasVertexColorInput;
	}
}

#endif // HPL_VITA_GXM_RESOURCE_POLICY_H
