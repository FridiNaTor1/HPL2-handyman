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

#include "impl/TextureVitaGxm.h"

#if defined(HPL2_VITA)

#include "graphics/Bitmap.h"
#include "impl/LowLevelGraphicsVitaGxm.h"
#include "impl/VitaGxmMipSelectionPolicy.h"
#include "impl/VitaGxmTexturePolicy.h"
#include "system/LowLevelSystem.h"
#include "system/MemoryManager.h"

#include <limits.h>
#include <stdint.h>
#include <string.h>
#include <type_traits>
#include <vector>

namespace hpl {

	static_assert(!std::is_abstract<cTextureVitaGxm>::value,
		"cTextureVitaGxm must implement the complete iTexture API");
	static_assert(static_cast<int>(eTextureAnimMode_None) ==
		static_cast<int>(eVitaGxmTextureAnimationMode_None) &&
		static_cast<int>(eTextureAnimMode_Loop) ==
		static_cast<int>(eVitaGxmTextureAnimationMode_Loop) &&
		static_cast<int>(eTextureAnimMode_Oscillate) ==
		static_cast<int>(eVitaGxmTextureAnimationMode_Oscillate),
		"native animation policy must match the legacy texture-mode ABI");

	namespace {
		const size_t kMaximumAnimatedTextureFrames = 256;

		bool TryGetSourceFormat(ePixelFormat aPixelFormat,
			eVitaGxmTextureSourceFormat& aSourceFormat)
		{
			switch(aPixelFormat)
			{
			case ePixelFormat_Alpha:
				aSourceFormat = eVitaGxmTextureSource_Alpha8;
				return true;
			case ePixelFormat_Luminance:
				aSourceFormat = eVitaGxmTextureSource_Luminance8;
				return true;
			case ePixelFormat_LuminanceAlpha:
				aSourceFormat = eVitaGxmTextureSource_LuminanceAlpha8;
				return true;
			case ePixelFormat_RGB:
				aSourceFormat = eVitaGxmTextureSource_RGB8;
				return true;
			case ePixelFormat_RGBA:
				aSourceFormat = eVitaGxmTextureSource_RGBA8;
				return true;
			case ePixelFormat_BGR:
				aSourceFormat = eVitaGxmTextureSource_BGR8;
				return true;
			case ePixelFormat_BGRA:
				aSourceFormat = eVitaGxmTextureSource_BGRA8;
				return true;
			default:
				return false;
			}
		}

		bool TryGetAddressMode(eTextureWrap aWrap,
			SceGxmTextureAddrMode& aAddressMode)
		{
			switch(aWrap)
			{
			case eTextureWrap_Repeat:
				aAddressMode = SCE_GXM_TEXTURE_ADDR_REPEAT;
				return true;
			case eTextureWrap_Clamp:
			case eTextureWrap_ClampToEdge:
				aAddressMode = SCE_GXM_TEXTURE_ADDR_CLAMP;
				return true;
			default:
				return false;
			}
		}

		bool TryGetFilters(eTextureFilter aFilter,
			bool abHasMipChain,
			SceGxmTextureFilter& aMinFilter,
			SceGxmTextureFilter& aMagFilter,
			SceGxmTextureMipFilter& aMipFilter)
		{
			aMipFilter = SCE_GXM_TEXTURE_MIP_FILTER_DISABLED;
			switch(aFilter)
			{
			case eTextureFilter_Nearest:
				aMinFilter = SCE_GXM_TEXTURE_FILTER_POINT;
				aMagFilter = SCE_GXM_TEXTURE_FILTER_POINT;
				return true;
			case eTextureFilter_Bilinear:
				aMinFilter = SCE_GXM_TEXTURE_FILTER_LINEAR;
				aMagFilter = SCE_GXM_TEXTURE_FILTER_LINEAR;
				return true;
			case eTextureFilter_Trilinear:
				aMinFilter = SCE_GXM_TEXTURE_FILTER_LINEAR;
				aMagFilter = SCE_GXM_TEXTURE_FILTER_LINEAR;
				if(abHasMipChain)
					aMipFilter = SCE_GXM_TEXTURE_MIP_FILTER_ENABLED;
				return true;
			default:
				return false;
			}
		}

		bool TryGetCompression(ePixelFormat aPixelFormat,
			eVitaGxmBlockCompression& aCompression)
		{
			switch(aPixelFormat)
			{
			case ePixelFormat_DXT1:
				aCompression = eVitaGxmBlockCompression_BC1;
				return true;
			case ePixelFormat_DXT3:
				aCompression = eVitaGxmBlockCompression_BC2;
				return true;
			case ePixelFormat_DXT5:
				aCompression = eVitaGxmBlockCompression_BC3;
				return true;
			default:
				return false;
			}
		}

		bool IsPowerOfTwoDimension(unsigned int alValue)
		{
			return alValue != 0 && (alValue & (alValue - 1u)) == 0;
		}
	}

	//-----------------------------------------------------------------------

	cTextureVitaGxm::cTextureVitaGxm(const tString& asName,
		const tWString& asFullPath, eTextureType aType, eTextureUsage aUsage,
		cLowLevelGraphicsVitaGxm* apLowLevelGraphics)
		: iTexture(asName, asFullPath, aType, aUsage, apLowLevelGraphics),
		  mpVitaGraphics(apLowLevelGraphics),
		  mpContext(apLowLevelGraphics != NULL ?
			&apLowLevelGraphics->GetGxmContextForPreview() : NULL),
		  mRequestedMemoryDomain(eVitaGxmMemoryDomain_MainArena),
		  mbCreated(false), mbWarnedTrilinearNoMipMaps(false),
		  mbWarnedLegacyHandle(false)
	{
	}

	cTextureVitaGxm::~cTextureVitaGxm()
	{
		DestroyAnimationFrames();
		if(!mNativeTexture.NeedsRetirement()) return;
		if(mpContext == NULL)
		{
			Error("[vita-gxm-texture] Texture '%s' outlived its GXM "
				"context; native storage could not be retired.\n",
				msName.c_str());
			return;
		}
		if(!mpContext->RetireTexture2D(mNativeTexture))
			ReportContextFailure("RetireTexture2D");
	}

	//-----------------------------------------------------------------------

	unsigned int cTextureVitaGxm::GetAnimationFrameCount() const
	{
		return mbCreated
			? static_cast<unsigned int>(mvAnimationFrames.size()) + 1u : 0u;
	}

	cVitaGxmTexture2D* cTextureVitaGxm::GetCurrentNativeTexture()
	{
		const unsigned int frameCount = GetAnimationFrameCount();
		if(frameCount == 0) return NULL;
		const unsigned int index = VitaGxmTextureAnimationFrameIndex(
			mAnimationState, frameCount);
		return index == 0 ? &mNativeTexture :
			mvAnimationFrames[index - 1]->GetCurrentNativeTexture();
	}

