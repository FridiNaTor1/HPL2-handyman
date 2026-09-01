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

#ifndef HPL_TEXTURE_VITA_GXM_H
#define HPL_TEXTURE_VITA_GXM_H

#if defined(HPL2_VITA)

#include "graphics/Texture.h"
#include "impl/VitaGxmContext.h"
#include "impl/VitaGxmTextureAnimationPolicy.h"

#include <vector>

namespace hpl {

	class cLowLevelGraphicsVitaGxm;

	/**
	 * First engine-facing native-GXM texture slice.
	 *
	 * It owns one immutable normal-usage 2D or authored cubemap texture, a set of
	 * compatible immutable animation frames, or one linear RGBA8 2D/rectangle
	 * render target. Common uncompressed HPL bitmap layouts and authored
	 * BC1/BC2/BC3 mip chains are supported; subresource updates remain outside
	 * this slice.
	 */
	class cTextureVitaGxm : public iTexture
	{
	public:
		cTextureVitaGxm(const tString& asName,
			const tWString& asFullPath, eTextureType aType, eTextureUsage aUsage,
			cLowLevelGraphicsVitaGxm* apLowLevelGraphics);
		~cTextureVitaGxm() override;

		bool CreateFromBitmap(cBitmap* apBitmap) override;
		bool CreateAnimFromBitmapVec(
			std::vector<cBitmap*>* apBitmaps) override;
		bool CreateCubeFromBitmapVec(
			std::vector<cBitmap*>* apBitmaps) override;
		bool CreateFromRawData(const cVector3l& avSize,
			ePixelFormat aPixelFormat, unsigned char* apData) override;
		void SetRawData(int alLevel, const cVector3l& avOffset,
			const cVector3l& avSize, ePixelFormat aPixelFormat,
			void* apData) override;

		void SetFilter(eTextureFilter aFilter) override;
		void SetAnisotropyDegree(float afDegree) override;
		void SetWrapS(eTextureWrap aMode) override;
		void SetWrapT(eTextureWrap aMode) override;
		void SetWrapR(eTextureWrap aMode) override;
		void SetWrapSTR(eTextureWrap aMode) override;
		void SetCompareMode(eTextureCompareMode aMode) override;
		void SetCompareFunc(eTextureCompareFunc aFunc) override;
		void AutoGenerateMipmaps() override;

		void Update(float afTimeStep) override;
		bool HasAnimation() override;
		void NextFrame() override;
		void PrevFrame() override;
		float GetT() override;
		float GetTimeCount() override;
		void SetTimeCount(float afTime) override;
		int GetCurrentLowlevelHandle() override;

		bool IsValidForPreview() const;
		const cVitaGxmTexture2D* GetNativeTextureForPreview() const;
		cVitaGxmTexture2D* GetNativeTextureForTransfer();
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		/** One-shot diagnostics request. It is accepted only for an uncreated 2D
		 * render target; ordinary textures cannot opt into dedicated CDRAM. */
		bool RequestDedicatedCdramForDiagnostics();
		eVitaGxmMemoryDomain GetActualMemoryDomainForDiagnostics() const
		{
			return mNativeTexture.GetActualMemoryDomain();
		}
		bool UsedMemoryDomainFallbackForDiagnostics() const
		{
			return mNativeTexture.UsedMemoryDomainFallback();
		}
#endif

	private:
		unsigned int GetAnimationFrameCount() const;
		cVitaGxmTexture2D* GetCurrentNativeTexture();
		const cVitaGxmTexture2D* GetCurrentNativeTexture() const;
		void DestroyAnimationFrames();
		bool ApplyFilterToNative(cVitaGxmTexture2D& aTexture,
			eTextureFilter aFilter);
		bool ApplyAddressModesToNative(cVitaGxmTexture2D& aTexture,
			eTextureWrap aWrapS, eTextureWrap aWrapT);
		bool CreateNative(unsigned int alWidth, unsigned int alHeight,
			ePixelFormat aPixelFormat,
			eVitaGxmTextureSourceFormat aSourceFormat,
			const void* apPixels, unsigned int alSourcePitch);
		bool CreateCompressedNative(unsigned int alWidth,
			unsigned int alHeight, ePixelFormat aPixelFormat,
			eVitaGxmBlockCompression aCompression,
			const cVitaGxmCompressedMipView* apLevels,
			unsigned int alLevelCount);
		bool CreateCubeNativeFromBitmaps(cBitmap* const* apBitmaps,
			const unsigned int* apImageIndices);
		bool ReplaceFromBitmap(cBitmap* apBitmap);
		bool ValidateCreateRequest(const char* apOperation) const;
		bool ApplySamplerState();
		bool ApplyFilter(eTextureFilter aFilter);
		bool ApplyAddressModes(eTextureWrap aWrapS,
			eTextureWrap aWrapT);
		bool ReportContextFailure(const char* apOperation) const;

		cLowLevelGraphicsVitaGxm* mpVitaGraphics;
		cVitaGxmContext* mpContext;
		cVitaGxmTexture2D mNativeTexture;
		std::vector<cTextureVitaGxm*> mvAnimationFrames;
		cVitaGxmTextureAnimationState mAnimationState;
		eVitaGxmMemoryDomain mRequestedMemoryDomain;
		bool mbCreated;
		bool mbWarnedTrilinearNoMipMaps;
		bool mbWarnedLegacyHandle;

		cTextureVitaGxm(const cTextureVitaGxm&);
		cTextureVitaGxm& operator=(const cTextureVitaGxm&);
	};
}

#endif // HPL2_VITA

#endif // HPL_TEXTURE_VITA_GXM_H
