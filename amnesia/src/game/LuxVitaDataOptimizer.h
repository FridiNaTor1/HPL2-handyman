/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_VITA_DATA_OPTIMIZER_H
#define LUX_VITA_DATA_OPTIMIZER_H

#if defined(HPL2_VITA)

#include "LuxVitaDataOptimizationPolicy.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

struct cLuxVitaDataOptimizationSnapshot
{
	cLuxVitaDataOptimizationSnapshot()
		: mPhase(eLuxVitaOptimizationPhase_NotStarted), mlFilesDone(0),
		  mlFilesTotal(0), mlBytesDone(0), mlBytesTotal(0),
		  mlRequiredFreeBytes(0), mlAvailableBytes(0) {}

	eLuxVitaOptimizationPhase mPhase;
	std::uint32_t mlFilesDone;
	std::uint32_t mlFilesTotal;
	std::uint64_t mlBytesDone;
	std::uint64_t mlBytesTotal;
	std::uint64_t mlRequiredFreeBytes;
	std::uint64_t mlAvailableBytes;
	std::string msCurrentFile;
	std::string msMessage;
};

/** Builds the optional, non-destructive Vita texture cache.
 *
 * Every entry is source-identity keyed and validated before promotion. The
 * source Steam data is never changed. Cancellation leaves completed entries in
 * place, so the next run resumes by validating and skipping them.
 */
class cLuxVitaDataOptimizer
{
public:
	explicit cLuxVitaDataOptimizer(const std::string& asRetailRoot);
	~cLuxVitaDataOptimizer();

	bool ShouldPrompt() const;
	bool HasCompleted() const;
	bool IsRunning() const { return mbRunning.load(); }
	bool Start();
	void RequestCancel();
	/** Requests cancellation and waits for the bounded current entry operation.
	 * Returns false only if called by the worker itself or if the platform thread
	 * join unexpectedly fails. It never throws through a menu lifecycle callback.
	 */
	bool CancelAndWait() noexcept;
	void DismissPrompt();
	cLuxVitaDataOptimizationSnapshot GetSnapshot() const;

private:
	void Worker();
	void WorkerBody();
	void SetFailure(const std::string& asMessage);
	void ReportFailureNoThrow(const char* apMessage);
	void SetFailureNoThrow(const char* apMessage);
	bool EnsureCacheDirectories() const;
	bool WriteMarker(const std::string& asPath,
		const std::string& asContents) const;

	std::string msRetailRoot;
	std::string msCacheRoot;
	std::string msTextureCacheRoot;
	std::string msCompleteMarker;
	std::string msDismissedMarker;

	mutable std::mutex mSnapshotMutex;
	cLuxVitaDataOptimizationSnapshot mSnapshot;
	std::thread mWorkerThread;
	std::atomic<bool> mbRunning;
	std::atomic<bool> mbCancelRequested;
};

#endif // HPL2_VITA

#endif // LUX_VITA_DATA_OPTIMIZER_H
