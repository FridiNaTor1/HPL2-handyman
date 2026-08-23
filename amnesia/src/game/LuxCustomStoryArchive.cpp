/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxCustomStoryArchive.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <set>
#include <sstream>
#include <string>
#include <ctime>
#include <vector>

#include <zlib.h>

#include "impl/tinyXML/tinyxml.h"

#include <dirent.h>

#if defined(_WIN32)
#include <direct.h>
#include <io.h>
#include <sys/stat.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/syscall.h>
#endif
#endif

namespace
{
	const std::uint64_t kMaxArchiveBytes = 4ULL * 1024ULL * 1024ULL * 1024ULL;
	const std::uint64_t kMaxExpandedBytes = 8ULL * 1024ULL * 1024ULL * 1024ULL;
	const std::uint64_t kMaxSingleFileBytes = 4ULL * 1024ULL * 1024ULL * 1024ULL;
	const std::size_t kMaxEntryCount = 100000;
	const std::size_t kMaxPathBytes = 4096;
	const std::size_t kMaxComponentBytes = 255;
	const std::size_t kMaxPathDepth = 64;
	const std::uint64_t kMaxTotalPathBytes = 32ULL * 1024ULL * 1024ULL;
	const std::size_t kMaxConfigBytes = 1024 * 1024;
	const char* const kStagingMarkerName = ".amnesia-import-marker";
	const char* const kStagingMarkerContents =
		"HPL2 Custom Story import staging v1\n";

	struct cArchiveEntry
	{
		cArchiveEntry()
			: mbDirectory(false), mlCompressedSize(0), mlSize(0),
			mlCrc32(0), mlDataOffset(0), mlMethod(0), mlFlags(0)
		{
		}

		std::string msPath;
		bool mbDirectory;
		std::uint64_t mlCompressedSize;
		std::uint64_t mlSize;
		std::uint32_t mlCrc32;
		std::uint64_t mlDataOffset;
		std::uint16_t mlMethod;
		std::uint16_t mlFlags;
	};

	struct cArchiveLayout
	{
		std::vector<cArchiveEntry> mvEntries;
		std::string msStoryRoot;
		std::string msInstallName;
	};

	cLuxCustomStoryArchiveImportResult MakeResult(
		eLuxCustomStoryArchiveResult aResult, const std::string& asMessage)
	{
		cLuxCustomStoryArchiveImportResult result;
		result.mResult = aResult;
		result.msMessage = asMessage;
		return result;
	}

	bool IsCancelled(const std::atomic<bool>* apCancelRequested)
	{
		return apCancelRequested != NULL &&
			apCancelRequested->load(std::memory_order_relaxed);
	}

	std::string JoinPath(const std::string& asLeft, const std::string& asRight)
	{
		if(asLeft.empty()) return asRight;
		if(asRight.empty()) return asLeft;
		return asLeft[asLeft.size() - 1] == '/' ? asLeft + asRight :
			asLeft + "/" + asRight;
	}

	bool HasPathPrefix(const std::string& asPath, const std::string& asRoot,
		std::string& asRelative)
	{
		if(asRoot.empty())
		{
			asRelative = asPath;
			return true;
		}
		if(asPath == asRoot)
		{
			asRelative.clear();
			return true;
		}
		if(asPath.size() > asRoot.size() &&
			asPath.compare(0, asRoot.size(), asRoot) == 0 &&
			asPath[asRoot.size()] == '/')
		{
			asRelative = asPath.substr(asRoot.size() + 1);
			return true;
		}
		return false;
	}

	bool NormalizeArchivePath(const std::string& asInput, std::string& asOutput,
		std::string& asError)
	{
		asOutput.clear();
		if(asInput.empty())
		{
			asError = "The archive contains an empty path.";
			return false;
		}

		std::string path(asInput);
		std::replace(path.begin(), path.end(), '\\', '/');
		if(path[0] == '/' || path[0] == '\\' ||
			(path.size() >= 2 && std::isalpha(
				static_cast<unsigned char>(path[0])) && path[1] == ':'))
		{
			asError = "The archive contains an absolute path.";
			return false;
		}

		std::vector<std::string> parts;
		std::size_t start = 0;
		while(start <= path.size())
		{
			const std::size_t end = path.find('/', start);
			const std::string part = path.substr(start,
				end == std::string::npos ? std::string::npos : end - start);
			if(!part.empty() && part != ".")
			{
				if(part == "..")
				{
					asError = "The archive tries to write outside its destination.";
					return false;
				}
				if(part.size() > kMaxComponentBytes)
				{
					asError = "The archive contains a path component that is too long.";
					return false;
				}
				for(std::size_t i = 0; i < part.size(); ++i)
				{
					const unsigned char ch = static_cast<unsigned char>(part[i]);
					if(ch == 0 || ch < 32 || ch == 127)
					{
						asError = "The archive contains an unsafe file name.";
						return false;
					}
				}
				parts.push_back(part);
				if(parts.size() > kMaxPathDepth)
				{
					asError = "The archive contains a path nested too deeply.";
					return false;
				}
			}
			if(end == std::string::npos) break;
			start = end + 1;
		}

		for(std::size_t i = 0; i < parts.size(); ++i)
		{
			if(i != 0) asOutput += '/';
			asOutput += parts[i];
		}
		if(asOutput.size() > kMaxPathBytes)
		{
			asError = "The archive contains a path that is too long.";
			return false;
		}
		if(asOutput.empty())
		{
			asError = "The archive contains an empty path.";
			return false;
		}
		return true;
	}

	std::string ParentPath(const std::string& asPath)
	{
		const std::size_t slash = asPath.rfind('/');
		return slash == std::string::npos ? std::string() :
			asPath.substr(0, slash);
	}

	std::string BaseName(const std::string& asPath)
	{
		const std::size_t slash = asPath.find_last_of("/\\");
		return slash == std::string::npos ? asPath : asPath.substr(slash + 1);
	}

	std::string ToLowerAscii(std::string asText)
	{
		for(std::size_t i = 0; i < asText.size(); ++i)
			asText[i] = static_cast<char>(std::tolower(
				static_cast<unsigned char>(asText[i])));
		return asText;
	}

	std::string ArchiveStem(const std::string& asDisplayName)
	{
		std::string name = BaseName(asDisplayName);
		const std::string lower = ToLowerAscii(name);
		const char* extensions[] = { ".tar.gz", ".tar.gzip", ".tgz", ".zip", ".tar" };
		for(std::size_t i = 0; i < sizeof(extensions) / sizeof(extensions[0]); ++i)
		{
			const std::string ext(extensions[i]);
			if(lower.size() > ext.size() &&
				lower.compare(lower.size() - ext.size(), ext.size(), ext) == 0)
			{
				name.resize(name.size() - ext.size());
				break;
			}
		}
		return name;
	}

	std::string SafeInstallName(const std::string& asCandidate)
	{
		std::string result;
		for(std::size_t i = 0; i < asCandidate.size() && result.size() < 100; ++i)
		{
			const unsigned char ch = static_cast<unsigned char>(asCandidate[i]);
			if(ch >= 32 && ch != 127 && ch != '/' && ch != '\\' && ch != ':')
				result += static_cast<char>(ch);
			else
				result += '_';
		}
		while(!result.empty() && (result[result.size() - 1] == ' ' ||
			result[result.size() - 1] == '.')) result.resize(result.size() - 1);
		if(result.empty()) result = "Imported_Story";
		if(result == "." || result == ".." || result[0] == '.')
			result = "Story_" + result;
		if(result.compare(0, 16, ".amnesia-import-") == 0)
			result = "Story_" + result;
		return result;
	}

