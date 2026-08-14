/*
 * Copyright © 2009-2020 Frictional Games
 * Copyright © 2026 HPL2-handyman contributors
 *
 * GPL-3.0-or-later
 */

#ifndef HPL_LOW_LEVEL_GRAPHICS_VULKAN_H
#define HPL_LOW_LEVEL_GRAPHICS_VULKAN_H

#include "graphics/LowLevelGraphics.h"
#include "impl/VulkanContext.h"

#include <vulkan/vulkan.h>

#include <functional>

namespace hpl {

	class cVertexBufferVulkan;
	class cVulkanProgram;

	/** Direct Vulkan implementation of HPL2's legacy low-level graphics API. */
	class cLowLevelGraphicsVulkan : public iLowLevelGraphics
	{
	public:
		cLowLevelGraphicsVulkan();
		~cLowLevelGraphicsVulkan();

		bool Init(int alWidth, int alHeight, int alDisplay, int alBpp, int abFullscreen,
				  int alMultisampling, eGpuProgramFormat aGpuProgramFormat,
				  const tString& asWindowCaption, const cVector2l& avWindowPos);
		eGpuProgramFormat GetGpuProgramFormat();
		int GetCaps(eGraphicCaps aType);
		void ShowCursor(bool abX);
		void SetWindowGrab(bool abX);
		void SetRelativeMouse(bool abX);
		void SetWindowCaption(const tString& asName);
		bool GetWindowMouseFocus();
		bool GetWindowInputFocus();
		bool GetWindowIsVisible();
		int GetMultisampling();
		cVector2f GetScreenSizeFloat();
		const cVector2l& GetScreenSizeInt();
		bool SetDisplayMode(const cVideoMode& aVideoMode, bool abFullscreen);
		bool GetFullscreenModeActive();
		void SetVsyncActive(bool abX, bool abAdaptive = false);
		void SetMultisamplingActive(bool abX);
		void SetGammaCorrection(float afX);
		float GetGammaCorrection();

		iFontData* CreateFontData(const tString& asName);
		iGpuProgram* CreateGpuProgram(const tString& asName);
		iGpuShader* CreateGpuShader(const tString& asName, eGpuShaderType aType);
		iTexture* CreateTexture(const tString& asName, eTextureType aType, eTextureUsage aUsage);
		iVertexBuffer* CreateVertexBuffer(eVertexBufferType aType,
									eVertexBufferDrawType aDrawType,
									eVertexBufferUsageType aUsageType,
									int alReserveVtxSize = 0, int alReserveIdxSize = 0);
		iFrameBuffer* CreateFrameBuffer(const tString& asName);
		iDepthStencilBuffer* CreateDepthStencilBuffer(const cVector2l& avSize,
													int alDepthBits, int alStencilBits);
		iOcclusionQuery* CreateOcclusionQuery();

		void ClearFrameBuffer(tClearFrameBufferFlag aFlags);
		void SetClearColor(const cColor& aCol);
		void SetClearDepth(float afDepth);
		void SetClearStencil(int alVal);
		void FlushRendering();
		void WaitAndFinishRendering();
		void SwapBuffers();
		void CopyFrameBufferToTexure(iTexture* apTex, const cVector2l& avPos,
									 const cVector2l& avSize, const cVector2l& avTexOffset = 0);
		cBitmap* CopyFrameBufferToBitmap(const cVector2l& avScreenPos = 0,
											 const cVector2l& avScreenSize = -1);
		void SetCurrentFrameBuffer(iFrameBuffer* apFrameBuffer, const cVector2l& avPos = 0,
									   const cVector2l& avSize = -1);
		iFrameBuffer* GetCurrentFrameBuffer();
		void SetFrameBufferDrawTargets(int* apTargets, int alNumOfTargets);

		void SetColorWriteActive(bool abR, bool abG, bool abB, bool abA);
		void SetDepthWriteActive(bool abX);
		void SetCullActive(bool abX);
		void SetCullMode(eCullMode aMode);
		void SetDepthTestActive(bool abX);
		void SetDepthTestFunc(eDepthTestFunc aFunc);
		void SetAlphaTestActive(bool abX);
		void SetAlphaTestFunc(eAlphaTestFunc aFunc, float afRef);
		void SetStencilActive(bool abX);
		void SetStencilWriteMask(unsigned int alMask);
		void SetStencil(eStencilFunc aFunc, int alRef, unsigned int aMask,
						eStencilOp aFailOp, eStencilOp aZFailOp, eStencilOp aZPassOp);
		void SetStencilTwoSide(eStencilFunc aFrontFunc, eStencilFunc aBackFunc,
							   int alRef, unsigned int aMask,
							   eStencilOp aFrontFailOp, eStencilOp aFrontZFailOp,
							   eStencilOp aFrontZPassOp, eStencilOp aBackFailOp,
							   eStencilOp aBackZFailOp, eStencilOp aBackZPassOp);
		void SetScissorActive(bool abX);
		void SetScissorRect(const cVector2l& avPos, const cVector2l& avSize);
		void SetClipPlane(int alIdx, const cPlanef& aPlane);
		cPlanef GetClipPlane(int alIdx);
		void SetClipPlaneActive(int alIdx, bool abX);
		void SetColor(const cColor& aColor);
		void SetBlendActive(bool abX);
		void SetBlendFunc(eBlendFunc aSrcFactor, eBlendFunc aDestFactor);
		void SetBlendFuncSeparate(eBlendFunc aSrcFactorColor, eBlendFunc aDestFactorColor,
								  eBlendFunc aSrcFactorAlpha, eBlendFunc aDestFactorAlpha);
		void SetPolygonOffsetActive(bool abX);
		void SetPolygonOffset(float afBias, float afSlopeScaleBias);

