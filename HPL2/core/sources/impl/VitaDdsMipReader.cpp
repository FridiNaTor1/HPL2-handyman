/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "impl/VitaDdsMipReader.h"

#include "graphics/Bitmap.h"
#include "graphics/GraphicsTypes.h"
#include "system/LowLevelSystem.h"
#include "system/Platform.h"
#include "system/String.h"

#include <cstdio>
#include <limits>
#include <new>
#include <sys/stat.h>

#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif

namespace hpl {

#if defined(HPL2_VITA_DDS_TEST_OPEN_PROBE)
	void VitaDdsTestRecordSourceOpen(const tWString& asPath);
	void VitaDdsTestRecordCacheOpen(const tWString& asPath, bool abOpened);
#endif

	namespace {

		bool TryOpenAndInspect(const tWString& asPath, FILE*& apFile,
			cVitaDdsFileInfo& aInfo)
		{
#if defined(HPL2_VITA_DDS_TEST_OPEN_PROBE)
			VitaDdsTestRecordSourceOpen(asPath);
#endif
			apFile = cPlatform::OpenFile(asPath, _W("rb"));
			if(apFile == NULL) return false;

			unsigned char header[kVitaDdsLegacyHeaderByteSize];
			if(fread(header, 1, sizeof(header), apFile) != sizeof(header) ||
				fseek(apFile, 0, SEEK_END) != 0)
			{
				fclose(apFile);
				apFile = NULL;
				return false;
			}
			const long fileByteSize = ftell(apFile);
			if(fileByteSize < 0 ||
				!VitaDdsTryInspectLegacy2DBlockFile(header, sizeof(header),
					static_cast<uint64_t>(fileByteSize), aInfo))
			{
				fclose(apFile);
				apFile = NULL;
				return false;
			}
			return true;
		}

		ePixelFormat PixelFormatForDdsBlockFormat(
			eVitaDdsBlockFormat aFormat)
		{
			switch(aFormat)
			{
			case eVitaDdsBlockFormat_BC1: return ePixelFormat_DXT1;
			case eVitaDdsBlockFormat_BC2: return ePixelFormat_DXT3;
			case eVitaDdsBlockFormat_BC3: return ePixelFormat_DXT5;
			default: return ePixelFormat_Unknown;
			}
		}

		bool SeekToSlice(FILE* apFile, const cVitaDdsMipSlice& aSlice)
		{
			return apFile != NULL &&
				aSlice.mlFileOffset <= static_cast<uint64_t>(
					std::numeric_limits<long>::max()) &&
				fseek(apFile, static_cast<long>(aSlice.mlFileOffset),
					SEEK_SET) == 0;
		}

		uint64_t PackFileDate(const cDate& aDate)
		{
			uint64_t value = aDate.year > 0
				? static_cast<uint64_t>(aDate.year) : 0;
			value = value * 13u + static_cast<uint64_t>(aDate.month + 1);
			value = value * 32u + static_cast<uint64_t>(aDate.month_day);
			value = value * 24u + static_cast<uint64_t>(aDate.hours);
			value = value * 60u + static_cast<uint64_t>(aDate.minutes);
			value = value * 60u + static_cast<uint64_t>(aDate.seconds);
			return value;
		}

		bool TryStatFileByteSize(const tWString& asPath,
			uint64_t& alFileByteSize)
		{
#if defined(_WIN32)
			struct _stat64 info;
			if(_wstat64(asPath.c_str(), &info) != 0 || info.st_size < 0 ||
				(info.st_mode & _S_IFREG) == 0)
				return false;
#else
			struct stat info;
			if(stat(cString::To8Char(asPath).c_str(), &info) != 0 ||
				info.st_size < 0 || !S_ISREG(info.st_mode))
				return false;
#endif
			alFileByteSize = static_cast<uint64_t>(info.st_size);
			return true;
		}

