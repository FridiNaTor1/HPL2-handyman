/* Focused host tests for native Vita GXM resource sizing and frame arenas. */

#include "impl/VitaGxmResourcePolicy.h"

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
}

int main()
{
	using namespace hpl;
	Check(VitaGxmStaticMeshBatchCanAppend(0,
		kVitaGxmMaximumStaticMeshVertices),
		"an empty static batch must accept the native vertex limit");
	Check(VitaGxmStaticMeshBatchCanAppend(
		kVitaGxmMaximumStaticMeshVertices - 1, 1),
		"a static batch must accept an append ending exactly at the limit");
	Check(!VitaGxmStaticMeshBatchCanAppend(
		kVitaGxmMaximumStaticMeshVertices, 1),
		"a static batch must split before crossing the native vertex limit");
	uint32_t pitch = 0;
	uint32_t size = 0;
	Check(VitaGxmTryRgba8Layout(64, 32, 0, pitch, size) &&
		pitch == 256 && size == 8192,
		"aligned RGBA8 texture layout is calculated exactly");
	Check(VitaGxmTryRgba8Layout(1, 1, 4, pitch, size) &&
		pitch == 32 && size == 32,
		"linear texture rows align to eight pixels");
	Check(!VitaGxmTryRgba8Layout(64, 32, 255, pitch, size),
		"short source rows are rejected");
	Check(!VitaGxmTryRgba8Layout(0, 32, 0, pitch, size),
		"zero-sized textures are rejected");
	Check(!VitaGxmTryRgba8Layout(
		kVitaGxmMaximumLinearTextureDimension + 1, 1, 0, pitch, size),
		"oversized textures are rejected before allocation");

	uint32_t textureSliceSize = 0;
	uint32_t texturePageSize = 0;
	Check(VitaGxmTryTextureArenaSliceLayout(1, textureSliceSize,
		texturePageSize) && textureSliceSize == 4096 &&
		texturePageSize == 4 * 1024 * 1024,
		"small textures use aligned slices in a retained default page");
	Check(VitaGxmTryTextureArenaSliceLayout(4 * 1024 * 1024 + 1,
		textureSliceSize, texturePageSize) &&
		textureSliceSize == 4 * 1024 * 1024 + 4096 &&
		texturePageSize == textureSliceSize,
		"oversized textures receive a dedicated aligned arena page");
	Check(VitaGxmTryTextureArenaSliceLayout(0xFFFFF000u,
		textureSliceSize, texturePageSize) &&
		textureSliceSize == 0xFFFFF000u &&
		texturePageSize == textureSliceSize,
		"the largest representable aligned slice remains exact");
	Check(!VitaGxmTryTextureArenaSliceLayout(0xFFFFF001u,
		textureSliceSize, texturePageSize),
		"texture slice alignment overflow is rejected");

	uint32_t offset = 0;
	uint32_t next = 0;
	Check(VitaGxmTryArenaAllocation(3, 20, 32, 4, offset, next) &&
		offset == 4 && next == 24,
		"dynamic allocations honor alignment");
	Check(VitaGxmTryArenaAllocation(24, 8, 32, 8, offset, next) &&
		offset == 24 && next == 32,
		"an exact arena fill is accepted");
	Check(!VitaGxmTryArenaAllocation(25, 8, 32, 8, offset, next),
		"arena exhaustion is rejected");
	Check(!VitaGxmTryArenaAllocation(0, 1, 32, 3, offset, next),
		"non-power-of-two alignment is rejected");
	Check(!VitaGxmTryArenaAllocation(UINT32_MAX, 1, UINT32_MAX, 8,
		offset, next), "arena alignment overflow is rejected");

	uint32_t vertices = 0;
	uint32_t indices = 0;
	uint32_t vertexBytes = 0;
	Check(VitaGxmTryQuadBatchLayout(2, 20, vertices, indices, vertexBytes) &&
		vertices == 8 && indices == 12 && vertexBytes == 160,
		"quad batches calculate vertex and triangle-index counts");
	Check(VitaGxmTryQuadBatchLayout(kVitaGxmMaximumQuadBatchQuads, 20,
		vertices, indices, vertexBytes) &&
		vertices == 64000 && indices == 96000 && vertexBytes == 1280000,
		"the maximum batch keeps every U16 index below 64000");
	Check(!VitaGxmTryQuadBatchLayout(
		kVitaGxmMaximumQuadBatchQuads + 1, 20,
		vertices, indices, vertexBytes),
		"a batch that would reference index 64000 is rejected");
	Check(!VitaGxmTryQuadBatchLayout(1, UINT32_MAX,
		vertices, indices, vertexBytes),
		"quad vertex-byte overflow is rejected");
	const uint16_t expectedQuadIndices[12] = {
		0, 1, 2, 2, 3, 0, 4, 5, 6, 6, 7, 4
	};
	bool indicesMatch = true;
	for(uint32_t i = 0; i < 12; ++i)
		indicesMatch = indicesMatch &&
			VitaGxmQuadBatchIndex(i) == expectedQuadIndices[i];
	Check(indicesMatch, "quad indices use the canonical HPL triangle expansion");
	const int quadX[4] = { 0, 1, 1, 0 };
	const int quadY[4] = { 0, 0, 1, 1 };
	int doubledArea = 0;
	bool trianglesFaceTheSameWay = true;
	for(uint32_t triangle = 0; triangle < 2; ++triangle)
	{
		const uint16_t a = VitaGxmQuadBatchIndex(triangle * 3);
		const uint16_t b = VitaGxmQuadBatchIndex(triangle * 3 + 1);
		const uint16_t c = VitaGxmQuadBatchIndex(triangle * 3 + 2);
		const int triangleArea =
			(quadX[b] - quadX[a]) * (quadY[c] - quadY[a]) -
			(quadY[b] - quadY[a]) * (quadX[c] - quadX[a]);
		trianglesFaceTheSameWay = trianglesFaceTheSameWay && triangleArea > 0;
		doubledArea += triangleArea;
	}
	Check(trianglesFaceTheSameWay && doubledArea == 2,
		"TL, TR, BR, BL vertices form two same-facing triangles covering the quad");
	Check(VitaGxmQuadBatchIndex(kVitaGxmMaximumQuadBatchIndices - 2) ==
		63999, "the maximum generated U16 index is exactly 63999");

	uint32_t meshVertexBytes = 0;
	uint32_t meshIndexBytes = 0;
	Check(VitaGxmTryStaticMeshLayout(24, 36, 24,
		meshVertexBytes, meshIndexBytes) &&
		meshVertexBytes == 576 && meshIndexBytes == 72,
		"static triangle-mesh upload sizes are calculated exactly");
	Check(VitaGxmTryStaticMeshLayout(kVitaGxmMaximumStaticMeshVertices,
		3, 24, meshVertexBytes, meshIndexBytes) &&
		meshVertexBytes == kVitaGxmMaximumStaticMeshVertices * 24,
		"all vertices addressable by GXM's U16 source are accepted");
	Check(!VitaGxmTryStaticMeshLayout(
		kVitaGxmMaximumStaticMeshVertices + 1, 3, 24,
		meshVertexBytes, meshIndexBytes),
		"a vertex count outside U16 index space is rejected");
	Check(!VitaGxmTryStaticMeshLayout(4, 4, 24,
		meshVertexBytes, meshIndexBytes),
		"non-triangle index counts are rejected");
	Check(!VitaGxmTryStaticMeshLayout(4,
		kVitaGxmMaximumStaticMeshIndices + 3, 24,
		meshVertexBytes, meshIndexBytes),
		"unbounded static index uploads are rejected");
	Check(!VitaGxmTryStaticMeshLayout(4, 6, UINT32_MAX,
		meshVertexBytes, meshIndexBytes),
		"static vertex-byte overflow is rejected");
	const uint16_t validMeshIndices[6] = { 0, 1, 2, 2, 3, 0 };
	const uint16_t invalidMeshIndices[3] = { 0, 1, 4 };
	Check(VitaGxmStaticMeshIndicesInRange(validMeshIndices, 6, 4),
		"every in-range static mesh index is accepted");
	Check(!VitaGxmStaticMeshIndicesInRange(invalidMeshIndices, 3, 4),
		"an index equal to the vertex count is rejected");
	Check(!VitaGxmStaticMeshIndicesInRange(NULL, 3, 4),
		"a null static index source is rejected");
	float viewportDepth = 0.0f;
	Check(VitaGxmTryDefaultViewportDepth(1.0f, 1.0f, viewportDepth) &&
		viewportDepth == 1.0f,
		"the SDL clear vertex z/w=1 maps exactly to far depth");
	Check(VitaGxmTryDefaultViewportDepth(-1.0f, 1.0f, viewportDepth) &&
		viewportDepth == 0.0f,
		"the default viewport maps negative-one NDC to near depth");
	Check(!VitaGxmTryDefaultViewportDepth(1.0f, 0.0f, viewportDepth),
		"a zero clip-space W is rejected");
	Check(VitaGxmMeshShaderReflectionIsExpected(4, 4, false),
		"the padded RetroArch world-shader reflection is accepted");
	Check(!VitaGxmMeshShaderReflectionIsExpected(3, 2, false),
		"authored stream widths are not mistaken for reflected register widths");
	Check(!VitaGxmMeshShaderReflectionIsExpected(4, 4, true),
		"the SDL GUI vertex ABI cannot be paired with the world fragment");

	if(gFailures != 0)
	{
		std::cerr << gFailures << " Vita GXM resource policy test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita GXM resource policy tests passed\n";
	return EXIT_SUCCESS;
}
