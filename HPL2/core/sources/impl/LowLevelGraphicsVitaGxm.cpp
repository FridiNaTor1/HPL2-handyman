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

#include "impl/LowLevelGraphicsVitaGxm.h"

#if defined(HPL2_VITA)

#include "impl/DepthStencilBufferVitaGxm.h"
#include "impl/FrameBufferVitaGxm.h"
#include "impl/GpuProgramVitaGxm.h"
#include "impl/GpuShaderVitaGxm.h"
#include "impl/TextureVitaGxm.h"
#include "impl/VertexBufferVitaGxm.h"
#include "impl/VitaGxmNormalMatrixPolicy.h"
#include "impl/VitaGxmResourcePolicy.h"
#include "graphics/Bitmap.h"
#if !defined(HPL2_VITA_GXM_MINIMAL_TEST_RUNTIME)
#include "impl/SDLCompat.h"
#include "impl/SDLFontData.h"
#endif

#include "math/Math.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <type_traits>

namespace hpl {

	namespace {
		void MakeIdentity(cMatrixf& aMatrix)
		{
			for(int row = 0; row < 4; ++row)
			{
				for(int column = 0; column < 4; ++column)
					aMatrix.m[row][column] = row == column ? 1.0f : 0.0f;
			}
		}

		cMatrixf MultiplyMatrices(const cMatrixf& aLeft,
			const cMatrixf& aRight)
		{
			cMatrixf result;
			for(int row = 0; row < 4; ++row)
			{
				for(int column = 0; column < 4; ++column)
				{
					result.m[row][column] = 0.0f;
					for(int element = 0; element < 4; ++element)
						result.m[row][column] +=
							aLeft.m[row][element] * aRight.m[element][column];
				}
			}
			return result;
		}

		cVector3f TransformPoint(const cMatrixf& aMatrix,
			const cVector3f& aPoint)
		{
			return cVector3f(
				aMatrix.m[0][0] * aPoint.x +
				aMatrix.m[0][1] * aPoint.y +
				aMatrix.m[0][2] * aPoint.z + aMatrix.m[0][3],
				aMatrix.m[1][0] * aPoint.x +
				aMatrix.m[1][1] * aPoint.y +
				aMatrix.m[1][2] * aPoint.z + aMatrix.m[1][3],
				aMatrix.m[2][0] * aPoint.x +
				aMatrix.m[2][1] * aPoint.y +
				aMatrix.m[2][2] * aPoint.z + aMatrix.m[2][3]);
		}

		bool MakeOrtho(cMatrixf& aMatrix, float afLeft, float afRight,
			float afBottom, float afTop, float afNear, float afFar)
		{
			const float width = afRight - afLeft;
			const float height = afTop - afBottom;
			const float depth = afFar - afNear;
			if(width == 0.0f || height == 0.0f || depth == 0.0f)
				return false;

			MakeIdentity(aMatrix);
			aMatrix.m[0][0] = 2.0f / width;
			aMatrix.m[1][1] = 2.0f / height;
			aMatrix.m[2][2] = -2.0f / depth;
			aMatrix.m[0][3] = -(afRight + afLeft) / width;
			aMatrix.m[1][3] = -(afTop + afBottom) / height;
			aMatrix.m[2][3] = -(afFar + afNear) / depth;
			return true;
		}

		unsigned char FloatColorToByte(float afValue)
		{
			if(!(afValue > 0.0f)) return 0;
			if(afValue >= 1.0f) return 255;
			return static_cast<unsigned char>(afValue * 255.0f + 0.5f);
		}

		cVitaGxmGuiVertex MakeGuiVertex(float afX, float afY,
			float afU, float afV, const cColor& aColor)
		{
			cVitaGxmGuiVertex vertex;
			vertex.x = afX;
			vertex.y = afY;
			vertex.u = afU;
			vertex.v = afV;
			vertex.r = FloatColorToByte(aColor.r);
			vertex.g = FloatColorToByte(aColor.g);
			vertex.b = FloatColorToByte(aColor.b);
			vertex.a = FloatColorToByte(aColor.a);
			return vertex;
		}

		bool ToGxmDepthFunc(eDepthTestFunc aFunc,
			SceGxmDepthFunc& aResult)
		{
			switch(aFunc)
			{
			case eDepthTestFunc_Never:
				aResult = SCE_GXM_DEPTH_FUNC_NEVER; return true;
			case eDepthTestFunc_Less:
				aResult = SCE_GXM_DEPTH_FUNC_LESS; return true;
			case eDepthTestFunc_LessOrEqual:
				aResult = SCE_GXM_DEPTH_FUNC_LESS_EQUAL; return true;
			case eDepthTestFunc_Greater:
				aResult = SCE_GXM_DEPTH_FUNC_GREATER; return true;
			case eDepthTestFunc_GreaterOrEqual:
				aResult = SCE_GXM_DEPTH_FUNC_GREATER_EQUAL; return true;
			case eDepthTestFunc_Equal:
				aResult = SCE_GXM_DEPTH_FUNC_EQUAL; return true;
			case eDepthTestFunc_NotEqual:
				aResult = SCE_GXM_DEPTH_FUNC_NOT_EQUAL; return true;
			case eDepthTestFunc_Always:
				aResult = SCE_GXM_DEPTH_FUNC_ALWAYS; return true;
			default:
				return false;
			}
		}

		bool ToGxmStencilFunc(eStencilFunc aFunc,
			SceGxmStencilFunc& aResult)
		{
			switch(aFunc)
			{
			case eStencilFunc_Never:
				aResult = SCE_GXM_STENCIL_FUNC_NEVER; return true;
			case eStencilFunc_Less:
				aResult = SCE_GXM_STENCIL_FUNC_LESS; return true;
			case eStencilFunc_LessOrEqual:
				aResult = SCE_GXM_STENCIL_FUNC_LESS_EQUAL; return true;
			case eStencilFunc_Greater:
				aResult = SCE_GXM_STENCIL_FUNC_GREATER; return true;
			case eStencilFunc_GreaterOrEqual:
				aResult = SCE_GXM_STENCIL_FUNC_GREATER_EQUAL; return true;
			case eStencilFunc_Equal:
				aResult = SCE_GXM_STENCIL_FUNC_EQUAL; return true;
			case eStencilFunc_NotEqual:
				aResult = SCE_GXM_STENCIL_FUNC_NOT_EQUAL; return true;
			case eStencilFunc_Always:
				aResult = SCE_GXM_STENCIL_FUNC_ALWAYS; return true;
			default:
				return false;
			}
		}

		bool ToGxmStencilOp(eStencilOp aOp, SceGxmStencilOp& aResult)
		{
			switch(aOp)
			{
			case eStencilOp_Keep:
				aResult = SCE_GXM_STENCIL_OP_KEEP; return true;
			case eStencilOp_Zero:
				aResult = SCE_GXM_STENCIL_OP_ZERO; return true;
			case eStencilOp_Replace:
				aResult = SCE_GXM_STENCIL_OP_REPLACE; return true;
			case eStencilOp_Increment:
				aResult = SCE_GXM_STENCIL_OP_INCR; return true;
			case eStencilOp_Decrement:
				aResult = SCE_GXM_STENCIL_OP_DECR; return true;
			case eStencilOp_Invert:
				aResult = SCE_GXM_STENCIL_OP_INVERT; return true;
			case eStencilOp_IncrementWrap:
				aResult = SCE_GXM_STENCIL_OP_INCR_WRAP; return true;
			case eStencilOp_DecrementWrap:
				aResult = SCE_GXM_STENCIL_OP_DECR_WRAP; return true;
			default:
				return false;
			}
		}

		bool ToGxmBlendFactor(eBlendFunc aFactor,
			SceGxmBlendFactor& aResult)
		{
			switch(aFactor)
			{
			case eBlendFunc_Zero:
				aResult = SCE_GXM_BLEND_FACTOR_ZERO; return true;
			case eBlendFunc_One:
				aResult = SCE_GXM_BLEND_FACTOR_ONE; return true;
			case eBlendFunc_SrcColor:
				aResult = SCE_GXM_BLEND_FACTOR_SRC_COLOR; return true;
			case eBlendFunc_OneMinusSrcColor:
				aResult = SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_COLOR; return true;
			case eBlendFunc_DestColor:
				aResult = SCE_GXM_BLEND_FACTOR_DST_COLOR; return true;
			case eBlendFunc_OneMinusDestColor:
				aResult = SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_COLOR; return true;
			case eBlendFunc_SrcAlpha:
				aResult = SCE_GXM_BLEND_FACTOR_SRC_ALPHA; return true;
			case eBlendFunc_OneMinusSrcAlpha:
				aResult = SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; return true;
			case eBlendFunc_DestAlpha:
				aResult = SCE_GXM_BLEND_FACTOR_DST_ALPHA; return true;
			case eBlendFunc_OneMinusDestAlpha:
				aResult = SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_ALPHA; return true;
			case eBlendFunc_SrcAlphaSaturate:
				aResult = SCE_GXM_BLEND_FACTOR_SRC_ALPHA_SATURATE; return true;
			default:
				return false;
			}
		}

		unsigned int ClampStencilByte(int alValue)
		{
			if(alValue <= 0) return 0;
			if(alValue >= 255) return 255;
			return static_cast<unsigned int>(alValue);
		}
	}

	static_assert(!std::is_abstract<cLowLevelGraphicsVitaGxm>::value,
		"cLowLevelGraphicsVitaGxm must implement the complete iLowLevelGraphics API");

	cLowLevelGraphicsVitaGxm::cLowLevelGraphicsVitaGxm()
		: mbForwardMatrixUploadValid(false), mpForwardMatrixProgram(NULL),
		  mpSDLInputWindow(NULL), mbShaderCacheEnabled(true),
		  mbInitialized(false), mbVsync(true),
		  mbWindowGrabbed(false), mbRelativeMouse(false), mbFullscreen(true),
		  mlMultisampling(0), mfGammaCorrection(1.0f),
		  mGpuProgramFormat(eGpuProgramFormat_CG),
		  mvScreenSize(static_cast<int>(cVitaGxmContext::kScreenWidth),
			static_cast<int>(cVitaGxmContext::kScreenHeight)),
		  mfClearDepth(1.0f), mlClearStencil(0), mpCurrentFrameBuffer(NULL),
		  mvFrameBufferPos(0), mvFrameBufferSize(mvScreenSize),
		  mbDepthWriteActive(true), mbCullActive(false),
		  mCullMode(eCullMode_CounterClockwise), mbDepthTestActive(true),
		  mDepthTestFunc(eDepthTestFunc_LessOrEqual),
		  mbAlphaTestActive(false), mAlphaTestFunc(eAlphaTestFunc_Always),
		  mfAlphaTestRef(0.0f), mbStencilActive(false),
		  mlStencilWriteMask(0xFFFFFFFFu), mbStencilTwoSided(false),
		  mbScissorActive(false), mvScissorPos(0),
		  mvScissorSize(mvScreenSize), mbBlendActive(false),
		  mBlendSrcColor(eBlendFunc_One), mBlendDestColor(eBlendFunc_Zero),
		  mBlendSrcAlpha(eBlendFunc_One), mBlendDestAlpha(eBlendFunc_Zero),
		  mbPolygonOffsetActive(false), mfPolygonOffsetBias(0.0f),
		  mfPolygonOffsetSlopeScaleBias(0.0f),
		  mbGuiProjectionBoundsKnown(false), mlActiveTextureUnit(0),
		  mlCurrentForwardDrawCount(0), mlCurrentForwardTriangleCount(0),
		  mlCurrentGuiDrawCount(0), mlCurrentGuiQuadCount(0),
		  mlLastForwardDrawCount(0), mlLastForwardTriangleCount(0),
		  mlLastGuiDrawCount(0), mlLastGuiQuadCount(0),
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		  mbGuiRenderingEnabledForDiagnostics(true),
		  mlCurrentSuppressedGuiDrawCount(0),
		  mlCurrentSuppressedGuiQuadCount(0),
		  mlLastSuppressedGuiDrawCount(0),
		  mlLastSuppressedGuiQuadCount(0),
#endif
		  mlReportedFailureCount(0)
	{
		ResetCachedState();
	}

	cLowLevelGraphicsVitaGxm::~cLowLevelGraphicsVitaGxm()
	{
		// Shutdown can deliberately stop accepting frames while keeping the
		// native context alive so externally owned resources can be retired and
		// teardown retried.  Key destruction off the native lifetime rather than
		// the operational flag or that retry path would leak the complete owner.
		if(mGxmContext.IsNativeContextAlive())
		{
			mGxmContext.WaitIdle();
			if(mFallbackTexture.NeedsRetirement() &&
				!mGxmContext.RetireTexture2D(mFallbackTexture))
				ReportContextFailure("Retire fallback texture");
#if defined(HPL2_VITA_RUNTIME_SHADER_COMPILER)
			mShaderCompilerSession.Shutdown();
#endif
			mGxmContext.Shutdown();
			if(mGxmContext.IsNativeContextAlive())
				ReportContextFailure("Final native context shutdown");
		}
		else
		{
#if defined(HPL2_VITA_RUNTIME_SHADER_COMPILER)
			mShaderCompilerSession.Shutdown();
#endif
		}
#if !defined(HPL2_VITA_GXM_MINIMAL_TEST_RUNTIME)
		if(mpSDLInputWindow)
		{
			SDL_DestroyWindow(mpSDLInputWindow);
			mpSDLInputWindow = NULL;
		}
#endif
		mbInitialized = false;
	}

	void cLowLevelGraphicsVitaGxm::InvalidateNativeForwardState()
	{
		mNativeForwardStateCache.Invalidate();
		mbForwardMatrixUploadValid = false;
		mpForwardMatrixProgram = NULL;
	}