	bool ValidateEntryTree(const std::vector<cArchiveEntry>& avEntries,
		std::string& asError)
	{
		std::set<std::string> allPaths;
		std::set<std::string> filePaths;
		std::uint64_t expandedTotal = 0;
		for(std::size_t i = 0; i < avEntries.size(); ++i)
		{
			const cArchiveEntry& entry = avEntries[i];
			if(!allPaths.insert(entry.msPath).second)
			{
				asError = "The archive contains duplicate paths.";
				return false;
			}
			if(entry.mlSize > kMaxSingleFileBytes ||
				expandedTotal > kMaxExpandedBytes - entry.mlSize)
			{
				asError = "The archive expands beyond the safe import limit.";
				return false;
			}
			expandedTotal += entry.mlSize;
			if(!entry.mbDirectory) filePaths.insert(entry.msPath);
		}

		for(std::set<std::string>::const_iterator it = allPaths.begin();
			it != allPaths.end(); ++it)
		{
			std::string parent = ParentPath(*it);
			while(!parent.empty())
			{
				if(filePaths.find(parent) != filePaths.end())
				{
					asError = "The archive uses a file as a directory.";
					return false;
				}
				parent = ParentPath(parent);
			}
		}
		return true;
	}

	bool FindStoryLayout(cArchiveLayout& aLayout,
		const std::string& asArchiveDisplayName, std::string& asError)
	{
		if(aLayout.mvEntries.empty())
		{
			asError = "The selected archive is empty.";
			return false;
		}
		if(!ValidateEntryTree(aLayout.mvEntries, asError)) return false;

		std::vector<std::string> settingsPaths;
		for(std::size_t i = 0; i < aLayout.mvEntries.size(); ++i)
		{
			const cArchiveEntry& entry = aLayout.mvEntries[i];
			if(!entry.mbDirectory && BaseName(entry.msPath) ==
				"custom_story_settings.cfg")
				settingsPaths.push_back(entry.msPath);
		}
		if(settingsPaths.empty())
		{
			asError = "This is not a Custom Story: custom_story_settings.cfg is missing.";
			return false;
		}
		if(settingsPaths.size() != 1)
		{
			asError = "The archive contains more than one Custom Story. Import one story at a time.";
			return false;
		}

		aLayout.msStoryRoot = ParentPath(settingsPaths[0]);
		const std::string candidate = aLayout.msStoryRoot.empty() ?
			ArchiveStem(asArchiveDisplayName) : BaseName(aLayout.msStoryRoot);
		aLayout.msInstallName = SafeInstallName(candidate);
		return true;
	}

	std::uint16_t ReadLe16(const unsigned char* apData)
	{
		return static_cast<std::uint16_t>(apData[0]) |
			(static_cast<std::uint16_t>(apData[1]) << 8);
	}

	std::uint32_t ReadLe32(const unsigned char* apData)
	{
		return static_cast<std::uint32_t>(apData[0]) |
			(static_cast<std::uint32_t>(apData[1]) << 8) |
			(static_cast<std::uint32_t>(apData[2]) << 16) |
			(static_cast<std::uint32_t>(apData[3]) << 24);
	}

	bool SeekFile(FILE* apFile, std::uint64_t alOffset)
	{
#if defined(_WIN32)
		return _fseeki64(apFile, static_cast<__int64>(alOffset), SEEK_SET) == 0;
#else
		return fseeko(apFile, static_cast<off_t>(alOffset), SEEK_SET) == 0;
#endif
	}

	bool GetFileSize(FILE* apFile, std::uint64_t& alSize)
	{
#if defined(_WIN32)
		if(_fseeki64(apFile, 0, SEEK_END) != 0) return false;
		const __int64 size = _ftelli64(apFile);
#else
		if(fseeko(apFile, 0, SEEK_END) != 0) return false;
		const off_t size = ftello(apFile);
#endif
		if(size < 0) return false;
		alSize = static_cast<std::uint64_t>(size);
		return SeekFile(apFile, 0);
	}

	bool ReadExact(FILE* apFile, void* apData, std::size_t alSize)
	{
		return alSize == 0 || std::fread(apData, 1, alSize, apFile) == alSize;
	}

