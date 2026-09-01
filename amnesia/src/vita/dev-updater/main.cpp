/*
 * Amnesia Vita developer updater
 *
 * The PromoterUtil setup follows the established VitaShell installation
 * sequence. VitaShell is Copyright (C) TheFloW and contributors, GPL-3.0-or-
 * later. This file is part of the GPL-compatible HPL2/Amnesia port.
 *
 * The updater deliberately runs as a different title from AMNE00001. It never
 * writes ux0:app directly: it extracts a narrowly supported USTAR package into
 * private staging, validates it, and asks the system promoter to install it.
 */

#include <psp2/appmgr.h>
#include <psp2/ctrl.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/promoterutil.h>
#include <psp2/sysmodule.h>

#include "debugScreen.h"

#include <algorithm>
#include <cctype>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>
#include <set>
#include <string>
#include <vector>

namespace {

// SceIofilemgr device paths use the Vita form "ux0:data/...".  A slash
// immediately after the colon is accepted by some host-side/emulator paths,
// but real hardware rejects it with SCE_ERROR_ERRNO_EINVAL (0x80010016).
const char* const kDevlinkRoot = "ux0:data/Amnesia/devlink";
const char* const kReadyArchive =
	"ux0:data/Amnesia/devlink/update.tar.ready";
const char* const kLogPath = "ux0:data/Amnesia/devlink/updater.log";
const char* const kOldLogPath = "ux0:data/Amnesia/devlink/updater.log.1";
const char* const kGameTitleId = "AMNE00001";
const char* const kGameLaunchUri = "psgm:play?titleid=AMNE00001";
const int kGameLaunchUriFlags = 0xFFFFF;
const char* const kUpdaterBuild = "1.5-uri-return";

const std::uint64_t kMaxArchiveBytes = 64ULL * 1024ULL * 1024ULL;
const std::uint64_t kMaxExpandedBytes = 96ULL * 1024ULL * 1024ULL;
const std::uint64_t kMaxSingleFileBytes = 64ULL * 1024ULL * 1024ULL;
const std::uint64_t kMaxSfoBytes = 128ULL * 1024ULL;
const std::uint64_t kMaxHeadBytes = 256ULL * 1024ULL;
const std::size_t kTarBlockSize = 512;
const std::size_t kMaxEntries = 1024;
const std::size_t kMaxPathBytes = 220;
const std::size_t kMaxPathDepth = 20;
const std::uint64_t kMaxLogBytes = 1024ULL * 1024ULL;

SceUID gLogFd = -1;

bool WriteAll(SceUID fd, const void* source, std::size_t bytes) {
	const unsigned char* data = static_cast<const unsigned char*>(source);
	while(bytes != 0) {
		const SceSize request = static_cast<SceSize>(
			std::min<std::size_t>(bytes, 64U * 1024U));
		const SceSSize written = sceIoWrite(fd, data, request);
		if(written <= 0)
			return false;
		data += static_cast<std::size_t>(written);
		bytes -= static_cast<std::size_t>(written);
	}
	return true;
}

bool ReadAll(SceUID fd, void* destination, std::size_t bytes) {
	unsigned char* data = static_cast<unsigned char*>(destination);
	while(bytes != 0) {
		const SceSize request = static_cast<SceSize>(
			std::min<std::size_t>(bytes, 64U * 1024U));
		const SceSSize got = sceIoRead(fd, data, request);
		if(got <= 0)
			return false;
		data += static_cast<std::size_t>(got);
		bytes -= static_cast<std::size_t>(got);
	}
	return true;
}

void Log(const char* format, ...) {
	char text[1024];
	va_list args;
	va_start(args, format);
	const int length = vsnprintf(text, sizeof(text), format, args);
	va_end(args);

	if(length <= 0)
		return;
	const std::size_t writeLength = std::min<std::size_t>(
		static_cast<std::size_t>(length), sizeof(text) - 1);
	sceClibPrintf("%.*s", static_cast<int>(writeLength), text);
	if(gLogFd >= 0) {
		WriteAll(gLogFd, text, writeLength);
	}
}

void FlushLog() {
	if(gLogFd >= 0)
		(void)sceIoSyncByFd(gLogFd, 0);
}

void CloseLog() {
	if(gLogFd < 0)
		return;
	FlushLog();
	(void)sceIoClose(gLogFd);
	gLogFd = -1;
}

bool ReopenLog() {
	if(gLogFd >= 0)
		return true;
	gLogFd = sceIoOpen(kLogPath,
		SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0777);
	return gLogFd >= 0;
}

bool EnsureKnownDirectory(const char* path) {
	SceIoStat stat;
	std::memset(&stat, 0, sizeof(stat));
	if(sceIoGetstat(path, &stat) >= 0)
		return SCE_S_ISDIR(stat.st_mode);
	if(sceIoMkdir(path, 0777) >= 0)
		return true;
	std::memset(&stat, 0, sizeof(stat));
	return sceIoGetstat(path, &stat) >= 0 && SCE_S_ISDIR(stat.st_mode);
}

bool PrepareRootAndLog() {
	const char* const directories[] = {
		"ux0:data", "ux0:data/Amnesia", kDevlinkRoot
	};
	for(std::size_t i = 0; i < sizeof(directories) / sizeof(directories[0]); ++i) {
		if(!EnsureKnownDirectory(directories[i]))
			return false;
	}

	SceIoStat stat;
	std::memset(&stat, 0, sizeof(stat));
	if(sceIoGetstat(kLogPath, &stat) >= 0 &&
		SCE_S_ISREG(stat.st_mode) &&
		static_cast<std::uint64_t>(stat.st_size) > kMaxLogBytes) {
		sceIoRemove(kOldLogPath);
		sceIoRename(kLogPath, kOldLogPath);
	}
	gLogFd = sceIoOpen(kLogPath,
		SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0777);
	if(gLogFd < 0) {
		psvDebugScreenPrintf(
			"Warning: updater diagnostics log is unavailable (0x%08x).\n",
			static_cast<unsigned int>(gLogFd));
		gLogFd = -1;
	}
	return true;
}

bool IsZeroBlock(const unsigned char* block) {
	for(std::size_t i = 0; i < kTarBlockSize; ++i) {
		if(block[i] != 0)
			return false;
	}
	return true;
}

bool ParseOctal(const unsigned char* field, std::size_t length,
	std::uint64_t& value) {
	value = 0;
	if(length == 0 || (field[0] & 0x80U) != 0)
		return false; // USTAR only: reject GNU base-256 numbers.

	std::size_t i = 0;
	while(i < length && field[i] == ' ')
		++i;
	bool sawDigit = false;
	for(; i < length; ++i) {
		const unsigned char ch = field[i];
		if(ch == 0 || ch == ' ')
			break;
		if(ch < '0' || ch > '7')
			return false;
		sawDigit = true;
		if(value > (UINT64_MAX - static_cast<std::uint64_t>(ch - '0')) / 8U)
			return false;
		value = value * 8U + static_cast<std::uint64_t>(ch - '0');
	}
	for(; i < length; ++i) {
		if(field[i] != 0 && field[i] != ' ')
			return false;
	}
	if(!sawDigit)
		value = 0;
	return true;
}

bool ValidateTarChecksum(const unsigned char* header) {
	std::uint64_t stored = 0;
	if(!ParseOctal(header + 148, 8, stored))
		return false;
	std::uint64_t calculated = 0;
	for(std::size_t i = 0; i < kTarBlockSize; ++i) {
		calculated += (i >= 148 && i < 156) ?
			static_cast<unsigned char>(' ') : header[i];
	}
	return stored == calculated;
}

bool ReadStringField(const unsigned char* field, std::size_t width,
	std::string& output) {
	std::size_t length = 0;
	while(length < width && field[length] != 0)
		++length;
	if(length < width) {
		for(std::size_t i = length; i < width; ++i) {
			if(field[i] != 0)
				return false;
		}
	}
	output.assign(reinterpret_cast<const char*>(field), length);
	return true;
}

bool NormalizeTarPath(const unsigned char* header, bool directory,
	std::string& relative, std::string& canonical, std::string& error) {
	std::string name;
	std::string prefix;
	if(!ReadStringField(header, 100, name) ||
		!ReadStringField(header + 345, 155, prefix)) {
		error = "USTAR path fields contain hidden bytes";
		return false;
	}
	if(name.empty()) {
		error = "USTAR entry has an empty path";
		return false;
	}
	relative = prefix.empty() ? name : prefix + "/" + name;
	if(directory && !relative.empty() && relative[relative.size() - 1] == '/')
		relative.erase(relative.size() - 1);
	if(relative.empty() || relative.size() > kMaxPathBytes ||
		relative[0] == '/') {
		error = "USTAR path is absolute, empty, or too long";
		return false;
	}

	std::size_t depth = 0;
	std::size_t componentStart = 0;
	for(std::size_t i = 0; i <= relative.size(); ++i) {
		if(i < relative.size()) {
			const unsigned char ch =
				static_cast<unsigned char>(relative[i]);
			if(ch == '\\' || ch == ':' || ch < 0x20 || ch > 0x7e) {
				error = "USTAR path contains an unsafe character";
				return false;
			}
		}
		if(i == relative.size() || relative[i] == '/') {
			const std::size_t componentLength = i - componentStart;
			if(componentLength == 0 ||
				(componentLength == 1 && relative[componentStart] == '.') ||
				(componentLength == 2 && relative[componentStart] == '.' &&
					relative[componentStart + 1] == '.')) {
				error = "USTAR path contains an empty, dot, or parent component";
				return false;
			}
			++depth;
			if(depth > kMaxPathDepth) {
				error = "USTAR path is nested too deeply";
				return false;
			}
			componentStart = i + 1;
		}
	}

	canonical = relative;
	std::transform(canonical.begin(), canonical.end(), canonical.begin(),
		[](char ch) {
			return static_cast<char>(std::tolower(
				static_cast<unsigned char>(ch)));
		});
	return true;
}

struct ExtractedTree {
	std::string root;
	std::vector<std::string> files;
	std::vector<std::string> directories;

