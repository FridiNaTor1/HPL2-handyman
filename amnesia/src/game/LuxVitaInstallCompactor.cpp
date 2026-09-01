/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxVitaInstallCompactor.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <exception>
#include <limits.h>
#include <new>
#include <sstream>
#include <system_error>
#include <sys/stat.h>
#include <unistd.h>
#if defined(HPL2_VITA)
#include <psp2/kernel/processmgr.h>
#endif

namespace {

	static const std::size_t kMaximumCompactionFiles = 100000;
	static const unsigned int kMaximumCompactionDepth = 32;
	static const std::size_t kMinimumPreviewTextBytes = 64;
	static const std::size_t kMaximumPreviewTextBytes = 512;
	static const std::size_t kMaximumPreviewTargets = 8;

	enum ePlanBuildStatus
	{
		ePlanBuildStatus_Complete = 0,
		ePlanBuildStatus_Cancelled,
		ePlanBuildStatus_Failed
	};

	typedef void (*tScanProgressCallback)(std::uint32_t alScanned,
		void* apUserData);

	class cScopedDirectory
	{
	public:
		explicit cScopedDirectory(DIR* apDirectory)
			: mpDirectory(apDirectory) {}
		~cScopedDirectory()
		{
			if(mpDirectory != NULL) closedir(mpDirectory);
		}

	private:
		cScopedDirectory(const cScopedDirectory&);
		cScopedDirectory& operator=(const cScopedDirectory&);
		DIR* mpDirectory;
	};

	class cScopedFile
	{
	public:
		explicit cScopedFile(FILE* apFile) : mpFile(apFile) {}
		~cScopedFile()
		{
			if(mpFile != NULL) std::fclose(mpFile);
		}
		FILE* Get() const { return mpFile; }
		bool Close()
		{
			if(mpFile == NULL) return true;
			FILE* file = mpFile;
			mpFile = NULL;
			return std::fclose(file) == 0;
		}

	private:
		cScopedFile(const cScopedFile&);
		cScopedFile& operator=(const cScopedFile&);
		FILE* mpFile;
	};

	void ResetPlanNoThrow(cLuxVitaCompactionPlan& aPlan) noexcept
	{
		aPlan.mvItems.clear();
		aPlan.msResolvedRoot.clear();
		aPlan.mlReclaimableBytes = 0;
		aPlan.mlFingerprint = 0;
	}

	void SetErrorNoThrow(std::string& asError, const char* apMessage) noexcept
	{
		try
		{
			asError = apMessage == NULL ? "" : apMessage;
		}
		catch(...)
		{
			asError.clear();
		}
	}

	bool IsDisplayablePath(const std::string& asPath)
	{
		if(asPath.empty()) return false;
		for(std::size_t i = 0; i < asPath.size(); ++i)
		{
			const unsigned char value =
				static_cast<unsigned char>(asPath[i]);
			// Destructive targets must round-trip through the Vita font exactly.
			// Official PC data uses printable ASCII paths. Skip Unicode and malformed
			// byte sequences rather than showing replacement/missing glyphs for a file
			// that would then be removed.
			if(value < 0x20u || value > 0x7eu) return false;
		}
		return true;
	}

	bool IsRegularFile(const std::string& asPath)
	{
		struct stat info;
		return lstat(asPath.c_str(), &info) == 0 && S_ISREG(info.st_mode);
	}

	bool ResolveInstallRoot(const std::string& asRoot,
		std::string& asResolvedRoot)
	{
		// Vita newlib does not expose PATH_MAX through <limits.h>. SceIo paths
		// are bounded well below this fixed buffer, and realpath fails closed if
		// the resolved install root does not fit.
		char resolved[1024];
		if(asRoot.empty() || realpath(asRoot.c_str(), resolved) == NULL)
			return false;
		asResolvedRoot = resolved;
		while(asResolvedRoot.size() > 1 &&
			asResolvedRoot[asResolvedRoot.size() - 1] == '/')
			asResolvedRoot.erase(asResolvedRoot.size() - 1);
		if(asResolvedRoot == "/" || asResolvedRoot.size() < 8) return false;
		return IsRegularFile(asResolvedRoot + "/resources.cfg") &&
			IsRegularFile(asResolvedRoot + "/config/main_init.cfg");
	}

