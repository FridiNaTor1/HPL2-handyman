#include "resources/VitaMapCachePolicy.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

#ifndef HPL2_WORLD_LOADER_SOURCE_PATH
#error HPL2_WORLD_LOADER_SOURCE_PATH must identify WorldLoaderHplMap.cpp
#endif

namespace {

	int gFailures = 0;

	void Check(bool abCondition, const char* apMessage)
	{
		if(abCondition) return;
		std::fprintf(stderr, "FAIL: %s\n", apMessage);
		++gFailures;
	}

	std::string ReadFile(const char* apPath)
	{
		std::ifstream input(apPath, std::ios::in | std::ios::binary);
		std::ostringstream contents;
		contents << input.rdbuf();
		Check(input.good() || input.eof(),
			"WorldLoaderHplMap.cpp can be read");
		return contents.str();
	}

	std::string FunctionBody(const std::string& aSource,
		const char* apFunction, const char* apNextFunction)
	{
		const std::string::size_type begin = aSource.find(apFunction);
		if(begin == std::string::npos) return std::string();
		const std::string::size_type end = aSource.find(apNextFunction, begin);
		if(end == std::string::npos) return std::string();
		return aSource.substr(begin, end - begin);
	}

	void TestPackedStaticMeshCpuImport()
	{
		using namespace hpl;
		static const uint32_t kVertexCount = 3;
		static const uint32_t kVertexStride = 72;
		static const uint32_t kIndexCount = 3;
		static const size_t kVertexBytes =
			static_cast<size_t>(kVertexCount) * kVertexStride;
		static const size_t kIndexBytes =
			static_cast<size_t>(kIndexCount) * 2u;
		unsigned char vertexStorage[kVertexBytes + 4];
		unsigned char indexStorage[kIndexBytes + 2];
		unsigned char* pVertices = vertexStorage;
		while((reinterpret_cast<uintptr_t>(pVertices) & 3u) == 0u)
			++pVertices;
		unsigned char* pIndices = indexStorage;
		while((reinterpret_cast<uintptr_t>(pIndices) & 1u) == 0u)
			++pIndices;
		std::memset(pVertices, 0x5a, kVertexBytes);
		const uint32_t positionBits[kVertexCount][4] = {
			{ UINT32_C(0x00000000), UINT32_C(0x80000000),
			  UINT32_C(0x3f800000), UINT32_C(0x7fc01234) },
			{ UINT32_C(0xbf800000), UINT32_C(0x40000000),
			  UINT32_C(0x40400000), UINT32_C(0x3f800000) },
			{ UINT32_C(0x00800000), UINT32_C(0x00000001),
			  UINT32_C(0x7f800000), UINT32_C(0xff800000) }
		};
		for(uint32_t vertex = 0; vertex < kVertexCount; ++vertex)
		{
			for(uint32_t component = 0; component < 4; ++component)
				VitaMapCacheWriteU32(pVertices + vertex * kVertexStride +
					component * 4u, positionBits[vertex][component]);
		}
		pIndices[0] = 0; pIndices[1] = 0;
		pIndices[2] = 1; pIndices[3] = 0;
		pIndices[4] = 2; pIndices[5] = 0;

		Check(VitaMapCachePackedStaticMeshStreamsAreValid(pVertices,
			kVertexBytes, kVertexCount, kVertexStride, pIndices, kIndexBytes,
			kIndexCount),
			"unaligned canonical vertex/index cache streams validate safely");
		float positions[kVertexCount * 4];
		uint16_t packedIndices[kIndexCount];
		uint32_t cpuIndices[kIndexCount];
		std::memset(positions, 0xcc, sizeof(positions));
		std::memset(packedIndices, 0xcc, sizeof(packedIndices));
		std::memset(cpuIndices, 0xcc, sizeof(cpuIndices));
		Check(VitaMapCacheCopyPackedStaticMeshCpuData(pVertices,
			kVertexBytes, kVertexCount, kVertexStride, pIndices, kIndexBytes,
			kIndexCount, positions, kVertexCount * 4, packedIndices,
			kIndexCount, cpuIndices, kIndexCount),
			"packed cache import extracts bounded CPU positions and indices");
		bool positionsMatch = true;
		for(uint32_t vertex = 0; vertex < kVertexCount; ++vertex)
		{
			for(uint32_t component = 0; component < 4; ++component)
			{
				uint32_t copiedBits = 0;
				std::memcpy(&copiedBits,
					&positions[vertex * 4u + component], sizeof(copiedBits));
				positionsMatch = positionsMatch &&
					copiedBits == positionBits[vertex][component];
			}
		}
		Check(positionsMatch,
			"position extraction preserves every float bit, including NaN and -0");
		Check(packedIndices[0] == 0 && packedIndices[1] == 1 &&
			packedIndices[2] == 2 && cpuIndices[0] == 0 &&
			cpuIndices[1] == 1 && cpuIndices[2] == 2,
			"one validated little-endian index stream feeds native U16 and CPU U32 data");

		float rejectedPositions[kVertexCount * 4];
		uint16_t rejectedPacked[kIndexCount];
		uint32_t rejectedCpu[kIndexCount];
		std::memset(rejectedPositions, 0xa5, sizeof(rejectedPositions));
		std::memset(rejectedPacked, 0xa5, sizeof(rejectedPacked));
		std::memset(rejectedCpu, 0xa5, sizeof(rejectedCpu));
		float originalPositions[kVertexCount * 4];
		uint16_t originalPacked[kIndexCount];
		uint32_t originalCpu[kIndexCount];
		std::memcpy(originalPositions, rejectedPositions,
			sizeof(originalPositions));
		std::memcpy(originalPacked, rejectedPacked, sizeof(originalPacked));
		std::memcpy(originalCpu, rejectedCpu, sizeof(originalCpu));
		pIndices[4] = 3;
		Check(!VitaMapCacheCopyPackedStaticMeshCpuData(pVertices,
			kVertexBytes, kVertexCount, kVertexStride, pIndices, kIndexBytes,
			kIndexCount, rejectedPositions, kVertexCount * 4, rejectedPacked,
			kIndexCount, rejectedCpu, kIndexCount),
			"an out-of-range unaligned index rejects the packed import");
		Check(std::memcmp(rejectedPositions, originalPositions,
				sizeof(rejectedPositions)) == 0 &&
			std::memcmp(rejectedPacked, originalPacked,
				sizeof(rejectedPacked)) == 0 &&
			std::memcmp(rejectedCpu, originalCpu, sizeof(rejectedCpu)) == 0,
			"invalid packed input fails before any CPU destination changes");
		pIndices[4] = 2;
		Check(!VitaMapCacheCopyPackedStaticMeshCpuData(pVertices,
			kVertexBytes - 1u, kVertexCount, kVertexStride, pIndices,
			kIndexBytes, kIndexCount, rejectedPositions, kVertexCount * 4,
			rejectedPacked, kIndexCount, rejectedCpu, kIndexCount) &&
			!VitaMapCacheCopyPackedStaticMeshCpuData(pVertices,
				kVertexBytes, kVertexCount, kVertexStride, pIndices,
				kIndexBytes, kIndexCount, rejectedPositions,
				kVertexCount * 4 - 1u, rejectedPacked, kIndexCount,
				rejectedCpu, kIndexCount),
			"truncated streams and undersized destinations are rejected up front");
		Check(std::memcmp(rejectedPositions, originalPositions,
				sizeof(rejectedPositions)) == 0 &&
			std::memcmp(rejectedPacked, originalPacked,
				sizeof(rejectedPacked)) == 0 &&
			std::memcmp(rejectedCpu, originalCpu, sizeof(rejectedCpu)) == 0,
			"capacity failures also leave every destination unchanged");
	}

