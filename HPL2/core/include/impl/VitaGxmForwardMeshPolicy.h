/* Portable vertex packing and index rules for the native Vita forward path. */

#ifndef HPL_VITA_GXM_FORWARD_MESH_POLICY_H
#define HPL_VITA_GXM_FORWARD_MESH_POLICY_H

#include "impl/VitaGxmResourcePolicy.h"

#include <stddef.h>
#include <stdint.h>

namespace hpl {

	enum eVitaGxmForwardMeshSemantic
	{
		eVitaGxmForwardMeshSemantic_Position,
		eVitaGxmForwardMeshSemantic_Normal,
		eVitaGxmForwardMeshSemantic_Color,
		eVitaGxmForwardMeshSemantic_TexCoord,
		eVitaGxmForwardMeshSemantic_Tangent,
		eVitaGxmForwardMeshSemantic_Count
	};

	struct cVitaGxmForwardVertex
	{
		float position[4];
		float normal[3];
		float color[4];
		float texCoord[3];
		float tangent[4];
	};

	static const uint32_t kVitaGxmForwardVertexStride =
		static_cast<uint32_t>(sizeof(cVitaGxmForwardVertex));
	static const uint32_t kVitaGxmForwardPositionOffset =
		static_cast<uint32_t>(offsetof(cVitaGxmForwardVertex, position));
	static const uint32_t kVitaGxmForwardNormalOffset =
		static_cast<uint32_t>(offsetof(cVitaGxmForwardVertex, normal));
	static const uint32_t kVitaGxmForwardColorOffset =
		static_cast<uint32_t>(offsetof(cVitaGxmForwardVertex, color));
	static const uint32_t kVitaGxmForwardTexCoordOffset =
		static_cast<uint32_t>(offsetof(cVitaGxmForwardVertex, texCoord));
	static const uint32_t kVitaGxmForwardTangentOffset =
		static_cast<uint32_t>(offsetof(cVitaGxmForwardVertex, tangent));

	static_assert(sizeof(cVitaGxmForwardVertex) == 72,
		"the Vita forward vertex ABI must remain 72 bytes");
	static_assert(offsetof(cVitaGxmForwardVertex, position) == 0,
		"the Vita forward position offset changed");
	static_assert(offsetof(cVitaGxmForwardVertex, normal) == 16,
		"the Vita forward normal offset changed");
	static_assert(offsetof(cVitaGxmForwardVertex, color) == 28,
		"the Vita forward color offset changed");
	static_assert(offsetof(cVitaGxmForwardVertex, texCoord) == 44,
		"the Vita forward texcoord offset changed");
	static_assert(offsetof(cVitaGxmForwardVertex, tangent) == 56,
		"the Vita forward tangent offset changed");

	struct cVitaGxmForwardMeshSemanticPolicy
	{
		uint32_t mlOffset;
		uint32_t mlComponentCount;
		bool mbRequired;
	};

	struct cVitaGxmForwardMeshElementSource
	{
		eVitaGxmForwardMeshSemantic mSemantic;
		const float* mpValues;
		uint32_t mlValueCount;
		uint32_t mlComponentCount;
	};

	struct cVitaGxmForwardMeshLayout
	{
		int32_t mlSourceElement[eVitaGxmForwardMeshSemantic_Count];
		uint32_t mlVertexCount;
		bool mbUsesDefaultNormal;
		bool mbUsesDefaultColor;
		bool mbUsesDefaultTexCoord;
		bool mbUsesDefaultTangent;
	};

	inline bool VitaGxmGetForwardMeshSemanticPolicy(
		eVitaGxmForwardMeshSemantic aSemantic,
		cVitaGxmForwardMeshSemanticPolicy& aPolicy)
	{
		switch(aSemantic)
		{
		case eVitaGxmForwardMeshSemantic_Position:
			aPolicy.mlOffset = kVitaGxmForwardPositionOffset;
			aPolicy.mlComponentCount = 4;
			aPolicy.mbRequired = true;
			return true;
		case eVitaGxmForwardMeshSemantic_Normal:
			aPolicy.mlOffset = kVitaGxmForwardNormalOffset;
			aPolicy.mlComponentCount = 3;
			aPolicy.mbRequired = false;
			return true;
		case eVitaGxmForwardMeshSemantic_Color:
			aPolicy.mlOffset = kVitaGxmForwardColorOffset;
			aPolicy.mlComponentCount = 4;
			aPolicy.mbRequired = false;
			return true;
		case eVitaGxmForwardMeshSemantic_TexCoord:
			aPolicy.mlOffset = kVitaGxmForwardTexCoordOffset;
			aPolicy.mlComponentCount = 3;
			aPolicy.mbRequired = false;
			return true;
		case eVitaGxmForwardMeshSemantic_Tangent:
			aPolicy.mlOffset = kVitaGxmForwardTangentOffset;
			aPolicy.mlComponentCount = 4;
			aPolicy.mbRequired = false;
			return true;
		default:
			return false;
		}
	}