	const cVitaGxmTexture2D* cTextureVitaGxm::GetCurrentNativeTexture() const
	{
		const unsigned int frameCount = GetAnimationFrameCount();
		if(frameCount == 0) return NULL;
		const unsigned int index = VitaGxmTextureAnimationFrameIndex(
			mAnimationState, frameCount);
		return index == 0 ? &mNativeTexture :
			mvAnimationFrames[index - 1]->GetCurrentNativeTexture();
	}

	void cTextureVitaGxm::DestroyAnimationFrames()
	{
		for(size_t i = 0; i < mvAnimationFrames.size(); ++i)
			hplDelete(mvAnimationFrames[i]);
		mvAnimationFrames.clear();
	}

	//-----------------------------------------------------------------------

	bool cTextureVitaGxm::ValidateCreateRequest(
		const char* apOperation) const
	{
		if(mNativeTexture.NeedsRetirement() || mbCreated)
		{
			Error("[vita-gxm-texture] %s rejected for '%s': recreation "
				"of a live immutable texture is not supported.\n",
				apOperation, msName.c_str());
			return false;
		}
		const bool normalTexture = mUsage == eTextureUsage_Normal &&
			(mType == eTextureType_2D || mType == eTextureType_Rect ||
			 mType == eTextureType_CubeMap);
		const bool renderTarget = mUsage == eTextureUsage_RenderTarget &&
			(mType == eTextureType_2D || mType == eTextureType_Rect);
		if(!normalTexture && !renderTarget)
		{
			Error("[vita-gxm-texture] %s rejected for '%s': the native "
				"path supports immutable normal 2D/cubemap textures and "
				"linear 2D/rectangle render targets.\n",
				apOperation, msName.c_str());
			return false;
		}
		if(mpVitaGraphics == NULL || mpContext == NULL ||
			!mpContext->IsInitialized())
		{
			Error("[vita-gxm-texture] %s rejected for '%s': no "
				"initialized native GXM owner is available.\n",
				apOperation, msName.c_str());
			return false;
		}
		return true;
	}

	bool cTextureVitaGxm::ReportContextFailure(
		const char* apOperation) const
	{
		if(mpContext == NULL)
		{
			Error("[vita-gxm-texture] %s failed for '%s': no GXM "
				"context is available.\n", apOperation, msName.c_str());
			return false;
		}
		Error("[vita-gxm-texture] %s failed for '%s': %s "
			"(0x%08X).\n", apOperation, msName.c_str(),
			mpContext->GetLastError(),
			static_cast<unsigned int>(mpContext->GetLastErrorCode()));
		return false;
	}

	bool cTextureVitaGxm::ApplyFilterToNative(
		cVitaGxmTexture2D& aTexture, eTextureFilter aFilter)
	{
		SceGxmTextureFilter minFilter;
		SceGxmTextureFilter magFilter;
		SceGxmTextureMipFilter mipFilter;
		const bool hasMipChain = aTexture.IsValid() &&
			aTexture.GetMipCount() > 1;
		if(!TryGetFilters(aFilter, hasMipChain, minFilter, magFilter,
			mipFilter))
		{
			Error("[vita-gxm-texture] Invalid texture filter %d for "
				"'%s'.\n", static_cast<int>(aFilter), msName.c_str());
			return false;
		}
		if(!aTexture.IsValid()) return true;
		if(mpContext == NULL || !mpContext->SetTextureFilter(
			aTexture, minFilter, magFilter, mipFilter))
			return ReportContextFailure("SetTextureFilter");
		return true;
	}

	bool cTextureVitaGxm::ApplyFilter(eTextureFilter aFilter)
	{
		if(!ApplyFilterToNative(mNativeTexture, aFilter)) return false;
		for(size_t i = 0; i < mvAnimationFrames.size(); ++i)
		{
			if(!ApplyFilterToNative(
				mvAnimationFrames[i]->mNativeTexture, aFilter))
				return false;
		}
		return true;
	}

	bool cTextureVitaGxm::ApplyAddressModesToNative(
		cVitaGxmTexture2D& aTexture, eTextureWrap aWrapS,
		eTextureWrap aWrapT)
	{
		SceGxmTextureAddrMode uMode;
		SceGxmTextureAddrMode vMode;
		if(!TryGetAddressMode(aWrapS, uMode) ||
			!TryGetAddressMode(aWrapT, vMode))
		{
			Error("[vita-gxm-texture] Unsupported texture address "
				"mode requested for '%s'; ClampToBorder is unavailable "
				"in the phase-1 path.\n", msName.c_str());
			return false;
		}
		// GXM requires CLAMP on both axes for cube descriptors. Keep the HPL
		// wrap values as requested so state queries remain consistent, but map
		// every supported cube wrap to the only legal native sampler state.
		if(mType == eTextureType_CubeMap)
			uMode = vMode = SCE_GXM_TEXTURE_ADDR_CLAMP;
		if(!aTexture.IsValid()) return true;
		if(mpContext == NULL || !mpContext->SetTextureAddressMode(
			aTexture, uMode, vMode))
			return ReportContextFailure("SetTextureAddressMode");
		return true;
	}

	bool cTextureVitaGxm::ApplyAddressModes(eTextureWrap aWrapS,
		eTextureWrap aWrapT)
	{
		if(!ApplyAddressModesToNative(mNativeTexture, aWrapS, aWrapT))
			return false;
		for(size_t i = 0; i < mvAnimationFrames.size(); ++i)
		{
			if(!ApplyAddressModesToNative(
				mvAnimationFrames[i]->mNativeTexture, aWrapS, aWrapT))
				return false;
		}
		return true;
	}

	bool cTextureVitaGxm::ApplySamplerState()
	{
		return ApplyFilter(mFilter) && ApplyAddressModes(mWrapS, mWrapT);
	}

	bool cTextureVitaGxm::CreateNative(unsigned int alWidth,
		unsigned int alHeight, ePixelFormat aPixelFormat,
		eVitaGxmTextureSourceFormat aSourceFormat, const void* apPixels,
		unsigned int alSourcePitch)
	{
		unsigned int sourceRowSize = 0;
		unsigned int gpuPitch = 0;
		unsigned int gpuByteSize = 0;
		if(!VitaGxmTryTextureUploadLayout(alWidth, alHeight,
			aSourceFormat, alSourcePitch, sourceRowSize, gpuPitch,
			gpuByteSize) || gpuByteSize > static_cast<unsigned int>(INT_MAX))
		{
			Error("[vita-gxm-texture] Texture '%s' has unsupported "
				"dimensions, pitch or allocation size (%ux%u).\n",
				msName.c_str(), alWidth, alHeight);
			return false;
		}
		(void)sourceRowSize;
		(void)gpuPitch;

		if(!mpContext->CreateTexture2D(mNativeTexture, alWidth, alHeight,
			aSourceFormat, apPixels, alSourcePitch, mRequestedMemoryDomain))
			return ReportContextFailure("CreateTexture2D");
		if(!ApplySamplerState())
		{
			if(!mpContext->RetireTexture2D(mNativeTexture))
				ReportContextFailure("RetireTexture2D after sampler failure");
			return false;
		}

		// Commit legacy engine-visible metadata only after allocation,
		// conversion and sampler setup have all succeeded.
		mvSize = cVector3l(static_cast<int>(alWidth),
			static_cast<int>(alHeight), 1);
		mPixelFormat = aPixelFormat;
		mbIsCompressed = false;
		mlMemorySize = static_cast<int>(
			mNativeTexture.GetStorageByteSize());
		if(mbUseMipMaps)
			Warning("[vita-gxm-texture] Texture '%s' has no native "
				"uncompressed mip chain; mipmapping is disabled.\n",
				msName.c_str());
		mbUseMipMaps = false;
		mbCreated = true;
		return true;
	}

