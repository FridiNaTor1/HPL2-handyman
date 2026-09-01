/*
 * Copyright © 2009-2020 Frictional Games
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef HPL_LOW_LEVEL_GRAPHICS_VITA_GXM_H
#define HPL_LOW_LEVEL_GRAPHICS_VITA_GXM_H

#if defined(HPL2_VITA)

#include "graphics/LowLevelGraphics.h"
#include "impl/GpuShaderVitaGxm.h"
#include "impl/VitaGxmContext.h"
#include "impl/VitaGxmPipelineKey.h"

#include <vector>

struct SDL_Window;

namespace hpl {

	/**
	 * Incremental native-GXM implementation of HPL2's low-level graphics API.
	 *
	 * The display lifecycle, immutable Solid vertex buffers, common 2D images and
	 * authored BC1/BC2/BC3 mip chains are usable now. Remaining resource and draw
	 * paths stay explicit:
	 * unsupported entry points report the missing operation instead of pretending
	 * it worked.
	 */
	class cLowLevelGraphicsVitaGxm : public iLowLevelGraphics
	{
	public:
		cLowLevelGraphicsVitaGxm();
		~cLowLevelGraphicsVitaGxm() override;

		bool Init(int alWidth, int alHeight, int alDisplay, int alBpp,
			int abFullscreen, int alMultisampling,
			eGpuProgramFormat aGpuProgramFormat,
			const tString& asWindowCaption,
			const cVector2l& avWindowPos) override;
		eGpuProgramFormat GetGpuProgramFormat() override;
		int GetCaps(eGraphicCaps aType) override;
		void ShowCursor(bool abX) override;
		void SetWindowGrab(bool abX) override;
		void SetRelativeMouse(bool abX) override;
		void SetWindowCaption(const tString& asName) override;
		bool GetWindowMouseFocus() override;
		bool GetWindowInputFocus() override;
		bool GetWindowIsVisible() override;
		int GetMultisampling() override;
		cVector2f GetScreenSizeFloat() override;
		const cVector2l& GetScreenSizeInt() override;
		bool SetDisplayMode(const cVideoMode& aVideoMode,
			bool abFullscreen) override;
		bool GetFullscreenModeActive() override;
		void SetVsyncActive(bool abX, bool abAdaptive = false) override;
		void SetMultisamplingActive(bool abX) override;
		void SetGammaCorrection(float afX) override;
		float GetGammaCorrection() override;

		iFontData* CreateFontData(const tString& asName) override;
		iGpuProgram* CreateGpuProgram(const tString& asName) override;
		iGpuShader* CreateGpuShader(const tString& asName,
			eGpuShaderType aType) override;
		/* Release process-global vitaShaRK state after startup catalog creation. */
		void FinalizeShaderCatalogStartup();
		/* Developer compiler harnesses disable cache before creating shaders. */
		void SetShaderCacheEnabled(bool abEnabled)
		{
			mbShaderCacheEnabled = abEnabled;
		}
		iTexture* CreateTexture(const tString& asName, eTextureType aType,
			eTextureUsage aUsage) override;
		iVertexBuffer* CreateVertexBuffer(eVertexBufferType aType,
			eVertexBufferDrawType aDrawType,
			eVertexBufferUsageType aUsageType,
			int alReserveVtxSize = 0, int alReserveIdxSize = 0) override;
		iFrameBuffer* CreateFrameBuffer(const tString& asName) override;
		iDepthStencilBuffer* CreateDepthStencilBuffer(
			const cVector2l& avSize, int alDepthBits,
			int alStencilBits) override;
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		/** Narrow experiment factory: the ordinary engine API always remains in
		 * main memory, while the forward scene may explicitly request CDRAM. */
		iDepthStencilBuffer*
			CreateDepthStencilBufferInMemoryDomainForDiagnostics(
				const cVector2l& avSize, int alDepthBits, int alStencilBits,
				eVitaGxmMemoryDomain aRequestedMemoryDomain);
#endif
		iOcclusionQuery* CreateOcclusionQuery() override;

		void ClearFrameBuffer(tClearFrameBufferFlag aFlags) override;
		void SetClearColor(const cColor& aCol) override;
		void SetClearDepth(float afDepth) override;
		void SetClearStencil(int alVal) override;
		void FlushRendering() override;
		void WaitAndFinishRendering() override;
		void SwapBuffers() override;
		bool BeginResourceRetirementBatch() override;
		void EndResourceRetirementBatch() override;
		void CopyFrameBufferToTexure(iTexture* apTex,
			const cVector2l& avPos, const cVector2l& avSize,
			const cVector2l& avTexOffset = 0) override;
		bool CopyPresentedFrameBufferToTexture(iTexture* apTex,
			const cVector2l& avPos, const cVector2l& avSize,
			const cVector2l& avTexOffset = 0) override;
		cBitmap* CopyFrameBufferToBitmap(
			const cVector2l& avScreenPos = 0,
			const cVector2l& avScreenSize = -1) override;
		bool CopyPresentedFrameBufferToHalfRgb8(
			unsigned char* apDestination, unsigned int alDestinationPitch);
		unsigned int GetLastDynamicVertexWaitUsForPreview() const
		{
			return mGxmContext.GetLastDynamicVertexWaitUsForPreview();
		}
		unsigned int GetLastDisplayQueueWaitUsForPreview() const
		{
			return mGxmContext.GetLastDisplayQueueWaitUsForPreview();
		}
		unsigned int GetLastSceneCountForPreview() const
		{
			return mGxmContext.GetLastSceneCountForPreview();
		}
		unsigned int GetLastDisplaySceneCountForPreview() const
		{
			return mGxmContext.GetLastDisplaySceneCountForPreview();
		}
		unsigned int GetLastOffscreenSceneCountForPreview() const
		{
			return mGxmContext.GetLastOffscreenSceneCountForPreview();
		}
		unsigned int GetLastForwardDrawCountForPreview() const
		{
			return mlLastForwardDrawCount;
		}
		unsigned int GetLastForwardTriangleCountForPreview() const
		{
			return mlLastForwardTriangleCount;
		}
		unsigned int GetLastGuiDrawCountForPreview() const
		{
			return mlLastGuiDrawCount;
		}
		unsigned int GetLastGuiQuadCountForPreview() const
		{
			return mlLastGuiQuadCount;
		}
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		void SetGuiRenderingEnabledForDiagnostics(bool abEnabled)
		{
			mbGuiRenderingEnabledForDiagnostics = abEnabled;
		}
		bool GetGuiRenderingEnabledForDiagnostics() const
		{
			return mbGuiRenderingEnabledForDiagnostics;
		}
		unsigned int GetLastSuppressedGuiDrawCountForDiagnostics() const
		{
			return mlLastSuppressedGuiDrawCount;
		}
		unsigned int GetLastSuppressedGuiQuadCountForDiagnostics() const
		{
			return mlLastSuppressedGuiQuadCount;
		}
#endif
		unsigned int GetLiveTextureCountForPreview() const
		{
			return mGxmContext.GetLiveTextureCountForPreview();
		}
		unsigned int GetLiveMeshCountForPreview() const
		{
			return mGxmContext.GetLiveMeshCountForPreview();
		}
		void SetCurrentFrameBuffer(iFrameBuffer* apFrameBuffer,
			const cVector2l& avPos = 0,
			const cVector2l& avSize = -1) override;
		iFrameBuffer* GetCurrentFrameBuffer() override;
		void SetFrameBufferDrawTargets(int* apTargets,
			int alNumOfTargets) override;

		void SetColorWriteActive(bool abR, bool abG, bool abB,
			bool abA) override;
		void SetDepthWriteActive(bool abX) override;
		void SetCullActive(bool abX) override;
		void SetCullMode(eCullMode aMode) override;
		void SetDepthTestActive(bool abX) override;
		void SetDepthTestFunc(eDepthTestFunc aFunc) override;
		void SetAlphaTestActive(bool abX) override;
		void SetAlphaTestFunc(eAlphaTestFunc aFunc, float afRef) override;
		void SetStencilActive(bool abX) override;
		void SetStencilWriteMask(unsigned int alMask) override;
		void SetStencil(eStencilFunc aFunc, int alRef, unsigned int aMask,
			eStencilOp aFailOp, eStencilOp aZFailOp,
			eStencilOp aZPassOp) override;
		void SetStencilTwoSide(eStencilFunc aFrontFunc,
			eStencilFunc aBackFunc, int alRef, unsigned int aMask,
			eStencilOp aFrontFailOp, eStencilOp aFrontZFailOp,
			eStencilOp aFrontZPassOp, eStencilOp aBackFailOp,
			eStencilOp aBackZFailOp, eStencilOp aBackZPassOp) override;
		void SetScissorActive(bool abX) override;
		void SetScissorRect(const cVector2l& avPos,
			const cVector2l& avSize) override;
		void SetClipPlane(int alIdx, const cPlanef& aPlane) override;
		cPlanef GetClipPlane(int alIdx) override;
		void SetClipPlaneActive(int alIdx, bool abX) override;
		void SetColor(const cColor& aColor) override;
		void SetBlendActive(bool abX) override;
		void SetBlendFunc(eBlendFunc aSrcFactor,
			eBlendFunc aDestFactor) override;
		void SetBlendFuncSeparate(eBlendFunc aSrcFactorColor,
			eBlendFunc aDestFactorColor, eBlendFunc aSrcFactorAlpha,
			eBlendFunc aDestFactorAlpha) override;
		void SetPolygonOffsetActive(bool abX) override;
		void SetPolygonOffset(float afBias,
			float afSlopeScaleBias) override;

		void PushMatrix(eMatrix aMtxType) override;
		void PopMatrix(eMatrix aMtxType) override;
		void SetIdentityMatrix(eMatrix aMtxType) override;
		void SetMatrix(eMatrix aMtxType, const cMatrixf& aMtx) override;
		void SetOrthoProjection(const cVector2f& avSize, float afMin,
			float afMax) override;
		void SetOrthoProjection(const cVector3f& avMin,
			const cVector3f& avMax) override;

		void SetTexture(unsigned int alUnit, iTexture* apTex) override;
		void SetActiveTextureUnit(unsigned int alUnit) override;
		void SetTextureEnv(eTextureParam aParam, int alVal) override;
		void SetTextureConstantColor(const cColor& aColor) override;

		void DrawTriangle(tVertexVec& avVtx) override;
		void DrawQuad(const cVector3f& avPos, const cVector2f& avSize,
			const cColor& aColor = cColor(1, 1)) override;
		void DrawQuad(const cVector3f& avPos, const cVector2f& avSize,
			const cVector2f& avMinTexCoord,
			const cVector2f& avMaxTexCoord,
			const cColor& aColor = cColor(1, 1)) override;
		void DrawQuad(const cVector3f& avPos, const cVector2f& avSize,
			const cVector2f& avMinTexCoord0,
			const cVector2f& avMaxTexCoord0,
			const cVector2f& avMinTexCoord1,
			const cVector2f& avMaxTexCoord1,
			const cColor& aColor = cColor(1, 1)) override;
		void DrawQuad(const tVertexVec& avVtx) override;
		void DrawQuad(const tVertexVec& avVtx, const cColor aCol) override;
		void DrawQuad(const tVertexVec& avVtx, float afZ) override;
		void DrawQuad(const tVertexVec& avVtx, float afZ,
			const cColor& aCol) override;
		void DrawQuadMultiTex(const tVertexVec& avVtx,
			const tVector3fVec& avExtraUvs) override;
		void DrawLine(const cVector3f& avBegin, const cVector3f& avEnd,
			cColor aCol) override;
		void DrawLine(const cVector3f& avBegin, const cColor& aBeginCol,
			const cVector3f& avEnd, const cColor& aEndCol) override;
		void DrawBoxMinMax(const cVector3f& avMin, const cVector3f& avMax,
			cColor aCol) override;
		void DrawSphere(const cVector3f& avPos, float afRadius,
			cColor aCol) override;
		void DrawSphere(const cVector3f& avPos, float afRadius,
			cColor aColX, cColor aColY, cColor aColZ) override;
		void DrawLineQuad(const cRect2f& aRect, float afZ,
			cColor aCol) override;
		void DrawLineQuad(const cVector3f& avPos, const cVector2f& avSize,
			cColor aCol) override;

		void AddVertexToBatch(const cVertex* apVtx) override;
		void AddVertexToBatch(const cVertex* apVtx,
			const cVector3f* avTransform) override;
		void AddVertexToBatch(const cVertex* apVtx,
			const cMatrixf* aMtx) override;
		void AddVertexToBatch_Size2D(const cVertex* apVtx,
			const cVector3f* avTransform, const cColor* apCol,
			const float& afW, const float& afH) override;
		void AddVertexToBatch_Raw(const cVector3f& avPos,
			const cColor& aColor, const cVector3f& avTex) override;
		void AddIndexToBatch(int alIndex) override;
		void AddTexCoordToBatch(unsigned int alUnit,
			const cVector3f* apCoord) override;
		void SetBatchTextureUnitActive(unsigned int alUnit,
			bool abActive) override;
		void FlushTriBatch(tVtxBatchFlag aTypeFlags,
			bool abAutoClear = true) override;
		void FlushQuadBatch(tVtxBatchFlag aTypeFlags,
			bool abAutoClear = true) override;
		void ClearBatch() override;

		/** Submit one compiled engine mesh through the currently bound native
		 * forward program. Vertex buffers call this method from Draw(); keeping
		 * pipeline state here preserves iLowLevelGraphics as its sole owner. */
		bool DrawForwardMesh(const cVitaGxmForwardMesh& aMesh,
			unsigned int alIndexCount,
			eVertexBufferDrawType aDrawType);
		/** Renames mutable geometry into the current display frame's mapped GXM
		 * upload arena before submitting it through the same forward pipeline. */
		bool DrawForwardMeshTransient(
			const cVitaGxmForwardVertex* apVertices,
			unsigned int alVertexCount, const uint16_t* apIndices,
			unsigned int alIndexCount, eVertexBufferDrawType aDrawType);

		cVitaGxmContext& GetGxmContextForPreview();
		const cVitaGxmContext& GetGxmContextForPreview() const;
		unsigned int GetReportedFailureCountForPreview() const
		{
			return mlReportedFailureCount;
		}

	private:
		struct cStencilState
		{
			eStencilFunc mFunc;
			int mlRef;
			unsigned int mlReadMask;
			eStencilOp mFailOp;
			eStencilOp mDepthFailOp;
			eStencilOp mDepthPassOp;
		};

		bool EnsureFrameActive();
		bool DrawForwardGeometry(
			const cVitaGxmForwardVertex* apVertices,
			unsigned int alVertexCount, const uint16_t* apIndices,
			unsigned int alIndexCount, eVertexBufferDrawType aDrawType);
		bool DrawGuiQuadBatch(const cVitaGxmGuiVertex* apVertices,
			unsigned int alQuadCount);
		bool ApplyGuiClipState(const float* apWvpMatrix);
		bool ApplyForwardPipelineState();
		bool BindForwardTextures(class cGpuProgramVitaGxm& aProgram);
		bool UploadForwardMatrices(class cGpuProgramVitaGxm& aProgram);
		bool BuildGuiWvp(float* apWvpMatrix) const;
		bool TryGetGuiBlendMode(eVitaGxmGuiBlendMode& aBlendMode) const;
		void ReportContextFailure(const char* apOperation) const;
		void ReportNativeFailure(const char* apOperation, int alResult) const;
		void ReportUnsupported(const char* apOperation) const;
		bool IsValidMatrixType(eMatrix aMtxType) const;
		void InvalidateNativeForwardState();
		void ResetFrameCounters();
		void PublishFrameCounters();
		void ResetCachedState();

		cVitaGxmContext mGxmContext;
		cVitaGxmForwardDrawStateCache mNativeForwardStateCache;
		bool mbForwardMatrixUploadValid;
		const class cGpuProgramVitaGxm* mpForwardMatrixProgram;
		cMatrixf mLastForwardProjectionMatrix;
		cMatrixf mLastForwardModelViewMatrix;
#if defined(HPL2_VITA_RUNTIME_SHADER_COMPILER)
		cVitaGxmShaderCompilerSession mShaderCompilerSession;
#endif
		// SDL's Vita backend only pumps touch, keyboard, and mouse events while
		// it owns a window. GXM owns presentation; this window owns input only.
		SDL_Window* mpSDLInputWindow;
		bool mbShaderCacheEnabled;
		cVitaGxmTexture2D mFallbackTexture;
		bool mbInitialized;
		bool mbVsync;
		bool mbCursorVisible;
		bool mbWindowGrabbed;
		bool mbRelativeMouse;
		bool mbFullscreen;
		int mlMultisampling;
		float mfGammaCorrection;
		eGpuProgramFormat mGpuProgramFormat;
		tString msWindowCaption;
		cVector2l mvScreenSize;

		float mvClearColor[4];
		float mfClearDepth;
		int mlClearStencil;
		iFrameBuffer* mpCurrentFrameBuffer;
		cVector2l mvFrameBufferPos;
		cVector2l mvFrameBufferSize;

		bool mvColorWriteActive[4];
		bool mbDepthWriteActive;
		bool mbCullActive;
		eCullMode mCullMode;
		bool mbDepthTestActive;
		eDepthTestFunc mDepthTestFunc;
		bool mbAlphaTestActive;
		eAlphaTestFunc mAlphaTestFunc;
		float mfAlphaTestRef;
		bool mbStencilActive;
		unsigned int mlStencilWriteMask;
		cStencilState mFrontStencil;
		cStencilState mBackStencil;
		bool mbStencilTwoSided;
		bool mbScissorActive;
		cVector2l mvScissorPos;
		cVector2l mvScissorSize;
		cPlanef mvClipPlanes[kMaxClipPlanes];
		bool mvClipPlaneActive[kMaxClipPlanes];
		float mvCurrentColor[4];
		bool mbBlendActive;
		eBlendFunc mBlendSrcColor;
		eBlendFunc mBlendDestColor;
		eBlendFunc mBlendSrcAlpha;
		eBlendFunc mBlendDestAlpha;
		bool mbPolygonOffsetActive;
		float mfPolygonOffsetBias;
		float mfPolygonOffsetSlopeScaleBias;

		cMatrixf mvMatrices[eMatrix_LastEnum];
		std::vector<cMatrixf> mvMatrixStacks[eMatrix_LastEnum];
		cVitaGxmClipRect mGuiProjectionBounds;
		bool mbGuiProjectionBoundsKnown;
		std::vector<cVitaGxmClipRect> mvGuiProjectionBoundsStack;
		std::vector<bool> mvGuiProjectionBoundsKnownStack;
		iTexture* mvTextures[kMaxTextureUnits];
		class cTextureVitaGxm* mvNativeTextures[kMaxTextureUnits];
		unsigned int mlActiveTextureUnit;
		int mvTextureEnv[kMaxTextureUnits][eTextureParam_LastEnum];
		float mvTextureConstantColor[4];
		bool mvBatchTextureUnitActive[kMaxTextureUnits];
		std::vector<cVitaGxmGuiVertex> mvGuiBatchVertices;
		std::vector<unsigned int> mvGuiBatchIndices;
		unsigned int mlCurrentForwardDrawCount;
		unsigned int mlCurrentForwardTriangleCount;
		unsigned int mlCurrentGuiDrawCount;
		unsigned int mlCurrentGuiQuadCount;
		unsigned int mlLastForwardDrawCount;
		unsigned int mlLastForwardTriangleCount;
		unsigned int mlLastGuiDrawCount;
		unsigned int mlLastGuiQuadCount;
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		bool mbGuiRenderingEnabledForDiagnostics;
		unsigned int mlCurrentSuppressedGuiDrawCount;
		unsigned int mlCurrentSuppressedGuiQuadCount;
		unsigned int mlLastSuppressedGuiDrawCount;
		unsigned int mlLastSuppressedGuiQuadCount;
#endif

		mutable std::vector<tString> mvReportedUnsupportedOperations;
		mutable unsigned int mlReportedFailureCount;

		cLowLevelGraphicsVitaGxm(const cLowLevelGraphicsVitaGxm&);
		cLowLevelGraphicsVitaGxm& operator=(
			const cLowLevelGraphicsVitaGxm&);
	};
}

#endif // HPL2_VITA

#endif // HPL_LOW_LEVEL_GRAPHICS_VITA_GXM_H
