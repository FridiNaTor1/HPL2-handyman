/* Focused host tests for the native Vita forward-mesh ABI and packing rules. */

#include "impl/VitaGxmForwardMeshPolicy.h"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {
	int gFailures = 0;

	void Check(bool abCondition, const std::string& asMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << asMessage << "\n";
		++gFailures;
	}

	bool IsWhite(const float* apColor)
	{
		return apColor[0] == 1.0f && apColor[1] == 1.0f &&
			apColor[2] == 1.0f && apColor[3] == 1.0f;
	}

	std::string ReadVertexBufferSource()
	{
#if defined(HPL2_VITA_VERTEX_BUFFER_SOURCE_PATH)
		std::ifstream input(HPL2_VITA_VERTEX_BUFFER_SOURCE_PATH,
			std::ios::in | std::ios::binary);
		std::ostringstream contents;
		contents << input.rdbuf();
		return contents.str();
#else
		return std::string();
#endif
	}
}

int main()
{
	using namespace hpl;
	Check(kVitaGxmForwardVertexStride == 72,
		"the forward vertex stride is exactly 72 bytes");
	Check(kVitaGxmForwardPositionOffset == 0,
		"position begins at byte zero");
	Check(kVitaGxmForwardNormalOffset == 16,
		"normal begins at byte 16");
	Check(kVitaGxmForwardColorOffset == 28,
		"color begins at byte 28");
	Check(kVitaGxmForwardTexCoordOffset == 44,
		"texcoord begins at byte 44");
	Check(kVitaGxmForwardTangentOffset == 56,
		"tangent begins at byte 56");

	cVitaGxmForwardMeshSemanticPolicy semanticPolicy;
	Check(VitaGxmGetForwardMeshSemanticPolicy(
		eVitaGxmForwardMeshSemantic_Position, semanticPolicy) &&
		semanticPolicy.mlOffset == 0 &&
		semanticPolicy.mlComponentCount == 4 &&
		semanticPolicy.mbRequired,
		"position maps to its required float4 ABI slot");
	Check(VitaGxmGetForwardMeshSemanticPolicy(
		eVitaGxmForwardMeshSemantic_Normal, semanticPolicy) &&
		semanticPolicy.mlOffset == 16 &&
		semanticPolicy.mlComponentCount == 3 &&
		!semanticPolicy.mbRequired,
		"normal maps to its optional float3 ABI slot");
	Check(VitaGxmGetForwardMeshSemanticPolicy(
		eVitaGxmForwardMeshSemantic_Color, semanticPolicy) &&
		semanticPolicy.mlOffset == 28 &&
		semanticPolicy.mlComponentCount == 4 &&
		!semanticPolicy.mbRequired,
		"color maps to its optional float4 ABI slot");
	Check(VitaGxmGetForwardMeshSemanticPolicy(
		eVitaGxmForwardMeshSemantic_TexCoord, semanticPolicy) &&
		semanticPolicy.mlOffset == 44 &&
		semanticPolicy.mlComponentCount == 3 &&
		!semanticPolicy.mbRequired,
		"texcoord maps to its optional float3 ABI slot");
	Check(VitaGxmGetForwardMeshSemanticPolicy(
		eVitaGxmForwardMeshSemantic_Tangent, semanticPolicy) &&
		semanticPolicy.mlOffset == 56 &&
		semanticPolicy.mlComponentCount == 4 &&
		!semanticPolicy.mbRequired,
		"tangent maps to its optional float4 ABI slot");
	Check(!VitaGxmGetForwardMeshSemanticPolicy(
		static_cast<eVitaGxmForwardMeshSemantic>(
			eVitaGxmForwardMeshSemantic_Count), semanticPolicy),
		"an unknown semantic has no ABI mapping");

	const float positions[] = {
		1.0f, 2.0f, 3.0f, 1.0f,
		4.0f, 5.0f, 6.0f, 1.0f
	};
	const float normals[] = {
		0.0f, 1.0f, 0.0f,
		0.0f, 0.0f, 1.0f
	};
	const float colors[] = {
		0.1f, 0.2f, 0.3f, 0.4f,
		0.5f, 0.6f, 0.7f, 0.8f
	};
	const float texCoords[] = {
		0.0f, 0.25f, 0.0f,
		0.75f, 1.0f, 0.0f
	};
	const float tangents[] = {
		1.0f, 0.0f, 0.0f, 1.0f,
		0.0f, 1.0f, 0.0f, -1.0f
	};
	const cVitaGxmForwardMeshElementSource orderedSources[] = {
		{ eVitaGxmForwardMeshSemantic_Position, positions, 8, 4 },
		{ eVitaGxmForwardMeshSemantic_Normal, normals, 6, 3 },
		{ eVitaGxmForwardMeshSemantic_Color, colors, 8, 4 },
		{ eVitaGxmForwardMeshSemantic_TexCoord, texCoords, 6, 3 },
		{ eVitaGxmForwardMeshSemantic_Tangent, tangents, 8, 4 }
	};
	const cVitaGxmForwardMeshElementSource shuffledSources[] = {
		{ eVitaGxmForwardMeshSemantic_Tangent, tangents, 8, 4 },
		{ eVitaGxmForwardMeshSemantic_TexCoord, texCoords, 6, 3 },
		{ eVitaGxmForwardMeshSemantic_Position, positions, 8, 4 },
		{ eVitaGxmForwardMeshSemantic_Color, colors, 8, 4 },
		{ eVitaGxmForwardMeshSemantic_Normal, normals, 6, 3 }
	};
	cVitaGxmForwardMeshLayout orderedLayout;
	cVitaGxmForwardMeshLayout shuffledLayout;
	Check(VitaGxmTryBuildForwardMeshLayout(orderedSources, 5,
		orderedLayout) && orderedLayout.mlVertexCount == 2 &&
		!orderedLayout.mbUsesDefaultColor,
		"a complete forward layout reports its shared vertex count");
	Check(VitaGxmTryBuildForwardMeshLayout(shuffledSources, 5,
		shuffledLayout) && shuffledLayout.mlVertexCount == 2 &&
		!shuffledLayout.mbUsesDefaultColor,
		"semantic sources may arrive in any order");
	cVitaGxmForwardVertex orderedVertices[2];
	cVitaGxmForwardVertex shuffledVertices[2];
	Check(VitaGxmTryPackForwardMeshVertices(orderedSources, 5,
		orderedLayout, orderedVertices, 2),
		"ordered semantic sources pack successfully");
	Check(VitaGxmTryPackForwardMeshVertices(shuffledSources, 5,
		shuffledLayout, shuffledVertices, 2),
		"shuffled semantic sources pack successfully");
	Check(std::memcmp(orderedVertices, shuffledVertices,
		sizeof(orderedVertices)) == 0,
		"semantic ordering cannot change the canonical packed vertices");
	Check(orderedVertices[1].position[0] == 4.0f &&
		orderedVertices[1].normal[2] == 1.0f &&
		orderedVertices[1].color[3] == 0.8f &&
		orderedVertices[1].texCoord[0] == 0.75f &&
		orderedVertices[1].tangent[3] == -1.0f,
		"all semantics land in their exact packed ABI fields");

	const cVitaGxmForwardMeshElementSource noColorSources[] = {
		{ eVitaGxmForwardMeshSemantic_Position, positions, 8, 4 },
		{ eVitaGxmForwardMeshSemantic_Normal, normals, 6, 3 },
		{ eVitaGxmForwardMeshSemantic_TexCoord, texCoords, 6, 3 },
		{ eVitaGxmForwardMeshSemantic_Tangent, tangents, 8, 4 }
	};
	cVitaGxmForwardMeshLayout noColorLayout;
	cVitaGxmForwardVertex noColorVertices[2];
	Check(VitaGxmTryBuildForwardMeshLayout(noColorSources, 4,
		noColorLayout) && noColorLayout.mbUsesDefaultColor &&
		!noColorLayout.mbUsesDefaultNormal &&
		!noColorLayout.mbUsesDefaultTexCoord &&
		!noColorLayout.mbUsesDefaultTangent,
		"omitting color alone selects only the white-color default");
	Check(VitaGxmTryPackForwardMeshVertices(noColorSources, 4,
		noColorLayout, noColorVertices, 2) &&
		IsWhite(noColorVertices[0].color) &&
		IsWhite(noColorVertices[1].color),
		"an omitted color is deterministically synthesized as white");
	Check(!VitaGxmTryPackForwardMeshVertices(noColorSources, 4,
		noColorLayout, noColorVertices, 1),
		"packing rejects a destination smaller than the vertex count");

	const cVitaGxmForwardMeshElementSource positionOnlySources[] = {
		{ eVitaGxmForwardMeshSemantic_Position, positions, 8, 4 }
	};
	cVitaGxmForwardMeshLayout rejectedLayout;
	cVitaGxmForwardMeshLayout positionOnlyLayout;
	cVitaGxmForwardVertex positionOnlyVertices[2];
	Check(VitaGxmTryBuildForwardMeshLayout(positionOnlySources, 1,
		positionOnlyLayout) && positionOnlyLayout.mbUsesDefaultNormal &&
		positionOnlyLayout.mbUsesDefaultColor &&
		positionOnlyLayout.mbUsesDefaultTexCoord &&
		positionOnlyLayout.mbUsesDefaultTangent &&
		VitaGxmTryPackForwardMeshVertices(positionOnlySources, 1,
			positionOnlyLayout, positionOnlyVertices, 2) &&
		positionOnlyVertices[0].normal[0] == 0.0f &&
		positionOnlyVertices[0].normal[1] == 0.0f &&
		positionOnlyVertices[0].normal[2] == 1.0f &&
		IsWhite(positionOnlyVertices[0].color) &&
		positionOnlyVertices[0].texCoord[0] == 0.0f &&
		positionOnlyVertices[0].texCoord[1] == 0.0f &&
		positionOnlyVertices[0].texCoord[2] == 0.0f &&
		positionOnlyVertices[0].tangent[0] == 1.0f &&
		positionOnlyVertices[0].tangent[1] == 0.0f &&
		positionOnlyVertices[0].tangent[2] == 0.0f &&
		positionOnlyVertices[0].tangent[3] == 1.0f,
		"position-only geometry receives deterministic native defaults");
	const cVitaGxmForwardMeshElementSource mismatchedCountSources[] = {
		{ eVitaGxmForwardMeshSemantic_Position, positions, 8, 4 },
		{ eVitaGxmForwardMeshSemantic_Normal, normals, 3, 3 },
		{ eVitaGxmForwardMeshSemantic_TexCoord, texCoords, 6, 3 },
		{ eVitaGxmForwardMeshSemantic_Tangent, tangents, 8, 4 }
	};
	Check(!VitaGxmTryBuildForwardMeshLayout(mismatchedCountSources, 4,
		rejectedLayout), "semantic vertex counts must agree");
	const cVitaGxmForwardMeshElementSource partialSources[] = {
		{ eVitaGxmForwardMeshSemantic_Position, positions, 8, 4 },
		{ eVitaGxmForwardMeshSemantic_Normal, normals, 6, 3 },
		{ eVitaGxmForwardMeshSemantic_TexCoord, texCoords, 5, 3 },
		{ eVitaGxmForwardMeshSemantic_Tangent, tangents, 8, 4 }
	};
	Check(!VitaGxmTryBuildForwardMeshLayout(partialSources, 4,
		rejectedLayout), "a partial semantic vertex is rejected");
	const cVitaGxmForwardMeshElementSource duplicateSources[] = {
		{ eVitaGxmForwardMeshSemantic_Position, positions, 8, 4 },
		{ eVitaGxmForwardMeshSemantic_Position, positions, 8, 4 },
		{ eVitaGxmForwardMeshSemantic_Normal, normals, 6, 3 },
		{ eVitaGxmForwardMeshSemantic_TexCoord, texCoords, 6, 3 },
		{ eVitaGxmForwardMeshSemantic_Tangent, tangents, 8, 4 }
	};
	Check(!VitaGxmTryBuildForwardMeshLayout(duplicateSources, 5,
		rejectedLayout), "duplicate semantic sources are rejected");
	const cVitaGxmForwardMeshElementSource wrongWidthSources[] = {
		{ eVitaGxmForwardMeshSemantic_Position, positions, 8, 3 },
		{ eVitaGxmForwardMeshSemantic_Normal, normals, 6, 3 },
		{ eVitaGxmForwardMeshSemantic_TexCoord, texCoords, 6, 3 },
		{ eVitaGxmForwardMeshSemantic_Tangent, tangents, 8, 4 }
	};
	Check(!VitaGxmTryBuildForwardMeshLayout(wrongWidthSources, 4,
		rejectedLayout), "a semantic with the wrong stream width is rejected");

	uint32_t vertexBytes = 0;
	uint32_t indexBytes = 0;
	Check(VitaGxmTryForwardMeshUploadLayout(3, 3,
		vertexBytes, indexBytes) && vertexBytes == 216 && indexBytes == 6,
		"forward vertex and U16 index upload sizes are exact");
	Check(VitaGxmTryForwardMeshUploadLayout(
		kVitaGxmMaximumStaticMeshVertices, 3, vertexBytes, indexBytes) &&
		vertexBytes == kVitaGxmMaximumStaticMeshVertices * 72,
		"the highest addressable forward vertex count is accepted");
	Check(!VitaGxmTryForwardMeshUploadLayout(
		kVitaGxmMaximumStaticMeshVertices + 1, 3,
		vertexBytes, indexBytes),
		"a vertex count outside the native U16 policy is rejected");
	Check(!VitaGxmTryForwardMeshUploadLayout(3, 4,
		vertexBytes, indexBytes),
		"a non-triangle index count is rejected");
	vertexBytes = 17;
	indexBytes = 19;
	Check(!VitaGxmTryForwardMeshUploadLayout(3, UINT32_MAX,
		vertexBytes, indexBytes) && vertexBytes == 17 && indexBytes == 19,
		"an overflowing index-byte calculation fails without output mutation");
	Check(!VitaGxmTryForwardMeshUploadLayout(3,
		kVitaGxmMaximumStaticMeshIndices + 3, vertexBytes, indexBytes),
		"an impractically large triangle upload is rejected");

	const uint32_t validIndices[] = { 0, 1, 2, 2, 63999, 0 };
	uint16_t nativeIndices[6] = { 0, 0, 0, 0, 0, 0 };
	Check(VitaGxmTryConvertForwardMeshIndices(validIndices, 6, 64000,
		nativeIndices, 6) && nativeIndices[0] == 0 &&
		nativeIndices[1] == 1 && nativeIndices[2] == 2 &&
		nativeIndices[4] == 63999,
		"valid U32 engine indices convert exactly to native U16 indices");
	const uint32_t equalVertexCount[] = { 0, 1, 3 };
	uint16_t untouchedIndices[3] = { 0xBEEF, 0xBEEF, 0xBEEF };
	Check(!VitaGxmTryConvertForwardMeshIndices(equalVertexCount, 3, 3,
		untouchedIndices, 3) && untouchedIndices[0] == 0xBEEF &&
		untouchedIndices[1] == 0xBEEF && untouchedIndices[2] == 0xBEEF,
		"an index equal to vertex count fails before destination mutation");
	const uint32_t outsideNativeRange[] = { 0, 1, 64000 };
	Check(!VitaGxmTryConvertForwardMeshIndices(outsideNativeRange, 3,
		64000, untouchedIndices, 3),
		"index 64000 is outside the native forward-mesh range");
	const uint32_t overflowingIndex[] = { 0, 1, UINT32_MAX };
	Check(!VitaGxmTryConvertForwardMeshIndices(overflowingIndex, 3, 3,
		untouchedIndices, 3),
		"a U32 index cannot silently truncate to U16");
	Check(!VitaGxmTryConvertForwardMeshIndices(validIndices, 4, 64000,
		untouchedIndices, 3),
		"index conversion preserves the triangle-list requirement");
	Check(!VitaGxmTryConvertForwardMeshIndices(validIndices, 6, 64000,
		nativeIndices, 5),
		"index conversion rejects a short destination");
	Check(!VitaGxmTryConvertForwardMeshIndices(NULL, 3, 3,
		untouchedIndices, 3) &&
		!VitaGxmTryConvertForwardMeshIndices(equalVertexCount, 3, 3,
			NULL, 3),
		"non-empty index conversion requires both buffers");

	std::vector<cVitaGxmForwardVertex> packedVertices(4);
	std::vector<uint16_t> packedIndices(6);
	std::vector<cVitaGxmForwardVertex>().swap(packedVertices);
	std::vector<uint16_t>().swap(packedIndices);
	Check(packedVertices.empty() && packedVertices.capacity() == 0,
		"retiring immutable static upload releases packed vertex capacity");
	Check(packedIndices.empty() && packedIndices.capacity() == 0,
		"retiring immutable static upload releases packed index capacity");
	packedVertices.resize(2);
	packedIndices.resize(3);
	const uint32_t rebuiltIndices[] = { 0, 1, 0 };
	Check(VitaGxmTryPackForwardMeshVertices(positionOnlySources, 1,
		positionOnlyLayout, &packedVertices[0],
		static_cast<uint32_t>(packedVertices.size())) &&
		VitaGxmTryConvertForwardMeshIndices(rebuiltIndices, 3, 2,
			&packedIndices[0], static_cast<uint32_t>(packedIndices.size())) &&
		packedVertices[1].position[0] == 4.0f &&
		packedIndices[0] == 0 && packedIndices[1] == 1 &&
		packedIndices[2] == 0,
		"released vertex and index staging rebuild correctly after a mutation");

	const std::string vertexBufferSource = ReadVertexBufferSource();
	Check(!vertexBufferSource.empty(),
		"the native vertex-buffer source is available for drift checks");
	Check(vertexBufferSource.find(
		"RebuildPackedData(aTypes, abIndices, false)") != std::string::npos,
		"UpdateData forwards its exact dirty streams to the packed update");
	Check(vertexBufferSource.find(
		"if((aTypes & semanticFlag) == 0) continue;") != std::string::npos,
		"unchanged interleaved semantics are not repacked");
	Check(vertexBufferSource.find(
		"const bool rebuildIndices = abFullRebuild || abIndices ||") !=
			std::string::npos,
		"indices are converted only when dirty or invalidated by layout");
	Check(vertexBufferSource.find(
		"sources[eVitaGxmForwardMeshSemantic_Count]") != std::string::npos,
		"forward source descriptors use bounded stack storage");
	Check(vertexBufferSource.find(
		"std::vector<cVitaGxmForwardVertex> vertices") ==
			std::string::npos &&
		vertexBufferSource.find("std::vector<uint16_t> indices") ==
			std::string::npos,
		"packed updates retain vector capacity instead of allocating temporaries");
	Check(vertexBufferSource.find(
		"mlPackedRevision == mlSourceRevision") != std::string::npos,
		"draw eligibility fails closed when packed data is stale");
	const size_t uploadStart = vertexBufferSource.find(
		"bool cVertexBufferVitaGxm::UploadStaticData()");
	const size_t compileStart = vertexBufferSource.find(
		"bool cVertexBufferVitaGxm::Compile(", uploadStart);
	const std::string uploadSource = uploadStart != std::string::npos &&
		compileStart != std::string::npos
		? vertexBufferSource.substr(uploadStart, compileStart - uploadStart)
		: std::string();
	const size_t createMesh = uploadSource.find("CreateForwardMesh(");
	const size_t releaseStaging = uploadSource.find(
		"ReleaseStaticPackedStaging();");
	Check(createMesh != std::string::npos &&
		releaseStaging != std::string::npos && releaseStaging > createMesh,
		"a successful immutable native upload retires packed staging");
	Check(vertexBufferSource.find(
		"std::vector<cVitaGxmForwardVertex>().swap(mvPackedVertices);") !=
			std::string::npos &&
		vertexBufferSource.find(
			"std::vector<uint16_t>().swap(mvPackedIndices);") !=
			std::string::npos,
		"static retirement releases both packed vector allocations");
	Check(vertexBufferSource.find(
		"? mNativeMesh.GetVertices() :") != std::string::npos &&
		vertexBufferSource.find(
			"? mNativeMesh.GetIndices() :") != std::string::npos,
		"native readback selects the owned mesh after static staging retires");
	Check(vertexBufferSource.find(
		"BuildForwardSources(sources,") != std::string::npos &&
		vertexBufferSource.find(
			"&mvIndexArray[0], static_cast<uint32_t>(mvIndexArray.size())") !=
			std::string::npos &&
		vertexBufferSource.find(
			"RebuildPackedData(aTypes, abIndices, false)") !=
			std::string::npos,
		"mutation rebuilds retired staging from retained semantic and index data");

	if(gFailures != 0)
	{
		std::cerr << gFailures <<
			" Vita GXM vertex layout policy test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita GXM vertex layout policy tests passed\n";
	return EXIT_SUCCESS;
}