	bool ReadZipLayout(const std::string& asArchivePath,
		const std::string& asDisplayName, cArchiveLayout& aLayout,
		std::string& asError, const std::atomic<bool>* apCancelRequested)
	{
		FILE* file = std::fopen(asArchivePath.c_str(), "rb");
		if(file == NULL)
		{
			asError = "The selected archive could not be opened.";
			return false;
		}

		std::uint64_t fileSize = 0;
		if(!GetFileSize(file, fileSize) || fileSize < 22 ||
			fileSize > kMaxArchiveBytes)
		{
			std::fclose(file);
			asError = fileSize > kMaxArchiveBytes ?
				"The archive is larger than the safe import limit." :
				"The selected ZIP file is incomplete.";
			return false;
		}

		const std::size_t tailSize = static_cast<std::size_t>(
			std::min<std::uint64_t>(fileSize, 65557));
		std::vector<unsigned char> tail(tailSize);
		if(!SeekFile(file, fileSize - tailSize) ||
			!ReadExact(file, &tail[0], tail.size()))
		{
			std::fclose(file);
			asError = "The selected ZIP file could not be read.";
			return false;
		}

		std::size_t eocd = std::string::npos;
		for(std::size_t i = tail.size() - 22 + 1; i-- > 0; )
		{
			if(ReadLe32(&tail[i]) == 0x06054b50U)
			{
				eocd = i;
				break;
			}
		}
		if(eocd == std::string::npos)
		{
			std::fclose(file);
			asError = "The selected file is not a supported ZIP archive.";
			return false;
		}

		const std::uint16_t disk = ReadLe16(&tail[eocd + 4]);
		const std::uint16_t centralDisk = ReadLe16(&tail[eocd + 6]);
		const std::uint16_t diskEntries = ReadLe16(&tail[eocd + 8]);
		const std::uint16_t entryCount = ReadLe16(&tail[eocd + 10]);
		const std::uint32_t centralSize = ReadLe32(&tail[eocd + 12]);
		const std::uint32_t centralOffset = ReadLe32(&tail[eocd + 16]);
		const std::uint16_t commentLength = ReadLe16(&tail[eocd + 20]);
		if(disk != 0 || centralDisk != 0 || diskEntries != entryCount ||
			entryCount == 0xffffU || centralSize == 0xffffffffU ||
			centralOffset == 0xffffffffU)
		{
			std::fclose(file);
			asError = "Multi-volume and ZIP64 archives are not supported.";
			return false;
		}
		const std::uint64_t eocdAbsolute = fileSize - tailSize + eocd;
		if(eocd + 22U + commentLength != tail.size() ||
			static_cast<std::uint64_t>(centralOffset) + centralSize > eocdAbsolute ||
			entryCount > kMaxEntryCount)
		{
			std::fclose(file);
			asError = "The ZIP directory is corrupt or too large.";
			return false;
		}

		if(!SeekFile(file, centralOffset))
		{
			std::fclose(file);
			asError = "The ZIP directory could not be read.";
			return false;
		}

		aLayout.mvEntries.clear();
		std::uint64_t totalPathBytes = 0;
		for(std::uint32_t index = 0; index < entryCount; ++index)
		{
			if(IsCancelled(apCancelRequested))
			{
				std::fclose(file);
				return false;
			}
			unsigned char header[46];
			if(!ReadExact(file, header, sizeof(header)) ||
				ReadLe32(header) != 0x02014b50U)
			{
				std::fclose(file);
				asError = "The ZIP directory contains an invalid entry.";
				return false;
			}
			const std::uint16_t madeBy = ReadLe16(header + 4);
			const std::uint16_t flags = ReadLe16(header + 8);
			const std::uint16_t method = ReadLe16(header + 10);
			const std::uint32_t crc = ReadLe32(header + 16);
			const std::uint32_t compressedSize = ReadLe32(header + 20);
			const std::uint32_t size = ReadLe32(header + 24);
			const std::uint16_t nameLength = ReadLe16(header + 28);
			const std::uint16_t extraLength = ReadLe16(header + 30);
			const std::uint16_t entryCommentLength = ReadLe16(header + 32);
			const std::uint16_t startDisk = ReadLe16(header + 34);
			const std::uint32_t externalAttributes = ReadLe32(header + 38);
			const std::uint32_t localOffset = ReadLe32(header + 42);
			if(nameLength == 0 || nameLength > kMaxPathBytes ||
				startDisk != 0 || compressedSize == 0xffffffffU ||
				size == 0xffffffffU || localOffset == 0xffffffffU ||
				(flags & 0x0041U) != 0 || (method != 0 && method != 8))
			{
				std::fclose(file);
				asError = (flags & 0x0041U) != 0 ?
					"Encrypted ZIP archives are not supported." :
					"The ZIP archive uses an unsupported feature or compression method.";
				return false;
			}

			std::vector<char> name(nameLength);
			if(!ReadExact(file, &name[0], name.size()) ||
				std::fseek(file, static_cast<long>(extraLength) +
					static_cast<long>(entryCommentLength), SEEK_CUR) != 0)
			{
				std::fclose(file);
				asError = "The ZIP directory is truncated.";
				return false;
			}

			const std::string rawPath(&name[0], name.size());
			std::string normalized;
			if(!NormalizeArchivePath(rawPath, normalized, asError))
			{
				std::fclose(file);
				return false;
			}
			if(totalPathBytes > kMaxTotalPathBytes - normalized.size())
			{
				std::fclose(file);
				asError = "The ZIP archive contains too much path metadata.";
				return false;
			}
			totalPathBytes += normalized.size();
			const std::uint32_t unixMode = externalAttributes >> 16;
			const bool unixOrigin = (madeBy >> 8) == 3;
			const std::uint32_t fileType = unixMode & 0170000U;
			if(unixOrigin && fileType == 0120000U)
			{
				std::fclose(file);
				asError = "Archives containing symbolic links are not accepted.";
				return false;
			}
			if(unixOrigin && fileType != 0 && fileType != 0040000U &&
				fileType != 0100000U)
			{
				std::fclose(file);
				asError = "The archive contains a device or unsupported file type.";
				return false;
			}

			cArchiveEntry entry;
			entry.msPath = normalized;
			entry.mbDirectory = (!rawPath.empty() &&
				(rawPath[rawPath.size() - 1] == '/' ||
				rawPath[rawPath.size() - 1] == '\\')) ||
				(unixOrigin && fileType == 0040000U);
			entry.mlCompressedSize = compressedSize;
			entry.mlSize = size;
			entry.mlCrc32 = crc;
			entry.mlDataOffset = localOffset;
			entry.mlMethod = method;
			entry.mlFlags = flags;
			if(entry.mbDirectory && (entry.mlSize != 0 ||
				entry.mlCompressedSize != 0))
			{
				std::fclose(file);
				asError = "The ZIP archive contains an invalid directory entry.";
				return false;
			}
			aLayout.mvEntries.push_back(entry);
		}
		std::fclose(file);
		return FindStoryLayout(aLayout, asDisplayName, asError);
	}

	bool ParseTarNumber(const unsigned char* apText, std::size_t alLength,
		std::uint64_t& alValue)
	{
		alValue = 0;
		if(alLength == 0 || (apText[0] & 0x80U) != 0) return false;
		std::size_t i = 0;
		while(i < alLength && (apText[i] == ' ' || apText[i] == '\0')) ++i;
		bool sawDigit = false;
		for(; i < alLength && apText[i] != '\0' && apText[i] != ' '; ++i)
		{
			if(apText[i] < '0' || apText[i] > '7') return false;
			if(alValue > (std::numeric_limits<std::uint64_t>::max() >> 3))
				return false;
			alValue = (alValue << 3) + static_cast<std::uint64_t>(apText[i] - '0');
			sawDigit = true;
		}
		return sawDigit || alValue == 0;
	}

	std::string TarString(const unsigned char* apText, std::size_t alLength)
	{
		std::size_t length = 0;
		while(length < alLength && apText[length] != '\0') ++length;
		return std::string(reinterpret_cast<const char*>(apText), length);
	}

	bool TarBlockIsZero(const unsigned char* apBlock)
	{
		for(std::size_t i = 0; i < 512; ++i)
			if(apBlock[i] != 0) return false;
		return true;
	}

	bool IsTarRootDirectoryMarker(const std::string& asPath)
	{
		std::string path(asPath);
		std::replace(path.begin(), path.end(), '\\', '/');
		while(path.size() > 1 && path[path.size() - 1] == '/')
			path.resize(path.size() - 1);
		return path == ".";
	}

	bool ValidateTarChecksum(const unsigned char* apBlock)
	{
		std::uint64_t expected = 0;
		if(!ParseTarNumber(apBlock + 148, 8, expected)) return false;
		std::uint64_t actual = 0;
		for(std::size_t i = 0; i < 512; ++i)
			actual += (i >= 148 && i < 156) ? 32U : apBlock[i];
		return actual == expected;
	}

	class cTarStream
	{
	public:
		explicit cTarStream(const std::string& asPath)
			: mpFile(gzopen(asPath.c_str(), "rb"))
		{
		}
		~cTarStream() { if(mpFile != NULL) gzclose(mpFile); }
		bool IsOpen() const { return mpFile != NULL; }
		bool Read(void* apData, std::size_t alSize)
		{
			unsigned char* output = static_cast<unsigned char*>(apData);
			while(alSize > 0)
			{
				const unsigned int chunk = static_cast<unsigned int>(
					std::min<std::size_t>(alSize, 1024 * 1024));
				const int read = gzread(mpFile, output, chunk);
				if(read <= 0) return false;
				output += read;
				alSize -= static_cast<std::size_t>(read);
			}
			return true;
		}
		bool Skip(std::uint64_t alSize,
			const std::atomic<bool>* apCancelRequested = NULL)
		{
			unsigned char buffer[32768];
			while(alSize > 0)
			{
				if(IsCancelled(apCancelRequested)) return false;
				const std::size_t chunk = static_cast<std::size_t>(
					std::min<std::uint64_t>(alSize, sizeof(buffer)));
				if(!Read(buffer, chunk)) return false;
				alSize -= chunk;
			}
			return true;
		}
	private:
		gzFile mpFile;
	};