	ePlanBuildStatus CollectPlanItems(const std::string& asRoot,
		const std::string& asRelativeDirectory, unsigned int alDepth,
		std::vector<cLuxVitaCompactionItem>& avItems, std::string& asError,
		std::atomic<bool>* apCancelRequested, std::uint32_t& alScanned,
		tScanProgressCallback apProgress, void* apProgressUserData)
	{
		if(apCancelRequested != NULL &&
			apCancelRequested->load(std::memory_order_relaxed))
			return ePlanBuildStatus_Cancelled;
		if(alDepth > kMaximumCompactionDepth ||
			avItems.size() >= kMaximumCompactionFiles)
		{
			asError = "The installation exceeds the compactor safety limits.";
			return ePlanBuildStatus_Failed;
		}
		const std::string directory = asRelativeDirectory.empty() ? asRoot :
			asRoot + "/" + asRelativeDirectory;
		DIR* handle = opendir(directory.c_str());
		if(handle == NULL)
		{
			asError = "Could not read installation directory: " +
				asRelativeDirectory;
			return ePlanBuildStatus_Failed;
		}
		cScopedDirectory directoryGuard(handle);
		while(true)
		{
			if(apCancelRequested != NULL &&
				apCancelRequested->load(std::memory_order_relaxed))
				return ePlanBuildStatus_Cancelled;
			struct dirent* entry = readdir(handle);
			if(entry == NULL) break;
			if(std::strcmp(entry->d_name, ".") == 0 ||
				std::strcmp(entry->d_name, "..") == 0)
				continue;
			if(alScanned >= kMaximumCompactionFiles)
			{
				asError = "The installation exceeds the compactor scan safety limit.";
				return ePlanBuildStatus_Failed;
			}
			++alScanned;
#if defined(HPL2_VITA)
			if((alScanned & 127u) == 0)
				(void)sceKernelPowerTick(
					SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
#endif
			if(apProgress != NULL && (alScanned == 1 ||
				(alScanned & 63u) == 0))
				apProgress(alScanned, apProgressUserData);
			// Vita paths use '/'. A literal backslash would be normalized as a
			// separator and could make the reviewed name differ from the file that
			// is later removed, so it is excluded from destructive planning.
			if(std::strchr(entry->d_name, '\\') != NULL ||
				!IsDisplayablePath(entry->d_name))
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
				const ePlanBuildStatus childStatus = CollectPlanItems(asRoot,
					relative, alDepth + 1, avItems, asError,
					apCancelRequested, alScanned, apProgress,
					apProgressUserData);
				if(childStatus != ePlanBuildStatus_Complete)
					return childStatus;
				continue;
			}
			if(!S_ISREG(info.st_mode) || info.st_size < 0 || info.st_mtime < 0)
				continue;
			const eLuxVitaInstallAssetClass assetClass =
				LuxVitaClassifyInstallAsset(normalized);
			if(assetClass != eLuxVitaInstallAssetClass_PcOnly &&
				assetClass !=
					eLuxVitaInstallAssetClass_IncompatibleRetailMapCache)
				continue;
			if(avItems.size() >= kMaximumCompactionFiles)
			{
				asError = "The installation exceeds the compactor safety limits.";
				return ePlanBuildStatus_Failed;
			}
			cLuxVitaCompactionItem item;
			item.msRelativePath = relative;
			item.mlByteSize = static_cast<std::uint64_t>(info.st_size);
			item.mlModifiedTime = static_cast<std::uint64_t>(info.st_mtime);
			item.mClass = assetClass;
			avItems.push_back(item);
		}
		return ePlanBuildStatus_Complete;
	}

	bool ItemLess(const cLuxVitaCompactionItem& aLeft,
		const cLuxVitaCompactionItem& aRight)
	{
		return aLeft.msRelativePath < aRight.msRelativePath;
	}

	std::uint64_t FingerprintPlan(const std::string& asResolvedRoot,
		const std::vector<cLuxVitaCompactionItem>& avItems,
		std::atomic<bool>* apCancelRequested, bool& abCancelled)
	{
		abCancelled = false;
		std::uint64_t hash = UINT64_C(14695981039346656037);
		hash = LuxVitaOptimizationFnv1a64(asResolvedRoot.data(),
			asResolvedRoot.size(), hash);
		const char rootSeparator = '\0';
		hash = LuxVitaOptimizationFnv1a64(&rootSeparator, 1, hash);
		for(std::size_t i = 0; i < avItems.size(); ++i)
		{
			if((i & 127u) == 0 && apCancelRequested != NULL &&
				apCancelRequested->load(std::memory_order_relaxed))
			{
				abCancelled = true;
				return 0;
			}
			hash = LuxVitaOptimizationFnv1a64(avItems[i].msRelativePath.data(),
				avItems[i].msRelativePath.size(), hash);
			const char separator = '\0';
			hash = LuxVitaOptimizationFnv1a64(&separator, 1, hash);
			hash = LuxVitaOptimizationFnv1a64(&avItems[i].mlByteSize,
				sizeof(avItems[i].mlByteSize), hash);
			hash = LuxVitaOptimizationFnv1a64(&avItems[i].mlModifiedTime,
				sizeof(avItems[i].mlModifiedTime), hash);
			const std::uint32_t assetClass =
				static_cast<std::uint32_t>(avItems[i].mClass);
			hash = LuxVitaOptimizationFnv1a64(&assetClass,
				sizeof(assetClass), hash);
		}
		return hash;
	}

	bool AppendJournal(FILE* apJournal, const std::string& asLine)
	{
		return apJournal != NULL &&
			std::fwrite(asLine.data(), 1, asLine.size(), apJournal) ==
				asLine.size() &&
			std::fflush(apJournal) == 0 && fsync(fileno(apJournal)) == 0;
	}

	bool ItemStillMatches(const std::string& asRoot,
		const cLuxVitaCompactionItem& aItem)
	{
		std::string normalized;
		if(aItem.msRelativePath.empty() || aItem.msRelativePath[0] == '/' ||
			aItem.msRelativePath.find('\\') != std::string::npos ||
			!LuxVitaNormalizeRelativePath(aItem.msRelativePath, normalized) ||
			LuxVitaClassifyInstallAsset(aItem.msRelativePath) != aItem.mClass)
			return false;
		struct stat info;
		const std::string path = asRoot + "/" + aItem.msRelativePath;
		return lstat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode) &&
			!S_ISLNK(info.st_mode) && info.st_size >= 0 && info.st_mtime >= 0 &&
			static_cast<std::uint64_t>(info.st_size) == aItem.mlByteSize &&
			static_cast<std::uint64_t>(info.st_mtime) == aItem.mlModifiedTime;
	}

}

namespace {