	void cLowLevelGraphicsVitaGxm::ResetCachedState()
	{
		InvalidateNativeForwardState();
		mvClearColor[0] = 0.0f;
		mvClearColor[1] = 0.0f;
		mvClearColor[2] = 0.0f;
		mvClearColor[3] = 1.0f;
		for(int i = 0; i < 4; ++i)
		{
			mvColorWriteActive[i] = true;
			mvCurrentColor[i] = 1.0f;
			mvTextureConstantColor[i] = 1.0f;
		}

		mFrontStencil.mFunc = eStencilFunc_Always;
		mFrontStencil.mlRef = 0;
		mFrontStencil.mlReadMask = 0xFFFFFFFFu;
		mFrontStencil.mFailOp = eStencilOp_Keep;
		mFrontStencil.mDepthFailOp = eStencilOp_Keep;
		mFrontStencil.mDepthPassOp = eStencilOp_Keep;
		mBackStencil = mFrontStencil;

		for(int i = 0; i < kMaxClipPlanes; ++i)
			mvClipPlaneActive[i] = false;
		for(int i = 0; i < eMatrix_LastEnum; ++i)
		{
			MakeIdentity(mvMatrices[i]);
			mvMatrixStacks[i].clear();
		}
		mGuiProjectionBounds.mfX = 0.0f;
		mGuiProjectionBounds.mfY = 0.0f;
		mGuiProjectionBounds.mfWidth = 0.0f;
		mGuiProjectionBounds.mfHeight = 0.0f;
		mbGuiProjectionBoundsKnown = false;
		mvGuiProjectionBoundsStack.clear();
		mvGuiProjectionBoundsKnownStack.clear();
		for(int unit = 0; unit < kMaxTextureUnits; ++unit)
		{
			mvTextures[unit] = NULL;
			mvNativeTextures[unit] = NULL;
			mvBatchTextureUnitActive[unit] = false;
			for(int param = 0; param < eTextureParam_LastEnum; ++param)
				mvTextureEnv[unit][param] = 0;
		}
		mvGuiBatchVertices.clear();
		mvGuiBatchIndices.clear();
		mlReportedFailureCount = 0;
	}

	bool cLowLevelGraphicsVitaGxm::Init(int alWidth, int alHeight,
		int alDisplay, int alBpp, int abFullscreen, int alMultisampling,
		eGpuProgramFormat aGpuProgramFormat, const tString& asWindowCaption,
		const cVector2l& avWindowPos)
	{
		(void)alWidth;
		(void)alHeight;
		(void)alDisplay;
		(void)alBpp;
		(void)abFullscreen;
		(void)alMultisampling;
		(void)avWindowPos;
		InvalidateNativeForwardState();

		msWindowCaption = asWindowCaption;
		(void)aGpuProgramFormat;
		mGpuProgramFormat = eGpuProgramFormat_CG;
		mvScreenSize = cVector2l(
			static_cast<int>(cVitaGxmContext::kScreenWidth),
			static_cast<int>(cVitaGxmContext::kScreenHeight));
		mvFrameBufferSize = mvScreenSize;
		mbFullscreen = true;
		mlMultisampling = 0;

#if !defined(HPL2_VITA_GXM_MINIMAL_TEST_RUNTIME)
		// VITA_PumpEvents deliberately skips touch, keyboard, and mouse polling
		// until the SDL Vita video backend has a window. The previous graphics
		// backend created one as part of display setup; native GXM presents
		// directly, so retain a non-rendering SDL window solely as the event
		// target. No SDL surface or graphics context is requested.
		if(mpSDLInputWindow == NULL)
		{
			mpSDLInputWindow = SDL_CreateWindow(msWindowCaption.c_str(),
				SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
				mvScreenSize.x, mvScreenSize.y, SDL_WINDOW_SHOWN);
			if(mpSDLInputWindow == NULL)
			{
				Error("Unable to create the Vita SDL input window: %s\n",
					SDL_GetError());
				return false;
			}
		}
#endif

		if(mGxmContext.IsInitialized())
		{
			mbInitialized = mFallbackTexture.IsValid();
			return mbInitialized;
		}

		mGxmContext.SetVsync(mbVsync);
		mbInitialized = mGxmContext.Init();
		if(!mbInitialized)
		{
			ReportContextFailure("Init");
			return false;
		}

		const unsigned char whitePixel[4] = { 255, 255, 255, 255 };
		if(!mGxmContext.CreateTextureRgba8(mFallbackTexture, 1, 1,
			whitePixel, sizeof(whitePixel)))
		{
			ReportContextFailure("Create fallback texture");
			mGxmContext.Shutdown();
			mbInitialized = false;
		}
		return mbInitialized;
	}

	eGpuProgramFormat cLowLevelGraphicsVitaGxm::GetGpuProgramFormat()
	{
		return mGpuProgramFormat;
	}

	int cLowLevelGraphicsVitaGxm::GetCaps(eGraphicCaps aType)
	{
		switch(aType)
		{
		case eGraphicCaps_VertexBufferObject:
		case eGraphicCaps_RenderToTexture:
		case eGraphicCaps_TwoSideStencil:
		case eGraphicCaps_TextureCompression:
		case eGraphicCaps_TextureCompression_DXTC:
		case eGraphicCaps_PackedDepthStencil:
		case eGraphicCaps_PolygonOffset:
		case eGraphicCaps_ShaderModel_2:
		case eGraphicCaps_ShaderModel_3:
		case eGraphicCaps_RenderTargetTextureYOriginTop:
			return 1;
		case eGraphicCaps_MaxTextureImageUnits:
			return kMaxTextureUnits;
		case eGraphicCaps_MaxTextureCoordUnits:
			return 1;
		case eGraphicCaps_MaxUserClipPlanes:
			return 4;
		case eGraphicCaps_MaxDrawBuffers:
		case eGraphicCaps_MaxColorRenderTargets:
			return 1;
		default:
			return 0;
		}
	}

	void cLowLevelGraphicsVitaGxm::ShowCursor(bool abX)
	{
		mbCursorVisible = abX;
	}

	void cLowLevelGraphicsVitaGxm::SetWindowGrab(bool abX)
	{
		mbWindowGrabbed = abX;
	}

	void cLowLevelGraphicsVitaGxm::SetRelativeMouse(bool abX)
	{
		mbRelativeMouse = abX;
	}

	void cLowLevelGraphicsVitaGxm::SetWindowCaption(const tString& asName)
	{
		msWindowCaption = asName;
	}

	bool cLowLevelGraphicsVitaGxm::GetWindowMouseFocus()
	{
		return mbInitialized && mGxmContext.IsInitialized();
	}

	bool cLowLevelGraphicsVitaGxm::GetWindowInputFocus()
	{
		return mbInitialized && mGxmContext.IsInitialized();
	}

	bool cLowLevelGraphicsVitaGxm::GetWindowIsVisible()
	{
		return mbInitialized && mGxmContext.IsInitialized();
	}

	int cLowLevelGraphicsVitaGxm::GetMultisampling()
	{
		return mlMultisampling;
	}

	cVector2f cLowLevelGraphicsVitaGxm::GetScreenSizeFloat()
	{
		return cVector2f(static_cast<float>(mvScreenSize.x),
			static_cast<float>(mvScreenSize.y));
	}

	const cVector2l& cLowLevelGraphicsVitaGxm::GetScreenSizeInt()
	{
		return mvScreenSize;
	}

	bool cLowLevelGraphicsVitaGxm::SetDisplayMode(
		const cVideoMode& aVideoMode, bool abFullscreen)
	{
		(void)aVideoMode;
		(void)abFullscreen;
		const cVector2l screenSize(
			static_cast<int>(cVitaGxmContext::kScreenWidth),
			static_cast<int>(cVitaGxmContext::kScreenHeight));
		if(mvFrameBufferPos != cVector2l(0) || mvFrameBufferSize != screenSize)
			mNativeForwardStateCache.MarkRasterStateChanged();
		mvScreenSize = screenSize;
		mvFrameBufferPos = cVector2l(0);
		mvFrameBufferSize = mvScreenSize;
		mbFullscreen = true;
		return true;
	}

	bool cLowLevelGraphicsVitaGxm::GetFullscreenModeActive()
	{
		return mbFullscreen;
	}

	void cLowLevelGraphicsVitaGxm::SetVsyncActive(bool abX,
		bool abAdaptive)
	{
		(void)abAdaptive;
		mbVsync = abX;
		mGxmContext.SetVsync(abX);
	}

	void cLowLevelGraphicsVitaGxm::SetMultisamplingActive(bool abX)
	{
		mlMultisampling = 0;
		if(abX)
			ReportUnsupported("SetMultisamplingActive (fixed non-MSAA display)");
	}

	void cLowLevelGraphicsVitaGxm::SetGammaCorrection(float afX)
	{
		if(afX != afX)
			mfGammaCorrection = 1.0f;
		else if(afX < 0.3f)
			mfGammaCorrection = 0.3f;
		else if(afX > 2.0f)
			mfGammaCorrection = 2.0f;
		else
			mfGammaCorrection = afX;
	}

	float cLowLevelGraphicsVitaGxm::GetGammaCorrection()
	{
		return mfGammaCorrection;
	}

	iFontData* cLowLevelGraphicsVitaGxm::CreateFontData(
		const tString& asName)
	{
#if defined(HPL2_VITA_GXM_MINIMAL_TEST_RUNTIME)
		(void)asName;
		ReportUnsupported(
			"CreateFontData (omitted from isolated GXM test runtime)");
		return NULL;
#else
		return hplNew(cSDLFontData, (asName, this));
#endif
	}

	iGpuProgram* cLowLevelGraphicsVitaGxm::CreateGpuProgram(
		const tString& asName)
	{
		if(!mbInitialized || !mGxmContext.IsInitialized())
		{
			ReportUnsupported("CreateGpuProgram before Init");
			return NULL;
		}
		return hplNew(cGpuProgramVitaGxm, (asName, mGxmContext));
	}

	iGpuShader* cLowLevelGraphicsVitaGxm::CreateGpuShader(
		const tString& asName, eGpuShaderType aType)
	{
		if(!mbInitialized || !mGxmContext.IsInitialized() ||
			(aType != eGpuShaderType_Vertex &&
			 aType != eGpuShaderType_Fragment))
		{
			ReportUnsupported("CreateGpuShader with invalid state or stage");
			return NULL;
		}
#if defined(HPL2_VITA_RUNTIME_SHADER_COMPILER)
		return hplNew(cGpuShaderVitaGxm,
			(asName, aType, mShaderCompilerSession, mbShaderCacheEnabled));
#else
		return hplNew(cGpuShaderVitaGxm,
			(asName, aType, mbShaderCacheEnabled));
#endif
	}

	void cLowLevelGraphicsVitaGxm::FinalizeShaderCatalogStartup()
	{
#if defined(HPL2_VITA_RUNTIME_SHADER_COMPILER)
		mShaderCompilerSession.Shutdown();
#endif
	}

	iTexture* cLowLevelGraphicsVitaGxm::CreateTexture(
		const tString& asName, eTextureType aType, eTextureUsage aUsage)
	{
		const bool normalTexture = aUsage == eTextureUsage_Normal &&
			(aType == eTextureType_2D || aType == eTextureType_Rect ||
			 aType == eTextureType_CubeMap);
		const bool renderTarget = aUsage == eTextureUsage_RenderTarget &&
			(aType == eTextureType_2D || aType == eTextureType_Rect);
		if(!normalTexture && !renderTarget)
		{
			ReportUnsupported(
				"CreateTexture type/usage combination");
			return NULL;
		}
		return new cTextureVitaGxm(asName, L"", aType, aUsage, this);
	}

	iVertexBuffer* cLowLevelGraphicsVitaGxm::CreateVertexBuffer(
		eVertexBufferType aType, eVertexBufferDrawType aDrawType,
		eVertexBufferUsageType aUsageType, int alReserveVtxSize,
		int alReserveIdxSize)
	{
		if((aType != eVertexBufferType_Hardware &&
			aType != eVertexBufferType_Software) ||
			(aDrawType != eVertexBufferDrawType_Tri &&
			 aDrawType != eVertexBufferDrawType_Quad) ||
			(aUsageType != eVertexBufferUsageType_Static &&
			 aUsageType != eVertexBufferUsageType_Dynamic &&
			 aUsageType != eVertexBufferUsageType_Stream))
		{
			ReportUnsupported("CreateVertexBuffer type/usage/topology");
			return NULL;
		}
		return new cVertexBufferVitaGxm(this, aType, aDrawType, aUsageType,
			alReserveVtxSize, alReserveIdxSize);
	}

	iFrameBuffer* cLowLevelGraphicsVitaGxm::CreateFrameBuffer(
		const tString& asName)
	{
		if(!mbInitialized || !mGxmContext.IsInitialized())
		{
			ReportUnsupported("CreateFrameBuffer before Init");
			return NULL;
		}
		return new cFrameBufferVitaGxm(asName, this, &mGxmContext);
	}

	iDepthStencilBuffer* cLowLevelGraphicsVitaGxm::CreateDepthStencilBuffer(
		const cVector2l& avSize, int alDepthBits, int alStencilBits)
	{
		if(!mbInitialized || !mGxmContext.IsInitialized())
		{
			ReportUnsupported("CreateDepthStencilBuffer before Init");
			return NULL;
		}
		cDepthStencilBufferVitaGxm* pBuffer =
			new cDepthStencilBufferVitaGxm(avSize, alDepthBits,
				alStencilBits, &mGxmContext);
		if(pBuffer->IsValid()) return pBuffer;
		delete pBuffer;
		return NULL;
	}

#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
	iDepthStencilBuffer*
	cLowLevelGraphicsVitaGxm::
		CreateDepthStencilBufferInMemoryDomainForDiagnostics(
			const cVector2l& avSize, int alDepthBits, int alStencilBits,
			eVitaGxmMemoryDomain aRequestedMemoryDomain)
	{
		if(!mbInitialized || !mGxmContext.IsInitialized() ||
			!VitaGxmMemoryDomainIsValid(aRequestedMemoryDomain) ||
			(aRequestedMemoryDomain ==
				eVitaGxmMemoryDomain_DedicatedCdram &&
				(alDepthBits != 16 || alStencilBits != 0)))
		{
			ReportUnsupported(
				"diagnostics depth/stencil memory-domain request");
			return NULL;
		}
		cDepthStencilBufferVitaGxm* pBuffer =
			new cDepthStencilBufferVitaGxm(avSize, alDepthBits,
				alStencilBits, &mGxmContext, aRequestedMemoryDomain);
		if(pBuffer->IsValid()) return pBuffer;
		delete pBuffer;
		return NULL;
	}
#endif

	iOcclusionQuery* cLowLevelGraphicsVitaGxm::CreateOcclusionQuery()
	{
		ReportUnsupported("CreateOcclusionQuery");
		return NULL;
	}