		bool TrySourceStatIdentity(const tWString& asPath,
			cVitaDdsSourceIdentity& aIdentity)
		{
			uint64_t fileByteSize = 0;
			if(!TryStatFileByteSize(asPath, fileByteSize)) return false;
			tWString canonicalPath = cPlatform::GetFullFilePath(asPath);
			if(canonicalPath.empty()) canonicalPath = asPath;
			const tString normalizedPath = cString::ReplaceCharTo(
				cString::To8Char(canonicalPath), "\\", "/");
			const cVitaDdsSourceIdentity identity = VitaDdsMakeSourceIdentity(
				normalizedPath.c_str(), fileByteSize,
				PackFileDate(cPlatform::FileModifiedDate(asPath)));
			if(identity.mlPathHash == 0) return false;
			aIdentity = identity;
			return true;
		}

		bool TrySourceIdentity(const tWString& asPath,
			const cVitaDdsFileInfo& aInfo, cVitaDdsSourceIdentity& aIdentity)
		{
			cVitaDdsSourceIdentity identity;
			if(!TrySourceStatIdentity(asPath, identity) ||
				identity.mlFileByteSize != aInfo.mlFileByteSize)
				return false;
			aIdentity = identity;
			return true;
		}

		tString CacheKeyHex(uint64_t alKey)
		{
			static const char* kHex = "0123456789abcdef";
			tString result(16, '0');
			for(int index = 15; index >= 0; --index)
			{
				result[static_cast<size_t>(index)] = kHex[alKey & 0x0fu];
				alKey >>= 4;
			}
			return result;
		}

		tWString CachePathForIdentity(const cVitaDdsSourceIdentity& aIdentity,
			uint32_t alDownscaleLevel)
		{
			return _W("ux0:data/Amnesia/cache/textures-v1/") +
				cString::To16Char(CacheKeyHex(VitaDdsCacheKey(aIdentity,
					alDownscaleLevel)) + ".dds");
		}

		bool FlushAndSync(FILE* apFile)
		{
			if(apFile == NULL || fflush(apFile) != 0) return false;
#if defined(_WIN32)
			return _commit(_fileno(apFile)) == 0;
#else
			return fsync(fileno(apFile)) == 0;
#endif
		}

		bool EnsureTextureCacheDirectories()
		{
			static const wchar_t* kDirectories[] =
			{
				L"ux0:data/",
				L"ux0:data/Amnesia/",
				L"ux0:data/Amnesia/cache/",
				L"ux0:data/Amnesia/cache/textures-v1/"
			};
			for(size_t i = 0; i < sizeof(kDirectories) /
				sizeof(kDirectories[0]); ++i)
			{
				const tWString path(kDirectories[i]);
				if(!cPlatform::FolderExists(path) &&
					!cPlatform::CreateFolder(path))
					return false;
			}
			return true;
		}

		bool IsCustomStoryTexture(const tWString& asPath)
		{
			const tString path = cString::ToLowerCase(cString::ReplaceCharTo(
				cString::To8Char(asPath), "\\", "/"));
			return path.find("/custom_stories/") != tString::npos ||
				path.find("/customstories/") != tString::npos ||
				path.find("custom_stories/") == 0 ||
				path.find("customstories/") == 0;
		}

		bool WriteCacheFromSelectedPayload(const tWString& asTemporaryPath,
			const cVitaDdsSourceIdentity& aIdentity,
			const cVitaDdsFileInfo& aSourceInfo,
			const cVitaDdsMipSlice& aSlice, cBitmap& aBitmap,
			uint32_t alDownscaleLevel)
		{
			const cBitmapData* pData = aBitmap.GetData(0, 0);
			if(pData == NULL || pData->mpData == NULL || pData->mlSize < 0 ||
				static_cast<uint32_t>(pData->mlSize) != aSlice.mlByteSize)
				return false;

			cVitaDdsCacheMetadata metadata;
			metadata.mlDownscaleLevel = alDownscaleLevel;
			metadata.mlSourceMipLevelCount = aSourceInfo.mlMipLevelCount;
			metadata.mlWidth = aSlice.mlWidth;
			metadata.mlHeight = aSlice.mlHeight;
			metadata.mFormat = aSlice.mFormat;
			metadata.mlPayloadHash = VitaDdsFnv1a64(pData->mpData,
				aSlice.mlByteSize);
			metadata.mSource = aIdentity;
			unsigned char envelope[kVitaDdsCacheEnvelopeByteSize];
			unsigned char ddsHeader[kVitaDdsLegacyHeaderByteSize];
			if(!VitaDdsEncodeCacheEnvelope(metadata, envelope,
				sizeof(envelope)) || !VitaDdsBuildSingleMipHeader(aSlice,
					ddsHeader, sizeof(ddsHeader)))
				return false;

			FILE* pDestination = cPlatform::OpenFile(asTemporaryPath, _W("wb"));
			if(pDestination == NULL) return false;
			bool success = fwrite(envelope, 1, sizeof(envelope), pDestination) ==
				sizeof(envelope) &&
				fwrite(ddsHeader, 1, sizeof(ddsHeader), pDestination) ==
					sizeof(ddsHeader) &&
				fwrite(pData->mpData, 1, aSlice.mlByteSize, pDestination) ==
					aSlice.mlByteSize;
			if(success && !FlushAndSync(pDestination)) success = false;
			if(fclose(pDestination) != 0) success = false;
			return success;
		}

