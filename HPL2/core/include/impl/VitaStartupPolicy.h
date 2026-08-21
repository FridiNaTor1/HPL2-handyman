/*
 * Copyright © 2026 HPL2-handyman contributors
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef HPL_VITA_STARTUP_POLICY_H
#define HPL_VITA_STARTUP_POLICY_H

#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>

#include <string>

namespace hpl
{
	static const long long HPL2_VITA_SHADER_COMPILER_MIN_BYTES = 64 * 1024;
	static const long long HPL2_VITA_SHADER_COMPILER_MAX_BYTES = 16 * 1024 * 1024;

	enum eVitaRetailRootStatus
	{
		eVitaRetailRootStatus_Missing,
		eVitaRetailRootStatus_Found,
		eVitaRetailRootStatus_Ambiguous,
		eVitaRetailRootStatus_Unreadable
	};

	enum eVitaShaderCompilerFileStatus
	{
		eVitaShaderCompilerFileStatus_Missing,
		eVitaShaderCompilerFileStatus_Unreadable,
		eVitaShaderCompilerFileStatus_Invalid,
		eVitaShaderCompilerFileStatus_Valid
	};

	enum eVitaShaderCompilerAction
	{
		eVitaShaderCompilerAction_UseCanonical,
		eVitaShaderCompilerAction_UsePibExternal,
		eVitaShaderCompilerAction_InstallInbox,
		eVitaShaderCompilerAction_Missing,
		eVitaShaderCompilerAction_InspectionFailed,
		eVitaShaderCompilerAction_InvalidCanonical,
		eVitaShaderCompilerAction_InvalidInbox
	};

	struct cVitaRetailRootResolution
	{
		cVitaRetailRootResolution()
			: mStatus(eVitaRetailRootStatus_Missing), mlCandidateCount(0)
		{
		}

		eVitaRetailRootStatus mStatus;
		std::string msPath;
		unsigned int mlCandidateCount;
	};

	inline bool IsPlausibleVitaShaderCompilerSize(long long alSize)
	{
		return alSize >= HPL2_VITA_SHADER_COMPILER_MIN_BYTES &&
			alSize <= HPL2_VITA_SHADER_COMPILER_MAX_BYTES;
	}

	inline bool HasVitaSelfMagic(const unsigned char *apBytes, size_t alSize)
	{
		return apBytes != NULL && alSize >= 4 &&
			apBytes[0] == 'S' && apBytes[1] == 'C' && apBytes[2] == 'E' &&
			apBytes[3] == 0;
	}

	inline bool IsVitaIoNotFoundResult(int alResult)
	{
		// sceIo* reports errno-style failures in SCE's 0x80010000 range rather
		// than through libc errno.  ENOENT is 0x80010002.  Accept -ENOENT too so
		// the policy remains testable with POSIX-backed host shims.
		return static_cast<unsigned int>(alResult) == 0x80010002u ||
			alResult == -ENOENT;
	}

	inline eVitaShaderCompilerAction ChooseVitaShaderCompilerAction(
		eVitaShaderCompilerFileStatus aCanonical,
		eVitaShaderCompilerFileStatus aPibExternal,
		eVitaShaderCompilerFileStatus aInbox)
	{
		if(aCanonical == eVitaShaderCompilerFileStatus_Valid)
			return eVitaShaderCompilerAction_UseCanonical;
		if(aPibExternal == eVitaShaderCompilerFileStatus_Valid)
			return eVitaShaderCompilerAction_UsePibExternal;
		if(aCanonical == eVitaShaderCompilerFileStatus_Invalid)
			return eVitaShaderCompilerAction_InvalidCanonical;
		if(aCanonical == eVitaShaderCompilerFileStatus_Unreadable)
			return eVitaShaderCompilerAction_InspectionFailed;
		if(aInbox == eVitaShaderCompilerFileStatus_Invalid)
			return eVitaShaderCompilerAction_InvalidInbox;
		if(aInbox == eVitaShaderCompilerFileStatus_Unreadable)
			return eVitaShaderCompilerAction_InspectionFailed;
		if(aInbox == eVitaShaderCompilerFileStatus_Valid)
			return eVitaShaderCompilerAction_InstallInbox;
		if(aPibExternal == eVitaShaderCompilerFileStatus_Unreadable)
			return eVitaShaderCompilerAction_InspectionFailed;
		return eVitaShaderCompilerAction_Missing;
	}

	inline bool IsRegularVitaRetailFile(const std::string& asPath)
	{
		struct stat info;
		return lstat(asPath.c_str(), &info) == 0 && S_ISREG(info.st_mode) &&
			info.st_size > 0;
	}

	inline bool LooksLikeVitaRetailRoot(const std::string& asRoot)
	{
		static const char *requiredFiles[] =
		{
			"resources.cfg",
			"materials.cfg",
			"config/main_init.cfg",
			"config/game.cfg",
			"maps/main/ch01/00_rainy_hall.map"
		};

		for(size_t i = 0; i < sizeof(requiredFiles) / sizeof(requiredFiles[0]); ++i)
		{
			if(!IsRegularVitaRetailFile(asRoot + "/" + requiredFiles[i]))
				return false;
		}
		return true;
	}

	/*
	 * Accept the documented root directly, or exactly one immediate directory
	 * copied from Steam beneath it. More than one valid root is deliberately an
	 * error so startup never silently chooses the wrong legal installation.
	 */
	inline cVitaRetailRootResolution ResolveVitaRetailRoot(
		const std::string& asContainer)
	{
		cVitaRetailRootResolution result;
		struct stat containerInfo;
		if(lstat(asContainer.c_str(), &containerInfo) != 0 ||
			!S_ISDIR(containerInfo.st_mode))
			return result;

		if(LooksLikeVitaRetailRoot(asContainer))
		{
			result.msPath = asContainer;
			++result.mlCandidateCount;
		}

		DIR *directory = opendir(asContainer.c_str());
		if(directory == NULL)
		{
			result.mStatus = eVitaRetailRootStatus_Unreadable;
			result.msPath.clear();
			return result;
		}

		bool readFailed = false;
		for(;;)
		{
			errno = 0;
			struct dirent *entry = readdir(directory);
			if(entry == NULL)
			{
				readFailed = errno != 0;
				break;
			}
			if(entry->d_name[0] == '.' &&
				(entry->d_name[1] == '\0' ||
					(entry->d_name[1] == '.' && entry->d_name[2] == '\0')))
				continue;

			const std::string candidate = asContainer + "/" + entry->d_name;
			struct stat candidateInfo;
			if(lstat(candidate.c_str(), &candidateInfo) != 0 ||
				!S_ISDIR(candidateInfo.st_mode) ||
				!LooksLikeVitaRetailRoot(candidate))
				continue;

			if(result.mlCandidateCount == 0) result.msPath = candidate;
			++result.mlCandidateCount;
		}
		if(closedir(directory) != 0) readFailed = true;
		if(readFailed)
		{
			result.mStatus = eVitaRetailRootStatus_Unreadable;
			result.msPath.clear();
			return result;
		}

		if(result.mlCandidateCount == 1)
			result.mStatus = eVitaRetailRootStatus_Found;
		else if(result.mlCandidateCount > 1)
		{
			result.mStatus = eVitaRetailRootStatus_Ambiguous;
			result.msPath.clear();
		}
		return result;
	}
}

#endif // HPL_VITA_STARTUP_POLICY_H