	bool ParsePaxPath(const std::string& asData, std::string& asPath)
	{
		std::size_t offset = 0;
		while(offset < asData.size())
		{
			const std::size_t space = asData.find(' ', offset);
			if(space == std::string::npos || space == offset) return false;
			std::uint64_t recordLength = 0;
			for(std::size_t i = offset; i < space; ++i)
			{
				if(asData[i] < '0' || asData[i] > '9') return false;
				const std::uint64_t digit =
					static_cast<std::uint64_t>(asData[i] - '0');
				if(recordLength >
					(std::numeric_limits<std::uint64_t>::max() - digit) / 10)
					return false;
				recordLength = recordLength * 10 + digit;
			}
			if(recordLength == 0 || recordLength > asData.size() - offset)
				return false;
			const std::size_t bodyStart = space + 1;
			const std::size_t prefixLength = bodyStart - offset;
			if(recordLength <= prefixLength ||
				asData[offset + static_cast<std::size_t>(recordLength) - 1] != '\n')
				return false;
			const std::size_t bodyLength = static_cast<std::size_t>(recordLength) -
				prefixLength;
			std::string body = asData.substr(bodyStart, bodyLength);
			if(!body.empty() && body[body.size() - 1] == '\n') body.resize(body.size() - 1);
			const std::size_t equals = body.find('=');
			if(equals != std::string::npos && body.substr(0, equals) == "path")
				asPath = body.substr(equals + 1);
			offset += static_cast<std::size_t>(recordLength);
		}
		return true;
	}

	bool ReadTarLayout(const std::string& asArchivePath,
		const std::string& asDisplayName, cArchiveLayout& aLayout,
		std::string& asError, const std::atomic<bool>* apCancelRequested)
	{
		cTarStream stream(asArchivePath);
		if(!stream.IsOpen())
		{
			asError = "The selected archive could not be opened.";
			return false;
		}

		aLayout.mvEntries.clear();
		std::string nextLongPath;
		std::string nextPaxPath;
		std::uint64_t expandedTotal = 0;
		std::uint64_t totalPathBytes = 0;
		std::size_t headerCount = 0;
		for(;;)
		{
			if(IsCancelled(apCancelRequested)) return false;
			unsigned char header[512];
			if(!stream.Read(header, sizeof(header)))
			{
				asError = "The TAR archive is truncated.";
				return false;
			}
			if(TarBlockIsZero(header)) break;
			if(!ValidateTarChecksum(header))
			{
				asError = "The TAR archive has a damaged header.";
				return false;
			}

			std::uint64_t size = 0;
			if(!ParseTarNumber(header + 124, 12, size) ||
				size > kMaxSingleFileBytes)
			{
				asError = "The TAR entry size is invalid or too large.";
				return false;
			}
			if(++headerCount > kMaxEntryCount ||
				expandedTotal > kMaxExpandedBytes - size)
			{
				asError = "The TAR archive contains too much metadata or file data.";
				return false;
			}
			expandedTotal += size;
			std::string path = TarString(header, 100);
			const std::string prefix = TarString(header + 345, 155);
			if(!prefix.empty()) path = prefix + "/" + path;
			if(!nextLongPath.empty()) path = nextLongPath;
			if(!nextPaxPath.empty()) path = nextPaxPath;
			nextLongPath.clear();
			nextPaxPath.clear();
			const char type = static_cast<char>(header[156]);

			if(type == 'L' || type == 'x' || type == 'g')
			{
				if(size > 1024 * 1024)
				{
					asError = "The TAR metadata is unreasonably large.";
					return false;
				}
				std::string metadata(static_cast<std::size_t>(size), '\0');
				if(size != 0 && !stream.Read(&metadata[0], metadata.size()))
				{
					asError = "The TAR metadata is truncated.";
					return false;
				}
				const std::uint64_t padding = (512 - (size % 512)) % 512;
				if(!stream.Skip(padding, apCancelRequested))
				{
					asError = "The TAR metadata is truncated.";
					return false;
				}
				if(type == 'L')
				{
					while(!metadata.empty() && (metadata[metadata.size() - 1] == '\0' ||
						metadata[metadata.size() - 1] == '\n')) metadata.resize(metadata.size() - 1);
					nextLongPath = metadata;
				}
				else if(type == 'x')
				{
					if(!ParsePaxPath(metadata, nextPaxPath))
					{
						asError = "The TAR archive has invalid extended metadata.";
						return false;
					}
				}
				continue;
			}

			if(type == '1' || type == '2' || type == 'K')
			{
				asError = "Archives containing links are not accepted.";
				return false;
			}
			const bool isFile = type == '\0' || type == '0' || type == '7';
			const bool isDirectory = type == '5';
			if(!isFile && !isDirectory)
			{
				asError = "The TAR archive contains a device or unsupported file type.";
				return false;
			}
			if(isDirectory && IsTarRootDirectoryMarker(path))
			{
				if(size != 0)
				{
					asError = "The TAR archive contains an invalid root directory entry.";
					return false;
				}
				continue;
			}
			std::string normalized;
			if(!NormalizeArchivePath(path, normalized, asError)) return false;
			if(totalPathBytes > kMaxTotalPathBytes - normalized.size())
			{
				asError = "The TAR archive contains too much path metadata.";
				return false;
			}
			totalPathBytes += normalized.size();

			cArchiveEntry entry;
			entry.msPath = normalized;
			entry.mbDirectory = isDirectory;
			entry.mlSize = size;
			entry.mlCompressedSize = size;
			if(isDirectory && size != 0)
			{
				asError = "The TAR archive contains an invalid directory entry.";
				return false;
			}
			aLayout.mvEntries.push_back(entry);
			if(!stream.Skip(size + ((512 - (size % 512)) % 512),
				apCancelRequested))
			{
				asError = "The TAR archive is truncated.";
				return false;
			}
		}
		return FindStoryLayout(aLayout, asDisplayName, asError);
	}

#if defined(_WIN32)
	typedef struct _stat64 cNativeStat;
	bool LStatPath(const std::string& asPath, cNativeStat& aStat)
	{
		return _stat64(asPath.c_str(), &aStat) == 0;
	}
	bool IsDirectoryMode(const cNativeStat& aStat) { return (aStat.st_mode & _S_IFDIR) != 0; }
	bool IsRegularMode(const cNativeStat& aStat) { return (aStat.st_mode & _S_IFREG) != 0; }
#else
	typedef struct stat cNativeStat;
	bool LStatPath(const std::string& asPath, cNativeStat& aStat)
	{
		return lstat(asPath.c_str(), &aStat) == 0;
	}
	bool IsDirectoryMode(const cNativeStat& aStat) { return S_ISDIR(aStat.st_mode); }
	bool IsRegularMode(const cNativeStat& aStat) { return S_ISREG(aStat.st_mode); }
#endif

	bool PathExists(const std::string& asPath)
	{
		cNativeStat statData;
		return LStatPath(asPath, statData);
	}

