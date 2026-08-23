/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxCustomStoryArchive.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>
#include <vector>

#include <zlib.h>

#if defined(_WIN32)
#include <direct.h>
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#endif

namespace
{
	struct cTestEntry
	{
		cTestEntry(const std::string& asPath, const std::string& asData,
			bool abDeflate = false, unsigned int alMode = 0100644)
			: msPath(asPath), msData(asData), mbDeflate(abDeflate), mlMode(alMode)
		{
		}
		std::string msPath;
		std::string msData;
		bool mbDeflate;
		unsigned int mlMode;
	};

	void Put16(std::vector<unsigned char>& avData, unsigned int alValue)
	{
		avData.push_back(static_cast<unsigned char>(alValue));
		avData.push_back(static_cast<unsigned char>(alValue >> 8));
	}

	void Put32(std::vector<unsigned char>& avData, unsigned long alValue)
	{
		avData.push_back(static_cast<unsigned char>(alValue));
		avData.push_back(static_cast<unsigned char>(alValue >> 8));
		avData.push_back(static_cast<unsigned char>(alValue >> 16));
		avData.push_back(static_cast<unsigned char>(alValue >> 24));
	}

	std::vector<unsigned char> DeflateRaw(const std::string& asData)
	{
		std::vector<unsigned char> result(compressBound(asData.size()));
		z_stream stream;
		std::memset(&stream, 0, sizeof(stream));
		if(deflateInit2(&stream, Z_BEST_SPEED, Z_DEFLATED, -MAX_WBITS,
			8, Z_DEFAULT_STRATEGY) != Z_OK) return std::vector<unsigned char>();
		stream.next_in = reinterpret_cast<Bytef*>(
			const_cast<char*>(asData.data()));
		stream.avail_in = static_cast<uInt>(asData.size());
		stream.next_out = &result[0];
		stream.avail_out = static_cast<uInt>(result.size());
		if(deflate(&stream, Z_FINISH) != Z_STREAM_END)
		{
			deflateEnd(&stream);
			return std::vector<unsigned char>();
		}
		result.resize(stream.total_out);
		deflateEnd(&stream);
		return result;
	}

	bool WriteBytes(const std::string& asPath,
		const std::vector<unsigned char>& avData)
	{
		FILE* file = std::fopen(asPath.c_str(), "wb");
		if(file == NULL) return false;
		const bool ok = avData.empty() ||
			std::fwrite(&avData[0], 1, avData.size(), file) == avData.size();
		return std::fclose(file) == 0 && ok;
	}

	bool WriteZip(const std::string& asPath,
		const std::vector<cTestEntry>& avEntries)
	{
		struct cCentral
		{
			std::string path;
			std::vector<unsigned char> compressed;
			unsigned long crc;
			unsigned long size;
			unsigned long offset;
			unsigned int method;
			unsigned int mode;
		};
		std::vector<unsigned char> output;
		std::vector<cCentral> central;
		for(std::size_t i = 0; i < avEntries.size(); ++i)
		{
			const cTestEntry& entry = avEntries[i];
			cCentral item;
			item.path = entry.msPath;
			item.compressed = entry.mbDeflate ? DeflateRaw(entry.msData) :
				std::vector<unsigned char>(entry.msData.begin(), entry.msData.end());
			item.crc = crc32(0, reinterpret_cast<const Bytef*>(entry.msData.data()),
				static_cast<uInt>(entry.msData.size()));
			item.size = static_cast<unsigned long>(entry.msData.size());
			item.offset = static_cast<unsigned long>(output.size());
			item.method = entry.mbDeflate ? 8 : 0;
			item.mode = entry.mlMode;

			Put32(output, 0x04034b50UL);
			Put16(output, 20); Put16(output, 0); Put16(output, item.method);
			Put16(output, 0); Put16(output, 0); Put32(output, item.crc);
			Put32(output, item.compressed.size()); Put32(output, item.size);
			Put16(output, item.path.size()); Put16(output, 0);
			output.insert(output.end(), item.path.begin(), item.path.end());
			output.insert(output.end(), item.compressed.begin(), item.compressed.end());
			central.push_back(item);
		}

		const unsigned long centralOffset = static_cast<unsigned long>(output.size());
		for(std::size_t i = 0; i < central.size(); ++i)
		{
			const cCentral& item = central[i];
			Put32(output, 0x02014b50UL);
			Put16(output, (3U << 8) | 20U); Put16(output, 20);
			Put16(output, 0); Put16(output, item.method);
			Put16(output, 0); Put16(output, 0); Put32(output, item.crc);
			Put32(output, item.compressed.size()); Put32(output, item.size);
			Put16(output, item.path.size()); Put16(output, 0); Put16(output, 0);
			Put16(output, 0); Put16(output, 0); Put32(output, item.mode << 16);
			Put32(output, item.offset);
			output.insert(output.end(), item.path.begin(), item.path.end());
		}
		const unsigned long centralSize = static_cast<unsigned long>(output.size()) -
			centralOffset;
		Put32(output, 0x06054b50UL); Put16(output, 0); Put16(output, 0);
		Put16(output, central.size()); Put16(output, central.size());
		Put32(output, centralSize); Put32(output, centralOffset); Put16(output, 0);
		return WriteBytes(asPath, output);
	}

