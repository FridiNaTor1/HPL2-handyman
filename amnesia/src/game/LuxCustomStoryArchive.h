/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_CUSTOM_STORY_ARCHIVE_H
#define LUX_CUSTOM_STORY_ARCHIVE_H

#include <atomic>
#include <string>

enum eLuxCustomStoryArchiveResult
{
	eLuxCustomStoryArchiveResult_Success = 0,
	eLuxCustomStoryArchiveResult_Cancelled,
	eLuxCustomStoryArchiveResult_InvalidArchive,
	eLuxCustomStoryArchiveResult_InvalidStory,
	eLuxCustomStoryArchiveResult_AlreadyInstalled,
	eLuxCustomStoryArchiveResult_StorageError
};

struct cLuxCustomStoryArchiveImportResult
{
	cLuxCustomStoryArchiveImportResult()
		: mResult(eLuxCustomStoryArchiveResult_InvalidArchive)
	{
	}

	eLuxCustomStoryArchiveResult mResult;
	std::string msInstalledFolder;
	std::string msMessage;
};

// Imports exactly one Custom Story from a ZIP, TAR, TAR.GZ or TGZ archive.
// The archive is content-detected; asArchiveDisplayName is used only to derive
// a safe folder name when the story files live at the archive root.
cLuxCustomStoryArchiveImportResult LuxImportCustomStoryArchive(
	const std::string& asArchivePath,
	const std::string& asArchiveDisplayName,
	const std::string& asInstallRoot,
	const std::atomic<bool>* apCancelRequested = NULL);

#endif // LUX_CUSTOM_STORY_ARCHIVE_H