	bool ResolveExistingPathCaseInsensitive(const std::string& asRoot,
		const std::string& asRelative, std::string& asResolved)
	{
		asResolved = asRoot;
		std::size_t start = 0;
		while(start < asRelative.size())
		{
			const std::size_t slash = asRelative.find('/', start);
			const std::string component = asRelative.substr(start,
				slash == std::string::npos ? std::string::npos : slash - start);
			if(component.empty()) return false;

			const std::string exactPath = JoinPath(asResolved, component);
			if(PathExists(exactPath))
			{
				asResolved = exactPath;
			}
			else
			{
				DIR* directory = opendir(asResolved.c_str());
				if(directory == NULL) return false;
				const std::string wanted = ToLowerAscii(component);
				std::string matched;
				for(;;)
				{
					struct dirent* entry = readdir(directory);
					if(entry == NULL) break;
					const std::string name(entry->d_name);
					if(name == "." || name == ".." ||
						ToLowerAscii(name) != wanted) continue;
					if(!matched.empty() && matched != name)
					{
						closedir(directory);
						return false;
					}
					matched = name;
				}
				closedir(directory);
				if(matched.empty()) return false;
				asResolved = JoinPath(asResolved, matched);
			}

			if(slash == std::string::npos) break;
			start = slash + 1;
		}
		return true;
	}

	bool MakeOneDirectory(const std::string& asPath, std::string& asError)
	{
#if defined(_WIN32)
		const int result = _mkdir(asPath.c_str());
#else
		const int result = mkdir(asPath.c_str(), 0700);
#endif
		if(result == 0) return true;
		if(errno == EEXIST)
		{
			cNativeStat statData;
			if(LStatPath(asPath, statData) && IsDirectoryMode(statData)) return true;
		}
		asError = "Could not create the Custom Story destination folder.";
		return false;
	}

	bool EnsureDirectoryTree(const std::string& asRoot,
		const std::string& asRelative, std::string& asError)
	{
		if(!MakeOneDirectory(asRoot, asError)) return false;
		std::string current = asRoot;
		std::size_t start = 0;
		while(start < asRelative.size())
		{
			const std::size_t slash = asRelative.find('/', start);
			const std::string component = asRelative.substr(start,
				slash == std::string::npos ? std::string::npos : slash - start);
			if(!component.empty())
			{
				current = JoinPath(current, component);
				if(!MakeOneDirectory(current, asError)) return false;
			}
			if(slash == std::string::npos) break;
			start = slash + 1;
		}
		return true;
	}

