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

#include "resources/WorldLoaderHplMap.h"

#include "system/String.h"
#include "system/LowLevelSystem.h"
#include "system/Platform.h"

#include "resources/Resources.h"
#include "resources/MeshManager.h"
#include "resources/MaterialManager.h"
#include "resources/TextureManager.h"
#include "resources/LowLevelResources.h"
#include "resources/XmlDocument.h"
#include "resources/EngineFileLoading.h"
#include "resources/BinaryBuffer.h"
#include "resources/MapCacheCompression.h"
#if defined(HPL2_VITA)
#include "resources/FileSearcher.h"
#include "resources/VitaMapCachePolicy.h"
#endif

#include "scene/Scene.h"
#include "scene/World.h"
#include "scene/MeshEntity.h"
#include "scene/SubMeshEntity.h"
#include "scene/LightPoint.h"
#include "scene/LightSpot.h"
#include "scene/LightBox.h"
#include "scene/BillBoard.h"
#include "scene/SoundEntity.h"
#include "scene/ParticleSystem.h"
#include "scene/RenderableContainer_BoxTree.h"

#include "graphics/Graphics.h"
#include "graphics/Mesh.h"
#include "graphics/SubMesh.h"
#include "graphics/LowLevelGraphics.h"
#include "graphics/VertexBuffer.h"
#include "graphics/MeshCreator.h"

#if defined(HPL2_VITA)
#include "graphics/Material.h"
#include "graphics/MaterialType.h"
#include "graphics/VitaForwardDecalPolicy.h"
#include "impl/VertexBufferVitaGxm.h"
#include "impl/VitaGxmForwardMeshPolicy.h"
#include "impl/VitaGxmResourcePolicy.h"
#endif

#include "physics/Physics.h"
#include "physics/PhysicsWorld.h"
#include "physics/CollideShape.h"
#include "physics/PhysicsBody.h"

#include "math/Math.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#if defined(HPL2_VITA)
#include <psp2/io/devctl.h>
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/threadmgr/thread.h>
#endif
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

#if !defined(HPL2_NEWTON_SERIALIZATION_CACHE_ABI)
#error Vita writable map caches require an explicit Newton serialization ABI
#elif HPL2_NEWTON_SERIALIZATION_CACHE_ABI != 231
#error Vita writable map-cache ABI must be updated with the Newton dependency
#endif
#endif

namespace hpl {

#if defined(HPL2_VITA)
	namespace {
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		struct cVitaMapCpuSample
		{
			cVitaMapCpuSample() : mlWallClock(0), mbValid(false)
			{
				memset(&mSystem, 0, sizeof(mSystem));
				mSystem.size = sizeof(mSystem);
			}

			SceUInt64 mlWallClock;
			SceKernelSystemInfo mSystem;
			bool mbValid;
		};

		cVitaMapCpuSample CaptureVitaMapCpuSample()
		{
			cVitaMapCpuSample sample;
			sample.mlWallClock = sceKernelGetSystemTimeWide();
			sample.mbValid = sceKernelGetSystemInfo(&sample.mSystem) == 0;
			return sample;
		}

		void LogVitaMapCpuDelta(const tWString& asFile,
			const cVitaMapCpuSample& aStart)
		{
			const cVitaMapCpuSample end = CaptureVitaMapCpuSample();
			if(!aStart.mbValid || !end.mbValid ||
				end.mlWallClock <= aStart.mlWallClock)
			{
				Log("[vita-load-profile] CPU counters unavailable for '%s'.\n",
					cString::To8Char(cString::GetFileNameW(asFile)).c_str());
				return;
			}
			const SceUInt64 wall = end.mlWallClock - aStart.mlWallClock;
			unsigned int busyPercent[4] = {0, 0, 0, 0};
			unsigned int switches[4] = {0, 0, 0, 0};
			for(unsigned int cpu = 0; cpu < 4; ++cpu)
			{
				const SceUInt64 idle = end.mSystem.cpuInfo[cpu].idleClock >=
					aStart.mSystem.cpuInfo[cpu].idleClock
					? end.mSystem.cpuInfo[cpu].idleClock -
						aStart.mSystem.cpuInfo[cpu].idleClock : 0;
				const SceUInt64 busy = idle < wall ? wall - idle : 0;
				busyPercent[cpu] = static_cast<unsigned int>(
					(busy * 100u + wall / 2u) / wall);
				switches[cpu] = end.mSystem.cpuInfo[cpu].threadSwitchCount -
					aStart.mSystem.cpuInfo[cpu].threadSwitchCount;
			}
			Log("[vita-load-profile] '%s': wall=%llu us active-mask=0x%08X "
				"busy user0/user1/user2/system=%u/%u/%u/%u%% "
				"switches=%u/%u/%u/%u.\n",
				cString::To8Char(cString::GetFileNameW(asFile)).c_str(),
				static_cast<unsigned long long>(wall),
				static_cast<unsigned int>(end.mSystem.activeCpuMask),
				busyPercent[0], busyPercent[1], busyPercent[2], busyPercent[3],
				switches[0], switches[1], switches[2], switches[3]);
		}
#endif

		class cVitaMapCacheStreamScratch
		{
		public:
			cVitaMapCacheStreamScratch()
				: mpInput(static_cast<unsigned char*>(
					malloc(kVitaMapCacheStreamBlockSize))),
				  mpOutput(static_cast<unsigned char*>(
					malloc(kVitaMapCacheStreamBlockSize))),
				  mbInflateInitialized(false)
			{
				memset(&mInflateStream, 0, sizeof(mInflateStream));
			}

			~cVitaMapCacheStreamScratch()
			{
				if(mbInflateInitialized) inflateEnd(&mInflateStream);
				free(mpInput);
				free(mpOutput);
			}

			bool IsValid() const
			{
				return mpInput != NULL && mpOutput != NULL;
			}

			z_stream* BeginInflate()
			{
				if(mbInflateInitialized)
				{
					if(inflateReset(&mInflateStream) != Z_OK)
					{
						inflateEnd(&mInflateStream);
						mbInflateInitialized = false;
						memset(&mInflateStream, 0, sizeof(mInflateStream));
					}
				}
				if(!mbInflateInitialized)
				{
					if(inflateInit(&mInflateStream) != Z_OK) return NULL;
					mbInflateInitialized = true;
				}

				// inflateReset deliberately retains zlib's allocated state. Clear the
				// caller-owned cursors so a new cache chunk can never inherit input or
				// output pointers from the preceding stream.
				mInflateStream.next_in = Z_NULL;
				mInflateStream.avail_in = 0;
				mInflateStream.next_out = Z_NULL;
				mInflateStream.avail_out = 0;
				return &mInflateStream;
			}

			unsigned char* mpInput;
			unsigned char* mpOutput;

		private:
			z_stream mInflateStream;
			bool mbInflateInitialized;

			cVitaMapCacheStreamScratch(
				const cVitaMapCacheStreamScratch&);
			cVitaMapCacheStreamScratch& operator=(
				const cVitaMapCacheStreamScratch&);
		};

		bool VitaMapCacheHashFileWithScratch(const char* apPath,
			uint64_t alExpectedSize, unsigned char* apScratch,
			size_t alScratchSize, uint64_t& alHash)
		{
			alHash = 0;
			if(apPath == NULL || apPath[0] == '\0' || apScratch == NULL ||
				alScratchSize == 0)
				return false;
			FILE* pFile = fopen(apPath, "rb");
			if(pFile == NULL) return false;
			uint64_t hash = VitaMapCacheFnv1a64Begin();
			uint64_t bytesRead = 0;
			bool success = true;
			for(;;)
			{
				const size_t amount = fread(apScratch, 1, alScratchSize, pFile);
				if(amount != 0)
				{
					if(bytesRead > UINT64_MAX - static_cast<uint64_t>(amount))
					{
						success = false;
						break;
					}
					hash = VitaMapCacheFnv1a64Update(hash, apScratch, amount);
					bytesRead += static_cast<uint64_t>(amount);
				}
				if(amount != alScratchSize)
				{
					success = ferror(pFile) == 0;
					break;
				}
			}
			if(fclose(pFile) != 0) success = false;
			if(!success || bytesRead != alExpectedSize) return false;
			alHash = hash;
			return true;
		}

		bool VitaMapCacheHashFile(const char* apPath, uint64_t alExpectedSize,
			uint64_t& alHash)
		{
			cVitaMapCacheStreamScratch scratch;
			if(!scratch.IsValid()) return false;
			return VitaMapCacheHashFileWithScratch(apPath, alExpectedSize,
				scratch.mpInput, kVitaMapCacheStreamBlockSize, alHash);
		}

		uint64_t VitaMapCacheHashU64(uint64_t alHash, uint64_t alValue)
		{
			unsigned char bytes[8];
			VitaMapCacheWriteU64(bytes, alValue);
			return VitaMapCacheFnv1a64Update(alHash, bytes, sizeof(bytes));
		}

		uint64_t VitaMapCacheHashString(uint64_t alHash,
			const tString& asValue)
		{
			alHash = VitaMapCacheHashU64(alHash,
				static_cast<uint64_t>(asValue.size()));
			return VitaMapCacheFnv1a64Update(alHash, asValue.data(),
				asValue.size());
		}

		bool VitaMapCacheReserveBuffer(cBinaryBuffer& aBuffer,
			size_t alRequiredSize)
		{
			if(alRequiredSize == 0 ||
				alRequiredSize > kVitaMapCacheMaximumChunkSize)
				return false;
			if(aBuffer.GetDataPointer() != NULL &&
				aBuffer.GetReservedSize() >= alRequiredSize)
				return true;

			// cBinaryBuffer starts with a small best-effort allocation but does
			// not expose whether that constructor allocation succeeded. Force an
			// actual Reserve call if its pointer is NULL, even when its recorded
			// capacity would otherwise appear sufficient.
			size_t reserveSize = alRequiredSize;
			if(reserveSize <= aBuffer.GetReservedSize())
			{
				if(aBuffer.GetReservedSize() >= kVitaMapCacheMaximumChunkSize)
					return false;
				reserveSize = aBuffer.GetReservedSize() + 1;
			}
			return aBuffer.Reserve(reserveSize) &&
				aBuffer.GetDataPointer() != NULL &&
				aBuffer.GetReservedSize() >= alRequiredSize;
		}

		bool VitaMapCacheBuildDependencyFingerprint(cFileSearcher* apSearcher,
			const tStringVec& avStaticObjectFiles, uint64_t& alFingerprint)
		{
			alFingerprint = 0;
			if(apSearcher == NULL ||
				avStaticObjectFiles.size() > kVitaMapCacheMaximumObjectCount)
				return false;
			cVitaMapCacheStreamScratch scratch;
			if(!scratch.IsValid()) return false;
			uint64_t hash = VitaMapCacheHashU64(VitaMapCacheFnv1a64Begin(),
				static_cast<uint64_t>(avStaticObjectFiles.size()));
			for(size_t index = 0; index < avStaticObjectFiles.size(); ++index)
			{
				const tString reference = cString::ReplaceCharTo(
					avStaticObjectFiles[index], "\\", "/");
				hash = VitaMapCacheHashString(hash, reference);
				const tWString resolved = apSearcher->GetFilePath(reference);
				if(resolved.empty())
					return false;

				const tWString fullPath = cPlatform::GetFullFilePath(resolved);
				const tString path = cString::ReplaceCharTo(
					cString::To8Char(fullPath.empty() ? resolved : fullPath),
					"\\", "/");
				hash = VitaMapCacheHashU64(hash, 1);
				hash = VitaMapCacheHashString(hash, path);
				struct stat info;
				if(stat(path.c_str(), &info) != 0 || info.st_size < 0 ||
					info.st_mtime < 0)
					return false;
				const uint64_t fileSize = static_cast<uint64_t>(info.st_size);
				uint64_t contentHash = 0;
				if(!VitaMapCacheHashFileWithScratch(path.c_str(), fileSize,
					scratch.mpInput, kVitaMapCacheStreamBlockSize, contentHash))
					return false;
				struct stat after;
				if(stat(path.c_str(), &after) != 0 ||
					after.st_size != info.st_size ||
					after.st_mtime != info.st_mtime)
					return false;
				hash = VitaMapCacheHashU64(hash, fileSize);
				hash = VitaMapCacheHashU64(hash,
					static_cast<uint64_t>(after.st_mtime));
				hash = VitaMapCacheHashU64(hash, contentHash);
			}
			alFingerprint = hash;
			return alFingerprint != 0;
		}

		bool VitaMapCacheGetSourceIdentity(const tWString& asFile,
			uint64_t alDependencyHash,
			cVitaMapCacheSourceIdentity& aIdentity)
		{
			const tWString fullPath = cPlatform::GetFullFilePath(asFile);
			const tString path = cString::To8Char(
				fullPath.empty() ? asFile : fullPath);
			struct stat before;
			if(path.empty() || alDependencyHash == 0 ||
				stat(path.c_str(), &before) != 0 || before.st_size < 0 ||
				before.st_mtime < 0)
				return false;
			uint64_t contentHash = 0;
			if(!VitaMapCacheHashFile(path.c_str(),
				static_cast<uint64_t>(before.st_size), contentHash))
				return false;
			struct stat after;
			if(stat(path.c_str(), &after) != 0 ||
				after.st_size != before.st_size ||
				after.st_mtime != before.st_mtime)
				return false;
			aIdentity = VitaMapCacheMakeSourceIdentity(path.c_str(),
				static_cast<uint64_t>(after.st_size),
				static_cast<uint64_t>(after.st_mtime), contentHash,
				alDependencyHash);
			return aIdentity.mlPathHash != 0;
		}

		bool VitaMapCacheQueryAvailableBytes(uint64_t& alAvailableBytes)
		{
			SceIoDevInfo info;
			memset(&info, 0, sizeof(info));
			if(sceIoDevctl("ux0:", 0x3001, NULL, 0, &info,
				static_cast<int>(sizeof(info))) < 0 || info.free_size < 0)
				return false;
			alAvailableBytes = static_cast<uint64_t>(info.free_size);
			return true;
		}

		static uint64_t gvVitaMapCacheFailedWrites[32] = { 0 };
		static size_t glVitaMapCacheFailedWriteCount = 0;
		static size_t glVitaMapCacheFailedWriteCursor = 0;

		uint64_t VitaMapCacheWriteAttemptKey(
			const cVitaMapCacheSourceIdentity& aSource, uint32_t alFlags)
		{
			uint64_t key = VitaMapCacheVariantKey(aSource.mlPathHash, alFlags);
			key = VitaMapCacheHashU64(key, aSource.mlContentHash);
			return VitaMapCacheHashU64(key, aSource.mlDependencyHash);
		}

		bool VitaMapCacheWritePreviouslyFailed(uint64_t alKey)
		{
			for(size_t index = 0; index < glVitaMapCacheFailedWriteCount;
				++index)
			{
				if(gvVitaMapCacheFailedWrites[index] == alKey) return true;
			}
			return false;
		}

		void VitaMapCacheRememberWriteFailure(uint64_t alKey)
		{
			if(alKey == 0 || VitaMapCacheWritePreviouslyFailed(alKey)) return;
			if(glVitaMapCacheFailedWriteCount <
				sizeof(gvVitaMapCacheFailedWrites) /
					sizeof(gvVitaMapCacheFailedWrites[0]))
			{
				gvVitaMapCacheFailedWrites[glVitaMapCacheFailedWriteCount++] =
					alKey;
				return;
			}
			gvVitaMapCacheFailedWrites[glVitaMapCacheFailedWriteCursor] = alKey;
			glVitaMapCacheFailedWriteCursor =
				(glVitaMapCacheFailedWriteCursor + 1) %
				(sizeof(gvVitaMapCacheFailedWrites) /
					sizeof(gvVitaMapCacheFailedWrites[0]));
		}

		bool VitaMapCacheEnsureDirectories()
		{
			const tWString cacheRoot = _W("ux0:data/Amnesia/cache/");
			const tWString mapRoot =
				_W("ux0:data/Amnesia/cache/maps-v1/");
			if(!cPlatform::FolderExists(cacheRoot) &&
				!cPlatform::CreateFolder(cacheRoot))
				return false;
			return cPlatform::FolderExists(mapRoot) ||
				cPlatform::CreateFolder(mapRoot);
		}

		bool VitaMapCacheFlushFile(FILE* apFile)
		{
			if(apFile == NULL || fflush(apFile) != 0) return false;
			return fsync(fileno(apFile)) == 0;
		}

		bool VitaMapCacheWriteBytes(FILE* apFile, const void* apData,
			size_t alSize)
		{
			return apFile != NULL && apData != NULL && alSize > 0 &&
				fwrite(apData, 1, alSize, apFile) == alSize;
		}

		bool VitaMapCacheReadBytes(FILE* apFile, void* apData, size_t alSize)
		{
			return apFile != NULL && apData != NULL && alSize > 0 &&
				fread(apData, 1, alSize, apFile) == alSize;
		}

		bool VitaMapCacheWriteChunk(FILE* apFile,
			eVitaMapCacheChunkType aType, uint32_t alOrdinal,
			cBinaryBuffer& aBuffer, cVitaMapCacheStreamScratch& aScratch)
		{
			if(!aScratch.IsValid() || aBuffer.GetSize() == 0 ||
				aBuffer.GetSize() > kVitaMapCacheMaximumChunkSize)
				return false;
			const long headerOffset = ftell(apFile);
			unsigned char emptyHeader[kVitaMapCacheChunkHeaderSize];
			memset(emptyHeader, 0, sizeof(emptyHeader));
			if(headerOffset < 0 ||
				!VitaMapCacheFileGrowthFits(
					static_cast<uint64_t>(headerOffset), sizeof(emptyHeader)) ||
				!VitaMapCacheWriteBytes(apFile, emptyHeader,
				sizeof(emptyHeader)))
				return false;

			z_stream stream;
			memset(&stream, 0, sizeof(stream));
			if(deflateInit(&stream, Z_BEST_SPEED) != Z_OK) return false;
			stream.next_in = reinterpret_cast<Bytef*>(
				aBuffer.GetDataPointer());
			stream.avail_in = static_cast<uInt>(aBuffer.GetSize());
			uint32_t storedSize = 0;
			uint64_t storedHash = VitaMapCacheFnv1a64Begin();
			bool success = true;
			int result = Z_OK;
			do
			{
				stream.next_out = aScratch.mpOutput;
				stream.avail_out =
					static_cast<uInt>(kVitaMapCacheStreamBlockSize);
				result = deflate(&stream, Z_FINISH);
				if(result != Z_OK && result != Z_STREAM_END)
				{
					success = false;
					break;
				}
				const size_t produced = kVitaMapCacheStreamBlockSize -
					stream.avail_out;
				if(produced > kVitaMapCacheMaximumChunkSize - storedSize ||
					!VitaMapCacheFileGrowthFits(
						static_cast<uint64_t>(headerOffset) +
							kVitaMapCacheChunkHeaderSize + storedSize,
						produced) ||
					(produced != 0 && !VitaMapCacheWriteBytes(apFile,
						aScratch.mpOutput,
						produced)))
				{
					success = false;
					break;
				}
				storedHash = VitaMapCacheFnv1a64Update(storedHash,
					aScratch.mpOutput,
					produced);
				storedSize += static_cast<uint32_t>(produced);
			}
			while(result != Z_STREAM_END);
			deflateEnd(&stream);
			if(!success || storedSize == 0) return false;

			const long endOffset = ftell(apFile);
			cVitaMapCacheChunkHeader chunk;
			chunk.mType = aType;
			chunk.mlOrdinal = alOrdinal;
			chunk.mlUncompressedSize =
				static_cast<uint32_t>(aBuffer.GetSize());
			chunk.mlStoredSize = storedSize;
			chunk.mlPayloadHash = storedHash;
			unsigned char bytes[kVitaMapCacheChunkHeaderSize];
			if(endOffset < 0 ||
				!VitaMapCacheEncodeChunkHeader(chunk, bytes, sizeof(bytes)) ||
				fseek(apFile, headerOffset, SEEK_SET) != 0 ||
				!VitaMapCacheWriteBytes(apFile, bytes, sizeof(bytes)) ||
				fseek(apFile, endOffset, SEEK_SET) != 0)
				return false;
			return true;
		}