		cBitmap* ReadSliceBitmap(FILE* apFile,
			const cVitaDdsMipSlice& aSlice, const tWString& asDisplayPath,
			bool abVerifyHash, uint64_t alExpectedHash)
		{
			if(!SeekToSlice(apFile, aSlice)) return NULL;
			cBitmap* pBitmap = NULL;
			try
			{
				pBitmap = hplNew(cBitmap, ());
				pBitmap->SetSize(cVector3l(static_cast<int>(aSlice.mlWidth),
					static_cast<int>(aSlice.mlHeight), 1));
				pBitmap->SetPixelFormat(
					PixelFormatForDdsBlockFormat(aSlice.mFormat));
				pBitmap->SetBytesPerPixel(4);
				pBitmap->SetIsCompressed(true);
				pBitmap->SetFileName(cString::GetFileNameW(asDisplayPath));

				cBitmapData* pData = pBitmap->GetData(0, 0);
				if(pData == NULL || aSlice.mlByteSize >
					static_cast<uint32_t>(std::numeric_limits<int>::max()))
				{
					hplDelete(pBitmap);
					return NULL;
				}
				pData->mpData = hplNewArray(unsigned char, aSlice.mlByteSize);
				pData->mlSize = static_cast<int>(aSlice.mlByteSize);
				if(fread(pData->mpData, 1, aSlice.mlByteSize, apFile) !=
					aSlice.mlByteSize ||
					(abVerifyHash && VitaDdsFnv1a64(pData->mpData,
						aSlice.mlByteSize) != alExpectedHash))
				{
					hplDelete(pBitmap);
					return NULL;
				}
			}
			catch(const std::bad_alloc&)
			{
				if(pBitmap != NULL) hplDelete(pBitmap);
				return NULL;
			}
			return pBitmap;
		}

		enum eCacheLoadStatus
		{
			eCacheLoadStatus_Missing,
			eCacheLoadStatus_Invalid,
			eCacheLoadStatus_Valid
		};