	bool cTextureVitaGxm::CreateCompressedNative(unsigned int alWidth,
		unsigned int alHeight, ePixelFormat aPixelFormat,
		eVitaGxmBlockCompression aCompression,
		const cVitaGxmCompressedMipView* apLevels,
		unsigned int alLevelCount)
	{
		if(!mpContext->CreateCompressedTexture2D(mNativeTexture, alWidth,
			alHeight, aCompression, apLevels, alLevelCount))
			return ReportContextFailure("CreateCompressedTexture2D");
		if(!ApplySamplerState())
		{
			if(!mpContext->RetireTexture2D(mNativeTexture))
				ReportContextFailure("RetireTexture2D after sampler failure");
			return false;
		}

		mvSize = cVector3l(static_cast<int>(alWidth),
			static_cast<int>(alHeight), 1);
		mPixelFormat = aPixelFormat;
		mbIsCompressed = true;
		mlMemorySize = static_cast<int>(
			mNativeTexture.GetStorageByteSize());
		mbUseMipMaps = alLevelCount > 1;
		mbCreated = true;
		return true;
	}

	bool cTextureVitaGxm::CreateCubeNativeFromBitmaps(
		cBitmap* const* apBitmaps, const unsigned int* apImageIndices)
	{
		if(apBitmaps == NULL || apImageIndices == NULL ||
			apBitmaps[0] == NULL)
		{
			Error("[vita-gxm-texture] Cubemap '%s' has no face data.\n",
				msName.c_str());
			return false;
		}
		cBitmap* pFirst = apBitmaps[0];
		const cVector3l& baseSize = pFirst->GetSize();
		if(baseSize.x <= 0 || baseSize.y <= 0 || baseSize.z != 1 ||
			baseSize.x != baseSize.y ||
			!IsPowerOfTwoDimension(static_cast<unsigned int>(baseSize.x)))
		{
			Error("[vita-gxm-texture] Cubemap '%s' faces must be square, "
				"power-of-two 2D images; got %dx%dx%d.\n", msName.c_str(),
				baseSize.x, baseSize.y, baseSize.z);
			return false;
		}
		if(pFirst->GetNumOfMipMaps() < 1)
		{
			Error("[vita-gxm-texture] Cubemap '%s' has no base level.\n",
				msName.c_str());
			return false;
		}

		unsigned int sourceMipCount =
			static_cast<unsigned int>(pFirst->GetNumOfMipMaps());
		for(unsigned int face = 0; face < 6; ++face)
		{
			cBitmap* pFace = apBitmaps[face];
			if(pFace == NULL)
			{
				Error("[vita-gxm-texture] Cubemap '%s' face %u is "
					"missing.\n", msName.c_str(), face);
				return false;
			}
			const int imageCount = pFace->GetNumOfImages();
			if(imageCount <= 0 || apImageIndices[face] >=
				static_cast<unsigned int>(imageCount))
			{
				Error("[vita-gxm-texture] Cubemap '%s' face %u image "
					"index is unavailable.\n", msName.c_str(), face);
				return false;
			}
			const cVector3l& faceSize = pFace->GetSize();
			if(faceSize.x != baseSize.x || faceSize.y != baseSize.y ||
				faceSize.z != baseSize.z ||
				pFace->GetPixelFormat() != pFirst->GetPixelFormat() ||
				pFace->IsCompressed() != pFirst->IsCompressed() ||
				pFace->GetNumOfMipMaps() < 1)
			{
				Error("[vita-gxm-texture] Cubemap '%s' face %u does not "
					"match the first face's dimensions, format or compression.\n",
					msName.c_str(), face);
				return false;
			}
			const unsigned int faceMipCount =
				static_cast<unsigned int>(pFace->GetNumOfMipMaps());
			if(faceMipCount < sourceMipCount)
				sourceMipCount = faceMipCount;
		}

		cVitaGxmMipSelection selection;
		if(!VitaGxmTrySelectAuthoredMipLevels(
			static_cast<unsigned int>(baseSize.x),
			static_cast<unsigned int>(baseSize.y), sourceMipCount,
			mlSizeDownScaleLevel, mbUseMipMaps, selection) ||
			selection.mlWidth != selection.mlHeight ||
			!IsPowerOfTwoDimension(selection.mlWidth))
		{
			Error("[vita-gxm-texture] Cubemap '%s' has an invalid "
				"dimension or authored mip count.\n", msName.c_str());
			return false;
		}

		const bool requestedMipMaps = mbUseMipMaps;
		if(pFirst->IsCompressed())
		{
			eVitaGxmBlockCompression compression;
			if(!TryGetCompression(pFirst->GetPixelFormat(), compression))
			{
				Error("[vita-gxm-texture] Compressed cubemap format %d for "
					"'%s' is not DXT1, DXT3 or DXT5.\n",
					static_cast<int>(pFirst->GetPixelFormat()), msName.c_str());
				return false;
			}
			if(sourceMipCount == 1 && mlSizeDownScaleLevel > 0)
				Warning("[vita-gxm-texture] Compressed cubemap downscale for "
					"'%s' requires authored mipmaps and was ignored.\n",
					msName.c_str());

			cVitaGxmCompressedMipView levels[6 * 13];
			memset(levels, 0, sizeof(levels));
			for(unsigned int face = 0; face < 6; ++face)
			{
				for(unsigned int level = 0;
					level < selection.mlResidentLevelCount; ++level)
				{
					cBitmapData* pData = apBitmaps[face]->GetData(
						static_cast<int>(apImageIndices[face]),
						static_cast<int>(selection.mlSourceStartLevel + level));
					if(pData == NULL || pData->mpData == NULL ||
						pData->mlSize < 0)
					{
						Error("[vita-gxm-texture] Cubemap '%s' compressed "
							"face %u mip %u is missing.\n", msName.c_str(),
							face, level);
						return false;
					}
					cVitaGxmCompressedMipView& view =
						levels[face * selection.mlResidentLevelCount + level];
					view.mpBlocks = pData->mpData;
					view.mlByteSize = static_cast<unsigned int>(pData->mlSize);
				}
			}
			if(!mpContext->CreateCompressedTextureCube(mNativeTexture,
				selection.mlWidth, selection.mlHeight, compression, levels,
				selection.mlResidentLevelCount))
				return ReportContextFailure("CreateCompressedTextureCube");
		}
		else
		{
			eVitaGxmTextureSourceFormat sourceFormat;
			if(!TryGetSourceFormat(pFirst->GetPixelFormat(), sourceFormat))
			{
				Error("[vita-gxm-texture] Cubemap format %d for '%s' is not "
					"one of the seven supported uncompressed 8-bit formats.\n",
					static_cast<int>(pFirst->GetPixelFormat()), msName.c_str());
				return false;
			}

			unsigned int nativeWidth = selection.mlWidth;
			unsigned int nativeHeight = selection.mlHeight;
			bool softwareDownscale = false;
			const unsigned int minimumWidth = mvMinDownScaleSize.x > 0
				? static_cast<unsigned int>(mvMinDownScaleSize.x) : 1;
			const unsigned int minimumHeight = mvMinDownScaleSize.y > 0
				? static_cast<unsigned int>(mvMinDownScaleSize.y) : 1;
			if(sourceMipCount == 1 && mlSizeDownScaleLevel > 0 &&
				static_cast<unsigned int>(baseSize.x) > minimumWidth &&
				static_cast<unsigned int>(baseSize.y) > minimumHeight)
			{
				for(unsigned int level = 0;
					level < mlSizeDownScaleLevel; ++level)
				{
					nativeWidth = nativeWidth > 1 ? nativeWidth >> 1 : 1;
					nativeHeight = nativeHeight > 1 ? nativeHeight >> 1 : 1;
					if(nativeWidth <= minimumWidth ||
						nativeHeight <= minimumHeight)
						break;
				}
				softwareDownscale = nativeWidth != selection.mlWidth ||
					nativeHeight != selection.mlHeight;
			}
			if(nativeWidth != nativeHeight ||
				!IsPowerOfTwoDimension(nativeWidth))
			{
				Error("[vita-gxm-texture] Cubemap '%s' downscale produced "
					"an invalid native dimension.\n", msName.c_str());
				return false;
			}

			const unsigned int bytesPerPixel =
				VitaGxmTextureSourceBytesPerPixel(sourceFormat);
			cVitaGxmTextureMipView levels[6 * 13];
			memset(levels, 0, sizeof(levels));
			std::vector<unsigned char> resizedFaces[6];
			const unsigned int residentLevelCount = softwareDownscale
				? 1 : selection.mlResidentLevelCount;
			for(unsigned int face = 0; face < 6; ++face)
			{
				for(unsigned int level = 0; level < residentLevelCount; ++level)
				{
					const unsigned int sourceLevel = softwareDownscale
						? selection.mlSourceStartLevel
						: selection.mlSourceStartLevel + level;
					cBitmapData* pData = apBitmaps[face]->GetData(
						static_cast<int>(apImageIndices[face]),
						static_cast<int>(sourceLevel));
					const unsigned int sourceWidth = softwareDownscale
						? selection.mlWidth
						: VitaGxmTextureMipDimension(selection.mlWidth, level);
					const unsigned int sourceHeight = softwareDownscale
						? selection.mlHeight
						: VitaGxmTextureMipDimension(selection.mlHeight, level);
					const uint64_t sourcePitch64 =
						static_cast<uint64_t>(sourceWidth) * bytesPerPixel;
					const uint64_t sourceByteSize64 = sourcePitch64 * sourceHeight;
					if(pData == NULL || pData->mpData == NULL ||
						pData->mlSize < 0 || sourcePitch64 > UINT32_MAX ||
						sourceByteSize64 > static_cast<uint64_t>(pData->mlSize))
					{
						Error("[vita-gxm-texture] Cubemap '%s' face %u mip %u "
							"is missing or undersized.\n", msName.c_str(), face,
							level);
						return false;
					}

					cVitaGxmTextureMipView& view =
						levels[face * residentLevelCount + level];
					if(!softwareDownscale)
					{
						view.mpPixels = pData->mpData;
						view.mlByteSize = static_cast<unsigned int>(pData->mlSize);
						view.mlSourcePitch =
							static_cast<unsigned int>(sourcePitch64);
						continue;
					}

					const uint64_t resizedByteSize64 =
						static_cast<uint64_t>(nativeWidth) * nativeHeight *
						bytesPerPixel;
					if(resizedByteSize64 > UINT32_MAX)
					{
						Error("[vita-gxm-texture] Cubemap '%s' downscaled face "
							"is too large.\n", msName.c_str());
						return false;
					}
					resizedFaces[face].resize(
						static_cast<size_t>(resizedByteSize64));
					for(unsigned int y = 0; y < nativeHeight; ++y)
					{
						const unsigned int sourceY =
							y * sourceHeight / nativeHeight;
						for(unsigned int x = 0; x < nativeWidth; ++x)
						{
							const unsigned int sourceX =
								x * sourceWidth / nativeWidth;
							memcpy(&resizedFaces[face][
								(y * nativeWidth + x) * bytesPerPixel],
								pData->mpData +
								(sourceY * sourceWidth + sourceX) * bytesPerPixel,
								bytesPerPixel);
						}
					}
					view.mpPixels = &resizedFaces[face][0];
					view.mlByteSize = static_cast<unsigned int>(
						resizedByteSize64);
					view.mlSourcePitch = nativeWidth * bytesPerPixel;
				}
			}
			selection.mlWidth = nativeWidth;
			selection.mlHeight = nativeHeight;
			selection.mlResidentLevelCount = residentLevelCount;
			if(!mpContext->CreateTextureCube(mNativeTexture,
				selection.mlWidth, selection.mlHeight, sourceFormat, levels,
				selection.mlResidentLevelCount))
				return ReportContextFailure("CreateTextureCube");
		}

		if(!ApplySamplerState())
		{
			if(!mpContext->RetireTexture2D(mNativeTexture))
				ReportContextFailure("RetireTexture2D after cube sampler failure");
			return false;
		}

		mvSize = cVector3l(static_cast<int>(selection.mlWidth),
			static_cast<int>(selection.mlHeight), 1);
		mPixelFormat = pFirst->GetPixelFormat();
		mbIsCompressed = pFirst->IsCompressed();
		mlMemorySize = static_cast<int>(mNativeTexture.GetStorageByteSize());
		mbUseMipMaps = selection.mlResidentLevelCount > 1;
		mbCreated = true;
		if(requestedMipMaps && !mbUseMipMaps)
			Warning("[vita-gxm-texture] Cubemap '%s' has no usable "
				"authored mip chain; mipmapping is disabled.\n", msName.c_str());
		return true;
	}