		void PushMatrix(eMatrix aMtxType);
		void PopMatrix(eMatrix aMtxType);
		void SetIdentityMatrix(eMatrix aMtxType);
		void SetMatrix(eMatrix aMtxType, const cMatrixf& aMtx);
		void SetOrthoProjection(const cVector2f& avSize, float afMin, float afMax);
		void SetOrthoProjection(const cVector3f& avMin, const cVector3f& avMax);

		void SetTexture(unsigned int alUnit, iTexture* apTex);
		void SetActiveTextureUnit(unsigned int alUnit);
		void SetTextureEnv(eTextureParam aParam, int alVal);
		void SetTextureConstantColor(const cColor& aColor);

		void DrawTriangle(tVertexVec& avVtx);
		void DrawQuad(const cVector3f& avPos, const cVector2f& avSize,
					  const cColor& aColor = cColor(1, 1));
		void DrawQuad(const cVector3f& avPos, const cVector2f& avSize,
					  const cVector2f& avMinTexCoord, const cVector2f& avMaxTexCoord,
					  const cColor& aColor = cColor(1, 1));
		void DrawQuad(const cVector3f& avPos, const cVector2f& avSize,
					  const cVector2f& avMinTexCoord0, const cVector2f& avMaxTexCoord0,
					  const cVector2f& avMinTexCoord1, const cVector2f& avMaxTexCoord1,
					  const cColor& aColor = cColor(1, 1));
		void DrawQuad(const tVertexVec& avVtx);
		void DrawQuad(const tVertexVec& avVtx, const cColor aCol);
		void DrawQuad(const tVertexVec& avVtx, float afZ);
		void DrawQuad(const tVertexVec& avVtx, float afZ, const cColor& aCol);
		void DrawQuadMultiTex(const tVertexVec& avVtx, const tVector3fVec& avExtraUvs);
		void DrawLine(const cVector3f& avBegin, const cVector3f& avEnd, cColor aCol);
		void DrawLine(const cVector3f& avBegin, const cColor& aBeginCol,
					  const cVector3f& avEnd, const cColor& aEndCol);
		void DrawBoxMinMax(const cVector3f& avMin, const cVector3f& avMax, cColor aCol);
		void DrawSphere(const cVector3f& avPos, float afRadius, cColor aCol);
		void DrawSphere(const cVector3f& avPos, float afRadius,
						cColor aColX, cColor aColY, cColor aColZ);
		void DrawLineQuad(const cRect2f& aRect, float afZ, cColor aCol);
		void DrawLineQuad(const cVector3f& avPos, const cVector2f& avSize, cColor aCol);

		void AddVertexToBatch(const cVertex* apVtx);
		void AddVertexToBatch(const cVertex* apVtx, const cVector3f* avTransform);
		void AddVertexToBatch(const cVertex* apVtx, const cMatrixf* aMtx);
		void AddVertexToBatch_Size2D(const cVertex* apVtx, const cVector3f* avTransform,
									 const cColor* apCol, const float& afW, const float& afH);
		void AddVertexToBatch_Raw(const cVector3f& avPos, const cColor& aColor,
								  const cVector3f& avTex);
		void AddIndexToBatch(int alIndex);
		void AddTexCoordToBatch(unsigned int alUnit, const cVector3f* apCoord);
		void SetBatchTextureUnitActive(unsigned int alUnit, bool abActive);
		void FlushTriBatch(tVtxBatchFlag aTypeFlags, bool abAutoClear = true);
		void FlushQuadBatch(tVtxBatchFlag aTypeFlags, bool abAutoClear = true);
		void ClearBatch();

		// Vulkan resource/backend hooks.
		cVulkanContext& GetVulkanContext();
		const cVulkanContext& GetVulkanContext() const;
		VkDevice GetVulkanDevice() const;
		VkPhysicalDevice GetVulkanPhysicalDevice() const;
		VkCommandBuffer GetCurrentCommandBuffer() const;
		bool EnsureFrameActive();
		bool EnsureRenderingActive();
		// Resolve sampled-image layouts and enter the rendering scope that the
		// next draw will use. Queries call this before vkCmdBeginQuery so draw
		// preparation cannot split a query across rendering instances.
		bool PrepareRenderingForDraw();
		// Explicit synchronization for readback and query consumers. Ordinary
		// FlushRendering only closes the active dynamic-rendering scope.
		bool SubmitFrameCommandsAndWait();
		// Monotonic completion epoch used by query objects to distinguish a newly
		// recorded End from an available bit left by the previous pool use.
		uint64_t GetVulkanSubmissionGeneration() const;
		/** Finish prior uses and remove every cached pipeline owned by a program. */
		void InvalidatePipelinesForProgram(const cVulkanProgram* apProgram);
		unsigned int FindMemoryType(unsigned int alTypeBits,
									VkMemoryPropertyFlags aRequiredProperties) const;
		bool ImmediateSubmit(const std::function<void(VkCommandBuffer)>& aRecorder);
		void WaitDeviceIdle();
		bool DrawVertexBuffer(cVertexBufferVulkan* apBuffer,
							  eVertexBufferDrawType aDrawType,
							  const unsigned int* apOverrideIndices = NULL,
							  int alOverrideCount = 0);
		void SetBoundVertexBuffer(cVertexBufferVulkan* apBuffer);

	private:
		cLowLevelGraphicsVulkan(const cLowLevelGraphicsVulkan&);
		cLowLevelGraphicsVulkan& operator=(const cLowLevelGraphicsVulkan&);

		struct cImpl;
		bool PresentActiveFrame();
		bool SynchronizeSwapchainResources();
		cImpl* mpImpl;
	};
}

#endif // HPL_LOW_LEVEL_GRAPHICS_VULKAN_H