		cBitmap* TryLoadCacheForIdentity(const tWString& asSourcePath,
			const tWString& asCachePath,
			const cVitaDdsSourceIdentity& aIdentity,
			uint32_t alDownscaleLevel,
			cVitaDdsCacheMetadata* apMetadata,
			eCacheLoadStatus* apStatus = NULL)
		{
			if(apStatus != NULL) *apStatus = eCacheLoadStatus_Missing;
			FILE* pCache = cPlatform::OpenFile(asCachePath, _W("rb"));
#if defined(HPL2_VITA_DDS_TEST_OPEN_PROBE)
			VitaDdsTestRecordCacheOpen(asCachePath, pCache != NULL);
#endif
			if(pCache == NULL) return NULL;
			if(apStatus != NULL) *apStatus = eCacheLoadStatus_Invalid;
			unsigned char envelope[kVitaDdsCacheEnvelopeByteSize];
			unsigned char ddsHeader[kVitaDdsLegacyHeaderByteSize];
			bool valid = fread(envelope, 1, sizeof(envelope), pCache) ==
				sizeof(envelope) &&
				fread(ddsHeader, 1, sizeof(ddsHeader), pCache) ==
				sizeof(ddsHeader) && fseek(pCache, 0, SEEK_END) == 0;
			const long cacheFileByteSize = valid ? ftell(pCache) : -1;
			cVitaDdsCacheMetadata metadata;
			cVitaDdsFileInfo compactInfo;
			const uint64_t embeddedFileByteSize = cacheFileByteSize >=
				static_cast<long>(kVitaDdsCacheEnvelopeByteSize)
				? static_cast<uint64_t>(cacheFileByteSize) -
					kVitaDdsCacheEnvelopeByteSize : 0;
			valid = valid && cacheFileByteSize >= 0 &&
				VitaDdsDecodeCacheEnvelopeForSource(envelope, sizeof(envelope),
					aIdentity, alDownscaleLevel, metadata) &&
				VitaDdsTryInspectLegacy2DBlockFile(ddsHeader,
					sizeof(ddsHeader), embeddedFileByteSize, compactInfo) &&
				compactInfo.mlWidth == metadata.mlWidth &&
				compactInfo.mlHeight == metadata.mlHeight &&
				compactInfo.mlMipLevelCount == 1 &&
				compactInfo.mFormat == metadata.mFormat;
			if(!valid)
			{
				fclose(pCache);
				return NULL;
			}

			cVitaDdsMipSlice cacheSlice;
			cacheSlice.mlSourceMipLevel = 0;
			cacheSlice.mlWidth = compactInfo.mlWidth;
			cacheSlice.mlHeight = compactInfo.mlHeight;
			cacheSlice.mlByteSize = static_cast<uint32_t>(
				compactInfo.mlPayloadByteSize);
			cacheSlice.mlFileOffset = kVitaDdsCacheEnvelopeByteSize +
				kVitaDdsLegacyHeaderByteSize;
			cacheSlice.mFormat = compactInfo.mFormat;
			cBitmap* pBitmap = ReadSliceBitmap(pCache, cacheSlice,
				asSourcePath, true, metadata.mlPayloadHash);
			fclose(pCache);
			if(pBitmap != NULL)
			{
				if(apMetadata != NULL) *apMetadata = metadata;
				if(apStatus != NULL) *apStatus = eCacheLoadStatus_Valid;
			}
			return pBitmap;
		}

		cBitmap* TryLoadCache(const tWString& asSourcePath,
			const tWString& asCachePath,
			const cVitaDdsSourceIdentity& aIdentity,
			const cVitaDdsFileInfo& aSourceInfo,
			const cVitaDdsMipSlice& aExpectedSlice,
			uint32_t alDownscaleLevel)
		{
			cVitaDdsCacheMetadata metadata;
			cBitmap* pBitmap = TryLoadCacheForIdentity(asSourcePath, asCachePath,
				aIdentity, alDownscaleLevel, &metadata);
			if(pBitmap == NULL) return NULL;
			if(metadata.mlSourceMipLevelCount != aSourceInfo.mlMipLevelCount ||
				metadata.mlWidth != aExpectedSlice.mlWidth ||
				metadata.mlHeight != aExpectedSlice.mlHeight ||
				metadata.mFormat != aExpectedSlice.mFormat)
			{
				hplDelete(pBitmap);
				return NULL;
			}
			return pBitmap;
		}

