#include "LuxVitaInstallCompactor.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace {
	bool gFailNextAllocation = false;
}

void* operator new(std::size_t size)
{
	if(gFailNextAllocation)
	{
		gFailNextAllocation = false;
		throw std::bad_alloc();
	}
	void* memory = std::malloc(size == 0 ? 1 : size);
	if(memory == NULL) throw std::bad_alloc();
	return memory;
}

void operator delete(void* memory) noexcept
{
	std::free(memory);
}

void* operator new[](std::size_t size)
{
	return ::operator new(size);
}

void operator delete[](void* memory) noexcept
{
	std::free(memory);
}

namespace {

	int gFailures = 0;
	void Check(bool condition, const char* message)
	{
		if(condition) return;
		std::fprintf(stderr, "FAIL: %s\n", message);
		++gFailures;
	}

	bool MakeDirectory(const std::string& path)
	{
		return mkdir(path.c_str(), 0700) == 0 || access(path.c_str(), F_OK) == 0;
	}

	bool WriteFile(const std::string& path, const char* contents)
	{
		FILE* file = std::fopen(path.c_str(), "wb");
		if(file == NULL) return false;
		const std::size_t size = std::strlen(contents);
		const bool success = std::fwrite(contents, 1, size, file) == size;
		return std::fclose(file) == 0 && success;
	}

	bool Exists(const std::string& path)
	{
		return access(path.c_str(), F_OK) == 0;
	}

	void ThrowingProgress(std::uint32_t, std::uint32_t, std::uint64_t,
		const char*, void*)
	{
		throw std::bad_alloc();
	}

}