	ePlanBuildStatus BuildCompactionPlanImpl(const std::string& asRetailRoot,
		cLuxVitaCompactionPlan& aPlan, std::string& asError,
		std::atomic<bool>* apCancelRequested = NULL,
		tScanProgressCallback apProgress = NULL,
		void* apProgressUserData = NULL)
	{
		aPlan = cLuxVitaCompactionPlan();
		asError.clear();
		if(apCancelRequested != NULL &&
			apCancelRequested->load(std::memory_order_relaxed))
			return ePlanBuildStatus_Cancelled;
		std::string root;
		if(!ResolveInstallRoot(asRetailRoot, root))
		{
			asError =
				"The selected directory is not a validated Amnesia installation.";
			return ePlanBuildStatus_Failed;
		}
		aPlan.msResolvedRoot = root;
		std::uint32_t scanned = 0;
		const ePlanBuildStatus collectStatus = CollectPlanItems(root, "", 0,
			aPlan.mvItems, asError, apCancelRequested, scanned, apProgress,
			apProgressUserData);
		if(collectStatus == ePlanBuildStatus_Complete && apProgress != NULL)
			apProgress(scanned, apProgressUserData);
		if(collectStatus != ePlanBuildStatus_Complete)
		{
			aPlan = cLuxVitaCompactionPlan();
			return collectStatus;
		}
		if(apCancelRequested != NULL &&
			apCancelRequested->load(std::memory_order_relaxed))
		{
			aPlan = cLuxVitaCompactionPlan();
			return ePlanBuildStatus_Cancelled;
		}
		std::sort(aPlan.mvItems.begin(), aPlan.mvItems.end(), ItemLess);
		if(apCancelRequested != NULL &&
			apCancelRequested->load(std::memory_order_relaxed))
		{
			aPlan = cLuxVitaCompactionPlan();
			return ePlanBuildStatus_Cancelled;
		}
		for(std::size_t i = 0; i < aPlan.mvItems.size(); ++i)
		{
			if((i & 127u) == 0 && apCancelRequested != NULL &&
				apCancelRequested->load(std::memory_order_relaxed))
			{
				aPlan = cLuxVitaCompactionPlan();
				return ePlanBuildStatus_Cancelled;
			}
			if(aPlan.mlReclaimableBytes > UINT64_MAX -
				aPlan.mvItems[i].mlByteSize)
			{
				asError = "The compaction size overflowed its safety limit.";
				aPlan = cLuxVitaCompactionPlan();
				return ePlanBuildStatus_Failed;
			}
			aPlan.mlReclaimableBytes += aPlan.mvItems[i].mlByteSize;
		}
		if(apCancelRequested != NULL &&
			apCancelRequested->load(std::memory_order_relaxed))
		{
			aPlan = cLuxVitaCompactionPlan();
			return ePlanBuildStatus_Cancelled;
		}
		bool fingerprintCancelled = false;
		aPlan.mlFingerprint = FingerprintPlan(aPlan.msResolvedRoot,
			aPlan.mvItems, apCancelRequested, fingerprintCancelled);
		if(fingerprintCancelled)
		{
			aPlan = cLuxVitaCompactionPlan();
			return ePlanBuildStatus_Cancelled;
		}
		return ePlanBuildStatus_Complete;
	}

}

bool LuxVitaBuildCompactionPlan(const std::string& asRetailRoot,
	cLuxVitaCompactionPlan& aPlan, std::string& asError)
{
	try
	{
		return BuildCompactionPlanImpl(asRetailRoot, aPlan, asError) ==
			ePlanBuildStatus_Complete;
	}
	catch(const std::bad_alloc&)
	{
		ResetPlanNoThrow(aPlan);
		SetErrorNoThrow(asError,
			"Not enough memory to review the installation safely.");
	}
	catch(const std::exception&)
	{
		ResetPlanNoThrow(aPlan);
		SetErrorNoThrow(asError,
			"The installation review failed unexpectedly.");
	}
	catch(...)
	{
		ResetPlanNoThrow(aPlan);
		SetErrorNoThrow(asError,
			"The installation review failed unexpectedly.");
	}
	return false;
}

bool LuxVitaCompactionPopupFits(float afTitlePixelWidth,
	float afTextPixelWidth, float afVirtualWidth,
	float afHorizontalPadding, float afEdgeMargin)
{
	if(afTitlePixelWidth < 0.0f || afTextPixelWidth < 0.0f ||
		afVirtualWidth <= 0.0f || afHorizontalPadding < 0.0f ||
		afEdgeMargin < 0.0f || afEdgeMargin >= afVirtualWidth)
		return false;
	const float contentWidth = std::max(afTitlePixelWidth,
		afTextPixelWidth);
	return contentWidth <= afVirtualWidth - afEdgeMargin -
		afHorizontalPadding;
}

namespace {

	void ResetPreviewPageNoThrow(cLuxVitaCompactionPreviewPage& aPage) noexcept
	{
		aPage.msText.clear();
		aPage.mNext = cLuxVitaCompactionPreviewCursor();
		aPage.mbHasMore = false;
		aPage.mlCompleteTargetsShown = 0;
	}

	bool IsUtf8Continuation(unsigned char alValue)
	{
		return (alValue & 0xc0u) == 0x80u;
	}

	std::size_t PreviewFragmentEnd(const std::string& asPath,
		std::size_t alOffset, std::size_t alMaximumBytes)
	{
		if(alOffset >= asPath.size() || alMaximumBytes == 0) return alOffset;
		std::size_t end = std::min(asPath.size(), alOffset + alMaximumBytes);
		while(end > alOffset && end < asPath.size() &&
			IsUtf8Continuation(static_cast<unsigned char>(asPath[end])))
			--end;
		if(end != alOffset) return end;

		// The page budget is normally far larger than one UTF-8 code point.
		// If it lands in the middle of the first code point, include that whole
		// point or fail closed if even it cannot fit.
		end = alOffset + 1;
		while(end < asPath.size() &&
			IsUtf8Continuation(static_cast<unsigned char>(asPath[end])))
			++end;
		return end - alOffset <= alMaximumBytes ? end : alOffset;
	}