		bool TryPersistSelectedMipCache(const tWString& asSourcePath,
			const tWString& asCachePath,
			const cVitaDdsSourceIdentity& aIdentity,
			const cVitaDdsFileInfo& aSourceInfo,
			const cVitaDdsMipSlice& aSlice, cBitmap& aBitmap,
			uint32_t alDownscaleLevel)
		{
			if(asSourcePath.empty() || asCachePath.empty() ||
				asSourcePath == asCachePath)
				return false;

			// The caller has already completed the cache-first lookup. Recheck only
			// immediately before promotion so first-use persistence does not reread
			// the same absent or invalid destination.
			if(!EnsureTextureCacheDirectories()) return false;

			const tWString temporaryPath = asCachePath + _W(".tmp");
			if(temporaryPath == asSourcePath) return false;
			// Recover a complete interrupted write; discard only an invalid cache
			// temporary. Texture loading is serialized by TextureManager.
			cBitmap* pTemporary = VitaDdsLoadSelectedMipCache(asSourcePath,
				temporaryPath, alDownscaleLevel, NULL);
			bool temporaryValidated = pTemporary != NULL;
			if(pTemporary != NULL)
			{
				hplDelete(pTemporary);
			}
			else
			{
				cPlatform::RemoveFile(temporaryPath);
				if(cPlatform::FileExists(temporaryPath) ||
					!WriteCacheFromSelectedPayload(temporaryPath, aIdentity,
						aSourceInfo, aSlice, aBitmap, alDownscaleLevel))
				{
					cPlatform::RemoveFile(temporaryPath);
					return false;
				}
			}

			// Re-stat the source and hash a newly written temporary exactly once
			// before publication. A recovered temporary was validated above.
			if(!temporaryValidated)
			{
				pTemporary = VitaDdsLoadSelectedMipCache(asSourcePath,
					temporaryPath, alDownscaleLevel, NULL);
				if(pTemporary == NULL)
				{
					cPlatform::RemoveFile(temporaryPath);
					return false;
				}
				hplDelete(pTemporary);
				temporaryValidated = true;
			}

			// Do not replace a matching file that appeared while the temporary was
			// being written. Invalid cache files are disposable; the source is not.
			cBitmap* pExisting = VitaDdsLoadSelectedMipCache(asSourcePath, asCachePath,
				alDownscaleLevel, NULL);
			if(pExisting != NULL)
			{
				hplDelete(pExisting);
				cPlatform::RemoveFile(temporaryPath);
				return true;
			}
			cPlatform::RemoveFile(asCachePath);
			if(cPlatform::FileExists(asCachePath) ||
				rename(cString::To8Char(temporaryPath).c_str(),
					cString::To8Char(asCachePath).c_str()) != 0)
			{
				cPlatform::RemoveFile(temporaryPath);
				pExisting = VitaDdsLoadSelectedMipCache(asSourcePath,
					asCachePath, alDownscaleLevel, NULL);
				if(pExisting == NULL) return false;
				hplDelete(pExisting);
				return true;
			}
			// rename() preserves the already-fsynced, fully validated temporary;
			// rereading the identical bytes after a successful promotion only stalls
			// synchronous Custom Story loading.
			return temporaryValidated && cPlatform::FileExists(asCachePath);
		}
	}

	bool VitaDdsInspectFile(const tWString& asPath, cVitaDdsFileInfo& aInfo)
	{
		FILE* pFile = NULL;
		cVitaDdsFileInfo info;
		if(!TryOpenAndInspect(asPath, pFile, info)) return false;
		fclose(pFile);
		aInfo = info;
		return true;
	}

	bool VitaDdsGetSourceStatIdentity(const tWString& asPath,
		cVitaDdsSourceIdentity& aIdentity)
	{
		return TrySourceStatIdentity(asPath, aIdentity);
	}

	bool VitaDdsGetSourceIdentity(const tWString& asPath,
		cVitaDdsSourceIdentity& aIdentity, cVitaDdsFileInfo* apInfo)
	{
		cVitaDdsSourceIdentity identity;
		if(!TrySourceStatIdentity(asPath, identity)) return false;
		cVitaDdsFileInfo info;
		if(apInfo != NULL && (!VitaDdsInspectFile(asPath, info) ||
			identity.mlFileByteSize != info.mlFileByteSize)) return false;
		aIdentity = identity;
		if(apInfo != NULL) *apInfo = info;
		return true;
	}

	bool VitaDdsDeriveCachePath(const tWString& asSourcePath,
		unsigned int alDownscaleLevel, tWString& asCachePath)
	{
		cVitaDdsSourceIdentity identity;
		if(!VitaDdsGetSourceStatIdentity(asSourcePath, identity))
			return false;
		asCachePath = CachePathForIdentity(identity,
			static_cast<uint32_t>(alDownscaleLevel));
		return true;
	}

	cBitmap* VitaDdsLoadSelectedMip(const tWString& asPath,
		unsigned int alDownscaleLevel, cVitaDdsFileInfo* apInfo)
	{
		FILE* pFile = NULL;
		cVitaDdsFileInfo info;
		cVitaDdsMipSlice slice;
		if(!TryOpenAndInspect(asPath, pFile, info) ||
			!VitaDdsTrySelectMip(info,
				static_cast<uint32_t>(alDownscaleLevel), slice) ||
			!SeekToSlice(pFile, slice))
		{
			if(pFile != NULL) fclose(pFile);
			return NULL;
		}

		cBitmap* pBitmap = ReadSliceBitmap(pFile, slice, asPath, false, 0);
		fclose(pFile);
		if(pBitmap == NULL) return NULL;
		if(apInfo != NULL) *apInfo = info;
		return pBitmap;
	}