int main()
{
	char rootTemplate[] = "/tmp/lux-vita-compact-XXXXXX";
	char* rootChars = mkdtemp(rootTemplate);
	Check(rootChars != NULL, "temporary install root should be created");
	if(rootChars == NULL) return 1;
	const std::string root(rootChars);
	std::string invalidUtf8PcFile = root + "/pc-";
	invalidUtf8PcFile.push_back(static_cast<char>(0xff));
	invalidUtf8PcFile += ".exe";
	Check(MakeDirectory(root + "/config") &&
		MakeDirectory(root + "/maps") &&
		MakeDirectory(root + "/custom_stories") &&
		MakeDirectory(root + "/custom_stories/Test"),
		"test directories should be created");
	Check(WriteFile(root + "/resources.cfg", "<Resources/>\n") &&
		WriteFile(root + "/config/main_init.cfg", "<Config/>\n") &&
		WriteFile(root + "/Amnesia.exe", "pc binary") &&
		WriteFile(root + "/steam_api.dll", "pc library") &&
		WriteFile(root + "/maps/01.map_cache", "newton 2.00") &&
		WriteFile(root + "/maps/01.map_cache_n231", "newton 2.31") &&
		WriteFile(root + "/custom_stories/Test/tool.exe", "story tool") &&
		WriteFile(root + "/custom_stories/Test/map.map_cache", "story cache") &&
		WriteFile(root + "/keep.dds", "not a valid DDS, still source data") &&
		WriteFile(invalidUtf8PcFile, "must not be destructively reviewed"),
		"test files should be created");

	cLuxVitaCompactionPlan plan;
	std::string error;
	Check(LuxVitaBuildCompactionPlan(root, plan, error),
		"valid installation should produce a plan");
	Check(plan.mvItems.size() == 3 && plan.mlReclaimableBytes > 0 &&
		plan.mlFingerprint != 0 && plan.msResolvedRoot == root,
		"only reviewed retail PC/cache files should be planned");
	Check(LuxVitaCompactionPopupFits(120.0f, 500.0f, 960.0f,
		40.0f, 16.0f) &&
		!LuxVitaCompactionPopupFits(120.0f, 905.0f, 960.0f,
			40.0f, 16.0f) &&
		!LuxVitaCompactionPopupFits(1.0f, 1.0f, 0.0f, 40.0f, 16.0f),
		"popup review text must be checked against measured display width");

	cLuxVitaCompactionPreviewCursor previewCursor;
	std::string allPreviewText;
	std::size_t previewPages = 0;
	while(previewCursor.mlItemIndex < plan.mvItems.size() &&
		previewPages < 32)
	{
		cLuxVitaCompactionPreviewPage page;
		Check(LuxVitaBuildCompactionPreviewPage(plan, previewCursor, 100, 3,
			page, error), "each exact-target preview page should build");
		Check(!page.msText.empty() && page.msText.size() <= 100,
			"exact-target preview pages should remain display-bounded");
		allPreviewText += page.msText;
		previewCursor = page.mNext;
		++previewPages;
	}
	Check(previewCursor.mlItemIndex == plan.mvItems.size() &&
		previewCursor.mlPathByteOffset == 0 && previewPages > 0,
		"bounded pagination should expose the complete reviewed plan");
	for(std::size_t i = 0; i < plan.mvItems.size(); ++i)
	{
		Check(allPreviewText.find(plan.msResolvedRoot + "/" +
			plan.mvItems[i].msRelativePath) != std::string::npos,
			"every normal exact absolute target should be present in the preview");
	}

	cLuxVitaCompactionPlan longPreviewPlan;
	longPreviewPlan.msResolvedRoot = root;
	longPreviewPlan.mlFingerprint = 1;
	cLuxVitaCompactionItem longItem;
	longItem.msRelativePath = "directory/" + std::string(220, 'x') + ".exe";
	longItem.mlByteSize = 1;
	longItem.mlModifiedTime = 1;
	longItem.mClass = eLuxVitaInstallAssetClass_PcOnly;
	longPreviewPlan.mvItems.push_back(longItem);
	const std::string longTarget = longPreviewPlan.msResolvedRoot + "/" +
		longItem.msRelativePath;
	previewCursor = cLuxVitaCompactionPreviewCursor();
	previewPages = 0;
	while(previewCursor.mlItemIndex == 0 && previewPages < 32)
	{
		const std::size_t previousOffset = previewCursor.mlPathByteOffset;
		cLuxVitaCompactionPreviewPage page;
		Check(LuxVitaBuildCompactionPreviewPage(longPreviewPlan,
			previewCursor, 80, 2, page, error),
			"long targets should be exposed in exact bounded fragments");
		const std::size_t nextOffset = page.mNext.mlItemIndex == 0 ?
			page.mNext.mlPathByteOffset : longTarget.size();
		Check(nextOffset > previousOffset &&
			page.msText.find(longTarget.substr(previousOffset,
				nextOffset - previousOffset)) != std::string::npos,
			"each long-path page should contain its exact advertised byte range");
		Check(page.msText.size() <= 80,
			"fragmented long-path pages should honor the UI byte budget");
		previewCursor = page.mNext;
		++previewPages;
	}
	Check(previewCursor.mlItemIndex == 1 && previewPages > 1,
		"a long exact target should require and complete multiple pages");

	cLuxVitaCompactionPlan oomPlan;
	gFailNextAllocation = true;
	Check(!LuxVitaBuildCompactionPlan(root, oomPlan, error) &&
		oomPlan.mvItems.empty() && !error.empty(),
		"planning allocation failure should be contained and reported");
	std::atomic<bool> cancel(false);
	const std::string journal = root + "/compaction.journal";
	Check(LuxVitaExecuteCompactionPlan(root, journal, plan, false, &cancel,
		error) == eLuxVitaCompactionResult_NotConfirmed &&
		Exists(root + "/Amnesia.exe"),
		"unconfirmed compaction must not change anything");

	Check(LuxVitaExecuteCompactionPlan(root, journal, plan, true, &cancel,
		error) == eLuxVitaCompactionResult_Complete,
		"confirmed unchanged plan should complete");
	Check(!Exists(root + "/Amnesia.exe") &&
		!Exists(root + "/steam_api.dll") &&
		!Exists(root + "/maps/01.map_cache"),
		"planned files should be removed");
	Check(Exists(root + "/maps/01.map_cache_n231") &&
		Exists(root + "/custom_stories/Test/tool.exe") &&
		Exists(root + "/custom_stories/Test/map.map_cache") &&
		Exists(root + "/keep.dds") && Exists(invalidUtf8PcFile) &&
		Exists(root + "/resources.cfg"),
		"runtime, compatible-cache, texture, and Custom Story files must remain");
	Check(Exists(journal), "a synced compaction journal should remain");

	Check(WriteFile(root + "/Amnesia.exe", "replacement binary"),
		"changed-plan fixture should be restored");
	cLuxVitaCompactionPlan changedPlan;
	Check(LuxVitaBuildCompactionPlan(root, changedPlan, error) &&
		WriteFile(root + "/Amnesia.exe", "changed again"),
		"changed-plan fixture should be prepared");
	Check(LuxVitaExecuteCompactionPlan(root, journal, changedPlan, true,
		&cancel, error) == eLuxVitaCompactionResult_ChangedSinceReview &&
		Exists(root + "/Amnesia.exe"),
		"a file changed after review must fail closed");

	cLuxVitaCompactionPlan throwingPlan;
	Check(LuxVitaBuildCompactionPlan(root, throwingPlan, error),
		"throwing-callback fixture should produce a fresh plan");
	Check(LuxVitaExecuteCompactionPlan(root, journal, throwingPlan, true,
		&cancel, error, &ThrowingProgress, NULL) ==
			eLuxVitaCompactionResult_StorageError && !error.empty() &&
		!Exists(root + "/Amnesia.exe"),
		"execution exceptions should be contained with the journal closed");
	Check(WriteFile(root + "/Amnesia.exe", "worker fixture"),
		"worker fixture should be restored after exception containment");

	cLuxVitaCompactionTask task(root, journal);
	cLuxVitaCompactionPlan taskPlan;
	Check(task.StartAnalysis(),
		"threaded installation review should start without blocking the UI");
	for(int i = 0; i < 200 && task.IsRunning(); ++i) usleep(1000);
	cLuxVitaCompactionPlan backgroundPlan;
	Check(!task.IsRunning() &&
		task.GetSnapshot().mPhase ==
			eLuxVitaCompactionTaskPhase_AnalysisReady &&
		task.ConsumeAnalysis(backgroundPlan, error) &&
		backgroundPlan.mvItems.size() == 1,
		"background review should publish one atomically consumable exact plan");
	Check(task.StartAnalysis(),
		"a second background review should start after consumption");
	task.RequestCancel();
	Check(task.CancelAndWait(),
		"background installation review should be cancellable and joinable");
	const cLuxVitaCompactionTaskSnapshot reviewStop = task.GetSnapshot();
	Check(!reviewStop.mbRunning &&
		(reviewStop.mResult == eLuxVitaCompactionResult_Cancelled ||
		 reviewStop.mPhase == eLuxVitaCompactionTaskPhase_AnalysisReady),
		"review cancellation should settle safely even if the tiny scan won the race");
	Check(task.Analyze(taskPlan, error) && taskPlan.mvItems.size() == 1,
		"threaded task should expose the exact reviewed plan");
	Check(!task.Start(taskPlan, false) &&
		task.GetSnapshot().mResult == eLuxVitaCompactionResult_NotConfirmed &&
		Exists(root + "/Amnesia.exe"),
		"threaded task must also require explicit confirmation");
	gFailNextAllocation = true;
	Check(!task.Start(taskPlan, true),
		"task startup allocation failure should not escape");
	const cLuxVitaCompactionTaskSnapshot failedStart = task.GetSnapshot();
	Check(failedStart.mbFinished && !failedStart.mbRunning &&
		failedStart.mResult == eLuxVitaCompactionResult_StorageError &&
		!failedStart.msMessage.empty() && Exists(root + "/Amnesia.exe"),
		"failed task startup should settle to a visible terminal failure");
	Check(task.Start(taskPlan, true), "threaded confirmed plan should start");
	for(int i = 0; i < 200 && task.IsRunning(); ++i) usleep(1000);
	const cLuxVitaCompactionTaskSnapshot taskSnapshot = task.GetSnapshot();
	Check(taskSnapshot.mbFinished && !taskSnapshot.mbRunning &&
		taskSnapshot.mResult == eLuxVitaCompactionResult_Complete &&
		!Exists(root + "/Amnesia.exe"),
		"threaded task should report completion and reclaimed files");

	Check(WriteFile(root + "/Amnesia.exe", "cancel-and-wait fixture") &&
		task.Analyze(taskPlan, error) && task.Start(taskPlan, true),
		"synchronous cancellation fixture should start");
	Check(task.CancelAndWait(),
		"synchronous cancellation should join the compaction worker");
	const cLuxVitaCompactionTaskSnapshot cancelledTask = task.GetSnapshot();
	Check(cancelledTask.mbFinished && !cancelledTask.mbRunning &&
		(cancelledTask.mResult == eLuxVitaCompactionResult_Cancelled ||
			cancelledTask.mResult == eLuxVitaCompactionResult_Complete),
		"cancel-and-wait should settle to a visible terminal state");

	// Leave the bounded /tmp fixture in place on failure for inspection. On a
	// passing run remove only the exact files and directories created above.
	if(gFailures == 0)
	{
		std::remove((root + "/resources.cfg").c_str());
		std::remove((root + "/config/main_init.cfg").c_str());
		std::remove((root + "/maps/01.map_cache_n231").c_str());
		std::remove((root + "/custom_stories/Test/tool.exe").c_str());
		std::remove((root + "/custom_stories/Test/map.map_cache").c_str());
		std::remove((root + "/keep.dds").c_str());
		std::remove(invalidUtf8PcFile.c_str());
		std::remove((root + "/Amnesia.exe").c_str());
		std::remove(journal.c_str());
		rmdir((root + "/custom_stories/Test").c_str());
		rmdir((root + "/custom_stories").c_str());
		rmdir((root + "/maps").c_str());
		rmdir((root + "/config").c_str());
		rmdir(root.c_str());
	}
	if(gFailures)
	{
		std::fprintf(stderr, "LuxVitaInstallCompactorTest: %d failure(s); fixture: %s\n",
			gFailures, root.c_str());
		return 1;
	}
	std::puts("LuxVitaInstallCompactorTest: passed");
	return 0;
}