	bool cLowLevelGraphicsVitaGxm::EnsureFrameActive()
	{
		if(!mbInitialized || !mGxmContext.IsInitialized())
		{
			ReportUnsupported("frame operation before Init");
			return false;
		}
		if(mGxmContext.IsFrameActive()) return true;
		// A native transition failure can abandon its logical frame after the
		// previous offscreen scene was already submitted. Never carry that stale
		// high-level binding into the fresh display scene opened below.
		if(mpCurrentFrameBuffer != NULL)
		{
			mpCurrentFrameBuffer->PostBindUpdate();
			mpCurrentFrameBuffer = NULL;
			mvFrameBufferPos = cVector2l(0);
			mvFrameBufferSize = mvScreenSize;
		}
		// sceGxmBeginScene establishes a fresh native state domain.
		InvalidateNativeForwardState();
		ResetFrameCounters();
		if(mGxmContext.BeginFrame()) return true;
		ReportContextFailure("BeginFrame");
		return false;
	}

	void cLowLevelGraphicsVitaGxm::ClearFrameBuffer(
		tClearFrameBufferFlag aFlags)
	{
		const tClearFrameBufferFlag recognizedFlags =
			eClearFrameBufferFlag_Color |
			eClearFrameBufferFlag_Depth |
			eClearFrameBufferFlag_Stencil;
		if((aFlags & recognizedFlags) == 0 || !EnsureFrameActive()) return;
		// Native clear helpers install their own programs and raster state.
		InvalidateNativeForwardState();
		const cVector2l targetSize = mpCurrentFrameBuffer != NULL
			? mpCurrentFrameBuffer->GetSize() : mvScreenSize;
		int clearLeft = 0;
		int clearTop = 0;
		int clearRight = targetSize.x;
		int clearBottom = targetSize.y;
		if(mbScissorActive)
		{
			clearLeft = std::max(0, mvScissorPos.x);
			clearTop = std::max(0, mvScissorPos.y);
			clearRight = std::min(targetSize.x,
				mvScissorPos.x + std::max(0, mvScissorSize.x));
			clearBottom = std::min(targetSize.y,
				mvScissorPos.y + std::max(0, mvScissorSize.y));
		}
		if(clearRight <= clearLeft || clearBottom <= clearTop) return;
		const unsigned int clearX = static_cast<unsigned int>(clearLeft);
		const unsigned int clearY = static_cast<unsigned int>(clearTop);
		const unsigned int clearWidth =
			static_cast<unsigned int>(clearRight - clearLeft);
		const unsigned int clearHeight =
			static_cast<unsigned int>(clearBottom - clearTop);
		if((aFlags & eClearFrameBufferFlag_Color) != 0)
		{
			if(!mGxmContext.Clear(mvClearColor[0], mvClearColor[1],
				mvClearColor[2], mvClearColor[3], clearX, clearY,
				clearWidth, clearHeight))
				ReportContextFailure("Clear");
		}
		if((aFlags & eClearFrameBufferFlag_Depth) != 0)
		{
			if(!mGxmContext.ClearDepth(mfClearDepth, clearX, clearY,
				clearWidth, clearHeight))
				ReportContextFailure("ClearDepth");
		}
		if((aFlags & eClearFrameBufferFlag_Stencil) != 0)
			ReportUnsupported("ClearFrameBuffer stencil");
	}

	void cLowLevelGraphicsVitaGxm::SetClearColor(const cColor& aCol)
	{
		mvClearColor[0] = aCol.r;
		mvClearColor[1] = aCol.g;
		mvClearColor[2] = aCol.b;
		mvClearColor[3] = aCol.a;
	}

	void cLowLevelGraphicsVitaGxm::SetClearDepth(float afDepth)
	{
		mfClearDepth = afDepth == afDepth ? afDepth : 1.0f;
	}

	void cLowLevelGraphicsVitaGxm::SetClearStencil(int alVal)
	{
		mlClearStencil = alVal;
	}

	void cLowLevelGraphicsVitaGxm::FlushRendering()
	{
		// GXM records directly into the active scene; submission occurs at present.
	}

	void cLowLevelGraphicsVitaGxm::WaitAndFinishRendering()
	{
		if(!mGxmContext.IsInitialized()) return;
		if(mGxmContext.IsFrameActive())
		{
			// Synchronization submits and restarts the active native scene.
			InvalidateNativeForwardState();
			if(!mGxmContext.SynchronizeActiveScene())
				ReportContextFailure("SynchronizeActiveScene");
			return;
		}
		mGxmContext.WaitIdle();
	}

	void cLowLevelGraphicsVitaGxm::SwapBuffers()
	{
		// Presentation ends the active scene even if target restoration fails.
		InvalidateNativeForwardState();
		if(!EnsureFrameActive()) return;
		// Keep the low-level binding cache and the context's active surface in
		// lockstep. EndFrame has a final fail-safe display restore, but ordinary
		// presentation must perform the transition through this owner so a caller
		// that forgot to unbind an FBO cannot poison the next frame's cache.
		if(mpCurrentFrameBuffer != NULL)
			SetCurrentFrameBuffer(NULL);
		if(!mGxmContext.IsFrameActive())
		{
			if(mpCurrentFrameBuffer != NULL)
			{
				mpCurrentFrameBuffer->PostBindUpdate();
				mpCurrentFrameBuffer = NULL;
				mvFrameBufferPos = cVector2l(0);
				mvFrameBufferSize = mvScreenSize;
			}
			return;
		}
		const bool ended = mGxmContext.EndFrame();
		if(ended) PublishFrameCounters();
		else ReportContextFailure("EndFrame");
		if(!mGxmContext.IsFrameActive() && mpCurrentFrameBuffer != NULL)
		{
			mpCurrentFrameBuffer->PostBindUpdate();
			mpCurrentFrameBuffer = NULL;
			mvFrameBufferPos = cVector2l(0);
			mvFrameBufferSize = mvScreenSize;
		}
	}

	bool cLowLevelGraphicsVitaGxm::BeginResourceRetirementBatch()
	{
		if(!mGxmContext.IsInitialized()) return false;
		if(mGxmContext.BeginRetirementBatch()) return true;
		ReportContextFailure("BeginRetirementBatch");
		return false;
	}

	void cLowLevelGraphicsVitaGxm::EndResourceRetirementBatch()
	{
		if(!mGxmContext.EndRetirementBatch())
			ReportContextFailure("EndRetirementBatch");
	}

	void cLowLevelGraphicsVitaGxm::CopyFrameBufferToTexure(
		iTexture* apTex, const cVector2l& avPos, const cVector2l& avSize,
		const cVector2l& avTexOffset)
	{
		cTextureVitaGxm* pTexture =
			dynamic_cast<cTextureVitaGxm*>(apTex);
		cVitaGxmTexture2D* pNativeTexture = pTexture != NULL
			? pTexture->GetNativeTextureForTransfer() : NULL;
		if(pNativeTexture == NULL || pNativeTexture->IsCube() ||
			pNativeTexture->IsCompressed())
		{
			ReportUnsupported(
				"CopyFrameBufferToTexure destination texture");
			return;
		}
		if(avPos.x < 0 || avPos.y < 0 || avTexOffset.x < 0 ||
			avTexOffset.y < 0)
		{
			ReportUnsupported("CopyFrameBufferToTexure negative rectangle");
			return;
		}
		const cVector2l sourceSize = avSize.x < 0 || avSize.y < 0
			? cVector2l(mvFrameBufferSize.x - avPos.x,
				mvFrameBufferSize.y - avPos.y) : avSize;
		if(sourceSize.x <= 0 || sourceSize.y <= 0 ||
			avPos.x > mvFrameBufferSize.x - sourceSize.x ||
			avPos.y > mvFrameBufferSize.y - sourceSize.y ||
			avTexOffset.x >
				static_cast<int>(pNativeTexture->GetWidth()) - sourceSize.x ||
			avTexOffset.y >
				static_cast<int>(pNativeTexture->GetHeight()) - sourceSize.y)
		{
			ReportUnsupported("CopyFrameBufferToTexure out-of-bounds rectangle");
			return;
		}
		if(!EnsureFrameActive()) return;
		// The transfer submits and restarts the active native scene.
		InvalidateNativeForwardState();
		if(!mGxmContext.CopyActiveColorSurfaceToTexture(*pNativeTexture,
			static_cast<unsigned int>(mvFrameBufferPos.x + avPos.x),
			static_cast<unsigned int>(mvFrameBufferPos.y + avPos.y),
			static_cast<unsigned int>(sourceSize.x),
			static_cast<unsigned int>(sourceSize.y),
			static_cast<unsigned int>(avTexOffset.x),
			static_cast<unsigned int>(avTexOffset.y)))
			ReportContextFailure("CopyActiveColorSurfaceToTexture");
	}

	bool cLowLevelGraphicsVitaGxm::CopyPresentedFrameBufferToTexture(
		iTexture* apTex, const cVector2l& avPos, const cVector2l& avSize,
		const cVector2l& avTexOffset)
	{
		cTextureVitaGxm* pTexture =
			dynamic_cast<cTextureVitaGxm*>(apTex);
		cVitaGxmTexture2D* pNativeTexture = pTexture != NULL
			? pTexture->GetNativeTextureForTransfer() : NULL;
		if(pNativeTexture == NULL || pNativeTexture->IsCube() ||
			pNativeTexture->IsCompressed())
		{
			ReportUnsupported(
				"CopyPresentedFrameBufferToTexture destination texture");
			return false;
		}
		if(avPos.x < 0 || avPos.y < 0 || avTexOffset.x < 0 ||
			avTexOffset.y < 0)
		{
			ReportUnsupported(
				"CopyPresentedFrameBufferToTexture negative rectangle");
			return false;
		}
		const cVector2l sourceSize = avSize.x < 0 || avSize.y < 0
			? cVector2l(mvScreenSize.x - avPos.x,
				mvScreenSize.y - avPos.y) : avSize;
		if(sourceSize.x <= 0 || sourceSize.y <= 0 ||
			avPos.x > mvScreenSize.x - sourceSize.x ||
			avPos.y > mvScreenSize.y - sourceSize.y ||
			avTexOffset.x >
				static_cast<int>(pNativeTexture->GetWidth()) - sourceSize.x ||
			avTexOffset.y >
				static_cast<int>(pNativeTexture->GetHeight()) - sourceSize.y)
		{
			ReportUnsupported(
				"CopyPresentedFrameBufferToTexture out-of-bounds rectangle");
			return false;
		}
		InvalidateNativeForwardState();
		if(!mGxmContext.CopyPresentedColorSurfaceToTexture(*pNativeTexture,
			static_cast<unsigned int>(avPos.x),
			static_cast<unsigned int>(avPos.y),
			static_cast<unsigned int>(sourceSize.x),
			static_cast<unsigned int>(sourceSize.y),
			static_cast<unsigned int>(avTexOffset.x),
			static_cast<unsigned int>(avTexOffset.y)))
		{
			ReportContextFailure("CopyPresentedColorSurfaceToTexture");
			return false;
		}
		return true;
	}

	cBitmap* cLowLevelGraphicsVitaGxm::CopyFrameBufferToBitmap(
		const cVector2l& avScreenPos, const cVector2l& avScreenSize)
	{
		const cVector2l size = avScreenSize.x < 0 || avScreenSize.y < 0
			? cVector2l(mvScreenSize.x - avScreenPos.x,
				mvScreenSize.y - avScreenPos.y) : avScreenSize;
		if(avScreenPos.x < 0 || avScreenPos.y < 0 || size.x <= 0 ||
			size.y <= 0 || avScreenPos.x > mvScreenSize.x - size.x ||
			avScreenPos.y > mvScreenSize.y - size.y)
		{
			ReportUnsupported("CopyFrameBufferToBitmap rectangle");
			return NULL;
		}

		cBitmap* pBitmap = hplNew(cBitmap, ());
		pBitmap->CreateData(cVector3l(size.x, size.y, 1),
			ePixelFormat_RGBA, 0, 0);
		cBitmapData* pData = pBitmap->GetData(0, 0);
		if(pData == NULL || pData->mpData == NULL ||
			!mGxmContext.CopyPresentedColorSurfaceToRgba8(pData->mpData,
				static_cast<unsigned int>(size.x) * 4u,
				static_cast<unsigned int>(avScreenPos.x),
				static_cast<unsigned int>(avScreenPos.y),
				static_cast<unsigned int>(size.x),
				static_cast<unsigned int>(size.y)))
		{
			ReportContextFailure("CopyPresentedColorSurfaceToRgba8");
			hplDelete(pBitmap);
			return NULL;
		}
		return pBitmap;
	}

	bool cLowLevelGraphicsVitaGxm::CopyPresentedFrameBufferToHalfRgb8(
		unsigned char* apDestination, unsigned int alDestinationPitch)
	{
		InvalidateNativeForwardState();
		if(!mGxmContext.CopyPresentedColorSurfaceToHalfRgb8(
			apDestination, alDestinationPitch))
		{
			ReportContextFailure("CopyPresentedColorSurfaceToHalfRgb8");
			return false;
		}
		return true;
	}