	cBitmap* VitaDdsLoadSelectedMipCache(const tWString& asSourcePath,
		const tWString& asCachePath, unsigned int alDownscaleLevel,
		cVitaDdsFileInfo* apSourceInfo)
	{
		cVitaDdsSourceIdentity identity;
		if(!VitaDdsGetSourceStatIdentity(asSourcePath, identity)) return NULL;
		cVitaDdsCacheMetadata metadata;
		cBitmap* pBitmap = TryLoadCacheForIdentity(asSourcePath, asCachePath,
			identity, static_cast<uint32_t>(alDownscaleLevel), &metadata);
		if(pBitmap != NULL && apSourceInfo != NULL)
		{
			cVitaDdsFileInfo sourceInfo;
			cVitaDdsMipSlice expectedSlice;
			if(!VitaDdsInspectFile(asSourcePath, sourceInfo) ||
				identity.mlFileByteSize != sourceInfo.mlFileByteSize ||
				!VitaDdsTrySelectMip(sourceInfo,
					static_cast<uint32_t>(alDownscaleLevel), expectedSlice) ||
				metadata.mlSourceMipLevelCount != sourceInfo.mlMipLevelCount ||
				metadata.mlWidth != expectedSlice.mlWidth ||
				metadata.mlHeight != expectedSlice.mlHeight ||
				metadata.mFormat != expectedSlice.mFormat)
			{
				hplDelete(pBitmap);
				return NULL;
			}
			*apSourceInfo = sourceInfo;
		}
		return pBitmap;
	}

	cBitmap* VitaDdsLoadPreferredSelectedMip(const tWString& asSourcePath,
		unsigned int alDownscaleLevel, bool* apUsedCache,
		cVitaDdsFileInfo* apSourceInfo)
	{
		if(apUsedCache != NULL) *apUsedCache = false;
		const uint32_t downscaleLevel =
			static_cast<uint32_t>(alDownscaleLevel);
		cVitaDdsSourceIdentity statIdentity;
		const bool haveStatIdentity = VitaDdsGetSourceStatIdentity(
			asSourcePath, statIdentity);
		if(haveStatIdentity)
		{
			const tWString cachePath = CachePathForIdentity(statIdentity,
				downscaleLevel);
			cVitaDdsCacheMetadata metadata;
			eCacheLoadStatus cacheStatus = eCacheLoadStatus_Missing;
			cBitmap* pCached = TryLoadCacheForIdentity(asSourcePath,
				cachePath, statIdentity, downscaleLevel, &metadata, &cacheStatus);
			if(pCached != NULL)
			{
				if(apSourceInfo != NULL)
				{
					cVitaDdsFileInfo inspectedInfo;
					cVitaDdsMipSlice inspectedSlice;
					if(!VitaDdsInspectFile(asSourcePath, inspectedInfo) ||
						statIdentity.mlFileByteSize !=
							inspectedInfo.mlFileByteSize ||
						!VitaDdsTrySelectMip(inspectedInfo, downscaleLevel,
							inspectedSlice) ||
						metadata.mlSourceMipLevelCount !=
							inspectedInfo.mlMipLevelCount ||
						metadata.mlWidth != inspectedSlice.mlWidth ||
						metadata.mlHeight != inspectedSlice.mlHeight ||
						metadata.mFormat != inspectedSlice.mFormat)
					{
						hplDelete(pCached);
						pCached = NULL;
						cacheStatus = eCacheLoadStatus_Invalid;
					}
					else
					{
						*apSourceInfo = inspectedInfo;
					}
				}
				if(pCached != NULL)
				{
					if(apUsedCache != NULL) *apUsedCache = true;
					return pCached;
				}
			}
			if(cacheStatus == eCacheLoadStatus_Invalid)
			{
				// This path is derived solely from the current source identity. A
				// structurally or hash-invalid entry is disposable and must not tax
				// every later load; the original DDS remains the recovery source.
				cPlatform::RemoveFile(cachePath);
			}
		}

		FILE* pSource = NULL;
		cVitaDdsFileInfo sourceInfo;
		cVitaDdsSourceIdentity identity;
		cVitaDdsMipSlice slice;
		if(!TryOpenAndInspect(asSourcePath, pSource, sourceInfo) ||
			!VitaDdsTrySelectMip(sourceInfo, downscaleLevel, slice))
		{
			if(pSource != NULL) fclose(pSource);
			return NULL;
		}

		cBitmap* pBitmap = ReadSliceBitmap(pSource, slice, asSourcePath,
			false, 0);
		if(pBitmap != NULL && IsCustomStoryTexture(asSourcePath) &&
			TrySourceIdentity(asSourcePath, sourceInfo, identity))
		{
			// Custom Stories are not part of the optional retail prewarm. Cache
			// their first use without re-reading the selected payload. Ordinary
			// retail misses stay direct-only so choosing "Play now" cannot add
			// hidden synchronous writes to a loading screen.
			(void)TryPersistSelectedMipCache(asSourcePath,
				CachePathForIdentity(identity, downscaleLevel), identity,
				sourceInfo, slice, *pBitmap, downscaleLevel);
		}
		fclose(pSource);
		if(pBitmap != NULL && apSourceInfo != NULL) *apSourceInfo = sourceInfo;
		return pBitmap;
	}