	bool BuildCompactionPreviewPageImpl(
		const cLuxVitaCompactionPlan& aPlan,
		const cLuxVitaCompactionPreviewCursor& aCursor,
		std::size_t alMaximumTextBytes, std::size_t alMaximumTargets,
		cLuxVitaCompactionPreviewPage& aPage, std::string& asError)
	{
		aPage = cLuxVitaCompactionPreviewPage();
		asError.clear();
		if(aPlan.msResolvedRoot.empty() || aPlan.mvItems.empty() ||
			aPlan.mlFingerprint == 0 ||
			aCursor.mlItemIndex >= aPlan.mvItems.size() ||
			alMaximumTextBytes < kMinimumPreviewTextBytes ||
			alMaximumTextBytes > kMaximumPreviewTextBytes ||
			alMaximumTargets == 0 ||
			alMaximumTargets > kMaximumPreviewTargets)
		{
			asError = "The exact-target preview request is invalid.";
			return false;
		}

		std::ostringstream heading;
		heading << "Delete " << aPlan.mvItems.size() << " targets: ";
		aPage.msText = heading.str();
		if(aPage.msText.size() >= alMaximumTextBytes)
		{
			asError = "The exact-target preview is too large for this display.";
			return false;
		}

		cLuxVitaCompactionPreviewCursor cursor = aCursor;
		bool displayed = false;
		std::size_t targetsOnPage = 0;
		while(cursor.mlItemIndex < aPlan.mvItems.size() &&
			targetsOnPage < alMaximumTargets)
		{
			const cLuxVitaCompactionItem& item =
				aPlan.mvItems[cursor.mlItemIndex];
			const std::string fullPath = aPlan.msResolvedRoot + "/" +
				item.msRelativePath;
			if(!IsDisplayablePath(fullPath) ||
				cursor.mlPathByteOffset > fullPath.size())
			{
				asError = "A planned target cannot be displayed exactly.";
				return false;
			}

			std::ostringstream itemLabel;
			itemLabel << (displayed ? " | #" : "#") <<
				(cursor.mlItemIndex + 1) << " ";
			const std::string label = itemLabel.str();
			const std::size_t remaining = alMaximumTextBytes -
				aPage.msText.size();
			if(cursor.mlPathByteOffset == 0 &&
				label.size() <= remaining &&
				fullPath.size() <= remaining - label.size())
			{
				aPage.msText += label;
				aPage.msText += fullPath;
				++cursor.mlItemIndex;
				cursor.mlPathByteOffset = 0;
				++aPage.mlCompleteTargetsShown;
				++targetsOnPage;
				displayed = true;
				continue;
			}

			if(displayed) break;
			std::ostringstream rangeTemplate;
			rangeTemplate << "#" << (cursor.mlItemIndex + 1) << " [bytes "
				<< (cursor.mlPathByteOffset + 1) << "-"
				<< fullPath.size() << "/" << fullPath.size() << "] ";
			const std::string maximumRangeLabel = rangeTemplate.str();
			if(maximumRangeLabel.size() >= remaining)
			{
				asError = "The exact-target preview is too small for a path label.";
				return false;
			}
			const std::size_t fragmentBudget = remaining -
				maximumRangeLabel.size();
			const std::size_t end = PreviewFragmentEnd(fullPath,
				cursor.mlPathByteOffset, fragmentBudget);
			if(end <= cursor.mlPathByteOffset)
			{
				asError = "A planned target cannot fit in the exact preview.";
				return false;
			}
			std::ostringstream rangeLabel;
			rangeLabel << "#" << (cursor.mlItemIndex + 1) << " [bytes "
				<< (cursor.mlPathByteOffset + 1) << "-" << end << "/"
				<< fullPath.size() << "] ";
			aPage.msText += rangeLabel.str();
			aPage.msText.append(fullPath, cursor.mlPathByteOffset,
				end - cursor.mlPathByteOffset);
			cursor.mlPathByteOffset = end;
			if(cursor.mlPathByteOffset == fullPath.size())
			{
				++cursor.mlItemIndex;
				cursor.mlPathByteOffset = 0;
				++aPage.mlCompleteTargetsShown;
			}
			++targetsOnPage;
			displayed = true;
			break;
		}

		if(!displayed || aPage.msText.size() > alMaximumTextBytes)
		{
			asError = "No exact compaction target fit in the preview page.";
			return false;
		}
		aPage.mNext = cursor;
		aPage.mbHasMore = cursor.mlItemIndex < aPlan.mvItems.size();
		return true;
	}

}

bool LuxVitaBuildCompactionPreviewPage(
	const cLuxVitaCompactionPlan& aPlan,
	const cLuxVitaCompactionPreviewCursor& aCursor,
	std::size_t alMaximumTextBytes, std::size_t alMaximumTargets,
	cLuxVitaCompactionPreviewPage& aPage, std::string& asError)
{
	try
	{
		return BuildCompactionPreviewPageImpl(aPlan, aCursor,
			alMaximumTextBytes, alMaximumTargets, aPage, asError);
	}
	catch(const std::bad_alloc&)
	{
		ResetPreviewPageNoThrow(aPage);
		SetErrorNoThrow(asError,
			"Not enough memory to display every removal target safely.");
	}
	catch(const std::exception&)
	{
		ResetPreviewPageNoThrow(aPage);
		SetErrorNoThrow(asError,
			"The exact-target preview failed unexpectedly.");
	}
	catch(...)
	{
		ResetPreviewPageNoThrow(aPage);
		SetErrorNoThrow(asError,
			"The exact-target preview failed unexpectedly.");
	}
	return false;
}

namespace {