	void PutTarOctal(unsigned char* apField, std::size_t alLength,
		unsigned long long alValue)
	{
		std::memset(apField, '0', alLength);
		apField[alLength - 1] = '\0';
		for(std::size_t i = alLength - 1; i-- > 0 && alValue != 0; )
		{
			apField[i] = static_cast<unsigned char>('0' + (alValue & 7));
			alValue >>= 3;
		}
	}

	std::vector<unsigned char> MakeTar(const std::vector<cTestEntry>& avEntries,
		const std::vector<char>& avTypes = std::vector<char>())
	{
		std::vector<unsigned char> tar;
		for(std::size_t i = 0; i < avEntries.size(); ++i)
		{
			unsigned char header[512];
			std::memset(header, 0, sizeof(header));
			std::memcpy(header, avEntries[i].msPath.data(), avEntries[i].msPath.size());
			PutTarOctal(header + 100, 8, avEntries[i].mlMode & 07777);
			PutTarOctal(header + 108, 8, 0); PutTarOctal(header + 116, 8, 0);
			PutTarOctal(header + 124, 12, avEntries[i].msData.size());
			PutTarOctal(header + 136, 12, 0);
			std::memset(header + 148, ' ', 8);
			header[156] = avTypes.empty() ? '0' : avTypes[i];
			std::memcpy(header + 257, "ustar", 5);
			unsigned long checksum = 0;
			for(std::size_t j = 0; j < sizeof(header); ++j) checksum += header[j];
			PutTarOctal(header + 148, 8, checksum);
			tar.insert(tar.end(), header, header + sizeof(header));
			tar.insert(tar.end(), avEntries[i].msData.begin(), avEntries[i].msData.end());
			while((tar.size() % 512) != 0) tar.push_back(0);
		}
		tar.resize(tar.size() + 1024, 0);
		return tar;
	}

	bool WriteTarGz(const std::string& asPath,
		const std::vector<unsigned char>& avTar)
	{
		gzFile file = gzopen(asPath.c_str(), "wb");
		if(file == NULL) return false;
		const bool ok = gzwrite(file, &avTar[0], static_cast<unsigned int>(avTar.size())) ==
			static_cast<int>(avTar.size());
		return gzclose(file) == Z_OK && ok;
	}

	bool FileExists(const std::string& asPath)
	{
		struct stat statData;
#if defined(_WIN32)
		return stat(asPath.c_str(), &statData) == 0 &&
			S_ISREG(statData.st_mode);
#else
		return lstat(asPath.c_str(), &statData) == 0 &&
			S_ISREG(statData.st_mode);
#endif
	}