	bool VitaDdsWriteSelectedMipFile(const tWString& asSourcePath,
		const tWString& asDestinationPath, unsigned int alDownscaleLevel,
		cVitaDdsFileInfo* apCompactInfo)
	{
		if(asSourcePath.empty() || asDestinationPath.empty() ||
			asSourcePath == asDestinationPath)
			return false;

		FILE* pSource = NULL;
		cVitaDdsFileInfo sourceInfo;
		cVitaDdsMipSlice slice;
		if(!TryOpenAndInspect(asSourcePath, pSource, sourceInfo) ||
			!VitaDdsTrySelectMip(sourceInfo,
				static_cast<uint32_t>(alDownscaleLevel), slice) ||
			!SeekToSlice(pSource, slice))
		{
			if(pSource != NULL) fclose(pSource);
			return false;
		}

		unsigned char header[kVitaDdsLegacyHeaderByteSize];
		if(!VitaDdsBuildSingleMipHeader(slice, header, sizeof(header)))
		{
			fclose(pSource);
			return false;
		}

		FILE* pDestination = cPlatform::OpenFile(asDestinationPath, _W("wb"));
		if(pDestination == NULL)
		{
			fclose(pSource);
			return false;
		}

		bool success = fwrite(header, 1, sizeof(header), pDestination) ==
			sizeof(header);
		unsigned char copyBuffer[4096];
		uint32_t remaining = slice.mlByteSize;
		while(success && remaining != 0)
		{
			const size_t chunk = remaining < sizeof(copyBuffer)
				? static_cast<size_t>(remaining) : sizeof(copyBuffer);
			if(fread(copyBuffer, 1, chunk, pSource) != chunk ||
				fwrite(copyBuffer, 1, chunk, pDestination) != chunk)
			{
				success = false;
				break;
			}
			remaining -= static_cast<uint32_t>(chunk);
		}
		if(success && !FlushAndSync(pDestination)) success = false;
		if(fclose(pDestination) != 0) success = false;
		fclose(pSource);
		if(!success) return false;

		cVitaDdsFileInfo compactInfo;
		if(!VitaDdsInspectFile(asDestinationPath, compactInfo) ||
			compactInfo.mlWidth != slice.mlWidth ||
			compactInfo.mlHeight != slice.mlHeight ||
			compactInfo.mlMipLevelCount != 1 ||
			compactInfo.mFormat != slice.mFormat)
			return false;
		if(apCompactInfo != NULL) *apCompactInfo = compactInfo;
		return true;
	}

