/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "impl/VitaDdsMipReader.h"

#include "graphics/Bitmap.h"
#include "system/LowLevelSystem.h"
#include "system/Platform.h"
#include "system/String.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>

#ifndef HPL2_TEST_TEMP_DIR
#error HPL2_TEST_TEMP_DIR must identify a writable build directory
#endif

#if defined(HPL2_VITA_DDS_TEST_OPEN_PROBE)
namespace hpl
{
	int gVitaDdsTestSourceOpenCount = 0;
	int gVitaDdsTestCacheOpenCount = 0;
	int gVitaDdsTestSuccessfulCacheOpenCount = 0;
	void VitaDdsTestRecordSourceOpen(const tWString&)
	{
		++gVitaDdsTestSourceOpenCount;
	}
	void VitaDdsTestRecordCacheOpen(const tWString&, bool abOpened)
	{
		++gVitaDdsTestCacheOpenCount;
		if(abOpened) ++gVitaDdsTestSuccessfulCacheOpenCount;
	}
}
#endif

namespace
{
	int gFailures = 0;

	void Check(bool abCondition, const char* apMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << apMessage << '\n';
		++gFailures;
	}

	uint64_t ChainByteSize(uint32_t alWidth, uint32_t alHeight,
		uint32_t alMipCount, hpl::eVitaDdsBlockFormat aFormat)
	{
		uint64_t result = 0;
		for(uint32_t mip = 0; mip < alMipCount; ++mip)
		{
			uint32_t size = 0;
			hpl::VitaDdsTryMipByteSize(hpl::VitaDdsMipDimension(alWidth, mip),
				hpl::VitaDdsMipDimension(alHeight, mip), aFormat, size);
			result += size;
		}
		return result;
	}

	bool WriteFixture(const std::string& asPath)
	{
		using namespace hpl;
		static const uint32_t kWidth = 64;
		static const uint32_t kHeight = 32;
		static const uint32_t kMipCount = 7;
		unsigned char header[kVitaDdsLegacyHeaderByteSize] = { 0 };
		uint32_t baseByteSize = 0;
		VitaDdsTryMipByteSize(kWidth, kHeight, eVitaDdsBlockFormat_BC1,
			baseByteSize);
		VitaDdsWriteLittleEndian32(header + 0, 0x20534444u);
		VitaDdsWriteLittleEndian32(header + 4, 124u);
		VitaDdsWriteLittleEndian32(header + 8, 0x000a1007u);
		VitaDdsWriteLittleEndian32(header + 12, kHeight);
		VitaDdsWriteLittleEndian32(header + 16, kWidth);
		VitaDdsWriteLittleEndian32(header + 20, baseByteSize);
		VitaDdsWriteLittleEndian32(header + 28, kMipCount);
		VitaDdsWriteLittleEndian32(header + 76, 32u);
		VitaDdsWriteLittleEndian32(header + 80, 4u);
		VitaDdsWriteLittleEndian32(header + 84,
			VitaDdsFourCC(eVitaDdsBlockFormat_BC1));
		VitaDdsWriteLittleEndian32(header + 108, 0x00401008u);

		FILE* pFile = fopen(asPath.c_str(), "wb");
		if(pFile == NULL || fwrite(header, 1, sizeof(header), pFile) !=
			sizeof(header))
		{
			if(pFile != NULL) fclose(pFile);
			return false;
		}
		for(uint32_t mip = 0; mip < kMipCount; ++mip)
		{
			uint32_t size = 0;
			VitaDdsTryMipByteSize(VitaDdsMipDimension(kWidth, mip),
				VitaDdsMipDimension(kHeight, mip), eVitaDdsBlockFormat_BC1,
				size);
			for(uint32_t byte = 0; byte < size; ++byte)
			{
				if(fputc(static_cast<int>(mip + 1), pFile) == EOF)
				{
					fclose(pFile);
					return false;
				}
			}
		}
		return fclose(pFile) == 0;
	}
}

