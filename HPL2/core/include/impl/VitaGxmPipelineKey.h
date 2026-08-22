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
}

#endif // HPL_VITA_GXM_PIPELINE_KEY_H
