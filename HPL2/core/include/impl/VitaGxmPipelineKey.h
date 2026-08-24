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

#ifndef HPL_VITA_GXM_PIPELINE_KEY_H
#define HPL_VITA_GXM_PIPELINE_KEY_H

#include <stddef.h>
#include <stdint.h>

namespace hpl {
	enum eVitaGxmGuiBlendMode
	{
		eVitaGxmGuiBlend_Replace,
		eVitaGxmGuiBlend_Alpha,
		eVitaGxmGuiBlend_Add,
		eVitaGxmGuiBlend_Modulate,
		eVitaGxmGuiBlend_PremultipliedAlpha,
		eVitaGxmGuiBlend_Count
	};

	enum eVitaGxmGuiBlendFactor
	{
		eVitaGxmGuiBlendFactor_Zero,
		eVitaGxmGuiBlendFactor_One,
		eVitaGxmGuiBlendFactor_SourceAlpha,
		eVitaGxmGuiBlendFactor_OneMinusSourceAlpha,
		eVitaGxmGuiBlendFactor_DestinationColor
	};

	struct cVitaGxmGuiBlendPolicy
	{
		bool mbEnabled;
		eVitaGxmGuiBlendFactor mColorSource;
		eVitaGxmGuiBlendFactor mColorDestination;
		eVitaGxmGuiBlendFactor mAlphaSource;
		eVitaGxmGuiBlendFactor mAlphaDestination;
	};

	/** Exact policies used by HPL2's five built-in GUI materials. */
	inline bool VitaGxmTryGuiBlendPolicy(eVitaGxmGuiBlendMode aMode,
		cVitaGxmGuiBlendPolicy& aPolicy)
	{
		aPolicy.mbEnabled = true;
		switch(aMode)
		{
		case eVitaGxmGuiBlend_Replace:
			aPolicy.mbEnabled = false;
			aPolicy.mColorSource = eVitaGxmGuiBlendFactor_One;
			aPolicy.mColorDestination = eVitaGxmGuiBlendFactor_Zero;
			break;
		case eVitaGxmGuiBlend_Alpha:
			aPolicy.mColorSource = eVitaGxmGuiBlendFactor_SourceAlpha;
			aPolicy.mColorDestination =
				eVitaGxmGuiBlendFactor_OneMinusSourceAlpha;
			break;
		case eVitaGxmGuiBlend_Add:
			aPolicy.mColorSource = eVitaGxmGuiBlendFactor_One;
			aPolicy.mColorDestination = eVitaGxmGuiBlendFactor_One;
			break;
		case eVitaGxmGuiBlend_Modulate:
			aPolicy.mColorSource = eVitaGxmGuiBlendFactor_DestinationColor;
			aPolicy.mColorDestination = eVitaGxmGuiBlendFactor_Zero;
			break;
		case eVitaGxmGuiBlend_PremultipliedAlpha:
			aPolicy.mColorSource = eVitaGxmGuiBlendFactor_One;
			aPolicy.mColorDestination =
				eVitaGxmGuiBlendFactor_OneMinusSourceAlpha;
			break;
		default:
			return false;
		}
		// HPL2 SetBlendFunc applies the same factors to color and alpha.
		aPolicy.mAlphaSource = aPolicy.mColorSource;
		aPolicy.mAlphaDestination = aPolicy.mColorDestination;
		return true;
	}

	enum eVitaGxmShaderDelivery
	{
		eVitaGxmShaderDelivery_EmbeddedGxp,
		eVitaGxmShaderDelivery_RuntimeSource
	};

	inline bool VitaGxmNeedsRuntimeShaderCompiler(
		eVitaGxmShaderDelivery aDelivery)
	{
		return aDelivery == eVitaGxmShaderDelivery_RuntimeSource;
	}

	/** GXM bakes the vertex layout into a patched vertex program. */
	struct cVitaGxmVertexProgramKey
	{
		uint32_t mlShaderId;
		uint32_t mlLayoutHash;

		bool operator==(const cVitaGxmVertexProgramKey& aOther) const
		{
			return mlShaderId == aOther.mlShaderId &&
				mlLayoutHash == aOther.mlLayoutHash;
		}
	};