	void TestWorldLoaderIntegration()
	{
		const std::string source = ReadFile(HPL2_WORLD_LOADER_SOURCE_PATH);
		Check(!source.empty(), "world-loader source policy has input");

		const std::string load = FunctionBody(source,
			"void cWorldLoaderHplMap::LoadCacheFile",
			"void cWorldLoaderHplMap::SaveCacheFile");
		const std::string::size_type writableLoad =
			load.find("LoadVitaCacheFile(asFile)");
		const std::string::size_type adjacentLoad =
			load.find("cString::SetFileExtW(asFile, msCacheFileExt)");
		Check(writableLoad != std::string::npos &&
			adjacentLoad != std::string::npos && writableLoad < adjacentLoad,
			"the writable Vita cache is tried before the adjacent cache fallback");

		const std::string save = FunctionBody(source,
			"void cWorldLoaderHplMap::SaveCacheFile",
			"void cWorldLoaderHplMap::LoadFileIndicies");
		Check(save.find("SaveVitaCacheFile(asFile);") != std::string::npos,
			"Vita map loads route cache creation to the writable format");
		const std::string vitaSave = FunctionBody(source,
			"void cWorldLoaderHplMap::SaveVitaCacheFile",
			"void cWorldLoaderHplMap::LoadCacheFile");
		Check(vitaSave.find("VitaMapCachePromote(temporaryPath, cachePath)") !=
				std::string::npos &&
			vitaSave.find("VitaMapCacheWriteChunk") != std::string::npos,
			"cache publication is transactional and every payload is chunked");
		Check(vitaSave.find("RemoveFile(asFile)") == std::string::npos &&
			vitaSave.find("rename(asFile") == std::string::npos,
			"writable cache creation never mutates the source map");
		Check(vitaSave.find("VitaMapCacheCanStartWrite") != std::string::npos &&
			vitaSave.find("VitaMapCacheRememberWriteFailure") !=
				std::string::npos,
			"cache writes enforce free-space policy and session backoff");

		Check(source.find("deflateInit(&stream, Z_BEST_SPEED)") !=
				std::string::npos &&
			source.find("inflateInit(&mInflateStream)") != std::string::npos &&
			source.find("inflateReset(&mInflateStream)") != std::string::npos &&
			source.find("kVitaMapCacheStreamBlockSize") != std::string::npos &&
			source.find("compress2(") == std::string::npos &&
			source.find("uncompress(") == std::string::npos,
			"chunk compression is bounded and inflation state is reused per load");
		Check(source.find("unsigned char input[kVitaMapCacheStreamBlockSize]") ==
				std::string::npos &&
			source.find("unsigned char output[kVitaMapCacheStreamBlockSize]") ==
				std::string::npos &&
			source.find("cVitaMapCacheStreamScratch") != std::string::npos,
			"streaming scratch storage is heap-backed rather than a large Vita stack frame");
		const std::string preflight = FunctionBody(source,
			"bool VitaMapCacheValidateFile", "bool VitaMapCacheAddString");
		Check(preflight.find("abPreflightPayload") != std::string::npos &&
			preflight.find("VitaMapCachePreflightChunk") != std::string::npos &&
			preflight.find("VitaMapCacheReadChunk") == std::string::npos &&
			preflight.find("inflate(") == std::string::npos,
			"exceptional recovery can preflight compressed chunks without inflating them twice");
		const std::string readChunk = FunctionBody(source,
			"bool VitaMapCacheReadChunk", "bool VitaMapCachePreflightChunk");
		Check(readChunk.find("aScratch.BeginInflate()") != std::string::npos &&
			readChunk.find("z_stream stream") == std::string::npos &&
			readChunk.find("inflateEnd(") == std::string::npos,
			"successive cache chunks reuse one lazily allocated inflate stream");
		const std::string vitaLoad = FunctionBody(source,
			"bool cWorldLoaderHplMap::LoadVitaCacheFile",
			"void cWorldLoaderHplMap::SaveVitaCacheFile");
		Check(vitaLoad.find("validation, false") != std::string::npos &&
			vitaLoad.find("validation, true") != std::string::npos &&
			vitaLoad.find("fstat(fileno(pFile)") != std::string::npos &&
			vitaLoad.find("const int trailing = fgetc(pFile)") !=
				std::string::npos,
			"the authoritative cache is bounded and validated during one payload pass while recovery candidates retain preflight");
		Check(source.find("LoadVitaMeshBodyCacheChunk") != std::string::npos &&
			source.find("LoadVitaShapeBodyCacheChunk") != std::string::npos &&
			source.find("LoadVitaStaticMeshCacheChunk") != std::string::npos,
			"all three cache payload kinds have explicit bounded loaders");
		const std::string staticMeshLoad = FunctionBody(source,
			"bool cWorldLoaderHplMap::LoadVitaStaticMeshCacheChunk",
			"bool cWorldLoaderHplMap::LoadVitaCacheFile");
		Check(staticMeshLoad.find("CompileStaticCacheData(pVertices") !=
				std::string::npos &&
			staticMeshLoad.find("ReadBytes(indexBytes, pIndices)") !=
				std::string::npos,
			"static cache meshes pass the exact packed streams to the native importer");
		Check(staticMeshLoad.find("CreateElementArray(") == std::string::npos &&
			staticMeshLoad.find("ResizeArray(") == std::string::npos &&
			staticMeshLoad.find("cVitaGxmForwardVertex packed") ==
				std::string::npos &&
			staticMeshLoad.find("pVtxBuffer->Compile(0)") == std::string::npos,
			"cache loads no longer deinterleave five arrays and repack them");
		const std::string::size_type nativeCompile =
			staticMeshLoad.find("CompileStaticCacheData(pVertices");
		const std::string::size_type meshCreation =
			staticMeshLoad.find("cMesh* pMesh =");
		const std::string::size_type releaseCpu =
			staticMeshLoad.find("ReleaseStaticCpuVertexData()");
		Check(nativeCompile != std::string::npos &&
			meshCreation != std::string::npos && releaseCpu != std::string::npos &&
			nativeCompile < meshCreation && meshCreation < releaseCpu,
			"native import precedes entity construction and CPU positions survive until bounds compile");

		const std::string staticLoad = FunctionBody(source,
			"void cWorldLoaderHplMap::LoadStaticObjects",
			"static bool SortStaticSubMeshesForMeshes");
		Check(staticLoad.find("STLDeleteAll(mlstStaticShapeBodies)") ==
			std::string::npos,
			"primitive collider descriptions survive until cache serialization");

		const std::string loadWorld = FunctionBody(source,
			"cWorld* cWorldLoaderHplMap::LoadWorld",
			"static void* GetVertexBufferWithFormat");
		Check(loadWorld.find("LoadFileIndicies(pXmlContents)") <
			loadWorld.find("LoadCacheFile(asFile)"),
			"Vita static-object dependencies are available before cache lookup");
		Check(source.find("VitaMapCacheBuildDependencyFingerprint") !=
				std::string::npos &&
			source.find("VitaMapCacheHashFileWithScratch(path.c_str(), fileSize") !=
				std::string::npos &&
			source.find("VitaMapCacheHashU64(hash, contentHash)") !=
				std::string::npos,
			"cache identity fingerprints map contents and static-mesh dependencies");
		Check(vitaSave.find("maximumBlobSize") != std::string::npos &&
			vitaSave.find("SaveMeshShapeToBuffer(") != std::string::npos &&
			vitaSave.find("&payload, maximumBlobSize") != std::string::npos,
			"Newton mesh serialization is bounded before cache-buffer growth");
		Check(source.find("VitaMapCacheValidateFile(temporaryPath") !=
				std::string::npos,
			"a valid fsynced temporary cache is recovered after interruption");
		Check(source.find("HPL2_NEWTON_SERIALIZATION_CACHE_ABI != 231") !=
				std::string::npos,
			"the writable cache format is compile-time tied to the Newton ABI");
	}

}