	//-----------------------------------------------------------------------

	bool cTextureVitaGxm::ReplaceFromBitmap(cBitmap* apBitmap)
	{
		if(apBitmap == NULL)
		{
			Error("[vita-gxm-texture] Null replacement bitmap supplied for "
				"'%s'.\n", msName.c_str());
			return false;
		}
		if(mUsage != eTextureUsage_Normal ||
			(mType != eTextureType_2D && mType != eTextureType_Rect) ||
			!mbCreated || !mNativeTexture.IsValid() ||
			!mvAnimationFrames.empty())
		{
			Error("[vita-gxm-texture] Bitmap replacement for '%s' requires "
				"one live, non-animated normal 2D texture.\n", msName.c_str());
			return false;
		}
		if(mpContext == NULL || mpContext->IsFrameActive())
		{
			Error("[vita-gxm-texture] Bitmap replacement for '%s' must run "
				"between native GXM frames.\n", msName.c_str());
			return false;
		}

		// Build the replacement completely before touching the live handle. If
		// upload or sampler setup fails, the currently visible atlas is unchanged.
		cTextureVitaGxm replacement(msName, GetFullPath(), mType, mUsage,
			mpVitaGraphics);
		replacement.mbUseMipMaps = mbUseMipMaps;
		replacement.mlSizeDownScaleLevel = mlSizeDownScaleLevel;
		replacement.mvMinDownScaleSize = mvMinDownScaleSize;
		replacement.mFilter = mFilter;
		replacement.mWrapS = mWrapS;
		replacement.mWrapT = mWrapT;
		replacement.mWrapR = mWrapR;
		replacement.mfAnisotropyDegree = mfAnisotropyDegree;
		replacement.mCompareMode = mCompareMode;
		replacement.mCompareFunc = mCompareFunc;
		if(!replacement.CreateFromBitmap(apBitmap)) return false;
		if(replacement.mvSize != mvSize ||
			replacement.mPixelFormat != mPixelFormat ||
			replacement.mbIsCompressed != mbIsCompressed ||
			replacement.mbUseMipMaps != mbUseMipMaps ||
			replacement.mlMemorySize != mlMemorySize ||
			replacement.mNativeTexture.GetWidth() !=
				mNativeTexture.GetWidth() ||
			replacement.mNativeTexture.GetHeight() !=
				mNativeTexture.GetHeight() ||
			replacement.mNativeTexture.GetPitch() !=
				mNativeTexture.GetPitch() ||
			replacement.mNativeTexture.GetMipCount() !=
				mNativeTexture.GetMipCount() ||
			replacement.mNativeTexture.GetStorageByteSize() !=
				mNativeTexture.GetStorageByteSize())
		{
			Error("[vita-gxm-texture] Bitmap replacement for '%s' changed "
				"the immutable native layout.\n", msName.c_str());
			return false;
		}
		if(!mpContext->ExchangeTexture2DStorage(mNativeTexture,
			replacement.mNativeTexture))
			return ReportContextFailure("ExchangeTexture2DStorage");

		// replacement now owns the previous allocation. Its destructor retires
		// that storage after this method returns, while no scene is active.
		return true;
	}