	eLuxVitaCompactionResult ExecuteCompactionPlanImpl(
		const std::string& asRetailRoot, const std::string& asJournalPath,
		const cLuxVitaCompactionPlan& aReviewedPlan, bool abUserConfirmed,
		std::atomic<bool>* apCancelRequested, std::string& asError,
		tLuxVitaCompactionProgressCallback apProgress,
		void* apProgressUserData)
	{
	asError.clear();
	if(!abUserConfirmed) return eLuxVitaCompactionResult_NotConfirmed;
	std::string root;
	if(!ResolveInstallRoot(asRetailRoot, root) || asJournalPath.empty())
	{
		asError = "The installation or journal path is invalid.";
		return eLuxVitaCompactionResult_InvalidInstall;
	}

	cLuxVitaCompactionPlan current;
	const ePlanBuildStatus buildStatus = BuildCompactionPlanImpl(root,
		current, asError, apCancelRequested);
	if(buildStatus == ePlanBuildStatus_Cancelled)
		return eLuxVitaCompactionResult_Cancelled;
	if(buildStatus != ePlanBuildStatus_Complete ||
		current.msResolvedRoot != aReviewedPlan.msResolvedRoot ||
		current.mlFingerprint != aReviewedPlan.mlFingerprint ||
		current.mlReclaimableBytes != aReviewedPlan.mlReclaimableBytes ||
		current.mvItems.size() != aReviewedPlan.mvItems.size())
	{
		if(asError.empty())
			asError = "The installation changed after the plan was reviewed.";
		return eLuxVitaCompactionResult_ChangedSinceReview;
	}

	FILE* journal = std::fopen(asJournalPath.c_str(), "ab");
	if(journal == NULL)
	{
		asError = "The compaction journal could not be opened.";
		return eLuxVitaCompactionResult_StorageError;
	}
	cScopedFile journalFile(journal);
	std::ostringstream begin;
	begin << "BEGIN\t" << current.mlFingerprint << "\t"
		<< current.mvItems.size() << "\t" << current.mlReclaimableBytes
		<< "\n";
	if(!AppendJournal(journal, begin.str()))
	{
		asError = "The compaction journal could not be synchronized.";
		return eLuxVitaCompactionResult_StorageError;
	}

	std::uint64_t reclaimed = 0;
	for(std::size_t i = 0; i < current.mvItems.size(); ++i)
	{
#if defined(HPL2_VITA)
		if((i & 127u) == 0)
			(void)sceKernelPowerTick(
				SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
#endif
		if(apCancelRequested != NULL &&
			apCancelRequested->load(std::memory_order_relaxed))
		{
			(void)AppendJournal(journal, "CANCELLED\n");
			return eLuxVitaCompactionResult_Cancelled;
		}
		const cLuxVitaCompactionItem& item = current.mvItems[i];
		if(!ItemStillMatches(root, item))
		{
			(void)AppendJournal(journal, "ABORT\tchanged\t" +
				item.msRelativePath + "\n");
			asError = "A planned file changed before removal: " +
				item.msRelativePath;
			return eLuxVitaCompactionResult_ChangedSinceReview;
		}
		std::ostringstream planned;
		planned << "REMOVE\t" << item.mlByteSize << "\t"
			<< item.mlModifiedTime << "\t" << item.msRelativePath << "\n";
		if(!AppendJournal(journal, planned.str()))
		{
			asError = "The compaction journal could not be synchronized.";
			return eLuxVitaCompactionResult_StorageError;
		}
		const std::string path = root + "/" + item.msRelativePath;
		if(std::remove(path.c_str()) != 0)
		{
			(void)AppendJournal(journal, "ABORT\tremove\t" +
				item.msRelativePath + "\n");
			asError = "Could not remove a planned file: " + item.msRelativePath;
			return eLuxVitaCompactionResult_StorageError;
		}
		if(!AppendJournal(journal, "REMOVED\t" + item.msRelativePath + "\n"))
		{
			asError = "A file was removed, but the journal could not be updated.";
			return eLuxVitaCompactionResult_StorageError;
		}
		reclaimed += item.mlByteSize;
		if(apProgress != NULL)
			apProgress(static_cast<std::uint32_t>(i + 1),
				static_cast<std::uint32_t>(current.mvItems.size()), reclaimed,
				item.msRelativePath.c_str(), apProgressUserData);
	}
	std::ostringstream complete;
	complete << "COMPLETE\t" << reclaimed << "\n";
	if(!AppendJournal(journal, complete.str()))
	{
		asError = "Compaction completed, but its journal footer was not saved.";
		return eLuxVitaCompactionResult_StorageError;
	}
	if(!journalFile.Close())
	{
		asError = "Compaction completed, but its journal could not be closed.";
		return eLuxVitaCompactionResult_StorageError;
	}
	return eLuxVitaCompactionResult_Complete;
}

}

eLuxVitaCompactionResult LuxVitaExecuteCompactionPlan(
	const std::string& asRetailRoot, const std::string& asJournalPath,
	const cLuxVitaCompactionPlan& aReviewedPlan, bool abUserConfirmed,
	std::atomic<bool>* apCancelRequested, std::string& asError,
	tLuxVitaCompactionProgressCallback apProgress,
	void* apProgressUserData)
{
	try
	{
		return ExecuteCompactionPlanImpl(asRetailRoot, asJournalPath,
			aReviewedPlan, abUserConfirmed, apCancelRequested, asError,
			apProgress, apProgressUserData);
	}
	catch(const std::bad_alloc&)
	{
		SetErrorNoThrow(asError,
			"Not enough memory to compact the installation safely.");
	}
	catch(const std::exception&)
	{
		SetErrorNoThrow(asError,
			"Installation compaction failed unexpectedly.");
	}
	catch(...)
	{
		SetErrorNoThrow(asError,
			"Installation compaction failed unexpectedly.");
	}
	return eLuxVitaCompactionResult_StorageError;
}

cLuxVitaCompactionTask::cLuxVitaCompactionTask(
	const std::string& asRetailRoot, const std::string& asJournalPath)
	: msRetailRoot(asRetailRoot), msJournalPath(asJournalPath),
	  mWorkerOperation(eWorkerOperation_None),
	  mbRunning(false), mbCancelRequested(false), mbProgressFailed(false),
	  mbWorkerExited(true), mbJoinFailed(false)
{
}

cLuxVitaCompactionTask::~cLuxVitaCompactionTask()
{
	(void)CancelAndWait();
}

bool cLuxVitaCompactionTask::Analyze(cLuxVitaCompactionPlan& aPlan,
	std::string& asError) const
{
	if(mbRunning.load())
	{
		SetErrorNoThrow(asError, "Compaction is already running.");
		return false;
	}
	return LuxVitaBuildCompactionPlan(msRetailRoot, aPlan, asError);
}

bool cLuxVitaCompactionTask::StartAnalysis()
{
	if(mbRunning.load() || mbJoinFailed.load(std::memory_order_acquire))
		return false;
	if(mbRunning.exchange(true)) return false;
	try
	{
		if(!JoinWorkerNoThrow())
		{
			Finish(eLuxVitaCompactionResult_StorageError,
				"The previous installation review could not be joined safely.");
			PublishStopped(false);
			return false;
		}
		mbCancelRequested.store(false, std::memory_order_relaxed);
		mbProgressFailed.store(false, std::memory_order_relaxed);
		{
			std::lock_guard<std::mutex> lock(mSnapshotMutex);
			mAnalysisPlan = cLuxVitaCompactionPlan();
			mSnapshot = cLuxVitaCompactionTaskSnapshot();
			mSnapshot.mbRunning = true;
			mSnapshot.mPhase = eLuxVitaCompactionTaskPhase_Analyzing;
			mSnapshot.msMessage = "Reviewing the Vita installation safely...";
		}
		mWorkerOperation = eWorkerOperation_Analyze;
		mbWorkerExited.store(false, std::memory_order_release);
		mWorkerThread = std::thread(&cLuxVitaCompactionTask::Worker, this);
	}
	catch(const std::bad_alloc&)
	{
		Finish(eLuxVitaCompactionResult_StorageError,
			"Not enough memory to review the installation safely.");
		mbWorkerExited.store(true, std::memory_order_release);
		PublishStopped(false);
		return false;
	}
	catch(...)
	{
		Finish(eLuxVitaCompactionResult_StorageError,
			"The installation review task could not be started.");
		mbWorkerExited.store(true, std::memory_order_release);
		PublishStopped(false);
		return false;
	}
	return true;
}

bool cLuxVitaCompactionTask::ConsumeAnalysis(
	cLuxVitaCompactionPlan& aPlan, std::string& asError) noexcept
{
	try
	{
		std::lock_guard<std::mutex> lock(mSnapshotMutex);
		if(mSnapshot.mbRunning || !mSnapshot.mbAnalysisReady ||
			mSnapshot.mPhase != eLuxVitaCompactionTaskPhase_AnalysisReady)
			return false;
		aPlan.mvItems.swap(mAnalysisPlan.mvItems);
		aPlan.msResolvedRoot.swap(mAnalysisPlan.msResolvedRoot);
		aPlan.mlReclaimableBytes = mAnalysisPlan.mlReclaimableBytes;
		aPlan.mlFingerprint = mAnalysisPlan.mlFingerprint;
		mAnalysisPlan.mlReclaimableBytes = 0;
		mAnalysisPlan.mlFingerprint = 0;
		asError.clear();
		mSnapshot.mbAnalysisReady = false;
		mSnapshot.mPhase = eLuxVitaCompactionTaskPhase_Finished;
		return true;
	}
	catch(...)
	{
		SetErrorNoThrow(asError,
			"The reviewed installation plan could not be transferred safely.");
		return false;
	}
}

bool cLuxVitaCompactionTask::Start(
	const cLuxVitaCompactionPlan& aConfirmedPlan, bool abUserConfirmed)
{
	if(mbRunning.load() || mbJoinFailed.load(std::memory_order_acquire))
		return false;
	if(!abUserConfirmed)
	{
		Finish(eLuxVitaCompactionResult_NotConfirmed,
			"Installation compaction was not confirmed.");
		PublishStopped(false);
		return false;
	}
	if(mbRunning.exchange(true)) return false;
	try
	{
		if(!JoinWorkerNoThrow())
		{
			Finish(eLuxVitaCompactionResult_StorageError,
				"The previous compaction task could not be joined safely.");
			PublishStopped(false);
			return false;
		}
		if(aConfirmedPlan.mvItems.empty() ||
			aConfirmedPlan.msResolvedRoot.empty() ||
			aConfirmedPlan.mlFingerprint == 0 ||
			aConfirmedPlan.mvItems.size() > kMaximumCompactionFiles)
		{
			Finish(eLuxVitaCompactionResult_ChangedSinceReview,
				"The reviewed compaction plan is no longer valid.");
			PublishStopped(false);
			return false;
		}
		mWorkerPlan = aConfirmedPlan;
		mbCancelRequested.store(false, std::memory_order_relaxed);
		mbProgressFailed.store(false, std::memory_order_relaxed);
		{
			std::lock_guard<std::mutex> lock(mSnapshotMutex);
			mSnapshot = cLuxVitaCompactionTaskSnapshot();
			mSnapshot.mbRunning = true;
			mSnapshot.mPhase = eLuxVitaCompactionTaskPhase_Compacting;
			mSnapshot.mlFilesTotal =
				static_cast<std::uint32_t>(aConfirmedPlan.mvItems.size());
			mSnapshot.msMessage =
				"Compacting reviewed Vita installation files...";
		}
		mWorkerOperation = eWorkerOperation_Compact;
		mbWorkerExited.store(false, std::memory_order_release);
		mWorkerThread = std::thread(&cLuxVitaCompactionTask::Worker, this);
	}
	catch(const std::bad_alloc&)
	{
		Finish(eLuxVitaCompactionResult_StorageError,
			"Not enough memory to start installation compaction safely.");
		mbWorkerExited.store(true, std::memory_order_release);
		PublishStopped(false);
		return false;
	}
	catch(const std::exception&)
	{
		Finish(eLuxVitaCompactionResult_StorageError,
			"The compaction task could not be started.");
		mbWorkerExited.store(true, std::memory_order_release);
		PublishStopped(false);
		return false;
	}
	catch(...)
	{
		Finish(eLuxVitaCompactionResult_StorageError,
			"The compaction task could not be started.");
		mbWorkerExited.store(true, std::memory_order_release);
		PublishStopped(false);
		return false;
	}
	return true;
}

void cLuxVitaCompactionTask::RequestCancel()
{
	mbCancelRequested.store(true, std::memory_order_relaxed);
	try
	{
		std::lock_guard<std::mutex> lock(mSnapshotMutex);
		if(mSnapshot.mbRunning)
		{
			mSnapshot.mPhase = eLuxVitaCompactionTaskPhase_Cancelling;
			mSnapshot.msMessage = "Stopping safely...";
		}
	}
	catch(...) {}
}

bool cLuxVitaCompactionTask::CancelAndWait() noexcept
{
	RequestCancel();
	if(mWorkerThread.joinable() &&
		mWorkerThread.get_id() == std::this_thread::get_id())
		return false;
	const bool joined = JoinWorkerNoThrow();
	if(!joined)
		Finish(eLuxVitaCompactionResult_StorageError,
			"The compaction worker could not be stopped safely.");
	return joined;
}

cLuxVitaCompactionTaskSnapshot cLuxVitaCompactionTask::GetSnapshot() const
{
	std::lock_guard<std::mutex> lock(mSnapshotMutex);
	return mSnapshot;
}

void cLuxVitaCompactionTask::Progress(std::uint32_t alDone,
	std::uint32_t alTotal, std::uint64_t alReclaimedBytes,
	const char* apRelativePath, void* apUserData)
{
	cLuxVitaCompactionTask* task =
		static_cast<cLuxVitaCompactionTask*>(apUserData);
	if(task == NULL) return;
	try
	{
		std::lock_guard<std::mutex> lock(task->mSnapshotMutex);
		task->mSnapshot.mlFilesDone = alDone;
		task->mSnapshot.mlFilesTotal = alTotal;
		task->mSnapshot.mlReclaimedBytes = alReclaimedBytes;
		task->mSnapshot.msCurrentFile = apRelativePath == NULL ? "" :
			apRelativePath;
	}
	catch(...)
	{
		task->mbProgressFailed.store(true, std::memory_order_relaxed);
		task->mbCancelRequested.store(true, std::memory_order_relaxed);
	}
}

void cLuxVitaCompactionTask::ScanProgress(std::uint32_t alScanned,
	void* apUserData)
{
	cLuxVitaCompactionTask* task =
		static_cast<cLuxVitaCompactionTask*>(apUserData);
	if(task == NULL) return;
	try
	{
		std::lock_guard<std::mutex> lock(task->mSnapshotMutex);
		task->mSnapshot.mlFilesScanned = alScanned;
	}
	catch(...)
	{
		task->mbProgressFailed.store(true, std::memory_order_relaxed);
		task->mbCancelRequested.store(true, std::memory_order_relaxed);
	}
}

void cLuxVitaCompactionTask::FinishAnalysis(
	cLuxVitaCompactionPlan& aPlan) noexcept
{
	try
	{
		std::lock_guard<std::mutex> lock(mSnapshotMutex);
		mAnalysisPlan.mvItems.swap(aPlan.mvItems);
		mAnalysisPlan.msResolvedRoot.swap(aPlan.msResolvedRoot);
		mAnalysisPlan.mlReclaimableBytes = aPlan.mlReclaimableBytes;
		mAnalysisPlan.mlFingerprint = aPlan.mlFingerprint;
		aPlan.mlReclaimableBytes = 0;
		aPlan.mlFingerprint = 0;
		mSnapshot.mbFinished = true;
		mSnapshot.mbAnalysisReady = true;
		mSnapshot.mPhase = eLuxVitaCompactionTaskPhase_AnalysisReady;
		mSnapshot.mResult = eLuxVitaCompactionResult_NotConfirmed;
		mSnapshot.msCurrentFile.clear();
		mSnapshot.msMessage = "Installation review complete.";
	}
	catch(...)
	{
		Finish(eLuxVitaCompactionResult_StorageError,
			"The reviewed installation plan could not be retained safely.");
	}
}

void cLuxVitaCompactionTask::Finish(eLuxVitaCompactionResult aResult,
	const char* apMessage) noexcept
{
	try
	{
		std::lock_guard<std::mutex> lock(mSnapshotMutex);
		mSnapshot.mbFinished = true;
		mSnapshot.mbAnalysisReady = false;
		mSnapshot.mPhase = eLuxVitaCompactionTaskPhase_Finished;
		mSnapshot.mResult = aResult;
		mSnapshot.msCurrentFile.clear();
		try
		{
			mSnapshot.msMessage = apMessage == NULL ?
				"Installation compaction failed." : apMessage;
		}
		catch(...)
		{
			mSnapshot.msMessage.clear();
		}
	}
	catch(...)
	{
	}
}

void cLuxVitaCompactionTask::Finish(eLuxVitaCompactionResult aResult,
	const std::string& asMessage) noexcept
{
	try
	{
		std::lock_guard<std::mutex> lock(mSnapshotMutex);
		mSnapshot.mbFinished = true;
		mSnapshot.mbAnalysisReady = false;
		mSnapshot.mPhase = eLuxVitaCompactionTaskPhase_Finished;
		mSnapshot.mResult = aResult;
		mSnapshot.msCurrentFile.clear();
		try
		{
			mSnapshot.msMessage = asMessage;
		}
		catch(...)
		{
			mSnapshot.msMessage.clear();
		}
	}
	catch(...)
	{
	}
}

void cLuxVitaCompactionTask::PublishStopped(bool abWorkerExited) noexcept
{
	try
	{
		std::lock_guard<std::mutex> lock(mSnapshotMutex);
		mSnapshot.mbRunning = false;
	}
	catch(...)
	{
	}
	mbRunning.store(false, std::memory_order_release);
	// Keep this as the worker's final access to task state. Join-failure
	// recovery may release the thread handle only after observing it, so an
	// exceptional cleanup path cannot leave a detached worker using `this`.
	if(abWorkerExited)
		mbWorkerExited.store(true, std::memory_order_release);
}

bool cLuxVitaCompactionTask::JoinWorkerNoThrow() noexcept
{
	if(!mWorkerThread.joinable())
		return !mbJoinFailed.load(std::memory_order_acquire);
	if(mWorkerThread.get_id() == std::this_thread::get_id())
		return false;
	try
	{
		mWorkerThread.join();
		return true;
	}
	catch(...)
	{
		// A valid, non-self join is the only successful path. If the platform
		// nevertheless rejects it, permanently fail this task closed. Wait until
		// Worker has made its final access to `this` before releasing the thread
		// handle, so the exceptional cleanup cannot become a use-after-free.
		mbJoinFailed.store(true, std::memory_order_release);
		while(!mbWorkerExited.load(std::memory_order_acquire))
			std::this_thread::yield();
		try
		{
			mWorkerThread.join();
		}
		catch(...)
		{
		}
		if(!mWorkerThread.joinable()) return false;
		try
		{
			mWorkerThread.detach();
		}
		catch(...)
		{
		}
		return false;
	}
}

void cLuxVitaCompactionTask::Worker() noexcept
{
	try
	{
		WorkerBody();
	}
	catch(const std::bad_alloc&)
	{
		Finish(eLuxVitaCompactionResult_StorageError,
			"Compaction stopped safely because memory was exhausted; completed removals remain journaled.");
	}
	catch(const std::exception&)
	{
		Finish(eLuxVitaCompactionResult_StorageError,
			"Compaction stopped after an unexpected worker failure; completed removals remain journaled.");
	}
	catch(...)
	{
		Finish(eLuxVitaCompactionResult_StorageError,
			"Compaction stopped after an unexpected worker failure; completed removals remain journaled.");
	}
	PublishStopped(true);
}

void cLuxVitaCompactionTask::WorkerBody()
{
	if(mWorkerOperation == eWorkerOperation_Analyze)
	{
		cLuxVitaCompactionPlan plan;
		std::string error;
		const ePlanBuildStatus status = BuildCompactionPlanImpl(msRetailRoot,
			plan, error, &mbCancelRequested,
			&cLuxVitaCompactionTask::ScanProgress, this);
		if(mbProgressFailed.load(std::memory_order_relaxed))
		{
			Finish(eLuxVitaCompactionResult_StorageError,
				"Installation review stopped because progress memory was exhausted.");
			return;
		}
		if(status == ePlanBuildStatus_Cancelled)
		{
			Finish(eLuxVitaCompactionResult_Cancelled,
				"Installation review stopped safely; no files were changed.");
			return;
		}
		if(status != ePlanBuildStatus_Complete)
		{
			Finish(eLuxVitaCompactionResult_StorageError,
				error.empty() ? "The installation could not be reviewed safely." :
					error);
			return;
		}
		FinishAnalysis(plan);
		return;
	}

	if(mWorkerOperation != eWorkerOperation_Compact)
	{
		Finish(eLuxVitaCompactionResult_StorageError,
			"The compaction worker operation was invalid.");
		return;
	}

	const std::size_t slash = msJournalPath.find_last_of('/');
	if(slash != std::string::npos)
	{
		const std::string parent = msJournalPath.substr(0, slash);
		struct stat info;
		if(stat(parent.c_str(), &info) != 0 &&
			mkdir(parent.c_str(), 0777) != 0)
		{
			Finish(eLuxVitaCompactionResult_StorageError,
				"The compaction journal directory could not be created.");
			return;
		}
	}
	std::string error;
	const eLuxVitaCompactionResult result = LuxVitaExecuteCompactionPlan(
		msRetailRoot, msJournalPath, mWorkerPlan, true,
		&mbCancelRequested, error, &cLuxVitaCompactionTask::Progress, this);
	if(mbProgressFailed.load(std::memory_order_relaxed))
	{
		Finish(eLuxVitaCompactionResult_StorageError,
			"Compaction stopped because its progress state ran out of memory; completed removals remain journaled.");
		return;
	}
	if(result == eLuxVitaCompactionResult_Complete)
		Finish(result, "Installation compaction complete.");
	else if(result == eLuxVitaCompactionResult_Cancelled)
		Finish(result,
			"Compaction stopped safely; completed removals remain journaled.");
	else if(error.empty())
		Finish(result, "Installation compaction failed.");
	else
		Finish(result, error);
}