int main()
{
	using namespace hpl;
	TestPackedStaticMeshCpuImport();

	const cVitaMapCacheSourceIdentity source =
		VitaMapCacheMakeSourceIdentity(
			"ux0:data/Amnesia/game/maps/main/00_rainy_hall.map",
			UINT64_C(1234567), UINT64_C(1787654321),
			UINT64_C(0x123456789abcdef0), UINT64_C(0x0fedcba987654321));
	Check(source.mlPathHash != 0 && source.mlFileSize == 1234567,
		"source identity should include path and metadata");
	Check(source.mlContentHash == UINT64_C(0x123456789abcdef0) &&
		source.mlDependencyHash == UINT64_C(0x0fedcba987654321),
		"source identity should include content and dependency fingerprints");
	Check(VitaMapCacheMakeSourceIdentity(NULL, 1, 2, 3, 4).mlPathHash == 0,
		"null path should be rejected");
	Check(kVitaMapCacheFormatVersion == 3,
		"bounded lit-decal geometry requires cache format version 3");

	cVitaMapCacheHeader header;
	header.mlMeshBodyCount = 2;
	header.mlShapeBodyCount = 3;
	header.mlStaticMeshCount = 4;
	header.mlChunkCount = 9;
	header.mlFlags = kVitaMapCacheFlagFastPhysics |
		kVitaMapCacheFlagFastStatic;
	header.mSource = source;
	unsigned char headerBytes[kVitaMapCacheHeaderSize];
	Check(VitaMapCacheEncodeHeader(header, headerBytes,
		sizeof(headerBytes)), "valid header should encode");
	cVitaMapCacheHeader decoded;
	Check(VitaMapCacheDecodeHeader(headerBytes, sizeof(headerBytes), source,
		decoded) == eVitaMapCacheValidation_Valid,
		"valid header should round-trip");
	Check(decoded.mlFlags == 3 && decoded.mlMeshBodyCount == 2 &&
		decoded.mlShapeBodyCount == 3 && decoded.mlStaticMeshCount == 4 &&
		decoded.mlChunkCount == 9,
		"header fields should round-trip");

	unsigned char changed[kVitaMapCacheHeaderSize];
	std::memcpy(changed, headerBytes, sizeof(changed));
	changed[0] ^= 1;
	Check(VitaMapCacheDecodeHeader(changed, sizeof(changed), source,
		decoded) == eVitaMapCacheValidation_InvalidMagic,
		"changed magic should be rejected");
	std::memcpy(changed, headerBytes, sizeof(changed));
	VitaMapCacheWriteU32(changed + 8, kVitaMapCacheFormatVersion + 1);
	Check(VitaMapCacheDecodeHeader(changed, sizeof(changed), source,
		decoded) == eVitaMapCacheValidation_UnsupportedVersion,
		"future format should be rejected");
	std::memcpy(changed, headerBytes, sizeof(changed));
	VitaMapCacheWriteU32(changed + 16, 200);
	Check(VitaMapCacheDecodeHeader(changed, sizeof(changed), source,
		decoded) == eVitaMapCacheValidation_IncompatibleAbi,
		"incompatible Newton data should be rejected");
	std::memcpy(changed, headerBytes, sizeof(changed));
	changed[24] ^= 1;
	Check(VitaMapCacheDecodeHeader(changed, sizeof(changed), source,
		decoded) == eVitaMapCacheValidation_HashMismatch,
		"changed protected header should be rejected");
	cVitaMapCacheSourceIdentity other = source;
	++other.mlFileSize;
	Check(VitaMapCacheDecodeHeader(headerBytes, sizeof(headerBytes), other,
		decoded) == eVitaMapCacheValidation_SourceMismatch,
		"changed source should invalidate the cache");
	other = source;
	++other.mlDependencyHash;
	Check(VitaMapCacheDecodeHeader(headerBytes, sizeof(headerBytes), other,
		decoded) == eVitaMapCacheValidation_SourceMismatch,
		"changed static-mesh dependencies should invalidate the cache");

	cVitaMapCacheChunkHeader chunk;
	chunk.mType = eVitaMapCacheChunkType_StaticMesh;
	chunk.mlOrdinal = 7;
	chunk.mlUncompressedSize = 4096;
	chunk.mlStoredSize = 1024;
	const char payload[] = "validated payload";
	chunk.mlPayloadHash = VitaMapCacheFnv1a64(payload, sizeof(payload));
	const size_t payloadSplit = 5;
	uint64_t incrementalHash = VitaMapCacheFnv1a64Begin();
	incrementalHash = VitaMapCacheFnv1a64Update(incrementalHash, payload,
		payloadSplit);
	incrementalHash = VitaMapCacheFnv1a64Update(incrementalHash,
		payload + payloadSplit, sizeof(payload) - payloadSplit);
	Check(incrementalHash == chunk.mlPayloadHash,
		"streaming and contiguous payload hashes should match");
	unsigned char chunkBytes[kVitaMapCacheChunkHeaderSize];
	Check(VitaMapCacheEncodeChunkHeader(chunk, chunkBytes,
		sizeof(chunkBytes)), "valid chunk should encode");
	cVitaMapCacheChunkHeader decodedChunk;
	Check(VitaMapCacheDecodeChunkHeader(chunkBytes, sizeof(chunkBytes),
		decodedChunk) == eVitaMapCacheValidation_Valid,
		"valid chunk should round-trip");
	Check(decodedChunk.mType == eVitaMapCacheChunkType_StaticMesh &&
		decodedChunk.mlOrdinal == 7 &&
		decodedChunk.mlPayloadHash == chunk.mlPayloadHash,
		"chunk fields should round-trip");
	std::memcpy(changed, chunkBytes, sizeof(chunkBytes));
	VitaMapCacheWriteU32(changed + 8, kVitaMapCacheMaximumChunkSize + 1);
	Check(VitaMapCacheDecodeChunkHeader(changed, sizeof(chunkBytes),
		decodedChunk) == eVitaMapCacheValidation_HashMismatch,
		"changed chunk metadata should fail its integrity hash before allocation");
	VitaMapCacheWriteU64(changed + 24,
		VitaMapCacheFnv1a64(changed, 24));
	Check(VitaMapCacheDecodeChunkHeader(changed, sizeof(chunkBytes),
		decodedChunk) == eVitaMapCacheValidation_InvalidChunk,
		"oversized chunks should be rejected before allocation");

	Check(VitaMapCacheCanStartWrite(kVitaMapCacheMinimumFreeReserve +
		kVitaMapCacheMaximumFileSize) &&
		!VitaMapCacheCanStartWrite(kVitaMapCacheMinimumFreeReserve),
		"cache writes should retain a conservative free-space reserve");
	Check(VitaMapCacheFileGrowthFits(kVitaMapCacheMaximumFileSize - 1, 1) &&
		!VitaMapCacheFileGrowthFits(kVitaMapCacheMaximumFileSize, 1),
		"cache files should obey their total per-map budget");
	Check(VitaMapCacheDecodedGrowthFits(
		kVitaMapCacheMaximumDecodedSize - 1, 1) &&
		!VitaMapCacheDecodedGrowthFits(kVitaMapCacheMaximumDecodedSize, 1),
		"decoded cache payloads should obey their total per-map budget");

	char path[kVitaMapCacheMaximumPath];
	Check(VitaMapCacheBuildPath(source.mlPathHash, path, sizeof(path), false) &&
		std::string(path).find("ux0:data/Amnesia/cache/maps-v1/") == 0 &&
		std::string(path).find(".h2vm") != std::string::npos,
		"cache path should stay in the bounded writable namespace");
	Check(VitaMapCacheBuildPath(source.mlPathHash, path, sizeof(path), true) &&
		std::string(path).find(".h2vm.tmp") != std::string::npos,
		"temporary cache path should have a distinct suffix");
	Check(VitaMapCacheBuildBackupPath(source.mlPathHash, path, sizeof(path)) &&
		std::string(path).find(".h2vm.bak") != std::string::npos,
		"backup cache path should have a distinct transactional suffix");
	Check(VitaMapCacheVariantKey(source.mlPathHash, 0) !=
		VitaMapCacheVariantKey(source.mlPathHash,
			kVitaMapCacheFlagFastPhysics) &&
		VitaMapCacheVariantKey(source.mlPathHash,
			kVitaMapCacheFlagFastPhysics) != 0,
		"normal and fast-load cache variants should have distinct writable keys");
	char shortPath[8];
	Check(!VitaMapCacheBuildPath(source.mlPathHash, shortPath,
		sizeof(shortPath), false), "short path buffer should be rejected");

	TestWorldLoaderIntegration();

	if(gFailures != 0)
	{
		std::fprintf(stderr, "VitaMapCachePolicyTest: %d failure(s)\n",
			gFailures);
		return 1;
	}
	std::puts("VitaMapCachePolicyTest: passed");
	return 0;
}