	//-----------------------------------------------------------------------

	bool cTextureVitaGxm::CreateFromBitmap(cBitmap* apBitmap)
	{
		if(mNativeTexture.NeedsRetirement() || mbCreated)
			return ReplaceFromBitmap(apBitmap);
		if(!ValidateCreateRequest("CreateFromBitmap")) return false;
		if(mUsage == eTextureUsage_RenderTarget)
		{
			Error("[vita-gxm-texture] Bitmap creation is invalid for render "
				"target '%s'; use CreateFromRawData.\n", msName.c_str());
			return false;
		}
		if(apBitmap == NULL)
		{
			Error("[vita-gxm-texture] Null bitmap supplied for '%s'.\n",
				msName.c_str());
			return false;
		}
		if(mType == eTextureType_CubeMap)
		{
			if(apBitmap->GetNumOfImages() < 6)
			{
				Error("[vita-gxm-texture] Cubemap '%s' requires six "
					"images in its bitmap; got %d.\n", msName.c_str(),
					apBitmap->GetNumOfImages());
				return false;
			}
			cBitmap* faces[6] = {
				apBitmap, apBitmap, apBitmap,
				apBitmap, apBitmap, apBitmap
			};
			const unsigned int imageIndices[6] = { 0, 1, 2, 3, 4, 5 };
			return CreateCubeNativeFromBitmaps(faces, imageIndices);
		}
		if(mType != eTextureType_2D && mType != eTextureType_Rect)
		{
			Error("[vita-gxm-texture] CreateFromBitmap for '%s' requires "
				"a 2D, rectangle or cubemap texture.\n", msName.c_str());
			return false;
		}
		if(apBitmap->GetNumOfImages() != 1 ||
			apBitmap->GetNumOfMipMaps() < 1)
		{
			Error("[vita-gxm-texture] Bitmap for '%s' must contain "
				"exactly one image and at least one base level; got %d "
				"images and %d levels.\n", msName.c_str(),
				apBitmap->GetNumOfImages(), apBitmap->GetNumOfMipMaps());
			return false;
		}
		const cVector3l& size = apBitmap->GetSize();
		if(size.x <= 0 || size.y <= 0 || size.z != 1)
		{
			Error("[vita-gxm-texture] Bitmap for '%s' has invalid "
				"2D dimensions %dx%dx%d.\n", msName.c_str(),
				size.x, size.y, size.z);
			return false;
		}
		cVitaGxmMipSelection selection;
		if(!VitaGxmTrySelectAuthoredMipLevels(
			static_cast<unsigned int>(size.x),
			static_cast<unsigned int>(size.y),
			static_cast<unsigned int>(apBitmap->GetNumOfMipMaps()),
			mlSizeDownScaleLevel, mbUseMipMaps, selection))
		{
			Error("[vita-gxm-texture] Bitmap for '%s' has an invalid "
				"dimension or authored mip count.\n", msName.c_str());
			return false;
		}
		if(apBitmap->IsCompressed())
		{
			eVitaGxmBlockCompression compression;
			if(!TryGetCompression(apBitmap->GetPixelFormat(), compression))
			{
				Error("[vita-gxm-texture] Compressed bitmap format %d for "
					"'%s' is not DXT1, DXT3 or DXT5.\n",
					static_cast<int>(apBitmap->GetPixelFormat()),
					msName.c_str());
				return false;
			}

			cVitaGxmCompressedMipView levels[13];
			memset(levels, 0, sizeof(levels));
			for(unsigned int level = 0;
				level < selection.mlResidentLevelCount; ++level)
			{
				cBitmapData* pData = apBitmap->GetData(0,
					static_cast<int>(selection.mlSourceStartLevel + level));
				if(pData == NULL || pData->mpData == NULL || pData->mlSize < 0)
				{
					Error("[vita-gxm-texture] Compressed mip %u for '%s' "
						"is missing.\n", level, msName.c_str());
					return false;
				}
				levels[level].mpBlocks = pData->mpData;
				levels[level].mlByteSize =
					static_cast<unsigned int>(pData->mlSize);
			}
			const bool requestedMipMaps = mbUseMipMaps;
			const bool created = CreateCompressedNative(selection.mlWidth,
				selection.mlHeight, apBitmap->GetPixelFormat(), compression,
				levels, selection.mlResidentLevelCount);
			if(created && requestedMipMaps &&
				selection.mlResidentLevelCount == 1)
			{
				Warning("[vita-gxm-texture] Compressed texture '%s' has no "
					"usable authored mip chain; mipmapping is disabled.\n",
					msName.c_str());
			}
			return created;
		}

		eVitaGxmTextureSourceFormat sourceFormat;
		if(!TryGetSourceFormat(apBitmap->GetPixelFormat(), sourceFormat))
		{
			Error("[vita-gxm-texture] Bitmap format %d for '%s' is "
				"not one of the seven supported uncompressed 8-bit "
				"formats.\n", static_cast<int>(apBitmap->GetPixelFormat()),
				msName.c_str());
			return false;
		}
		// Authored uncompressed DDS levels can still satisfy the fixed Vita
		// quality reduction, even though this bounded slice stores only the
		// selected base level. Base-only images use the Vita port's established
		// nearest-neighbour downscale and never shrink below the configured floor.
		unsigned int sourceWidth = selection.mlWidth;
		unsigned int sourceHeight = selection.mlHeight;
		cBitmapData* pBaseLevel = apBitmap->GetData(0,
			static_cast<int>(selection.mlSourceStartLevel));
		std::vector<unsigned char> resizedPixels;
		const unsigned int bytesPerPixel =
			VitaGxmTextureSourceBytesPerPixel(sourceFormat);
		if(apBitmap->GetNumOfMipMaps() == 1 &&
			mlSizeDownScaleLevel > 0 &&
			size.x > mvMinDownScaleSize.x &&
			size.y > mvMinDownScaleSize.y)
		{
			sourceWidth = static_cast<unsigned int>(size.x);
			sourceHeight = static_cast<unsigned int>(size.y);
			for(unsigned int level = 0;
				level < mlSizeDownScaleLevel; ++level)
			{
				sourceWidth = sourceWidth > 1 ? sourceWidth >> 1 : 1;
				sourceHeight = sourceHeight > 1 ? sourceHeight >> 1 : 1;
				if(sourceWidth <=
						static_cast<unsigned int>(mvMinDownScaleSize.x) ||
					sourceHeight <=
						static_cast<unsigned int>(mvMinDownScaleSize.y))
					break;
			}
		}
		const uint64_t originalPitch = static_cast<uint64_t>(
			selection.mlWidth) * bytesPerPixel;
		const uint64_t originalSize = originalPitch * selection.mlHeight;
		if(pBaseLevel == NULL || pBaseLevel->mpData == NULL ||
			pBaseLevel->mlSize < 0 ||
			static_cast<uint64_t>(pBaseLevel->mlSize) < originalSize ||
			originalPitch > UINT32_MAX)
		{
			Error("[vita-gxm-texture] Bitmap source level for '%s' is "
				"missing or smaller than its tightly packed image.\n",
				msName.c_str());
			return false;
		}
		const unsigned char* pPixels = pBaseLevel->mpData;
		if(sourceWidth != selection.mlWidth ||
			sourceHeight != selection.mlHeight)
		{
			const uint64_t resizedSize = static_cast<uint64_t>(sourceWidth) *
				sourceHeight * bytesPerPixel;
			if(resizedSize > UINT32_MAX)
			{
				Error("[vita-gxm-texture] Downscaled bitmap '%s' is too "
					"large.\n", msName.c_str());
				return false;
			}
			resizedPixels.resize(static_cast<size_t>(resizedSize));
			for(unsigned int y = 0; y < sourceHeight; ++y)
			{
				const unsigned int sourceY =
					y * selection.mlHeight / sourceHeight;
				for(unsigned int x = 0; x < sourceWidth; ++x)
				{
					const unsigned int sourceX =
						x * selection.mlWidth / sourceWidth;
					memcpy(&resizedPixels[(y * sourceWidth + x) *
						bytesPerPixel], pBaseLevel->mpData +
						(sourceY * selection.mlWidth + sourceX) *
						bytesPerPixel, bytesPerPixel);
				}
			}
			pPixels = &resizedPixels[0];
		}
		const uint64_t sourcePitch =
			static_cast<uint64_t>(sourceWidth) * bytesPerPixel;

		return CreateNative(sourceWidth, sourceHeight,
			apBitmap->GetPixelFormat(), sourceFormat, pPixels,
			static_cast<unsigned int>(sourcePitch));
	}

