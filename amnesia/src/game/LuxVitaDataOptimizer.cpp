/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxVitaDataOptimizer.h"

#if defined(HPL2_VITA)

#include "LuxVitaDataOptimizationUiPolicy.h"
#include "LuxVitaMaterialCachePolicy.h"
#include "impl/VitaDdsMipReader.h"
#include "impl/tinyXML/tinyxml.h"
#include "graphics/Bitmap.h"
#include "system/LowLevelSystem.h"
#include "system/Platform.h"
#include "system/String.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <exception>
#include <limits>
#include <new>
#include <psp2/io/devctl.h>
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr/thread.h>
#include <set>
#include <sstream>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>
#include <vector>

using namespace hpl;

namespace {

	static const unsigned int kVitaTextureDownscaleLevel = 2;
	static const std::size_t kMaximumInstallFiles = 100000;
	static const unsigned int kMaximumScanDepth = 32;

	struct cPendingTexture
	{
		std::string msRelativePath;
		tWString msSourcePath;
		tWString msCachePath;
		tWString msTemporaryPath;
		std::uint64_t mlOutputBytes;
	};

	bool FileExists(const std::string& asPath)
	{
		struct stat info;
		return stat(asPath.c_str(), &info) == 0 && S_ISREG(info.st_mode);
	}

	bool FlushFile(FILE* apFile)
	{
		return apFile != NULL && fflush(apFile) == 0 &&
			fsync(fileno(apFile)) == 0;
	}

	bool QueryUx0AvailableBytes(std::uint64_t& alAvailableBytes)
	{
		SceIoDevInfo info;
		std::memset(&info, 0, sizeof(info));
		if(sceIoDevctl("ux0:", 0x3001, NULL, 0, &info,
			static_cast<int>(sizeof(info))) < 0 || info.free_size < 0)
			return false;
		alAvailableBytes = static_cast<std::uint64_t>(info.free_size);
		return true;
	}