	void cLowLevelGraphicsVitaGxm::SetCurrentFrameBuffer(
		iFrameBuffer* apFrameBuffer, const cVector2l& avPos,
		const cVector2l& avSize)
	{
		cFrameBufferVitaGxm* pNativeFrameBuffer = NULL;
		cVector2l targetSize = mvScreenSize;
		if(apFrameBuffer != NULL)
		{
			pNativeFrameBuffer =
				dynamic_cast<cFrameBufferVitaGxm*>(apFrameBuffer);
			if(pNativeFrameBuffer == NULL)
			{
				ReportUnsupported("SetCurrentFrameBuffer foreign target");
				return;
			}
			if(!pNativeFrameBuffer->IsCompiled())
			{
				if(mGxmContext.IsFrameActive() ||
					!pNativeFrameBuffer->CompileAndValidate())
				{
					Error("[vita-gxm] Could not compile framebuffer '%s': %s "
						"(0x%08X).\n", apFrameBuffer->GetName().c_str(),
						pNativeFrameBuffer->GetLastError(),
						static_cast<unsigned int>(
							pNativeFrameBuffer->GetLastErrorCode()));
					return;
				}
			}
			targetSize = apFrameBuffer->GetSize();
		}

		const cVector2l viewSize = avSize.x < 0 || avSize.y < 0
			? targetSize : avSize;
		if(avPos.x < 0 || avPos.y < 0 || viewSize.x <= 0 ||
			viewSize.y <= 0 || avPos.x > targetSize.x - viewSize.x ||
			avPos.y > targetSize.y - viewSize.y)
		{
			ReportUnsupported("SetCurrentFrameBuffer viewport rectangle");
			return;
		}
		if(mpCurrentFrameBuffer == apFrameBuffer)
		{
			if(mvFrameBufferPos != avPos || mvFrameBufferSize != viewSize)
				mNativeForwardStateCache.MarkRasterStateChanged();
			mvFrameBufferPos = avPos;
			mvFrameBufferSize = viewSize;
			return;
		}

		// Merely selecting the default target before the first draw must not open
		// a frame. Every real target transition, however, is a GXM scene boundary.
		if(mpCurrentFrameBuffer == NULL && apFrameBuffer == NULL)
		{
			if(mvFrameBufferPos != avPos || mvFrameBufferSize != viewSize)
				mNativeForwardStateCache.MarkRasterStateChanged();
			mvFrameBufferPos = avPos;
			mvFrameBufferSize = viewSize;
			return;
		}
		if(!mGxmContext.IsFrameActive() && pNativeFrameBuffer != NULL)
		{
			// The forward renderer's first useful pass is its smaller scene-color
			// target. Beginning there avoids an empty 960x544 GXM scene and its
			// otherwise redundant depth load/store before the final composite.
			InvalidateNativeForwardState();
			ResetFrameCounters();
			if(!mGxmContext.BeginFrameOffscreen(
				pNativeFrameBuffer->GetNativeRenderTarget(),
				pNativeFrameBuffer->GetNativeColorSurface(),
				pNativeFrameBuffer->GetNativeDepthStencilSurface(),
				static_cast<unsigned int>(targetSize.x),
				static_cast<unsigned int>(targetSize.y)))
			{
				ReportContextFailure("BeginFrameOffscreen");
				return;
			}
			mpCurrentFrameBuffer = apFrameBuffer;
			mvFrameBufferPos = avPos;
			mvFrameBufferSize = viewSize;
			return;
		}
		if(!EnsureFrameActive()) return;
		// Every render-target switch ends one GXM scene and begins another.
		InvalidateNativeForwardState();
		bool switched = false;
		if(pNativeFrameBuffer != NULL)
		{
			switched = mGxmContext.SwitchToOffscreenScene(
				pNativeFrameBuffer->GetNativeRenderTarget(),
				pNativeFrameBuffer->GetNativeColorSurface(),
				pNativeFrameBuffer->GetNativeDepthStencilSurface(),
				static_cast<unsigned int>(targetSize.x),
				static_cast<unsigned int>(targetSize.y));
		}
		else
		{
			switched = mGxmContext.SwitchToDisplayScene();
		}
		if(!switched)
		{
			// A failed native begin attempts to restore the preceding scene. If that
			// rollback also fails the context abandons the frame, so retire the old
			// cache entry now rather than treating it as bound on the next display.
			if(!mGxmContext.IsFrameActive())
			{
				if(mpCurrentFrameBuffer != NULL)
					mpCurrentFrameBuffer->PostBindUpdate();
				mpCurrentFrameBuffer = NULL;
				mvFrameBufferPos = cVector2l(0);
				mvFrameBufferSize = mvScreenSize;
			}
			ReportContextFailure(pNativeFrameBuffer != NULL
				? "SwitchToOffscreenScene" : "SwitchToDisplayScene");
			return;
		}
		if(mpCurrentFrameBuffer != NULL)
			mpCurrentFrameBuffer->PostBindUpdate();
		mpCurrentFrameBuffer = apFrameBuffer;
		mvFrameBufferPos = avPos;
		mvFrameBufferSize = viewSize;
	}

	iFrameBuffer* cLowLevelGraphicsVitaGxm::GetCurrentFrameBuffer()
	{
		return mpCurrentFrameBuffer;
	}

	void cLowLevelGraphicsVitaGxm::SetFrameBufferDrawTargets(
		int* apTargets, int alNumOfTargets)
	{
		if(alNumOfTargets == 0) return;
		if(alNumOfTargets != 1 || (apTargets != NULL && apTargets[0] != 0))
			ReportUnsupported("SetFrameBufferDrawTargets (MRT)");
	}

	void cLowLevelGraphicsVitaGxm::SetColorWriteActive(bool abR, bool abG,
		bool abB, bool abA)
	{
		if(mvColorWriteActive[0] == abR && mvColorWriteActive[1] == abG &&
			mvColorWriteActive[2] == abB && mvColorWriteActive[3] == abA)
			return;
		mvColorWriteActive[0] = abR;
		mvColorWriteActive[1] = abG;
		mvColorWriteActive[2] = abB;
		mvColorWriteActive[3] = abA;
		mNativeForwardStateCache.MarkFragmentStateChanged();
	}

	void cLowLevelGraphicsVitaGxm::SetDepthWriteActive(bool abX)
	{
		if(mbDepthWriteActive == abX) return;
		mbDepthWriteActive = abX;
		if(mbDepthTestActive)
			mNativeForwardStateCache.MarkRasterStateChanged();
	}

	void cLowLevelGraphicsVitaGxm::SetCullActive(bool abX)
	{
		if(mbCullActive == abX) return;
		mbCullActive = abX;
		mNativeForwardStateCache.MarkRasterStateChanged();
	}

	void cLowLevelGraphicsVitaGxm::SetCullMode(eCullMode aMode)
	{
		if(mCullMode == aMode) return;
		mCullMode = aMode;
		if(mbCullActive)
			mNativeForwardStateCache.MarkRasterStateChanged();
	}

	void cLowLevelGraphicsVitaGxm::SetDepthTestActive(bool abX)
	{
		if(mbDepthTestActive == abX) return;
		mbDepthTestActive = abX;
		mNativeForwardStateCache.MarkRasterStateChanged();
	}

	void cLowLevelGraphicsVitaGxm::SetDepthTestFunc(eDepthTestFunc aFunc)
	{
		if(mDepthTestFunc == aFunc) return;
		mDepthTestFunc = aFunc;
		if(mbDepthTestActive)
			mNativeForwardStateCache.MarkRasterStateChanged();
	}

	void cLowLevelGraphicsVitaGxm::SetAlphaTestActive(bool abX)
	{
		mbAlphaTestActive = abX;
	}

	void cLowLevelGraphicsVitaGxm::SetAlphaTestFunc(
		eAlphaTestFunc aFunc, float afRef)
	{
		mAlphaTestFunc = aFunc;
		mfAlphaTestRef = afRef;
	}

	void cLowLevelGraphicsVitaGxm::SetStencilActive(bool abX)
	{
		if(mbStencilActive == abX) return;
		mbStencilActive = abX;
		mNativeForwardStateCache.MarkRasterStateChanged();
	}

	void cLowLevelGraphicsVitaGxm::SetStencilWriteMask(unsigned int alMask)
	{
		if(mlStencilWriteMask == alMask) return;
		mlStencilWriteMask = alMask;
		if(mbStencilActive)
			mNativeForwardStateCache.MarkRasterStateChanged();
	}

	void cLowLevelGraphicsVitaGxm::SetStencil(eStencilFunc aFunc, int alRef,
		unsigned int aMask, eStencilOp aFailOp, eStencilOp aZFailOp,
		eStencilOp aZPassOp)
	{
		const bool stateChanged =
			mFrontStencil.mFunc != aFunc || mFrontStencil.mlRef != alRef ||
			mFrontStencil.mlReadMask != aMask ||
			mFrontStencil.mFailOp != aFailOp ||
			mFrontStencil.mDepthFailOp != aZFailOp ||
			mFrontStencil.mDepthPassOp != aZPassOp ||
			mBackStencil.mFunc != aFunc || mBackStencil.mlRef != alRef ||
			mBackStencil.mlReadMask != aMask ||
			mBackStencil.mFailOp != aFailOp ||
			mBackStencil.mDepthFailOp != aZFailOp ||
			mBackStencil.mDepthPassOp != aZPassOp;
		mFrontStencil.mFunc = aFunc;
		mFrontStencil.mlRef = alRef;
		mFrontStencil.mlReadMask = aMask;
		mFrontStencil.mFailOp = aFailOp;
		mFrontStencil.mDepthFailOp = aZFailOp;
		mFrontStencil.mDepthPassOp = aZPassOp;
		mBackStencil = mFrontStencil;
		mbStencilTwoSided = false;
		if(mbStencilActive && stateChanged)
			mNativeForwardStateCache.MarkRasterStateChanged();
	}

	void cLowLevelGraphicsVitaGxm::SetStencilTwoSide(
		eStencilFunc aFrontFunc, eStencilFunc aBackFunc, int alRef,
		unsigned int aMask, eStencilOp aFrontFailOp,
		eStencilOp aFrontZFailOp, eStencilOp aFrontZPassOp,
		eStencilOp aBackFailOp, eStencilOp aBackZFailOp,
		eStencilOp aBackZPassOp)
	{
		const bool stateChanged =
			mFrontStencil.mFunc != aFrontFunc ||
			mFrontStencil.mlRef != alRef ||
			mFrontStencil.mlReadMask != aMask ||
			mFrontStencil.mFailOp != aFrontFailOp ||
			mFrontStencil.mDepthFailOp != aFrontZFailOp ||
			mFrontStencil.mDepthPassOp != aFrontZPassOp ||
			mBackStencil.mFunc != aBackFunc ||
			mBackStencil.mlRef != alRef ||
			mBackStencil.mlReadMask != aMask ||
			mBackStencil.mFailOp != aBackFailOp ||
			mBackStencil.mDepthFailOp != aBackZFailOp ||
			mBackStencil.mDepthPassOp != aBackZPassOp;
		mFrontStencil.mFunc = aFrontFunc;
		mFrontStencil.mlRef = alRef;
		mFrontStencil.mlReadMask = aMask;
		mFrontStencil.mFailOp = aFrontFailOp;
		mFrontStencil.mDepthFailOp = aFrontZFailOp;
		mFrontStencil.mDepthPassOp = aFrontZPassOp;
		mBackStencil.mFunc = aBackFunc;
		mBackStencil.mlRef = alRef;
		mBackStencil.mlReadMask = aMask;
		mBackStencil.mFailOp = aBackFailOp;
		mBackStencil.mDepthFailOp = aBackZFailOp;
		mBackStencil.mDepthPassOp = aBackZPassOp;
		mbStencilTwoSided = true;
		if(mbStencilActive && stateChanged)
			mNativeForwardStateCache.MarkRasterStateChanged();
	}

	void cLowLevelGraphicsVitaGxm::SetScissorActive(bool abX)
	{
		if(mbScissorActive == abX) return;
		mbScissorActive = abX;
		mNativeForwardStateCache.MarkRasterStateChanged();
	}

	void cLowLevelGraphicsVitaGxm::SetScissorRect(
		const cVector2l& avPos, const cVector2l& avSize)
	{
		if(mvScissorPos == avPos && mvScissorSize == avSize) return;
		mvScissorPos = avPos;
		mvScissorSize = avSize;
		if(mbScissorActive)
			mNativeForwardStateCache.MarkRasterStateChanged();
	}

	void cLowLevelGraphicsVitaGxm::SetClipPlane(
		int alIdx, const cPlanef& aPlane)
	{
		if(alIdx < 0 || alIdx >= kMaxClipPlanes)
		{
			ReportUnsupported("SetClipPlane (invalid index)");
			return;
		}
		mvClipPlanes[alIdx] = aPlane;
	}

	cPlanef cLowLevelGraphicsVitaGxm::GetClipPlane(int alIdx)
	{
		if(alIdx < 0 || alIdx >= kMaxClipPlanes)
		{
			ReportUnsupported("GetClipPlane (invalid index)");
			return cPlanef();
		}
		return mvClipPlanes[alIdx];
	}

	void cLowLevelGraphicsVitaGxm::SetClipPlaneActive(int alIdx, bool abX)
	{
		if(alIdx < 0 || alIdx >= kMaxClipPlanes)
		{
			ReportUnsupported("SetClipPlaneActive (invalid index)");
			return;
		}
		mvClipPlaneActive[alIdx] = abX;
	}

	void cLowLevelGraphicsVitaGxm::SetColor(const cColor& aColor)
	{
		mvCurrentColor[0] = aColor.r;
		mvCurrentColor[1] = aColor.g;
		mvCurrentColor[2] = aColor.b;
		mvCurrentColor[3] = aColor.a;
	}

	void cLowLevelGraphicsVitaGxm::SetBlendActive(bool abX)
	{
		if(mbBlendActive == abX) return;
		mbBlendActive = abX;
		mNativeForwardStateCache.MarkFragmentStateChanged();
	}

	void cLowLevelGraphicsVitaGxm::SetBlendFunc(
		eBlendFunc aSrcFactor, eBlendFunc aDestFactor)
	{
		const bool stateChanged =
			mBlendSrcColor != aSrcFactor ||
			mBlendDestColor != aDestFactor ||
			mBlendSrcAlpha != aSrcFactor ||
			mBlendDestAlpha != aDestFactor;
		mBlendSrcColor = aSrcFactor;
		mBlendDestColor = aDestFactor;
		mBlendSrcAlpha = aSrcFactor;
		mBlendDestAlpha = aDestFactor;
		if(mbBlendActive && stateChanged)
			mNativeForwardStateCache.MarkFragmentStateChanged();
	}

	void cLowLevelGraphicsVitaGxm::SetBlendFuncSeparate(
		eBlendFunc aSrcFactorColor, eBlendFunc aDestFactorColor,
		eBlendFunc aSrcFactorAlpha, eBlendFunc aDestFactorAlpha)
	{
		const bool stateChanged =
			mBlendSrcColor != aSrcFactorColor ||
			mBlendDestColor != aDestFactorColor ||
			mBlendSrcAlpha != aSrcFactorAlpha ||
			mBlendDestAlpha != aDestFactorAlpha;
		mBlendSrcColor = aSrcFactorColor;
		mBlendDestColor = aDestFactorColor;
		mBlendSrcAlpha = aSrcFactorAlpha;
		mBlendDestAlpha = aDestFactorAlpha;
		if(mbBlendActive && stateChanged)
			mNativeForwardStateCache.MarkFragmentStateChanged();
	}