		bool VitaMapCacheReadChunk(FILE* apFile,
			eVitaMapCacheChunkType aExpectedType, uint32_t alExpectedOrdinal,
			cBinaryBuffer* apBuffer, cVitaMapCacheStreamScratch& aScratch)
		{
			if(!aScratch.IsValid()) return false;
			unsigned char headerBytes[kVitaMapCacheChunkHeaderSize];
			if(!VitaMapCacheReadBytes(apFile, headerBytes,
				sizeof(headerBytes)))
				return false;
			cVitaMapCacheChunkHeader chunk;
			if(VitaMapCacheDecodeChunkHeader(headerBytes, sizeof(headerBytes),
				chunk) != eVitaMapCacheValidation_Valid ||
				chunk.mType != aExpectedType ||
				chunk.mlOrdinal != alExpectedOrdinal)
				return false;
			if(apBuffer != NULL)
			{
				apBuffer->Clear();
				// cBinaryBuffer's append path treats allocation failure as fatal.
				// Reserve the validated chunk up front and fail back to source map
				// loading instead of letting a damaged/oversized cache crash Vita.
				if(!VitaMapCacheReserveBuffer(*apBuffer,
					chunk.mlUncompressedSize))
					return false;
			}

			z_stream* pStream = aScratch.BeginInflate();
			if(pStream == NULL) return false;
			uint32_t remaining = chunk.mlStoredSize;
			uint32_t uncompressedSize = 0;
			uint64_t storedHash = VitaMapCacheFnv1a64Begin();
			bool success = true;
			bool ended = false;
			while(!ended)
			{
				if(pStream->avail_in == 0 && remaining != 0)
				{
					const size_t amount = std::min<size_t>(remaining,
						kVitaMapCacheStreamBlockSize);
					if(!VitaMapCacheReadBytes(apFile, aScratch.mpInput, amount))
					{
						success = false;
						break;
					}
					storedHash = VitaMapCacheFnv1a64Update(storedHash,
						aScratch.mpInput, amount);
					remaining -= static_cast<uint32_t>(amount);
					pStream->next_in = aScratch.mpInput;
					pStream->avail_in = static_cast<uInt>(amount);
				}

				pStream->next_out = aScratch.mpOutput;
				pStream->avail_out =
					static_cast<uInt>(kVitaMapCacheStreamBlockSize);
				const int result = inflate(pStream, Z_NO_FLUSH);
				if(result != Z_OK && result != Z_STREAM_END)
				{
					success = false;
					break;
				}
				const size_t produced = kVitaMapCacheStreamBlockSize -
					pStream->avail_out;
				if(produced > chunk.mlUncompressedSize - uncompressedSize)
				{
					success = false;
					break;
				}
				if(apBuffer != NULL && produced != 0)
					apBuffer->AddCharArray(
						reinterpret_cast<const char*>(aScratch.mpOutput),
						produced);
				uncompressedSize += static_cast<uint32_t>(produced);
				if(result == Z_STREAM_END)
				{
					ended = true;
					if(pStream->avail_in != 0 || remaining != 0) success = false;
				}
				else if(produced == 0 && pStream->avail_in == 0 && remaining == 0)
				{
					success = false;
					break;
				}
			}
			if(!success || !ended ||
				uncompressedSize != chunk.mlUncompressedSize ||
				storedHash != chunk.mlPayloadHash)
			{
				if(apBuffer != NULL) apBuffer->Clear();
				return false;
			}
			return apBuffer == NULL || apBuffer->SetPos(0);
		}

		bool VitaMapCachePreflightChunk(FILE* apFile,
			eVitaMapCacheChunkType aExpectedType, uint32_t alExpectedOrdinal,
			cVitaMapCacheStreamScratch& aScratch,
			uint32_t& alUncompressedSize)
		{
			alUncompressedSize = 0;
			if(!aScratch.IsValid()) return false;
			unsigned char headerBytes[kVitaMapCacheChunkHeaderSize];
			if(!VitaMapCacheReadBytes(apFile, headerBytes,
				sizeof(headerBytes)))
				return false;
			cVitaMapCacheChunkHeader chunk;
			if(VitaMapCacheDecodeChunkHeader(headerBytes, sizeof(headerBytes),
				chunk) != eVitaMapCacheValidation_Valid ||
				chunk.mType != aExpectedType ||
				chunk.mlOrdinal != alExpectedOrdinal)
				return false;

			uint32_t remaining = chunk.mlStoredSize;
			uint64_t storedHash = VitaMapCacheFnv1a64Begin();
			while(remaining != 0)
			{
				const size_t amount = std::min<size_t>(remaining,
					kVitaMapCacheStreamBlockSize);
				if(!VitaMapCacheReadBytes(apFile, aScratch.mpInput, amount))
					return false;
				storedHash = VitaMapCacheFnv1a64Update(storedHash,
					aScratch.mpInput, amount);
				remaining -= static_cast<uint32_t>(amount);
			}
			if(storedHash != chunk.mlPayloadHash) return false;
			alUncompressedSize = chunk.mlUncompressedSize;
			return true;
		}

		bool VitaMapCacheExpectedChunk(const cVitaMapCacheHeader& aHeader,
			uint32_t alIndex, eVitaMapCacheChunkType& aType,
			uint32_t& alOrdinal)
		{
			if(alIndex < aHeader.mlMeshBodyCount)
			{
				aType = eVitaMapCacheChunkType_MeshBody;
				alOrdinal = alIndex;
				return true;
			}
			alIndex -= aHeader.mlMeshBodyCount;
			if(alIndex < aHeader.mlShapeBodyCount)
			{
				aType = eVitaMapCacheChunkType_ShapeBody;
				alOrdinal = alIndex;
				return true;
			}
			alIndex -= aHeader.mlShapeBodyCount;
			if(alIndex < aHeader.mlStaticMeshCount)
			{
				aType = eVitaMapCacheChunkType_StaticMesh;
				alOrdinal = alIndex;
				return true;
			}
			return false;
		}

		class cVitaMapCachePayloadReader
		{
		public:
			explicit cVitaMapCachePayloadReader(cBinaryBuffer& aBuffer)
				: mpData(reinterpret_cast<const unsigned char*>(
					aBuffer.GetDataPointer())), mlSize(aBuffer.GetSize()), mlPos(0)
			{
			}

			bool ReadU32(uint32_t& alValue)
			{
				const unsigned char* pBytes = NULL;
				if(!ReadBytes(4, pBytes)) return false;
				alValue = VitaMapCacheReadU32(pBytes);
				return true;
			}

			bool ReadFloat(float& afValue)
			{
				uint32_t bits = 0;
				if(!ReadU32(bits)) return false;
				memcpy(&afValue, &bits, sizeof(afValue));
				return true;
			}

			bool ReadMatrix(cMatrixf& aMatrix)
			{
				for(size_t i = 0; i < 16; ++i)
					if(!ReadFloat(aMatrix.v[i])) return false;
				return true;
			}

			bool ReadVector3(cVector3f& aVector)
			{
				return ReadFloat(aVector.x) && ReadFloat(aVector.y) &&
					ReadFloat(aVector.z);
			}

			bool ReadString(tString& asValue)
			{
				uint32_t length = 0;
				const unsigned char* pBytes = NULL;
				if(!ReadU32(length) ||
					length > kVitaMapCacheMaximumStringSize ||
					!ReadBytes(length, pBytes))
					return false;
				if(length != 0 && memchr(pBytes, '\0', length) != NULL)
					return false;
				asValue.assign(reinterpret_cast<const char*>(pBytes), length);
				return true;
			}

			bool ReadBytes(size_t alSize, const unsigned char*& apBytes)
			{
				if(alSize > mlSize - mlPos) return false;
				apBytes = mpData + mlPos;
				mlPos += alSize;
				return true;
			}

			size_t GetPos() const { return mlPos; }
			size_t GetRemaining() const { return mlSize - mlPos; }
			bool IsAtEnd() const { return mlPos == mlSize; }

		private:
			const unsigned char* mpData;
			size_t mlSize;
			size_t mlPos;
		};

		bool VitaMapCacheColliderTypeSupported(uint32_t alType)
		{
			return alType == eCollideShapeType_Box ||
				alType == eCollideShapeType_Sphere ||
				alType == eCollideShapeType_Cylinder ||
				alType == eCollideShapeType_Capsule;
		}

		bool VitaMapCacheValidateMeshBodyPayload(cBinaryBuffer& aBuffer)
		{
			cVitaMapCachePayloadReader reader(aBuffer);
			tString name;
			tString material;
			uint32_t flags = 0;
			uint32_t blobSize = 0;
			const unsigned char* pBlob = NULL;
			return reader.ReadString(name) && !name.empty() &&
				reader.ReadString(material) && reader.ReadU32(flags) &&
				(flags & ~3u) == 0 && reader.ReadU32(blobSize) &&
				blobSize > sizeof(float) * 6 &&
				reader.ReadBytes(blobSize, pBlob) && reader.IsAtEnd();
		}

		bool VitaMapCacheValidateShapeBodyPayload(cBinaryBuffer& aBuffer)
		{
			cVitaMapCachePayloadReader reader(aBuffer);
			tString material;
			cMatrixf transform;
			uint32_t flags = 0;
			uint32_t colliderCount = 0;
			if(!reader.ReadString(material) || !reader.ReadMatrix(transform) ||
				!reader.ReadU32(flags) || (flags & ~3u) != 0 ||
				!reader.ReadU32(colliderCount) || colliderCount == 0 ||
				colliderCount > kVitaMapCacheMaximumColliderCount)
				return false;
			for(uint32_t i = 0; i < colliderCount; ++i)
			{
				uint32_t type = 0;
				cVector3f size;
				cMatrixf offset;
				if(!reader.ReadU32(type) ||
					!VitaMapCacheColliderTypeSupported(type) ||
					!reader.ReadVector3(size) || !reader.ReadMatrix(offset))
					return false;
			}
			return reader.IsAtEnd();
		}

		bool VitaMapCacheValidateStaticMeshPayload(cBinaryBuffer& aBuffer)
		{
			cVitaMapCachePayloadReader reader(aBuffer);
			tString name;
			tString material;
			uint32_t flags = 0;
			uint32_t vertexCount = 0;
			uint32_t indexCount = 0;
			uint32_t vertexBytes = 0;
			uint32_t indexBytes = 0;
			const unsigned char* pVertices = NULL;
			const unsigned char* pIndices = NULL;
			if(!reader.ReadString(name) || name.empty() ||
				!reader.ReadString(material) || !reader.ReadU32(flags) ||
				(flags & ~1u) != 0 || !reader.ReadU32(vertexCount) ||
				!reader.ReadU32(indexCount) ||
				!VitaGxmTryStaticMeshLayout(vertexCount, indexCount,
					kVitaGxmForwardVertexStride, vertexBytes, indexBytes) ||
				!reader.ReadBytes(vertexBytes, pVertices) ||
				!reader.ReadBytes(indexBytes, pIndices) || !reader.IsAtEnd())
				return false;
			return VitaMapCachePackedStaticMeshStreamsAreValid(pVertices,
				vertexBytes, vertexCount, kVitaGxmForwardVertexStride, pIndices,
				indexBytes, indexCount);
		}

		bool VitaMapCacheValidatePayload(eVitaMapCacheChunkType aType,
			cBinaryBuffer& aBuffer)
		{
			switch(aType)
			{
			case eVitaMapCacheChunkType_MeshBody:
				return VitaMapCacheValidateMeshBodyPayload(aBuffer);
			case eVitaMapCacheChunkType_ShapeBody:
				return VitaMapCacheValidateShapeBodyPayload(aBuffer);
			case eVitaMapCacheChunkType_StaticMesh:
				return VitaMapCacheValidateStaticMeshPayload(aBuffer);
			default:
				return false;
			}
		}

		uint32_t VitaMapCacheLoadFlags(tWorldLoadFlag aFlags)
		{
			uint32_t flags = 0;
			if((aFlags & eWorldLoadFlag_FastPhysicsLoad) != 0)
				flags |= kVitaMapCacheFlagFastPhysics;
			if((aFlags & eWorldLoadFlag_FastStaticLoad) != 0)
				flags |= kVitaMapCacheFlagFastStatic;
			return flags;
		}

		bool VitaMapCacheValidateFile(const char* apPath,
			const cVitaMapCacheSourceIdentity& aSource, uint32_t alExpectedFlags,
			cVitaMapCacheHeader& aHeader,
			eVitaMapCacheValidation& aValidation, bool abPreflightPayload)
		{
			aValidation = eVitaMapCacheValidation_InvalidArgument;
			if(apPath == NULL) return false;
			struct stat fileInfo;
			if(stat(apPath, &fileInfo) != 0 || !S_ISREG(fileInfo.st_mode) ||
				fileInfo.st_size < static_cast<off_t>(kVitaMapCacheHeaderSize) ||
				static_cast<uint64_t>(fileInfo.st_size) >
					kVitaMapCacheMaximumFileSize)
				return false;
			FILE* pFile = fopen(apPath, "rb");
			if(pFile == NULL) return false;
			unsigned char headerBytes[kVitaMapCacheHeaderSize];
			bool valid = VitaMapCacheReadBytes(pFile, headerBytes,
				sizeof(headerBytes));
			if(valid)
			{
				aValidation = VitaMapCacheDecodeHeader(headerBytes,
					sizeof(headerBytes), aSource, aHeader);
				valid = aValidation == eVitaMapCacheValidation_Valid &&
					aHeader.mlFlags == alExpectedFlags;
				if(!valid && aValidation == eVitaMapCacheValidation_Valid)
					aValidation = eVitaMapCacheValidation_InvalidHeader;
			}
			cVitaMapCacheStreamScratch scratch;
			if(valid && abPreflightPayload && !scratch.IsValid())
			{
				valid = false;
				aValidation = eVitaMapCacheValidation_InvalidArgument;
			}
			uint64_t decodedSize = 0;
			for(uint32_t index = 0; valid && abPreflightPayload &&
				index < aHeader.mlChunkCount;
				++index)
			{
				eVitaMapCacheChunkType type;
				uint32_t ordinal = 0;
				uint32_t chunkDecodedSize = 0;
				valid = VitaMapCacheExpectedChunk(aHeader, index, type, ordinal) &&
					VitaMapCachePreflightChunk(pFile, type, ordinal, scratch,
						chunkDecodedSize) &&
					VitaMapCacheDecodedGrowthFits(decodedSize, chunkDecodedSize);
				if(valid) decodedSize += chunkDecodedSize;
				if(!valid) aValidation = eVitaMapCacheValidation_InvalidChunk;
			}
			if(valid && abPreflightPayload)
			{
				const int trailing = fgetc(pFile);
				valid = trailing == EOF && ferror(pFile) == 0;
				if(!valid) aValidation = eVitaMapCacheValidation_InvalidChunk;
			}
			fclose(pFile);
			return valid;
		}

		bool VitaMapCacheAddString(cBinaryBuffer& aBuffer,
			const tString& asValue)
		{
			if(asValue.size() > kVitaMapCacheMaximumStringSize ||
				aBuffer.GetPos() > kVitaMapCacheMaximumChunkSize - 4u ||
				asValue.size() > kVitaMapCacheMaximumChunkSize -
					aBuffer.GetPos() - 4u ||
				!VitaMapCacheReserveBuffer(aBuffer,
					aBuffer.GetPos() + 4u + asValue.size()))
				return false;
			aBuffer.AddInt32(static_cast<int>(asValue.size()));
			if(!asValue.empty())
				aBuffer.AddCharArray(asValue.data(), asValue.size());
			return true;
		}

		bool VitaMapCachePromote(const char* apTemporary,
			const char* apDestination)
		{
			if(apTemporary == NULL || apDestination == NULL) return false;
			const tString backup = tString(apDestination) + ".bak";
			const bool hadDestination =
				cPlatform::FileExists(cString::To16Char(apDestination));
			if(cPlatform::FileExists(cString::To16Char(backup)))
				cPlatform::RemoveFile(cString::To16Char(backup));
			if(hadDestination && rename(apDestination, backup.c_str()) != 0)
				return false;
			if(rename(apTemporary, apDestination) != 0)
			{
				if(hadDestination) (void)rename(backup.c_str(), apDestination);
				return false;
			}
			if(hadDestination)
				cPlatform::RemoveFile(cString::To16Char(backup));
			return true;
		}

		bool VitaMapStaticSubMeshCanShareBatch(cSubMesh *apSubMesh,
			cMaterial *apMaterial)
		{
			const bool bOneSidedWorldReflection = apSubMesh != NULL &&
				apSubMesh->GetIsOneSided() && apMaterial != NULL &&
				apMaterial->HasWorldReflection();
			const bool bIsDecalMaterial = apMaterial != NULL &&
				apMaterial->GetType() != NULL &&
				apMaterial->GetType()->IsDecal();
			return VitaForwardStaticSubMeshCanShareBatch(
				bOneSidedWorldReflection, bIsDecalMaterial);
		}
	}
#endif

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC DATA
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------
	
	bool gbLogCacheLoad = false;
	
	static bool gbLog = false;
	static bool gbLogTiming = true;

	#define kEncryptKey 0x4E5F16F0

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cHplMapShapeBody::cHplMapShapeBody()
	{

	}
	
	cHplMapShapeBody::~cHplMapShapeBody()
	{
		STLDeleteAll(mvColliders);
	}
	
	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------
	
	cWorldLoaderHplMap::cWorldLoaderHplMap()
	{
		AddSupportedExtension("map");
		AddSupportedExtension("cmap");

		mpCurrentWorld = NULL;
		mpCurrentPhysicsWorld = NULL; 
#if defined(HPL2_VITA)
		mlVitaLightingBatchOrder = 0;
#endif

		///////////////////////////////////
		// Generate some tables used by map loading
		mpShortNegPosFloatTable = hplNewArray(float, 0xFFFF + 2);
		mpByteNegPosFloatTable = hplNewArray(float, 257);
		mpBytePosFloatTable = hplNewArray(float, 257);

		///////////////////////////////////
		// Short to float conversion
		for(int i=0; i<=0xFFFF; ++i)
		{
			mpShortNegPosFloatTable[i] = MapCacheSignedShortToFloat(
				static_cast<unsigned int>(i));
		}

		///////////////////////////////////
		// Signed char to float
		for(int i=0; i<=255; ++i)
		{
			mpByteNegPosFloatTable[i] = MapCacheSignedByteToFloat(
				static_cast<unsigned int>(i));
		}

		///////////////////////////////////
		// Unsigned char to float
		for(int i=0; i<=255; ++i)
		{
			float fX = (float)i;
			mpBytePosFloatTable[i] = fX / 255.0f;		
		}
	}
	
	//-----------------------------------------------------------------------