	bool cTextureVitaGxm::CreateFromRawData(const cVector3l& avSize,
		ePixelFormat aPixelFormat, unsigned char* apData)
	{
		if(!ValidateCreateRequest("CreateFromRawData")) return false;
		if(mType != eTextureType_2D && mType != eTextureType_Rect)
		{
			Error("[vita-gxm-texture] Raw creation for '%s' requires a 2D "
				"or rectangle texture.\n", msName.c_str());
			return false;
		}
		if(avSize.x <= 0 || avSize.y <= 0 || avSize.z < 0 ||
			avSize.z > 1)
		{
			Error("[vita-gxm-texture] Raw texture '%s' has invalid "
				"2D dimensions %dx%dx%d.\n", msName.c_str(),
				avSize.x, avSize.y, avSize.z);
			return false;
		}
		if(mUsage == eTextureUsage_RenderTarget &&
			aPixelFormat != ePixelFormat_RGBA)
		{
			Error("[vita-gxm-texture] Render target '%s' requires RGBA8 "
				"storage; format %d is unsupported.\n", msName.c_str(),
				static_cast<int>(aPixelFormat));
			return false;
		}
		eVitaGxmTextureSourceFormat sourceFormat;
		if(!TryGetSourceFormat(aPixelFormat, sourceFormat))
		{
			Error("[vita-gxm-texture] Raw format %d for '%s' is not "
				"one of the seven supported uncompressed 8-bit formats.\n",
				static_cast<int>(aPixelFormat), msName.c_str());
			return false;
		}
		return CreateNative(static_cast<unsigned int>(avSize.x),
			static_cast<unsigned int>(avSize.y), aPixelFormat,
			sourceFormat, apData, 0);
	}