	void Cleanup() const {
		for(std::vector<std::string>::const_reverse_iterator it = files.rbegin();
			it != files.rend(); ++it)
			sceIoRemove(it->c_str());
		for(std::vector<std::string>::const_reverse_iterator it =
			directories.rbegin(); it != directories.rend(); ++it)
			sceIoRmdir(it->c_str());
	}
};

bool MakeFreshStagingRoot(ExtractedTree& tree, std::string& error) {
	const std::uint64_t now = sceKernelGetProcessTimeWide();
	int lastResult = -1;
	for(unsigned int attempt = 0; attempt != 32; ++attempt) {
		char path[192];
		snprintf(path, sizeof(path), "%s/install-%08x%08x-%02u.tmp",
			kDevlinkRoot, static_cast<unsigned int>(now >> 32),
			static_cast<unsigned int>(now), attempt);
		lastResult = sceIoMkdir(path, 0777);
		if(lastResult >= 0) {
			tree.root = path;
			tree.directories.push_back(tree.root);
			return true;
		}
	}
	char message[128];
	snprintf(message, sizeof(message),
		"Could not create a fresh staging directory (0x%08x)",
		static_cast<unsigned int>(lastResult));
	error = message;
	return false;
}

bool EnsureExtractedDirectory(const std::string& path,
	ExtractedTree& tree, std::string& error) {
	SceIoStat stat;
	std::memset(&stat, 0, sizeof(stat));
	if(sceIoGetstat(path.c_str(), &stat) >= 0) {
		if(!SCE_S_ISDIR(stat.st_mode)) {
			error = "An extracted path collides with a non-directory";
			return false;
		}
		return true;
	}
	const int result = sceIoMkdir(path.c_str(), 0777);
	if(result < 0) {
		error = "Could not create an extracted directory";
		return false;
	}
	tree.directories.push_back(path);
	return true;
}

bool EnsureParents(const std::string& relative, ExtractedTree& tree,
	std::string& error) {
	std::size_t slash = 0;
	while((slash = relative.find('/', slash)) != std::string::npos) {
		const std::string parent = tree.root + "/" + relative.substr(0, slash);
		if(!EnsureExtractedDirectory(parent, tree, error))
			return false;
		++slash;
	}
	return true;
}

bool ConsumeZeroPadding(SceUID archive, std::uint64_t bytes,
	std::uint64_t& position, std::string& error) {
	unsigned char buffer[512];
	while(bytes != 0) {
		const std::size_t amount = static_cast<std::size_t>(
			std::min<std::uint64_t>(bytes, sizeof(buffer)));
		if(!ReadAll(archive, buffer, amount)) {
			error = "USTAR archive ended in entry padding";
			return false;
		}
		for(std::size_t i = 0; i < amount; ++i) {
			if(buffer[i] != 0) {
				error = "USTAR entry padding is not zeroed";
				return false;
			}
		}
		bytes -= amount;
		position += amount;
	}
	return true;
}

bool ExtractRegularFile(SceUID archive, std::uint64_t size,
	const std::string& path, ExtractedTree& tree,
	std::uint64_t& position, std::string& error) {
	SceUID output = sceIoOpen(path.c_str(),
		SCE_O_WRONLY | SCE_O_CREAT | SCE_O_EXCL, 0777);
	if(output < 0) {
		error = "Could not exclusively create an extracted file";
		return false;
	}
	tree.files.push_back(path);

	unsigned char buffer[32 * 1024];
	std::uint64_t remaining = size;
	bool success = true;
	while(remaining != 0) {
		const std::size_t amount = static_cast<std::size_t>(
			std::min<std::uint64_t>(remaining, sizeof(buffer)));
		if(!ReadAll(archive, buffer, amount) ||
			!WriteAll(output, buffer, amount)) {
			success = false;
			error = "Could not copy an extracted file completely";
			break;
		}
		remaining -= amount;
		position += amount;
	}
	if(sceIoClose(output) < 0 && success) {
		success = false;
		error = "Could not close an extracted file";
	}
	return success;
}

bool ExtractUstar(const char* archivePath, ExtractedTree& tree,
	std::string& error) {
	SceIoStat before;
	std::memset(&before, 0, sizeof(before));
	if(sceIoGetstat(archivePath, &before) < 0 ||
		!SCE_S_ISREG(before.st_mode)) {
		error = "The ready update archive is missing or not a regular file";
		return false;
	}
	const std::uint64_t archiveSize =
		static_cast<std::uint64_t>(before.st_size);
	Log("Ready archive: %llu bytes\n",
		static_cast<unsigned long long>(archiveSize));
	if(archiveSize < 2U * kTarBlockSize ||
		archiveSize > kMaxArchiveBytes ||
		archiveSize % kTarBlockSize != 0) {
		error = "The ready update archive has an invalid size";
		return false;
	}

	SceUID archive = sceIoOpen(archivePath, SCE_O_RDONLY, 0);
	if(archive < 0) {
		error = "Could not open the ready update archive";
		return false;
	}
	SceIoStat opened;
	std::memset(&opened, 0, sizeof(opened));
	if(sceIoGetstatByFd(archive, &opened) < 0 ||
		!SCE_S_ISREG(opened.st_mode) || opened.st_size != before.st_size) {
		sceIoClose(archive);
		error = "The ready update archive changed before opening";
		return false;
	}

	std::set<std::string> paths;
	std::uint64_t position = 0;
	std::uint64_t expanded = 0;
	std::size_t entries = 0;
	unsigned int zeroBlocks = 0;
	bool success = true;
	unsigned char header[kTarBlockSize];

	while(position < archiveSize) {
		if(archiveSize - position < kTarBlockSize ||
			!ReadAll(archive, header, sizeof(header))) {
			error = "USTAR archive ended inside a header";
			success = false;
			break;
		}
		position += kTarBlockSize;

		if(IsZeroBlock(header)) {
			++zeroBlocks;
			if(zeroBlocks >= 2)
				break;
			continue;
		}
		if(zeroBlocks != 0) {
			error = "USTAR archive has data after its first end block";
			success = false;
			break;
		}
		if(++entries > kMaxEntries) {
			error = "USTAR archive contains too many entries";
			success = false;
			break;
		}
		if(std::memcmp(header + 257, "ustar\0", 6) != 0 ||
			std::memcmp(header + 263, "00", 2) != 0) {
			error = "Archive entry is not POSIX USTAR";
			success = false;
			break;
		}
		if(!ValidateTarChecksum(header)) {
			error = "USTAR header checksum does not match";
			success = false;
			break;
		}

		const char type = static_cast<char>(header[156]);
		const bool directory = type == '5';
		if(type != 0 && type != '0' && !directory) {
			error = "USTAR contains a link or unsupported special entry";
			success = false;
			break;
		}
		std::uint64_t fileSize = 0;
		if(!ParseOctal(header + 124, 12, fileSize) ||
			(directory && fileSize != 0)) {
			error = "USTAR entry has an invalid size";
			success = false;
			break;
		}
		if(fileSize > kMaxSingleFileBytes ||
			expanded > kMaxExpandedBytes - fileSize) {
			error = "USTAR expanded data exceeds the updater limit";
			success = false;
			break;
		}
		const std::uint64_t padded =
			(fileSize + kTarBlockSize - 1) & ~(kTarBlockSize - 1);
		if(padded < fileSize || padded > archiveSize - position) {
			error = "USTAR entry extends beyond the archive";
			success = false;
			break;
		}

		std::string relative;
		std::string canonical;
		if(!NormalizeTarPath(header, directory, relative, canonical, error)) {
			success = false;
			break;
		}
		if(!paths.insert(canonical).second) {
			error = "USTAR contains a duplicate or case-colliding path";
			success = false;
			break;
		}
		Log("USTAR entry %u: %s, %llu bytes, %s\n",
			static_cast<unsigned int>(entries), relative.c_str(),
			static_cast<unsigned long long>(fileSize),
			directory ? "directory" : "regular file");
		if(!EnsureParents(relative, tree, error)) {
			success = false;
			break;
		}
		const std::string outputPath = tree.root + "/" + relative;
		if(directory) {
			if(!EnsureExtractedDirectory(outputPath, tree, error)) {
				success = false;
				break;
			}
		} else if(!ExtractRegularFile(archive, fileSize, outputPath,
			tree, position, error)) {
			success = false;
			break;
		}
		expanded += fileSize;
		const std::uint64_t padding = padded - fileSize;
		if(!ConsumeZeroPadding(archive, padding, position, error)) {
			success = false;
			break;
		}
	}

	if(success && zeroBlocks < 2) {
		error = "USTAR archive is missing its two end blocks";
		success = false;
	}
	if(success && !ConsumeZeroPadding(archive, archiveSize - position,
		position, error))
		success = false;

	SceIoStat after;
	std::memset(&after, 0, sizeof(after));
	if(success && (sceIoGetstatByFd(archive, &after) < 0 ||
		after.st_size != opened.st_size)) {
		error = "The ready update archive changed during extraction";
		success = false;
	}
	if(sceIoClose(archive) < 0 && success) {
		error = "Could not close the ready update archive";
		success = false;
	}
	Log("USTAR scan: entries=%u expanded=%llu bytes result=%s\n",
		static_cast<unsigned int>(entries),
		static_cast<unsigned long long>(expanded), success ? "ok" : "failed");
	return success;
}

std::uint16_t ReadLe16(const unsigned char* data) {
	return static_cast<std::uint16_t>(data[0]) |
		(static_cast<std::uint16_t>(data[1]) << 8);
}

std::uint32_t ReadLe32(const unsigned char* data) {
	return static_cast<std::uint32_t>(data[0]) |
		(static_cast<std::uint32_t>(data[1]) << 8) |
		(static_cast<std::uint32_t>(data[2]) << 16) |
		(static_cast<std::uint32_t>(data[3]) << 24);
}

bool CheckedRange(std::uint64_t offset, std::uint64_t length,
	std::uint64_t limit) {
	return offset <= limit && length <= limit - offset;
}

bool ValidateSfoTitleId(const std::string& path, std::string& error) {
	SceIoStat stat;
	std::memset(&stat, 0, sizeof(stat));
	if(sceIoGetstat(path.c_str(), &stat) < 0 ||
		!SCE_S_ISREG(stat.st_mode) || stat.st_size < 20 ||
		static_cast<std::uint64_t>(stat.st_size) > kMaxSfoBytes) {
		error = "sce_sys/param.sfo is missing or invalid";
		return false;
	}
	std::vector<unsigned char> data(static_cast<std::size_t>(stat.st_size));
	SceUID file = sceIoOpen(path.c_str(), SCE_O_RDONLY, 0);
	if(file < 0 || !ReadAll(file, data.data(), data.size())) {
		if(file >= 0)
			sceIoClose(file);
		error = "Could not read sce_sys/param.sfo";
		return false;
	}
	sceIoClose(file);

	if(ReadLe32(data.data()) != 0x46535000U) {
		error = "sce_sys/param.sfo has the wrong magic";
		return false;
	}
	const std::uint32_t keyOffset = ReadLe32(data.data() + 8);
	const std::uint32_t dataOffset = ReadLe32(data.data() + 12);
	const std::uint32_t entryCount = ReadLe32(data.data() + 16);
	const std::uint64_t tableBytes = static_cast<std::uint64_t>(entryCount) * 16U;
	if(entryCount == 0 || entryCount > 256 ||
		!CheckedRange(20, tableBytes, data.size()) ||
		keyOffset < 20U + tableBytes || keyOffset > dataOffset ||
		dataOffset > data.size()) {
		error = "sce_sys/param.sfo tables are out of bounds";
		return false;
	}

	unsigned int matches = 0;
	for(std::uint32_t i = 0; i < entryCount; ++i) {
		const unsigned char* entry = data.data() + 20U + i * 16U;
		const std::uint16_t keyRelative = ReadLe16(entry);
		const std::uint16_t valueFormat = ReadLe16(entry + 2);
		const std::uint32_t valueLength = ReadLe32(entry + 4);
		const std::uint32_t valueMaximum = ReadLe32(entry + 8);
		const std::uint32_t valueRelative = ReadLe32(entry + 12);
		const std::uint64_t key =
			static_cast<std::uint64_t>(keyOffset) + keyRelative;
		if(key >= dataOffset) {
			error = "sce_sys/param.sfo key is out of bounds";
			return false;
		}
		std::uint64_t keyEnd = key;
		while(keyEnd < dataOffset && data[static_cast<std::size_t>(keyEnd)] != 0)
			++keyEnd;
		if(keyEnd == dataOffset) {
			error = "sce_sys/param.sfo key is unterminated";
			return false;
		}
		const std::string keyName(reinterpret_cast<const char*>(
			data.data() + static_cast<std::size_t>(key)),
			static_cast<std::size_t>(keyEnd - key));
		if(valueLength > valueMaximum ||
			!CheckedRange(static_cast<std::uint64_t>(dataOffset) + valueRelative,
				valueLength, data.size())) {
			error = "sce_sys/param.sfo value is out of bounds";
			return false;
		}
		if(keyName != "TITLE_ID")
			continue;
		++matches;
		if(valueFormat != 0x0204U) {
			error = "Update TITLE_ID is not an SFO string";
			return false;
		}
		const unsigned char* value = data.data() + dataOffset + valueRelative;
		const std::size_t expectedLength = std::strlen(kGameTitleId);
		if(valueLength < expectedLength + 1 ||
			std::memcmp(value, kGameTitleId, expectedLength) != 0 ||
			value[expectedLength] != 0) {
			error = "Update TITLE_ID is not AMNE00001";
			return false;
		}
		for(std::uint32_t j = static_cast<std::uint32_t>(expectedLength + 1);
			j < valueLength; ++j) {
			if(value[j] != 0) {
				error = "Update TITLE_ID contains trailing data";
				return false;
			}
		}
	}
	if(matches != 1) {
		error = "Update SFO must contain exactly one TITLE_ID";
		return false;
	}
	return true;
}

bool ValidateRequiredFile(const std::string& path, std::uint64_t maximum,
	const char* description, std::string& error) {
	SceIoStat stat;
	std::memset(&stat, 0, sizeof(stat));
	if(sceIoGetstat(path.c_str(), &stat) < 0 ||
		!SCE_S_ISREG(stat.st_mode) || stat.st_size <= 0 ||
		static_cast<std::uint64_t>(stat.st_size) > maximum) {
		error = std::string(description) + " is missing or invalid";
		return false;
	}
	return true;
}

int LoadPaf() {
	static std::uint32_t arguments[] = {
		0x180000U, 0xffffffffU, 0xffffffffU, 1U, 0xffffffffU, 0xffffffffU
	};
	int result = -1;
	std::uint32_t optionWords[4];
	optionWords[0] = sizeof(optionWords);
	optionWords[1] = reinterpret_cast<std::uint32_t>(&result);
	optionWords[2] = 0xffffffffU;
	optionWords[3] = 0xffffffffU;
	return sceSysmoduleLoadModuleInternalWithArg(
		SCE_SYSMODULE_INTERNAL_PAF, sizeof(arguments), arguments,
		reinterpret_cast<const SceSysmoduleOpt*>(optionWords));
}

int UnloadPaf() {
	// The firmware reads the complete 16-byte option object.  Passing a lone
	// 32-bit zero (as some older homebrew examples do) lets it interpret nearby
	// stack data as a result pointer on real hardware.
	SceSysmoduleOpt option;
	std::memset(&option, 0, sizeof(option));
	return sceSysmoduleUnloadModuleInternalWithArg(
		SCE_SYSMODULE_INTERNAL_PAF, 0, NULL,
		&option);
}

bool PromotePackage(const std::string& path, std::string& error) {
	bool pafLoaded = false;
	bool promoterLoaded = false;
	bool promoterInitialized = false;
	int result = LoadPaf();
	Log("Load PAF: 0x%08x\n", static_cast<unsigned int>(result));
	if(result < 0) {
		error = "Could not load the PAF system module";
		return false;
	}
	pafLoaded = true;

	result = sceSysmoduleLoadModuleInternal(
		SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
	Log("Load PromoterUtil: 0x%08x\n", static_cast<unsigned int>(result));
	if(result >= 0) {
		promoterLoaded = true;
		result = scePromoterUtilityInit();
		Log("PromoterUtil init: 0x%08x\n", static_cast<unsigned int>(result));
	}
	if(result >= 0) {
		promoterInitialized = true;
		result = scePromoterUtilityPromotePkgWithRif(path.c_str(), 1);
		Log("Promote AMNE00001: 0x%08x\n", static_cast<unsigned int>(result));
	}

	if(promoterInitialized) {
		const int exitResult = scePromoterUtilityExit();
		Log("PromoterUtil exit: 0x%08x\n",
			static_cast<unsigned int>(exitResult));
		if(exitResult < 0)
			Log("Warning: PromoterUtil teardown failed after operation "
				"result 0x%08x.\n", static_cast<unsigned int>(result));
	}
	if(promoterLoaded) {
		const int unloadResult = sceSysmoduleUnloadModuleInternal(
			SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
		Log("Unload PromoterUtil: 0x%08x\n",
			static_cast<unsigned int>(unloadResult));
		if(unloadResult < 0)
			Log("Warning: PromoterUtil module remained loaded after operation "
				"result 0x%08x.\n", static_cast<unsigned int>(result));
	}
	if(pafLoaded) {
		const int unloadResult = UnloadPaf();
		Log("Unload PAF: 0x%08x\n", static_cast<unsigned int>(unloadResult));
		if(unloadResult < 0)
			Log("Warning: PAF module remained loaded after operation result "
				"0x%08x.\n", static_cast<unsigned int>(result));
	}
	if(result < 0) {
		error = "System package promotion failed";
		return false;
	}
	return true;
}

int LaunchGame() {
	// Preserve the updater-to-game URI return used by 1.4 and proven on real
	// hardware. This does not remove the SceShell confirmation required for the
	// separate game-to-updater cross-title request.
	Log("Requesting AMNE00001 launch handoff\n");
	CloseLog();

	int uriResult = -1;
	for(unsigned int attempt = 0; attempt != 16; ++attempt) {
		uriResult = sceAppMgrLaunchAppByUri(
			kGameLaunchUriFlags, kGameLaunchUri);
		if(uriResult >= 0)
			return uriResult;
		const std::uint32_t error = static_cast<std::uint32_t>(uriResult);
		if(error != static_cast<std::uint32_t>(SCE_APPMGR_ERROR_BUSY) &&
			error != static_cast<std::uint32_t>(SCE_APPMGR_ERROR_STATE))
			break;
		if(attempt + 1u != 16u)
			sceKernelDelayThread(100 * 1000);
	}

	if(ReopenLog()) {
		Log("Launch AMNE00001 failed: uri=0x%08x\n",
			static_cast<unsigned int>(uriResult));
		FlushLog();
	}
	return uriResult;
}

bool RunUpdate(std::string& error) {
	ExtractedTree tree;
	if(!MakeFreshStagingRoot(tree, error))
		return false;
	Log("Staging root: %s\n", tree.root.c_str());
	psvDebugScreenPrintf("Extracting and checking update...\n");

	if(!ExtractUstar(kReadyArchive, tree, error)) {
		tree.Cleanup();
		return false;
	}
	if(!ValidateSfoTitleId(tree.root + "/sce_sys/param.sfo", error) ||
		!ValidateRequiredFile(tree.root + "/eboot.bin",
			kMaxSingleFileBytes, "eboot.bin", error) ||
		!ValidateRequiredFile(tree.root + "/sce_sys/package/head.bin",
			kMaxHeadBytes, "sce_sys/package/head.bin", error)) {
		tree.Cleanup();
		return false;
	}
	Log("Validated TITLE_ID and required package files\n");
	psvDebugScreenPrintf("Installing update...\n");

	if(sceIoSync("ux0:", 0) < 0) {
		error = "Could not synchronize staged package data";
		tree.Cleanup();
		return false;
	}
	if(!PromotePackage(tree.root, error)) {
		tree.Cleanup();
		return false;
	}

	// PromoterUtil normally consumes the package directory. Cleanup is safe if
	// it leaves the staging tree behind. The ready tar is removed only after a
	// confirmed successful promotion; every failure path preserves it.
	tree.Cleanup();
	const int removeResult = sceIoRemove(kReadyArchive);
	Log("Remove installed ready archive: 0x%08x\n",
		static_cast<unsigned int>(removeResult));
	return true;
}

void WaitAfterFailure(const std::string& error, bool readyArchivePreserved) {
	psvDebugScreenPrintf("\n\x1b[31;1mUpdate failed\x1b[0m\n%s\n\n", error.c_str());
	if(readyArchivePreserved)
		psvDebugScreenPrintf("The ready archive was kept for retry.\n");
	else
		psvDebugScreenPrintf("The update is installed; only relaunching failed.\n");
	psvDebugScreenPrintf("See ux0:data/Amnesia/devlink/updater.log\n\n");
	psvDebugScreenPrintf("Press X to launch the installed game.\n");
	psvDebugScreenPrintf("Press O or START to exit.\n");

	SceCtrlData previous;
	std::memset(&previous, 0, sizeof(previous));
	for(;;) {
		SceCtrlData pad;
		std::memset(&pad, 0, sizeof(pad));
		if(sceCtrlPeekBufferPositive(0, &pad, 1) > 0) {
			const unsigned int pressed = pad.buttons & ~previous.buttons;
			if((pressed & SCE_CTRL_CROSS) != 0) {
				if(LaunchGame() >= 0) {
					sceKernelExitProcess(0);
					return;
				}
				psvDebugScreenPrintf("\nCould not launch AMNE00001.\n");
			}
			if((pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_START)) != 0)
				return;
			previous = pad;
		}
		sceKernelDelayThread(50 * 1000);
	}
}

} // namespace

int main() {
	psvDebugScreenInit();
	psvDebugScreenPrintf("\x1b[36;1mAmnesia Vita Dev Updater %s\x1b[0m\n\n",
		kUpdaterBuild);
	sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG_WIDE);

