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

#include "impl/GpuShaderVitaGxm.h"

#if defined(HPL2_VITA)

#include "impl/VitaGxmShaderCachePolicy.h"
#include "impl/VitaGxmShaderCompilePolicy.h"
#if defined(HPL2_VITA_RUNTIME_SHADER_COMPILER)
#include "impl/VitaShaderCompilerModule.h"
#endif

#include "system/LowLevelSystem.h"

#if defined(HPL2_VITA_RUNTIME_SHADER_COMPILER)
#include <vitashark.h>
#endif

#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>

#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace hpl
{
	namespace
	{
		static const size_t kGxmProgramAlignment = 16;
#if defined(HPL2_VITA_RUNTIME_SHADER_COMPILER)
		static const size_t kMinimumGxmProgramBytes = 12;
		static const size_t kMaximumGxmProgramBytes = 4u * 1024u * 1024u;
		static const size_t kMaximumDiagnosticBytes = 384;
		static const unsigned int kMaximumDiagnostics = 16;
		cVitaGxmShaderCompilerSession *gpActiveCompilerSession = NULL;
		bool gbPrintCompilerDiagnostics = false;
		unsigned int glCompilerDiagnosticCount = 0;

		const char *GpuShaderStageName(eGpuShaderType aType)
		{
			switch(aType)
			{
			case eGpuShaderType_Vertex: return "vertex";
			case eGpuShaderType_Fragment: return "fragment";
			default: return "invalid";
			}
		}
#endif

		void CopyBoundedLabel(const char *apInput, char *apOutput,
			size_t alOutputSize)
		{
			if(apOutput == NULL || alOutputSize == 0) return;
			if(apInput == NULL) apInput = "<unnamed>";
			size_t i = 0;
			for(; i + 1 < alOutputSize && apInput[i] != '\0'; ++i)
			{
				const unsigned char value =
					static_cast<unsigned char>(apInput[i]);
				apOutput[i] = value >= 32 && value < 127
					? static_cast<char>(value) : ' ';
			}
			apOutput[i] = '\0';
		}

#if defined(HPL2_VITA_RUNTIME_SHADER_COMPILER)
		void VitaGxmCompilerLogCallback(const char *apMessage,
			shark_log_level aLevel, int alLine)
		{
			if(!gbPrintCompilerDiagnostics) return;
			if(glCompilerDiagnosticCount >= kMaximumDiagnostics)
			{
				if(glCompilerDiagnosticCount == kMaximumDiagnostics)
				{
					Warning("Vita Cg compiler: additional diagnostics suppressed.\n");
					++glCompilerDiagnosticCount;
				}
				return;
			}
			++glCompilerDiagnosticCount;

			char message[kMaximumDiagnosticBytes + 1];
			CopyBoundedLabel(apMessage, message, sizeof(message));
			const char *pLevel = aLevel == SHARK_LOG_ERROR ? "error" :
				(aLevel == SHARK_LOG_WARNING ? "warning" : "info");
			if(alLine >= 0)
				Warning("Vita Cg compiler %s at line %d: %s\n",
					pLevel, alLine, message);
			else
				Warning("Vita Cg compiler %s: %s\n", pLevel, message);
		}

		const char *CompilerPreparationFailureName(
			eVitaShaderCompilerPreparation aPreparation)
		{
			switch(aPreparation)
			{
			case eVitaShaderCompilerPreparation_Missing:
				return "module missing";
			case eVitaShaderCompilerPreparation_InspectionFailed:
				return "module inspection failed";
			case eVitaShaderCompilerPreparation_InvalidCanonical:
				return "canonical module invalid";
			case eVitaShaderCompilerPreparation_InvalidInbox:
				return "inbox module invalid";
			case eVitaShaderCompilerPreparation_InstallFailed:
				return "atomic module install failed";
			default:
				return "module path unavailable";
			}
		}

		uint32_t ReadLittleEndianU32(const unsigned char *apData)
		{
			return static_cast<uint32_t>(apData[0]) |
				(static_cast<uint32_t>(apData[1]) << 8) |
				(static_cast<uint32_t>(apData[2]) << 16) |
				(static_cast<uint32_t>(apData[3]) << 24);
		}

		bool ValidateCompilerEnvelope(const SceGxmProgram *apProgram,
			uint32_t alCompilerSize, uint32_t& alDeclaredSize)
		{
			alDeclaredSize = 0;
			if(apProgram == NULL ||
				alCompilerSize < kMinimumGxmProgramBytes ||
				alCompilerSize > kMaximumGxmProgramBytes)
				return false;

			const unsigned char *pBytes =
				reinterpret_cast<const unsigned char *>(apProgram);
			if(pBytes[0] != 'G' || pBytes[1] != 'X' || pBytes[2] != 'P' ||
				pBytes[3] != 0)
				return false;

			const uint32_t declaredSize = ReadLittleEndianU32(pBytes + 8);
			if(declaredSize < kMinimumGxmProgramBytes ||
				declaredSize > alCompilerSize ||
				alCompilerSize - declaredSize > 3)
				return false;
			for(uint32_t i = declaredSize; i < alCompilerSize; ++i)
			{
				if(pBytes[i] != 0) return false;
			}
			alDeclaredSize = declaredSize;
			return true;
		}
#endif

		bool IsTextCgSource(const char *apSource, size_t alSize)
		{
			if(apSource == NULL || alSize == 0 ||
				alSize > cGpuShaderVitaGxm::kMaximumSourceBytes)
				return false;
			/* Raw GXP begins with "GXP\\0"; reject even a truncated string view. */
			if(alSize >= 3 && apSource[0] == 'G' && apSource[1] == 'X' &&
				apSource[2] == 'P')
				return false;
			return memchr(apSource, '\0', alSize) == NULL;
		}

		size_t BoundedStringLength(const char *apText, size_t alMaximum)
		{
			if(apText == NULL) return 0;
			size_t size = 0;
			while(size < alMaximum && apText[size] != '\0') ++size;
			return size;
		}

		bool ReadCacheBytes(SceUID aFile, void *apDestination, size_t alSize)
		{
			unsigned char *pDestination =
				static_cast<unsigned char *>(apDestination);
			size_t read = 0;
			while(read < alSize)
			{
				const SceSSize result = sceIoRead(aFile, pDestination + read,
					static_cast<SceSize>(alSize - read));
				if(result <= 0) return false;
				read += static_cast<size_t>(result);
			}
			return true;
		}

#if defined(HPL2_VITA_RUNTIME_SHADER_COMPILER)
		bool WriteCacheBytes(SceUID aFile, const void *apSource, size_t alSize)
		{
			const unsigned char *pSource =
				static_cast<const unsigned char *>(apSource);
			size_t written = 0;
			while(written < alSize)
			{
				const SceSSize result = sceIoWrite(aFile, pSource + written,
					static_cast<SceSize>(alSize - written));
				if(result <= 0) return false;
				written += static_cast<size_t>(result);
			}
			return true;
		}

		bool EnsureShaderCacheDirectory()
		{
			(void)sceIoMkdir("ux0:data", 0777);
			(void)sceIoMkdir("ux0:data/Amnesia", 0777);
			(void)sceIoMkdir(kVitaGxmShaderCacheWritableDirectory, 0777);
			SceIoStat info;
			memset(&info, 0, sizeof(info));
			return sceIoGetstat(kVitaGxmShaderCacheWritableDirectory, &info) >= 0 &&
				SCE_S_ISDIR(info.st_mode) != 0;
		}
#endif

		eVitaGxmShaderCacheEntryState LoadCachedGxmProgram(
			const cVitaGxmShaderCacheKey& aKey, eGpuShaderType aType,
			eVitaGxmShaderCacheLocation aLocation,
			void *&apProgram, uint32_t& alProgramSize)
		{
			apProgram = NULL;
			alProgramSize = 0;
			char path[kVitaGxmShaderCacheMaximumPath];
			if(!VitaGxmBuildShaderCachePath(aKey, aLocation, path,
				sizeof(path), false))
				return eVitaGxmShaderCacheEntryState_Rejected;

			SceIoStat info;
			memset(&info, 0, sizeof(info));
			if(sceIoGetstat(path, &info) < 0)
				return eVitaGxmShaderCacheEntryState_Missing;
			if(SCE_S_ISREG(info.st_mode) == 0 ||
				static_cast<uint64_t>(info.st_size) <
					kVitaGxmShaderCacheEnvelopeSize +
					kVitaGxmShaderCacheMinimumProgramSize ||
				static_cast<uint64_t>(info.st_size) >
					kVitaGxmShaderCacheEnvelopeSize +
					kVitaGxmShaderCacheMaximumProgramSize)
				return eVitaGxmShaderCacheEntryState_Rejected;

			SceUID file = sceIoOpen(path, SCE_O_RDONLY, 0);
			if(file < 0) return eVitaGxmShaderCacheEntryState_Rejected;
			unsigned char header[kVitaGxmShaderCacheEnvelopeSize];
			cVitaGxmShaderCacheEnvelope envelope;
			bool valid = ReadCacheBytes(file, header, sizeof(header)) &&
				VitaGxmDecodeShaderCacheEnvelope(header, sizeof(header), aKey,
					static_cast<size_t>(info.st_size), envelope) ==
					eVitaGxmShaderCacheValidation_Valid;

			void *pOwnedProgram = NULL;
			if(valid)
			{
				const size_t allocationSize =
					(static_cast<size_t>(envelope.mlProgramSize) +
						kGxmProgramAlignment - 1) & ~(kGxmProgramAlignment - 1);
				pOwnedProgram = memalign(kGxmProgramAlignment, allocationSize);
				valid = pOwnedProgram != NULL;
				if(valid)
				{
					memset(pOwnedProgram, 0, allocationSize);
					valid = ReadCacheBytes(file, pOwnedProgram,
						envelope.mlProgramSize);
				}
			}
			if(sceIoClose(file) < 0) valid = false;

			if(valid)
			{
				const unsigned char *pBytes =
					static_cast<const unsigned char *>(pOwnedProgram);
				valid = VitaGxmValidateShaderCachePayload(envelope, pBytes,
					envelope.mlProgramSize) ==
						eVitaGxmShaderCacheValidation_Valid;
			}
			if(valid)
			{
				const SceGxmProgram *pGxmProgram =
					static_cast<const SceGxmProgram *>(pOwnedProgram);
				const SceGxmProgramType expectedType =
					aType == eGpuShaderType_Vertex ? SCE_GXM_VERTEX_PROGRAM :
						SCE_GXM_FRAGMENT_PROGRAM;
				valid = (reinterpret_cast<uintptr_t>(pOwnedProgram) & 3u) == 0 &&
					sceGxmProgramCheck(pGxmProgram) == 0 &&
					sceGxmProgramGetSize(pGxmProgram) == envelope.mlProgramSize &&
					sceGxmProgramGetType(pGxmProgram) == expectedType;
			}

			if(!valid)
			{
				free(pOwnedProgram);
				return eVitaGxmShaderCacheEntryState_Rejected;
			}
			apProgram = pOwnedProgram;
			alProgramSize = envelope.mlProgramSize;
			return eVitaGxmShaderCacheEntryState_Valid;
		}

#if defined(HPL2_VITA_RUNTIME_SHADER_COMPILER)
		bool StoreCachedGxmProgram(const cVitaGxmShaderCacheKey& aKey,
			const void *apProgram, uint32_t alProgramSize)
		{
			if(apProgram == NULL || !EnsureShaderCacheDirectory()) return false;
			cVitaGxmShaderCacheEnvelope envelope;
			envelope.mKey = aKey;
			envelope.mlProgramSize = alProgramSize;
			envelope.mlProgramFnv1a64 = VitaGxmShaderCacheFnv1a64(
				apProgram, alProgramSize);
			if(VitaGxmValidateShaderCachePayload(envelope,
				static_cast<const unsigned char *>(apProgram), alProgramSize) !=
					eVitaGxmShaderCacheValidation_Valid)
				return false;

			unsigned char header[kVitaGxmShaderCacheEnvelopeSize];
			if(!VitaGxmEncodeShaderCacheEnvelope(envelope, header,
				sizeof(header)))
				return false;
			char path[kVitaGxmShaderCacheMaximumPath];
			char temporary[kVitaGxmShaderCacheMaximumPath];
			if(!VitaGxmBuildShaderCachePath(aKey,
				eVitaGxmShaderCacheLocation_Writable, path, sizeof(path), false) ||
				!VitaGxmBuildShaderCachePath(aKey,
					eVitaGxmShaderCacheLocation_Writable, temporary,
					sizeof(temporary), true))
				return false;

			(void)sceIoRemove(temporary);
			SceUID file = sceIoOpen(temporary,
				SCE_O_WRONLY | SCE_O_CREAT | SCE_O_EXCL, 0666);
			if(file < 0) return false;
			bool succeeded = WriteCacheBytes(file, header, sizeof(header)) &&
				WriteCacheBytes(file, apProgram, alProgramSize) &&
				sceIoSyncByFd(file, 0) >= 0;
			if(sceIoClose(file) < 0) succeeded = false;
			if(!succeeded)
			{
				(void)sceIoRemove(temporary);
				return false;
			}

			/*
			 * A destination can only be an entry that failed the bounded loader;
			 * remove it after the replacement is fully written and synced.  A crash
			 * can therefore leave either the old rejected file or no file, never a
			 * partial program at the final path.
			 */
			(void)sceIoRemove(path);
			if(sceIoRename(temporary, path) < 0)
			{
				(void)sceIoRemove(temporary);
				return false;
			}
			(void)sceIoSync("ux0:", 0);
			return true;
		}
#endif
	}

#if defined(HPL2_VITA_RUNTIME_SHADER_COMPILER)
	cVitaGxmShaderCompilerSession::cVitaGxmShaderCompilerSession()
		: mbInitialized(false), mbCompileActive(false)
	{
	}

	cVitaGxmShaderCompilerSession::~cVitaGxmShaderCompilerSession()
	{
		Shutdown();
	}
	bool cVitaGxmShaderCompilerSession::Initialize(bool abPrintInfoIfFail)
	{
		if(mbInitialized) return true;
		if(gpActiveCompilerSession != NULL &&
			gpActiveCompilerSession != this)
		{
			if(abPrintInfoIfFail)
				Warning("Vita Cg compiler initialization rejected: another native "
					"compiler session owns vitaShaRK.\n");
			return false;
		}

		const eVitaShaderCompilerPreparation preparation =
			PrepareVitaShaderCompiler();
		const char *pModulePath =
			GetPreparedVitaShaderCompilerPath(preparation);
		if(pModulePath == NULL)
		{
			if(abPrintInfoIfFail)
				Warning("Vita Cg compiler initialization failed: %s.\n",
					CompilerPreparationFailureName(preparation));
			return false;
		}

		const int result = shark_init(pModulePath);
		if(result < 0)
		{
			if(abPrintInfoIfFail)
				Warning("Vita Cg compiler initialization failed (0x%08X).\n",
					static_cast<unsigned int>(result));
			return false;
		}

		gpActiveCompilerSession = this;
		mbInitialized = true;
		shark_install_log_cb(VitaGxmCompilerLogCallback);
		/* Match the diagnostic capture session while bounding our callback output. */
		shark_set_warnings_level(SHARK_WARN_HIGH);
		Log(" Vita native-GXM Cg compiler session ready.\n");
		return true;
	}

	void cVitaGxmShaderCompilerSession::Shutdown()
	{
		if(!mbInitialized) return;
		/* Compilation is synchronous; ordinary ownership cannot reach this state. */
		if(mbCompileActive)
			Warning("Vita Cg compiler forced teardown during an active compile.\n");
		gbPrintCompilerDiagnostics = false;
		shark_install_log_cb(NULL);
		shark_clear_output();
		shark_end();
		if(gpActiveCompilerSession == this) gpActiveCompilerSession = NULL;
		mbCompileActive = false;
		mbInitialized = false;
	}

	bool cVitaGxmShaderCompilerSession::CompileCgProgram(
		const char *apSource, size_t alSourceSize, eGpuShaderType aType,
		const char *apDiagnosticName, bool abPrintInfoIfFail,
		void *&apProgram, uint32_t& alProgramSize)
	{
		apProgram = NULL;
		alProgramSize = 0;
		char name[97];
		CopyBoundedLabel(apDiagnosticName, name, sizeof(name));
		if(!IsTextCgSource(apSource, alSourceSize) ||
			(aType != eGpuShaderType_Vertex &&
			 aType != eGpuShaderType_Fragment))
		{
			if(abPrintInfoIfFail)
				Warning("Vita Cg shader '%s' rejected invalid textual %s input.\n",
					name, GpuShaderStageName(aType));
			return false;
		}
		const eVitaGxmForwardStage catalogStage =
			aType == eGpuShaderType_Vertex
				? eVitaGxmForwardStage_Vertex
				: eVitaGxmForwardStage_Fragment;
		const cVitaGxmShaderCompileDecision admission =
			VitaGxmClassifyShaderCompile(name, catalogStage,
				apSource, alSourceSize);
		if(admission.mAdmission != eVitaGxmShaderCompileAdmission_Allowed)
		{
			if(abPrintInfoIfFail)
				Warning("Vita Cg shader '%s' rejected before compiler startup: %s.\n",
					name, VitaGxmShaderCompileAdmissionName(
						admission.mAdmission));
			return false;
		}
		if(mbCompileActive)
		{
			if(abPrintInfoIfFail)
				Warning("Vita Cg shader '%s' rejected a reentrant compile.\n", name);
			return false;
		}
		if(!Initialize(abPrintInfoIfFail)) return false;

		mbCompileActive = true;
		gbPrintCompilerDiagnostics = abPrintInfoIfFail;
		glCompilerDiagnosticCount = 0;
		shark_clear_output();
		/*
		 * vitaShaRK consumes the source byte count through this in/out value and
		 * replaces it with the compiled allocation size. alSourceSize remains the
		 * independently bounded source length for all preceding validation.
		 */
		uint32_t compilerSize = static_cast<uint32_t>(alSourceSize);
		SceGxmProgram *pCompilerProgram = shark_compile_shader_extended(
			apSource, &compilerSize,
			aType == eGpuShaderType_Vertex ? SHARK_VERTEX_SHADER :
				SHARK_FRAGMENT_SHADER,
			SHARK_OPT_FAST, SHARK_ENABLE, SHARK_DISABLE, SHARK_ENABLE);

		uint32_t declaredSize = 0;
		bool succeeded = ValidateCompilerEnvelope(pCompilerProgram,
			compilerSize, declaredSize);
		void *pOwnedProgram = NULL;
		if(succeeded)
		{
			const size_t allocationSize =
				(static_cast<size_t>(compilerSize) + kGxmProgramAlignment - 1) &
				~(kGxmProgramAlignment - 1);
			pOwnedProgram = memalign(kGxmProgramAlignment, allocationSize);
			if(pOwnedProgram != NULL)
			{
				memset(pOwnedProgram, 0, allocationSize);
				memcpy(pOwnedProgram, pCompilerProgram, compilerSize);
			}
			else
			{
				succeeded = false;
			}
		}

		/* pCompilerProgram is invalid after this point. */
		shark_clear_output();
		gbPrintCompilerDiagnostics = false;
		mbCompileActive = false;

		if(succeeded)
		{
			const SceGxmProgram *pOwned =
				static_cast<const SceGxmProgram *>(pOwnedProgram);
			const SceGxmProgramType expectedType =
				aType == eGpuShaderType_Vertex ? SCE_GXM_VERTEX_PROGRAM :
					SCE_GXM_FRAGMENT_PROGRAM;
			if((reinterpret_cast<uintptr_t>(pOwnedProgram) & 3u) != 0 ||
				sceGxmProgramCheck(pOwned) != 0 ||
				sceGxmProgramGetSize(pOwned) != declaredSize ||
				sceGxmProgramGetType(pOwned) != expectedType)
				succeeded = false;
		}

		if(!succeeded)
		{
			free(pOwnedProgram);
			if(abPrintInfoIfFail)
				Warning("Vita Cg shader '%s' failed bounded compilation or GXM "
					"%s validation.\n", name, GpuShaderStageName(aType));
			return false;
		}

		apProgram = pOwnedProgram;
		alProgramSize = declaredSize;
		return true;
	}
#endif

#if defined(HPL2_VITA_RUNTIME_SHADER_COMPILER)
	cGpuShaderVitaGxm::cGpuShaderVitaGxm(const tString& asName,
		eGpuShaderType aType,
		cVitaGxmShaderCompilerSession& aCompilerSession,
		bool abUsePersistentCache)
		: iGpuShader(asName, _W(""), aType, eGpuProgramFormat_CG),
		  mpCompilerSession(&aCompilerSession),
		  mbUsePersistentCache(abUsePersistentCache), mpProgramMemory(NULL),
		  mlProgramSize(0)
	{
	}
#else
	cGpuShaderVitaGxm::cGpuShaderVitaGxm(const tString& asName,
		eGpuShaderType aType, bool abUsePersistentCache)
		: iGpuShader(asName, _W(""), aType, eGpuProgramFormat_CG),
		  mbUsePersistentCache(abUsePersistentCache), mpProgramMemory(NULL),
		  mlProgramSize(0)
	{
	}
#endif

	cGpuShaderVitaGxm::~cGpuShaderVitaGxm()
	{
		Unload();
	}

	void cGpuShaderVitaGxm::Unload()
	{
		free(mpProgramMemory);
		mpProgramMemory = NULL;
		mlProgramSize = 0;
		mlSize = 0;
	}

	bool cGpuShaderVitaGxm::CreateFromFile(const tWString& asFile,
		const tString& asEntry, bool abPrintInfoIfFail)
	{
		(void)asFile;
		(void)asEntry;
		char name[97];
		CopyBoundedLabel(msName.c_str(), name, sizeof(name));
		if(abPrintInfoIfFail)
			Warning("Vita Cg shader '%s' rejected file-backed source before "
				"I/O; native programs must use the pinned in-memory catalog.\n",
				name);
		return false;
	}

	bool cGpuShaderVitaGxm::CreateFromString(const char *apStringData,
		const tString& asEntry, bool abPrintInfoIfFail)
	{
		char name[97];
		char entry[65];
		CopyBoundedLabel(msName.c_str(), name, sizeof(name));
		CopyBoundedLabel(asEntry.c_str(), entry, sizeof(entry));
		if(asEntry != "main")
		{
			if(abPrintInfoIfFail)
				Warning("Vita Cg shader '%s' rejected entry '%s'; the native "
					"catalog accepts only main.\n", name, entry);
			return false;
		}

		const size_t sourceSize = BoundedStringLength(apStringData,
			kMaximumSourceBytes + 1);
		if(!IsTextCgSource(apStringData, sourceSize))
		{
			if(abPrintInfoIfFail)
				Warning("Vita Cg shader '%s' rejected invalid, binary, empty, "
					"or oversized source.\n", name);
			return false;
		}
		if(mShaderType != eGpuShaderType_Vertex &&
			mShaderType != eGpuShaderType_Fragment)
			return false;
		const eVitaGxmForwardStage catalogStage =
			mShaderType == eGpuShaderType_Vertex
				? eVitaGxmForwardStage_Vertex
				: eVitaGxmForwardStage_Fragment;
		const cVitaGxmShaderCompileDecision admission =
			VitaGxmClassifyShaderCompile(name, catalogStage,
				apStringData, sourceSize);
		cVitaGxmShaderCacheKey cacheKey;
		if(!VitaGxmMakeShaderCacheKey(admission, apStringData,
			sourceSize, cacheKey))
		{
			if(abPrintInfoIfFail)
				Warning("Vita Cg shader '%s' rejected before cache/compiler access: "
					"%s.\n", name,
					VitaGxmShaderCompileAdmissionName(admission.mAdmission));
			return false;
		}

		void *pNewProgram = NULL;
		uint32_t newProgramSize = 0;
		eVitaGxmShaderCacheEntryState writableState =
			eVitaGxmShaderCacheEntryState_Missing;
		eVitaGxmShaderCacheEntryState bundledState =
			eVitaGxmShaderCacheEntryState_Missing;
		if(mbUsePersistentCache)
		{
			writableState = LoadCachedGxmProgram(cacheKey, mShaderType,
				eVitaGxmShaderCacheLocation_Writable,
				pNewProgram, newProgramSize);
			if(writableState == eVitaGxmShaderCacheEntryState_Rejected &&
				abPrintInfoIfFail)
				Warning("Vita GXM writable shader cache entry for '%s' was "
					"rejected; trying the bundled entry.\n", name);

			if(VitaGxmShouldProbeBundledShaderCache(writableState))
			{
				bundledState = LoadCachedGxmProgram(cacheKey, mShaderType,
					eVitaGxmShaderCacheLocation_Bundled,
					pNewProgram, newProgramSize);
				if(bundledState == eVitaGxmShaderCacheEntryState_Rejected &&
					abPrintInfoIfFail)
#if defined(HPL2_VITA_RUNTIME_SHADER_COMPILER)
					Warning("Vita GXM bundled shader cache entry for '%s' was "
						"rejected; compiler recovery is required.\n", name);
#else
					Warning("Vita GXM bundled shader cache entry for '%s' was "
						"rejected; this cache-only Release cannot continue.\n", name);
#endif
			}
		}

		const eVitaGxmShaderCacheSelection cacheSelection =
			VitaGxmSelectShaderCacheEntry(writableState, bundledState);
		if(cacheSelection == eVitaGxmShaderCacheSelection_Compile)
		{
#if defined(HPL2_VITA_RUNTIME_SHADER_COMPILER)
			if(mbUsePersistentCache && abPrintInfoIfFail)
				Warning("Vita GXM shader cache miss for '%s' "
					"(writable=%s, bundled=%s); compiling the exact catalog "
					"source.\n", name,
					VitaGxmShaderCacheEntryStateName(writableState),
					VitaGxmShaderCacheEntryStateName(bundledState));
			if(mpCompilerSession == NULL ||
				!mpCompilerSession->CompileCgProgram(apStringData, sourceSize,
					mShaderType, msName.c_str(), abPrintInfoIfFail,
					pNewProgram, newProgramSize))
				return false;
			if(mbUsePersistentCache &&
				!StoreCachedGxmProgram(cacheKey, pNewProgram, newProgramSize) &&
				abPrintInfoIfFail)
				Warning("Vita GXM shader cache write for '%s' failed; continuing "
					"with the validated in-memory program.\n", name);
#else
			if(abPrintInfoIfFail)
				Warning("Vita GXM shader '%s' unavailable "
					"(writable=%s, bundled=%s); this cache-only Release build "
					"contains no runtime compiler. Reinstall a complete official "
					"VPK.\n", name,
					VitaGxmShaderCacheEntryStateName(writableState),
					VitaGxmShaderCacheEntryStateName(bundledState));
			return false;
#endif
		}

		free(mpProgramMemory);
		mpProgramMemory = pNewProgram;
		mlProgramSize = newProgramSize;
		mlSize = newProgramSize;
		return true;
	}
}

#endif // HPL2_VITA