	void cLowLevelGraphicsVitaGxm::SetPolygonOffsetActive(bool abX)
	{
		if(mbPolygonOffsetActive == abX) return;
		mbPolygonOffsetActive = abX;
		mNativeForwardStateCache.MarkRasterStateChanged();
	}

	void cLowLevelGraphicsVitaGxm::SetPolygonOffset(
		float afBias, float afSlopeScaleBias)
	{
		const bool stateChanged = mfPolygonOffsetBias != afBias ||
			mfPolygonOffsetSlopeScaleBias != afSlopeScaleBias;
		mfPolygonOffsetBias = afBias;
		mfPolygonOffsetSlopeScaleBias = afSlopeScaleBias;
		if(mbPolygonOffsetActive && stateChanged)
			mNativeForwardStateCache.MarkRasterStateChanged();
	}

	bool cLowLevelGraphicsVitaGxm::IsValidMatrixType(eMatrix aMtxType) const
	{
		const int type = static_cast<int>(aMtxType);
		return type >= 0 && type < eMatrix_LastEnum;
	}

	void cLowLevelGraphicsVitaGxm::PushMatrix(eMatrix aMtxType)
	{
		if(!IsValidMatrixType(aMtxType))
		{
			ReportUnsupported("PushMatrix (invalid matrix type)");
			return;
		}
		mvMatrixStacks[aMtxType].push_back(mvMatrices[aMtxType]);
		if(aMtxType == eMatrix_Projection)
		{
			mvGuiProjectionBoundsStack.push_back(mGuiProjectionBounds);
			mvGuiProjectionBoundsKnownStack.push_back(
				mbGuiProjectionBoundsKnown);
		}
	}

	void cLowLevelGraphicsVitaGxm::PopMatrix(eMatrix aMtxType)
	{
		if(!IsValidMatrixType(aMtxType))
		{
			ReportUnsupported("PopMatrix (invalid matrix type)");
			return;
		}
		if(mvMatrixStacks[aMtxType].empty())
		{
			ReportUnsupported("PopMatrix (empty stack)");
			return;
		}
		mvMatrices[aMtxType] = mvMatrixStacks[aMtxType].back();
		mvMatrixStacks[aMtxType].pop_back();
		if(aMtxType == eMatrix_Projection)
		{
			if(mvGuiProjectionBoundsStack.empty() ||
				mvGuiProjectionBoundsKnownStack.empty())
			{
				mbGuiProjectionBoundsKnown = false;
				ReportUnsupported("PopMatrix (missing GUI projection metadata)");
			}
			else
			{
				mGuiProjectionBounds = mvGuiProjectionBoundsStack.back();
				mbGuiProjectionBoundsKnown =
					mvGuiProjectionBoundsKnownStack.back();
				mvGuiProjectionBoundsStack.pop_back();
				mvGuiProjectionBoundsKnownStack.pop_back();
			}
		}
	}

	void cLowLevelGraphicsVitaGxm::SetIdentityMatrix(eMatrix aMtxType)
	{
		if(!IsValidMatrixType(aMtxType))
		{
			ReportUnsupported("SetIdentityMatrix (invalid matrix type)");
			return;
		}
		MakeIdentity(mvMatrices[aMtxType]);
		if(aMtxType == eMatrix_Projection)
			mbGuiProjectionBoundsKnown = false;
	}

	void cLowLevelGraphicsVitaGxm::SetMatrix(
		eMatrix aMtxType, const cMatrixf& aMtx)
	{
		if(!IsValidMatrixType(aMtxType))
		{
			ReportUnsupported("SetMatrix (invalid matrix type)");
			return;
		}
		mvMatrices[aMtxType] = aMtx;
		if(aMtxType == eMatrix_Projection)
			mbGuiProjectionBoundsKnown = false;
	}

	void cLowLevelGraphicsVitaGxm::SetOrthoProjection(
		const cVector2f& avSize, float afMin, float afMax)
	{
		if(!MakeOrtho(mvMatrices[eMatrix_Projection], 0.0f, avSize.x,
			avSize.y, 0.0f, afMin, afMax))
		{
			mbGuiProjectionBoundsKnown = false;
			ReportUnsupported("SetOrthoProjection (degenerate bounds)");
			return;
		}
		mGuiProjectionBounds.mfX = 0.0f;
		mGuiProjectionBounds.mfY = 0.0f;
		mGuiProjectionBounds.mfWidth = avSize.x;
		mGuiProjectionBounds.mfHeight = avSize.y;
		mbGuiProjectionBoundsKnown = avSize.x > 0.0f && avSize.y > 0.0f;
	}

	void cLowLevelGraphicsVitaGxm::SetOrthoProjection(
		const cVector3f& avMin, const cVector3f& avMax)
	{
		if(!MakeOrtho(mvMatrices[eMatrix_Projection], avMin.x, avMax.x,
			avMax.y, avMin.y, avMin.z, avMax.z))
		{
			mbGuiProjectionBoundsKnown = false;
			ReportUnsupported("SetOrthoProjection (degenerate bounds)");
			return;
		}
		mGuiProjectionBounds.mfX = avMin.x;
		mGuiProjectionBounds.mfY = avMin.y;
		mGuiProjectionBounds.mfWidth = avMax.x - avMin.x;
		mGuiProjectionBounds.mfHeight = avMax.y - avMin.y;
		mbGuiProjectionBoundsKnown =
			mGuiProjectionBounds.mfWidth > 0.0f &&
			mGuiProjectionBounds.mfHeight > 0.0f;
	}

	void cLowLevelGraphicsVitaGxm::SetTexture(
		unsigned int alUnit, iTexture* apTex)
	{
		if(alUnit >= kMaxTextureUnits)
		{
			ReportUnsupported("SetTexture (invalid unit)");
			return;
		}
		mvTextures[alUnit] = apTex;
		mvNativeTextures[alUnit] = apTex != NULL
			? dynamic_cast<cTextureVitaGxm *>(apTex) : NULL;
	}

	void cLowLevelGraphicsVitaGxm::SetActiveTextureUnit(unsigned int alUnit)
	{
		if(alUnit >= kMaxTextureUnits)
		{
			ReportUnsupported("SetActiveTextureUnit (invalid unit)");
			return;
		}
		mlActiveTextureUnit = alUnit;
	}

	void cLowLevelGraphicsVitaGxm::SetTextureEnv(
		eTextureParam aParam, int alVal)
	{
		const int param = static_cast<int>(aParam);
		if(param < 0 || param >= eTextureParam_LastEnum)
		{
			ReportUnsupported("SetTextureEnv (invalid parameter)");
			return;
		}
		mvTextureEnv[mlActiveTextureUnit][param] = alVal;
	}

	void cLowLevelGraphicsVitaGxm::SetTextureConstantColor(
		const cColor& aColor)
	{
		mvTextureConstantColor[0] = aColor.r;
		mvTextureConstantColor[1] = aColor.g;
		mvTextureConstantColor[2] = aColor.b;
		mvTextureConstantColor[3] = aColor.a;
	}

	bool cLowLevelGraphicsVitaGxm::ApplyForwardPipelineState()
	{
		SceGxmContext *pContext = mGxmContext.GetNativeContext();
		if(pContext == NULL || mvFrameBufferSize.x <= 0 ||
			mvFrameBufferSize.y <= 0)
			return false;
		if(mNativeForwardStateCache.CanReuseRasterStateWithoutKey())
			return true;

		cVitaGxmForwardRasterStateKey rasterState;
		rasterState.mbDepthTestActive = mbDepthTestActive;
		rasterState.mbDepthWriteActive =
			mbDepthTestActive && mbDepthWriteActive;
		rasterState.mlDepthTestFunc = mbDepthTestActive
			? static_cast<int32_t>(mDepthTestFunc) : 0;
		rasterState.mbCullActive = mbCullActive;
		rasterState.mlCullMode = mbCullActive
			? static_cast<int32_t>(mCullMode) : 0;
		rasterState.mbPolygonOffsetActive = mbPolygonOffsetActive;
		rasterState.mlPolygonOffsetBias = mbPolygonOffsetActive
			? static_cast<int32_t>(mfPolygonOffsetBias) : 0;
		rasterState.mlPolygonOffsetSlopeScaleBias = mbPolygonOffsetActive
			? static_cast<int32_t>(mfPolygonOffsetSlopeScaleBias) : 0;
		rasterState.mbStencilActive = mbStencilActive;
		if(mbStencilActive)
		{
			rasterState.mlStencilWriteMask = mlStencilWriteMask;
			rasterState.mFrontStencil.mlFunc =
				static_cast<int32_t>(mFrontStencil.mFunc);
			rasterState.mFrontStencil.mlRef = mFrontStencil.mlRef;
			rasterState.mFrontStencil.mlReadMask = mFrontStencil.mlReadMask;
			rasterState.mFrontStencil.mlFailOp =
				static_cast<int32_t>(mFrontStencil.mFailOp);
			rasterState.mFrontStencil.mlDepthFailOp =
				static_cast<int32_t>(mFrontStencil.mDepthFailOp);
			rasterState.mFrontStencil.mlDepthPassOp =
				static_cast<int32_t>(mFrontStencil.mDepthPassOp);
			rasterState.mBackStencil.mlFunc =
				static_cast<int32_t>(mBackStencil.mFunc);
			rasterState.mBackStencil.mlRef = mBackStencil.mlRef;
			rasterState.mBackStencil.mlReadMask = mBackStencil.mlReadMask;
			rasterState.mBackStencil.mlFailOp =
				static_cast<int32_t>(mBackStencil.mFailOp);
			rasterState.mBackStencil.mlDepthFailOp =
				static_cast<int32_t>(mBackStencil.mDepthFailOp);
			rasterState.mBackStencil.mlDepthPassOp =
				static_cast<int32_t>(mBackStencil.mDepthPassOp);
		}
		rasterState.mlViewportX = mvFrameBufferPos.x;
		rasterState.mlViewportY = mvFrameBufferPos.y;
		rasterState.mlViewportWidth = mvFrameBufferSize.x;
		rasterState.mlViewportHeight = mvFrameBufferSize.y;
		rasterState.mbScissorActive = mbScissorActive;
		if(mbScissorActive)
		{
			rasterState.mlScissorX = mvScissorPos.x;
			rasterState.mlScissorY = mvScissorPos.y;
			rasterState.mlScissorWidth = mvScissorSize.x;
			rasterState.mlScissorHeight = mvScissorSize.y;
		}
		if(!mNativeForwardStateCache.NeedsRasterStateApply(rasterState))
		{
			// A setter may have changed state which is currently disabled and thus
			// canonicalizes to the same native key. Commit the new revision only.
			mNativeForwardStateCache.CommitRasterState(rasterState);
			return true;
		}
		// A rejected conversion can occur after earlier native setters. Do not let
		// that partial attempt masquerade as the last successfully applied state.
		mNativeForwardStateCache.InvalidateRasterState();

		SceGxmDepthFunc depthFunc = SCE_GXM_DEPTH_FUNC_ALWAYS;
		if(mbDepthTestActive && !ToGxmDepthFunc(mDepthTestFunc, depthFunc))
		{
			ReportUnsupported("forward draw with an invalid depth function");
			return false;
		}
		sceGxmSetFrontDepthFunc(pContext, depthFunc);
		sceGxmSetBackDepthFunc(pContext, depthFunc);
		const SceGxmDepthWriteMode depthWrite =
			mbDepthTestActive && mbDepthWriteActive
				? SCE_GXM_DEPTH_WRITE_ENABLED
				: SCE_GXM_DEPTH_WRITE_DISABLED;
		sceGxmSetFrontDepthWriteEnable(pContext, depthWrite);
		sceGxmSetBackDepthWriteEnable(pContext, depthWrite);

		SceGxmCullMode cullMode = SCE_GXM_CULL_NONE;
		if(mbCullActive)
		{
			if(mCullMode == eCullMode_Clockwise)
				cullMode = SCE_GXM_CULL_CW;
			else if(mCullMode == eCullMode_CounterClockwise)
				cullMode = SCE_GXM_CULL_CCW;
			else
			{
				ReportUnsupported("forward draw with an invalid cull mode");
				return false;
			}
		}
		sceGxmSetCullMode(pContext, cullMode);
		sceGxmSetTwoSidedEnable(pContext, SCE_GXM_TWO_SIDED_ENABLED);

		const int depthBiasFactor = mbPolygonOffsetActive
			? static_cast<int>(mfPolygonOffsetSlopeScaleBias) : 0;
		const int depthBiasUnits = mbPolygonOffsetActive
			? static_cast<int>(mfPolygonOffsetBias) : 0;
		sceGxmSetFrontDepthBias(pContext, depthBiasFactor, depthBiasUnits);
		sceGxmSetBackDepthBias(pContext, depthBiasFactor, depthBiasUnits);

		SceGxmStencilFunc frontFunc = SCE_GXM_STENCIL_FUNC_ALWAYS;
		SceGxmStencilFunc backFunc = SCE_GXM_STENCIL_FUNC_ALWAYS;
		SceGxmStencilOp frontFail = SCE_GXM_STENCIL_OP_KEEP;
		SceGxmStencilOp frontDepthFail = SCE_GXM_STENCIL_OP_KEEP;
		SceGxmStencilOp frontDepthPass = SCE_GXM_STENCIL_OP_KEEP;
		SceGxmStencilOp backFail = SCE_GXM_STENCIL_OP_KEEP;
		SceGxmStencilOp backDepthFail = SCE_GXM_STENCIL_OP_KEEP;
		SceGxmStencilOp backDepthPass = SCE_GXM_STENCIL_OP_KEEP;
		unsigned char frontReadMask = 0xFF;
		unsigned char backReadMask = 0xFF;
		unsigned char writeMask = 0;
		unsigned int frontRef = 0;
		unsigned int backRef = 0;
		if(mbStencilActive)
		{
			if(!ToGxmStencilFunc(mFrontStencil.mFunc, frontFunc) ||
				!ToGxmStencilFunc(mBackStencil.mFunc, backFunc) ||
				!ToGxmStencilOp(mFrontStencil.mFailOp, frontFail) ||
				!ToGxmStencilOp(mFrontStencil.mDepthFailOp, frontDepthFail) ||
				!ToGxmStencilOp(mFrontStencil.mDepthPassOp, frontDepthPass) ||
				!ToGxmStencilOp(mBackStencil.mFailOp, backFail) ||
				!ToGxmStencilOp(mBackStencil.mDepthFailOp, backDepthFail) ||
				!ToGxmStencilOp(mBackStencil.mDepthPassOp, backDepthPass))
			{
				ReportUnsupported("forward draw with invalid stencil state");
				return false;
			}
			frontReadMask = static_cast<unsigned char>(
				mFrontStencil.mlReadMask & 0xFFu);
			backReadMask = static_cast<unsigned char>(
				mBackStencil.mlReadMask & 0xFFu);
			writeMask = static_cast<unsigned char>(mlStencilWriteMask & 0xFFu);
			frontRef = ClampStencilByte(mFrontStencil.mlRef);
			backRef = ClampStencilByte(mBackStencil.mlRef);
		}
		sceGxmSetFrontStencilRef(pContext, frontRef);
		sceGxmSetBackStencilRef(pContext, backRef);
		sceGxmSetFrontStencilFunc(pContext, frontFunc, frontFail,
			frontDepthFail, frontDepthPass, frontReadMask, writeMask);
		sceGxmSetBackStencilFunc(pContext, backFunc, backFail,
			backDepthFail, backDepthPass, backReadMask, writeMask);

		const float width = static_cast<float>(mvFrameBufferSize.x);
		const float height = static_cast<float>(mvFrameBufferSize.y);
		sceGxmSetViewport(pContext,
			static_cast<float>(mvFrameBufferPos.x) + width * 0.5f,
			width * 0.5f,
			static_cast<float>(mvFrameBufferPos.y) + height * 0.5f,
			-height * 0.5f, 0.5f, 0.5f);

		if(!mbScissorActive)
		{
			sceGxmSetRegionClip(pContext, SCE_GXM_REGION_CLIP_NONE, 0, 0,
				static_cast<unsigned int>(mvFrameBufferSize.x - 1),
				static_cast<unsigned int>(mvFrameBufferSize.y - 1));
		}
		else
		{
			const int viewportRight =
				mvFrameBufferPos.x + mvFrameBufferSize.x;
			const int viewportBottom =
				mvFrameBufferPos.y + mvFrameBufferSize.y;
			const int left = std::max(mvFrameBufferPos.x, mvScissorPos.x);
			const int top = std::max(mvFrameBufferPos.y, mvScissorPos.y);
			const int right = std::min(viewportRight,
				mvScissorPos.x + std::max(0, mvScissorSize.x));
			const int bottom = std::min(viewportBottom,
				mvScissorPos.y + std::max(0, mvScissorSize.y));
			if(right <= left || bottom <= top)
			{
				sceGxmSetRegionClip(pContext, SCE_GXM_REGION_CLIP_ALL,
					0, 0, 0, 0);
			}
			else
			{
				sceGxmSetRegionClip(pContext, SCE_GXM_REGION_CLIP_OUTSIDE,
					static_cast<unsigned int>(left),
					static_cast<unsigned int>(top),
					static_cast<unsigned int>(right - 1),
					static_cast<unsigned int>(bottom - 1));
			}
		}
		mNativeForwardStateCache.CommitRasterState(rasterState);
		return true;
	}