	bool cTextureVitaGxm::CreateAnimFromBitmapVec(
		std::vector<cBitmap*>* apBitmaps)
	{
		if(!ValidateCreateRequest("CreateAnimFromBitmapVec")) return false;
		if(mUsage != eTextureUsage_Normal ||
			(mType != eTextureType_2D && mType != eTextureType_Rect &&
			 mType != eTextureType_CubeMap))
		{
			Error("[vita-gxm-texture] Animated texture '%s' requires a "
				"normal 2D, rectangle or cubemap resource.\n", msName.c_str());
			return false;
		}
		if(apBitmaps == NULL || apBitmaps->empty() ||
			apBitmaps->size() > kMaximumAnimatedTextureFrames ||
			(*apBitmaps)[0] == NULL)
		{
			Error("[vita-gxm-texture] Animated texture '%s' requires one "
				"to %u bitmap frames.\n", msName.c_str(),
				static_cast<unsigned int>(kMaximumAnimatedTextureFrames));
			return false;
		}

		cBitmap* pFirst = (*apBitmaps)[0];
		const cVector3l firstSize = pFirst->GetSize();
		const ePixelFormat firstFormat = pFirst->GetPixelFormat();
		for(size_t i = 0; i < apBitmaps->size(); ++i)
		{
			cBitmap* pBitmap = (*apBitmaps)[i];
			const bool imageLayoutMatches = pBitmap != NULL &&
				pBitmap->GetSize() == firstSize &&
				pBitmap->GetPixelFormat() == firstFormat &&
				pBitmap->IsCompressed() == pFirst->IsCompressed() &&
				pBitmap->GetNumOfMipMaps() >= 1 &&
				(mType == eTextureType_CubeMap
					? pBitmap->GetNumOfImages() >= 6
					: pBitmap->GetNumOfImages() == 1);
			if(!imageLayoutMatches)
			{
				Error("[vita-gxm-texture] Animated texture '%s' frame %u "
					"is null or has incompatible dimensions, format, images "
					"or mip data.\n", msName.c_str(),
					static_cast<unsigned int>(i));
				return false;
			}
		}

		const bool requestedMipMaps = mbUseMipMaps;
		const unsigned int downScaleLevel = mlSizeDownScaleLevel;
		const cVector3l minimumDownScaleSize = mvMinDownScaleSize;
		const eTextureFilter requestedFilter = mFilter;
		const eTextureWrap requestedWrapS = mWrapS;
		const eTextureWrap requestedWrapT = mWrapT;
		const eTextureWrap requestedWrapR = mWrapR;
		const float requestedAnisotropy = mfAnisotropyDegree;
		const eTextureCompareMode requestedCompareMode = mCompareMode;
		const eTextureCompareFunc requestedCompareFunc = mCompareFunc;
		mvAnimationFrames.reserve(apBitmaps->size() - 1);

		if(!CreateFromBitmap(pFirst)) return false;
		const cVector3l nativeSize = mvSize;
		const ePixelFormat nativeFormat = mPixelFormat;
		const bool nativeCompressed = mbIsCompressed;
		const bool nativeMipMaps = mbUseMipMaps;
		const unsigned int nativeMipCount = mNativeTexture.GetMipCount();
		uint64_t totalMemory = static_cast<unsigned int>(mlMemorySize);

		for(size_t i = 1; i < apBitmaps->size(); ++i)
		{
			cTextureVitaGxm* pFrame = hplNew(cTextureVitaGxm,
				(msName, GetFullPath(), mType, mUsage, mpVitaGraphics));
			if(pFrame == NULL)
			{
				Error("[vita-gxm-texture] Animated texture '%s' could not "
					"allocate frame %u metadata.\n", msName.c_str(),
					static_cast<unsigned int>(i));
				DestroyAnimationFrames();
				return false;
			}
			// Configure every immutable frame before its native allocation so
			// descriptor state and fixed Vita quality reduction stay identical.
			pFrame->mbUseMipMaps = requestedMipMaps;
			pFrame->mlSizeDownScaleLevel = downScaleLevel;
			pFrame->mvMinDownScaleSize = minimumDownScaleSize;
			pFrame->mFilter = requestedFilter;
			pFrame->mWrapS = requestedWrapS;
			pFrame->mWrapT = requestedWrapT;
			pFrame->mWrapR = requestedWrapR;
			pFrame->mfAnisotropyDegree = requestedAnisotropy;
			pFrame->mCompareMode = requestedCompareMode;
			pFrame->mCompareFunc = requestedCompareFunc;

			if(!pFrame->CreateFromBitmap((*apBitmaps)[i]) ||
				pFrame->mvSize != nativeSize ||
				pFrame->mPixelFormat != nativeFormat ||
				pFrame->mbIsCompressed != nativeCompressed ||
				pFrame->mbUseMipMaps != nativeMipMaps ||
				pFrame->mNativeTexture.GetMipCount() != nativeMipCount)
			{
				Error("[vita-gxm-texture] Animated texture '%s' frame %u "
					"did not produce the first frame's native layout.\n",
					msName.c_str(), static_cast<unsigned int>(i));
				hplDelete(pFrame);
				DestroyAnimationFrames();
				return false;
			}

			totalMemory += static_cast<unsigned int>(pFrame->mlMemorySize);
			if(totalMemory > static_cast<uint64_t>(INT_MAX))
			{
				Error("[vita-gxm-texture] Animated texture '%s' exceeds "
					"the engine memory-accounting range.\n", msName.c_str());
				hplDelete(pFrame);
				DestroyAnimationFrames();
				return false;
			}
			mvAnimationFrames.push_back(pFrame);
		}

		mlMemorySize = static_cast<int>(totalMemory);
		mAnimationState = cVitaGxmTextureAnimationState();
		return true;
	}

	bool cTextureVitaGxm::CreateCubeFromBitmapVec(
		std::vector<cBitmap*>* apBitmaps)
	{
		if(!ValidateCreateRequest("CreateCubeFromBitmapVec")) return false;
		if(mType != eTextureType_CubeMap || apBitmaps == NULL ||
			apBitmaps->size() < 6)
		{
			Error("[vita-gxm-texture] CreateCubeFromBitmapVec for '%s' "
				"requires a cubemap texture and six bitmaps.\n",
				msName.c_str());
			return false;
		}
		cBitmap* faces[6];
		for(unsigned int face = 0; face < 6; ++face)
			faces[face] = (*apBitmaps)[face];
		const unsigned int imageIndices[6] = { 0, 0, 0, 0, 0, 0 };
		return CreateCubeNativeFromBitmaps(faces, imageIndices);
	}

	void cTextureVitaGxm::SetRawData(int alLevel,
		const cVector3l& avOffset, const cVector3l& avSize,
		ePixelFormat aPixelFormat, void* apData)
	{
		(void)alLevel;
		(void)avOffset;
		(void)avSize;
		(void)aPixelFormat;
		(void)apData;
		Error("[vita-gxm-texture] Subresource updates are not "
			"implemented for '%s' in phase 1.\n", msName.c_str());
	}

	//-----------------------------------------------------------------------

	void cTextureVitaGxm::SetFilter(eTextureFilter aFilter)
	{
		if(aFilter < eTextureFilter_Nearest ||
			aFilter >= eTextureFilter_LastEnum)
		{
			Error("[vita-gxm-texture] Invalid texture filter %d for "
				"'%s'.\n", static_cast<int>(aFilter), msName.c_str());
			return;
		}
		if(mFilter == aFilter) return;
		if(!ApplyFilter(aFilter)) return;
		mFilter = aFilter;
		for(size_t i = 0; i < mvAnimationFrames.size(); ++i)
			mvAnimationFrames[i]->mFilter = aFilter;
		if(aFilter == eTextureFilter_Trilinear && mbCreated &&
			mNativeTexture.GetMipCount() <= 1 &&
			!mbWarnedTrilinearNoMipMaps)
		{
			Warning("[vita-gxm-texture] Trilinear filtering for '%s' "
				"uses linear minification/magnification because this "
				"texture has no resident mip chain.\n", msName.c_str());
			mbWarnedTrilinearNoMipMaps = true;
		}
	}

