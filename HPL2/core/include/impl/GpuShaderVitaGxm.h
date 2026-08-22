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

#ifndef HPL_GPU_SHADER_VITA_GXM_H
#define HPL_GPU_SHADER_VITA_GXM_H

#if defined(HPL2_VITA)

#include "graphics/GPUShader.h"

#include <psp2/gxm.h>

#include <stddef.h>
#include <stdint.h>

namespace hpl
{
#if defined(HPL2_VITA_RUNTIME_SHADER_COMPILER)
	/*
	 * Sole owner of the optional Preview/recovery compiler process session.
	 * Release builds compile out this type, vitaShaRK, SceShaccCg and all module
	 * discovery code.
	 */
	class cVitaGxmShaderCompilerSession
	{
	public:
		cVitaGxmShaderCompilerSession();
		~cVitaGxmShaderCompilerSession();

		bool Initialize(bool abPrintInfoIfFail = true);
		void Shutdown();
		bool IsInitialized() const { return mbInitialized; }

		/*
		 * Compile textual Cg and return an aligned, caller-owned copy of the
		 * validated raw SceGxmProgram. The compiler's transient output is always
		 * cleared before this function returns. The caller releases apProgram with
		 * free().
		 */
		bool CompileCgProgram(const char *apSource, size_t alSourceSize,
			eGpuShaderType aType, const char *apDiagnosticName,
			bool abPrintInfoIfFail, void *&apProgram, uint32_t& alProgramSize);

	private:
		cVitaGxmShaderCompilerSession(
			const cVitaGxmShaderCompilerSession&);
		cVitaGxmShaderCompilerSession& operator=(
			const cVitaGxmShaderCompilerSession&);

		bool mbInitialized;
		bool mbCompileActive;
	};
#endif

	/*
	 * Native-GXM shader resource. Public file-backed input and raw GXP are rejected;
	 * an identity-checked in-memory catalog source resolves through the private
	 * writable cache and then the validated bundle. Preview/recovery builds may
	 * additionally compile an exact catalog miss.
	 */
	class cGpuShaderVitaGxm : public iGpuShader
	{
	public:
		static const size_t kMaximumSourceBytes = 1024u * 1024u;

#if defined(HPL2_VITA_RUNTIME_SHADER_COMPILER)
		cGpuShaderVitaGxm(const tString& asName, eGpuShaderType aType,
			cVitaGxmShaderCompilerSession& aCompilerSession,
			bool abUsePersistentCache);
#else
		cGpuShaderVitaGxm(const tString& asName, eGpuShaderType aType,
			bool abUsePersistentCache);
#endif
		~cGpuShaderVitaGxm() override;

		bool SamplerNeedsTextureUnitSetup() override { return true; }
		bool CreateFromFile(const tWString& asFile,
			const tString& asEntry = "main",
			bool abPrintInfoIfFail = true) override;
		bool CreateFromString(const char *apStringData,
			const tString& asEntry = "main",
			bool abPrintInfoIfFail = true) override;

		bool Reload() override { return false; }
		void Unload() override;
		void Destroy() override { Unload(); }

		const SceGxmProgram *GetProgram() const
		{
			return static_cast<const SceGxmProgram *>(mpProgramMemory);
		}
		uint32_t GetProgramSize() const { return mlProgramSize; }

	private:
		cGpuShaderVitaGxm(const cGpuShaderVitaGxm&);
		cGpuShaderVitaGxm& operator=(const cGpuShaderVitaGxm&);

#if defined(HPL2_VITA_RUNTIME_SHADER_COMPILER)
		cVitaGxmShaderCompilerSession *mpCompilerSession;
#endif
		bool mbUsePersistentCache;
		void *mpProgramMemory;
		uint32_t mlProgramSize;
	};
}

#endif // HPL2_VITA

#endif // HPL_GPU_SHADER_VITA_GXM_H