	bool cLowLevelGraphicsVitaGxm::UploadForwardMatrices(
		cGpuProgramVitaGxm& aProgram)
	{
		const cMatrixf& projection = mvMatrices[eMatrix_Projection];
		const cMatrixf& modelView = mvMatrices[eMatrix_ModelView];
		if(mbForwardMatrixUploadValid &&
			mpForwardMatrixProgram == &aProgram &&
			mLastForwardProjectionMatrix == projection &&
			mLastForwardModelViewMatrix == modelView)
		{
			return true;
		}

		const cMatrixf modelViewProjection = MultiplyMatrices(
			projection, modelView);
		cMatrixf normalMatrix = cMatrixf::Identity;
		const cMatrixf* pNormalMatrix = NULL;
		if(aProgram.UsesBuiltInNormalMatrix())
		{
			(void)VitaGxmBuildAffineNormalMatrix(modelView, normalMatrix);
			pNormalMatrix = &normalMatrix;
		}
		if(!aProgram.SetBuiltInMatrices(modelViewProjection, modelView,
			pNormalMatrix))
			return false;
		mLastForwardProjectionMatrix = projection;
		mLastForwardModelViewMatrix = modelView;
		mpForwardMatrixProgram = &aProgram;
		mbForwardMatrixUploadValid = true;
		return true;
	}

	bool cLowLevelGraphicsVitaGxm::BindForwardTextures(
		cGpuProgramVitaGxm& aProgram)
	{
		SceGxmContext *pContext = mGxmContext.GetNativeContext();
		if(pContext == NULL) return false;
		const unsigned int bindingCount = aProgram.GetSamplerBindingCount();
		for(unsigned int i = 0; i < bindingCount; ++i)
		{
			unsigned int textureUnit = 0;
			unsigned int resourceIndex = 0;
			bool cube = false;
			if(!aProgram.GetSamplerBinding(i, textureUnit, resourceIndex, cube) ||
				textureUnit >= kMaxTextureUnits)
			{
				ReportUnsupported("forward draw with invalid sampler reflection");
				return false;
			}

			const cVitaGxmTexture2D *pNativeTexture = NULL;
			if(mvTextures[textureUnit] != NULL)
			{
				cTextureVitaGxm *pTexture = mvNativeTextures[textureUnit];
				if(pTexture == NULL ||
					(cube && pTexture->GetType() != eTextureType_CubeMap) ||
					(!cube && pTexture->GetType() == eTextureType_CubeMap))
				{
					ReportUnsupported(
						"forward draw with a mismatched native texture");
					return false;
				}
				pNativeTexture = pTexture->GetNativeTextureForPreview();
			}
			else if(!cube)
			{
				pNativeTexture = &mFallbackTexture;
			}
			else
			{
				ReportUnsupported("forward draw without a cubemap sampler");
				return false;
			}

			if(pNativeTexture == NULL || !pNativeTexture->IsValid())
			{
				ReportUnsupported("forward draw with an invalid native texture");
				return false;
			}
			const SceGxmTexture* pTexture =
				pNativeTexture->GetNativeTexture();
			if(!mNativeForwardStateCache.NeedsFragmentTextureBind(
				resourceIndex, pTexture))
				continue;
			const int result = sceGxmSetFragmentTexture(pContext,
				resourceIndex, pTexture);
			if(result < 0)
			{
				ReportNativeFailure("sceGxmSetFragmentTexture", result);
				return false;
			}
			(void)mNativeForwardStateCache.CommitFragmentTexture(
				resourceIndex, pTexture);
		}
		return true;
	}

	bool cLowLevelGraphicsVitaGxm::DrawForwardMesh(
		const cVitaGxmForwardMesh& aMesh, unsigned int alIndexCount,
		eVertexBufferDrawType aDrawType)
	{
		if(!aMesh.IsValid() || alIndexCount > aMesh.GetIndexCount())
		{
			ReportUnsupported("DrawForwardMesh with invalid mesh or range");
			return false;
		}
		return DrawForwardGeometry(aMesh.GetVertices(),
			aMesh.GetVertexCount(), aMesh.GetIndices(), alIndexCount,
			aDrawType);
	}

	bool cLowLevelGraphicsVitaGxm::DrawForwardMeshTransient(
		const cVitaGxmForwardVertex* apVertices,
		unsigned int alVertexCount, const uint16_t* apIndices,
		unsigned int alIndexCount, eVertexBufferDrawType aDrawType)
	{
		if(!EnsureFrameActive()) return false;
		const cVitaGxmForwardVertex* pUploadedVertices = NULL;
		const uint16_t* pUploadedIndices = NULL;
		if(!mGxmContext.UploadTransientForwardMesh(apVertices,
			alVertexCount, apIndices, alIndexCount, pUploadedVertices,
			pUploadedIndices))
		{
			ReportContextFailure("UploadTransientForwardMesh");
			return false;
		}
		return DrawForwardGeometry(pUploadedVertices, alVertexCount,
			pUploadedIndices, alIndexCount, aDrawType);
	}

	bool cLowLevelGraphicsVitaGxm::DrawForwardGeometry(
		const cVitaGxmForwardVertex* apVertices,
		unsigned int alVertexCount, const uint16_t* apIndices,
		unsigned int alIndexCount, eVertexBufferDrawType aDrawType)
	{
		if(aDrawType != eVertexBufferDrawType_Tri || apVertices == NULL ||
			apIndices == NULL || alVertexCount == 0 || alIndexCount == 0 ||
			(alIndexCount % 3u) != 0u)
		{
			ReportUnsupported("DrawForwardGeometry with invalid input");
			return false;
		}
		if(!EnsureFrameActive()) return false;

		cGpuProgramVitaGxm *pProgram =
			cGpuProgramVitaGxm::GetCurrentProgram();
		if(pProgram == NULL || !pProgram->IsLinked() ||
			pProgram->GetVertexProgram() == NULL)
		{
			mNativeForwardStateCache.InvalidateResolvedFragmentProgram();
			ReportUnsupported("DrawForwardMesh without a linked native program");
			return false;
		}

		SceGxmFragmentProgram *pFragmentProgram = NULL;
		const void* pResolvedFragmentProgram = NULL;
		const uint64_t programGeneration = pProgram->GetNativeGeneration();
		if(mNativeForwardStateCache.TryGetResolvedFragmentProgram(pProgram,
			programGeneration, pResolvedFragmentProgram))
		{
			pFragmentProgram = const_cast<SceGxmFragmentProgram *>(
				static_cast<const SceGxmFragmentProgram *>(
					pResolvedFragmentProgram));
		}
		else
		{
			// A program switch, relink or baked fragment-state change ends the
			// previous resolved identity before any conversion/patching can fail.
			mNativeForwardStateCache.InvalidateResolvedFragmentProgram();
			cVitaGxmFragmentProgramState fragmentState;
			fragmentState.mlColorMask = SCE_GXM_COLOR_MASK_NONE;
			if(mvColorWriteActive[0])
				fragmentState.mlColorMask |= SCE_GXM_COLOR_MASK_R;
			if(mvColorWriteActive[1])
				fragmentState.mlColorMask |= SCE_GXM_COLOR_MASK_G;
			if(mvColorWriteActive[2])
				fragmentState.mlColorMask |= SCE_GXM_COLOR_MASK_B;
			if(mvColorWriteActive[3])
				fragmentState.mlColorMask |= SCE_GXM_COLOR_MASK_A;
			fragmentState.mbBlendEnabled = mbBlendActive;
			if(mbBlendActive &&
				(!ToGxmBlendFactor(mBlendSrcColor,
					fragmentState.mColorSourceFactor) ||
				 !ToGxmBlendFactor(mBlendDestColor,
					fragmentState.mColorDestinationFactor) ||
				 !ToGxmBlendFactor(mBlendSrcAlpha,
					fragmentState.mAlphaSourceFactor) ||
				 !ToGxmBlendFactor(mBlendDestAlpha,
					fragmentState.mAlphaDestinationFactor)))
			{
				ReportUnsupported("DrawForwardMesh with invalid blend state");
				return false;
			}

			pFragmentProgram =
				pProgram->GetOrCreateFragmentProgram(fragmentState);
			if(pFragmentProgram == NULL)
			{
				ReportUnsupported("DrawForwardMesh fragment program patching");
				return false;
			}
			(void)mNativeForwardStateCache.CommitResolvedFragmentProgram(
				pProgram, programGeneration, pFragmentProgram);
		}

		SceGxmContext *pContext = mGxmContext.GetNativeContext();
		if(pContext == NULL) return false;
		SceGxmVertexProgram *pVertexProgram = pProgram->GetVertexProgram();
		if(mNativeForwardStateCache.NeedsVertexProgramBind(pVertexProgram))
		{
			sceGxmSetVertexProgram(pContext, pVertexProgram);
			mNativeForwardStateCache.CommitVertexProgram(pVertexProgram);
		}
		if(mNativeForwardStateCache.NeedsFragmentProgramBind(pFragmentProgram))
		{
			sceGxmSetFragmentProgram(pContext, pFragmentProgram);
			mNativeForwardStateCache.CommitFragmentProgram(pFragmentProgram);
		}
		if(!ApplyForwardPipelineState() ||
			!UploadForwardMatrices(*pProgram) ||
			!pProgram->PrepareUniformBuffers(pContext) ||
			!BindForwardTextures(*pProgram))
			return false;

		int result = sceGxmSetVertexStream(pContext, 0,
			apVertices);
		if(result >= 0)
			result = sceGxmDraw(pContext, SCE_GXM_PRIMITIVE_TRIANGLES,
				SCE_GXM_INDEX_FORMAT_U16, apIndices, alIndexCount);
		if(result < 0)
		{
			ReportNativeFailure("forward mesh submission", result);
			return false;
		}
		if(mlCurrentForwardDrawCount != UINT32_MAX)
			++mlCurrentForwardDrawCount;
		const unsigned int triangles = alIndexCount / 3u;
		if(mlCurrentForwardTriangleCount <= UINT32_MAX - triangles)
			mlCurrentForwardTriangleCount += triangles;
		else
			mlCurrentForwardTriangleCount = UINT32_MAX;
		return true;
	}

	bool cLowLevelGraphicsVitaGxm::BuildGuiWvp(float* apWvpMatrix) const
	{
		if(apWvpMatrix == NULL) return false;
		const cMatrixf wvp = MultiplyMatrices(
			mvMatrices[eMatrix_Projection], mvMatrices[eMatrix_ModelView]);
		// HPL matrices are stored row-major. The captured GXP interface consumes
		// the equivalent column-major float array, as did glLoadMatrixf after the
		// legacy backend's explicit transpose.
		const cMatrixf upload = wvp.GetTranspose();
		memcpy(apWvpMatrix, upload.v, 16 * sizeof(float));
		return true;
	}

