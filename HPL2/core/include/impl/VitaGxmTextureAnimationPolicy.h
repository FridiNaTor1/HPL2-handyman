/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef HPL_VITA_GXM_TEXTURE_ANIMATION_POLICY_H
#define HPL_VITA_GXM_TEXTURE_ANIMATION_POLICY_H

#include <cmath>

namespace hpl {

	/**
	 * Backend-independent frame clock used by native-GXM animated textures.
	 *
	 * Its transitions intentionally match cVulkanTexture, which is the Android
	 * renderer used by this project. Keeping the clock separate from GXM resource
	 * ownership also makes boundary and large-delta behavior directly testable on
	 * the host.
	 */
	struct cVitaGxmTextureAnimationState
	{
		cVitaGxmTextureAnimationState()
			: mfTimeCount(0.0f), mfTimeDirection(1.0f)
		{
		}

		float mfTimeCount;
		float mfTimeDirection;
	};

	// These values are deliberately pinned to eTextureAnimMode's legacy ABI.
	// TextureVitaGxm.cpp has compile-time assertions guarding that mapping.
	enum eVitaGxmTextureAnimationMode
	{
		eVitaGxmTextureAnimationMode_None = 0,
		eVitaGxmTextureAnimationMode_Loop = 1,
		eVitaGxmTextureAnimationMode_Oscillate = 2
	};

	inline unsigned int VitaGxmTextureAnimationFrameIndex(
		const cVitaGxmTextureAnimationState& aState,
		unsigned int alFrameCount)
	{
		if(alFrameCount == 0) return 0;
		int index = static_cast<int>(std::floor(aState.mfTimeCount));
		if(index < 0) index = 0;
		if(index >= static_cast<int>(alFrameCount))
			index = static_cast<int>(alFrameCount) - 1;
		return static_cast<unsigned int>(index);
	}

	inline void VitaGxmUpdateTextureAnimation(
		cVitaGxmTextureAnimationState& aState,
		unsigned int alFrameCount, float afFrameTime,
		int alMode, float afTimeStep)
	{
		if(alFrameCount <= 1) return;
		const float frameTime = afFrameTime > 0.0f ? afFrameTime : 1.0f;
		aState.mfTimeCount += afTimeStep / frameTime *
			aState.mfTimeDirection;
		const float frameCount = static_cast<float>(alFrameCount);
		if(aState.mfTimeDirection > 0.0f &&
			aState.mfTimeCount >= frameCount)
		{
			if(alMode == eVitaGxmTextureAnimationMode_Loop)
				aState.mfTimeCount = std::fmod(aState.mfTimeCount,
					frameCount);
			else
			{
				aState.mfTimeCount = frameCount - 1.0f;
				aState.mfTimeDirection = -1.0f;
			}
		}
		else if(aState.mfTimeDirection < 0.0f &&
			aState.mfTimeCount < 0.0f)
		{
			aState.mfTimeCount = 1.0f;
			aState.mfTimeDirection = 1.0f;
		}
	}

	inline void VitaGxmNextTextureAnimationFrame(
		cVitaGxmTextureAnimationState& aState,
		unsigned int alFrameCount, int alMode)
	{
		if(alFrameCount <= 1) return;
		aState.mfTimeCount += 1.0f;
		const float frameCount = static_cast<float>(alFrameCount);
		if(aState.mfTimeCount >= frameCount)
			aState.mfTimeCount = alMode == eVitaGxmTextureAnimationMode_Loop
				? 0.0f : frameCount - 1.0f;
	}

	inline void VitaGxmPrevTextureAnimationFrame(
		cVitaGxmTextureAnimationState& aState,
		unsigned int alFrameCount, int alMode)
	{
		if(alFrameCount <= 1) return;
		aState.mfTimeCount -= 1.0f;
		if(aState.mfTimeCount < 0.0f)
			aState.mfTimeCount = alMode == eVitaGxmTextureAnimationMode_Loop
				? static_cast<float>(alFrameCount - 1) : 0.0f;
	}

	inline float VitaGxmTextureAnimationFraction(
		const cVitaGxmTextureAnimationState& aState)
	{
		return aState.mfTimeCount - std::floor(aState.mfTimeCount);
	}

	inline void VitaGxmSetTextureAnimationTime(
		cVitaGxmTextureAnimationState& aState,
		unsigned int alFrameCount, float afTime)
	{
		if(alFrameCount == 0)
		{
			aState.mfTimeCount = 0.0f;
			return;
		}
		const float maximum = static_cast<float>(alFrameCount) - 0.0001f;
		aState.mfTimeCount = afTime < 0.0f ? 0.0f :
			(afTime > maximum ? maximum : afTime);
	}

}

#endif // HPL_VITA_GXM_TEXTURE_ANIMATION_POLICY_H