	/**
	 * GXM bakes output format, multisampling and blending into a patched
	 * fragment program. The linked vertex GXP is part of the key as well.
	 */
	struct cVitaGxmFragmentProgramKey
	{
		uint32_t mlFragmentShaderId;
		uint32_t mlVertexShaderId;
		uint16_t mlOutputFormat;
		uint8_t mlMultisampleMode;
		uint8_t mlColorMask;
		uint8_t mlColorFunction;
		uint8_t mlColorSourceFactor;
		uint8_t mlColorDestinationFactor;
		uint8_t mlAlphaFunction;
		uint8_t mlAlphaSourceFactor;
		uint8_t mlAlphaDestinationFactor;

		bool operator==(const cVitaGxmFragmentProgramKey& aOther) const
		{
			return mlFragmentShaderId == aOther.mlFragmentShaderId &&
				mlVertexShaderId == aOther.mlVertexShaderId &&
				mlOutputFormat == aOther.mlOutputFormat &&
				mlMultisampleMode == aOther.mlMultisampleMode &&
				mlColorMask == aOther.mlColorMask &&
				mlColorFunction == aOther.mlColorFunction &&
				mlColorSourceFactor == aOther.mlColorSourceFactor &&
				mlColorDestinationFactor ==
					aOther.mlColorDestinationFactor &&
				mlAlphaFunction == aOther.mlAlphaFunction &&
				mlAlphaSourceFactor == aOther.mlAlphaSourceFactor &&
				mlAlphaDestinationFactor ==
					aOther.mlAlphaDestinationFactor;
		}
	};

	/**
	 * Complete native raster-state identity emitted by the engine-facing forward
	 * path.  The values deliberately use backend-neutral integer storage so this
	 * policy can be tested on a host without VitaSDK headers.
	 */
	struct cVitaGxmForwardStencilStateKey
	{
		cVitaGxmForwardStencilStateKey()
			: mlFunc(0), mlRef(0), mlReadMask(0), mlFailOp(0),
			  mlDepthFailOp(0), mlDepthPassOp(0)
		{
		}

		int32_t mlFunc;
		int32_t mlRef;
		uint32_t mlReadMask;
		int32_t mlFailOp;
		int32_t mlDepthFailOp;
		int32_t mlDepthPassOp;

		bool operator==(const cVitaGxmForwardStencilStateKey& aOther) const
		{
			return mlFunc == aOther.mlFunc &&
				mlRef == aOther.mlRef &&
				mlReadMask == aOther.mlReadMask &&
				mlFailOp == aOther.mlFailOp &&
				mlDepthFailOp == aOther.mlDepthFailOp &&
				mlDepthPassOp == aOther.mlDepthPassOp;
		}
	};

	struct cVitaGxmForwardRasterStateKey
	{
		cVitaGxmForwardRasterStateKey()
			: mbDepthTestActive(false), mbDepthWriteActive(false),
			  mlDepthTestFunc(0), mbCullActive(false), mlCullMode(0),
			  mbPolygonOffsetActive(false), mlPolygonOffsetBias(0),
			  mlPolygonOffsetSlopeScaleBias(0), mbStencilActive(false),
			  mlStencilWriteMask(0), mlViewportX(0), mlViewportY(0),
			  mlViewportWidth(0), mlViewportHeight(0),
			  mbScissorActive(false), mlScissorX(0), mlScissorY(0),
			  mlScissorWidth(0), mlScissorHeight(0)
		{
		}

		bool mbDepthTestActive;
		bool mbDepthWriteActive;
		int32_t mlDepthTestFunc;
		bool mbCullActive;
		int32_t mlCullMode;
		bool mbPolygonOffsetActive;
		int32_t mlPolygonOffsetBias;
		int32_t mlPolygonOffsetSlopeScaleBias;
		bool mbStencilActive;
		uint32_t mlStencilWriteMask;
		cVitaGxmForwardStencilStateKey mFrontStencil;
		cVitaGxmForwardStencilStateKey mBackStencil;
		int32_t mlViewportX;
		int32_t mlViewportY;
		int32_t mlViewportWidth;
		int32_t mlViewportHeight;
		bool mbScissorActive;
		int32_t mlScissorX;
		int32_t mlScissorY;
		int32_t mlScissorWidth;
		int32_t mlScissorHeight;