	bool RemoveTree(const std::string& asPath)
	{
#if defined(_WIN32)
		const DWORD attributes = GetFileAttributesA(asPath.c_str());
		if(attributes == INVALID_FILE_ATTRIBUTES)
		{
			const DWORD error = GetLastError();
			return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
		}
		// Never recurse through a junction or symbolic-link reparse point. Remove
		// the link itself and leave its target outside the staging tree untouched.
		if((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
		{
			return (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ?
				RemoveDirectoryA(asPath.c_str()) != 0 :
				DeleteFileA(asPath.c_str()) != 0;
		}
		if((attributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
			return DeleteFileA(asPath.c_str()) != 0;
#else
		cNativeStat statData;
		if(!LStatPath(asPath, statData)) return errno == ENOENT;
		if(!IsDirectoryMode(statData)) return std::remove(asPath.c_str()) == 0;
#endif
		DIR* directory = opendir(asPath.c_str());
		if(directory == NULL) return false;
		bool ok = true;
		for(;;)
		{
			struct dirent* entry = readdir(directory);
			if(entry == NULL) break;
			const std::string name(entry->d_name);
			if(name == "." || name == "..") continue;
			if(!RemoveTree(JoinPath(asPath, name))) ok = false;
		}
		closedir(directory);
#if defined(_WIN32)
		return RemoveDirectoryA(asPath.c_str()) != 0 && ok;
#else
		return rmdir(asPath.c_str()) == 0 && ok;
#endif
	}

	bool HasStagingMarker(const std::string& asDirectory)
	{
		const std::string markerPath = JoinPath(asDirectory, kStagingMarkerName);
		cNativeStat markerStat;
		if(!LStatPath(markerPath, markerStat) || !IsRegularMode(markerStat) ||
			static_cast<std::uint64_t>(markerStat.st_size) !=
				std::strlen(kStagingMarkerContents)) return false;
		FILE* marker = std::fopen(markerPath.c_str(), "rb");
		if(marker == NULL) return false;
		char contents[64];
		const std::size_t expected = std::strlen(kStagingMarkerContents);
		const bool valid = expected < sizeof(contents) &&
			std::fread(contents, 1, expected, marker) == expected &&
			std::memcmp(contents, kStagingMarkerContents, expected) == 0 &&
			std::fgetc(marker) == EOF;
		std::fclose(marker);
		return valid;
	}

	void CleanupStaleStagingFolders(const std::string& asInstallRoot)
	{
		DIR* directory = opendir(asInstallRoot.c_str());
		if(directory == NULL) return;
		const std::time_t now = std::time(NULL);
		for(;;)
		{
			struct dirent* entry = readdir(directory);
			if(entry == NULL) break;
			const std::string name(entry->d_name);
			if(name.compare(0, 16, ".amnesia-import-") != 0) continue;
			const std::string path = JoinPath(asInstallRoot, name);
#if defined(_WIN32)
			const DWORD attributes = GetFileAttributesA(path.c_str());
			if(attributes == INVALID_FILE_ATTRIBUTES ||
				(attributes & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
				(attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
				continue;
#endif
			cNativeStat statData;
			if(!LStatPath(path, statData) || !IsDirectoryMode(statData) ||
				!HasStagingMarker(path)) continue;
			// Never disturb another running importer. Crash debris is reclaimed on
			// a later import after it has clearly gone stale.
			if(now != static_cast<std::time_t>(-1) &&
				std::difftime(now, statData.st_mtime) >= 24.0 * 60.0 * 60.0)
				RemoveTree(path);
		}
		closedir(directory);
	}

	FILE* OpenOutputFile(const std::string& asPath, std::string& asError)
	{
#if defined(_WIN32)
		FILE* output = std::fopen(asPath.c_str(), "wbx");
#else
		int flags = O_WRONLY | O_CREAT | O_EXCL;
#ifdef O_CLOEXEC
		flags |= O_CLOEXEC;
#endif
#ifdef O_NOFOLLOW
		flags |= O_NOFOLLOW;
#endif
		const int fd = open(asPath.c_str(), flags, 0600);
		FILE* output = fd < 0 ? NULL : fdopen(fd, "wb");
		if(fd >= 0 && output == NULL) close(fd);
#endif
		if(output == NULL) asError = "Could not write a file from the Custom Story.";
		return output;
	}

	bool PrepareOutputPath(const std::string& asStaging,
		const std::string& asRelative, bool abDirectory,
		std::string& asFullPath, std::string& asError)
	{
		const std::string parent = abDirectory ? asRelative : ParentPath(asRelative);
		if(!EnsureDirectoryTree(asStaging, parent, asError)) return false;
		asFullPath = JoinPath(asStaging, asRelative);
		if(abDirectory) return MakeOneDirectory(asFullPath, asError);
		return true;
	}

	bool ExtractZipEntry(FILE* apArchive, std::uint64_t alArchiveSize,
		const cArchiveEntry& aEntry, const std::string& asOutputPath,
		std::string& asError, const std::atomic<bool>* apCancelRequested)
	{
		if(!SeekFile(apArchive, aEntry.mlDataOffset))
		{
			asError = "A ZIP entry points outside the archive.";
			return false;
		}
		unsigned char localHeader[30];
		if(!ReadExact(apArchive, localHeader, sizeof(localHeader)) ||
			ReadLe32(localHeader) != 0x04034b50U)
		{
			asError = "A ZIP entry has an invalid local header.";
			return false;
		}
		const std::uint16_t localFlags = ReadLe16(localHeader + 6);
		const std::uint16_t localMethod = ReadLe16(localHeader + 8);
		const std::uint16_t nameLength = ReadLe16(localHeader + 26);
		const std::uint16_t extraLength = ReadLe16(localHeader + 28);
		const std::uint64_t dataOffset = aEntry.mlDataOffset + 30ULL +
			nameLength + extraLength;
		if(localMethod != aEntry.mlMethod ||
			(localFlags & 0x0041U) != 0 ||
			dataOffset > alArchiveSize ||
			aEntry.mlCompressedSize > alArchiveSize - dataOffset ||
			!SeekFile(apArchive, dataOffset))
		{
			asError = "A ZIP entry has inconsistent or unsafe metadata.";
			return false;
		}

		FILE* output = OpenOutputFile(asOutputPath, asError);
		if(output == NULL) return false;
		unsigned char input[65536];
		unsigned char expanded[65536];
		std::uint64_t compressedRemaining = aEntry.mlCompressedSize;
		std::uint64_t written = 0;
		uLong crc = crc32(0L, Z_NULL, 0);
		bool ok = true;

		if(aEntry.mlMethod == 0)
		{
			while(compressedRemaining > 0 && ok)
			{
				if(IsCancelled(apCancelRequested)) { ok = false; break; }
				const std::size_t chunk = static_cast<std::size_t>(
					std::min<std::uint64_t>(compressedRemaining, sizeof(input)));
				if(!ReadExact(apArchive, input, chunk) ||
					std::fwrite(input, 1, chunk, output) != chunk)
					ok = false;
				else
				{
					crc = crc32(crc, input, static_cast<uInt>(chunk));
					written += chunk;
					compressedRemaining -= chunk;
				}
			}
		}
		else
		{
			z_stream stream;
			std::memset(&stream, 0, sizeof(stream));
			if(inflateInit2(&stream, -MAX_WBITS) != Z_OK) ok = false;
			int inflateResult = Z_OK;
			while(ok && inflateResult != Z_STREAM_END)
			{
				if(IsCancelled(apCancelRequested)) { ok = false; break; }
				if(stream.avail_in == 0 && compressedRemaining > 0)
				{
					const std::size_t chunk = static_cast<std::size_t>(
						std::min<std::uint64_t>(compressedRemaining, sizeof(input)));
					if(!ReadExact(apArchive, input, chunk)) { ok = false; break; }
					stream.next_in = input;
					stream.avail_in = static_cast<uInt>(chunk);
					compressedRemaining -= chunk;
				}
				stream.next_out = expanded;
				stream.avail_out = sizeof(expanded);
				inflateResult = inflate(&stream, Z_NO_FLUSH);
				if(inflateResult != Z_OK && inflateResult != Z_STREAM_END)
				{
					ok = false;
					break;
				}
				const std::size_t produced = sizeof(expanded) - stream.avail_out;
				if(produced != 0)
				{
					if(written > aEntry.mlSize || produced > aEntry.mlSize - written ||
						std::fwrite(expanded, 1, produced, output) != produced)
					{
						ok = false;
						break;
					}
					crc = crc32(crc, expanded, static_cast<uInt>(produced));
					written += produced;
				}
				if(stream.avail_in == 0 && compressedRemaining == 0 &&
					produced == 0 && inflateResult != Z_STREAM_END)
					ok = false;
			}
			inflateEnd(&stream);
			if(compressedRemaining != 0 || stream.avail_in != 0) ok = false;
		}

		if(std::fclose(output) != 0) ok = false;
		if(!ok || written != aEntry.mlSize ||
			static_cast<std::uint32_t>(crc) != aEntry.mlCrc32)
		{
			std::remove(asOutputPath.c_str());
			asError = "A ZIP entry is corrupt or could not be written.";
			return false;
		}
		return true;
	}

	bool ExtractZipArchive(const std::string& asArchivePath,
		const cArchiveLayout& aLayout, const std::string& asStaging,
		std::string& asError, const std::atomic<bool>* apCancelRequested)
	{
		FILE* archive = std::fopen(asArchivePath.c_str(), "rb");
		if(archive == NULL)
		{
			asError = "The selected archive could not be reopened.";
			return false;
		}
		std::uint64_t archiveSize = 0;
		if(!GetFileSize(archive, archiveSize))
		{
			std::fclose(archive);
			asError = "The selected archive size could not be read.";
			return false;
		}

		bool ok = true;
		for(std::size_t i = 0; i < aLayout.mvEntries.size() && ok; ++i)
		{
			if(IsCancelled(apCancelRequested)) { ok = false; break; }
			const cArchiveEntry& entry = aLayout.mvEntries[i];
			std::string relative;
			if(!HasPathPrefix(entry.msPath, aLayout.msStoryRoot, relative) ||
				relative.empty()) continue;
			std::string outputPath;
			if(!PrepareOutputPath(asStaging, relative, entry.mbDirectory,
				outputPath, asError))
			{
				ok = false;
				break;
			}
			if(!entry.mbDirectory && !ExtractZipEntry(archive, archiveSize,
				entry, outputPath, asError, apCancelRequested)) ok = false;
		}
		std::fclose(archive);
		return ok;
	}

	bool ExtractTarArchive(const std::string& asArchivePath,
		const cArchiveLayout& aLayout, const std::string& asStaging,
		std::string& asError, const std::atomic<bool>* apCancelRequested)
	{
		cTarStream stream(asArchivePath);
		if(!stream.IsOpen())
		{
			asError = "The selected archive could not be reopened.";
			return false;
		}
		std::string nextLongPath;
		std::string nextPaxPath;
		std::size_t entryIndex = 0;
		std::size_t headerCount = 0;
		std::uint64_t expandedTotal = 0;
		for(;;)
		{
			if(IsCancelled(apCancelRequested)) return false;
			unsigned char header[512];
			if(!stream.Read(header, sizeof(header)))
			{
				asError = "The TAR archive changed or became truncated.";
				return false;
			}
			if(TarBlockIsZero(header))
			{
				if(entryIndex != aLayout.mvEntries.size())
				{
					asError = "The TAR archive changed while it was being imported.";
					return false;
				}
				return true;
			}
			if(!ValidateTarChecksum(header))
			{
				asError = "The TAR archive changed while it was being imported.";
				return false;
			}
			std::uint64_t size = 0;
			if(!ParseTarNumber(header + 124, 12, size))
			{
				asError = "The TAR entry size is invalid.";
				return false;
			}
			if(size > kMaxSingleFileBytes || ++headerCount > kMaxEntryCount ||
				expandedTotal > kMaxExpandedBytes - size)
			{
				asError = "The TAR archive changed to exceed the safe import limits.";
				return false;
			}
			expandedTotal += size;
			std::string path = TarString(header, 100);
			const std::string prefix = TarString(header + 345, 155);
			if(!prefix.empty()) path = prefix + "/" + path;
			if(!nextLongPath.empty()) path = nextLongPath;
			if(!nextPaxPath.empty()) path = nextPaxPath;
			nextLongPath.clear();
			nextPaxPath.clear();
			const char type = static_cast<char>(header[156]);
			if(type == 'L' || type == 'x' || type == 'g')
			{
				if(size > 1024 * 1024)
				{
					asError = "The TAR metadata is unreasonably large.";
					return false;
				}
				std::string metadata(static_cast<std::size_t>(size), '\0');
				if(size != 0 && !stream.Read(&metadata[0], metadata.size()))
				{
					asError = "The TAR metadata is truncated.";
					return false;
				}
				if(!stream.Skip((512 - (size % 512)) % 512,
					apCancelRequested))
				{
					asError = "The TAR metadata is truncated.";
					return false;
				}
				if(type == 'L')
				{
					while(!metadata.empty() && (metadata[metadata.size() - 1] == '\0' ||
						metadata[metadata.size() - 1] == '\n')) metadata.resize(metadata.size() - 1);
					nextLongPath = metadata;
				}
				else if(type == 'x' && !ParsePaxPath(metadata, nextPaxPath))
				{
					asError = "The TAR archive has invalid extended metadata.";
					return false;
				}
				continue;
			}
			if(type == '1' || type == '2' || type == 'K')
			{
				asError = "The TAR archive changed to contain a link.";
				return false;
			}
			const bool isFile = type == '\0' || type == '0' || type == '7';
			const bool isDirectory = type == '5';
			if(!isFile && !isDirectory)
			{
				asError = "The TAR archive changed to contain an unsupported file type.";
				return false;
			}
			if(isDirectory && IsTarRootDirectoryMarker(path))
			{
				if(size != 0)
				{
					asError = "The TAR archive changed to contain an invalid root entry.";
					return false;
				}
				continue;
			}

			std::string normalized;
			if(!NormalizeArchivePath(path, normalized, asError)) return false;
			if(entryIndex >= aLayout.mvEntries.size() ||
				aLayout.mvEntries[entryIndex].msPath != normalized ||
				aLayout.mvEntries[entryIndex].mbDirectory != isDirectory ||
				aLayout.mvEntries[entryIndex].mlSize != size)
			{
				asError = "The TAR archive changed while it was being imported.";
				return false;
			}
			++entryIndex;
			std::string relative;
			const bool selected = HasPathPrefix(normalized,
				aLayout.msStoryRoot, relative) && !relative.empty();
			if(isDirectory)
			{
				if(selected)
				{
					std::string outputPath;
					if(!PrepareOutputPath(asStaging, relative, true,
						outputPath, asError)) return false;
				}
			}
			else if(selected)
			{
				std::string outputPath;
				if(!PrepareOutputPath(asStaging, relative, false,
					outputPath, asError)) return false;
				FILE* output = OpenOutputFile(outputPath, asError);
				if(output == NULL) return false;
				unsigned char buffer[65536];
				std::uint64_t remaining = size;
				bool ok = true;
				while(remaining > 0)
				{
					if(IsCancelled(apCancelRequested)) { ok = false; break; }
					const std::size_t chunk = static_cast<std::size_t>(
						std::min<std::uint64_t>(remaining, sizeof(buffer)));
					if(!stream.Read(buffer, chunk) ||
						std::fwrite(buffer, 1, chunk, output) != chunk)
					{
						ok = false;
						break;
					}
					remaining -= chunk;
				}
				if(std::fclose(output) != 0) ok = false;
				if(!ok)
				{
					std::remove(outputPath.c_str());
					asError = "A TAR entry could not be extracted.";
					return false;
				}
			}
			else if(!stream.Skip(size, apCancelRequested))
			{
				asError = "The TAR archive is truncated.";
				return false;
			}
			if(!stream.Skip((512 - (size % 512)) % 512,
				apCancelRequested))
			{
				asError = "The TAR archive is truncated.";
				return false;
			}
		}
	}

	bool ReadSmallFile(const std::string& asPath, std::string& asContents)
	{
		FILE* file = std::fopen(asPath.c_str(), "rb");
		if(file == NULL) return false;
		std::uint64_t size = 0;
		if(!GetFileSize(file, size) || size > kMaxConfigBytes)
		{
			std::fclose(file);
			return false;
		}
		asContents.assign(static_cast<std::size_t>(size), '\0');
		const bool ok = size == 0 || ReadExact(file, &asContents[0], asContents.size());
		std::fclose(file);
		return ok;
	}

	bool ValidateExtractedStory(const std::string& asStaging,
		std::string& asError)
	{
		std::string config;
		if(!ReadSmallFile(JoinPath(asStaging, "custom_story_settings.cfg"), config))
		{
			asError = "The Custom Story settings file could not be read.";
			return false;
		}
		if(config.find('\0') != std::string::npos)
		{
			asError = "custom_story_settings.cfg contains invalid binary data.";
			return false;
		}
		TiXmlDocument document;
		document.Parse(config.c_str(), NULL, TIXML_DEFAULT_ENCODING);
		if(document.Error())
		{
			asError = "custom_story_settings.cfg is not valid XML.";
			return false;
		}
		TiXmlElement* mainElement = document.FirstChildElement("Main");
		if(mainElement == NULL)
		{
			asError = "custom_story_settings.cfg has no valid Main section.";
			return false;
		}
		const char* startMapAttribute = mainElement->Attribute("StartMap");
		const std::string startMap = startMapAttribute == NULL ?
			std::string() : std::string(startMapAttribute);
		if(startMap.empty())
		{
			asError = "The Custom Story does not declare a StartMap.";
			return false;
		}
		std::string mapsFolder = "maps";
		const char* mapsFolderAttribute = mainElement->Attribute("MapsFolder");
		if(mapsFolderAttribute != NULL) mapsFolder = mapsFolderAttribute;
		std::string combined = mapsFolder.empty() ? startMap :
			mapsFolder + "/" + startMap;
		std::string normalizedMap;
		if(!NormalizeArchivePath(combined, normalizedMap, asError))
		{
			asError = "The Custom Story declares an unsafe start-map path.";
			return false;
		}
		std::string resolvedMap;
		cNativeStat statData;
		if(!ResolveExistingPathCaseInsensitive(asStaging, normalizedMap,
			resolvedMap) || !LStatPath(resolvedMap, statData) ||
			!IsRegularMode(statData))
		{
			asError = "The Custom Story's declared start map is missing.";
			return false;
		}
		return true;
	}

	bool CreateUniqueStaging(const std::string& asInstallRoot,
		std::string& asStaging, std::string& asError)
	{
		static std::atomic<unsigned long> counter(0);
		for(unsigned int attempt = 0; attempt < 100; ++attempt)
		{
			std::ostringstream name;
#if defined(_WIN32)
			name << ".amnesia-import-" << _getpid();
#else
			name << ".amnesia-import-" << getpid();
#endif
			name << '-' << ++counter << '-' << attempt;
			asStaging = JoinPath(asInstallRoot, name.str());
#if defined(_WIN32)
			const int result = _mkdir(asStaging.c_str());
#else
			const int result = mkdir(asStaging.c_str(), 0700);
#endif
			if(result == 0)
			{
				const std::string markerPath = JoinPath(asStaging,
					kStagingMarkerName);
				FILE* marker = OpenOutputFile(markerPath, asError);
				if(marker == NULL)
				{
					RemoveTree(asStaging);
					return false;
				}
				const std::size_t markerSize =
					std::strlen(kStagingMarkerContents);
				const bool markerBytesWritten = std::fwrite(kStagingMarkerContents,
					1, markerSize, marker) == markerSize;
				const bool markerClosed = std::fclose(marker) == 0;
				const bool markerWritten = markerBytesWritten && markerClosed;
				if(!markerWritten)
				{
					RemoveTree(asStaging);
					asError = "Could not initialize the temporary import folder.";
					return false;
				}
				return true;
			}
			if(errno != EEXIST) break;
		}
		asError = "Could not create a temporary Custom Story import folder.";
		return false;
	}

	bool RenameNoReplace(const std::string& asSource,
		const std::string& asDestination, bool& abExists)
	{
		abExists = false;
#if defined(_WIN32)
		// Staging and destination share a parent, so this is a same-volume atomic
		// rename. Omitting MOVEFILE_REPLACE_EXISTING preserves no-replace behavior.
		if(MoveFileExA(asSource.c_str(), asDestination.c_str(),
			MOVEFILE_WRITE_THROUGH) != 0) return true;
		const DWORD error = GetLastError();
		abExists = error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS ||
			GetFileAttributesA(asDestination.c_str()) != INVALID_FILE_ATTRIBUTES;
		return false;
#elif defined(__linux__)
#if defined(SYS_renameat2)
#ifndef RENAME_NOREPLACE
#define RENAME_NOREPLACE (1 << 0)
#endif
		if(syscall(SYS_renameat2, AT_FDCWD, asSource.c_str(), AT_FDCWD,
			asDestination.c_str(), RENAME_NOREPLACE) == 0) return true;
		if(errno == EEXIST) { abExists = true; return false; }
		// Linux and Android must fail closed if their kernel cannot provide an
		// atomic no-replace rename. A check-then-rename fallback can overwrite
		// a destination created by another process in between.
		return false;
#else
		(void)asSource;
		(void)asDestination;
		return false;
#endif
#else
		// The importer is not exposed on other platforms. Fail closed rather
		// than using a check-then-rename sequence that could overwrite a raced
		// destination.
		(void)asSource;
		(void)asDestination;
		return false;
#endif
	}

	bool LooksLikeZip(const std::string& asArchivePath, bool& abZip,
		std::string& asError)
	{
		FILE* file = std::fopen(asArchivePath.c_str(), "rb");
		if(file == NULL)
		{
			asError = "The selected archive could not be opened.";
			return false;
		}
		unsigned char signature[4];
		const bool ok = ReadExact(file, signature, sizeof(signature));
		std::fclose(file);
		if(!ok)
		{
			asError = "The selected archive is too short.";
			return false;
		}
		const std::uint32_t value = ReadLe32(signature);
		abZip = value == 0x04034b50U || value == 0x06054b50U ||
			value == 0x08074b50U;
		return true;
	}
}

cLuxCustomStoryArchiveImportResult LuxImportCustomStoryArchive(
	const std::string& asArchivePath,
	const std::string& asArchiveDisplayName,
	const std::string& asInstallRoot,
	const std::atomic<bool>* apCancelRequested)
{
	std::string error;
	if(IsCancelled(apCancelRequested))
		return MakeResult(eLuxCustomStoryArchiveResult_Cancelled,
			"The Custom Story import was cancelled.");
	if(asArchivePath.empty() || asInstallRoot.empty())
		return MakeResult(eLuxCustomStoryArchiveResult_StorageError,
			"The import source or destination is unavailable.");

	cNativeStat archiveStat;
	if(!LStatPath(asArchivePath, archiveStat) || !IsRegularMode(archiveStat) ||
		static_cast<std::uint64_t>(archiveStat.st_size) > kMaxArchiveBytes)
	{
		return MakeResult(eLuxCustomStoryArchiveResult_InvalidArchive,
			"The selected file is unavailable or larger than the safe import limit.");
	}
	if(!EnsureDirectoryTree(asInstallRoot, std::string(), error))
		return MakeResult(eLuxCustomStoryArchiveResult_StorageError, error);
	CleanupStaleStagingFolders(asInstallRoot);

	bool isZip = false;
	if(!LooksLikeZip(asArchivePath, isZip, error))
		return MakeResult(eLuxCustomStoryArchiveResult_InvalidArchive, error);

	cArchiveLayout layout;
	const bool layoutValid = isZip ?
		ReadZipLayout(asArchivePath, asArchiveDisplayName, layout, error,
			apCancelRequested) :
		ReadTarLayout(asArchivePath, asArchiveDisplayName, layout, error,
			apCancelRequested);
	if(!layoutValid)
	{
		if(IsCancelled(apCancelRequested))
			return MakeResult(eLuxCustomStoryArchiveResult_Cancelled,
				"The Custom Story import was cancelled.");
		return MakeResult(error.find("Custom Story") != std::string::npos ||
			error.find("custom_story_settings.cfg") != std::string::npos ?
			eLuxCustomStoryArchiveResult_InvalidStory :
			eLuxCustomStoryArchiveResult_InvalidArchive, error);
	}

	const std::string destination = JoinPath(asInstallRoot, layout.msInstallName);
	if(PathExists(destination))
		return MakeResult(eLuxCustomStoryArchiveResult_AlreadyInstalled,
			"A Custom Story folder named '" + layout.msInstallName +
			"' is already installed. Nothing was overwritten.");

	std::string staging;
	if(!CreateUniqueStaging(asInstallRoot, staging, error))
		return MakeResult(eLuxCustomStoryArchiveResult_StorageError, error);

	const bool extracted = isZip ?
		ExtractZipArchive(asArchivePath, layout, staging, error,
			apCancelRequested) :
		ExtractTarArchive(asArchivePath, layout, staging, error,
			apCancelRequested);
	if(!extracted)
	{
		RemoveTree(staging);
		if(IsCancelled(apCancelRequested))
			return MakeResult(eLuxCustomStoryArchiveResult_Cancelled,
				"The Custom Story import was cancelled.");
		return MakeResult(eLuxCustomStoryArchiveResult_InvalidArchive, error);
	}
	if(IsCancelled(apCancelRequested))
	{
		RemoveTree(staging);
		return MakeResult(eLuxCustomStoryArchiveResult_Cancelled,
			"The Custom Story import was cancelled.");
	}
	if(!ValidateExtractedStory(staging, error))
	{
		RemoveTree(staging);
		return MakeResult(eLuxCustomStoryArchiveResult_InvalidStory, error);
	}
	if(IsCancelled(apCancelRequested))
	{
		RemoveTree(staging);
		return MakeResult(eLuxCustomStoryArchiveResult_Cancelled,
			"The Custom Story import was cancelled.");
	}

	bool destinationExists = false;
	if(!RenameNoReplace(staging, destination, destinationExists))
	{
		RemoveTree(staging);
		return MakeResult(destinationExists ?
			eLuxCustomStoryArchiveResult_AlreadyInstalled :
			eLuxCustomStoryArchiveResult_StorageError,
			destinationExists ?
				"That Custom Story was installed by another import. Nothing was overwritten." :
				"The Custom Story could not be moved into its final folder.");
	}

	cLuxCustomStoryArchiveImportResult result = MakeResult(
		eLuxCustomStoryArchiveResult_Success,
		"The Custom Story was imported successfully.");
	result.msInstalledFolder = destination;
	std::remove(JoinPath(destination, kStagingMarkerName).c_str());
	return result;
}