namespace
{
	int RunVitaDdsMipFileTests()
	{
		using namespace hpl;
		const std::string storyDirectory =
			std::string(HPL2_TEST_TEMP_DIR) + "/custom_stories";
		Check(cPlatform::FolderExists(cString::To16Char(storyDirectory)) ||
			cPlatform::CreateFolder(cString::To16Char(storyDirectory)),
			"the Custom Story fixture directory is available");
		const std::string base = storyDirectory + "/vita-dds-file-test";
	const std::string source8 = base + "-source.dds";
	const std::string compact8 = base + "-compact.dds";
	const std::string cache8 = base + "-cache.dds";
	const tWString source = cString::To16Char(source8);
	const tWString compact = cString::To16Char(compact8);
	const tWString cache = cString::To16Char(cache8);
	std::remove(source8.c_str());
	std::remove(compact8.c_str());
	std::remove(cache8.c_str());

	Check(WriteFixture(source8), "a deterministic legacy DDS fixture is written");
	cVitaDdsFileInfo info;
	Check(VitaDdsInspectFile(source, info) && info.mlWidth == 64 &&
		info.mlHeight == 32 && info.mlMipLevelCount == 7 &&
		info.mlFileByteSize == kVitaDdsLegacyHeaderByteSize +
			ChainByteSize(64, 32, 7, eVitaDdsBlockFormat_BC1),
		"file inspection validates the complete fixture without decoding it");

	cBitmap* pBitmap = VitaDdsLoadSelectedMip(source, 2, NULL);
	Check(pBitmap != NULL && pBitmap->GetWidth() == 16 &&
		pBitmap->GetHeight() == 8 && pBitmap->GetNumOfMipMaps() == 1 &&
		pBitmap->GetData(0, 0) != NULL &&
		pBitmap->GetData(0, 0)->mlSize == 64 &&
		pBitmap->GetData(0, 0)->mpData[0] == 3 &&
		pBitmap->GetData(0, 0)->mpData[63] == 3,
		"direct loading returns only the selected quarter-resolution payload");
	if(pBitmap != NULL) hplDelete(pBitmap);

	cVitaDdsFileInfo compactInfo;
	Check(VitaDdsWriteSelectedMipFile(source, compact, 2, &compactInfo) &&
		compactInfo.mlWidth == 16 && compactInfo.mlHeight == 8 &&
		compactInfo.mlMipLevelCount == 1 &&
		VitaDdsInspectFile(compact, info) && info.mlFileByteSize == 192,
		"plain compact writing produces an independently valid one-mip DDS");

	#if defined(HPL2_VITA_DDS_TEST_OPEN_PROBE)
	gVitaDdsTestSuccessfulCacheOpenCount = 0;
	gVitaDdsTestSourceOpenCount = 0;
	#endif
	Check(VitaDdsWriteSelectedMipCacheFile(source, cache, 2,
		&compactInfo)
	#if defined(HPL2_VITA_DDS_TEST_OPEN_PROBE)
		&& gVitaDdsTestSuccessfulCacheOpenCount == 1 &&
		gVitaDdsTestSourceOpenCount == 1
	#endif
		, "cache writing uses one complete post-write validation pass");
	pBitmap = VitaDdsLoadSelectedMipCache(source, cache, 2, NULL);
	Check(pBitmap != NULL && pBitmap->GetWidth() == 16 &&
		pBitmap->GetData(0, 0)->mpData[0] == 3,
		"a matching cache source identity and payload are accepted");
	if(pBitmap != NULL) hplDelete(pBitmap);
	Check(VitaDdsLoadSelectedMipCache(source, cache, 1, NULL) == NULL,
		"a cache cannot be reused for a different requested quality");

	FILE* pCache = fopen(cache8.c_str(), "r+b");
	if(pCache != NULL && fseek(pCache, -1, SEEK_END) == 0)
	{
		const int oldByte = fgetc(pCache);
		if(oldByte != EOF && fseek(pCache, -1, SEEK_CUR) == 0)
			fputc(oldByte ^ 1, pCache);
		fclose(pCache);
	}
	else if(pCache != NULL)
	{
		fclose(pCache);
	}
	Check(VitaDdsLoadSelectedMipCache(source, cache, 2, NULL) == NULL,
		"payload corruption is rejected even when its metadata remains intact");

	tWString derived;
	tWString derivedAgain;
	Check(VitaDdsDeriveCachePath(source, 2, derived) &&
		VitaDdsDeriveCachePath(source, 2, derivedAgain) &&
		derived == derivedAgain && derived.find(
			_W("ux0:data/Amnesia/cache/textures-v1/")) == 0 &&
		derived.size() == 55,
		"source stat identity deterministically derives a versioned cache path");

#if !defined(_WIN32) && !defined(HPL2_VITA)
	// On a host, ux0: is an ordinary relative test directory. Never run this
	// cleanup exercise on a real Vita filesystem.
		cPlatform::RemoveFile(derived);
		cPlatform::RemoveFile(derived + _W(".tmp"));
	bool usedCache = true;
	#if defined(HPL2_VITA_DDS_TEST_OPEN_PROBE)
	gVitaDdsTestSuccessfulCacheOpenCount = 0;
	#endif
	pBitmap = VitaDdsLoadPreferredSelectedMip(source, 2, &usedCache, NULL);
	#if defined(HPL2_VITA_DDS_TEST_OPEN_PROBE)
	const int successfulCacheOpensAfterPersist =
		gVitaDdsTestSuccessfulCacheOpenCount;
	#endif
	cBitmap* pLazyValidation = VitaDdsLoadSelectedMipCache(source, derived,
		2, NULL);
	Check(pBitmap != NULL && !usedCache &&
		pBitmap->GetData(0, 0)->mpData[0] == 3 &&
		pLazyValidation != NULL
	#if defined(HPL2_VITA_DDS_TEST_OPEN_PROBE)
		&& successfulCacheOpensAfterPersist == 1
	#endif
		,
		"a first-use miss returns its source bitmap and publishes a valid cache");
	if(pBitmap != NULL) hplDelete(pBitmap);
	if(pLazyValidation != NULL) hplDelete(pLazyValidation);
	#if defined(HPL2_VITA_DDS_TEST_OPEN_PROBE)
	gVitaDdsTestSourceOpenCount = 0;
	#endif
	pBitmap = VitaDdsLoadPreferredSelectedMip(source, 2, &usedCache, NULL);
	Check(pBitmap != NULL && usedCache &&
		pBitmap->GetData(0, 0)->mpData[0] == 3
	#if defined(HPL2_VITA_DDS_TEST_OPEN_PROBE)
		&& gVitaDdsTestSourceOpenCount == 0
	#endif
		, "a cache hit reuses the payload without opening the source DDS");
	if(pBitmap != NULL) hplDelete(pBitmap);

	FILE* pDerivedCache = cPlatform::OpenFile(derived, _W("r+b"));
	if(pDerivedCache != NULL && fseek(pDerivedCache, -1, SEEK_END) == 0)
	{
		const int oldByte = fgetc(pDerivedCache);
		if(oldByte != EOF && fseek(pDerivedCache, -1, SEEK_CUR) == 0)
			fputc(oldByte ^ 1, pDerivedCache);
		fclose(pDerivedCache);
	}
	#if defined(HPL2_VITA_DDS_TEST_OPEN_PROBE)
	gVitaDdsTestSourceOpenCount = 0;
	#endif
	usedCache = true;
	pBitmap = VitaDdsLoadPreferredSelectedMip(source, 2, &usedCache, NULL);
	Check(pBitmap != NULL && !usedCache &&
		pBitmap->GetData(0, 0)->mpData[0] == 3
	#if defined(HPL2_VITA_DDS_TEST_OPEN_PROBE)
		&& gVitaDdsTestSourceOpenCount > 0
	#endif
		, "a corrupt fast cache falls back to strict source inspection");
	if(pBitmap != NULL) hplDelete(pBitmap);
		cPlatform::RemoveFile(derived);
		cPlatform::RemoveFile(derived + _W(".tmp"));

		const std::string retail8 = std::string(HPL2_TEST_TEMP_DIR) +
			"/vita-dds-retail-source.dds";
		const tWString retail = cString::To16Char(retail8);
		std::remove(retail8.c_str());
		Check(WriteFixture(retail8), "a retail-path DDS fixture is written");
		tWString retailDerived;
		Check(VitaDdsDeriveCachePath(retail, 2, retailDerived),
			"the retail fixture derives a cache path");
		cPlatform::RemoveFile(retailDerived);
		Check(VitaDdsWriteSelectedMipCacheFile(retail, retailDerived, 2,
			NULL), "a retail cache fixture is written");
		FILE* pRetailCache = cPlatform::OpenFile(retailDerived, _W("r+b"));
		if(pRetailCache != NULL && fseek(pRetailCache, -1, SEEK_END) == 0)
		{
			const int oldByte = fgetc(pRetailCache);
			if(oldByte != EOF && fseek(pRetailCache, -1, SEEK_CUR) == 0)
				fputc(oldByte ^ 1, pRetailCache);
			fclose(pRetailCache);
		}
		usedCache = true;
		pBitmap = VitaDdsLoadPreferredSelectedMip(retail, 2, &usedCache, NULL);
		Check(pBitmap != NULL && !usedCache &&
			!cPlatform::FileExists(retailDerived),
			"an invalid retail cache is discarded and Play now stays read-only");
		if(pBitmap != NULL) hplDelete(pBitmap);
		std::remove(retail8.c_str());
	(void)cPlatform::RemoveFolder(
		_W("ux0:data/Amnesia/cache/textures-v1/"), false, false);
	(void)cPlatform::RemoveFolder(_W("ux0:data/Amnesia/cache/"), false,
		false);
	(void)cPlatform::RemoveFolder(_W("ux0:data/Amnesia/"), false, false);
	(void)cPlatform::RemoveFolder(_W("ux0:data/"), false, false);
#endif

	std::remove(source8.c_str());
	std::remove(compact8.c_str());
	std::remove(cache8.c_str());
	(void)cPlatform::RemoveFolder(cString::To16Char(storyDirectory), false,
		false);
	if(gFailures != 0)
	{
		std::cerr << gFailures << " Vita DDS file integration test(s) failed\n";
		return EXIT_FAILURE;
	}
		std::cout << "Vita DDS file integration tests passed\n";
		return EXIT_SUCCESS;
	}
}

#if defined(_WIN32)
int main()
{
	return RunVitaDdsMipFileTests();
}
#else
int hplMain(const hpl::tString&)
{
	return RunVitaDdsMipFileTests();
}
#endif
