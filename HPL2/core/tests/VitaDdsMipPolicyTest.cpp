/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "impl/VitaDdsMipPolicy.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#ifndef HPL2_VITA_DDS_READER_SOURCE_PATH
#error HPL2_VITA_DDS_READER_SOURCE_PATH must identify VitaDdsMipReader.cpp
#endif
#ifndef HPL2_TEXTURE_MANAGER_SOURCE_PATH
#error HPL2_TEXTURE_MANAGER_SOURCE_PATH must identify TextureManager.cpp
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
			if(!hpl::VitaDdsTryMipByteSize(
				hpl::VitaDdsMipDimension(alWidth, mip),
				hpl::VitaDdsMipDimension(alHeight, mip), aFormat, size))
				return 0;
			result += size;
		}
		return result;
	}

	void MakeHeader(unsigned char* apHeader, uint32_t alWidth,
		uint32_t alHeight, uint32_t alMipCount,
		hpl::eVitaDdsBlockFormat aFormat, bool abStoreLinearSize)
	{
		for(size_t i = 0; i < hpl::kVitaDdsLegacyHeaderByteSize; ++i)
			apHeader[i] = 0;
		uint32_t baseByteSize = 0;
		hpl::VitaDdsTryMipByteSize(alWidth, alHeight, aFormat, baseByteSize);
		uint32_t flags = 0x00001007u;
		if(alMipCount > 1) flags |= 0x00020000u;
		if(abStoreLinearSize) flags |= 0x00080000u;
		hpl::VitaDdsWriteLittleEndian32(apHeader + 0, 0x20534444u);
		hpl::VitaDdsWriteLittleEndian32(apHeader + 4, 124u);
		hpl::VitaDdsWriteLittleEndian32(apHeader + 8, flags);
		hpl::VitaDdsWriteLittleEndian32(apHeader + 12, alHeight);
		hpl::VitaDdsWriteLittleEndian32(apHeader + 16, alWidth);
		hpl::VitaDdsWriteLittleEndian32(apHeader + 20,
			abStoreLinearSize ? baseByteSize : 0u);
		hpl::VitaDdsWriteLittleEndian32(apHeader + 28, alMipCount);
		hpl::VitaDdsWriteLittleEndian32(apHeader + 76, 32u);
		hpl::VitaDdsWriteLittleEndian32(apHeader + 80, 0x00000004u);
		hpl::VitaDdsWriteLittleEndian32(apHeader + 84,
			hpl::VitaDdsFourCC(aFormat));
		uint32_t caps = 0x00001000u;
		if(alMipCount > 1) caps |= 0x00400008u;
		hpl::VitaDdsWriteLittleEndian32(apHeader + 108, caps);
	}

	std::string ReadFile(const char* apPath)
	{
		std::ifstream input(apPath, std::ios::in | std::ios::binary);
		std::ostringstream output;
		output << input.rdbuf();
		Check(input.good() || input.eof(), "integration source can be read");
		return output.str();
	}

	void TestValidRetailLayouts()
	{
		using namespace hpl;
		unsigned char header[kVitaDdsLegacyHeaderByteSize];
		MakeHeader(header, 1024, 1024, 11, eVitaDdsBlockFormat_BC1,
			false);
		const uint64_t fileSize = kVitaDdsLegacyHeaderByteSize +
			ChainByteSize(1024, 1024, 11, eVitaDdsBlockFormat_BC1);
		cVitaDdsFileInfo info;
		Check(fileSize == 699192u &&
			VitaDdsTryInspectLegacy2DBlockFile(header, sizeof(header),
				fileSize, info) && info.mlWidth == 1024 &&
			info.mlHeight == 1024 && info.mlMipLevelCount == 11 &&
			info.mFormat == eVitaDdsBlockFormat_BC1 &&
			info.mlPayloadByteSize == 699064u,
			"the retail 1024-square DXT1 layout validates exactly");

		cVitaDdsMipSlice slice;
		Check(VitaDdsTrySelectMip(info, 2, slice) &&
			slice.mlSourceMipLevel == 2 && slice.mlWidth == 256 &&
			slice.mlHeight == 256 && slice.mlByteSize == 32768 &&
			slice.mlFileOffset == 655488u,
			"quarter quality seeks past both unused top mips");
		Check(VitaDdsTrySelectMip(info, 0, slice) &&
			slice.mlWidth == 1024 && slice.mlByteSize == 524288 &&
			slice.mlFileOffset == 128,
			"a full-resolution exception reads only the authored base mip");
		Check(VitaDdsTrySelectMip(info, UINT32_MAX, slice) &&
			slice.mlSourceMipLevel == 10 && slice.mlWidth == 1 &&
			slice.mlHeight == 1 && slice.mlByteSize == 8,
			"oversized quality reductions clamp to the final authored mip");

		MakeHeader(header, 1024, 1024, 11, eVitaDdsBlockFormat_BC3, true);
		Check(VitaDdsTryInspectLegacy2DBlockFile(header, sizeof(header),
			kVitaDdsLegacyHeaderByteSize + ChainByteSize(1024, 1024, 11,
				eVitaDdsBlockFormat_BC3), info) &&
			info.mFormat == eVitaDdsBlockFormat_BC3,
			"DXT5 with an exact linear-size declaration validates");

		MakeHeader(header, 7, 5, 3, eVitaDdsBlockFormat_BC2, true);
		Check(VitaDdsTryInspectLegacy2DBlockFile(header, sizeof(header),
			kVitaDdsLegacyHeaderByteSize + 96u, info) &&
			VitaDdsTrySelectMip(info, 1, slice) && slice.mlWidth == 3 &&
			slice.mlHeight == 2 && slice.mlByteSize == 16 &&
			slice.mlFileOffset == 192,
			"DXT3 odd dimensions use complete rounded-up blocks per mip");

		MakeHeader(header, 8, 8, 1, eVitaDdsBlockFormat_BC1, true);
		Check(VitaDdsTryInspectLegacy2DBlockFile(header, sizeof(header),
			160u, info) && VitaDdsTrySelectMip(info, 99, slice) &&
			slice.mlSourceMipLevel == 0 && slice.mlWidth == 8 &&
			slice.mlHeight == 8,
			"a base-only compressed source is never synthetically resized");
	}

	void TestMalformedAndUnusualFilesFallBack()
	{
		using namespace hpl;
		unsigned char header[kVitaDdsLegacyHeaderByteSize];
		MakeHeader(header, 256, 128, 9, eVitaDdsBlockFormat_BC1, true);
		const uint64_t fileSize = kVitaDdsLegacyHeaderByteSize +
			ChainByteSize(256, 128, 9, eVitaDdsBlockFormat_BC1);
		cVitaDdsFileInfo sentinel = { 17, 19, 23,
			eVitaDdsBlockFormat_BC3, 29, 31 };

		Check(!VitaDdsTryInspectLegacy2DBlockFile(header, 127, fileSize,
			sentinel), "a truncated header is rejected");
		Check(!VitaDdsTryInspectLegacy2DBlockFile(header, sizeof(header),
			fileSize - 1, sentinel) &&
			!VitaDdsTryInspectLegacy2DBlockFile(header, sizeof(header),
				fileSize + 1, sentinel),
			"truncated and extended payloads are rejected");
		Check(sentinel.mlWidth == 17 && sentinel.mlHeight == 19 &&
			sentinel.mlMipLevelCount == 23 &&
			sentinel.mFormat == eVitaDdsBlockFormat_BC3 &&
			sentinel.mlFileByteSize == 29 && sentinel.mlPayloadByteSize == 31,
			"failed inspection leaves caller state unchanged");

		const uint32_t originalMagic = VitaDdsReadLittleEndian32(header + 0);
		VitaDdsWriteLittleEndian32(header + 0, 0x20474e50u);
		Check(!VitaDdsTryInspectLegacy2DBlockFile(header, sizeof(header),
			fileSize, sentinel), "extension/content mismatch is rejected");
		VitaDdsWriteLittleEndian32(header + 0, originalMagic);

		VitaDdsWriteLittleEndian32(header + 4, 120u);
		Check(!VitaDdsTryInspectLegacy2DBlockFile(header, sizeof(header),
			fileSize, sentinel), "a nonstandard DDS_HEADER size is rejected");
		VitaDdsWriteLittleEndian32(header + 4, 124u);

		const uint32_t originalFlags = VitaDdsReadLittleEndian32(header + 8);
		VitaDdsWriteLittleEndian32(header + 8, originalFlags & ~0x1000u);
		Check(!VitaDdsTryInspectLegacy2DBlockFile(header, sizeof(header),
			fileSize, sentinel), "a missing pixel-format flag is rejected");
		VitaDdsWriteLittleEndian32(header + 8, originalFlags | 0x00800000u);
		VitaDdsWriteLittleEndian32(header + 24, 2u);
		Check(!VitaDdsTryInspectLegacy2DBlockFile(header, sizeof(header),
			fileSize, sentinel), "volume textures are rejected");
		VitaDdsWriteLittleEndian32(header + 8, originalFlags);
		VitaDdsWriteLittleEndian32(header + 24, 0u);

		VitaDdsWriteLittleEndian32(header + 16, 4097u);
		Check(!VitaDdsTryInspectLegacy2DBlockFile(header, sizeof(header),
			fileSize, sentinel), "dimensions beyond the GXM limit are rejected");
		VitaDdsWriteLittleEndian32(header + 16, 256u);
		VitaDdsWriteLittleEndian32(header + 12, 0u);
		Check(!VitaDdsTryInspectLegacy2DBlockFile(header, sizeof(header),
			fileSize, sentinel), "zero dimensions are rejected");
		VitaDdsWriteLittleEndian32(header + 12, 128u);

		VitaDdsWriteLittleEndian32(header + 76, 31u);
		Check(!VitaDdsTryInspectLegacy2DBlockFile(header, sizeof(header),
			fileSize, sentinel), "a malformed pixel-format record is rejected");
		VitaDdsWriteLittleEndian32(header + 76, 32u);
		VitaDdsWriteLittleEndian32(header + 80, 0x44u);
		Check(!VitaDdsTryInspectLegacy2DBlockFile(header, sizeof(header),
			fileSize, sentinel), "mixed RGB/FourCC descriptors are rejected");
		VitaDdsWriteLittleEndian32(header + 80, 4u);
		VitaDdsWriteLittleEndian32(header + 88, 32u);
		Check(!VitaDdsTryInspectLegacy2DBlockFile(header, sizeof(header),
			fileSize, sentinel), "compressed files with RGB masks are rejected");
		VitaDdsWriteLittleEndian32(header + 88, 0u);

		const uint32_t unsupportedFourCCs[] = {
			0x30315844u, // DX10
			0x32495441u, // ATI2
			0x31495441u, // ATI1
			0x00000000u
		};
		for(size_t i = 0; i < sizeof(unsupportedFourCCs) /
			sizeof(unsupportedFourCCs[0]); ++i)
		{
			VitaDdsWriteLittleEndian32(header + 84, unsupportedFourCCs[i]);
			Check(!VitaDdsTryInspectLegacy2DBlockFile(header, sizeof(header),
				fileSize, sentinel),
				"DX10, ATI and uncompressed DDS variants are rejected");
		}
		VitaDdsWriteLittleEndian32(header + 84,
			VitaDdsFourCC(eVitaDdsBlockFormat_BC1));

		VitaDdsWriteLittleEndian32(header + 112, 0x0000fe00u);
		Check(!VitaDdsTryInspectLegacy2DBlockFile(header, sizeof(header),
			fileSize, sentinel), "cubemaps are rejected");
		VitaDdsWriteLittleEndian32(header + 112, 0u);
		VitaDdsWriteLittleEndian32(header + 116, 1u);
		Check(!VitaDdsTryInspectLegacy2DBlockFile(header, sizeof(header),
			fileSize, sentinel), "nonstandard caps extensions are rejected");
		VitaDdsWriteLittleEndian32(header + 116, 0u);

		VitaDdsWriteLittleEndian32(header + 28, 10u);
		Check(!VitaDdsTryInspectLegacy2DBlockFile(header, sizeof(header),
			fileSize, sentinel), "an impossible authored mip count is rejected");
		VitaDdsWriteLittleEndian32(header + 28, 9u);
		VitaDdsWriteLittleEndian32(header + 108, 0x00001000u);
		Check(!VitaDdsTryInspectLegacy2DBlockFile(header, sizeof(header),
			fileSize, sentinel), "a mip chain without complex/mipmap caps is rejected");
		VitaDdsWriteLittleEndian32(header + 108, 0x00401008u);
		VitaDdsWriteLittleEndian32(header + 20,
			VitaDdsReadLittleEndian32(header + 20) + 8u);
		Check(!VitaDdsTryInspectLegacy2DBlockFile(header, sizeof(header),
			fileSize, sentinel), "a false linear-size declaration is rejected");
	}

	void TestCompactHeaderRoundTrip()
	{
		using namespace hpl;
		cVitaDdsMipSlice slice = { 2, 63, 17, 0, 987,
			eVitaDdsBlockFormat_BC3 };
		Check(VitaDdsTryMipByteSize(slice.mlWidth, slice.mlHeight,
			slice.mFormat, slice.mlByteSize),
			"test compact slice has a valid BC payload");
		unsigned char header[kVitaDdsLegacyHeaderByteSize];
		Check(VitaDdsBuildSingleMipHeader(slice, header, sizeof(header)),
			"a selected mip produces a complete compact DDS header");
		cVitaDdsFileInfo compactInfo;
		Check(VitaDdsTryInspectLegacy2DBlockFile(header, sizeof(header),
			kVitaDdsLegacyHeaderByteSize + slice.mlByteSize, compactInfo) &&
			compactInfo.mlWidth == slice.mlWidth &&
			compactInfo.mlHeight == slice.mlHeight &&
			compactInfo.mlMipLevelCount == 1 &&
			compactInfo.mFormat == slice.mFormat,
			"the compact output validates independently without its source");

		const unsigned char before = header[0];
		slice.mlByteSize += 1;
		Check(!VitaDdsBuildSingleMipHeader(slice, header, sizeof(header)) &&
			header[0] == before,
			"an inconsistent compact request fails before changing output");
	}

	void TestCacheIdentityAndEnvelope()
	{
		using namespace hpl;
		const cVitaDdsSourceIdentity source = VitaDdsMakeSourceIdentity(
			"ux0:/data/Amnesia/entities/door.dds", 699192, 1234567);
		const cVitaDdsSourceIdentity same = VitaDdsMakeSourceIdentity(
			"ux0:/data/Amnesia/entities/door.dds", 699192, 1234567);
		const cVitaDdsSourceIdentity changed = VitaDdsMakeSourceIdentity(
			"ux0:/data/Amnesia/entities/door.dds", 699193, 1234567);
		Check(source.mlPathHash != 0 &&
			VitaDdsSourceIdentitiesEqual(source, same) &&
			!VitaDdsSourceIdentitiesEqual(source, changed),
			"cache identity binds canonical path, file size and modification time");
		Check(VitaDdsCacheKey(source, 2) == VitaDdsCacheKey(same, 2) &&
			VitaDdsCacheKey(source, 2) != VitaDdsCacheKey(source, 1) &&
			VitaDdsCacheKey(source, 2) != VitaDdsCacheKey(changed, 2),
			"cache filenames are deterministic and quality/stat specific");

		cVitaDdsMipSlice slice = { 2, 256, 256, 32768, 655488,
			eVitaDdsBlockFormat_BC1 };
		cVitaDdsCacheMetadata metadata;
		metadata.mlDownscaleLevel = 2;
		metadata.mlSourceMipLevelCount = 11;
		metadata.mlWidth = slice.mlWidth;
		metadata.mlHeight = slice.mlHeight;
		metadata.mFormat = slice.mFormat;
		metadata.mlPayloadHash = UINT64_C(0x123456789abcdef0);
		metadata.mSource = source;
		unsigned char envelope[kVitaDdsCacheEnvelopeByteSize];
		Check(VitaDdsEncodeCacheEnvelope(metadata, envelope,
			sizeof(envelope)), "valid cache metadata encodes");
		cVitaDdsCacheMetadata decoded;
		Check(VitaDdsDecodeCacheEnvelopeForSource(envelope,
			sizeof(envelope), source, 2, decoded) &&
			decoded.mlWidth == slice.mlWidth &&
			decoded.mlSourceMipLevelCount == 11,
			"cache metadata validates from source stat identity alone");
		Check(!VitaDdsDecodeCacheEnvelopeForSource(envelope,
			sizeof(envelope), changed, 2, decoded) &&
			!VitaDdsDecodeCacheEnvelopeForSource(envelope,
				sizeof(envelope), source, 1, decoded),
			"stat-only validation rejects stale identities and quality levels");
		Check(VitaDdsDecodeCacheEnvelope(envelope, sizeof(envelope), source,
			2, slice, 11, decoded) &&
			decoded.mlPayloadHash == metadata.mlPayloadHash &&
			VitaDdsSourceIdentitiesEqual(decoded.mSource, source),
			"cache metadata round-trips against its exact source identity");
		Check(!VitaDdsDecodeCacheEnvelope(envelope, sizeof(envelope), changed,
			2, slice, 11, decoded) &&
			!VitaDdsDecodeCacheEnvelope(envelope, sizeof(envelope), source,
				1, slice, 11, decoded) &&
			!VitaDdsDecodeCacheEnvelope(envelope, sizeof(envelope), source,
				2, slice, 10, decoded),
			"stale source, quality and mip-layout cache identities are rejected");
		const unsigned char original = envelope[64];
		envelope[64] ^= 1;
		Check(!VitaDdsDecodeCacheEnvelope(envelope, sizeof(envelope), source,
			2, slice, 11, decoded), "tampered cache metadata hash is rejected");
		envelope[64] = original;
		Check(!VitaDdsDecodeCacheEnvelope(envelope, sizeof(envelope) - 1,
			source, 2, slice, 11, decoded),
			"a truncated cache envelope is rejected");
	}

	void TestRuntimeWiring()
	{
		const std::string reader = ReadFile(HPL2_VITA_DDS_READER_SOURCE_PATH);
		const std::string manager = ReadFile(HPL2_TEXTURE_MANAGER_SOURCE_PATH);
		Check(reader.find("VitaDdsInspectFile") != std::string::npos &&
			reader.find("VitaDdsLoadSelectedMip") != std::string::npos &&
			reader.find("VitaDdsLoadPreferredSelectedMip") !=
				std::string::npos &&
			reader.find("VitaDdsWriteSelectedMipCacheFile") !=
				std::string::npos &&
			reader.find("textures-v1/") != std::string::npos,
			"runtime exposes inspection, cache-first reading and cache writing");
		Check(reader.find("SeekToSlice") != std::string::npos &&
			reader.find("fread(pData->mpData, 1, aSlice.mlByteSize") !=
				std::string::npos && reader.find("ilLoad") == std::string::npos,
			"direct loading seeks to and reads only the selected compressed mip");
		Check(reader.find("HashSlice") == std::string::npos &&
			reader.find("copied and hashed in one pass") != std::string::npos,
			"cache creation hashes while copying instead of rereading source payload");
		Check(reader.find("asSourcePath == asDestinationPath") !=
				std::string::npos &&
			reader.find("VitaDdsDecodeCacheEnvelope") != std::string::npos &&
			reader.find("metadata.mlPayloadHash") != std::string::npos,
			"cache writing protects the source and validates identity and payload");
		const std::string::size_type sourceRead = reader.find(
			"pBitmap = ReadSliceBitmap(pSource, slice");
		const std::string::size_type lazyPersist = reader.find(
			"TryPersistSelectedMipCache", sourceRead);
		Check(sourceRead != std::string::npos &&
			lazyPersist != std::string::npos && sourceRead < lazyPersist &&
			reader.find("IsCustomStoryTexture(asSourcePath)") !=
				std::string::npos &&
			reader.find("WriteCacheFromSelectedPayload") != std::string::npos &&
			reader.find("asCachePath + _W(\".tmp\")") != std::string::npos &&
			reader.find("EnsureTextureCacheDirectories") != std::string::npos &&
			reader.find("rename(cString::To8Char(temporaryPath)") !=
				std::string::npos,
			"a Custom Story cache miss persists the already-read mip through a validated temporary");
		Check(reader.find("(void)TryPersistSelectedMipCache") !=
				std::string::npos &&
			reader.find("pExisting = VitaDdsLoadSelectedMipCache(asSourcePath, asCachePath") !=
				std::string::npos,
			"lazy cache failure cannot discard the loaded bitmap and valid peers win");
		const std::string::size_type preferred = reader.find(
			"cBitmap* VitaDdsLoadPreferredSelectedMip");
		const std::string::size_type statIdentity = reader.find(
			"VitaDdsGetSourceStatIdentity", preferred);
		const std::string::size_type fastCache = reader.find(
			"TryLoadCacheForIdentity", statIdentity);
		const std::string::size_type sourceOpen = reader.find(
			"TryOpenAndInspect", fastCache);
		Check(preferred != std::string::npos &&
			statIdentity != std::string::npos && fastCache != std::string::npos &&
			sourceOpen != std::string::npos && statIdentity < fastCache &&
			fastCache < sourceOpen &&
			reader.find("VitaDdsDecodeCacheEnvelopeForSource") !=
				std::string::npos,
			"preferred loading validates a stat-derived cache before source fopen");
		Check(reader.find("cacheStatus == eCacheLoadStatus_Invalid") !=
				std::string::npos &&
			reader.find("cPlatform::RemoveFile(cachePath)") != std::string::npos &&
			reader.find("return temporaryValidated && cPlatform::FileExists") !=
				std::string::npos,
			"invalid hits are discarded and validated temporaries are not reread after rename");

		const std::string::size_type direct =
			manager.find("VitaDdsLoadPreferredSelectedMip");
		const std::string::size_type fallback =
			manager.find("mpBitmapLoaderHandler->LoadBitmap(sPath,0)", direct);
		Check(manager.find("#ifdef HPL2_VITA") != std::string::npos &&
			manager.find("aType != eTextureType_2D") != std::string::npos &&
			manager.find("Strict ordinary Custom Story DDS") !=
				std::string::npos,
			"fast loading is Vita-only and permits strictly validated custom 2D DDS");
		Check(direct != std::string::npos && fallback != std::string::npos &&
			direct < fallback &&
			manager.find("if(pBmp == NULL)", direct) < fallback,
			"every direct-loader rejection falls through to the established loader");
		Check(manager.find("bVitaSelectedDdsMip ? false : abUseMipMaps") !=
				std::string::npos &&
			manager.find("bVitaSelectedDdsMip ? 0 : alTextureSizeLevel") !=
				std::string::npos,
			"a preselected bilinear level cannot be downscaled twice or sample mips");
	}
}

int main()
{
	TestValidRetailLayouts();
	TestMalformedAndUnusualFilesFallBack();
	TestCompactHeaderRoundTrip();
	TestCacheIdentityAndEnvelope();
	TestRuntimeWiring();
	if(gFailures != 0)
	{
		std::cerr << gFailures << " Vita direct-DDS test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita direct-DDS tests passed\n";
	return EXIT_SUCCESS;
}