	inline bool VitaGxmTryBuildForwardMeshLayout(
		const cVitaGxmForwardMeshElementSource* apSources,
		uint32_t alSourceCount, cVitaGxmForwardMeshLayout& aLayout)
	{
		if(apSources == NULL || alSourceCount == 0 ||
			alSourceCount > eVitaGxmForwardMeshSemantic_Count)
			return false;

		cVitaGxmForwardMeshLayout layout;
		for(uint32_t semantic = 0;
			semantic < eVitaGxmForwardMeshSemantic_Count; ++semantic)
			layout.mlSourceElement[semantic] = -1;
		layout.mlVertexCount = 0;
		layout.mbUsesDefaultNormal = false;
		layout.mbUsesDefaultColor = false;
		layout.mbUsesDefaultTexCoord = false;
		layout.mbUsesDefaultTangent = false;

		for(uint32_t sourceIndex = 0; sourceIndex < alSourceCount;
			++sourceIndex)
		{
			const cVitaGxmForwardMeshElementSource& source =
				apSources[sourceIndex];
			cVitaGxmForwardMeshSemanticPolicy policy;
			if(!VitaGxmGetForwardMeshSemanticPolicy(source.mSemantic, policy))
				return false;
			const uint32_t semantic = static_cast<uint32_t>(source.mSemantic);
			if(layout.mlSourceElement[semantic] >= 0 ||
				source.mpValues == NULL || source.mlValueCount == 0 ||
				source.mlComponentCount != policy.mlComponentCount ||
				(source.mlValueCount % source.mlComponentCount) != 0)
				return false;
			const uint32_t vertexCount =
				source.mlValueCount / source.mlComponentCount;
			if(vertexCount == 0 ||
				vertexCount > kVitaGxmMaximumStaticMeshVertices)
				return false;
			if(layout.mlVertexCount == 0)
				layout.mlVertexCount = vertexCount;
			else if(layout.mlVertexCount != vertexCount)
				return false;
			layout.mlSourceElement[semantic] =
				static_cast<int32_t>(sourceIndex);
		}

		for(uint32_t semantic = 0;
			semantic < eVitaGxmForwardMeshSemantic_Count; ++semantic)
		{
			cVitaGxmForwardMeshSemanticPolicy policy;
			if(!VitaGxmGetForwardMeshSemanticPolicy(
				static_cast<eVitaGxmForwardMeshSemantic>(semantic), policy))
				return false;
			if(policy.mbRequired && layout.mlSourceElement[semantic] < 0)
				return false;
		}

		layout.mbUsesDefaultNormal =
			layout.mlSourceElement[eVitaGxmForwardMeshSemantic_Normal] < 0;
		layout.mbUsesDefaultColor =
			layout.mlSourceElement[eVitaGxmForwardMeshSemantic_Color] < 0;
		layout.mbUsesDefaultTexCoord =
			layout.mlSourceElement[eVitaGxmForwardMeshSemantic_TexCoord] < 0;
		layout.mbUsesDefaultTangent =
			layout.mlSourceElement[eVitaGxmForwardMeshSemantic_Tangent] < 0;
		aLayout = layout;
		return true;
	}

