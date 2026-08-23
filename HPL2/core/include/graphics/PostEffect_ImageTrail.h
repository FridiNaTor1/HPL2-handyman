/*
 * Copyright © 2009-2020 Frictional Games
 * 
 * This file is part of Amnesia: The Dark Descent.
 * 
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version. 

 * Amnesia: The Dark Descent is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 * 
 * You should have received a copy of the GNU General Public License
 * along with Amnesia: The Dark Descent.  If not, see <https://www.gnu.org/licenses/>.
 */

#ifndef HPL_POSTEFFECT_IMAGE_TRAIL_H
#define HPL_POSTEFFECT_IMAGE_TRAIL_H

#include "graphics/PostEffect.h"

#include <cmath>

namespace hpl {

	//------------------------------------------

	inline float PostEffectImageTrailSourceAlpha(float afAmount,
		float afFrameTime)
	{
		if(!(afAmount > 0.0f)) return 1.0f;
		if(!(afFrameTime > 0.0f)) return 0.0f;

		// Image-trail amounts were authored around the engine's original 60 Hz
		// render cap. Convert that per-frame retention to the elapsed render time
		// so unlocking the frame rate does not freeze old geometry in the history.
		const double fReferenceSourceAlpha =
			std::exp(-0.9 * static_cast<double>(afAmount));
		const double fReferenceRetention = 1.0 - fReferenceSourceAlpha;
		const double fRetention = std::pow(fReferenceRetention,
			60.0 * static_cast<double>(afFrameTime));
		const double fSourceAlpha = 1.0 - fRetention;

		if(fSourceAlpha <= 0.0) return 0.0f;
		if(fSourceAlpha >= 1.0) return 1.0f;
		return static_cast<float>(fSourceAlpha);
	}

	//------------------------------------------
	
	class cPostEffectParams_ImageTrail : public iPostEffectParams
	{
	public:
		cPostEffectParams_ImageTrail() : iPostEffectParams("ImageTrail"),

			mfAmount(0.3f)
		{}
		
		kPostEffectParamsClassInit(cPostEffectParams_ImageTrail)

		float mfAmount;

	};

	//------------------------------------------
	
	class cPostEffectType_ImageTrail : public iPostEffectType
	{
	friend class cPostEffect_ImageTrail;
	public:
		cPostEffectType_ImageTrail(cGraphics *apGraphics, cResources *apResources);
		virtual ~cPostEffectType_ImageTrail();

		iPostEffect *CreatePostEffect(iPostEffectParams *apParams);
	
	private:
		iGpuProgram *mpProgram;
	};
	
	//------------------------------------------

	class cPostEffect_ImageTrail : public iPostEffect
	{
	public:
		cPostEffect_ImageTrail(cGraphics *apGraphics,cResources *apResources, iPostEffectType *apType);
		~cPostEffect_ImageTrail();

		void Reset();
		void OnScreenSizeChanged();

	private:
		void OnSetActive(bool abX);
		void OnSetParams();
		void SyncVitaRenderer();
		iPostEffectParams *GetTypeSpecificParams() { return &mParams; }
		
		iTexture* RenderEffect(iTexture *apInputTexture, iFrameBuffer *apFinalTempBuffer);

		iFrameBuffer *mpAccumBuffer;
		iTexture *mpAccumTexture;
		
		cPostEffectType_ImageTrail *mpImageTrailType;
		cPostEffectParams_ImageTrail mParams;

		bool mbClearFrameBuffer;
	};

	//------------------------------------------

};
#endif // HPL_POSTEFFECT_IMAGE_TRAIL_H
