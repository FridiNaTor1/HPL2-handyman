/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_VITA_INSTALL_COMPACTOR_H
#define LUX_VITA_INSTALL_COMPACTOR_H

#include "LuxVitaDataOptimizationPolicy.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct cLuxVitaCompactionItem
{
	std::string msRelativePath;
	std::uint64_t mlByteSize;
	std::uint64_t mlModifiedTime;
	eLuxVitaInstallAssetClass mClass;
};

struct cLuxVitaCompactionPlan
{
	cLuxVitaCompactionPlan()
		: mlReclaimableBytes(0), mlFingerprint(0) {}

	std::vector<cLuxVitaCompactionItem> mvItems;
	std::string msResolvedRoot;
	std::uint64_t mlReclaimableBytes;
	std::uint64_t mlFingerprint;
};

struct cLuxVitaCompactionPreviewCursor
{
	cLuxVitaCompactionPreviewCursor()
		: mlItemIndex(0), mlPathByteOffset(0) {}

	std::size_t mlItemIndex;
	std::size_t mlPathByteOffset;
};

struct cLuxVitaCompactionPreviewPage
{
	cLuxVitaCompactionPreviewPage()
		: mbHasMore(false), mlCompleteTargetsShown(0) {}

	std::string msText;
	cLuxVitaCompactionPreviewCursor mNext;
	bool mbHasMore;
	std::size_t mlCompleteTargetsShown;
};

/** Returns true only when the one-line message-box layout is fully inside the
 * display. Pixel widths are measured by the caller with the exact GUI font. */
bool LuxVitaCompactionPopupFits(float afTitlePixelWidth,
	float afTextPixelWidth, float afVirtualWidth,
	float afHorizontalPadding, float afEdgeMargin);

enum eLuxVitaCompactionResult
{
	eLuxVitaCompactionResult_Complete = 0,
	eLuxVitaCompactionResult_Cancelled,
	eLuxVitaCompactionResult_NotConfirmed,
	eLuxVitaCompactionResult_InvalidInstall,
	eLuxVitaCompactionResult_ChangedSinceReview,
	eLuxVitaCompactionResult_StorageError
};

enum eLuxVitaCompactionTaskPhase
{
	eLuxVitaCompactionTaskPhase_Idle = 0,
	eLuxVitaCompactionTaskPhase_Analyzing,
	eLuxVitaCompactionTaskPhase_Compacting,
	eLuxVitaCompactionTaskPhase_Cancelling,
	eLuxVitaCompactionTaskPhase_AnalysisReady,
	eLuxVitaCompactionTaskPhase_Finished
};

typedef void (*tLuxVitaCompactionProgressCallback)(
	std::uint32_t alDone, std::uint32_t alTotal,
	std::uint64_t alReclaimedBytes, const char* apRelativePath,
	void* apUserData);

bool LuxVitaBuildCompactionPlan(const std::string& asRetailRoot,
	cLuxVitaCompactionPlan& aPlan, std::string& asError);

/** Builds one bounded UI page containing exact absolute removal targets.
 * Complete display-safe paths are packed when they fit. An unusually long path is
 * exposed in explicitly numbered byte ranges over consecutive pages, so it is
 * never truncated or replaced by a category/count summary.
 */
bool LuxVitaBuildCompactionPreviewPage(
	const cLuxVitaCompactionPlan& aPlan,
	const cLuxVitaCompactionPreviewCursor& aCursor,
	std::size_t alMaximumTextBytes, std::size_t alMaximumTargets,
	cLuxVitaCompactionPreviewPage& aPage, std::string& asError);

/** Deletes only reviewed PC-only and incompatible Newton-2.00 cache files.
 *
 * Texture and Custom Story originals are intentionally outside this allowlist.
 * The caller must display the exact plan and pass abUserConfirmed only after an
 * explicit choice. Every deletion is journaled and synced first; the journal is
 * a recovery/audit aid, while the legal Steam copy remains the restoration
 * source.
 */