	void cTextureVitaGxm::SetAnisotropyDegree(float afDegree)
	{
		if(afDegree != 1.0f)
		{
			Error("[vita-gxm-texture] Anisotropy %.3f rejected for "
				"'%s'; phase 1 supports exactly 1.0.\n", afDegree,
				msName.c_str());
			return;
		}
		mfAnisotropyDegree = 1.0f;
		for(size_t i = 0; i < mvAnimationFrames.size(); ++i)
			mvAnimationFrames[i]->mfAnisotropyDegree = 1.0f;
	}

	void cTextureVitaGxm::SetWrapS(eTextureWrap aMode)
	{
		if(mWrapS == aMode) return;
		if(!ApplyAddressModes(aMode, mWrapT)) return;
		mWrapS = aMode;
		for(size_t i = 0; i < mvAnimationFrames.size(); ++i)
			mvAnimationFrames[i]->mWrapS = aMode;
	}

	void cTextureVitaGxm::SetWrapT(eTextureWrap aMode)
	{
		if(mWrapT == aMode) return;
		if(!ApplyAddressModes(mWrapS, aMode)) return;
		mWrapT = aMode;
		for(size_t i = 0; i < mvAnimationFrames.size(); ++i)
			mvAnimationFrames[i]->mWrapT = aMode;
	}

	void cTextureVitaGxm::SetWrapR(eTextureWrap aMode)
	{
		SceGxmTextureAddrMode ignoredMode;
		if(!TryGetAddressMode(aMode, ignoredMode))
		{
			Error("[vita-gxm-texture] Unsupported R address mode %d "
				"for '%s'; ClampToBorder is unavailable in phase 1.\n",
				static_cast<int>(aMode), msName.c_str());
			return;
		}
		mWrapR = aMode;
		for(size_t i = 0; i < mvAnimationFrames.size(); ++i)
			mvAnimationFrames[i]->mWrapR = aMode;
	}

	void cTextureVitaGxm::SetWrapSTR(eTextureWrap aMode)
	{
		if(mWrapS == aMode && mWrapT == aMode && mWrapR == aMode)
			return;
		if(!ApplyAddressModes(aMode, aMode)) return;
		mWrapS = mWrapT = mWrapR = aMode;
		for(size_t i = 0; i < mvAnimationFrames.size(); ++i)
			mvAnimationFrames[i]->mWrapS =
				mvAnimationFrames[i]->mWrapT =
				mvAnimationFrames[i]->mWrapR = aMode;
	}

	void cTextureVitaGxm::SetCompareMode(eTextureCompareMode aMode)
	{
		if(aMode != eTextureCompareMode_None)
		{
			Error("[vita-gxm-texture] Comparison mode %d rejected for "
				"'%s'; phase 1 supports only None.\n",
				static_cast<int>(aMode), msName.c_str());
			return;
		}
		mCompareMode = eTextureCompareMode_None;
		for(size_t i = 0; i < mvAnimationFrames.size(); ++i)
			mvAnimationFrames[i]->mCompareMode = eTextureCompareMode_None;
	}

	void cTextureVitaGxm::SetCompareFunc(eTextureCompareFunc aFunc)
	{
		if(aFunc != eTextureCompareFunc_LessOrEqual)
		{
			Error("[vita-gxm-texture] Comparison function %d rejected "
				"for '%s'; comparison sampling is unavailable in phase 1.\n",
				static_cast<int>(aFunc), msName.c_str());
			return;
		}
		mCompareFunc = eTextureCompareFunc_LessOrEqual;
		for(size_t i = 0; i < mvAnimationFrames.size(); ++i)
			mvAnimationFrames[i]->mCompareFunc =
				eTextureCompareFunc_LessOrEqual;
	}

	void cTextureVitaGxm::AutoGenerateMipmaps()
	{
		if(!mbUseMipMaps) return;
		if(mNativeTexture.GetMipCount() > 1) return;
		Error("[vita-gxm-texture] Runtime mipmap generation is not "
			"implemented for '%s'.\n", msName.c_str());
	}

	//-----------------------------------------------------------------------

	void cTextureVitaGxm::Update(float afTimeStep)
	{
		VitaGxmUpdateTextureAnimation(mAnimationState,
			GetAnimationFrameCount(), mfFrameTime, mAnimMode, afTimeStep);
	}

	bool cTextureVitaGxm::HasAnimation()
	{
		return GetAnimationFrameCount() > 1;
	}

	void cTextureVitaGxm::NextFrame()
	{
		VitaGxmNextTextureAnimationFrame(mAnimationState,
			GetAnimationFrameCount(), mAnimMode);
	}

	void cTextureVitaGxm::PrevFrame()
	{
		VitaGxmPrevTextureAnimationFrame(mAnimationState,
			GetAnimationFrameCount(), mAnimMode);
	}

	float cTextureVitaGxm::GetT()
	{
		return VitaGxmTextureAnimationFraction(mAnimationState);
	}

	float cTextureVitaGxm::GetTimeCount()
	{
		return mAnimationState.mfTimeCount;
	}

	void cTextureVitaGxm::SetTimeCount(float afTime)
	{
		VitaGxmSetTextureAnimationTime(mAnimationState,
			GetAnimationFrameCount(), afTime);
	}

	int cTextureVitaGxm::GetCurrentLowlevelHandle()
	{
		if(!mbWarnedLegacyHandle)
		{
			Warning("[vita-gxm-texture] Texture '%s' requested an "
				"OpenGL-style integer handle; native GXM textures must use "
				"GetNativeTextureForPreview. Returning 0.\n",
				msName.c_str());
			mbWarnedLegacyHandle = true;
		}
		return 0;
	}

	//-----------------------------------------------------------------------

	bool cTextureVitaGxm::IsValidForPreview() const
	{
		const cVitaGxmTexture2D* pTexture = GetCurrentNativeTexture();
		return pTexture != NULL && pTexture->IsValid();
	}

	const cVitaGxmTexture2D*
	cTextureVitaGxm::GetNativeTextureForPreview() const
	{
		const cVitaGxmTexture2D* pTexture = GetCurrentNativeTexture();
		return pTexture != NULL && pTexture->IsValid() ? pTexture : NULL;
	}

	cVitaGxmTexture2D* cTextureVitaGxm::GetNativeTextureForTransfer()
	{
		cVitaGxmTexture2D* pTexture = GetCurrentNativeTexture();
		return pTexture != NULL && pTexture->IsValid() ? pTexture : NULL;
	}

#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
	bool cTextureVitaGxm::RequestDedicatedCdramForDiagnostics()
	{
		if(msName != "VitaForwardSceneColor" || mbCreated ||
			mNativeTexture.NeedsRetirement() ||
			mUsage != eTextureUsage_RenderTarget ||
			(mType != eTextureType_2D && mType != eTextureType_Rect))
		{
			Error("[vita-gxm-cdram] Texture '%s' rejected a dedicated CDRAM "
				"request; only the uncreated VitaForwardSceneColor 2D render "
				"target is eligible.\n",
				msName.c_str());
			return false;
		}
		mRequestedMemoryDomain = eVitaGxmMemoryDomain_DedicatedCdram;
		return true;
	}
#endif
}

#endif // HPL2_VITA
