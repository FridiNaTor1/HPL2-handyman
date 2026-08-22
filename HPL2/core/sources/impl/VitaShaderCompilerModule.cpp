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

#include "impl/VitaShaderCompilerModule.h"

#include "impl/VitaStartupPolicy.h"

#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>

#include <stdlib.h>

namespace hpl
{
	static const char *gsVitaShaderCompilerCanonical =
		"ur0:/data/libshacccg.suprx";
	static const char *gsVitaShaderCompilerPibExternal =
		"ur0:data/external/libshacccg.suprx";
	static const char *gsVitaShaderCompilerInbox =
		"ux0:data/Amnesia/libshacccg.suprx";
	static const char *gsVitaShaderCompilerTemporary =
		"ur0:/data/.amnesia-libshacccg.tmp";

	static eVitaShaderCompilerFileStatus InspectVitaShaderCompilerFile(
		const char *apPath, long long *apSize = NULL)
	{
		SceIoStat info = {};
		const int statResult = sceIoGetstat(apPath, &info);
		if(statResult < 0)
			return IsVitaIoNotFoundResult(statResult)
				? eVitaShaderCompilerFileStatus_Missing
				: eVitaShaderCompilerFileStatus_Unreadable;
		if(SCE_S_ISREG(info.st_mode) == 0 ||
			!IsPlausibleVitaShaderCompilerSize((long long)info.st_size))
			return eVitaShaderCompilerFileStatus_Invalid;

		SceUID source = sceIoOpen(apPath, SCE_O_RDONLY, 0);
		if(source < 0) return eVitaShaderCompilerFileStatus_Invalid;
		unsigned char magic[4] = {};
		const SceSSize readSize = sceIoRead(source, magic, sizeof(magic));
		const int closeResult = sceIoClose(source);
		if(readSize != (SceSSize)sizeof(magic) || closeResult < 0 ||
			!HasVitaSelfMagic(magic, sizeof(magic)))
			return eVitaShaderCompilerFileStatus_Invalid;

		if(apSize != NULL) *apSize = (long long)info.st_size;
		return eVitaShaderCompilerFileStatus_Valid;
	}

	/*
	 * Copy only into an absent canonical path. The temporary lives on ur0 too,
	 * so the final rename is atomic and a power loss cannot expose a partial
	 * compiler module under vitaShaRK's standard filename.
	 */
	static bool InstallVitaShaderCompilerAtomically(const char *apSource)
	{
		long long expectedSize = 0;
		if(InspectVitaShaderCompilerFile(apSource, &expectedSize) !=
			eVitaShaderCompilerFileStatus_Valid)
			return false;
		if(InspectVitaShaderCompilerFile(gsVitaShaderCompilerCanonical) !=
			eVitaShaderCompilerFileStatus_Missing)
			return false;

		// Ignore "already exists" for the parent, but never reuse a stale temp.
		sceIoMkdir("ur0:/data", 0777);
		sceIoRemove(gsVitaShaderCompilerTemporary);

		SceUID source = sceIoOpen(apSource, SCE_O_RDONLY, 0);
		if(source < 0) return false;
		SceUID destination = sceIoOpen(gsVitaShaderCompilerTemporary,
			SCE_O_WRONLY | SCE_O_CREAT | SCE_O_EXCL, 0666);
		if(destination < 0)
		{
			sceIoClose(source);
			return false;
		}

		const SceSize bufferSize = 32 * 1024;
		unsigned char *buffer = (unsigned char*)malloc(bufferSize);
		long long copiedSize = 0;
		bool copySucceeded = buffer != NULL;
		while(copySucceeded)
		{
			const SceSSize readSize = sceIoRead(source, buffer, bufferSize);
			if(readSize < 0)
			{
				copySucceeded = false;
				break;
			}
			if(readSize == 0) break;

			SceSSize written = 0;
			while(written < readSize)
			{
				const SceSSize writeSize = sceIoWrite(destination,
					buffer + written, (SceSize)(readSize - written));
				if(writeSize <= 0)
				{
					copySucceeded = false;
					break;
				}
				written += writeSize;
			}
			copiedSize += written;
		}
		free(buffer);

		if(copySucceeded && copiedSize == expectedSize &&
			sceIoSyncByFd(destination, 0) < 0)
			copySucceeded = false;
		if(sceIoClose(source) < 0) copySucceeded = false;
		if(sceIoClose(destination) < 0) copySucceeded = false;

		long long temporarySize = 0;
		if(!copySucceeded ||
			InspectVitaShaderCompilerFile(gsVitaShaderCompilerTemporary,
				&temporarySize) != eVitaShaderCompilerFileStatus_Valid ||
			temporarySize != expectedSize ||
			InspectVitaShaderCompilerFile(gsVitaShaderCompilerCanonical) !=
				eVitaShaderCompilerFileStatus_Missing ||
			sceIoRename(gsVitaShaderCompilerTemporary,
				gsVitaShaderCompilerCanonical) < 0)
		{
			sceIoRemove(gsVitaShaderCompilerTemporary);
			return false;
		}

		sceIoSync("ur0:", 0);
		return InspectVitaShaderCompilerFile(gsVitaShaderCompilerCanonical) ==
			eVitaShaderCompilerFileStatus_Valid;
	}

	eVitaShaderCompilerPreparation PrepareVitaShaderCompiler()
	{
		const eVitaShaderCompilerFileStatus canonical =
			InspectVitaShaderCompilerFile(gsVitaShaderCompilerCanonical);
		const eVitaShaderCompilerFileStatus pibExternal =
			InspectVitaShaderCompilerFile(gsVitaShaderCompilerPibExternal);
		const eVitaShaderCompilerFileStatus inbox =
			InspectVitaShaderCompilerFile(gsVitaShaderCompilerInbox);
		switch(ChooseVitaShaderCompilerAction(canonical, pibExternal, inbox))
		{
		case eVitaShaderCompilerAction_UseCanonical:
			return eVitaShaderCompilerPreparation_Canonical;
		case eVitaShaderCompilerAction_UsePibExternal:
			return eVitaShaderCompilerPreparation_PibExternal;
		case eVitaShaderCompilerAction_InstallInbox:
			return InstallVitaShaderCompilerAtomically(
				gsVitaShaderCompilerInbox)
				? eVitaShaderCompilerPreparation_Installed
				: eVitaShaderCompilerPreparation_InstallFailed;
		case eVitaShaderCompilerAction_InvalidCanonical:
			return eVitaShaderCompilerPreparation_InvalidCanonical;
		case eVitaShaderCompilerAction_InvalidInbox:
			return eVitaShaderCompilerPreparation_InvalidInbox;
		case eVitaShaderCompilerAction_InspectionFailed:
			return eVitaShaderCompilerPreparation_InspectionFailed;
		case eVitaShaderCompilerAction_Missing:
		default:
			return eVitaShaderCompilerPreparation_Missing;
		}
	}

	const char *GetPreparedVitaShaderCompilerPath(
		eVitaShaderCompilerPreparation aPreparation)
	{
		switch(aPreparation)
		{
		case eVitaShaderCompilerPreparation_Canonical:
		case eVitaShaderCompilerPreparation_Installed:
			return gsVitaShaderCompilerCanonical;
		case eVitaShaderCompilerPreparation_PibExternal:
			return gsVitaShaderCompilerPibExternal;
		default:
			return NULL;
		}
	}
}