	bool DirectoryExists(const std::string& asPath)
	{
		struct stat statData;
#if defined(_WIN32)
		return stat(asPath.c_str(), &statData) == 0 &&
			S_ISDIR(statData.st_mode);
#else
		return lstat(asPath.c_str(), &statData) == 0 &&
			S_ISDIR(statData.st_mode);
#endif
	}

	bool MakeDirectory(const std::string& asPath)
	{
#if defined(_WIN32)
		return _mkdir(asPath.c_str()) == 0;
#else
		return mkdir(asPath.c_str(), 0700) == 0;
#endif
	}

	bool MakeTestDirectory(std::string& asPath)
	{
#if defined(_WIN32)
		char tempRoot[MAX_PATH + 1] = {};
		char tempFile[MAX_PATH + 1] = {};
		const DWORD rootLength = GetTempPathA(MAX_PATH, tempRoot);
		if(rootLength == 0 || rootLength > MAX_PATH ||
			GetTempFileNameA(tempRoot, "lcs", 0, tempFile) == 0 ||
			DeleteFileA(tempFile) == 0 || _mkdir(tempFile) != 0)
			return false;
		asPath = tempFile;
		for(std::size_t i = 0; i < asPath.size(); ++i)
			if(asPath[i] == '\\') asPath[i] = '/';
		return true;
#else
		char tempTemplate[] = "/tmp/lux-custom-story-test-XXXXXX";
		char* temp = mkdtemp(tempTemplate);
		if(temp == NULL) return false;
		asPath = temp;
		return true;
#endif
	}

	bool TruncateFile(const std::string& asPath, long long alSize)
	{
		if(alSize < 0) return false;
#if defined(_WIN32)
		const int file = _open(asPath.c_str(), _O_RDWR | _O_BINARY);
		if(file < 0) return false;
		const bool succeeded = _chsize_s(file,
			static_cast<__int64>(alSize)) == 0;
		return _close(file) == 0 && succeeded;
#else
		return truncate(asPath.c_str(), static_cast<off_t>(alSize)) == 0;
#endif
	}

