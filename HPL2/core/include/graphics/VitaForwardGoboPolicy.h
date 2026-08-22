/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_VITA_FORWARD_GOBO_POLICY_H
#define HPL_VITA_FORWARD_GOBO_POLICY_H

namespace hpl
{
	enum
	{
		/* Units zero through six are reserved by material, shadow and
		 * reflection inputs. The projected light map owns the last renderer
		 * texture slot. */
		kVitaForwardGoboTextureUnit = 7,
		kVitaForwardGoboRequiredTextureUnits = 8
	};

	enum eVitaForwardGoboLightKind
	{
		eVitaForwardGoboLightKind_Invalid,
		eVitaForwardGoboLightKind_Point,
		eVitaForwardGoboLightKind_Spot
	};

	enum eVitaForwardGoboTextureKind
	{
		eVitaForwardGoboTextureKind_Invalid,
		eVitaForwardGoboTextureKind_2D,
		eVitaForwardGoboTextureKind_Cube
	};

	/*
	 * Platform-neutral evidence required by the bounded implementation: one
	 * sampleable 2D gobo projected by a selected spotlight. Native GXM texture
	 * animation changes only the bound immutable frame, so static and animated
	 * gobos share this contract. Every field is affirmative so default
	 * construction fails closed.
	 */
	struct cVitaForwardGoboEligibilityMetadata
	{
		cVitaForwardGoboEligibilityMetadata()
			: mLightKind(eVitaForwardGoboLightKind_Invalid),
			  mTextureKind(eVitaForwardGoboTextureKind_Invalid),
			  mbLightVisible(false), mbSelectedForObject(false),
			  mbProjectionReady(false), mbTextureReady(false),
			  mbProgramReady(false)
		{
		}

		eVitaForwardGoboLightKind mLightKind;
		eVitaForwardGoboTextureKind mTextureKind;
		bool mbLightVisible;
		bool mbSelectedForObject;
		bool mbProjectionReady;
		bool mbTextureReady;
		bool mbProgramReady;
	};

	inline bool VitaForwardGoboSupported(int alFragmentTextureUnits)
	{
		return alFragmentTextureUnits >=
			kVitaForwardGoboRequiredTextureUnits;
	}

	inline bool VitaForwardSpotGoboEligible(
		const cVitaForwardGoboEligibilityMetadata& aMetadata,
		int alFragmentTextureUnits)
	{
		return VitaForwardGoboSupported(alFragmentTextureUnits) &&
			aMetadata.mLightKind == eVitaForwardGoboLightKind_Spot &&
			aMetadata.mTextureKind == eVitaForwardGoboTextureKind_2D &&
			aMetadata.mbLightVisible && aMetadata.mbSelectedForObject &&
			aMetadata.mbProjectionReady && aMetadata.mbTextureReady &&
			aMetadata.mbProgramReady;
	}

	/*
	 * The cached program has one projection coordinate shared by the gobo and
	 * shadow samplers. If an object uses the bounded shadow, only that same
	 * light may own the gobo projection. Without a shadow, the first eligible
	 * (therefore strongest/stable selected) spotlight owns it.
	 */
	inline int VitaForwardChooseSpotGoboIndex(const bool *apEligible,
		int alSelectedCount, int alShadowLightIndex)
	{
		if(apEligible == 0 || alSelectedCount <= 0) return -1;
		if(alShadowLightIndex >= 0)
		{
			return alShadowLightIndex < alSelectedCount &&
				apEligible[alShadowLightIndex] ? alShadowLightIndex : -1;
		}
		for(int i = 0; i < alSelectedCount; ++i)
			if(apEligible[i]) return i;
		return -1;
	}
}

#endif // HPL_VITA_FORWARD_GOBO_POLICY_H
