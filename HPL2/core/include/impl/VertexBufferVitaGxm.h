/*
 * Copyright © 2009-2020 Frictional Games
 * Copyright © 2026 HPL2-handyman contributors
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef HPL_VERTEX_BUFFER_VITA_GXM_H
#define HPL_VERTEX_BUFFER_VITA_GXM_H

#if defined(HPL2_VITA)

#include "graphics/VertexBuffer.h"
#include "impl/VitaGxmContext.h"
#include "impl/VitaGxmForwardMeshPolicy.h"

#include <stdint.h>
#include <vector>

namespace hpl {

	class cLowLevelGraphicsVitaGxm;

	/**
	 * Bounded bridge from HPL's legacy CPU vertex arrays to the canonical
	 * 72-byte VitaForward vertex ABI. Static hardware meshes retain native
	 * storage, while software/dynamic/stream meshes are packed on the CPU and
	 * renamed through the context's per-display upload arena at draw time.
	 */
	class cVertexBufferVitaGxm : public iVertexBuffer
	{
	public:
		cVertexBufferVitaGxm(cLowLevelGraphicsVitaGxm* apLowLevelGraphics,
			eVertexBufferType aType, eVertexBufferDrawType aDrawType,
			eVertexBufferUsageType aUsageType, int alReserveVtxSize,
			int alReserveIdxSize);
		~cVertexBufferVitaGxm() override;

		void CreateElementArray(eVertexBufferElement aType,
			eVertexBufferElementFormat aFormat, int alElementNum,
			int alProgramVarIndex = 0) override;
		void AddVertexVec3f(eVertexBufferElement aElement,
			const cVector3f& avVtx) override;
		void AddVertexVec4f(eVertexBufferElement aElement,
			const cVector3f& avVtx, float afW) override;
		void AddVertexColor(eVertexBufferElement aElement,
			const cColor& aColor) override;
		void AddIndex(unsigned int alIndex) override;

		bool Compile(tVertexCompileFlag aFlags) override;
		/**
		 * Compile one immutable triangle mesh from the exact packed VitaForward
		 * cache ABI. The cache pointers may be unaligned. Float4 positions live
		 * only until bounds construction; UInt32 indices retain the existing
		 * element-prefix semantics. Every other authored attribute goes straight
		 * to native storage.
		 */
		bool CompileStaticCacheData(const unsigned char* apPackedVertices,
			uint32_t alVertexCount, uint32_t alVertexByteSize,
			const unsigned char* apPackedIndices, uint32_t alIndexCount,
			uint32_t alIndexByteSize);
		void UpdateData(tVertexElementFlag aTypes, bool abIndices) override;
		void CreateShadowDouble(bool abUpdateData) override;
		void Transform(const cMatrixf& a_mtxTransform) override;

		void Draw(eVertexBufferDrawType aDrawType =
			eVertexBufferDrawType_LastEnum) override;
		void DrawIndices(unsigned int* apIndices, int alCount,
			eVertexBufferDrawType aDrawType =
				eVertexBufferDrawType_LastEnum) override;
		void Bind() override;
		void UnBind() override;

		iVertexBuffer* CreateCopy(eVertexBufferType aType,
			eVertexBufferUsageType aUsageType,
			tVertexElementFlag alVtxToCopy) override;
		cBoundingVolume CreateBoundingVolume() override;

		int GetElementNum(eVertexBufferElement aElement) override;
		eVertexBufferElementFormat GetElementFormat(
			eVertexBufferElement aElement) override;
		int GetElementProgramVarIndex(
			eVertexBufferElement aElement) override;
		float* GetFloatArray(eVertexBufferElement aElement) override;
		int* GetIntArray(eVertexBufferElement aElement) override;
		unsigned char* GetByteArray(
			eVertexBufferElement aElement) override;
		unsigned int* GetIndices() override;
		int GetVertexNum() override;
		int GetIndexNum() override;
		void ResizeArray(eVertexBufferElement aElement, int alSize) override;
		void ResizeIndices(int alSize) override;

		/** Renderer integration surface for the native-GXM backend. */
		const cVitaGxmForwardMesh* GetNativeMeshForPreview() const;
		const cVitaGxmForwardVertex* GetNativeVerticesForPreview() const;
		const uint16_t* GetNativeIndicesForPreview() const;
		unsigned int GetNativeVertexCountForPreview() const;
		unsigned int GetNativeIndexCountForPreview() const;
		bool IsCompiledForPreview() const;
		/**
		 * Release CPU vertex arrays after an immutable combined world mesh has
		 * finished bounds/physics construction. Native vertices and CPU indices
		 * remain valid for rendering and element-prefix selection.
		 */
		bool ReleaseStaticCpuVertexData();

	private:
		struct cElementArray
		{
			cElementArray();

			bool mbPresent;
			eVertexBufferElement mType;
			eVertexBufferElementFormat mFormat;
			int mlElementNum;
			int mlProgramVarIndex;
			tFloatVec mvValues;
		};

		cElementArray* GetElementArray(eVertexBufferElement aElement);
		const cElementArray* GetElementArray(
			eVertexBufferElement aElement) const;
		bool CanMutate(const char* apOperation);
		void AddComponents(eVertexBufferElement aElement,
			const float* apValues, unsigned int alValueCount);
		bool BuildForwardSources(
			cVitaGxmForwardMeshElementSource* apSources,
			unsigned int alSourceCapacity,
			unsigned int& alSourceCount) const;
		bool CreateTangents();
		bool RebuildPackedData(tVertexElementFlag aTypes,
			bool abIndices, bool abFullRebuild);
		bool UploadStaticData();
		void ReleaseStaticPackedStaging();
		void AdvanceSourceRevision();
		unsigned int GetDrawIndexCount() const;
		bool HasNativeAllocation() const;
		bool ReportCompileFailure(const char* apReason) const;
		void ReportUnsupported(const char* apOperation) const;

		cLowLevelGraphicsVitaGxm* mpVitaGraphics;
		cVitaGxmContext* mpContext;
		cElementArray mvElements[eVertexBufferElement_LastEnum];
		tUIntVec mvIndexArray;
		std::vector<cVitaGxmForwardVertex> mvPackedVertices;
		std::vector<uint16_t> mvPackedIndices;
		cVitaGxmForwardMesh mNativeMesh;
		bool mbCompiled;
		bool mbRejectedInput;
		bool mbHasShadowDouble;
		bool mbUseTransientUpload;
		bool mbCpuVertexSourceReleased;
		unsigned int mlSourceRevision;
		unsigned int mlPackedRevision;

		cVertexBufferVitaGxm(const cVertexBufferVitaGxm&);
		cVertexBufferVitaGxm& operator=(const cVertexBufferVitaGxm&);
	};
}

#endif // HPL2_VITA

#endif // HPL_VERTEX_BUFFER_VITA_GXM_H