	bool CollectInstallFiles(const std::string& asRoot,
		const std::string& asRelativeDirectory, unsigned int alDepth,
		std::vector<std::string>& avFiles, std::atomic<bool>& abCancel)
	{
		if(abCancel.load(std::memory_order_relaxed)) return false;
		if(alDepth > kMaximumScanDepth || avFiles.size() >= kMaximumInstallFiles)
			return false;
		const std::string directory = asRelativeDirectory.empty() ? asRoot :
			asRoot + "/" + asRelativeDirectory;
		DIR* handle = opendir(directory.c_str());
		if(handle == NULL) return false;
		bool success = true;
		while(success)
		{
			if(abCancel.load(std::memory_order_relaxed))
			{
				success = false;
				break;
			}
			struct dirent* entry = readdir(handle);
			if(entry == NULL) break;
			if(std::strcmp(entry->d_name, ".") == 0 ||
				std::strcmp(entry->d_name, "..") == 0)
				continue;
			const std::string relative = asRelativeDirectory.empty() ?
				std::string(entry->d_name) :
				asRelativeDirectory + "/" + entry->d_name;
			std::string normalized;
			if(!LuxVitaNormalizeRelativePath(relative, normalized)) continue;
			const std::string fullPath = asRoot + "/" + relative;
			struct stat info;
			if(lstat(fullPath.c_str(), &info) != 0 || S_ISLNK(info.st_mode))
				continue;
			if(S_ISDIR(info.st_mode))
			{
				// Custom Stories are intentionally demand-cached. Prune the whole
				// subtree here so a large installed story cannot inflate first-run
				// scan memory or trip the retail-file safety ceiling.
				if(LuxVitaIsCustomStoryPath(normalized)) continue;
				success = CollectInstallFiles(asRoot, relative, alDepth + 1,
					avFiles, abCancel);
			}
			else if(S_ISREG(info.st_mode))
			{
				avFiles.push_back(relative);
				if((avFiles.size() & 127u) == 0)
					(void)sceKernelPowerTick(
						SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
				if(avFiles.size() >= kMaximumInstallFiles) success = false;
			}
		}
		closedir(handle);
		return success;
	}

	std::string BaseNameForProgress(const std::string& asPath)
	{
		const std::size_t slash = asPath.find_last_of("/\\");
		return slash == std::string::npos ? asPath : asPath.substr(slash + 1);
	}

	std::string LowerBaseName(const std::string& asPath)
	{
		const std::size_t slash = asPath.find_last_of("/\\");
		const std::string base = slash == std::string::npos ? asPath :
			asPath.substr(slash + 1);
		return LuxVitaMaterialCacheLowerAscii(base.c_str());
	}

	bool CollectRetainedStaticDdsBaseNames(const std::string& asRoot,
		const std::vector<std::string>& avFiles,
		std::set<std::string>& aBaseNames, std::atomic<bool>& abCancel)
	{
		for(std::size_t i = 0; i < avFiles.size(); ++i)
		{
			if(abCancel.load(std::memory_order_relaxed)) return false;
			std::string normalized;
			if(!LuxVitaNormalizeRelativePath(avFiles[i], normalized) ||
				!LuxVitaPathEndsWith(normalized, ".mat"))
				continue;

			TiXmlDocument document((asRoot + "/" + avFiles[i]).c_str());
			if(!document.LoadFile()) continue;
			TiXmlElement* material = document.RootElement();
			if(material == NULL) continue;
			TiXmlElement* textureUnits = NULL;
			for(TiXmlElement* child = material->FirstChildElement(); child != NULL;
				child = child->NextSiblingElement())
			{
				if(LuxVitaMaterialCacheLowerAscii(child->Value()) ==
					"textureunits")
				{
					textureUnits = child;
					break;
				}
			}
			if(textureUnits == NULL) continue;

			for(TiXmlElement* unit = textureUnits->FirstChildElement();
				unit != NULL; unit = unit->NextSiblingElement())
			{
				std::string baseName;
				if(LuxVitaTryRetainedStatic2DDdsReference(unit->Value(),
					unit->Attribute("Type"), unit->Attribute("AnimMode"),
					unit->Attribute("File"), baseName))
				{
					aBaseNames.insert(baseName);
				}
			}
			if((i & 127u) == 0)
				(void)sceKernelPowerTick(
					SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
		}
		return true;
	}

}

cLuxVitaDataOptimizer::cLuxVitaDataOptimizer(
	const std::string& asRetailRoot)
	: msRetailRoot(asRetailRoot),
	  msCacheRoot("ux0:data/Amnesia/cache"),
	  msTextureCacheRoot("ux0:data/Amnesia/cache/textures-v1"),
	  msCompleteMarker(
		  "ux0:data/Amnesia/cache/textures-v1/complete-v1"),
	  msDismissedMarker(
		  "ux0:data/Amnesia/cache/textures-v1/not-now-v1"),
	  mbRunning(false), mbCancelRequested(false)
{
	while(msRetailRoot.size() > 1 && msRetailRoot[msRetailRoot.size() - 1] == '/')
		msRetailRoot.erase(msRetailRoot.size() - 1);
}

cLuxVitaDataOptimizer::~cLuxVitaDataOptimizer()
{
	RequestCancel();
	if(mWorkerThread.joinable()) mWorkerThread.join();
}

bool cLuxVitaDataOptimizer::ShouldPrompt() const
{
	return LuxVitaOptimizationShouldShow(HasCompleted(),
		FileExists(msDismissedMarker), false);
}

bool cLuxVitaDataOptimizer::HasCompleted() const
{
	return FileExists(msCompleteMarker);
}

bool cLuxVitaDataOptimizer::EnsureCacheDirectories() const
{
	const tWString cacheRoot = cString::To16Char(msCacheRoot + "/");
	const tWString textureRoot =
		cString::To16Char(msTextureCacheRoot + "/");
	if(!cPlatform::FolderExists(cacheRoot) &&
		!cPlatform::CreateFolder(cacheRoot))
		return false;
	return cPlatform::FolderExists(textureRoot) ||
		cPlatform::CreateFolder(textureRoot);
}

bool cLuxVitaDataOptimizer::WriteMarker(const std::string& asPath,
	const std::string& asContents) const
{
	const std::string temporary = asPath + ".tmp";
	FILE* file = std::fopen(temporary.c_str(), "wb");
	if(file == NULL) return false;
	bool success = std::fwrite(asContents.data(), 1, asContents.size(), file) ==
		asContents.size() && FlushFile(file);
	if(std::fclose(file) != 0) success = false;
	if(!success)
	{
		std::remove(temporary.c_str());
		return false;
	}
	std::remove(asPath.c_str());
	if(std::rename(temporary.c_str(), asPath.c_str()) != 0)
	{
		std::remove(temporary.c_str());
		return false;
	}
	return true;
}

void cLuxVitaDataOptimizer::DismissPrompt()
{
	// This is a convenience preference, never a reason to abort the front end.
	// In particular, allocation failure while constructing paths must not escape
	// through a GUI callback.
	try
	{
		if(!EnsureCacheDirectories()) return;
		(void)WriteMarker(msDismissedMarker,
			"Vita texture optimization deferred by the player.\n");
	}
	catch(...) {}
}

bool cLuxVitaDataOptimizer::Start()
{
	if(mbRunning.exchange(true)) return false;
	try
	{
		if(mWorkerThread.joinable()) mWorkerThread.join();
		mbCancelRequested.store(false, std::memory_order_relaxed);
		std::remove(msDismissedMarker.c_str());
		// A manual recheck must not leave a stale completion marker behind if new or
		// changed retail files still need entries. Completed entries remain resumable.
		std::remove(msCompleteMarker.c_str());
		{
			std::lock_guard<std::mutex> lock(mSnapshotMutex);
			mSnapshot = cLuxVitaDataOptimizationSnapshot();
			mSnapshot.mPhase = eLuxVitaOptimizationPhase_Scanning;
			mSnapshot.msMessage = "Scanning retained material textures...";
		}
		mWorkerThread = std::thread(&cLuxVitaDataOptimizer::Worker, this);
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		Log("[vita-optimizer] Background worker launched for '%s'.\n",
			msRetailRoot.c_str());
#endif
	}
	catch(const std::bad_alloc&)
	{
		Error("[vita-optimizer] Worker launch failed: not enough memory.\n");
		SetFailureNoThrow("Optimization could not start: not enough memory.");
		return false;
	}
	catch(const std::system_error& error)
	{
		Error("[vita-optimizer] Worker launch failed: code=%d category='%s' "
			"message='%s' what='%s'.\n", error.code().value(),
			error.code().category().name(), error.code().message().c_str(),
			error.what());
		SetFailureNoThrow("The background optimization task could not be started.");
		return false;
	}
	catch(const std::exception& error)
	{
		Error("[vita-optimizer] Worker launch failed: %s.\n", error.what());
		SetFailureNoThrow("The background optimization task could not be started.");
		return false;
	}
	catch(...)
	{
		Error("[vita-optimizer] Worker launch failed with an unknown exception.\n");
		SetFailureNoThrow("The background optimization task could not be started.");
		return false;
	}
	return true;
}

void cLuxVitaDataOptimizer::RequestCancel()
{
	mbCancelRequested.store(true, std::memory_order_relaxed);
	try
	{
		std::lock_guard<std::mutex> lock(mSnapshotMutex);
		if(mSnapshot.mPhase == eLuxVitaOptimizationPhase_Scanning ||
			mSnapshot.mPhase == eLuxVitaOptimizationPhase_Optimizing)
		{
			mSnapshot.mPhase = eLuxVitaOptimizationPhase_Cancelling;
			mSnapshot.msMessage = "Stopping safely...";
		}
	}
	catch(...) {}
}

bool cLuxVitaDataOptimizer::CancelAndWait() noexcept
{
	RequestCancel();
	if(!mWorkerThread.joinable()) return true;
	if(mWorkerThread.get_id() == std::this_thread::get_id()) return false;
	try
	{
		mWorkerThread.join();
		return true;
	}
	catch(...)
	{
		return false;
	}
}

cLuxVitaDataOptimizationSnapshot cLuxVitaDataOptimizer::GetSnapshot() const
{
	std::lock_guard<std::mutex> lock(mSnapshotMutex);
	return mSnapshot;
}

void cLuxVitaDataOptimizer::SetFailure(const std::string& asMessage)
{
	std::lock_guard<std::mutex> lock(mSnapshotMutex);
	mSnapshot.mPhase = eLuxVitaOptimizationPhase_Failed;
	mSnapshot.msMessage = asMessage;
}

void cLuxVitaDataOptimizer::ReportFailureNoThrow(const char* apMessage)
{
	try
	{
		std::lock_guard<std::mutex> lock(mSnapshotMutex);
		mSnapshot.mPhase = eLuxVitaOptimizationPhase_Failed;
		mSnapshot.msCurrentFile.clear();
		mSnapshot.msMessage = apMessage == NULL ? "" : apMessage;
	}
	catch(...)
	{
		// Reporting is best effort under OOM.
	}
}

void cLuxVitaDataOptimizer::SetFailureNoThrow(const char* apMessage)
{
	ReportFailureNoThrow(apMessage);
	mbRunning.store(false, std::memory_order_release);
}

void cLuxVitaDataOptimizer::Worker()
{
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
	const SceUID threadId = sceKernelGetThreadId();
	Log("[vita-optimizer] Worker entered: thread=0x%08X cpu=%d "
		"affinity=0x%08X stack-free=%d bytes.\n",
		static_cast<unsigned int>(threadId), sceKernelGetCpuId(),
		static_cast<unsigned int>(
			sceKernelGetThreadCpuAffinityMask(threadId)),
		sceKernelGetThreadStackFreeSize(threadId));
#endif
	try
	{
		WorkerBody();
	}
	catch(const std::bad_alloc&)
	{
		Error("[vita-optimizer] Worker stopped: not enough memory.\n");
		ReportFailureNoThrow("Optimization stopped: not enough memory.");
	}
	catch(const std::exception& error)
	{
		Error("[vita-optimizer] Worker stopped with exception: %s.\n",
			error.what());
		ReportFailureNoThrow(
			"Optimization stopped after an unexpected storage error.");
	}
	catch(...)
	{
		Error("[vita-optimizer] Worker stopped with an unknown exception.\n");
		ReportFailureNoThrow("Optimization stopped after an unexpected error.");
	}
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
	Log("[vita-optimizer] Worker exiting: cpu=%d stack-free=%d bytes.\n",
		sceKernelGetCpuId(),
		sceKernelGetThreadStackFreeSize(sceKernelGetThreadId()));
#endif
	mbRunning.store(false, std::memory_order_release);
}

void cLuxVitaDataOptimizer::WorkerBody()
{
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
	const unsigned long totalStart = cPlatform::GetApplicationTime();
	unsigned long phaseStart = totalStart;
#endif
	if(msRetailRoot.empty() || !EnsureCacheDirectories())
	{
		SetFailure("The Vita cache directory could not be created.");
		return;
	}

	std::vector<std::string> files;
	if(!CollectInstallFiles(msRetailRoot, "", 0, files,
		mbCancelRequested))
	{
		if(mbCancelRequested.load(std::memory_order_relaxed))
		{
			std::lock_guard<std::mutex> lock(mSnapshotMutex);
			mSnapshot.mPhase = eLuxVitaOptimizationPhase_NotStarted;
			mSnapshot.msMessage = "Optimization cancelled; progress was saved.";
		}
		else SetFailure("The game-data scan could not be completed safely.");
		return;
	}
	std::sort(files.begin(), files.end());
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
	const unsigned long scanMilliseconds =
		cPlatform::GetApplicationTime() - phaseStart;
	phaseStart = cPlatform::GetApplicationTime();
#endif
	std::set<std::string> retainedStaticDdsBaseNames;
	if(!CollectRetainedStaticDdsBaseNames(msRetailRoot, files,
		retainedStaticDdsBaseNames, mbCancelRequested))
	{
		std::lock_guard<std::mutex> lock(mSnapshotMutex);
		mSnapshot.mPhase = eLuxVitaOptimizationPhase_NotStarted;
		mSnapshot.msMessage = "Optimization cancelled; progress was saved.";
		return;
	}
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
	const unsigned long materialMilliseconds =
		cPlatform::GetApplicationTime() - phaseStart;
	phaseStart = cPlatform::GetApplicationTime();
#endif

	std::vector<cPendingTexture> pending;
	std::uint64_t cacheBytes = 0;
	std::uint64_t largestTemporary = 0;
	std::uint32_t eligibleCount = 0;
	for(std::size_t i = 0; i < files.size(); ++i)
	{
		if(mbCancelRequested.load(std::memory_order_relaxed)) break;
		std::string normalized;
		if(!LuxVitaNormalizeRelativePath(files[i], normalized) ||
			!LuxVitaAssetUsesEagerTextureOptimization(
				LuxVitaClassifyInstallAsset(normalized)) ||
			LuxVitaTextureUsesRuntimeSelectedResolution(normalized) ||
			retainedStaticDdsBaseNames.find(LowerBaseName(normalized)) ==
				retainedStaticDdsBaseNames.end())
			continue;

		const tWString source = cString::To16Char(
			msRetailRoot + "/" + files[i]);
		hpl::cVitaDdsFileInfo sourceInfo;
		hpl::cVitaDdsMipSlice selected;
		if(!hpl::VitaDdsInspectFile(source, sourceInfo) ||
			!hpl::VitaDdsTrySelectMip(sourceInfo,
				kVitaTextureDownscaleLevel, selected))
			continue;
		tWString cachePath;
		if(!hpl::VitaDdsDeriveCachePath(source,
			kVitaTextureDownscaleLevel, cachePath))
			continue;
		++eligibleCount;
		hpl::cBitmap* cached = hpl::VitaDdsLoadSelectedMipCache(source,
			cachePath, kVitaTextureDownscaleLevel);
		if(cached != NULL)
		{
			hplDelete(cached);
			continue;
		}

		cPendingTexture item;
		item.msRelativePath = normalized;
		item.msSourcePath = source;
		item.msCachePath = cachePath;
		item.msTemporaryPath = cachePath + _W(".tmp");
		item.mlOutputBytes = hpl::kVitaDdsCacheEnvelopeByteSize +
			hpl::kVitaDdsLegacyHeaderByteSize + selected.mlByteSize;
		if(cacheBytes > UINT64_MAX - item.mlOutputBytes)
		{
			SetFailure("The texture cache size overflowed its safety limit.");
			return;
		}
		cacheBytes += item.mlOutputBytes;
		largestTemporary = std::max(largestTemporary, item.mlOutputBytes);
		pending.push_back(item);
	}
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
	const unsigned long validationMilliseconds =
		cPlatform::GetApplicationTime() - phaseStart;
	Log("[vita-optimizer] Scan summary: install-files=%u retained-dds=%u "
		"eligible=%u valid-cache=%u pending=%u output=%llu KiB; "
		"directory=%lu ms materials=%lu ms validation=%lu ms.\n",
		static_cast<unsigned int>(files.size()),
		static_cast<unsigned int>(retainedStaticDdsBaseNames.size()),
		static_cast<unsigned int>(eligibleCount),
		static_cast<unsigned int>(eligibleCount - pending.size()),
		static_cast<unsigned int>(pending.size()),
		static_cast<unsigned long long>(cacheBytes / 1024u),
		scanMilliseconds, materialMilliseconds, validationMilliseconds);
#endif

	if(mbCancelRequested.load(std::memory_order_relaxed))
	{
		std::lock_guard<std::mutex> lock(mSnapshotMutex);
		mSnapshot.mPhase = eLuxVitaOptimizationPhase_NotStarted;
		mSnapshot.msMessage = "Optimization cancelled; progress was saved.";
		return;
	}

	// A fully valid cache only needs its tiny completion marker. Do not make an
	// already-finished installation pass the 128 MiB creation reserve again;
	// players with a nearly full card must still be able to resume normal startup.
	const cLuxVitaOptimizationSpacePlan spacePlan = pending.empty() ?
		LuxVitaMakeOptimizationSpacePlan(0, 0, 0) :
		LuxVitaMakeOptimizationSpacePlan(cacheBytes, largestTemporary);
	std::uint64_t availableBytes = 0;
	if(!pending.empty() && !QueryUx0AvailableBytes(availableBytes))
	{
		SetFailure("Free storage could not be checked; no files were changed.");
		return;
	}
	{
		std::lock_guard<std::mutex> lock(mSnapshotMutex);
		mSnapshot.mlFilesTotal = eligibleCount;
		mSnapshot.mlFilesDone = eligibleCount -
			static_cast<std::uint32_t>(pending.size());
		mSnapshot.mlBytesTotal = cacheBytes;
		mSnapshot.mlRequiredFreeBytes = spacePlan.mlRequiredFreeBytes;
		mSnapshot.mlAvailableBytes = availableBytes;
	}
	if(!pending.empty() &&
		!LuxVitaHasOptimizationSpace(spacePlan, availableBytes))
	{
		std::ostringstream message;
		message << "Not enough free storage. "
			<< (spacePlan.mlRequiredFreeBytes / (1024u * 1024u))
			<< " MiB is required, including a 128 MiB safety reserve.";
		SetFailure(message.str());
		return;
	}

	{
		std::lock_guard<std::mutex> lock(mSnapshotMutex);
		mSnapshot.mPhase = eLuxVitaOptimizationPhase_Optimizing;
		mSnapshot.msMessage = pending.empty() ?
			"Validating the completed cache..." :
			"Optimizing retained material textures...";
	}
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
	phaseStart = cPlatform::GetApplicationTime();
#endif
	for(std::size_t i = 0; i < pending.size(); ++i)
	{
		if(mbCancelRequested.load(std::memory_order_relaxed)) break;
		(void)sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
		{
			std::lock_guard<std::mutex> lock(mSnapshotMutex);
			mSnapshot.msCurrentFile =
				BaseNameForProgress(pending[i].msRelativePath);
		}
		cPlatform::RemoveFile(pending[i].msTemporaryPath);
		if(!hpl::VitaDdsWriteSelectedMipCacheFile(
				pending[i].msSourcePath, pending[i].msTemporaryPath,
				kVitaTextureDownscaleLevel))
		{
			cPlatform::RemoveFile(pending[i].msTemporaryPath);
			SetFailure("A texture cache entry could not be written safely.");
			return;
		}
			// VitaDdsWriteSelectedMipCacheFile has already synced and fully reopened
			// the temporary for identity and payload validation. The source remains the
			// recovery path. Removing a stale destination is safe because the
			// validated temporary file has already been synced, and
		// a failed promotion merely falls back to the source on the next load.
		cPlatform::RemoveFile(pending[i].msCachePath);
		if(std::rename(cString::To8Char(pending[i].msTemporaryPath).c_str(),
			cString::To8Char(pending[i].msCachePath).c_str()) != 0)
		{
			cPlatform::RemoveFile(pending[i].msTemporaryPath);
			SetFailure("A validated texture cache entry could not be promoted.");
			return;
		}
		{
			std::lock_guard<std::mutex> lock(mSnapshotMutex);
			++mSnapshot.mlFilesDone;
			mSnapshot.mlBytesDone += pending[i].mlOutputBytes;
		}
	}
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
	const unsigned long writeMilliseconds =
		cPlatform::GetApplicationTime() - phaseStart;
#endif

	if(mbCancelRequested.load(std::memory_order_relaxed))
	{
		std::lock_guard<std::mutex> lock(mSnapshotMutex);
		mSnapshot.mPhase = eLuxVitaOptimizationPhase_NotStarted;
		mSnapshot.msMessage = "Optimization cancelled; progress was saved.";
		mSnapshot.msCurrentFile.clear();
		return;
	}

	std::ostringstream marker;
	marker << "format=" << kLuxVitaTextureCachePolicyVersion << "\n"
		<< "supported_files=" << eligibleCount << "\n";
	if(!WriteMarker(msCompleteMarker, marker.str()))
	{
		SetFailure("The cache completed, but its completion marker could not be saved.");
		return;
	}
	{
		std::lock_guard<std::mutex> lock(mSnapshotMutex);
		mSnapshot.mPhase = eLuxVitaOptimizationPhase_Complete;
		mSnapshot.mlFilesDone = eligibleCount;
		mSnapshot.msCurrentFile.clear();
		mSnapshot.msMessage =
			"Supported material-texture cache is ready. Original files were kept.";
	}
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
	Log("[vita-optimizer] Completed: wrote=%u entries/%llu KiB in %lu ms; "
		"total=%lu ms.\n", static_cast<unsigned int>(pending.size()),
		static_cast<unsigned long long>(cacheBytes / 1024u),
		writeMilliseconds, cPlatform::GetApplicationTime() - totalStart);
#endif
}

#endif // HPL2_VITA