	cWorldLoaderHplMap::~cWorldLoaderHplMap()
	{
		hplDeleteArray(mpShortNegPosFloatTable);
		hplDeleteArray(mpByteNegPosFloatTable);
		hplDeleteArray(mpBytePosFloatTable);
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------
	
	cWorld* cWorldLoaderHplMap::LoadWorld(const tWString& asFile,tWorldLoadFlag aFlags)
	{
		unsigned long lLoadStartTime = cPlatform::GetApplicationTime();
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		const cVitaMapCpuSample vitaCpuStart = CaptureVitaMapCpuSample();
		const SceUID vitaLoadThread = sceKernelGetThreadId();
		Log("[vita-load-profile] Begin '%s': thread=0x%08X cpu=%d "
			"affinity=0x%08X stack-free=%d bytes.\n",
			cString::To8Char(cString::GetFileNameW(asFile)).c_str(),
			static_cast<unsigned int>(vitaLoadThread), sceKernelGetCpuId(),
			static_cast<unsigned int>(
				sceKernelGetThreadCpuAffinityMask(vitaLoadThread)),
			sceKernelGetThreadStackFreeSize(vitaLoadThread));
#endif
		mlCurrentFlags = aFlags;
		bool bLoadedFromNormalFile=false;

		///////////////////////
		//Load the map file
		iXmlDocument* pDoc = mpResources->GetLowLevel()->CreateXmlDocument();
		tWString sExt = cString::ToLowerCaseW(cString::GetFileExtW(asFile));
		if(sExt != _W("cmap"))
		{
			if(pDoc->CreateFromFile(asFile)==false)
			{
				hplDelete(pDoc);

				return NULL;
			}
			bLoadedFromNormalFile = true;
		}
		///////////////////////
		//Load compressed
		else if(cResources::GetCreateAndLoadCompressedMaps())
		{
			cBinaryBuffer compBuffer;
			if(compBuffer.Load(asFile)==false)
			{
				//Log("Could not load compressed map!\n");
				return NULL;
			}

			int lKey = kEncryptKey;
			compBuffer.XorTransform((char*)&lKey, sizeof(lKey));

			cBinaryBuffer textBuff;
			if(textBuff.DecompressAndAddFromBuffer(&compBuffer, false)==false)
			{
				//Log("Could not decompress map!\n");
				return NULL;
			}

			if(pDoc->CreateFromString(textBuff.GetDataPointer())==false)
			{
				hplDelete(pDoc);
				//Log("Could not parse map!\n");
				return NULL;
			}
		}

		///////////////////////
		//Save to compressed
		if(cResources::GetCreateAndLoadCompressedMaps() && bLoadedFromNormalFile)
		{
			tWString sCompFile = cString::SetFileExtW(asFile,_W("cmap"));

			//Only recreate if file does not exist or if out of date.
			if(	cPlatform::FileExists(sCompFile)==false || 
				cPlatform::FileModifiedDate(sCompFile) < cPlatform::FileModifiedDate(asFile))
			{
				tString sData;
				pDoc->SaveToString(&sData);
				
				cBinaryBuffer textBuff;
				textBuff.AddCharArray(sData.c_str(), sData.size()+1);

				cBinaryBuffer compBuff;
				compBuff.CompressAndAdd(textBuff.GetDataPointer(), textBuff.GetSize());
				
				int lKey = kEncryptKey;
				compBuff.XorTransform((char*)&lKey, sizeof(lKey));

				compBuff.Save(sCompFile);
			}
		}

		////////////////////////////////
		// Init general vars
		mbLoadedCache= false;
		mlstStaticMeshBodies.clear();
		mlstStaticMeshEntities.clear();
#if defined(HPL2_VITA)
		mlstVitaCacheCreatedBodies.clear();
#endif
		mlStaticMeshBodiesCreated = 0;
		mlStaticMeshEntitiesCreated =0;

		// Map caches embed Newton's native collision serialization. Newton 2.00
		// (used by the retail binaries) and the pinned source-built Newton 2.31
		// do not share that binary format, so source builds must never consume or
		// overwrite retail collision caches.
#if defined(HPL2_NEWTON_SERIALIZATION_CACHE_ABI) && HPL2_NEWTON_SERIALIZATION_CACHE_ABI == 231
		msCacheFileExt = _W("map_cache_n231");
#else
		msCacheFileExt = _W("map_cache");
#endif
		if( (mlCurrentFlags & eWorldLoadFlag_FastPhysicsLoad) || (mlCurrentFlags & eWorldLoadFlag_FastStaticLoad) )
		{
		#if defined(HPL2_NEWTON_SERIALIZATION_CACHE_ABI) && HPL2_NEWTON_SERIALIZATION_CACHE_ABI == 231
			msCacheFileExt = _W("map_cache_fastload_n231");
		#else
			msCacheFileExt = _W("map_cache_fastload");
		#endif
		}
		
		
		////////////////////////////////
		// Init some timing variables
		unsigned long lStartTime;
		unsigned long lDeltaTime;

		mlSortingTimeTotal =0;
		mlCombineMeshTimeTotal=0;
		mlCombineBodyTimeTotal=0;
		
		
		if(gbLogTiming) Log(" -------- Loading map '%s' ---------\n", cString::To8Char(cString::GetFileNameW(asFile)).c_str());

		///////////////////////
		//Create world and set up physics world with default values
		mpCurrentWorld = mpScene->CreateWorld(cString::To8Char(cString::GetFileNameW(asFile)));
		mpCurrentWorld->SetFilePath(asFile);

		mpCurrentPhysicsWorld = mpPhysics->CreateWorld(true);
        
		//Set up some default values.
		mpCurrentPhysicsWorld->SetAccuracyLevel(ePhysicsAccuracy_Medium);
		mpCurrentPhysicsWorld->SetWorldSize(-300,300);
		mpCurrentPhysicsWorld->SetMaxTimeStep(1.0f / 60.0f);

			mpCurrentWorld->SetPhysicsWorld(mpCurrentPhysicsWorld);

			////////////////////////////////////
			// Read map data needed by the Vita cache identity. The dependency
			// fingerprint covers the exact static-object files that feed the cached
			// combined geometry and Newton shapes.
			cXmlElement* pXmlMapData =
				(cXmlElement*) pDoc->GetFirstElement("MapData");
			cXmlElement* pXmlContents = pXmlMapData != NULL
				? pXmlMapData->GetFirstElement("MapContents") : NULL;
#if defined(HPL2_VITA)
			if(pXmlContents == NULL)
			{
				hplDelete(pDoc);
				return NULL;
			}
			LoadFileIndicies(pXmlContents);
			if(!PrepareVitaCacheSourceIdentity(asFile))
			{
				Warning("[vita-map-cache] Could not fingerprint '%s'; using source "
					"loading without a writable cache.\n",
					cString::To8Char(asFile).c_str());
			}
#endif

			////////////////////////////////////
			// Try loading cache
			LoadCacheFile(asFile);

		////////////////////////////////////
		// Load fog
		mpCurrentWorld->SetFogActive(pXmlMapData->GetAttributeBool("FogActive", false));
		mpCurrentWorld->SetFogColor(pXmlMapData->GetAttributeColor("FogColor", cColor(1,1) ));
		mpCurrentWorld->SetFogFalloffExp(pXmlMapData->GetAttributeFloat("FogFalloffExp", 1.0f ));
		mpCurrentWorld->SetFogStart(pXmlMapData->GetAttributeFloat("FogStart", 0.0f ) );
		mpCurrentWorld->SetFogEnd(pXmlMapData->GetAttributeFloat("FogEnd", 0.0f ) );
		mpCurrentWorld->SetFogCulling(pXmlMapData->GetAttributeBool("FogCulling", true ) );

		////////////////////////////////////
		// Load skybox
		mpCurrentWorld->SetSkyBoxActive(pXmlMapData->GetAttributeBool("SkyBoxActive", false) );
		mpCurrentWorld->SetSkyBoxColor(pXmlMapData->GetAttributeColor("SkyBoxColor", cColor(1,1)) );

		tString sSkyBoxTexture = pXmlMapData->GetAttributeString("SkyBoxTexture","");
		if(sSkyBoxTexture!="")
		{
			iTexture *pSkyBoxTexture = mpResources->GetTextureManager()->CreateCubeMap(sSkyBoxTexture,false);
			if(pSkyBoxTexture) mpCurrentWorld->SetSkyBox(pSkyBoxTexture, true);
		}


		//////////////////////////////////////////////
		// Load map contents
			if(pXmlContents==NULL)
		{
			hplDelete(pDoc);
			return NULL;
		}

			///////////////////////////////////
			// Load File Indices
#if !defined(HPL2_VITA)
			LoadFileIndicies(pXmlContents);
#endif

		///////////////////////////////////
		// Load Static objects
		if(mbLoadedCache==false)
		{
			lStartTime = cPlatform::GetApplicationTime();
			LoadStaticObjects(pXmlContents);
			lDeltaTime = cPlatform::GetApplicationTime() - lStartTime;
			if(gbLogTiming) Log("  Static Objects: %d ms\n", lDeltaTime);
		}
		
		
		//////////////////////////////
		// Load rest of entities
		if( (mlCurrentFlags & eWorldLoadFlag_NoEntities)==0)
		{
			lStartTime = cPlatform::GetApplicationTime();
			LoadEntities(pXmlContents);
			lDeltaTime = cPlatform::GetApplicationTime() - lStartTime;
			if(gbLogTiming) Log("  Entities: %d ms\n", lDeltaTime);
		}

#if defined(HPL2_VITA)
		// Raw community maps can devote tens of MiB to embedded decal vertex
		// text. Every loader above consumes its XML synchronously, so the DOM is
		// no longer needed while the persistent world and Newton broad phase are
		// compiled. Releasing it here lowers both the peak and fragmentation.
		hplDelete(pDoc);
		pDoc = NULL;
#endif
			
		//////////////////////////////
		// Compile
		lStartTime = cPlatform::GetApplicationTime();
		mpCurrentWorld->Compile(true);
		lDeltaTime = cPlatform::GetApplicationTime() - lStartTime;
		if(gbLogTiming) Log("  Compilation: %d ms\n", lDeltaTime);

		//////////////////////////////
		// Save cache
		SaveCacheFile(asFile);

		//////////////////////////////
		// Final clean up
		STLDeleteAll(mlstStaticShapeBodies);

		if(pDoc != NULL) hplDelete(pDoc);
		
		lDeltaTime = cPlatform::GetApplicationTime() - lLoadStartTime;
		if(gbLogTiming) Log("  Total: %d ms\n", lDeltaTime);

		if(gbLogTiming) Log("  Meshes created: %d\n", mlStaticMeshEntitiesCreated);
		if(gbLogTiming) Log("  Bodies created: %d\n", mlStaticMeshBodiesCreated);
	
		if(gbLogTiming) Log(" -------- Loading complete ---------\n");
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		LogVitaMapCpuDelta(asFile, vitaCpuStart);
#endif

		return mpCurrentWorld;
	}

	//-----------------------------------------------------------------------
	
	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	static void* GetVertexBufferWithFormat(iVertexBuffer *apVtxBuffer, eVertexBufferElement aElement, eVertexBufferElementFormat aFormat)
	{
		switch(aFormat)
		{
		case eVertexBufferElementFormat_Int:		return (void*)apVtxBuffer->GetIntArray(aElement);
		case eVertexBufferElementFormat_Float:		return (void*)apVtxBuffer->GetFloatArray(aElement);
		case eVertexBufferElementFormat_Byte:		return (void*)apVtxBuffer->GetByteArray(aElement);
		}

		Error("Vertex buffer has incorrect format when getting vertexbuffer data during loading of MSH file!\n");
		return NULL;
	}

	//-----------------------------------------------------------------------

	static void AddBinaryBufferDataWithFormat(cBinaryBuffer* apBuffer, void *apSrcData, size_t alSize, eVertexBufferElementFormat aFormat)
	{
		switch(aFormat)
		{
		case eVertexBufferElementFormat_Int:
			apBuffer->AddInt32Array((int*)apSrcData, alSize);
			break;
		case eVertexBufferElementFormat_Float:
			apBuffer->AddFloat32Array((float*)apSrcData, alSize);
			break;
		case eVertexBufferElementFormat_Byte:		
			apBuffer->AddCharArray((char*)apSrcData, alSize);
			break;
		default:
			Error("Vertex buffer has incorrect format when adding binary data during loading of MSH file!\n");
			break;
		}
	}

	//-----------------------------------------------------------------------

	static void GetBinaryBufferDataWithFormat(cBinaryBuffer* apBuffer, void *apDestData, size_t alSize, eVertexBufferElementFormat aFormat)
	{
		switch(aFormat)
		{
		case eVertexBufferElementFormat_Int:
			apBuffer->GetInt32Array((int*)apDestData, alSize);
			break;
		case eVertexBufferElementFormat_Float:
			apBuffer->GetFloat32Array((float*)apDestData, alSize);
			break;
		case eVertexBufferElementFormat_Byte:		
			apBuffer->GetCharArray((char*)apDestData, alSize);
			break;
		default:
			Error("Vertex buffer has incorrect format when getting binary data during loading of MSH file!\n");
			break;
		}
	}
	
	//-----------------------------------------------------------------------

#if defined(HPL2_VITA)
	bool cWorldLoaderHplMap::PrepareVitaCacheSourceIdentity(
		const tWString& asFile)
	{
		mVitaCurrentCacheSource = cVitaMapCacheSourceIdentity();
		uint64_t dependencyHash = 0;
		if(!VitaMapCacheBuildDependencyFingerprint(
			mpResources->GetFileSearcher(), mvFileIndices_StaticObjects,
			dependencyHash))
			return false;
		return VitaMapCacheGetSourceIdentity(asFile, dependencyHash,
			mVitaCurrentCacheSource);
	}

	void cWorldLoaderHplMap::DiscardVitaCacheLoad()
	{
		for(tMeshEntityListIt it = mlstStaticMeshEntities.begin();
			it != mlstStaticMeshEntities.end(); ++it)
		{
			if(*it != NULL) mpCurrentWorld->DestroyMeshEntity(*it);
		}
		mlstStaticMeshEntities.clear();
		for(tPhysicsBodyListIt it = mlstVitaCacheCreatedBodies.begin();
			it != mlstVitaCacheCreatedBodies.end(); ++it)
		{
			if(*it != NULL) mpCurrentPhysicsWorld->DestroyBody(*it);
		}
		mlstVitaCacheCreatedBodies.clear();
		mlstStaticMeshBodies.clear();
		mlStaticMeshBodiesCreated = 0;
		mlStaticMeshEntitiesCreated = 0;
		mbLoadedCache = false;
	}

	bool cWorldLoaderHplMap::LoadVitaMeshBodyCacheChunk(
		cBinaryBuffer& aBuffer)
	{
		if(!VitaMapCacheValidateMeshBodyPayload(aBuffer)) return false;
		cVitaMapCachePayloadReader reader(aBuffer);
		tString name;
		tString material;
		uint32_t flags = 0;
		uint32_t blobSize = 0;
		const unsigned char* pBlob = NULL;
		if(!reader.ReadString(name) || !reader.ReadString(material) ||
			!reader.ReadU32(flags) || !reader.ReadU32(blobSize))
			return false;
		const size_t blobOffset = reader.GetPos();
		if(!reader.ReadBytes(blobSize, pBlob) || !reader.IsAtEnd() ||
			!aBuffer.SetPos(blobOffset))
			return false;
		(void)pBlob;

		iCollideShape* pShape =
			mpCurrentPhysicsWorld->LoadMeshShapeFromBuffer(&aBuffer);
		if(pShape == NULL || !aBuffer.IsEOF())
		{
			if(pShape != NULL) mpCurrentPhysicsWorld->DestroyShape(pShape);
			return false;
		}
		iPhysicsBody* pBody = mpCurrentPhysicsWorld->CreateBody(name, pShape);
		if(pBody == NULL)
		{
			mpCurrentPhysicsWorld->DestroyShape(pShape);
			return false;
		}
		pBody->SetMaterial(
			mpCurrentPhysicsWorld->GetMaterialFromName(material));
		pBody->SetBlocksLight((flags & 1u) != 0);
		pBody->SetCollide((flags & 2u) == 0);
		mlstStaticMeshBodies.push_back(pBody);
		mlstVitaCacheCreatedBodies.push_back(pBody);
		return true;
	}

	bool cWorldLoaderHplMap::LoadVitaShapeBodyCacheChunk(
		cBinaryBuffer& aBuffer)
	{
		if(!VitaMapCacheValidateShapeBodyPayload(aBuffer)) return false;
		cVitaMapCachePayloadReader reader(aBuffer);
		cHplMapShapeBody shapeBody;
		uint32_t flags = 0;
		uint32_t colliderCount = 0;
		if(!reader.ReadString(shapeBody.msMaterial) ||
			!reader.ReadMatrix(shapeBody.m_mtxTransform) ||
			!reader.ReadU32(flags) || !reader.ReadU32(colliderCount))
			return false;
		shapeBody.mbCharCollider = (flags & 1u) != 0;
		shapeBody.mbBlocksLight = (flags & 2u) != 0;
		shapeBody.mvColliders.reserve(colliderCount);
		for(uint32_t i = 0; i < colliderCount; ++i)
		{
			uint32_t type = 0;
			cHplMapShape* pShape = hplNew(cHplMapShape, ());
			if(!reader.ReadU32(type) || !reader.ReadVector3(pShape->mvSize) ||
				!reader.ReadMatrix(pShape->m_mtxOffset))
			{
				hplDelete(pShape);
				return false;
			}
			pShape->mType = static_cast<eCollideShapeType>(type);
			shapeBody.mvColliders.push_back(pShape);
		}
		if(!reader.IsAtEnd()) return false;
		iPhysicsBody* pBody = CreateShapeBody(&shapeBody);
		if(pBody == NULL) return false;
		mlstVitaCacheCreatedBodies.push_back(pBody);
		return true;
	}

	bool cWorldLoaderHplMap::LoadVitaStaticMeshCacheChunk(
		cBinaryBuffer& aBuffer, const tWString& asSourceFile)
	{
		cVitaMapCachePayloadReader reader(aBuffer);
		tString name;
		tString material;
		uint32_t flags = 0;
		uint32_t vertexCount = 0;
		uint32_t indexCount = 0;
		uint32_t vertexBytes = 0;
		uint32_t indexBytes = 0;
		const unsigned char* pVertices = NULL;
		const unsigned char* pIndices = NULL;
		if(!reader.ReadString(name) || name.empty() ||
			!reader.ReadString(material) || !reader.ReadU32(flags) ||
			(flags & ~1u) != 0 || !reader.ReadU32(vertexCount) ||
			!reader.ReadU32(indexCount) ||
			!VitaGxmTryStaticMeshLayout(vertexCount, indexCount,
				kVitaGxmForwardVertexStride, vertexBytes, indexBytes) ||
			!reader.ReadBytes(vertexBytes, pVertices) ||
			!reader.ReadBytes(indexBytes, pIndices) || !reader.IsAtEnd())
			return false;

		iVertexBuffer* pVtxBuffer = mpGraphics->GetLowLevel()->CreateVertexBuffer(
			eVertexBufferType_Hardware, eVertexBufferDrawType_Tri,
			// CompileStaticCacheData owns bounded transactional staging; avoid a
			// second constructor-time UInt32 index reservation.
			eVertexBufferUsageType_Static, 0, 0);
		if(pVtxBuffer == NULL) return false;
		cVertexBufferVitaGxm* pVitaVertexBuffer =
			static_cast<cVertexBufferVitaGxm*>(pVtxBuffer);
		if(!pVitaVertexBuffer->CompileStaticCacheData(pVertices, vertexCount,
			vertexBytes, pIndices, indexCount, indexBytes))
		{
			hplDelete(pVtxBuffer);
			return false;
		}

		cMesh* pMesh = hplNew(cMesh, (name, asSourceFile,
			mpResources->GetMaterialManager(),
			mpResources->GetAnimationManager()));
		cSubMesh* pSubMesh = pMesh->CreateSubMesh("SubMesh");
		pSubMesh->SetVertexBuffer(pVtxBuffer);
		pSubMesh->SetMaterialName(material);
		if(!material.empty())
		{
			tString selectedMaterial = material;
			if((mlCurrentFlags & eWorldLoadFlag_FastStaticLoad) != 0)
				selectedMaterial =
					mpResources->GetMeshManager()->GetFastloadMaterial();
			pSubMesh->SetMaterial(
				mpResources->GetMaterialManager()->CreateMaterial(
					selectedMaterial));
		}
		pSubMesh->Compile();
		cMeshEntity* pEntity =
			mpCurrentWorld->CreateMeshEntity(name, pMesh, true);
		if(pEntity == NULL)
		{
			hplDelete(pMesh);
			return false;
		}
		pEntity->SetRenderFlagBit(eRenderableFlag_ShadowCaster,
			(flags & 1u) != 0);
		mlstStaticMeshEntities.push_back(pEntity);
		if(!pVitaVertexBuffer->ReleaseStaticCpuVertexData())
			Warning("[vita-map-cache] Could not release CPU vertices for '%s'.\n",
				name.c_str());
		return true;
	}

	bool cWorldLoaderHplMap::LoadVitaCacheFile(const tWString& asFile)
	{
		const cVitaMapCacheSourceIdentity source = mVitaCurrentCacheSource;
		if(source.mlPathHash == 0 || source.mlContentHash == 0 ||
			source.mlDependencyHash == 0)
			return false;
		const uint32_t flags = VitaMapCacheLoadFlags(mlCurrentFlags);
		const uint64_t cacheKey = VitaMapCacheVariantKey(source.mlPathHash,
			flags);
		char cachePath[kVitaMapCacheMaximumPath];
		char temporaryPath[kVitaMapCacheMaximumPath];
		char backupPath[kVitaMapCacheMaximumPath];
		if(cacheKey == 0 ||
			!VitaMapCacheBuildPath(cacheKey, cachePath, sizeof(cachePath), false) ||
			!VitaMapCacheBuildPath(cacheKey, temporaryPath,
				sizeof(temporaryPath), true) ||
			!VitaMapCacheBuildBackupPath(cacheKey, backupPath,
				sizeof(backupPath)))
			return false;
		cVitaMapCacheHeader header;
		eVitaMapCacheValidation validation;
		const bool finalExists =
			cPlatform::FileExists(cString::To16Char(cachePath));
		const bool temporaryExists =
			cPlatform::FileExists(cString::To16Char(temporaryPath));
		bool recoveredBackup = false;
		bool recoveredTemporary = false;
		const char* pSelectedPath = cachePath;
		if(!VitaMapCacheValidateFile(cachePath, source, flags, header,
			validation, false))
		{
			const eVitaMapCacheValidation finalValidation = validation;
			if(temporaryExists && VitaMapCacheValidateFile(temporaryPath,
				source, flags, header, validation, true))
			{
				pSelectedPath = temporaryPath;
				recoveredTemporary = true;
			}
			else
			{
				if(temporaryExists)
					cPlatform::RemoveFile(cString::To16Char(temporaryPath));
				if(VitaMapCacheValidateFile(backupPath, source, flags, header,
					validation, true))
				{
					pSelectedPath = backupPath;
					recoveredBackup = true;
				}
				else
				{
					if(finalExists)
						Warning("[vita-map-cache] Ignoring invalid cache for "
							"'%s' (%s).\n",
							cString::To8Char(asFile).c_str(),
							VitaMapCacheValidationName(finalValidation));
					return false;
				}
			}
		}
		else if(temporaryExists)
		{
			// A validated final is authoritative. A leftover temporary file can
			// only be an interrupted rewrite of the same source identity.
			cPlatform::RemoveFile(cString::To16Char(temporaryPath));
		}

		FILE* pFile = fopen(pSelectedPath, "rb");
		unsigned char headerBytes[kVitaMapCacheHeaderSize];
		cVitaMapCacheHeader loadHeader;
		cVitaMapCacheStreamScratch scratch;
		struct stat openedFileInfo;
		const bool openedFileBounded = pFile != NULL &&
			fstat(fileno(pFile), &openedFileInfo) == 0 &&
			S_ISREG(openedFileInfo.st_mode) && openedFileInfo.st_size >=
				static_cast<off_t>(kVitaMapCacheHeaderSize) &&
			static_cast<uint64_t>(openedFileInfo.st_size) <=
				kVitaMapCacheMaximumFileSize;
		bool success = scratch.IsValid() && openedFileBounded &&
			VitaMapCacheReadBytes(pFile,
			headerBytes, sizeof(headerBytes)) &&
			VitaMapCacheDecodeHeader(headerBytes, sizeof(headerBytes), source,
				loadHeader) == eVitaMapCacheValidation_Valid &&
			loadHeader.mlFlags == flags;
		cBinaryBuffer payload;
		uint64_t decodedSize = 0;
		for(uint32_t index = 0; success && index < loadHeader.mlChunkCount;
			++index)
		{
			eVitaMapCacheChunkType type;
			uint32_t ordinal = 0;
			const uint64_t decodedBefore = decodedSize;
			success = VitaMapCacheExpectedChunk(loadHeader, index, type,
				ordinal) && VitaMapCacheReadChunk(pFile, type, ordinal, &payload,
				scratch) && VitaMapCacheDecodedGrowthFits(decodedBefore,
					static_cast<uint64_t>(payload.GetSize()));
			if(success) decodedSize += payload.GetSize();
			if(!success) break;
			switch(type)
			{
			case eVitaMapCacheChunkType_MeshBody:
				success = LoadVitaMeshBodyCacheChunk(payload);
				break;
			case eVitaMapCacheChunkType_ShapeBody:
				success = LoadVitaShapeBodyCacheChunk(payload);
				break;
			case eVitaMapCacheChunkType_StaticMesh:
				success = LoadVitaStaticMeshCacheChunk(payload, asFile);
				break;
			default:
				success = false;
				break;
			}
		}
		if(success)
		{
			const int trailing = fgetc(pFile);
			success = trailing == EOF && ferror(pFile) == 0;
		}
		if(pFile != NULL && fclose(pFile) != 0) success = false;
		if(!success)
		{
			DiscardVitaCacheLoad();
			if(recoveredTemporary)
				cPlatform::RemoveFile(cString::To16Char(temporaryPath));
			Warning("[vita-map-cache] Cache construction failed for '%s'; "
				"falling back to source data.\n",
				cString::To8Char(asFile).c_str());
			return false;
		}

		mlStaticMeshBodiesCreated =
			static_cast<int>(loadHeader.mlMeshBodyCount);
		mlStaticMeshEntitiesCreated =
			static_cast<int>(loadHeader.mlStaticMeshCount);
		mlstVitaCacheCreatedBodies.clear();
		mbLoadedCache = true;
		if(recoveredTemporary)
		{
			if(!VitaMapCachePromote(temporaryPath, cachePath))
				Warning("[vita-map-cache] Loaded recovered temporary cache for "
					"'%s', but could not publish it.\n",
					cString::To8Char(asFile).c_str());
		}
		else if(recoveredBackup)
		{
			if(cPlatform::FileExists(cString::To16Char(cachePath)))
				cPlatform::RemoveFile(cString::To16Char(cachePath));
			(void)rename(backupPath, cachePath);
		}
		Log("    Vita cache: loaded %u chunks for '%s'\n",
			loadHeader.mlChunkCount, cString::To8Char(asFile).c_str());
		return true;
	}

	void cWorldLoaderHplMap::SaveVitaCacheFile(const tWString& asFile)
	{
		if(mbLoadedCache) return;
		const cVitaMapCacheSourceIdentity source = mVitaCurrentCacheSource;
		if(source.mlPathHash == 0 || source.mlContentHash == 0 ||
			source.mlDependencyHash == 0)
			return;
		const uint32_t flags = VitaMapCacheLoadFlags(mlCurrentFlags);
		const uint64_t cacheKey = VitaMapCacheVariantKey(source.mlPathHash,
			flags);
		const uint64_t attemptKey = VitaMapCacheWriteAttemptKey(source, flags);
		if(cacheKey == 0 || attemptKey == 0 ||
			VitaMapCacheWritePreviouslyFailed(attemptKey))
			return;
		if(mlstStaticMeshBodies.size() > kVitaMapCacheMaximumObjectCount ||
			mlstStaticShapeBodies.size() > kVitaMapCacheMaximumObjectCount ||
			mlstStaticMeshEntities.size() > kVitaMapCacheMaximumObjectCount)
		{
			Warning("[vita-map-cache] Refusing cache with unbounded object counts.\n");
			VitaMapCacheRememberWriteFailure(attemptKey);
			return;
		}
		if(!VitaMapCacheEnsureDirectories())
		{
			VitaMapCacheRememberWriteFailure(attemptKey);
			return;
		}
		uint64_t availableBytes = 0;
		if(!VitaMapCacheQueryAvailableBytes(availableBytes) ||
			!VitaMapCacheCanStartWrite(availableBytes))
		{
			Warning("[vita-map-cache] Skipping cache for '%s': keep at least "
				"256 MiB free on ux0 before creating it.\n",
				cString::To8Char(asFile).c_str());
			VitaMapCacheRememberWriteFailure(attemptKey);
			return;
		}
		char cachePath[kVitaMapCacheMaximumPath];
		char temporaryPath[kVitaMapCacheMaximumPath];
		if(!VitaMapCacheBuildPath(cacheKey, cachePath, sizeof(cachePath), false) ||
			!VitaMapCacheBuildPath(cacheKey, temporaryPath,
				sizeof(temporaryPath), true))
			return;
		cVitaMapCacheStreamScratch scratch;
		if(!scratch.IsValid())
		{
			VitaMapCacheRememberWriteFailure(attemptKey);
			return;
		}
		if(cPlatform::FileExists(cString::To16Char(temporaryPath)))
			cPlatform::RemoveFile(cString::To16Char(temporaryPath));
		FILE* pFile = fopen(temporaryPath, "wb");
		if(pFile == NULL)
		{
			VitaMapCacheRememberWriteFailure(attemptKey);
			return;
		}

		cVitaMapCacheHeader header;
		header.mlFlags = flags;
		header.mlMeshBodyCount =
			static_cast<uint32_t>(mlstStaticMeshBodies.size());
		header.mlShapeBodyCount =
			static_cast<uint32_t>(mlstStaticShapeBodies.size());
		header.mlStaticMeshCount =
			static_cast<uint32_t>(mlstStaticMeshEntities.size());
		header.mlChunkCount = header.mlMeshBodyCount +
			header.mlShapeBodyCount + header.mlStaticMeshCount;
		header.mSource = source;
		unsigned char headerBytes[kVitaMapCacheHeaderSize];
		bool success = VitaMapCacheFileGrowthFits(0,
			kVitaMapCacheHeaderSize) && VitaMapCacheEncodeHeader(header, headerBytes,
			sizeof(headerBytes)) && VitaMapCacheWriteBytes(pFile, headerBytes,
			sizeof(headerBytes));
		cBinaryBuffer payload;
		uint64_t decodedSize = 0;
		uint32_t ordinal = 0;
		for(tPhysicsBodyListIt it = mlstStaticMeshBodies.begin();
			success && it != mlstStaticMeshBodies.end(); ++it, ++ordinal)
		{
			iPhysicsBody* pBody = *it;
			payload.Clear();
			const tString bodyName = pBody != NULL ? pBody->GetName() : "";
			const tString materialName = pBody != NULL && pBody->GetMaterial()
				? pBody->GetMaterial()->GetName() : "";
			success = pBody != NULL && !bodyName.empty() &&
				bodyName.size() <= kVitaMapCacheMaximumStringSize &&
				materialName.size() <= kVitaMapCacheMaximumStringSize;
			if(success)
			{
				const size_t prefixSize = bodyName.size() + materialName.size() +
					16;
				success = VitaMapCacheReserveBuffer(payload, prefixSize);
			}
			if(success)
				success = VitaMapCacheAddString(payload, bodyName) &&
					VitaMapCacheAddString(payload, materialName);
			if(!success) break;
			uint32_t bodyFlags = pBody->GetBlocksLight() ? 1u : 0u;
			if(!pBody->GetCollide()) bodyFlags |= 2u;
			payload.AddInt32(static_cast<int>(bodyFlags));
			const size_t sizeOffset = payload.GetPos();
			payload.AddInt32(0);
			const size_t blobOffset = payload.GetPos();
			if(blobOffset >= kVitaMapCacheMaximumChunkSize ||
				decodedSize >= kVitaMapCacheMaximumDecodedSize ||
				blobOffset > kVitaMapCacheMaximumDecodedSize - decodedSize)
			{
				success = false;
				break;
			}
			const size_t maximumBlobSize = std::min(
				static_cast<size_t>(kVitaMapCacheMaximumChunkSize) - blobOffset,
				static_cast<size_t>(kVitaMapCacheMaximumDecodedSize - decodedSize) -
					blobOffset);
			if(!mpCurrentPhysicsWorld->SaveMeshShapeToBuffer(
				pBody->GetShape(), &payload, maximumBlobSize))
			{
				success = false;
				break;
			}
			if(payload.GetPos() < blobOffset)
			{
				success = false;
				break;
			}
			const size_t blobSize = payload.GetPos() - blobOffset;
			if(blobSize == 0 || blobSize > kVitaMapCacheMaximumChunkSize ||
				!VitaMapCacheDecodedGrowthFits(decodedSize, payload.GetSize()))
			{
				success = false;
				break;
			}
			payload.SetInt32(static_cast<int>(blobSize), sizeOffset);
			success = VitaMapCacheValidateMeshBodyPayload(payload) &&
				VitaMapCacheWriteChunk(pFile,
					eVitaMapCacheChunkType_MeshBody, ordinal, payload,
					scratch);
			if(success) decodedSize += payload.GetSize();
		}
		ordinal = 0;
		for(tHplMapShapeBodyListIt it = mlstStaticShapeBodies.begin();
			success && it != mlstStaticShapeBodies.end(); ++it, ++ordinal)
		{
			cHplMapShapeBody* pShapeBody = *it;
			payload.Clear();
			success = pShapeBody != NULL &&
				pShapeBody->mvColliders.size() > 0 &&
				pShapeBody->mvColliders.size() <=
					kVitaMapCacheMaximumColliderCount &&
				pShapeBody->msMaterial.size() <=
					kVitaMapCacheMaximumStringSize;
			if(success)
			{
				const size_t requiredPayloadSize = 4 +
					pShapeBody->msMaterial.size() + 64 + 8 +
					pShapeBody->mvColliders.size() * (4 + 12 + 64);
				success = VitaMapCacheReserveBuffer(payload,
					requiredPayloadSize);
			}
			if(success)
				success = VitaMapCacheAddString(payload,
					pShapeBody->msMaterial);
			if(!success) break;
			payload.AddMatrixf(pShapeBody->m_mtxTransform);
			uint32_t shapeFlags = pShapeBody->mbCharCollider ? 1u : 0u;
			if(pShapeBody->mbBlocksLight) shapeFlags |= 2u;
			payload.AddInt32(static_cast<int>(shapeFlags));
			payload.AddInt32(
				static_cast<int>(pShapeBody->mvColliders.size()));
			for(size_t collider = 0;
				success && collider < pShapeBody->mvColliders.size(); ++collider)
			{
				cHplMapShape* pShape = pShapeBody->mvColliders[collider];
				success = pShape != NULL &&
					VitaMapCacheColliderTypeSupported(pShape->mType);
				if(!success) break;
				payload.AddInt32(static_cast<int>(pShape->mType));
				payload.AddVector3f(pShape->mvSize);
				payload.AddMatrixf(pShape->m_mtxOffset);
			}
			if(success)
				success = VitaMapCacheDecodedGrowthFits(decodedSize,
					payload.GetSize()) &&
					VitaMapCacheValidateShapeBodyPayload(payload) &&
					VitaMapCacheWriteChunk(pFile,
						eVitaMapCacheChunkType_ShapeBody, ordinal, payload,
						scratch);
			if(success) decodedSize += payload.GetSize();
		}
		ordinal = 0;
		for(tMeshEntityListIt it = mlstStaticMeshEntities.begin();
			success && it != mlstStaticMeshEntities.end(); ++it, ++ordinal)
		{
			cMeshEntity* pEntity = *it;
			cSubMeshEntity* pSubEntity = pEntity != NULL &&
				pEntity->GetSubMeshEntityNum() == 1
					? pEntity->GetSubMeshEntity(0) : NULL;
			cSubMesh* pSubMesh = pSubEntity != NULL
				? pSubEntity->GetSubMesh() : NULL;
			cVertexBufferVitaGxm* pVtxBuffer = pSubMesh != NULL
				? static_cast<cVertexBufferVitaGxm*>(
					pSubMesh->GetVertexBuffer()) : NULL;
			const cVitaGxmForwardVertex* pVertices = pVtxBuffer != NULL
				? pVtxBuffer->GetNativeVerticesForPreview() : NULL;
			const uint16_t* pIndices = pVtxBuffer != NULL
				? pVtxBuffer->GetNativeIndicesForPreview() : NULL;
			const uint32_t vertexCount = pVtxBuffer != NULL
				? pVtxBuffer->GetNativeVertexCountForPreview() : 0;
			const uint32_t indexCount = pVtxBuffer != NULL
				? pVtxBuffer->GetNativeIndexCountForPreview() : 0;
			uint32_t vertexBytes = 0;
			uint32_t indexBytes = 0;
			success = pVertices != NULL && pIndices != NULL &&
				VitaGxmTryStaticMeshLayout(vertexCount, indexCount,
					kVitaGxmForwardVertexStride, vertexBytes, indexBytes) &&
				VitaGxmStaticMeshIndicesInRange(pIndices, indexCount,
					vertexCount);
			if(!success) break;
			payload.Clear();
			if(pEntity->GetName().size() > kVitaMapCacheMaximumStringSize ||
				pSubMesh->GetMaterialName().size() >
					kVitaMapCacheMaximumStringSize)
			{
				success = false;
				break;
			}
			const size_t requiredPayloadSize =
				static_cast<size_t>(vertexBytes) + indexBytes + 64 +
				pEntity->GetName().size() + pSubMesh->GetMaterialName().size();
			if(!VitaMapCacheReserveBuffer(payload, requiredPayloadSize))
			{
				success = false;
				break;
			}
			success = VitaMapCacheAddString(payload, pEntity->GetName()) &&
				VitaMapCacheAddString(payload, pSubMesh->GetMaterialName());
			if(!success) break;
			payload.AddInt32(pSubEntity->GetRenderFlagBit(
				eRenderableFlag_ShadowCaster) ? 1 : 0);
			payload.AddInt32(static_cast<int>(vertexCount));
			payload.AddInt32(static_cast<int>(indexCount));
			for(uint32_t vertex = 0; vertex < vertexCount; ++vertex)
			{
				for(size_t component = 0; component < 4; ++component)
					payload.AddFloat32(pVertices[vertex].position[component]);
				for(size_t component = 0; component < 3; ++component)
					payload.AddFloat32(pVertices[vertex].normal[component]);
				for(size_t component = 0; component < 4; ++component)
					payload.AddFloat32(pVertices[vertex].color[component]);
				for(size_t component = 0; component < 3; ++component)
					payload.AddFloat32(pVertices[vertex].texCoord[component]);
				for(size_t component = 0; component < 4; ++component)
					payload.AddFloat32(pVertices[vertex].tangent[component]);
			}
			for(uint32_t index = 0; index < indexCount; ++index)
				payload.AddUnsignedShort16(pIndices[index]);
			success = VitaMapCacheDecodedGrowthFits(decodedSize,
				payload.GetSize()) &&
				VitaMapCacheValidateStaticMeshPayload(payload) &&
				VitaMapCacheWriteChunk(pFile,
					eVitaMapCacheChunkType_StaticMesh, ordinal, payload,
					scratch);
			if(success) decodedSize += payload.GetSize();
		}

		if(success) success = VitaMapCacheFlushFile(pFile);
		if(fclose(pFile) != 0) success = false;
		if(success) success = VitaMapCachePromote(temporaryPath, cachePath);
		if(!success)
		{
			VitaMapCacheRememberWriteFailure(attemptKey);
			if(cPlatform::FileExists(cString::To16Char(temporaryPath)))
				cPlatform::RemoveFile(cString::To16Char(temporaryPath));
			Warning("[vita-map-cache] Could not save cache for '%s'.\n",
				cString::To8Char(asFile).c_str());
			return;
		}
		Log("    Vita cache: saved %u chunks for '%s'\n", header.mlChunkCount,
			cString::To8Char(asFile).c_str());
	}
#endif

	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::LoadCacheFile(const tWString& asFile)
	{
#if (defined(__PPC__) || defined(__ppc__))
		return;
#endif
#if defined(HPL2_VITA)
		if(LoadVitaCacheFile(asFile)) return;
		// An adjacent Newton-2.31 cache was produced by older development
		// builds. Loading it sets mbLoadedCache and prevents SaveVitaCacheFile
		// from ever creating the bounded app-owned cache, leaving every future
		// load on the slower legacy path. When a safe writable-cache attempt is
		// possible, source-load once and publish maps-v1 instead. Preserve the
		// adjacent-cache fallback for low-space or unfingerprintable installs.
		const cVitaMapCacheSourceIdentity source = mVitaCurrentCacheSource;
		const uint32_t flags = VitaMapCacheLoadFlags(mlCurrentFlags);
		const uint64_t attemptKey = VitaMapCacheWriteAttemptKey(source, flags);
		uint64_t availableBytes = 0;
		const bool canBuildWritableCache = source.mlPathHash != 0 &&
			source.mlContentHash != 0 && source.mlDependencyHash != 0 &&
			attemptKey != 0 && !VitaMapCacheWritePreviouslyFailed(attemptKey) &&
			VitaMapCacheQueryAvailableBytes(availableBytes) &&
			VitaMapCacheCanStartWrite(availableBytes);
		if(canBuildWritableCache)
		{
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
			Log("[vita-map-cache] No writable cache for '%s'; bypassing "
				"adjacent cache for one source load (%llu MiB free).\n",
				cString::To8Char(asFile).c_str(),
				static_cast<unsigned long long>(
					availableBytes / (1024u * 1024u)));
#endif
			return;
		}
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		Log("[vita-map-cache] Writable cache unavailable for '%s'; trying "
			"the read-only adjacent fallback.\n",
			cString::To8Char(asFile).c_str());
#endif
#endif
		tWString sCacheFile = cString::SetFileExtW(asFile, msCacheFileExt);
		
		////////////////////////////////////////
		// Check if there is a cache file
		cDate currentDate = cPlatform::FileModifiedDate(asFile);
		cDate cacheDate = cPlatform::FileModifiedDate(sCacheFile);
		
		if(cResources::GetForceCacheLoadingAndSkipSaving()==false)
		{
			if(cacheDate < currentDate || cPlatform::FileExists(sCacheFile)==false)
			{
				return;
			}
		}

		////////////////////////////////////////
		// Load file
		cBinaryBuffer binBuff(sCacheFile);
		if(binBuff.Load()==false)
		{
			Error("Could not map cache file '%s'.", cString::To8Char(asFile).c_str());
			return;
		}

		/////////////////////////////////////////////////
		// Header
		int lMagicNum = binBuff.GetInt32();
		int lVersion = binBuff.GetInt32();

		//Check magic number
		if(lMagicNum != MAP_CACHE_FORMAT_MAGIC_NUMBER)
		{
			Error("File '%s' does not have right MAP_CACHE magic number (%X instead of %X)! Invalid header!\n", cString::To8Char(asFile).c_str(),lMagicNum,MAP_CACHE_FORMAT_MAGIC_NUMBER);
			return;
		}

		//Check so file has he right version
		if(lVersion != MAP_CACHE_FORMAT_VERSION)
		{
			Error("File '%s' does not have right MAP_CACHE version! Is %d, newest is %d\n", cString::To8Char(asFile).c_str(),lVersion,MAP_CACHE_FORMAT_VERSION);
			return;
		}
		
		////////////////////////////////////////
		// General Data
		unsigned long lStartTime = cPlatform::GetApplicationTime();
		mbLoadedCache = true; //Cache is now loaded!

		int lStaticMeshBodyNum = binBuff.GetInt32();
		int lStaticShapeBodyNum = binBuff.GetInt32();
		int lStaticMeshEntities = binBuff.GetInt32();
		mlStaticMeshBodiesCreated = lStaticMeshBodyNum;
		mlStaticMeshEntitiesCreated = lStaticMeshEntities;

		////////////////////////////////////////
		// Iterate Mesh Bodies
		for(int i=0; i<lStaticMeshBodyNum; ++i)
		{
			//////////////////////////////////////
			// General properties
			tString sName, sMaterial;
			binBuff.GetString(&sName);
			binBuff.GetString(&sMaterial);
			bool bBlocksLight = binBuff.GetBool();
			bool bColliderCharacer = binBuff.GetBool();

            //int iNewtonSize = binBuff.GetInt32();

			//////////////////////////////////////
			// Load Shape
            iCollideShape *pShape = mpCurrentPhysicsWorld->LoadMeshShapeFromBuffer(&binBuff);

			//////////////////////////////////////
			// Create Body
            iPhysicsBody *pBody = mpCurrentPhysicsWorld->CreateBody(sName, pShape);

			pBody->SetMaterial(mpCurrentPhysicsWorld->GetMaterialFromName(sMaterial));
			pBody->SetBlocksLight(bBlocksLight);
			pBody->SetCollide(!bColliderCharacer); //A character collider only collides with characters
		}

		////////////////////////////////////////
		// Iterate Shape Bodies
		for(int i=0; i<lStaticShapeBodyNum; ++i)
		{
			cHplMapShapeBody shapeBody;

			binBuff.GetString(&shapeBody.msMaterial);
			binBuff.GetMatrixf(&shapeBody.m_mtxTransform);
			shapeBody.mbCharCollider = binBuff.GetBool();
			shapeBody.mbBlocksLight = binBuff.GetBool();

			int lColliderNum = binBuff.GetInt32();
			shapeBody.mvColliders.resize(lColliderNum);

			for(int i=0; i<shapeBody.mvColliders.size(); ++i)
			{
				cHplMapShape *pShape = hplNew(cHplMapShape, ());
				shapeBody.mvColliders[i] = pShape;

				pShape->mType = (eCollideShapeType)binBuff.GetInt32();
				binBuff.GetVector3f(&pShape->mvSize);
				binBuff.GetMatrixf(&pShape->m_mtxOffset);
			}

			CreateShapeBody(&shapeBody);
		}

		////////////////////////////////////////
		// Iterate Meshes
		for(int mesh=0; mesh<lStaticMeshEntities; ++mesh)
		{
			/////////////////////////
			// General Data
			tString sName, sMaterial;
			binBuff.GetString(&sName);
			binBuff.GetString(&sMaterial);
			bool bCastShadows = binBuff.GetBool();

			if(gbLogCacheLoad) Log("Mesh %d: '%s' '%s'\n", mesh, sName.c_str(), sMaterial.c_str());

			//////////////////////////////
			// Create mesh and submesh
			cMesh* pMesh = hplNew( cMesh, (sName, asFile,mpResources->GetMaterialManager(),mpResources->GetAnimationManager()) );
			cSubMesh *pSubMesh = pMesh->CreateSubMesh("SubMesh");

			//////////////////
			//Set material
			pSubMesh->SetMaterialName(sMaterial);
			if(sMaterial != "")
			{
				if((mlCurrentFlags & eWorldLoadFlag_FastStaticLoad))
					sMaterial = mpResources->GetMeshManager()->GetFastloadMaterial();

				cMaterial *pMaterial = mpResources->GetMaterialManager()->CreateMaterial(sMaterial);
				pSubMesh->SetMaterial(pMaterial);
			}			
			
			////////////////////
			// Vertex data
			iVertexBuffer* pVtxBuff = mpGraphics->GetLowLevel()->CreateVertexBuffer(eVertexBufferType_Hardware, eVertexBufferDrawType_Tri,
																					eVertexBufferUsageType_Static, 0, 0);
			{
				int lVtxNum = binBuff.GetInt32();
				int lVtxTypeNum = binBuff.GetInt32();

				if(gbLogCacheLoad) Log(" VertexBuffers num: %d typenum: %d\n",lVtxNum, lVtxTypeNum);

				////////////////////
				// Get vertex arrays
				for(int i=0; i< lVtxTypeNum; ++i)
				{
					//Get the settings
					eVertexBufferElement arrayType = (eVertexBufferElement)binBuff.GetShort16();
					eVertexBufferElementFormat elementFormat = (eVertexBufferElementFormat)binBuff.GetShort16();
					int lProgramVarIndex = binBuff.GetInt32();
					int lElementNum = binBuff.GetInt32();
					int lCompressionType = binBuff.GetInt32();

					if(gbLogCacheLoad) Log("   Vtx %d: %d %d %d\n", i, arrayType, lProgramVarIndex, lElementNum);

					//Create the array
					pVtxBuff->CreateElementArray(arrayType, elementFormat, lElementNum, lProgramVarIndex);
					pVtxBuff->ResizeArray(arrayType, lVtxNum * lElementNum);

					/////////////////////////
					//Uncompressed: Get and fill the array data
					if(lCompressionType ==0)
					{
						void *pData = GetVertexBufferWithFormat(pVtxBuff, arrayType, elementFormat);
						GetBinaryBufferDataWithFormat(&binBuff, pData, (size_t)(lVtxNum * lElementNum), elementFormat);
					}
					/////////////////////////
					// Compressed Get Data
					else
					{
						float *pDestData = pVtxBuff->GetFloatArray(arrayType);
						int lElemCount = lVtxNum * lElementNum;
						
						//////////////////////
						// Byte Array
						if(lCompressionType <= 2)
						{
							///////////////
							//0 - 255 -> 0-1
							if(lCompressionType == 1)
							{
								while(lElemCount > 0)
								{
									*pDestData = mpBytePosFloatTable[binBuff.GetUnsignedChar()];
									
									++pDestData; --lElemCount;
								}
							}
							///////////////
							//-127 - 127 -> -1 - 1
							else
							{
								while(lElemCount > 0)
								{
									*pDestData = mpByteNegPosFloatTable[binBuff.GetUnsignedChar()];
									
									++pDestData; --lElemCount;
								}
							}
						}
						//////////////////////
						// Short Array
						else
						{
							while(lElemCount > 0)
							{
								*pDestData = mpShortNegPosFloatTable[binBuff.GetUnsignedShort16()];

								++pDestData; --lElemCount;
							}
						}
					}
				}
			}

			////////////////////
			//Get Indices
			{
				int lIdxNum =  binBuff.GetInt32();

				if(gbLogCacheLoad) Log("Indices: %d\n", lIdxNum);

				pVtxBuff->ResizeIndices(lIdxNum);
				binBuff.GetInt32Array((int*)pVtxBuff->GetIndices(), lIdxNum);
			}
			
			///////////////////
			//Compile vertex buffer and set to sub mesh
			pVtxBuff->Compile(0);

			pSubMesh->SetVertexBuffer(pVtxBuff);
			pSubMesh->Compile();

			///////////////////
			//Create mesh entity
            cMeshEntity *pMeshEntity = mpCurrentWorld->CreateMeshEntity(sName, pMesh, true);	
			pMeshEntity->SetRenderFlagBit(eRenderableFlag_ShadowCaster, bCastShadows);
		}


		////////////////////////////////////////
		// Done loading
		Log("    Cache Loading: %d ms\n", cPlatform::GetApplicationTime() - lStartTime);
	}
	
	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::SaveCacheFile(const tWString& asFile)
	{
#if (defined(__PPC__) || defined(__ppc__))
		return;
#endif
#if defined(HPL2_VITA)
		// Vita writes a bounded, chunked cache in app-owned storage. Source maps
		// and their adjacent retail cache namespace remain read-only.
		SaveVitaCacheFile(asFile);
		return;
#endif
		if(mbLoadedCache) return; //No need to save if cache was loaded!
		// Retail data ships read-only Newton 2.00 caches and normally forces the
		// engine to consume them without writing anything. Source-built Newton
		// uses its own cache namespace, so its first raw map load must be allowed
		// to create a compatible 2.31 cache for subsequent launches.
#if !defined(HPL2_NEWTON_SERIALIZATION_CACHE_ABI) || HPL2_NEWTON_SERIALIZATION_CACHE_ABI != 231
		if(cResources::GetForceCacheLoadingAndSkipSaving()) return;
#endif

		Log("Saving cache file for '%s'\n", cString::To8Char(asFile).c_str());

        size_t iNewtonTotal = 0;
		tWString sCacheFile = cString::SetFileExtW(asFile, msCacheFileExt);
		cBinaryBuffer binBuff(sCacheFile);

		////////////////////////////////////////
		// Header
		binBuff.AddInt32(MAP_CACHE_FORMAT_MAGIC_NUMBER);
		binBuff.AddInt32(MAP_CACHE_FORMAT_VERSION);

		////////////////////////////////////////
		// General Data
		binBuff.AddInt32((int)mlstStaticMeshBodies.size());
		binBuff.AddInt32((int)mlstStaticShapeBodies.size());
		binBuff.AddInt32((int)mlstStaticMeshEntities.size());

		////////////////////////////////////////
		// Iterate Mesh Bodies
		for(tPhysicsBodyListIt it = mlstStaticMeshBodies.begin(); it != mlstStaticMeshBodies.end(); ++it)
		{
            size_t iNewtonStart;
			iPhysicsBody *pBody = *it;

			binBuff.AddString(pBody->GetName());
			binBuff.AddString(pBody->GetMaterial() ? pBody->GetMaterial()->GetName() : "");
			binBuff.AddBool(pBody->GetBlocksLight());
			binBuff.AddBool(pBody->GetCollide()==false); //If it is a character collider

            // Marker for size of newton blob
            //binBuff.AddInt32(0);
			iNewtonStart = binBuff.GetPos();
			if(!mpCurrentPhysicsWorld->SaveMeshShapeToBuffer(
				pBody->GetShape(), &binBuff, (size_t)-1))
			{
				Warning("Could not serialize a Newton mesh into the map cache.\n");
				return;
			}
            //binBuff.SetInt32(binBuff.GetPos()-iNewtonStart, iNewtonStart-4);
            iNewtonTotal += binBuff.GetPos()-iNewtonStart;
            if (gbLog) Log("Newton: %d, %d\n", iNewtonStart, binBuff.GetPos()-iNewtonStart);
		}
        if (gbLog) Log("Newton Total: %d\n",iNewtonTotal);

		////////////////////////////////////////
		// Iterate Mesh Bodies
		for(tHplMapShapeBodyListIt it = mlstStaticShapeBodies.begin(); it != mlstStaticShapeBodies.end(); ++it)
		{
			cHplMapShapeBody *pShapeBody = *it;

			binBuff.AddString(pShapeBody->msMaterial);
			binBuff.AddMatrixf(pShapeBody->m_mtxTransform);
			binBuff.AddBool(pShapeBody->mbCharCollider);
			binBuff.AddBool(pShapeBody->mbBlocksLight);

			binBuff.AddInt32(pShapeBody->mvColliders.size());

			for(int i=0; i<pShapeBody->mvColliders.size(); ++i)
			{
				cHplMapShape *pShape = pShapeBody->mvColliders[i];

				binBuff.AddInt32(pShape->mType);
				binBuff.AddVector3f(pShape->mvSize);
				binBuff.AddMatrixf(pShape->m_mtxOffset);
			}
		}

		////////////////////////////////////////
		// Iterate Meshes
		for(tMeshEntityListIt it = mlstStaticMeshEntities.begin(); it != mlstStaticMeshEntities.end(); ++it)
		{
			//////////////////////////////
			// Get Data
			cMeshEntity *pEntity = *it;
			cSubMeshEntity *pSubEnt = pEntity->GetSubMeshEntity(0);
			cSubMesh *pSubMesh = pSubEnt->GetSubMesh();
			iVertexBuffer *pVtxBuff = pSubMesh->GetVertexBuffer();

			////////////////////////////
			//Add variables
			binBuff.AddString(pEntity->GetName());
			binBuff.AddString(pSubMesh->GetMaterialName());
			binBuff.AddBool(pSubEnt->GetRenderFlagBit(eRenderableFlag_ShadowCaster));

			
			////////////////////////////
			//Add Vertices
			{
				int lVtxNum =  pVtxBuff->GetVertexNum();
				binBuff.AddInt32(lVtxNum);

				//////////////////////////////
				// Calculate the number of vertex buffer types
				int lVtxTypeNum =  0;
				for(int i=0; i < eVertexBufferElement_LastEnum;i++)
				{
					eVertexBufferElement arrayType = (eVertexBufferElement)i;
					
					if(pVtxBuff->GetElementNum((eVertexBufferElement)i) > 0) ++lVtxTypeNum;
				}
				binBuff.AddInt32(lVtxTypeNum);

				//////////////////////////////
				// Iterate the Vertices
				for(int i=0; i < eVertexBufferElement_LastEnum;i++)
				{
					eVertexBufferElement arrayType = (eVertexBufferElement)i;
					
					if(pVtxBuff->GetElementNum(arrayType) <= 0) continue;

					int lElementNum = pVtxBuff->GetElementNum(arrayType);
					eVertexBufferElementFormat elementFormat = pVtxBuff->GetElementFormat(arrayType);

					binBuff.AddShort16(arrayType);
					binBuff.AddShort16(elementFormat);
					binBuff.AddInt32(pVtxBuff->GetElementProgramVarIndex(arrayType));
					binBuff.AddInt32(lElementNum);

					////////////////////////////////////
					//Determine compression type
					 //0=none, 1= 0-1->byte, 2= -1-1->byte 3=-1-1->short
					int lCompressionType =0;
					if(arrayType == eVertexBufferElement_Color0) 
						lCompressionType = 1;
					if(arrayType == eVertexBufferElement_Normal || arrayType == eVertexBufferElement_Texture1Tangent) 
						lCompressionType = 2;

					binBuff.AddInt32(lCompressionType);

					////////////////////////////////////
					//Add Uncompressed data
					if(lCompressionType ==0)
					{
						void *pData = GetVertexBufferWithFormat(pVtxBuff, arrayType, elementFormat);
						AddBinaryBufferDataWithFormat(&binBuff, pData, (size_t)(lVtxNum * lElementNum), elementFormat);
					}
					////////////////////////////////////
					//Add Compressed data
					else
					{
						float* pData = pVtxBuff->GetFloatArray(arrayType);
						int lElementCount = lElementNum * lVtxNum;

						while(lElementCount>0)
						{
							switch(lCompressionType)
							{
							case 1:
								{
									unsigned char lChar = (unsigned char)cMath::FastPositiveFloatToInt(*pData * 255.0f);
									binBuff.AddUnsignedChar(lChar);
									break;
								}
							case 2:
								{
									const int lValue = cMath::FastPosAndNegFloatToInt(
										*pData * 127.0f);
									binBuff.AddUnsignedChar(MapCacheSignedByteBits(lValue));
									break;
								}
							case 3:
								{
									short lX = (short)cMath::FastPosAndNegFloatToInt(*pData * 32767.0f);
									binBuff.AddShort16(lX);
									break;
								}
							}

							++pData;
							--lElementCount;
						}
					}
				}
			}

			////////////////////////////
			//Add Indices
			{
				int lIdxNum =  pVtxBuff->GetIndexNum();

				binBuff.AddInt32(lIdxNum);
				binBuff.AddInt32Array((int*)pVtxBuff->GetIndices(), lIdxNum);
			}
		}
		
		////////////////////////////////////////
		// Save
		bool bRet = binBuff.Save();
		if(bRet==false) 	Error("Couldn't save map cache to '%s'", cString::To8Char(sCacheFile).c_str());
	}
	
	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::LoadFileIndicies(cXmlElement* apXmlContents)
	{
		mvFileIndices_Decals.clear();
		mvFileIndices_Entities.clear();
		mvFileIndices_StaticObjects.clear();

		/////////////////////////////
		// Decals
		cXmlElement* pXmlDecals = apXmlContents->GetFirstElement("FileIndex_Decals");
		if(pXmlDecals)
		{
			mvFileIndices_Decals.resize(pXmlDecals->GetAttributeInt("NumOfFiles",0));

			cXmlNodeListIterator it= pXmlDecals->GetChildIterator();
			while(it.HasNext())
			{
				cXmlElement* pXmlFileIdx = it.Next()->ToElement();

				int lIdx = pXmlFileIdx->GetAttributeInt("Id", 0);

				mvFileIndices_Decals[lIdx] = pXmlFileIdx->GetAttributeString("Path", "");
			}
		}

		/////////////////////////////
		// Entities
		cXmlElement* pXmlEntities = apXmlContents->GetFirstElement("FileIndex_Entities");
		if(pXmlEntities)
		{
			mvFileIndices_Entities.resize(pXmlEntities->GetAttributeInt("NumOfFiles",0));

			cXmlNodeListIterator it= pXmlEntities->GetChildIterator();
			while(it.HasNext())
			{
				cXmlElement* pXmlFileIdx = it.Next()->ToElement();
				
				int lIdx = pXmlFileIdx->GetAttributeInt("Id", 0);
				
				mvFileIndices_Entities[lIdx] = pXmlFileIdx->GetAttributeString("Path", "");
			}
		}

		/////////////////////////////
		// Static Objects
		cXmlElement* pXmlStaticObjects = apXmlContents->GetFirstElement("FileIndex_StaticObjects");
		if(pXmlStaticObjects)
		{
			mvFileIndices_StaticObjects.resize(pXmlStaticObjects->GetAttributeInt("NumOfFiles",0));

			cXmlNodeListIterator it= pXmlStaticObjects->GetChildIterator();
			while(it.HasNext())
			{
				cXmlElement* pXmlFileIdx = it.Next()->ToElement();

				int lIdx = pXmlFileIdx->GetAttributeInt("Id", 0);

				mvFileIndices_StaticObjects[lIdx] = pXmlFileIdx->GetAttributeString("Path", "");
			}
		}

		

	}
	
	//-----------------------------------------------------------------------
	
	void cWorldLoaderHplMap::LoadStaticObjects(cXmlElement* apXmlContents)
	{
		unsigned long lStartTime;
		unsigned long lDeltaTime;

		/////////////////////////////////
		//Create and setup mesh data
		cRenderableContainer_BoxTree* pTempContainer = hplNew( cRenderableContainer_BoxTree, () );

		//TODO: These vars need to be tweaked!
		pTempContainer->SetMinLeafObjects(200);//12);
		pTempContainer->SetMinSideLength(3);//3.0f);
		pTempContainer->SetMaxSideLength(30);//3.0f);
		pTempContainer->SetMaxIntersectionAmount(0.03f);
		pTempContainer->SetMaxVolumeCalcObjects(400);
		pTempContainer->SetMinForceIntersectionRelativeSize(0.8f);

		tMeshEntityList lstMeshEntities;

		mlCombinedMeshNameCount =0;
		mlCombinedBodyNameCount =0;
#if defined(HPL2_VITA)
		mlVitaLightingBatchOrder = 0;
#endif

		/////////////////////////////////
		//Create and setup 

		if(mlCurrentFlags & eWorldLoadFlag_FastStaticLoad)
			mpResources->GetMeshManager()->SetUseFastloadMaterial(true);

		/////////////////////////////////
		//Iterate and load static objects to a container
		lStartTime = cPlatform::GetApplicationTime();
		cXmlElement* pXmlStaticObjects = apXmlContents->GetFirstElement("StaticObjects");
		cXmlNodeListIterator it= pXmlStaticObjects->GetChildIterator();
		while(it.HasNext())
		{
			cXmlElement* pXmlEntity = it.Next()->ToElement();

			CreateStaticObjectEntity(pXmlEntity, lstMeshEntities, pTempContainer);
#if defined(HPL2_VITA)
			pXmlStaticObjects->DestroyChild(pXmlEntity);
#endif
		}
#if defined(HPL2_VITA)
		apXmlContents->DestroyChild(pXmlStaticObjects);
#endif
		lDeltaTime = cPlatform::GetApplicationTime() - lStartTime;
		if(gbLogTiming) Log("    MeshEntity Loading: %d ms\n", lDeltaTime);

		///////////////////////////////////////
		//Iterate and load primitives
		cXmlElement* pXmlPrimitives = apXmlContents->GetFirstElement("Primitives");
		if(pXmlPrimitives)
		{
			lStartTime = cPlatform::GetApplicationTime();
			cXmlNodeListIterator primIt = pXmlPrimitives->GetChildIterator();
			while(primIt.HasNext())
			{
				cXmlElement* pXmlEntity = primIt.Next()->ToElement();
				
				CreatePrimitive(pXmlEntity, lstMeshEntities, pTempContainer);
#if defined(HPL2_VITA)
				pXmlPrimitives->DestroyChild(pXmlEntity);
#endif
			}
#if defined(HPL2_VITA)
			apXmlContents->DestroyChild(pXmlPrimitives);
#endif
			lDeltaTime = cPlatform::GetApplicationTime() - lStartTime;
			if(gbLogTiming) Log("    Primitive Loading: %d ms\n", lDeltaTime);
		}

		///////////////////////////////////////
		//Iterate and load decals (skip when fast loading!)
		cXmlElement* pXmlDecals = apXmlContents->GetFirstElement("Decals");
		if(pXmlDecals && !(mlCurrentFlags & eWorldLoadFlag_FastStaticLoad))
		{
			lStartTime = cPlatform::GetApplicationTime();
			cXmlNodeListIterator decalIt = pXmlDecals->GetChildIterator();
			while(decalIt.HasNext())
			{
				cXmlElement* pXmlEntity = decalIt.Next()->ToElement();

				CreateDecal(pXmlEntity, lstMeshEntities, pTempContainer);
#if defined(HPL2_VITA)
				pXmlDecals->DestroyChild(pXmlEntity);
#endif
			}
			lDeltaTime = cPlatform::GetApplicationTime() - lStartTime;
			if(gbLogTiming) Log("    Decal Loading: %d ms\n", lDeltaTime);
		}
#if defined(HPL2_VITA)
		if(pXmlDecals != NULL) apXmlContents->DestroyChild(pXmlDecals);
#endif
		

		if(mlCurrentFlags & eWorldLoadFlag_FastStaticLoad)
			mpResources->GetMeshManager()->SetUseFastloadMaterial(false);

		///////////////////////////////////////
		//Iterate and combine groups
		cXmlElement* pXmlObjectCombos = apXmlContents->GetFirstElement("StaticObjectCombos");
		if(pXmlObjectCombos)
		{
			lStartTime = cPlatform::GetApplicationTime();
			cXmlNodeListIterator comboIt = pXmlObjectCombos->GetChildIterator();
			while(comboIt.HasNext())
			{
				cXmlElement* pXmlCombo = comboIt.Next()->ToElement();

				CreateStaticObjectCombo(pXmlCombo, lstMeshEntities, pTempContainer);
#if defined(HPL2_VITA)
				pXmlObjectCombos->DestroyChild(pXmlCombo);
#endif
			}
#if defined(HPL2_VITA)
			apXmlContents->DestroyChild(pXmlObjectCombos);
#endif
			lDeltaTime = cPlatform::GetApplicationTime() - lStartTime;
			if(gbLogTiming) Log("    Object Combining: %d ms\n", lDeltaTime);
		}

		///////////////////////////////////////
		//Compile the container
		//Log(" ==================== COMPILING BEGIN ===========================\n");
		lStartTime = cPlatform::GetApplicationTime();
		pTempContainer->Compile();
#if defined(HPL2_VITA)
		mmapVitaTemporaryMeshReferences.clear();
		mmapVitaTemporaryMeshEntries.clear();
		for(tMeshEntityListIt meshIt = lstMeshEntities.begin();
			meshIt != lstMeshEntities.end(); ++meshIt)
		{
			mmapVitaTemporaryMeshEntries[*meshIt] = meshIt;
		}
		CountVitaTemporaryMeshReferences(pTempContainer->GetRoot());
#endif
		lDeltaTime = cPlatform::GetApplicationTime() - lStartTime;
		if(gbLogTiming) Log("    Compilation: %d ms\n", lDeltaTime);
		//Log(" ==================== COMPILING END ===========================\n");

		/////////////////////////////////
		//Go through all leaves of the container, and combine objects found there.
		lStartTime = cPlatform::GetApplicationTime();
		IterateLeafNodesAndBuildMeshes(pTempContainer->GetRoot());
		lDeltaTime = cPlatform::GetApplicationTime() - lStartTime;
		if(gbLogTiming)
		{
			Log("    Combining: %d ms\n", lDeltaTime);
			Log("     Sorting: %d ms\n", mlSortingTimeTotal);
			Log("     Meshes: %d ms\n", mlCombineMeshTimeTotal);
			Log("     Bodies: %d ms\n", mlCombineBodyTimeTotal);
		}
		
		/////////////////////////////////
		//Clean up
		STLDeleteAll(lstMeshEntities);
		STLDeleteAll(mlstTempStaticUserData);
		hplDelete(pTempContainer);

#if defined(HPL2_VITA)
		mmapVitaTemporaryMeshReferences.clear();
		mmapVitaTemporaryMeshEntries.clear();
		// Raw maps can contain thousands of authored primitive-collider bodies.
		// Creating their Newton objects while every temporary source mesh is still
		// alive makes those two independent peaks overlap. Keep the lightweight
		// descriptions until the writable Vita cache has serialized them.
		for(tHplMapShapeBodyListIt shapeIt = mlstStaticShapeBodies.begin();
			shapeIt != mlstStaticShapeBodies.end(); ++shapeIt)
		{
			CreateShapeBody(*shapeIt);
		}
#endif
	}

	//-----------------------------------------------------------------------

#if defined(HPL2_VITA)
	static cVitaForwardDecalBatchCell VitaStaticLightingBatchCell(
		const cHplMapStaticUserData* apUserData)
	{
		return cVitaForwardDecalBatchCell(
			apUserData->mlVitaLightingBatchCellX,
			apUserData->mlVitaLightingBatchCellY,
			apUserData->mlVitaLightingBatchCellZ);
	}

	static bool VitaStaticLightingBatchCellsMatch(
		const cHplMapStaticUserData* apA,
		const cHplMapStaticUserData* apB)
	{
		if(apA->mbVitaLightingBatchCellValid !=
			apB->mbVitaLightingBatchCellValid)
			return false;
		if(!apA->mbVitaLightingBatchCellValid) return true;
		return VitaForwardDecalBatchCellsMatch(
			VitaStaticLightingBatchCell(apA),
			VitaStaticLightingBatchCell(apB));
	}

	static bool VitaStaticLightingBatchExtentFits(
		const tRenderableVec& avObjects, int alFirstIdx, int alLastIdx)
	{
		if(alFirstIdx < 0 || alLastIdx < alFirstIdx ||
			static_cast<size_t>(alLastIdx) >= avObjects.size())
			return false;
		const cHplMapStaticUserData* pFirstUserData =
			static_cast<const cHplMapStaticUserData*>(
				static_cast<cSubMeshEntity*>(avObjects[alFirstIdx])->GetUserData());
		if(!pFirstUserData->mbVitaLightingBatchCellValid) return true;

		cVector3f vMin = avObjects[alFirstIdx]->GetBoundingVolume()->GetMin();
		cVector3f vMax = avObjects[alFirstIdx]->GetBoundingVolume()->GetMax();
		for(int i = alFirstIdx + 1; i <= alLastIdx; ++i)
		{
			const cVector3f objectMin =
				avObjects[i]->GetBoundingVolume()->GetMin();
			const cVector3f objectMax =
				avObjects[i]->GetBoundingVolume()->GetMax();
			vMin.x = std::min(vMin.x, objectMin.x);
			vMin.y = std::min(vMin.y, objectMin.y);
			vMin.z = std::min(vMin.z, objectMin.z);
			vMax.x = std::max(vMax.x, objectMax.x);
			vMax.y = std::max(vMax.y, objectMax.y);
			vMax.z = std::max(vMax.z, objectMax.z);
		}
		const cVector3f extent = vMax - vMin;
		const float maximumDiagonal = kVitaForwardLitDecalBatchCellSize;
		return extent.x * extent.x + extent.y * extent.y +
			extent.z * extent.z <= maximumDiagonal * maximumDiagonal;
	}
#endif

	//-----------------------------------------------------------------------

	static bool SortStaticSubMeshesForMeshes(iRenderable* apObjectDataA, iRenderable* apObjectDataB)
	{
		//Is shadow caster check
		if(	apObjectDataA->GetRenderFlagBit(eRenderableFlag_ShadowCaster) !=
			apObjectDataB->GetRenderFlagBit(eRenderableFlag_ShadowCaster))
		{
			return	apObjectDataA->GetRenderFlagBit(eRenderableFlag_ShadowCaster) <
					apObjectDataB->GetRenderFlagBit(eRenderableFlag_ShadowCaster);
		}
		//Material check
		if( apObjectDataA->GetMaterial() != apObjectDataB->GetMaterial())
		{
			return apObjectDataA->GetMaterial() < apObjectDataB->GetMaterial();
		}

#if defined(HPL2_VITA)
		const cHplMapStaticUserData* pUserDataA =
			static_cast<const cHplMapStaticUserData*>(
				static_cast<cSubMeshEntity*>(apObjectDataA)->GetUserData());
		const cHplMapStaticUserData* pUserDataB =
			static_cast<const cHplMapStaticUserData*>(
				static_cast<cSubMeshEntity*>(apObjectDataB)->GetUserData());
		if(pUserDataA->mbVitaLightingBatchCellValid !=
			pUserDataB->mbVitaLightingBatchCellValid)
		{
			// Spatially bounded runs come first so a non-combinable object cannot
			// become the first member of a following combinable run.
			return pUserDataA->mbVitaLightingBatchCellValid;
		}
		if(pUserDataA->mbVitaLightingBatchCellValid)
		{
			const cVitaForwardDecalBatchCell cellA =
				VitaStaticLightingBatchCell(pUserDataA);
			const cVitaForwardDecalBatchCell cellB =
				VitaStaticLightingBatchCell(pUserDataB);
			if(VitaForwardDecalBatchCellLess(cellA, cellB)) return true;
			if(VitaForwardDecalBatchCellLess(cellB, cellA)) return false;
			if(pUserDataA->mlVitaLightingBatchOrder !=
				pUserDataB->mlVitaLightingBatchOrder)
			{
				return pUserDataA->mlVitaLightingBatchOrder <
					pUserDataB->mlVitaLightingBatchOrder;
			}
		}
#endif

		return apObjectDataA->GetVertexBuffer() < apObjectDataB->GetVertexBuffer();
	}

	//-----------------------------------------------------------------------

	static bool SortStaticSubMeshesForBodies(const cHplMapPhysicsObject& aObjectDataA, const cHplMapPhysicsObject& aObjectDataB)
	{
		//Is shadow caster check
		if(	aObjectDataA.mpObject->GetRenderFlagBit(eRenderableFlag_ShadowCaster) !=
			aObjectDataB.mpObject->GetRenderFlagBit(eRenderableFlag_ShadowCaster))
		{
			return	aObjectDataA.mpObject->GetRenderFlagBit(eRenderableFlag_ShadowCaster) <
					aObjectDataB.mpObject->GetRenderFlagBit(eRenderableFlag_ShadowCaster);
		}
		//Material check
		//Check if next object is not part of sequence, if so combine current sequence.
		if( aObjectDataA.mpPhysicsMaterial != aObjectDataB.mpPhysicsMaterial)
		{
			return aObjectDataA.mpPhysicsMaterial < aObjectDataB.mpPhysicsMaterial;
		}

		//Char collider or not
		if( aObjectDataA.mbCharCollider  != aObjectDataB.mbCharCollider)
		{
			return aObjectDataA.mbCharCollider < aObjectDataB.mbCharCollider;
		}

		return aObjectDataA.mpObject->GetVertexBuffer() < aObjectDataA.mpObject->GetVertexBuffer();
	}

	//-----------------------------------------------------------------------
	
	void cWorldLoaderHplMap::IterateLeafNodesAndBuildMeshes(iRenderableContainerNode *apNode)
	{
		////////////////////////
		//Iterate children
		if(apNode->HasChildNodes())
		{
			tRenderableContainerNodeListIt childIt = apNode->GetChildNodeList()->begin();
			for(; childIt != apNode->GetChildNodeList()->end(); ++childIt)
			{
				iRenderableContainerNode *pChildNode = *childIt;
				IterateLeafNodesAndBuildMeshes(pChildNode);
			}
		}

		/////////////////////////////
		//Iterate objects
		if(apNode->HasObjects())
		{
			CombineAndCreateMeshesAndPhysics(apNode->GetObjectList());
		}	
	}

#if defined(HPL2_VITA)
	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::CountVitaTemporaryMeshReferences(
		iRenderableContainerNode *apNode)
	{
		if(apNode == NULL) return;
		for(tRenderableListIt objectIt = apNode->GetObjectList()->begin();
			objectIt != apNode->GetObjectList()->end(); ++objectIt)
		{
			cSubMeshEntity *pSubMesh =
				static_cast<cSubMeshEntity*>(*objectIt);
			cMeshEntity *pOwner = static_cast<cMeshEntity*>(
				pSubMesh->GetEntityParent());
			if(pOwner != NULL) ++mmapVitaTemporaryMeshReferences[pOwner];
		}
		for(tRenderableContainerNodeListIt childIt =
				apNode->GetChildNodeList()->begin();
			childIt != apNode->GetChildNodeList()->end(); ++childIt)
		{
			CountVitaTemporaryMeshReferences(*childIt);
		}
	}

	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::RetireVitaTemporaryMeshes(
		tRenderableList *apObjectList)
	{
		if(apObjectList == NULL) return;
		for(tRenderableListIt objectIt = apObjectList->begin();
			objectIt != apObjectList->end(); ++objectIt)
		{
			cSubMeshEntity *pSubMesh =
				static_cast<cSubMeshEntity*>(*objectIt);
			cMeshEntity *pOwner = static_cast<cMeshEntity*>(
				pSubMesh->GetEntityParent());
			std::map<cMeshEntity*, unsigned int>::iterator referenceIt =
				mmapVitaTemporaryMeshReferences.find(pOwner);
			if(referenceIt == mmapVitaTemporaryMeshReferences.end() ||
				referenceIt->second == 0)
			{
				continue;
			}
			--referenceIt->second;
			if(referenceIt->second != 0) continue;

			std::map<cMeshEntity*, tMeshEntityListIt>::iterator entryIt =
				mmapVitaTemporaryMeshEntries.find(pOwner);
			if(entryIt != mmapVitaTemporaryMeshEntries.end())
			{
				*entryIt->second = NULL;
				mmapVitaTemporaryMeshEntries.erase(entryIt);
			}
			mmapVitaTemporaryMeshReferences.erase(referenceIt);
			hplDelete(pOwner);
		}
	}
#endif
	
	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::CombineAndCreateMeshesAndPhysics(tRenderableList *apObjectList)
	{
		unsigned long lStartTime;
		lStartTime = cPlatform::GetApplicationTime();

		bool bCreateBodies = !mbLoadedCache;

		////////////////////
		//Set up vectors
		tRenderableVec vMeshObjects;
		std::vector<cHplMapPhysicsObject> vPhysicsObjects;

		vMeshObjects.resize(apObjectList->size());
		if(bCreateBodies)
			vPhysicsObjects.resize(apObjectList->size());

		if(gbLog) Log("Trying to combine %d objects for list %d\n",vMeshObjects.size(),apObjectList);

		////////////////////
		//Iterate the objects and add to vector
		tRenderableListIt it = apObjectList->begin();
		for(int i=0; it != apObjectList->end(); ++it, ++i)
		{
			iRenderable *pObject = *it;

			if(gbLog) Log("  Adding '%s'\n",pObject->GetName().c_str());

			/////////////////////
			//Preload and save physics material
			iPhysicsMaterial *pPhysicsMat = NULL;
			if(pObject->GetMaterial())
			{
				const tString& sMat = pObject->GetMaterial()->GetPhysicsMaterial();
				if(sMat != "")	pPhysicsMat = mpCurrentPhysicsWorld->GetMaterialFromName(sMat);
			}

			/////////////////////
			//Set object to arrays	
			vMeshObjects[i] = pObject;

			if(bCreateBodies)
			{
				cSubMeshEntity *pSubEnt =static_cast<cSubMeshEntity*>(pObject);
				cHplMapStaticUserData* pUserData = (cHplMapStaticUserData*)pSubEnt->GetUserData();

				vPhysicsObjects[i].mpObject = pSubEnt;
				vPhysicsObjects[i].mpPhysicsMaterial = pPhysicsMat;
				vPhysicsObjects[i].mpUserData = pUserData;
				vPhysicsObjects[i].mbCharCollider = pUserData->mbCharCollider;

				//Log("'%s': charcollider: %d\n", vPhysicsObjects[i].mpObject->GetName().c_str(), vPhysicsObjects[i].mbCharCollider);
			}
		}

		////////////////////
		//Sort the objects
		if(gbLog) Log(" Sorting objects!\n");
		std::sort(vMeshObjects.begin(), vMeshObjects.end(), SortStaticSubMeshesForMeshes);
		std::sort(vPhysicsObjects.begin(), vPhysicsObjects.end(), SortStaticSubMeshesForBodies);

		mlSortingTimeTotal += cPlatform::GetApplicationTime() - lStartTime;

		////////////////////
		// Create Meshes
		//  Iterate and combine when a found of combinable objects are found
		lStartTime = cPlatform::GetApplicationTime();
		if(gbLog) Log(" Check for mesh combination sequences!\n");

		int lFirstInSequence = 0; //Index of first object to be combined.
#if defined(HPL2_VITA)
		uint32_t lCombinedVertexCount = 0;
#endif
		for(size_t i=0; i< vMeshObjects.size(); ++i)
		{
			iRenderable *pMeshObject = vMeshObjects[i];

#if defined(HPL2_VITA)
			// Native forward meshes use 16-bit indices. Split otherwise-compatible
			// static-object runs before the combined vertex stream crosses that
			// bounded ABI; the desktop renderers can continue batching the full run.
			cHplMapStaticUserData* pCurrentObjectUserData =
				(cHplMapStaticUserData*)static_cast<cSubMeshEntity*>(
					pMeshObject)->GetUserData();
			const uint32_t lObjectVertexCount =
				pCurrentObjectUserData->mbVisible
					? static_cast<uint32_t>(
						pMeshObject->GetVertexBuffer()->GetVertexNum())
					: 0;
			if(!VitaGxmStaticMeshBatchCanAppend(0, lObjectVertexCount))
			{
				// An individually oversized source mesh is unsupported by the
				// U16 native layout. Isolate it so it cannot make otherwise valid
				// compatible meshes in the following run disappear with it.
				if(i > static_cast<size_t>(lFirstInSequence))
				{
					CombineObjectsAndCreateMeshEntity(vMeshObjects,
						lFirstInSequence, static_cast<int>(i) - 1);
				}
				CombineObjectsAndCreateMeshEntity(vMeshObjects,
					static_cast<int>(i), static_cast<int>(i));
				lFirstInSequence = static_cast<int>(i) + 1;
				lCombinedVertexCount = 0;
				continue;
			}
			if(i > static_cast<size_t>(lFirstInSequence) &&
				!VitaGxmStaticMeshBatchCanAppend(lCombinedVertexCount,
					lObjectVertexCount))
			{
				CombineObjectsAndCreateMeshEntity(vMeshObjects,
					lFirstInSequence, static_cast<int>(i) - 1);
				lFirstInSequence = static_cast<int>(i);
				lCombinedVertexCount = 0;
			}
			if(VitaGxmStaticMeshBatchCanAppend(lCombinedVertexCount,
				lObjectVertexCount))
				lCombinedVertexCount += lObjectVertexCount;
#endif

			if(gbLog) Log("  %d Checking '%s', material: %d, cast shadows: %d\n",i,pMeshObject->GetName().c_str(),
				pMeshObject->GetMaterial(),
				pMeshObject->GetRenderFlagBit(eRenderableFlag_ShadowCaster));

			////////////////////////
			//Check so this is not the last element in array
			if(i < vMeshObjects.size()-1)
			{
				////////////////////////////////////
				//Get the next object
				iRenderable *pNextObject = vMeshObjects[i+1];
				cSubMeshEntity *pNextSubEnt =static_cast<cSubMeshEntity*>(pNextObject);
				cHplMapStaticUserData *pNextObjectUserData = (cHplMapStaticUserData*)pNextSubEnt->GetUserData();

				////////////////////////////////////////
				//Check if next object is not part of sequence, if so combine current sequence.
				if(	pNextObject->GetMaterial() != pMeshObject->GetMaterial() ||
					pNextObject->GetRenderFlagBit(eRenderableFlag_ShadowCaster) != pMeshObject->GetRenderFlagBit(eRenderableFlag_ShadowCaster) ||
#if defined(HPL2_VITA)
					pCurrentObjectUserData->mbCombine == false ||
					!VitaStaticLightingBatchCellsMatch(
						pCurrentObjectUserData, pNextObjectUserData) ||
					!VitaStaticLightingBatchExtentFits(vMeshObjects,
						lFirstInSequence, static_cast<int>(i) + 1) ||
#endif
					pNextObjectUserData->mbCombine == false)
				{
					CombineObjectsAndCreateMeshEntity(vMeshObjects, lFirstInSequence, (int) i);
					lFirstInSequence = (int)i+1;
#if defined(HPL2_VITA)
					lCombinedVertexCount = 0;
#endif
				}
			}
			////////////////////////
			//If last just combine all left.
			else
			{
				CombineObjectsAndCreateMeshEntity(vMeshObjects, lFirstInSequence, (int)i);
			}
		}
		mlCombineMeshTimeTotal += cPlatform::GetApplicationTime() - lStartTime;

		////////////////////
		// Create Physics Bodies
		//  Iterate physics, combine and create!
		if(bCreateBodies==false) return;

		const int lIndexCountLimit = 50000;
		int lIndexCount =0;
		lStartTime = cPlatform::GetApplicationTime();
		if(gbLog) Log(" Check for body combination sequences!\n");
		lFirstInSequence = 0;
		for(size_t i=0; i< vPhysicsObjects.size(); ++i)
		{
			cHplMapPhysicsObject& physicsObject = vPhysicsObjects[i];

			if(physicsObject.mpUserData->mbCollides)
				lIndexCount += physicsObject.mpObject->GetVertexBuffer()->GetIndexNum();

			if(gbLog) Log("  %d Checking '%s', physics material: %d\n",i,physicsObject.mpObject->GetName().c_str(),
				physicsObject.mpPhysicsMaterial);

			////////////////////////
			//Check so this is not the last element in array
			if(i < vMeshObjects.size()-1)
			{
				cHplMapPhysicsObject& nextObject = vPhysicsObjects[i+1];

				///////////////////////////////
				//Check if next object is not part of sequence, if so combine current sequence.
				//Also check if max number of polys are now reached, if so compile too!
				if(	lIndexCount > lIndexCountLimit ||
					nextObject.mbCharCollider != physicsObject.mbCharCollider ||
					nextObject.mpPhysicsMaterial != physicsObject.mpPhysicsMaterial ||
					nextObject.mpObject->GetRenderFlagBit(eRenderableFlag_ShadowCaster) != physicsObject.mpObject->GetRenderFlagBit(eRenderableFlag_ShadowCaster))
				{
					CombineObjectsAndCreatePhysics(vPhysicsObjects, lFirstInSequence, (int) i);
					lFirstInSequence = (int)i+1;
					lIndexCount = 0;
				}
			}
			////////////////////////
			//If last just combine all left.
			else
			{
				CombineObjectsAndCreatePhysics(vPhysicsObjects, lFirstInSequence, (int)i);
			}
		}
		mlCombineBodyTimeTotal += cPlatform::GetApplicationTime() - lStartTime;
#if defined(HPL2_VITA)
		// Each temporary submesh belongs to exactly one compiled box-tree node.
		// Once that node has produced both its render and Newton batches, retire
		// source entities whose final submesh reference was consumed. This avoids
		// retaining thousands of native source meshes until the whole map is done.
		RetireVitaTemporaryMeshes(apObjectList);
#endif
	}
	
	//-----------------------------------------------------------------------

	struct cVertexDataArray
	{
		eVertexBufferElement mType;
		int mlElementNum;
	};

	void cWorldLoaderHplMap::CombineObjectsAndCreateMeshEntity(tRenderableVec &avObjects, int alFirstIdx, int alLastIdx)
	{
		if(gbLog) Log("  Combining objects %d -> %d\n", alFirstIdx, alLastIdx);

		///////////////////////////////////////////
		//Iterate objects to get the total amount of vertex data
		int lTotalVtxAmount =0;
		int lTotalIdxAmount =0;
		tString sName = "CombinedObjects"+cString::ToString(mlCombinedMeshNameCount);
		for(int i=alFirstIdx; i<=alLastIdx; ++i)
		{
			//Check if the sub mesh is visible, else skip
			cHplMapStaticUserData*pUserData = (cHplMapStaticUserData*)static_cast<cSubMeshEntity*>(avObjects[i])->GetUserData();
			if(pUserData->mbVisible==false) continue;

			//Check add the vertex num and index num from vertex buffer
			iVertexBuffer *pVtxBuffer = avObjects[i]->GetVertexBuffer();

			lTotalVtxAmount += pVtxBuffer->GetVertexNum();
			lTotalIdxAmount += pVtxBuffer->GetIndexNum();

			if(gbLog) Log("   '%s' has %d vtx and %d idx\n",avObjects[i]->GetName().c_str(),pVtxBuffer->GetVertexNum(),pVtxBuffer->GetIndexNum());
		}
		if(gbLog) Log("   Total amount %d vtx and %d idx\n",lTotalVtxAmount, lTotalIdxAmount);

		///////////////////////////////////////////
		//If no vertices, return and skip creation
		if(lTotalVtxAmount<=0 || lTotalIdxAmount <=0)
		{
			return;
		}

#if defined(HPL2_VITA)
		if(static_cast<uint32_t>(lTotalVtxAmount) >
			kVitaGxmMaximumStaticMeshVertices)
		{
			Error("[vita-gxm-map] Refusing oversized combined mesh '%s' "
				"with %d vertices; the native limit is %u.\n", sName.c_str(),
				lTotalVtxAmount, kVitaGxmMaximumStaticMeshVertices);
			return;
		}
#endif

		//Increase the name count
		mlCombinedMeshNameCount++; 

		///////////////////////////////////////////
		//Create the vertex buffer (skipping color!)
		iVertexBuffer *pVtxBuffer = mpGraphics->GetLowLevel()->CreateVertexBuffer(eVertexBufferType_Hardware, eVertexBufferDrawType_Tri,
																					eVertexBufferUsageType_Static,lTotalVtxAmount, lTotalIdxAmount);

		//Set up what data arrays to use
		const int lDataArrayNum = 5;
		cVertexDataArray lDataArrayTypes[lDataArrayNum] = 
		{ 
			{eVertexBufferElement_Position, 4},
			{eVertexBufferElement_Normal, 3},
			{eVertexBufferElement_Color0, 4},
			{eVertexBufferElement_Texture0, 3},
			{eVertexBufferElement_Texture1Tangent, 4}
		};
		float *pDataArray[lDataArrayNum];

		//Set up the data arrays
		for(int i=0;i<lDataArrayNum; ++i)
		{
			pVtxBuffer->CreateElementArray(lDataArrayTypes[i].mType,eVertexBufferElementFormat_Float, lDataArrayTypes[i].mlElementNum);
			pVtxBuffer->ResizeArray(lDataArrayTypes[i].mType, lTotalVtxAmount * lDataArrayTypes[i].mlElementNum);
			pDataArray[i] = pVtxBuffer->GetFloatArray(lDataArrayTypes[i].mType);		
		}
				
		//Set up and get indices
		pVtxBuffer->ResizeIndices(lTotalIdxAmount);
		unsigned int* pIndexArray = pVtxBuffer->GetIndices();
		
		///////////////////////////////////////////
		//Fill vertex buffer with data
		int lIdxOffset =0;
		for(int vtxbuffer=alFirstIdx; vtxbuffer<=alLastIdx; ++vtxbuffer)
		{
			//Check if the sub mesh is visible, else skip
			cHplMapStaticUserData*pUserData = (cHplMapStaticUserData*)static_cast<cSubMeshEntity*>(avObjects[vtxbuffer])->GetUserData();
			if(pUserData->mbVisible==false) continue;

			iRenderable *pObject = avObjects[vtxbuffer];

			if(gbLog) Log("   Copying data from '%s'\n", pObject->GetName().c_str());

			/////////////////////////////////////
			// Create a copy of the vertex buffer and transform it according to object
			iVertexBuffer *pSubVtxBuffer = pObject->GetVertexBuffer();
			iVertexBuffer *pTransformedVtxBuffer = pSubVtxBuffer->CreateCopy(	eVertexBufferType_Software, eVertexBufferUsageType_Static,
																				pSubVtxBuffer->GetVertexElementFlags());
			pTransformedVtxBuffer->Transform(pObject->GetWorldMatrix());
			
			//////////////////////////////////////////////////
			//Copy to each data array and increase the data pointer
            for(int i=0; i<lDataArrayNum;++i)
			{
				int lAmount = lDataArrayTypes[i].mlElementNum * pTransformedVtxBuffer->GetVertexNum();
				if(gbLog) Log("    copy from data %d: %d elements\n", i, lAmount);
				
				memcpy(pDataArray[i], pTransformedVtxBuffer->GetFloatArray(lDataArrayTypes[i].mType), lAmount * sizeof(float));

				pDataArray[i] += lAmount;
			}

			//////////////////////////////////////////////
			//Copy to index array (using offset from previous max) and increase index pointer and offset
			unsigned int* pTransIdxArray = pTransformedVtxBuffer->GetIndices();
			for(int i=0; i<pTransformedVtxBuffer->GetIndexNum(); ++i)
			{
				pIndexArray[i] = pTransIdxArray[i] + lIdxOffset;
			}

			lIdxOffset += pTransformedVtxBuffer->GetVertexNum();
			pIndexArray += pTransformedVtxBuffer->GetIndexNum();

			hplDelete(pTransformedVtxBuffer);
		}

		///////////////////////
		// All meshes batched into one buffer, compile it.
		pVtxBuffer->Compile(0);

		///////////////////////////////////////////
		//Create the mesh
		iRenderable *pFirstObject = avObjects[alFirstIdx];
		cSubMeshEntity *pFirstSubEnt = static_cast<cSubMeshEntity*>(pFirstObject);
		cMesh *pMesh = hplNew( cMesh, (sName, _W("") ,mpResources->GetMaterialManager(),mpResources->GetAnimationManager()) );

		cSubMesh *pSubMesh = pMesh->CreateSubMesh("SubMesh");
		
		//Set the vertex buffer
		pSubMesh->SetVertexBuffer(pVtxBuffer);

		//Set material
		cMaterial *pMaterial = pFirstObject->GetMaterial();
		if(pMaterial)
		{
			pMaterial->IncUserCount();
			pSubMesh->SetMaterial(pMaterial);
		}
		pSubMesh->SetMaterialName(pFirstSubEnt->GetSubMesh()->GetMaterialName());
		
		//Compile
		pSubMesh->Compile();
		
		///////////////////////////////////////////
		//Create the mesh entity
		cMeshEntity *pMeshEntity = mpCurrentWorld->CreateMeshEntity(sName,pMesh, true);
		
		//Set up variables
		pMeshEntity->SetRenderFlagBit(eRenderableFlag_ShadowCaster, pFirstObject->GetRenderFlagBit(eRenderableFlag_ShadowCaster));

		//Add to list
		mlstStaticMeshEntities.push_back(pMeshEntity);
		mlStaticMeshEntitiesCreated++;

#if defined(HPL2_VITA)
		// Bounds, physics input, and the persistent native upload are complete.
		// The writable Vita cache serializes the packed native upload, so retaining
		// another full set of Float streams only multiplies peak memory on dense
		// custom maps.
		cVertexBufferVitaGxm *pVitaVertexBuffer =
			static_cast<cVertexBufferVitaGxm*>(pVtxBuffer);
		if(!pVitaVertexBuffer->ReleaseStaticCpuVertexData())
		{
			Warning("[vita-gxm-map] Could not release CPU vertices for combined "
				"mesh '%s'.\n", sName.c_str());
		}
#endif
	}

	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::CombineObjectsAndCreatePhysics(std::vector<cHplMapPhysicsObject> &avObjects, int alFirstIdx, int alLastIdx)
	{
		if(gbLog) Log("  Combining objects %d -> %d\n", alFirstIdx, alLastIdx);
		const int lMaxIndices= 30;

		///////////////////////////////////////////
		//Iterate objects to get the total amount of vertex data
		int lTotalVtxAmount =0;
		int lTotalIdxAmount =0;
		tString sName = "CombinedObjects"+cString::ToString(mlCombinedBodyNameCount);
		for(int i=alFirstIdx; i<=alLastIdx; ++i)
		{
			if(avObjects[i].mpUserData->mbCollides==false) continue;

			iVertexBuffer *pVtxBuffer = avObjects[i].mpObject->GetVertexBuffer();
			
			//Do a special debug test and skip highpoly entities, loading the map faster.
            if((mlCurrentFlags & eWorldLoadFlag_FastPhysicsLoad) && pVtxBuffer->GetIndexNum() > lMaxIndices)	continue;
			

			lTotalVtxAmount += pVtxBuffer->GetVertexNum();
			lTotalIdxAmount += pVtxBuffer->GetIndexNum();

			if(gbLog) Log("   '%s' has %d vtx and %d idx\n",avObjects[i].mpObject->GetName().c_str(),pVtxBuffer->GetVertexNum(),pVtxBuffer->GetIndexNum());
		}
		if(gbLog) Log("   Total amount %d vtx and %d idx\n",lTotalVtxAmount, lTotalIdxAmount);

		///////////////////////////////////////////
		//If no vertex buffers, then just exit
		if(lTotalVtxAmount<=0 || lTotalIdxAmount<=0)
		{
			return;
		}
		mlCombinedBodyNameCount++;


		///////////////////////////////////////////
		//Create the vertex buffer (skipping color!)
		iVertexBuffer *pVtxBuffer = mpGraphics->GetLowLevel()->CreateVertexBuffer(	eVertexBufferType_Software, eVertexBufferDrawType_Tri,
																					eVertexBufferUsageType_Dynamic,lTotalVtxAmount, lTotalIdxAmount);

		pVtxBuffer->CreateElementArray(eVertexBufferElement_Position,eVertexBufferElementFormat_Float, 4);
		pVtxBuffer->ResizeArray(eVertexBufferElement_Position, lTotalVtxAmount * 4);
		float *pDataArray = pVtxBuffer->GetFloatArray(eVertexBufferElement_Position);		
		
		//Set up and get indices
		pVtxBuffer->ResizeIndices(lTotalIdxAmount);
		unsigned int* pIndexArray = pVtxBuffer->GetIndices();

		///////////////////////////////////////////
		//Fill vertex buffer with data
		int lIdxOffset =0;
		for(int vtxbuffer=alFirstIdx; vtxbuffer<=alLastIdx; ++vtxbuffer)
		{
			if(avObjects[vtxbuffer].mpUserData->mbCollides==false) continue;

			cSubMeshEntity *pObject = avObjects[vtxbuffer].mpObject;

			////////////////////////////
			//Add colliders if any
			cSubMesh *pSubMesh =  avObjects[vtxbuffer].mpObject->GetSubMesh();
			
			//Do a special debug test and skip highpoly entities, loading the map faster.
			if((mlCurrentFlags & eWorldLoadFlag_FastPhysicsLoad) && pSubMesh->GetVertexBuffer()->GetIndexNum() > lMaxIndices) continue;
			
			if(gbLog) Log("   Copying position data from '%s'\n", pObject->GetName().c_str());

			////////////////////////
			//Get vertex copy and transform
			iVertexBuffer *pSubVtxBuffer = pObject->GetVertexBuffer();
#if defined(HPL2_VITA)
			// Newton consumes only CPU positions and indices here. Building a
			// temporary compiled forward vertex stream for every source object
			// retained another 72 bytes per vertex at the map-loading peak.
			const float *pSourcePositions =
				pSubVtxBuffer->GetFloatArray(eVertexBufferElement_Position);
			const unsigned int *pSourceIndices = pSubVtxBuffer->GetIndices();
			const int lSourceStride =
				pSubVtxBuffer->GetElementNum(eVertexBufferElement_Position);
			const int lSourceVertexCount = pSubVtxBuffer->GetVertexNum();
			const int lSourceIndexCount = pSubVtxBuffer->GetIndexNum();
			const cMatrixf& mtxWorld = pObject->GetWorldMatrix();
			for(int vertex = 0; vertex < lSourceVertexCount; ++vertex)
			{
				const float *pSource =
					pSourcePositions + vertex * lSourceStride;
				const cVector3f transformed = cMath::MatrixMul(mtxWorld,
					cVector3f(pSource[0], pSource[1], pSource[2]));
				pDataArray[0] = transformed.x;
				pDataArray[1] = transformed.y;
				pDataArray[2] = transformed.z;
				pDataArray[3] = lSourceStride > 3 ? pSource[3] : 1.0f;
				pDataArray += 4;
			}
			for(int index = 0; index < lSourceIndexCount; ++index)
				pIndexArray[index] = pSourceIndices[index] + lIdxOffset;
			lIdxOffset += lSourceVertexCount;
			pIndexArray += lSourceIndexCount;
#else
			iVertexBuffer *pTransformedVtxBuffer = pSubVtxBuffer->CreateCopy(
				eVertexBufferType_Software, eVertexBufferUsageType_Static,
				eVertexElementFlag_Position);
			pTransformedVtxBuffer->Transform(pObject->GetWorldMatrix());

			////////////////////////
			//Copy the data
			int lAmount = pTransformedVtxBuffer->GetVertexNum() * 4;

			if(gbLog) Log("    Amount: %d\n", lAmount);

			memcpy(pDataArray,
				pTransformedVtxBuffer->GetFloatArray(
					eVertexBufferElement_Position),
				lAmount * sizeof(float));
			pDataArray += lAmount;

			//Copy to index array and increase index pointer
			unsigned int* pTransIdxArray = pTransformedVtxBuffer->GetIndices();
			for(int i=0; i<pTransformedVtxBuffer->GetIndexNum(); ++i)
				pIndexArray[i] = pTransIdxArray[i] + lIdxOffset;

			lIdxOffset += pTransformedVtxBuffer->GetVertexNum();
			pIndexArray += pTransformedVtxBuffer->GetIndexNum();

			hplDelete(pTransformedVtxBuffer);
#endif
		}

#if !defined(HPL2_VITA)
		pVtxBuffer->Compile(0);
#endif


		///////////////////////////////////////////
		//Create the mesh physics body
		iRenderable *pFirstObject = avObjects[alFirstIdx].mpObject;
		
		iCollideShape *pShape = mpCurrentPhysicsWorld->CreateMeshShape(pVtxBuffer);
		hplDelete(pVtxBuffer);
		
		iPhysicsBody *pBody = mpCurrentPhysicsWorld->CreateBody(sName,pShape);
		pBody->SetMass(0);

		bool bCastShadows = pFirstObject->GetRenderFlagBit(eRenderableFlag_ShadowCaster);
		pBody->SetBlocksLight(bCastShadows);

		pBody->SetCollide(!avObjects[alFirstIdx].mbCharCollider);

		mlstStaticMeshBodies.push_back(pBody);
		mlStaticMeshBodiesCreated++;

		if(avObjects[alFirstIdx].mpPhysicsMaterial) pBody->SetMaterial(avObjects[alFirstIdx].mpPhysicsMaterial);
	}


	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::CreateStaticObjectEntity(cXmlElement* apElement, tMeshEntityList& alstMeshEntities,
														cRenderableContainer_BoxTree *apContainer)
	{
		////////////////////////////////
		//Load properties
		tString sName = apElement->GetAttributeString("Name");
		tString sFileName;
		
		//File name
		int lFileNameIdx = apElement->GetAttributeInt("FileIndex",-1);
		if(lFileNameIdx < 0)
		{
			apElement->GetAttributeString("MeshFilename");
			if(sFileName=="") sFileName = apElement->GetAttributeString("Filename");
		}
		else
		{
			if(lFileNameIdx < (int)mvFileIndices_StaticObjects.size())
			{
				sFileName = mvFileIndices_StaticObjects[lFileNameIdx];
			}
			else
			{
				Error("Could not load static object '%s', File index: %d does is out of bounds!\n", sName.c_str(), lFileNameIdx);
				return;
			}
		}
		
		cVector3f vPosition = apElement->GetAttributeVector3f("WorldPos",0);
		cVector3f vScale = apElement->GetAttributeVector3f("Scale",1);
		cVector3f vRotation = apElement->GetAttributeVector3f("Rotation",0);
		
		bool bCollides = apElement->GetAttributeBool("Collides", true);
		bool bCastsShadows = apElement->GetAttributeBool("CastShadows", true);

		int lID = apElement->GetAttributeInt("ID",-1);

		//Make sure the transform is valid
		if(CheckTransformValidity(sName, vPosition, vRotation, vScale)==false)
		{
			return;
		}

		////////////////////////////////
		//Create mesh entity
		cMesh* pMesh = mpResources->GetMeshManager()->CreateMesh(sFileName);
		if(pMesh == NULL){
			Error("Could not load mesh '%s'\n", sFileName.c_str());
			return;
		}
		
		//////////////////////
		//RENDER_DEBUG
		/*cMeshEntity* pDebugMeshEntity = mpCurrentWorld->CreateMeshEntity(sName, pMesh);
		pDebugMeshEntity->SetWorldMatrix(cMath::MatrixMul(cMath::MatrixRotate(vRotation, eEulerRotationOrder_XYZ),cMath::MatrixScale(vScale)));
		pDebugMeshEntity->SetPosition(vPosition);
		return;*/
		
		
		cMeshEntity* pMeshEntity = hplNew( cMeshEntity, (sName,pMesh,
														mpResources->GetMaterialManager(),
														mpResources->GetMeshManager(), 
														mpResources->GetAnimationManager()) );
		pMeshEntity->SetRenderFlagBit(eRenderableFlag_ShadowCaster, bCastsShadows);
		pMeshEntity->SetUniqueID(lID);

		alstMeshEntities.push_back(pMeshEntity);


		///////////////////////
		// Check if there is a collider (non character collider!)
		// NOTE: Even though cache is loaded, we still want to add all of these to keep the tree the same!
		bool bHasNormalColliderShapeMesh = false;
		if(bCollides)
		{
			for(int i=0; i<pMeshEntity->GetSubMeshEntityNum(); ++i)
			{
				cSubMeshEntity *pSubEnt = pMeshEntity->GetSubMeshEntity(i);
				cSubMesh *pSubMesh = pSubEnt->GetSubMesh();
				if( cString::Sub(pSubMesh->GetName(),0,1)== "_")
				{
					if( cString::Sub(pSubMesh->GetName(),0,9)== "_collider")
					{
						bHasNormalColliderShapeMesh = true;
						break;
					}
				}
			}
		}

		///////////////////////
		// Add all sub meshes to a new vector
		for(int i=0; i<pMeshEntity->GetSubMeshEntityNum(); ++i)
		{
			cSubMeshEntity *pSubEnt = pMeshEntity->GetSubMeshEntity(i);
			cSubMesh *pSubMesh = pSubEnt->GetSubMesh();
			cMaterial *pMaterial = pSubEnt->GetMaterial();

            ////////////////////////////////
			//If there are (non-char) collide shapes, do not create body from mesh! 
			bool bCreateMeshCollider = bCollides; 
			if(bCreateMeshCollider)
			{
				for(int j=0; j<pSubMesh->GetColliderNum(); ++j)
				{
					if(pSubMesh->GetCollider(j)->mbCharCollider==false) 
						bCreateMeshCollider = false;
				}
			}

			////////////////////////////////
			//Is this a collider shape mesh?
			bool bIsColliderMeshShape = false;
			bool bIsCharCollider = false;
			{
				//All non mesh shapes shall skip creating a collider if there is a normal collider shape.
				if(bHasNormalColliderShapeMesh)	bCreateMeshCollider = false; 

				if( cString::Sub(pSubMesh->GetName(),0,1)== "_")
				{
					if(cString::Sub(pSubMesh->GetName(),0,9)== "_collider")
					{
						bCreateMeshCollider = true;
						bIsColliderMeshShape = true;
					}
					else if(cString::Sub(pSubMesh->GetName(),0,13)== "_charcollider")
					{
						bCreateMeshCollider = true;
						bIsColliderMeshShape = true;
						bIsCharCollider = true;
					}
				}
			}

			//No need to create mesh since it would be non-colliding and invisible!
			if(bCollides == false && bIsColliderMeshShape) continue;
			
			////////////////////////////////
			//Create user data
			cHplMapStaticUserData *pUserData = hplNew(cHplMapStaticUserData, ());
			pUserData->mvScale = vScale;
			pUserData->mbCollides = bCreateMeshCollider;
			pUserData->mbVisible = !bIsColliderMeshShape;
			pUserData->mbCharCollider = bIsCharCollider;

			//If one sided and world reflector, do not combine!
#if defined(HPL2_VITA)
			pUserData->mbCombine =
				VitaMapStaticSubMeshCanShareBatch(pSubMesh, pMaterial);
#else
			if(pSubMesh->GetIsOneSided() && pMaterial && pMaterial->HasWorldReflection())
				pUserData->mbCombine = false;
			else
				pUserData->mbCombine = true;
#endif

			
			pSubEnt->SetUserData(pUserData);
			mlstTempStaticUserData.push_back(pUserData);

			apContainer->Add(pSubEnt);
		}
		
		////////////////////////////////
		//Create shape bodies
		if(bCollides)
		{
			cMatrixf mtxBodyTransform = cMath::MatrixRotate(vRotation, eEulerRotationOrder_XYZ);
			mtxBodyTransform.SetTranslation(vPosition);

			for(int i=0; i<pMeshEntity->GetSubMeshEntityNum(); ++i)
			{
				cSubMeshEntity *pSubEnt = pMeshEntity->GetSubMeshEntity(i);
				CreateSubMeshShapeBodies(pSubEnt, mtxBodyTransform, vScale);
			}
		}

		
		////////////////////////////////
		//Setup mesh entity
		pMeshEntity->SetWorldMatrix(cMath::MatrixMul(cMath::MatrixRotate(vRotation, eEulerRotationOrder_XYZ),cMath::MatrixScale(vScale)));
		pMeshEntity->SetPosition(vPosition);
	}

	//-----------------------------------------------------------------------
	
	void cWorldLoaderHplMap::CreateSubMeshShapeBodies(cSubMeshEntity *apSubEnt, const cMatrixf &a_mtxTransform, const cVector3f& avScale)
	{
		cSubMesh *pSubMesh = apSubEnt->GetSubMesh();
		if(pSubMesh->GetColliderNum() <= 0) return;
		
		std::vector<cHplMapShape*> vCharColliders;
		std::vector<cHplMapShape*> vNormalColliders;

		vCharColliders.reserve(pSubMesh->GetColliderNum());
		vNormalColliders.reserve(pSubMesh->GetColliderNum());

		//////////////////////////////////
		//Iterate colliders and create shapes
		for(int i=0; i<pSubMesh->GetColliderNum(); ++i)
		{
			cMeshCollider *pMeshCollider = pSubMesh->GetCollider(i);

			cHplMapShape *pMapShape = hplNew(cHplMapShape, ());
			
			pMapShape->m_mtxOffset = pMeshCollider->m_mtxOffset;
			pMapShape->m_mtxOffset.SetTranslation(pMeshCollider->m_mtxOffset.GetTranslation() * avScale);
			pMapShape->mType = pMeshCollider->mType;
			pMapShape->mvSize = pMeshCollider->mvSize * avScale;

			if(pMeshCollider->mbCharCollider)
				vCharColliders.push_back(pMapShape);
			else
				vNormalColliders.push_back(pMapShape);
		}

		//////////////////////////////////
		//Iterate shapes and create bodies
		for(int i=0; i<2; ++i)
		{
			if(i==0 && vNormalColliders.empty()) continue;
			if(i==1 && vCharColliders.empty()) continue;

			std::vector<cHplMapShape*> *pColliderVec = i==0 ? &vNormalColliders : &vCharColliders;
			
			/////////////////////////////////////
			// Create the saved data (to save in cache(
			cHplMapShapeBody *pShapeBody = hplNew(cHplMapShapeBody, () );
            pShapeBody->mbCharCollider = (i==1);			
			pShapeBody->m_mtxTransform = a_mtxTransform;
			pShapeBody->mvColliders = *pColliderVec;
			pShapeBody->mbBlocksLight = apSubEnt->GetRenderFlagBit(eRenderableFlag_ShadowCaster);
			pShapeBody->msMaterial = apSubEnt->GetMaterial()->GetPhysicsMaterial();
			
			mlstStaticShapeBodies.push_back(pShapeBody);

			/////////////////////////////////////
			// Create Shapes Body
#if !defined(HPL2_VITA)
			CreateShapeBody(pShapeBody);
#endif
		}
	}

	//-----------------------------------------------------------------------

	iPhysicsBody* cWorldLoaderHplMap::CreateShapeBody(
		cHplMapShapeBody* apShapeBody)
	{
		////////////////////////////////////
		// Create sub shapes
		std::vector<iCollideShape*> vShapes;
		vShapes.resize(apShapeBody->mvColliders.size());
		
		for(size_t i=0; i<vShapes.size(); ++i)
		{
			cHplMapShape* pMapShape = apShapeBody->mvColliders[i];
			cMatrixf *pOffset = &pMapShape->m_mtxOffset;

			switch(pMapShape->mType)
			{
			case eCollideShapeType_Box: 
				vShapes[i] = mpCurrentPhysicsWorld->CreateBoxShape(pMapShape->mvSize,pOffset);
				break;
			case eCollideShapeType_Sphere: 
				vShapes[i] = mpCurrentPhysicsWorld->CreateSphereShape(pMapShape->mvSize,pOffset);
				break;
			case eCollideShapeType_Cylinder: 
				vShapes[i] = mpCurrentPhysicsWorld->CreateCylinderShape(pMapShape->mvSize.x,pMapShape->mvSize.y,pOffset);
				break;
			case eCollideShapeType_Capsule: 
				vShapes[i] = mpCurrentPhysicsWorld->CreateCapsuleShape(pMapShape->mvSize.x,pMapShape->mvSize.y,pOffset);
				break;
			}
		}

		/////////////////////////////////////
		// Create final shape
		iCollideShape *pShape = NULL;
		if(vShapes.size() > 1)	pShape = mpCurrentPhysicsWorld->CreateCompundShape(vShapes);
		else					pShape = vShapes[0];

		/////////////////////////////////////
		// Create Body
		iPhysicsBody *pBody = mpCurrentPhysicsWorld->CreateBody("ShapeBody",pShape);
		pBody->SetCollide(!apShapeBody->mbCharCollider);

		pBody->SetBlocksLight(apShapeBody->mbBlocksLight);

		iPhysicsMaterial *pPhysicsMat = mpCurrentPhysicsWorld->GetMaterialFromName(apShapeBody->msMaterial);
		pBody->SetMaterial(pPhysicsMat);
		pBody->SetMatrix(apShapeBody->m_mtxTransform);
		return pBody;
	}

	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::CreatePrimitive(	cXmlElement* apElement, tMeshEntityList& alstMeshEntities,
												cRenderableContainer_BoxTree *apContainer)
	{
		////////////////////////////////
		//Load Main Properties
		cMeshEntity *pMeshEntity = NULL;

		tString sType = apElement->GetValue();
		tString sName = apElement->GetAttributeString("Name");
		tString sMaterial = apElement->GetAttributeString("Material");
		tString sMaterialName = sMaterial;
		bool bCastsShadows = apElement->GetAttributeBool("CastShadows", true);
		bool bCollides = apElement->GetAttributeBool("Collides", true);
		int lID = apElement->GetAttributeInt("ID",-1);

		if((mlCurrentFlags & eWorldLoadFlag_FastStaticLoad))
			sMaterial = mpResources->GetMeshManager()->GetFastloadMaterial();
		
		cVector3f vPosition = apElement->GetAttributeVector3f("WorldPos",0);
		cVector3f vScale = apElement->GetAttributeVector3f("Scale",1);
		cVector3f vRotation = apElement->GetAttributeVector3f("Rotation",0);

		//Make sure the transform is valid
		if(CheckTransformValidity(sName, vPosition, vRotation, vScale)==false)
		{
			return;
		}

		//////////////////////////////////
		// Plane
		if(sType == "Plane")
		{
			cVector3f vStartCorner = apElement->GetAttributeVector3f("StartCorner",0);
			cVector3f vEndCorner = apElement->GetAttributeVector3f("EndCorner",0);
			tVector2fVec vUVCorners;
			for(int i=0;i<4;++i)
				vUVCorners.push_back(apElement->GetAttributeVector2f("Corner" + cString::ToString(i+1) + "UV"));

			//Create the mesh
			cMesh *pMesh = mpGraphics->GetMeshCreator()->CreatePlane(sName,vStartCorner,vEndCorner,
																	 vUVCorners[0],vUVCorners[1], vUVCorners[2], vUVCorners[3], 
																	 sMaterial);


			//////////////////////
			//RENDER_DEBUG
			/*cMeshEntity* pDebugMeshEntity = mpCurrentWorld->CreateMeshEntity(sName, pMesh);
			pDebugMeshEntity->SetWorldMatrix(cMath::MatrixMul(cMath::MatrixRotate(vRotation, eEulerRotationOrder_XYZ),cMath::MatrixScale(vScale)));
			pDebugMeshEntity->SetPosition(vPosition);
			return;*/

			//Create mesh entity
			pMeshEntity = hplNew( cMeshEntity, (sName,pMesh,
												mpResources->GetMaterialManager(),
												mpResources->GetMeshManager(), 
												mpResources->GetAnimationManager()) );
			pMeshEntity->SetRenderFlagBit(eRenderableFlag_ShadowCaster, bCastsShadows);
			pMeshEntity->GetSubMeshEntity(0)->GetSubMesh()->SetMaterialName(sMaterialName);
		}

		//////////////////////////////////
		// General Final Stuff
		if(pMeshEntity)
		{
			//Set the transform
			pMeshEntity->SetWorldMatrix(cMath::MatrixMul(cMath::MatrixRotate(vRotation, eEulerRotationOrder_XYZ),cMath::MatrixScale(vScale)));
			pMeshEntity->SetPosition(vPosition);

			//Id
			pMeshEntity->SetUniqueID(lID);

			//Add the mesh entity.
			alstMeshEntities.push_back(pMeshEntity);

			// Add all sub meshes to a new vector
			for(int i=0; i<pMeshEntity->GetSubMeshEntityNum(); ++i)
			{
				cSubMeshEntity *pSubEnt = pMeshEntity->GetSubMeshEntity(i);
				cSubMesh *pSubMesh = pSubEnt->GetSubMesh();
				cMaterial *pMaterial = pSubEnt->GetMaterial();

				cHplMapStaticUserData *pUserData = hplNew(cHplMapStaticUserData, ());
				pUserData->mvScale = 1;
				pUserData->mbCollides = bCollides;
				pUserData->mbVisible = true;
				pUserData->mbCharCollider = false;
				
				//If one sided and world reflector, do not combine!
#if defined(HPL2_VITA)
				pUserData->mbCombine =
					VitaMapStaticSubMeshCanShareBatch(pSubMesh, pMaterial);
#else
				if(pSubMesh->GetIsOneSided() && pMaterial->HasWorldReflection())
					pUserData->mbCombine = false;
				else
					pUserData->mbCombine = true;
#endif
				

				pSubEnt->SetUserData(pUserData);
				mlstTempStaticUserData.push_back(pUserData);
				
				apContainer->Add(pSubEnt);
			}
		}

	}

	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::CreateDecal(	cXmlElement* apElement, tMeshEntityList& alstMeshEntities,
											cRenderableContainer_BoxTree *apDecalContainer)
	{
		////////////////////////////////
		//Load Main Properties
		cMeshEntity *pMeshEntity = NULL;

		///Properties
		tString sName = apElement->GetAttributeString("Name");
		cColor decalColor = apElement->GetAttributeColor("Color", cColor(1,1));
		int lID = apElement->GetAttributeInt("ID",-1);

		///Material
		tString sMaterial="";
		int lFileNameIdx = apElement->GetAttributeInt("MaterialIndex",-1);
		if(lFileNameIdx < 0)
		{
			sMaterial = apElement->GetAttributeString("Material");
		}
		else
		{
			if(lFileNameIdx < (int)mvFileIndices_Decals.size())
			{
				sMaterial = mvFileIndices_Decals[lFileNameIdx];			
			}
			else
			{
				Error("Could not load decal '%s'! File index %d is out of bounds!\n", sName.c_str(), lFileNameIdx);
				return;
			}
			
		}
		
		////////////////////////////////
		//Load Vertex data
		cXmlElement* pDecalMeshElem = apElement->GetFirstElement("DecalMesh");
		cMesh* pMesh = cEngineFileLoading::LoadDecalMeshHelper(pDecalMeshElem, mpGraphics, mpResources, sName, sMaterial, decalColor);
		if(pMesh==NULL)	return;
		
		//////////////////////
		//RENDER_DEBUG:
		/*cMeshEntity* pDebugMeshEntity = mpCurrentWorld->CreateMeshEntity(sName, pMesh);
		return;*/

		//////////////////////////
		// Create mesh entity
		pMeshEntity = hplNew( cMeshEntity, (sName,pMesh,
											mpResources->GetMaterialManager(),
											mpResources->GetMeshManager(), 
											mpResources->GetAnimationManager()) );
		
		//////////////////////////////////
		// General Final Stuff
		if(pMeshEntity)
		{
			//Add the mesh entity.
			alstMeshEntities.push_back(pMeshEntity);

			//Id
			pMeshEntity->SetUniqueID(lID);
            
			// Add all sub meshes to a new vector
			for(int i=0; i<pMeshEntity->GetSubMeshEntityNum(); ++i)
			{
				cSubMeshEntity *pSubEnt = pMeshEntity->GetSubMeshEntity(i);

				cHplMapStaticUserData *pUserData = hplNew(cHplMapStaticUserData, ());
				pUserData->mvScale = 1;
				pUserData->mbCollides = false;
				pUserData->mbVisible = true;
				pUserData->mbCharCollider = false;
#if defined(HPL2_VITA)
				// Multiplicative decals inherit the already-lit destination and retain
				// unrestricted static batching. Source-contributing decals may batch only
				// inside a bounded spatial cell; the combination pass additionally caps
				// the actual union AABB diagonal and calculates final bounds from vertices.
				cMaterial *pDecalMaterial = pSubEnt->GetMaterial();
				const eVitaForwardDecalBlendBehavior blendBehavior =
					VitaForwardDecalBlendBehaviorFromMaterialBlendMode(
						pDecalMaterial != NULL
							? pDecalMaterial->GetBlendMode()
							: eMaterialBlendMode_LastEnum);
				pUserData->mbCombine =
					VitaForwardDecalCanShareLightingBatch(blendBehavior);
				if(VitaForwardDecalCanShareSpatialLightingBatch(blendBehavior))
				{
					const cVector3f center =
						pSubEnt->GetBoundingVolume()->GetWorldCenter();
					cVitaForwardDecalBatchCell cell;
					if(VitaForwardDecalBuildBatchCell(center.x, center.y,
						center.z, cell))
					{
						pUserData->mbCombine = true;
						pUserData->mbVitaLightingBatchCellValid = true;
						pUserData->mlVitaLightingBatchCellX = cell.mlX;
						pUserData->mlVitaLightingBatchCellY = cell.mlY;
						pUserData->mlVitaLightingBatchCellZ = cell.mlZ;
						pUserData->mlVitaLightingBatchOrder =
							mlVitaLightingBatchOrder++;
					}
				}
#else
				// Deferred renderers light the destination after decals are composed,
				// so same-material decals retain the original static batching policy.
				pUserData->mbCombine = true;
#endif

				pSubEnt->SetUserData(pUserData);
				mlstTempStaticUserData.push_back(pUserData);

				apDecalContainer->Add(pSubEnt);
			}
		}

	}
	
	//-----------------------------------------------------------------------

	static cMeshEntity* GetAndRemoveMeshEntity(tMeshEntityList& alstMeshEntities, int alID)
	{
		for(tMeshEntityListIt it = alstMeshEntities.begin(); it != alstMeshEntities.end(); ++it)
		{
			cMeshEntity *pEntity = *it;
			if(pEntity->GetUniqueID() == alID)
			{
				alstMeshEntities.erase(it);
				return pEntity;
			}
		}
		return NULL;
	}

	void cWorldLoaderHplMap::CreateStaticObjectCombo(	cXmlElement* apElement, tMeshEntityList& alstMeshEntities,
														cRenderableContainer_BoxTree *apContainer)
	{
		tMeshEntityList lstCombineMeshes;
		tRenderableList lstCombineSubMeshes;
		
		////////////////////////////
		// Get the list of Ids
		int lGroupID =  apElement->GetAttributeInt("ID", -1);
		tString sObjIds = apElement->GetAttributeString("ObjIds","");
		tIntVec vObjIds;
		cString::GetIntVec(sObjIds, vObjIds);

		////////////////////////////
		// Iterate object ids
        for(size_t i=0; i<vObjIds.size(); ++i)
		{
			int lID = vObjIds[i];

			///////////////////////////
			//Get the mesh entity
			cMeshEntity *pMeshEnt = GetAndRemoveMeshEntity(alstMeshEntities, lID);
			if(pMeshEnt==NULL)
			{
				Warning(" Object id %d in group %d does not exist!\n", lID, lGroupID);
				continue;
			}
		
			lstCombineMeshes.push_back(pMeshEnt);
			for(int i=0; i<pMeshEnt->GetSubMeshEntityNum(); ++i)
			{
				lstCombineSubMeshes.push_back(pMeshEnt->GetSubMeshEntity(i));
			}
		}

		if(lstCombineMeshes.empty()) return;

		////////////////////////////
		// Combine the sub meshes and create meshes and bodies
		CombineAndCreateMeshesAndPhysics(&lstCombineSubMeshes);
		
		////////////////////////////
		// Destroy all the mesh entities
		for(tMeshEntityListIt it = lstCombineMeshes.begin(); it != lstCombineMeshes.end(); ++it)
		{
			cMeshEntity *pMeshEnt = *it;
            
			for(int i=0; i<pMeshEnt->GetSubMeshEntityNum(); ++i)
			{
				apContainer->Remove(pMeshEnt->GetSubMeshEntity(i));
			}
			hplDelete(pMeshEnt);
		}
	}
	
	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::LoadEntities(cXmlElement* apXmlContents)
	{
		if(mlCurrentFlags & eWorldLoadFlag_FastEntityLoad)
			mpResources->GetMeshManager()->SetUseFastloadMaterial(true);

		//List that contain light and billboard connections
		tEFL_LightBillboardConnectionList lstLightBillboardListConnections;

		/////////////////////////////////////
		//Iterate all entities in contents
		cXmlElement* pXmlEntities = apXmlContents->GetFirstElement("Entities");
		cXmlNodeListIterator it = pXmlEntities->GetChildIterator();
		while(it.HasNext())
		{
			cXmlElement* pXmlEntity = it.Next()->ToElement();

			CreateLoadedEntity(pXmlEntity, &lstLightBillboardListConnections);
		}

		/////////////////////////////////////
		//Set up light and billboard connections
		tEFL_LightBillboardConnectionListIt connIt = lstLightBillboardListConnections.begin();
		for(; connIt != lstLightBillboardListConnections.end(); ++connIt)
		{
			cEFL_LightBillboardConnection& lightConnect = *connIt;

			cBillboard *pBB = mpCurrentWorld->GetBillboardFromUniqueID(lightConnect.msBillboardID);
			iLight *pLight = mpCurrentWorld->GetLight(lightConnect.msLightName);

			if(pLight==NULL)
			{
				Warning("Light with name '%s' does not exist!",lightConnect.msLightName.c_str());
				continue;
			}
			if(pBB==NULL)
			{
				Warning("Billboard with id '%d' does not exist!",lightConnect.msBillboardID);
				continue;
			}

			pLight->AttachBillboard(pBB, pBB->GetColor());
		}
		
		
		//Set fast entity load
		if(mlCurrentFlags & eWorldLoadFlag_FastEntityLoad)
			mpResources->GetMeshManager()->SetUseFastloadMaterial(false);
	}

	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::CreateLoadedEntity(cXmlElement* apElement, tEFL_LightBillboardConnectionList *apLightBillboardList)
	{
		tString sObjectType = apElement->GetValue();

		//////////////////////////
		//Entity or Area
		if(sObjectType == "Entity" || sObjectType == "Area")
		{
			tString sName = apElement->GetAttributeString("Name");
			int lID = apElement->GetAttributeInt("ID");
			bool bActive = apElement->GetAttributeBool("Active", true);
			cVector3f vPosition = apElement->GetAttributeVector3f("WorldPos",0);
			cVector3f vScale = apElement->GetAttributeVector3f("Scale",1);
			cVector3f vRotation = apElement->GetAttributeVector3f("Rotation",0);

			//Make sure the transform is valid
			if(CheckTransformValidity(sName, vPosition, vRotation, vScale)==false)
			{
				return;
			}

			//////////////////////////
			//Entity or Area
			if(sObjectType == "Entity")
			{
				if(mlCurrentFlags & eWorldLoadFlag_NoGameEntities) return;
				
				LoadEntity(sName,lID,bActive, vPosition, vRotation, vScale,apElement);
			}
			//////////////////////////
			//Area
			else
			{
				if(mlCurrentFlags & eWorldLoadFlag_NoGameEntities) return;
				
				LoadArea(sName,lID,bActive, vPosition, vRotation, vScale,apElement);
			}
		}
		//////////////////////////
		//Fog Area
		else if(sObjectType == "FogArea")
		{
			cEngineFileLoading::LoadFogArea(apElement,"", mpCurrentWorld, true);
		}
		//////////////////////////
		//Particle System
		else if(sObjectType == "ParticleSystem")
		{
			cEngineFileLoading::LoadParticleSystem(apElement,"", mpCurrentWorld);
		}
		//////////////////////////
		//Sound
		else if(sObjectType == "Sound")
		{
			cEngineFileLoading::LoadSound(apElement,"", mpCurrentWorld);
		}
		//////////////////////////
		//Billboard
		else if(sObjectType == "Billboard")
		{
			cEngineFileLoading::LoadBillboard(apElement,"", mpCurrentWorld, mpResources, true, apLightBillboardList);
		}
		//////////////////////////
		//Light
		else if(cString::GetLastStringPos(sObjectType,"Light")>0)
		{
			if(mlCurrentFlags & eWorldLoadFlag_NoLights) return;

			cEngineFileLoading::LoadLight(apElement,"", mpCurrentWorld, mpResources, true);
		}
		//////////////////////////
		// Unknown
		else
		{
			Error("Unknown entity type '%s'\n", sObjectType.c_str());
			return;
		}
	}

	//-----------------------------------------------------------------------

	
	void cWorldLoaderHplMap::LoadEntity(const tString& asName, int alID, bool abActive, const cVector3f& avPos, const cVector3f& avRot, const cVector3f& avScale, cXmlElement* apElement)
	{
		cMatrixf mtxTransform = cMath::MatrixRotate(avRot,eEulerRotationOrder_XYZ);
		mtxTransform.SetTranslation(avPos);
		
		//File name
		tString sFilename;
		int lFileNameIdx = apElement->GetAttributeInt("FileIndex",-1);
		if(lFileNameIdx < 0)
		{
			sFilename = apElement->GetAttributeString("Filename");
		}
		else
		{
			if(lFileNameIdx < (int)mvFileIndices_Entities.size())
			{
				sFilename = mvFileIndices_Entities[lFileNameIdx];			
			}
			else
			{
				Error("Could not load entity '%s'!\n File index %d is out of bounds!\n", asName.c_str(), lFileNameIdx);
				return;
			}
			
		}

		//User variables
		cResourceVarsObject userVars;
		cXmlElement *pUserVarsElem = apElement->GetFirstElement("UserVariables");
		if(pUserVarsElem) userVars.LoadVariables(pUserVarsElem);
		
        //Create in world
		bool bSkipNonStatic = (mlCurrentFlags & eWorldLoadFlag_NoDynamicGameEntities)!=0;
		mpCurrentWorld->CreateEntity(asName, mtxTransform, sFilename,alID, abActive, avScale, &userVars, bSkipNonStatic);
	}

	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::LoadArea(const tString& asName, int alID, bool abActive,const cVector3f& avPos, const cVector3f& avRot,const cVector3f& avScale, cXmlElement* apElement)
	{
		cMatrixf mtxTransform = cMath::MatrixRotate(avRot,eEulerRotationOrder_XYZ);
		mtxTransform.SetTranslation(avPos);
		
        tString sType = apElement->GetAttributeString("AreaType","");

		iAreaLoader *pLoader  = mpResources->GetAreaLoader(sType);
		if(pLoader==NULL) return;

		//Skip any dynamic area if a flag is set.
		if( (mlCurrentFlags & eWorldLoadFlag_NoDynamicGameEntities)!=0 && pLoader->GetCreatesStaticArea()==false) return;

		//Load variables
		cXmlElement *pVarRootElem = apElement->GetFirstElement("UserVariables");
		if(pVarRootElem) pLoader->LoadVariables(pVarRootElem);

		//Create the area
		pLoader->Load(asName,alID, abActive,avScale,mtxTransform,mpCurrentWorld);
	}

	//-----------------------------------------------------------------------
	
	bool cWorldLoaderHplMap::CheckTransformValidity(const tString& asName, const cVector3f& avPos, const cVector3f& avRot, const cVector3f& avScale)
	{
		if(cMath::Abs(avPos.x)>10000.0f || cMath::Abs(avPos.y)>10000.0f || cMath::Abs(avPos.z)>10000.0f)
		{
			Warning("The object %s has an invalid position: (%s)!\n", asName.c_str(), avPos.ToString().c_str());
			return false;
		}
		return true;
	}

	//-----------------------------------------------------------------------
}
