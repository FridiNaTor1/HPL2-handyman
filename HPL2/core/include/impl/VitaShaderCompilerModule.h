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

#ifndef HPL_VITA_SHADER_COMPILER_MODULE_H
#define HPL_VITA_SHADER_COMPILER_MODULE_H

namespace hpl
{
	enum eVitaShaderCompilerPreparation
	{
		eVitaShaderCompilerPreparation_Canonical,
		eVitaShaderCompilerPreparation_PibExternal,
		eVitaShaderCompilerPreparation_Installed,
		eVitaShaderCompilerPreparation_Missing,
		eVitaShaderCompilerPreparation_InspectionFailed,
		eVitaShaderCompilerPreparation_InvalidCanonical,
		eVitaShaderCompilerPreparation_InvalidInbox,
		eVitaShaderCompilerPreparation_InstallFailed
	};

	/*
	 * Inspect the supported user-owned module locations and, when appropriate,
	 * atomically install the ux0 inbox copy into vitaShaRK's canonical path.
	 * This prepares storage only; it does not load or initialize vitaShaRK.
	 */
	eVitaShaderCompilerPreparation PrepareVitaShaderCompiler();

	/*
	 * Return the module selected by a successful preparation. Installed copies
	 * resolve to the canonical path. Failure preparations have no selected path.
	 */
	const char *GetPreparedVitaShaderCompilerPath(
		eVitaShaderCompilerPreparation aPreparation);
}

#endif