	bool cLowLevelGraphicsVitaGxm::TryGetGuiBlendMode(
		eVitaGxmGuiBlendMode& aBlendMode) const
	{
		if(!mbBlendActive ||
			(mBlendSrcColor == eBlendFunc_One &&
			 mBlendDestColor == eBlendFunc_Zero &&
			 mBlendSrcAlpha == eBlendFunc_One &&
			 mBlendDestAlpha == eBlendFunc_Zero))
		{
			aBlendMode = eVitaGxmGuiBlend_Replace;
			return true;
		}
		if(mBlendSrcColor == eBlendFunc_SrcAlpha &&
			mBlendDestColor == eBlendFunc_OneMinusSrcAlpha &&
			mBlendSrcAlpha == eBlendFunc_SrcAlpha &&
			mBlendDestAlpha == eBlendFunc_OneMinusSrcAlpha)
		{
			aBlendMode = eVitaGxmGuiBlend_Alpha;
			return true;
		}
		if(mBlendSrcColor == eBlendFunc_One &&
			mBlendDestColor == eBlendFunc_One &&
			mBlendSrcAlpha == eBlendFunc_One &&
			mBlendDestAlpha == eBlendFunc_One)
		{
			aBlendMode = eVitaGxmGuiBlend_Add;
			return true;
		}
		if(mBlendSrcColor == eBlendFunc_DestColor &&
			mBlendDestColor == eBlendFunc_Zero &&
			mBlendSrcAlpha == eBlendFunc_DestColor &&
			mBlendDestAlpha == eBlendFunc_Zero)
		{
			aBlendMode = eVitaGxmGuiBlend_Modulate;
			return true;
		}
		if(mBlendSrcColor == eBlendFunc_One &&
			mBlendDestColor == eBlendFunc_OneMinusSrcAlpha &&
			mBlendSrcAlpha == eBlendFunc_One &&
			mBlendDestAlpha == eBlendFunc_OneMinusSrcAlpha)
		{
			aBlendMode = eVitaGxmGuiBlend_PremultipliedAlpha;
			return true;
		}
		ReportUnsupported("GUI draw with unsupported blend factors");
		return false;
	}

	bool cLowLevelGraphicsVitaGxm::ApplyGuiClipState(
		const float* apWvpMatrix)
	{
		bool hasGuiPlanes = false;
		for(int i = 0; i < 4; ++i)
			hasGuiPlanes = hasGuiPlanes || mvClipPlaneActive[i];
		for(int i = 4; i < kMaxClipPlanes; ++i)
		{
			if(mvClipPlaneActive[i])
			{
				ReportUnsupported("GUI draw with clip plane beyond index 3");
				return false;
			}
		}
		if(!hasGuiPlanes && !mbScissorActive)
		{
			if(mGxmContext.DisableGuiClipRect()) return true;
			ReportContextFailure("DisableGuiClipRect");
			return false;
		}
		if(!mbGuiProjectionBoundsKnown)
		{
			ReportUnsupported(
				"GUI clip/scissor without an orthographic projection");
			return false;
		}
		const cVitaGxmClipRect bounds = mGuiProjectionBounds;

		cVitaGxmClipRect requested;
		bool hasRequestedRect = false;
		if(hasGuiPlanes)
		{
			for(int i = 0; i < 4; ++i)
			{
				if(!mvClipPlaneActive[i])
				{
					ReportUnsupported("GUI draw with a partial four-plane clip");
					return false;
				}
			}
			const cPlanef& bottomPlane = mvClipPlanes[0];
			const cPlanef& topPlane = mvClipPlanes[1];
			const cPlanef& leftPlane = mvClipPlanes[2];
			const cPlanef& rightPlane = mvClipPlanes[3];
			const float epsilon = 0.0001f;
			if(!VitaGxmIsFiniteClipValue(bottomPlane.a) ||
				!VitaGxmIsFiniteClipValue(bottomPlane.b) ||
				!VitaGxmIsFiniteClipValue(bottomPlane.c) ||
				!VitaGxmIsFiniteClipValue(bottomPlane.d) ||
				!VitaGxmIsFiniteClipValue(topPlane.a) ||
				!VitaGxmIsFiniteClipValue(topPlane.b) ||
				!VitaGxmIsFiniteClipValue(topPlane.c) ||
				!VitaGxmIsFiniteClipValue(topPlane.d) ||
				!VitaGxmIsFiniteClipValue(leftPlane.a) ||
				!VitaGxmIsFiniteClipValue(leftPlane.b) ||
				!VitaGxmIsFiniteClipValue(leftPlane.c) ||
				!VitaGxmIsFiniteClipValue(leftPlane.d) ||
				!VitaGxmIsFiniteClipValue(rightPlane.a) ||
				!VitaGxmIsFiniteClipValue(rightPlane.b) ||
				!VitaGxmIsFiniteClipValue(rightPlane.c) ||
				!VitaGxmIsFiniteClipValue(rightPlane.d) ||
				std::fabs(bottomPlane.a) > epsilon ||
				std::fabs(bottomPlane.b) <= epsilon ||
				std::fabs(bottomPlane.c) > epsilon ||
				std::fabs(topPlane.a) > epsilon ||
				std::fabs(topPlane.b) <= epsilon ||
				std::fabs(topPlane.c) > epsilon ||
				std::fabs(leftPlane.a) <= epsilon ||
				std::fabs(leftPlane.b) > epsilon ||
				std::fabs(leftPlane.c) > epsilon ||
				std::fabs(rightPlane.a) <= epsilon ||
				std::fabs(rightPlane.b) > epsilon ||
				std::fabs(rightPlane.c) > epsilon)
			{
				ReportUnsupported("GUI draw with non-axis-aligned clip planes");
				return false;
			}
			const float left = -leftPlane.d / leftPlane.a;
			const float right = -rightPlane.d / rightPlane.a;
			const float top = -topPlane.d / topPlane.b;
			const float bottom = -bottomPlane.d / bottomPlane.b;
			requested.mfX = left;
			requested.mfY = top;
			requested.mfWidth = right - left;
			requested.mfHeight = bottom - top;
			hasRequestedRect = true;
		}

		if(mbScissorActive)
		{
			const cVitaGxmClipRect framebufferScissor = {
				static_cast<float>(mvScissorPos.x),
				static_cast<float>(mvScissorPos.y),
				static_cast<float>(mvScissorSize.x),
				static_cast<float>(mvScissorSize.y)
			};
			const cVitaGxmClipRect framebufferViewport = {
				static_cast<float>(mvFrameBufferPos.x),
				static_cast<float>(mvFrameBufferPos.y),
				static_cast<float>(mvFrameBufferSize.x),
				static_cast<float>(mvFrameBufferSize.y)
			};
			cVitaGxmClipRect scissor;
			if(!VitaGxmMapFramebufferRectToProjection(framebufferScissor,
				framebufferViewport, bounds, scissor))
			{
				ReportUnsupported("GUI draw with an invalid scissor rectangle");
				return false;
			}
			if(!hasRequestedRect)
			{
				requested = scissor;
				hasRequestedRect = true;
			}
			else if(scissor.mfWidth == 0.0f || scissor.mfHeight == 0.0f)
			{
				// An empty framebuffer scissor is valid and must reject every
				// fragment. Keep it as the requested rectangle; SetGuiClipRect
				// will clear the stencil without drawing a replacement area.
				requested = scissor;
			}
			else
			{
				cVitaGxmClipRect intersection;
				const eVitaGxmClipIntersection result =
					VitaGxmIntersectClipRect(requested, scissor, intersection);
				if(result == eVitaGxmClipIntersection_Invalid)
				{
					ReportUnsupported("GUI clip/scissor intersection is invalid");
					return false;
				}
				requested = intersection;
			}
		}
		if(!mGxmContext.SetGuiClipRect(requested, bounds, apWvpMatrix))
		{
			ReportContextFailure("SetGuiClipRect");
			return false;
		}
		return true;
	}

	bool cLowLevelGraphicsVitaGxm::DrawGuiQuadBatch(
		const cVitaGxmGuiVertex* apVertices, unsigned int alQuadCount)
	{
		if(alQuadCount == 0) return true;
		if(apVertices == NULL) return false;
		const eVitaGxmGuiCoordinateState coordinateState =
			VitaGxmClassifyGuiCoordinateState(mbGuiProjectionBoundsKnown,
				mbScissorActive, mvMatrices[eMatrix_ModelView].v);
		if(coordinateState == eVitaGxmGuiCoordinateState_UnknownProjection)
		{
			ReportUnsupported("GUI draw without an orthographic projection");
			return false;
		}
		if(coordinateState ==
			eVitaGxmGuiCoordinateState_ScissorNeedsIdentityModelView)
		{
			ReportUnsupported("GUI scissor with a non-identity model-view");
			return false;
		}
		if(!EnsureFrameActive()) return false;
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		if(!mbGuiRenderingEnabledForDiagnostics)
		{
			if(mlCurrentSuppressedGuiDrawCount != UINT32_MAX)
				++mlCurrentSuppressedGuiDrawCount;
			if(mlCurrentSuppressedGuiQuadCount <= UINT32_MAX - alQuadCount)
				mlCurrentSuppressedGuiQuadCount += alQuadCount;
			else
				mlCurrentSuppressedGuiQuadCount = UINT32_MAX;
			return true;
		}
#endif
		SceGxmContext* pContext = mGxmContext.GetNativeContext();
		if(pContext == NULL || mvFrameBufferSize.x <= 0 ||
			mvFrameBufferSize.y <= 0)
			return false;
		// GUI helpers own their native programs, stencil, viewport, and clip state.
		InvalidateNativeForwardState();
		const float viewportWidth =
			static_cast<float>(mvFrameBufferSize.x);
		const float viewportHeight =
			static_cast<float>(mvFrameBufferSize.y);
		sceGxmSetViewport(pContext,
			static_cast<float>(mvFrameBufferPos.x) + viewportWidth * 0.5f,
			viewportWidth * 0.5f,
			static_cast<float>(mvFrameBufferPos.y) + viewportHeight * 0.5f,
			-viewportHeight * 0.5f, 0.5f, 0.5f);
		float wvp[16];
		if(!BuildGuiWvp(wvp) || !ApplyGuiClipState(wvp)) return false;
		eVitaGxmGuiBlendMode blendMode;
		if(!TryGetGuiBlendMode(blendMode)) return false;

		if(mvTextures[0] == NULL)
		{
			if(!mGxmContext.DrawColorQuads(apVertices, alQuadCount,
				blendMode, wvp))
			{
				ReportContextFailure("DrawColorQuads");
				return false;
			}
			if(mlCurrentGuiDrawCount != UINT32_MAX) ++mlCurrentGuiDrawCount;
			if(mlCurrentGuiQuadCount <= UINT32_MAX - alQuadCount)
				mlCurrentGuiQuadCount += alQuadCount;
			else
				mlCurrentGuiQuadCount = UINT32_MAX;
			return true;
		}

		cTextureVitaGxm* pTexture = mvNativeTextures[0];
		if(pTexture == NULL)
		{
			ReportUnsupported("GUI draw with a texture from another backend");
			return false;
		}
		const cVitaGxmTexture2D* pNativeTexture =
			pTexture->GetNativeTextureForPreview();
		if(pNativeTexture == NULL)
		{
			ReportUnsupported("GUI draw with an invalid native texture");
			return false;
		}
		const cVitaGxmGuiVertex* pVertices = apVertices;
		std::vector<cVitaGxmGuiVertex> normalizedVertices;
		if(pTexture->GetType() == eTextureType_Rect)
		{
			if(alQuadCount > kVitaGxmMaximumQuadBatchQuads)
			{
				ReportUnsupported("GUI rectangle batch is too large");
				return false;
			}
			const unsigned int vertexCount = alQuadCount * 4u;
			normalizedVertices.assign(apVertices, apVertices + vertexCount);
			const float inverseWidth = 1.0f /
				static_cast<float>(pNativeTexture->GetWidth());
			const float inverseHeight = 1.0f /
				static_cast<float>(pNativeTexture->GetHeight());
			for(unsigned int i = 0; i < vertexCount; ++i)
			{
				normalizedVertices[i].u *= inverseWidth;
				normalizedVertices[i].v *= inverseHeight;
			}
			pVertices = &normalizedVertices[0];
		}
		if(!mGxmContext.DrawGuiQuads(*pNativeTexture, pVertices,
			alQuadCount, blendMode, wvp))
		{
			ReportContextFailure("DrawGuiQuads");
			return false;
		}
		if(mlCurrentGuiDrawCount != UINT32_MAX) ++mlCurrentGuiDrawCount;
		if(mlCurrentGuiQuadCount <= UINT32_MAX - alQuadCount)
			mlCurrentGuiQuadCount += alQuadCount;
		else
			mlCurrentGuiQuadCount = UINT32_MAX;
		return true;
	}

	void cLowLevelGraphicsVitaGxm::ResetFrameCounters()
	{
		mlCurrentForwardDrawCount = 0;
		mlCurrentForwardTriangleCount = 0;
		mlCurrentGuiDrawCount = 0;
		mlCurrentGuiQuadCount = 0;
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		mlCurrentSuppressedGuiDrawCount = 0;
		mlCurrentSuppressedGuiQuadCount = 0;
#endif
	}

	void cLowLevelGraphicsVitaGxm::PublishFrameCounters()
	{
		mlLastForwardDrawCount = mlCurrentForwardDrawCount;
		mlLastForwardTriangleCount = mlCurrentForwardTriangleCount;
		mlLastGuiDrawCount = mlCurrentGuiDrawCount;
		mlLastGuiQuadCount = mlCurrentGuiQuadCount;
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		mlLastSuppressedGuiDrawCount = mlCurrentSuppressedGuiDrawCount;
		mlLastSuppressedGuiQuadCount = mlCurrentSuppressedGuiQuadCount;
#endif
	}

	void cLowLevelGraphicsVitaGxm::DrawTriangle(tVertexVec& avVtx)
	{
		(void)avVtx;
		ReportUnsupported("DrawTriangle");
	}

	void cLowLevelGraphicsVitaGxm::DrawQuad(const cVector3f& avPos,
		const cVector2f& avSize, const cColor& aColor)
	{
		DrawQuad(avPos, avSize, cVector2f(0.0f, 0.0f),
			cVector2f(1.0f, 1.0f), aColor);
	}