		bool operator==(const cVitaGxmForwardRasterStateKey& aOther) const
		{
			return mbDepthTestActive == aOther.mbDepthTestActive &&
				mbDepthWriteActive == aOther.mbDepthWriteActive &&
				mlDepthTestFunc == aOther.mlDepthTestFunc &&
				mbCullActive == aOther.mbCullActive &&
				mlCullMode == aOther.mlCullMode &&
				mbPolygonOffsetActive == aOther.mbPolygonOffsetActive &&
				mlPolygonOffsetBias == aOther.mlPolygonOffsetBias &&
				mlPolygonOffsetSlopeScaleBias ==
					aOther.mlPolygonOffsetSlopeScaleBias &&
				mbStencilActive == aOther.mbStencilActive &&
				mlStencilWriteMask == aOther.mlStencilWriteMask &&
				mFrontStencil == aOther.mFrontStencil &&
				mBackStencil == aOther.mBackStencil &&
				mlViewportX == aOther.mlViewportX &&
				mlViewportY == aOther.mlViewportY &&
				mlViewportWidth == aOther.mlViewportWidth &&
				mlViewportHeight == aOther.mlViewportHeight &&
				mbScissorActive == aOther.mbScissorActive &&
				mlScissorX == aOther.mlScissorX &&
				mlScissorY == aOther.mlScissorY &&
				mlScissorWidth == aOther.mlScissorWidth &&
				mlScissorHeight == aOther.mlScissorHeight;
		}
	};

	/**
	 * Transactional cache for the native state owned by the forward draw path.
	 * A probe never mutates the cache: callers commit only after issuing the
	 * matching GXM command, and invalidate at every native scene or helper-draw
	 * boundary.
	 */
	class cVitaGxmForwardDrawStateCache
	{
	public:
		cVitaGxmForwardDrawStateCache()
			: mbRasterStateValid(false), mbVertexProgramValid(false),
			  mbFragmentProgramValid(false), mpVertexProgram(NULL),
			  mpFragmentProgram(NULL)
		{
		}

		bool NeedsRasterStateApply(
			const cVitaGxmForwardRasterStateKey& aState) const
		{
			return !mbRasterStateValid || !(mRasterState == aState);
		}

		void CommitRasterState(
			const cVitaGxmForwardRasterStateKey& aState)
		{
			mRasterState = aState;
			mbRasterStateValid = true;
		}

		void InvalidateRasterState()
		{
			mbRasterStateValid = false;
		}

		bool NeedsVertexProgramBind(const void* apProgram) const
		{
			return apProgram == NULL || !mbVertexProgramValid ||
				mpVertexProgram != apProgram;
		}

		bool NeedsFragmentProgramBind(const void* apProgram) const
		{
			return apProgram == NULL || !mbFragmentProgramValid ||
				mpFragmentProgram != apProgram;
		}

		bool CommitVertexProgram(const void* apProgram)
		{
			if(apProgram == NULL)
			{
				mbVertexProgramValid = false;
				mpVertexProgram = NULL;
				return false;
			}
			mpVertexProgram = apProgram;
			mbVertexProgramValid = true;
			return true;
		}

		bool CommitFragmentProgram(const void* apProgram)
		{
			if(apProgram == NULL)
			{
				mbFragmentProgramValid = false;
				mpFragmentProgram = NULL;
				return false;
			}
			mpFragmentProgram = apProgram;
			mbFragmentProgramValid = true;
			return true;
		}

		void Invalidate()
		{
			mbRasterStateValid = false;
			mbVertexProgramValid = false;
			mbFragmentProgramValid = false;
			mpVertexProgram = NULL;
			mpFragmentProgram = NULL;
		}

	private:
		bool mbRasterStateValid;
		bool mbVertexProgramValid;
		bool mbFragmentProgramValid;
		cVitaGxmForwardRasterStateKey mRasterState;
		const void* mpVertexProgram;
		const void* mpFragmentProgram;
	};
}

#endif // HPL_VITA_GXM_PIPELINE_KEY_H