	bool VitaDdsWriteSelectedMipCacheFile(const tWString& asSourcePath,
		const tWString& asDestinationPath, unsigned int alDownscaleLevel,
		cVitaDdsFileInfo* apCompactInfo)
	{
		if(asSourcePath.empty() || asDestinationPath.empty() ||
			asSourcePath == asDestinationPath)
			return false;

		FILE* pSource = NULL;
		cVitaDdsFileInfo sourceInfo;
		cVitaDdsSourceIdentity identity;
		cVitaDdsMipSlice slice;
		if(!TryOpenAndInspect(asSourcePath, pSource, sourceInfo) ||
			!TrySourceIdentity(asSourcePath, sourceInfo, identity) ||
			!VitaDdsTrySelectMip(sourceInfo,
				static_cast<uint32_t>(alDownscaleLevel), slice) ||
			!SeekToSlice(pSource, slice))
		{
			if(pSource != NULL) fclose(pSource);
			return false;
		}

		cVitaDdsCacheMetadata metadata;
		metadata.mlDownscaleLevel = static_cast<uint32_t>(alDownscaleLevel);
		metadata.mlSourceMipLevelCount = sourceInfo.mlMipLevelCount;
		metadata.mlWidth = slice.mlWidth;
		metadata.mlHeight = slice.mlHeight;
		metadata.mFormat = slice.mFormat;
		// Finalized after the source payload is copied and hashed in one pass.
		metadata.mlPayloadHash = 1;
		metadata.mSource = identity;
		unsigned char envelope[kVitaDdsCacheEnvelopeByteSize];
		unsigned char ddsHeader[kVitaDdsLegacyHeaderByteSize];
		if(!VitaDdsBuildSingleMipHeader(slice, ddsHeader,
			sizeof(ddsHeader)))
		{
			fclose(pSource);
			return false;
		}

		FILE* pDestination = cPlatform::OpenFile(asDestinationPath, _W("wb"));
		if(pDestination == NULL)
		{
			fclose(pSource);
			return false;
		}
		memset(envelope, 0, sizeof(envelope));
		bool success = fwrite(envelope, 1, sizeof(envelope), pDestination) ==
			sizeof(envelope) &&
			fwrite(ddsHeader, 1, sizeof(ddsHeader), pDestination) ==
				sizeof(ddsHeader);
		unsigned char copyBuffer[4096];
		uint32_t remaining = slice.mlByteSize;
		uint64_t payloadHash = UINT64_C(14695981039346656037);
		while(success && remaining != 0)
		{
			const size_t chunk = remaining < sizeof(copyBuffer)
				? static_cast<size_t>(remaining) : sizeof(copyBuffer);
			if(fread(copyBuffer, 1, chunk, pSource) != chunk ||
				fwrite(copyBuffer, 1, chunk, pDestination) != chunk)
			{
				success = false;
				break;
			}
			payloadHash = VitaDdsFnv1a64(copyBuffer, chunk, payloadHash);
			remaining -= static_cast<uint32_t>(chunk);
		}
		metadata.mlPayloadHash = payloadHash;
		if(success && (!VitaDdsEncodeCacheEnvelope(metadata, envelope,
			sizeof(envelope)) || fseek(pDestination, 0, SEEK_SET) != 0 ||
			fwrite(envelope, 1, sizeof(envelope), pDestination) !=
				sizeof(envelope)))
			success = false;
		if(success && !FlushAndSync(pDestination)) success = false;
		if(fclose(pDestination) != 0) success = false;
		fclose(pSource);
		if(!success) return false;

		cBitmap* pVerification = VitaDdsLoadSelectedMipCache(asSourcePath,
			asDestinationPath, alDownscaleLevel, NULL);
		if(pVerification == NULL) return false;
		hplDelete(pVerification);

		if(apCompactInfo != NULL)
		{
			cVitaDdsFileInfo compactInfo;
			compactInfo.mlWidth = slice.mlWidth;
			compactInfo.mlHeight = slice.mlHeight;
			compactInfo.mlMipLevelCount = 1;
			compactInfo.mFormat = slice.mFormat;
			compactInfo.mlPayloadByteSize = slice.mlByteSize;
			compactInfo.mlFileByteSize = kVitaDdsLegacyHeaderByteSize +
				slice.mlByteSize;
			*apCompactInfo = compactInfo;
		}
		return true;
	}
}