	void cLowLevelGraphicsVitaGxm::DrawQuad(const cVector3f& avPos,
		const cVector2f& avSize, const cVector2f& avMinTexCoord,
		const cVector2f& avMaxTexCoord, const cColor& aColor)
	{
		if(avSize.x == 0.0f || avSize.y == 0.0f) return;
		cVitaGxmGuiVertex vertices[4];
		vertices[0] = MakeGuiVertex(avPos.x, avPos.y,
			avMinTexCoord.x, avMinTexCoord.y, aColor);
		vertices[1] = MakeGuiVertex(avPos.x + avSize.x, avPos.y,
			avMaxTexCoord.x, avMinTexCoord.y, aColor);
		vertices[2] = MakeGuiVertex(avPos.x + avSize.x,
			avPos.y + avSize.y, avMaxTexCoord.x, avMaxTexCoord.y, aColor);
		vertices[3] = MakeGuiVertex(avPos.x, avPos.y + avSize.y,
			avMinTexCoord.x, avMaxTexCoord.y, aColor);
		(void)DrawGuiQuadBatch(vertices, 1);
	}

	void cLowLevelGraphicsVitaGxm::DrawQuad(const cVector3f& avPos,
		const cVector2f& avSize, const cVector2f& avMinTexCoord0,
		const cVector2f& avMaxTexCoord0, const cVector2f& avMinTexCoord1,
		const cVector2f& avMaxTexCoord1, const cColor& aColor)
	{
		(void)avPos;
		(void)avSize;
		(void)avMinTexCoord0;
		(void)avMaxTexCoord0;
		(void)avMinTexCoord1;
		(void)avMaxTexCoord1;
		(void)aColor;
		ReportUnsupported("DrawQuad dual texture");
	}

	void cLowLevelGraphicsVitaGxm::DrawQuad(const tVertexVec& avVtx)
	{
		if(avVtx.size() < 4)
		{
			ReportUnsupported("DrawQuad vertices (fewer than four)");
			return;
		}
		cVitaGxmGuiVertex vertices[4];
		for(unsigned int i = 0; i < 4; ++i)
			vertices[i] = MakeGuiVertex(avVtx[i].pos.x, avVtx[i].pos.y,
				avVtx[i].tex.x, avVtx[i].tex.y, avVtx[i].col);
		(void)DrawGuiQuadBatch(vertices, 1);
	}

	void cLowLevelGraphicsVitaGxm::DrawQuad(
		const tVertexVec& avVtx, const cColor aCol)
	{
		if(avVtx.size() < 4)
		{
			ReportUnsupported("DrawQuad vertices/color (fewer than four)");
			return;
		}
		cVitaGxmGuiVertex vertices[4];
		for(unsigned int i = 0; i < 4; ++i)
			vertices[i] = MakeGuiVertex(avVtx[i].pos.x, avVtx[i].pos.y,
				avVtx[i].tex.x, avVtx[i].tex.y, aCol);
		(void)DrawGuiQuadBatch(vertices, 1);
	}

	void cLowLevelGraphicsVitaGxm::DrawQuad(
		const tVertexVec& avVtx, float afZ)
	{
		(void)afZ;
		DrawQuad(avVtx);
	}

	void cLowLevelGraphicsVitaGxm::DrawQuad(const tVertexVec& avVtx,
		float afZ, const cColor& aCol)
	{
		(void)afZ;
		DrawQuad(avVtx, aCol);
	}

	void cLowLevelGraphicsVitaGxm::DrawQuadMultiTex(
		const tVertexVec& avVtx, const tVector3fVec& avExtraUvs)
	{
		(void)avVtx;
		(void)avExtraUvs;
		ReportUnsupported("DrawQuadMultiTex");
	}

	void cLowLevelGraphicsVitaGxm::DrawLine(const cVector3f& avBegin,
		const cVector3f& avEnd, cColor aCol)
	{
		(void)avBegin;
		(void)avEnd;
		(void)aCol;
		ReportUnsupported("DrawLine");
	}

	void cLowLevelGraphicsVitaGxm::DrawLine(const cVector3f& avBegin,
		const cColor& aBeginCol, const cVector3f& avEnd,
		const cColor& aEndCol)
	{
		(void)avBegin;
		(void)aBeginCol;
		(void)avEnd;
		(void)aEndCol;
		ReportUnsupported("DrawLine gradient");
	}

	void cLowLevelGraphicsVitaGxm::DrawBoxMinMax(const cVector3f& avMin,
		const cVector3f& avMax, cColor aCol)
	{
		(void)avMin;
		(void)avMax;
		(void)aCol;
		ReportUnsupported("DrawBoxMinMax");
	}

	void cLowLevelGraphicsVitaGxm::DrawSphere(const cVector3f& avPos,
		float afRadius, cColor aCol)
	{
		(void)avPos;
		(void)afRadius;
		(void)aCol;
		ReportUnsupported("DrawSphere");
	}

	void cLowLevelGraphicsVitaGxm::DrawSphere(const cVector3f& avPos,
		float afRadius, cColor aColX, cColor aColY, cColor aColZ)
	{
		(void)avPos;
		(void)afRadius;
		(void)aColX;
		(void)aColY;
		(void)aColZ;
		ReportUnsupported("DrawSphere axes");
	}

	void cLowLevelGraphicsVitaGxm::DrawLineQuad(
		const cRect2f& aRect, float afZ, cColor aCol)
	{
		(void)aRect;
		(void)afZ;
		(void)aCol;
		ReportUnsupported("DrawLineQuad rectangle");
	}

	void cLowLevelGraphicsVitaGxm::DrawLineQuad(const cVector3f& avPos,
		const cVector2f& avSize, cColor aCol)
	{
		(void)avPos;
		(void)avSize;
		(void)aCol;
		ReportUnsupported("DrawLineQuad position/size");
	}

	void cLowLevelGraphicsVitaGxm::AddVertexToBatch(const cVertex* apVtx)
	{
		if(apVtx == NULL) return;
		if(mvGuiBatchVertices.size() >=
			kVitaGxmMaximumQuadBatchVertices)
		{
			ReportUnsupported("AddVertexToBatch (native batch is full)");
			return;
		}
		mvGuiBatchVertices.push_back(MakeGuiVertex(apVtx->pos.x,
			apVtx->pos.y, apVtx->tex.x, apVtx->tex.y, apVtx->col));
	}

	void cLowLevelGraphicsVitaGxm::AddVertexToBatch(const cVertex* apVtx,
		const cVector3f* avTransform)
	{
		if(apVtx == NULL) return;
		cVertex vertex = *apVtx;
		if(avTransform != NULL) vertex.pos += *avTransform;
		AddVertexToBatch(&vertex);
	}

	void cLowLevelGraphicsVitaGxm::AddVertexToBatch(const cVertex* apVtx,
		const cMatrixf* aMtx)
	{
		if(apVtx == NULL) return;
		cVertex vertex = *apVtx;
		if(aMtx != NULL) vertex.pos = TransformPoint(*aMtx, vertex.pos);
		AddVertexToBatch(&vertex);
	}

	void cLowLevelGraphicsVitaGxm::AddVertexToBatch_Size2D(
		const cVertex* apVtx, const cVector3f* avTransform,
		const cColor* apCol, const float& afW, const float& afH)
	{
		if(apVtx == NULL || avTransform == NULL || apCol == NULL) return;
		if(mvGuiBatchVertices.size() >=
			kVitaGxmMaximumQuadBatchVertices)
		{
			ReportUnsupported("AddVertexToBatch_Size2D (native batch is full)");
			return;
		}
		mvGuiBatchVertices.push_back(MakeGuiVertex(
			avTransform->x + afW, avTransform->y + afH,
			apVtx->tex.x, apVtx->tex.y, *apCol));
	}

	void cLowLevelGraphicsVitaGxm::AddVertexToBatch_Raw(
		const cVector3f& avPos, const cColor& aColor,
		const cVector3f& avTex)
	{
		if(mvGuiBatchVertices.size() >=
			kVitaGxmMaximumQuadBatchVertices)
		{
			ReportUnsupported("AddVertexToBatch_Raw (native batch is full)");
			return;
		}
		mvGuiBatchVertices.push_back(MakeGuiVertex(avPos.x, avPos.y,
			avTex.x, avTex.y, aColor));
	}

	void cLowLevelGraphicsVitaGxm::AddIndexToBatch(int alIndex)
	{
		if(alIndex < 0 || mvGuiBatchIndices.size() >=
			kVitaGxmMaximumQuadBatchIndices)
		{
			ReportUnsupported("AddIndexToBatch (invalid or full)");
			return;
		}
		mvGuiBatchIndices.push_back(static_cast<unsigned int>(alIndex));
	}

	void cLowLevelGraphicsVitaGxm::AddTexCoordToBatch(
		unsigned int alUnit, const cVector3f* apCoord)
	{
		(void)alUnit;
		(void)apCoord;
		ReportUnsupported("AddTexCoordToBatch");
	}

	void cLowLevelGraphicsVitaGxm::SetBatchTextureUnitActive(
		unsigned int alUnit, bool abActive)
	{
		if(alUnit >= kMaxTextureUnits)
		{
			ReportUnsupported("SetBatchTextureUnitActive (invalid unit)");
			return;
		}
		mvBatchTextureUnitActive[alUnit] = abActive;
	}

	void cLowLevelGraphicsVitaGxm::FlushTriBatch(
		tVtxBatchFlag aTypeFlags, bool abAutoClear)
	{
		const tVtxBatchFlag supportedFlags = eVtxBatchFlag_Position |
			eVtxBatchFlag_Color0 | eVtxBatchFlag_Texture0;
		bool valid = aTypeFlags == supportedFlags &&
			(mvGuiBatchIndices.size() % 3) == 0 &&
			(mvGuiBatchIndices.size() / 3) <=
				kVitaGxmMaximumQuadBatchQuads;
		for(unsigned int unit = 0; unit < kMaxTextureUnits; ++unit)
			valid = valid && !mvBatchTextureUnitActive[unit];
		std::vector<cVitaGxmGuiVertex> triangles;
		if(valid)
		{
			triangles.reserve((mvGuiBatchIndices.size() / 3) * 4);
			for(size_t i = 0; i < mvGuiBatchIndices.size(); i += 3)
			{
				const unsigned int a = mvGuiBatchIndices[i];
				const unsigned int b = mvGuiBatchIndices[i + 1];
				const unsigned int c = mvGuiBatchIndices[i + 2];
				if(a >= mvGuiBatchVertices.size() ||
					b >= mvGuiBatchVertices.size() ||
					c >= mvGuiBatchVertices.size())
				{
					valid = false;
					break;
				}
				triangles.push_back(mvGuiBatchVertices[a]);
				triangles.push_back(mvGuiBatchVertices[b]);
				triangles.push_back(mvGuiBatchVertices[c]);
				triangles.push_back(mvGuiBatchVertices[c]);
			}
		}
		if(!valid)
			ReportUnsupported("FlushTriBatch (invalid native GUI batch)");
		else if(!triangles.empty())
			(void)DrawGuiQuadBatch(&triangles[0],
				static_cast<unsigned int>(triangles.size() / 4));
		if(abAutoClear) ClearBatch();
	}

	void cLowLevelGraphicsVitaGxm::FlushQuadBatch(
		tVtxBatchFlag aTypeFlags, bool abAutoClear)
	{
		const tVtxBatchFlag supportedFlags = eVtxBatchFlag_Position |
			eVtxBatchFlag_Color0 | eVtxBatchFlag_Texture0;
		bool valid = aTypeFlags == supportedFlags &&
			(mvGuiBatchIndices.size() % 4) == 0 &&
			(mvGuiBatchIndices.size() / 4) <=
				kVitaGxmMaximumQuadBatchQuads;
		for(unsigned int unit = 0; unit < kMaxTextureUnits; ++unit)
			valid = valid && !mvBatchTextureUnitActive[unit];
		std::vector<cVitaGxmGuiVertex> quads;
		if(valid)
		{
			quads.reserve(mvGuiBatchIndices.size());
			for(size_t i = 0; i < mvGuiBatchIndices.size(); ++i)
			{
				const unsigned int index = mvGuiBatchIndices[i];
				if(index >= mvGuiBatchVertices.size())
				{
					valid = false;
					break;
				}
				quads.push_back(mvGuiBatchVertices[index]);
			}
		}
		if(!valid)
			ReportUnsupported("FlushQuadBatch (invalid native GUI batch)");
		else if(!quads.empty())
			(void)DrawGuiQuadBatch(&quads[0],
				static_cast<unsigned int>(quads.size() / 4));
		if(abAutoClear) ClearBatch();
	}

	void cLowLevelGraphicsVitaGxm::ClearBatch()
	{
		mvGuiBatchVertices.clear();
		mvGuiBatchIndices.clear();
	}

	cVitaGxmContext& cLowLevelGraphicsVitaGxm::GetGxmContextForPreview()
	{
		// A mutable context escape can issue native draws outside this owner.
		InvalidateNativeForwardState();
		return mGxmContext;
	}

	const cVitaGxmContext&
	cLowLevelGraphicsVitaGxm::GetGxmContextForPreview() const
	{
		// cVitaGxmContext's const native accessor still exposes the opaque GXM
		// context handle, so conservatively treat both preview escapes alike.
		const_cast<cLowLevelGraphicsVitaGxm*>(this)->
			InvalidateNativeForwardState();
		return mGxmContext;
	}

	void cLowLevelGraphicsVitaGxm::ReportContextFailure(
		const char* apOperation) const
	{
		if(mlReportedFailureCount != UINT32_MAX) ++mlReportedFailureCount;
		std::fprintf(stderr,
			"Vita GXM renderer: %s failed: %s (0x%08X)\n",
			apOperation, mGxmContext.GetLastError(),
			static_cast<unsigned int>(mGxmContext.GetLastErrorCode()));
	}

	void cLowLevelGraphicsVitaGxm::ReportNativeFailure(
		const char* apOperation, int alResult) const
	{
		if(mlReportedFailureCount != UINT32_MAX) ++mlReportedFailureCount;
		std::fprintf(stderr,
			"Vita GXM low-level: %s failed (0x%08X)\n", apOperation,
			static_cast<unsigned int>(alResult));
	}

	void cLowLevelGraphicsVitaGxm::ReportUnsupported(
		const char* apOperation) const
	{
		if(mlReportedFailureCount != UINT32_MAX) ++mlReportedFailureCount;
		for(size_t i = 0; i < mvReportedUnsupportedOperations.size(); ++i)
		{
			if(mvReportedUnsupportedOperations[i] == apOperation) return;
		}
		mvReportedUnsupportedOperations.push_back(apOperation);
		std::fprintf(stderr,
			"Vita GXM renderer: unsupported operation: %s\n",
			apOperation);
	}
}

#endif // HPL2_VITA