	if(!PrepareRootAndLog()) {
		const std::string error = "Could not access the updater data directory";
		WaitAfterFailure(error, true);
		sceKernelExitProcess(1);
		return 1;
	}
	Log("\n=== updater %s start, process_time=%llu ===\n", kUpdaterBuild,
		static_cast<unsigned long long>(sceKernelGetProcessTimeWide()));
	const int lockResult = sceKernelPowerLock(SCE_KERNEL_POWER_TICK_DEFAULT);
	Log("Power lock: 0x%08x\n", static_cast<unsigned int>(lockResult));

	std::string error;
	bool success = false;
	try {
		success = RunUpdate(error);
	} catch(const std::bad_alloc&) {
		error = "The updater ran out of memory while validating the package";
	} catch(...) {
		error = "The updater stopped after an unexpected internal error";
	}

	if(lockResult >= 0) {
		const int unlockResult = sceKernelPowerUnlock(
			SCE_KERNEL_POWER_TICK_DEFAULT);
		Log("Power unlock: 0x%08x\n", static_cast<unsigned int>(unlockResult));
	}
	if(success) {
		psvDebugScreenPrintf("\n\x1b[32;1mUpdate installed successfully.\x1b[0m\n");
		psvDebugScreenPrintf("Requesting return to Amnesia...\n");
		const int launchResult = LaunchGame();
		if(launchResult >= 0) {
			sceKernelExitProcess(0);
			return 0;
		}
		if(launchResult < 0) {
			error = "Update installed, but AMNE00001 could not be launched";
			WaitAfterFailure(error, false);
		}
	} else {
		Log("Update failed: %s\n", error.c_str());
		FlushLog();
		WaitAfterFailure(error, true);
	}

	Log("Updater exiting\n");
	CloseLog();
	psvDebugScreenFinish();
	sceKernelExitProcess(success ? 0 : 1);
	return success ? 0 : 1;
}