	bool SetPathTimes(const std::string& asPath, std::time_t aTime)
	{
#if defined(_WIN32)
		const HANDLE handle = CreateFileA(asPath.c_str(), FILE_WRITE_ATTRIBUTES,
			FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
			OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
		if(handle == INVALID_HANDLE_VALUE) return false;
		const LONGLONG unixEpochInFileTimeSeconds = 11644473600LL;
		const LONGLONG seconds = static_cast<LONGLONG>(aTime);
		if(seconds < -unixEpochInFileTimeSeconds)
		{
			CloseHandle(handle);
			return false;
		}
		const ULONGLONG ticks = static_cast<ULONGLONG>(
			seconds + unixEpochInFileTimeSeconds) * 10000000ULL;
		FILETIME fileTime;
		fileTime.dwLowDateTime = static_cast<DWORD>(ticks);
		fileTime.dwHighDateTime = static_cast<DWORD>(ticks >> 32);
		const bool succeeded = SetFileTime(handle, NULL, &fileTime,
			&fileTime) != 0;
		return CloseHandle(handle) != 0 && succeeded;
#else
		struct utimbuf times;
		times.actime = times.modtime = aTime;
		return utime(asPath.c_str(), &times) == 0;
#endif
	}

	bool WriteText(const std::string& asPath, const std::string& asText)
	{
		return WriteBytes(asPath,
			std::vector<unsigned char>(asText.begin(), asText.end()));
	}

	bool CopyFile(const std::string& asSource, const std::string& asDestination)
	{
		FILE* source = std::fopen(asSource.c_str(), "rb");
		FILE* destination = std::fopen(asDestination.c_str(), "wb");
		if(source == NULL || destination == NULL)
		{
			if(source != NULL) std::fclose(source);
			if(destination != NULL) std::fclose(destination);
			return false;
		}
		unsigned char buffer[4096];
		bool ok = true;
		for(std::size_t read = std::fread(buffer, 1, sizeof(buffer), source);
			read != 0; read = std::fread(buffer, 1, sizeof(buffer), source))
		{
			if(std::fwrite(buffer, 1, read, destination) != read) { ok = false; break; }
		}
		if(std::ferror(source)) ok = false;
		const bool sourceClosed = std::fclose(source) == 0;
		const bool destinationClosed = std::fclose(destination) == 0;
		return sourceClosed && destinationClosed && ok;
	}

	bool CorruptByte(const std::string& asPath, long alOffset)
	{
		FILE* file = std::fopen(asPath.c_str(), "r+b");
		if(file == NULL || std::fseek(file, alOffset, SEEK_SET) != 0)
		{
			if(file != NULL) std::fclose(file);
			return false;
		}
		const int value = std::fgetc(file);
		if(value == EOF || std::fseek(file, alOffset, SEEK_SET) != 0 ||
			std::fputc(value ^ 0x40, file) == EOF)
		{
			std::fclose(file);
			return false;
		}
		return std::fclose(file) == 0;
	}

	bool RemoveTree(const std::string& asPath)
	{
		struct stat statData;
#if defined(_WIN32)
		if(stat(asPath.c_str(), &statData) != 0) return errno == ENOENT;
#else
		if(lstat(asPath.c_str(), &statData) != 0) return errno == ENOENT;
#endif
		if(!S_ISDIR(statData.st_mode)) return std::remove(asPath.c_str()) == 0;
		DIR* directory = opendir(asPath.c_str());
		if(directory == NULL) return false;
		for(struct dirent* entry = readdir(directory); entry != NULL;
			entry = readdir(directory))
		{
			const std::string name(entry->d_name);
			if(name == "." || name == "..") continue;
			if(!RemoveTree(asPath + "/" + name)) { closedir(directory); return false; }
		}
		closedir(directory);
#if defined(_WIN32)
		return _rmdir(asPath.c_str()) == 0;
#else
		return rmdir(asPath.c_str()) == 0;
#endif
	}

	bool NoStagingFolders(const std::string& asRoot)
	{
		DIR* directory = opendir(asRoot.c_str());
		if(directory == NULL) return false;
		bool clean = true;
		for(struct dirent* entry = readdir(directory); entry != NULL;
			entry = readdir(directory))
		{
			const std::string name(entry->d_name);
			if(name.find(".amnesia-import-") == 0 &&
				FileExists(asRoot + "/" + name + "/.amnesia-import-marker"))
				clean = false;
		}
		closedir(directory);
		return clean;
	}

	int Fail(const char* apMessage)
	{
		std::fprintf(stderr, "LuxCustomStoryArchiveTest: %s\n", apMessage);
		return 1;
	}
}

int main()
{
	std::string root;
	if(!MakeTestDirectory(root))
		return Fail("could not create test directory");
	const std::string installRoot = root + "/custom_stories";
	if(!MakeDirectory(installRoot))
		return Fail("could not create install root");
	const std::string manualPrefixDir =
		installRoot + "/.amnesia-import-manual-story";
	const std::string markedStaleDir =
		installRoot + "/.amnesia-import-999999-1-0";
	if(!MakeDirectory(manualPrefixDir) ||
		!MakeDirectory(markedStaleDir) ||
		!WriteText(manualPrefixDir + "/keep.txt", "user data") ||
		!WriteText(markedStaleDir + "/.amnesia-import-marker",
			"HPL2 Custom Story import staging v1\n"))
		return Fail("could not create stale-cleanup fixtures");
	const std::time_t oldTime = std::time(NULL) - 48 * 60 * 60;
	if(!SetPathTimes(manualPrefixDir, oldTime) ||
		!SetPathTimes(markedStaleDir, oldTime))
		return Fail("could not age stale-cleanup fixtures");

	const std::string config =
		"<Main Name=\"Test\" Author=\"Tests\" MapsFolder=\"maps\" "
		"StartMap=\"start.map\" StartPos=\"PlayerStartArea_1\" />\n";
	const std::string zipPath = root + "/night.zip";
	std::vector<cTestEntry> validZip;
	validZip.push_back(cTestEntry("Night Story/custom_story_settings.cfg", config, true));
	validZip.push_back(cTestEntry("Night Story/maps/start.map", "map-data", true));
	validZip.push_back(cTestEntry("README.txt", "outside wrapper"));
	if(!WriteZip(zipPath, validZip)) return Fail("could not create valid ZIP");
	cLuxCustomStoryArchiveImportResult result = LuxImportCustomStoryArchive(
		zipPath, "night.zip", installRoot);
	if(result.mResult != eLuxCustomStoryArchiveResult_Success ||
		!FileExists(installRoot + "/Night Story/maps/start.map"))
		return Fail("valid deflated ZIP did not import");
	if(!FileExists(manualPrefixDir + "/keep.txt") ||
		!DirectoryExists(manualPrefixDir) || DirectoryExists(markedStaleDir))
		return Fail("staging cleanup touched user data or kept marked debris");

	result = LuxImportCustomStoryArchive(zipPath, "night.zip", installRoot);
	if(result.mResult != eLuxCustomStoryArchiveResult_AlreadyInstalled ||
		!FileExists(installRoot + "/Night Story/maps/start.map"))
		return Fail("duplicate import was not rejected safely");

	const std::string legacyCaseConfig =
		"<Main Name=\"Legacy Case\" Author=\"Tests\" "
		"StartMap=\"start.map\" StartPos=\"PlayerStartArea_1\" />\n";
	const std::string legacyCasePath = root + "/legacy-case.zip";
	std::vector<cTestEntry> legacyCaseZip;
	legacyCaseZip.push_back(cTestEntry(
		"Legacy Case/custom_story_settings.cfg", legacyCaseConfig, true));
	legacyCaseZip.push_back(cTestEntry(
		"Legacy Case/Maps/Start.map", "legacy-map", true));
	if(!WriteZip(legacyCasePath, legacyCaseZip))
		return Fail("could not create legacy-case ZIP");
	result = LuxImportCustomStoryArchive(legacyCasePath,
		"legacy-case.zip", installRoot);
	if(result.mResult != eLuxCustomStoryArchiveResult_Success ||
		!FileExists(installRoot + "/Legacy Case/Maps/Start.map"))
		return Fail("Windows-authored map path casing was not accepted");

	std::vector<cTestEntry> rootTarEntries;
	rootTarEntries.push_back(cTestEntry("custom_story_settings.cfg", config));
	rootTarEntries.push_back(cTestEntry("maps/start.map", "tar-map"));
	const std::string tarGzPath = root + "/Root Tale.tar.gz";
	if(!WriteTarGz(tarGzPath, MakeTar(rootTarEntries)))
		return Fail("could not create TAR.GZ");
	result = LuxImportCustomStoryArchive(tarGzPath, "Root Tale.tar.gz", installRoot);
	if(result.mResult != eLuxCustomStoryArchiveResult_Success ||
		!FileExists(installRoot + "/Root Tale/maps/start.map"))
		return Fail("valid root TAR.GZ did not import");

	std::vector<cTestEntry> dotRootEntries;
	dotRootEntries.push_back(cTestEntry("./", "", false, 0040755));
	dotRootEntries.push_back(cTestEntry("./custom_story_settings.cfg", config));
	dotRootEntries.push_back(cTestEntry("./maps/start.map", "dot-root-map"));
	std::vector<char> dotRootTypes;
	dotRootTypes.push_back('5'); dotRootTypes.push_back('0');
	dotRootTypes.push_back('0');
	const std::string dotRootPath = root + "/Root Dot.tar.gz";
	if(!WriteTarGz(dotRootPath, MakeTar(dotRootEntries, dotRootTypes)))
		return Fail("could not create dot-root TAR.GZ");
	result = LuxImportCustomStoryArchive(dotRootPath,
		"Root Dot.tar.gz", installRoot);
	if(result.mResult != eLuxCustomStoryArchiveResult_Success ||
		!FileExists(installRoot + "/Root Dot/maps/start.map"))
		return Fail("common tar-czf dot-root archive did not import");

	std::atomic<bool> cancelled(true);
	result = LuxImportCustomStoryArchive(zipPath, "cancelled.zip",
		installRoot, &cancelled);
	if(result.mResult != eLuxCustomStoryArchiveResult_Cancelled)
		return Fail("pre-cancelled import did not stop");

	std::vector<cTestEntry> traversal = validZip;
	traversal.push_back(cTestEntry("../escaped.txt", "escape"));
	const std::string traversalPath = root + "/traversal.zip";
	if(!WriteZip(traversalPath, traversal)) return Fail("could not create traversal ZIP");
	result = LuxImportCustomStoryArchive(traversalPath, "traversal.zip", installRoot);
	if(result.mResult != eLuxCustomStoryArchiveResult_InvalidArchive ||
		FileExists(root + "/escaped.txt"))
		return Fail("traversal archive was not rejected");

	std::vector<cTestEntry> absolute;
	absolute.push_back(cTestEntry("/Absolute/custom_story_settings.cfg", config));
	absolute.push_back(cTestEntry("/Absolute/maps/start.map", "map"));
	const std::string absolutePath = root + "/absolute.zip";
	if(!WriteZip(absolutePath, absolute)) return Fail("could not create absolute ZIP");
	result = LuxImportCustomStoryArchive(absolutePath, "absolute.zip", installRoot);
	if(result.mResult != eLuxCustomStoryArchiveResult_InvalidArchive)
		return Fail("absolute archive path was not rejected");

	std::vector<cTestEntry> duplicateNormalized;
	duplicateNormalized.push_back(cTestEntry(
		"Duplicate/custom_story_settings.cfg", config));
	duplicateNormalized.push_back(cTestEntry("Duplicate/maps/start.map", "one"));
	duplicateNormalized.push_back(cTestEntry("Duplicate/maps/./start.map", "two"));
	const std::string duplicatePath = root + "/duplicate.zip";
	if(!WriteZip(duplicatePath, duplicateNormalized))
		return Fail("could not create duplicate-path ZIP");
	result = LuxImportCustomStoryArchive(duplicatePath, "duplicate.zip", installRoot);
	if(result.mResult != eLuxCustomStoryArchiveResult_InvalidArchive)
		return Fail("duplicate normalized paths were not rejected");

	std::string deepPath;
	for(int i = 0; i < 65; ++i) deepPath += "deep/";
	deepPath += "payload.bin";
	std::vector<cTestEntry> deeplyNested;
	deeplyNested.push_back(cTestEntry("Deep/custom_story_settings.cfg", config));
	deeplyNested.push_back(cTestEntry("Deep/maps/start.map", "map"));
	deeplyNested.push_back(cTestEntry(deepPath, "nested"));
	const std::string deeplyNestedPath = root + "/deeply-nested.zip";
	if(!WriteZip(deeplyNestedPath, deeplyNested))
		return Fail("could not create deeply nested ZIP");
	result = LuxImportCustomStoryArchive(deeplyNestedPath,
		"deeply-nested.zip", installRoot);
	if(result.mResult != eLuxCustomStoryArchiveResult_InvalidArchive)
		return Fail("excessive archive path depth was not rejected");

	std::vector<cTestEntry> fileParent;
	fileParent.push_back(cTestEntry("Parent/custom_story_settings.cfg", config));
	fileParent.push_back(cTestEntry("Parent/maps", "not-a-directory"));
	fileParent.push_back(cTestEntry("Parent/maps/start.map", "map"));
	const std::string fileParentPath = root + "/file-parent.zip";
	if(!WriteZip(fileParentPath, fileParent))
		return Fail("could not create file-parent ZIP");
	result = LuxImportCustomStoryArchive(fileParentPath,
		"file-parent.zip", installRoot);
	if(result.mResult != eLuxCustomStoryArchiveResult_InvalidArchive)
		return Fail("file-as-parent collision was not rejected");

	std::vector<cTestEntry> zipLink;
	zipLink.push_back(cTestEntry("ZipLink/custom_story_settings.cfg", config));
	zipLink.push_back(cTestEntry("ZipLink/maps/start.map", "map"));
	zipLink.push_back(cTestEntry("ZipLink/maps/shortcut", "start.map", false,
		0120777));
	const std::string zipLinkPath = root + "/zip-link.zip";
	if(!WriteZip(zipLinkPath, zipLink)) return Fail("could not create ZIP symlink");
	result = LuxImportCustomStoryArchive(zipLinkPath, "zip-link.zip", installRoot);
	if(result.mResult != eLuxCustomStoryArchiveResult_InvalidArchive)
		return Fail("ZIP Unix symlink was not rejected");

	std::vector<cTestEntry> zipDevice;
	zipDevice.push_back(cTestEntry("ZipDevice/custom_story_settings.cfg", config));
	zipDevice.push_back(cTestEntry("ZipDevice/maps/start.map", "map"));
	zipDevice.push_back(cTestEntry("ZipDevice/maps/device", "", false, 0020666));
	const std::string zipDevicePath = root + "/zip-device.zip";
	if(!WriteZip(zipDevicePath, zipDevice))
		return Fail("could not create ZIP device entry");
	result = LuxImportCustomStoryArchive(zipDevicePath,
		"zip-device.zip", installRoot);
	if(result.mResult != eLuxCustomStoryArchiveResult_InvalidArchive)
		return Fail("ZIP Unix special file was not rejected");

	const std::string corruptPath = root + "/corrupt.zip";
	if(!WriteZip(corruptPath, std::vector<cTestEntry>{
		cTestEntry("Corrupt/custom_story_settings.cfg", config),
		cTestEntry("Corrupt/maps/start.map", "map") }))
		return Fail("could not create corrupt-source ZIP");
	const long firstDataOffset = 30L +
		static_cast<long>(std::strlen("Corrupt/custom_story_settings.cfg"));
	if(!CorruptByte(corruptPath, firstDataOffset))
		return Fail("could not corrupt ZIP payload");
	result = LuxImportCustomStoryArchive(corruptPath, "corrupt.zip", installRoot);
	if(result.mResult != eLuxCustomStoryArchiveResult_InvalidArchive)
		return Fail("corrupt ZIP CRC was not rejected");

	const std::string truncatedPath = root + "/truncated.zip";
	if(!CopyFile(zipPath, truncatedPath)) return Fail("could not copy truncated ZIP");
	struct stat truncatedStat;
	if(stat(truncatedPath.c_str(), &truncatedStat) != 0 ||
		!TruncateFile(truncatedPath,
			static_cast<long long>(truncatedStat.st_size) - 10))
		return Fail("could not truncate ZIP");
	result = LuxImportCustomStoryArchive(truncatedPath,
		"truncated.zip", installRoot);
	if(result.mResult != eLuxCustomStoryArchiveResult_InvalidArchive)
		return Fail("truncated ZIP was not rejected");

	std::vector<cTestEntry> ambiguous;
	ambiguous.push_back(cTestEntry("One/custom_story_settings.cfg", config));
	ambiguous.push_back(cTestEntry("One/maps/start.map", "one"));
	ambiguous.push_back(cTestEntry("Two/custom_story_settings.cfg", config));
	ambiguous.push_back(cTestEntry("Two/maps/start.map", "two"));
	const std::string ambiguousPath = root + "/ambiguous.zip";
	if(!WriteZip(ambiguousPath, ambiguous)) return Fail("could not create ambiguous ZIP");
	result = LuxImportCustomStoryArchive(ambiguousPath, "ambiguous.zip", installRoot);
	if(result.mResult != eLuxCustomStoryArchiveResult_InvalidStory)
		return Fail("multi-story archive was not rejected");

	std::vector<cTestEntry> missingMap;
	missingMap.push_back(cTestEntry("Broken/custom_story_settings.cfg", config));
	const std::string missingMapPath = root + "/missing-map.tar";
	if(!WriteBytes(missingMapPath, MakeTar(missingMap)))
		return Fail("could not create missing-map TAR");
	result = LuxImportCustomStoryArchive(missingMapPath, "missing-map.tar", installRoot);
	if(result.mResult != eLuxCustomStoryArchiveResult_InvalidStory ||
		!NoStagingFolders(installRoot))
		return Fail("missing start map was not rejected and cleaned up");

	std::vector<cTestEntry> linked;
	linked.push_back(cTestEntry("Linked/custom_story_settings.cfg", config));
	linked.push_back(cTestEntry("Linked/maps/start.map", "map"));
	linked.push_back(cTestEntry("Linked/maps/shortcut", ""));
	std::vector<char> linkedTypes;
	linkedTypes.push_back('0'); linkedTypes.push_back('0'); linkedTypes.push_back('2');
	const std::string linkedPath = root + "/linked.tar";
	if(!WriteBytes(linkedPath, MakeTar(linked, linkedTypes)))
		return Fail("could not create linked TAR");
	result = LuxImportCustomStoryArchive(linkedPath, "linked.tar", installRoot);
	if(result.mResult != eLuxCustomStoryArchiveResult_InvalidArchive)
		return Fail("linked archive was not rejected");

	std::vector<cTestEntry> hiddenRoot;
	hiddenRoot.push_back(cTestEntry("custom_story_settings.cfg", config));
	hiddenRoot.push_back(cTestEntry("maps/start.map", "hidden-root-map"));
	const std::string hiddenRootPath = root + "/hidden-root.zip";
	if(!WriteZip(hiddenRootPath, hiddenRoot))
		return Fail("could not create hidden-name ZIP");
	result = LuxImportCustomStoryArchive(hiddenRootPath,
		".amnesia-import-forged.zip", installRoot);
	if(result.mResult != eLuxCustomStoryArchiveResult_Success ||
		!FileExists(installRoot +
			"/Story_.amnesia-import-forged/maps/start.map"))
		return Fail("staging-prefix archive name was not sanitized");

	const std::string spoofConfig =
		"<!-- <Main StartMap=\"start.map\" /> -->\n<NotMain />\n";
	std::vector<cTestEntry> spoofed;
	spoofed.push_back(cTestEntry("Spoof/custom_story_settings.cfg", spoofConfig));
	spoofed.push_back(cTestEntry("Spoof/maps/start.map", "spoof"));
	const std::string spoofPath = root + "/spoof.zip";
	if(!WriteZip(spoofPath, spoofed)) return Fail("could not create spoofed cfg ZIP");
	result = LuxImportCustomStoryArchive(spoofPath, "spoof.zip", installRoot);
	if(result.mResult != eLuxCustomStoryArchiveResult_InvalidStory)
		return Fail("Main element inside an XML comment was accepted");

	const std::string malformedConfig =
		"<Main StartMap=\"start.map\" MapsFolder=\"maps\"\n";
	std::vector<cTestEntry> malformed;
	malformed.push_back(cTestEntry("Malformed/custom_story_settings.cfg",
		malformedConfig));
	malformed.push_back(cTestEntry("Malformed/maps/start.map", "malformed"));
	const std::string malformedPath = root + "/malformed.tar";
	if(!WriteBytes(malformedPath, MakeTar(malformed)))
		return Fail("could not create malformed cfg TAR");
	result = LuxImportCustomStoryArchive(malformedPath, "malformed.tar", installRoot);
	if(result.mResult != eLuxCustomStoryArchiveResult_InvalidStory)
		return Fail("malformed custom-story XML was accepted");

	if(!NoStagingFolders(installRoot)) return Fail("staging folders were left behind");
	if(!RemoveTree(root)) return Fail("could not clean test directory");
	return 0;
}