eLuxVitaCompactionResult LuxVitaExecuteCompactionPlan(
	const std::string& asRetailRoot, const std::string& asJournalPath,
	const cLuxVitaCompactionPlan& aReviewedPlan, bool abUserConfirmed,
	std::atomic<bool>* apCancelRequested, std::string& asError,
	tLuxVitaCompactionProgressCallback apProgress = NULL,
	void* apProgressUserData = NULL);

struct cLuxVitaCompactionTaskSnapshot
{
	cLuxVitaCompactionTaskSnapshot()
		: mbRunning(false), mbFinished(false), mbAnalysisReady(false),
		  mPhase(eLuxVitaCompactionTaskPhase_Idle),
		  mResult(eLuxVitaCompactionResult_NotConfirmed), mlFilesDone(0),
		  mlFilesTotal(0), mlFilesScanned(0), mlReclaimedBytes(0) {}

	bool mbRunning;
	bool mbFinished;
	bool mbAnalysisReady;
	eLuxVitaCompactionTaskPhase mPhase;
	eLuxVitaCompactionResult mResult;
	std::uint32_t mlFilesDone;
	std::uint32_t mlFilesTotal;
	std::uint32_t mlFilesScanned;
	std::uint64_t mlReclaimedBytes;
	std::string msCurrentFile;
	std::string msMessage;
};

/** Threaded UI-facing wrapper. Start rejects the plan unless the player has
 * explicitly confirmed the exact result returned by Analyze. */
class cLuxVitaCompactionTask
{
public:
	cLuxVitaCompactionTask(const std::string& asRetailRoot,
		const std::string& asJournalPath);
	~cLuxVitaCompactionTask();

	bool Analyze(cLuxVitaCompactionPlan& aPlan, std::string& asError) const;
	/** Starts a cancellable background review of the installation. */
	bool StartAnalysis();
	/** Atomically transfers a completed reviewed plan to the UI. */
	bool ConsumeAnalysis(cLuxVitaCompactionPlan& aPlan,
		std::string& asError) noexcept;
	bool Start(const cLuxVitaCompactionPlan& aConfirmedPlan,
		bool abUserConfirmed);
	void RequestCancel();
	bool CancelAndWait() noexcept;
	cLuxVitaCompactionTaskSnapshot GetSnapshot() const;
	bool IsRunning() const { return mbRunning.load(); }

private:
	enum eWorkerOperation
	{
		eWorkerOperation_None = 0,
		eWorkerOperation_Analyze,
		eWorkerOperation_Compact
	};

	static void Progress(std::uint32_t alDone, std::uint32_t alTotal,
		std::uint64_t alReclaimedBytes, const char* apRelativePath,
		void* apUserData);
	static void ScanProgress(std::uint32_t alScanned, void* apUserData);
	void FinishAnalysis(cLuxVitaCompactionPlan& aPlan) noexcept;
	void Finish(eLuxVitaCompactionResult aResult,
		const char* apMessage) noexcept;
	void Finish(eLuxVitaCompactionResult aResult,
		const std::string& asMessage) noexcept;
	void PublishStopped(bool abWorkerExited) noexcept;
	bool JoinWorkerNoThrow() noexcept;
	void Worker() noexcept;
	void WorkerBody();

	std::string msRetailRoot;
	std::string msJournalPath;
	mutable std::mutex mSnapshotMutex;
	cLuxVitaCompactionTaskSnapshot mSnapshot;
	cLuxVitaCompactionPlan mWorkerPlan;
	cLuxVitaCompactionPlan mAnalysisPlan;
	eWorkerOperation mWorkerOperation;
	std::thread mWorkerThread;
	std::atomic<bool> mbRunning;
	std::atomic<bool> mbCancelRequested;
	std::atomic<bool> mbProgressFailed;
	std::atomic<bool> mbWorkerExited;
	std::atomic<bool> mbJoinFailed;
};

#endif // LUX_VITA_INSTALL_COMPACTOR_H