	inline bool VitaGxmTryPackForwardMeshVertices(
		const cVitaGxmForwardMeshElementSource* apSources,
		uint32_t alSourceCount, const cVitaGxmForwardMeshLayout& aLayout,
		cVitaGxmForwardVertex* apDestination,
		uint32_t alDestinationVertexCapacity)
	{
		cVitaGxmForwardMeshLayout verifiedLayout;
		if(!VitaGxmTryBuildForwardMeshLayout(apSources, alSourceCount,
			verifiedLayout) || apDestination == NULL ||
			alDestinationVertexCapacity < verifiedLayout.mlVertexCount ||
			verifiedLayout.mlVertexCount != aLayout.mlVertexCount ||
			verifiedLayout.mbUsesDefaultNormal !=
				aLayout.mbUsesDefaultNormal ||
			verifiedLayout.mbUsesDefaultColor != aLayout.mbUsesDefaultColor)
			return false;
		if(verifiedLayout.mbUsesDefaultTexCoord !=
				aLayout.mbUsesDefaultTexCoord ||
			verifiedLayout.mbUsesDefaultTangent !=
				aLayout.mbUsesDefaultTangent)
			return false;
		for(uint32_t semantic = 0;
			semantic < eVitaGxmForwardMeshSemantic_Count; ++semantic)
		{
			if(verifiedLayout.mlSourceElement[semantic] !=
				aLayout.mlSourceElement[semantic])
				return false;
		}

		const int32_t positionSource = aLayout.mlSourceElement[
			eVitaGxmForwardMeshSemantic_Position];
		const int32_t normalSource = aLayout.mlSourceElement[
			eVitaGxmForwardMeshSemantic_Normal];
		const int32_t colorSource = aLayout.mlSourceElement[
			eVitaGxmForwardMeshSemantic_Color];
		const int32_t texCoordSource = aLayout.mlSourceElement[
			eVitaGxmForwardMeshSemantic_TexCoord];
		const int32_t tangentSource = aLayout.mlSourceElement[
			eVitaGxmForwardMeshSemantic_Tangent];

		for(uint32_t vertex = 0; vertex < aLayout.mlVertexCount; ++vertex)
		{
			cVitaGxmForwardVertex& destination = apDestination[vertex];
			for(uint32_t component = 0; component < 4; ++component)
				destination.position[component] = apSources[positionSource].mpValues[
					vertex * 4 + component];
			if(normalSource < 0)
			{
				destination.normal[0] = 0.0f;
				destination.normal[1] = 0.0f;
				destination.normal[2] = 1.0f;
			}
			else
			{
				for(uint32_t component = 0; component < 3; ++component)
					destination.normal[component] =
						apSources[normalSource].mpValues[
							vertex * 3 + component];
			}
			if(colorSource < 0)
			{
				for(uint32_t component = 0; component < 4; ++component)
					destination.color[component] = 1.0f;
			}
			else
			{
				for(uint32_t component = 0; component < 4; ++component)
					destination.color[component] = apSources[colorSource].mpValues[
						vertex * 4 + component];
			}
			if(texCoordSource < 0)
			{
				destination.texCoord[0] = 0.0f;
				destination.texCoord[1] = 0.0f;
				destination.texCoord[2] = 0.0f;
			}
			else
			{
				for(uint32_t component = 0; component < 3; ++component)
					destination.texCoord[component] =
						apSources[texCoordSource].mpValues[
							vertex * 3 + component];
			}
			if(tangentSource < 0)
			{
				destination.tangent[0] = 1.0f;
				destination.tangent[1] = 0.0f;
				destination.tangent[2] = 0.0f;
				destination.tangent[3] = 1.0f;
			}
			else
			{
				for(uint32_t component = 0; component < 4; ++component)
					destination.tangent[component] =
						apSources[tangentSource].mpValues[
							vertex * 4 + component];
			}
		}
		return true;
	}

	inline bool VitaGxmTryForwardMeshUploadLayout(uint32_t alVertexCount,
		uint32_t alIndexCount, uint32_t& alVertexByteSize,
		uint32_t& alIndexByteSize)
	{
		if(alVertexCount == 0 ||
			alVertexCount > kVitaGxmMaximumStaticMeshVertices ||
			alVertexCount > UINT32_MAX / kVitaGxmForwardVertexStride ||
			alIndexCount < 3 || (alIndexCount % 3) != 0 ||
			alIndexCount > UINT32_MAX /
				static_cast<uint32_t>(sizeof(uint16_t)) ||
			alIndexCount > kVitaGxmMaximumStaticMeshIndices)
			return false;
		const uint32_t vertexByteSize =
			alVertexCount * kVitaGxmForwardVertexStride;
		const uint32_t indexByteSize = alIndexCount *
			static_cast<uint32_t>(sizeof(uint16_t));
		alVertexByteSize = vertexByteSize;
		alIndexByteSize = indexByteSize;
		return true;
	}

	inline bool VitaGxmTryConvertForwardMeshIndices(
		const uint32_t* apSourceIndices, uint32_t alIndexCount,
		uint32_t alVertexCount, uint16_t* apDestinationIndices,
		uint32_t alDestinationIndexCapacity)
	{
		uint32_t vertexByteSize = 0;
		uint32_t indexByteSize = 0;
		if(!VitaGxmTryForwardMeshUploadLayout(alVertexCount, alIndexCount,
			vertexByteSize, indexByteSize) || apSourceIndices == NULL ||
			apDestinationIndices == NULL ||
			alDestinationIndexCapacity < alIndexCount)
			return false;
		(void)vertexByteSize;
		(void)indexByteSize;

		// Validate the complete source before writing so a failure cannot leave a
		// partially converted native index buffer.
		for(uint32_t index = 0; index < alIndexCount; ++index)
		{
			if(apSourceIndices[index] >= alVertexCount ||
				apSourceIndices[index] >=
					kVitaGxmMaximumStaticMeshVertices)
				return false;
		}
		for(uint32_t index = 0; index < alIndexCount; ++index)
			apDestinationIndices[index] =
				static_cast<uint16_t>(apSourceIndices[index]);
		return true;
	}
}

#endif // HPL_VITA_GXM_FORWARD_MESH_POLICY_H
