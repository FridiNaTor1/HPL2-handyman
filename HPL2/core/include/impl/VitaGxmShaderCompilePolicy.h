/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_VITA_GXM_SHADER_COMPILE_POLICY_H
#define HPL_VITA_GXM_SHADER_COMPILE_POLICY_H

#include "impl/VitaGxmForwardShaderSources.h"

#include <cstring>

namespace hpl
{
	enum eVitaGxmShaderCompileAdmission
	{
		eVitaGxmShaderCompileAdmission_Allowed = 0,
		eVitaGxmShaderCompileAdmission_InvalidArgument,
		eVitaGxmShaderCompileAdmission_UnsupportedName,
		eVitaGxmShaderCompileAdmission_CatalogUnavailable,
		eVitaGxmShaderCompileAdmission_SourceMismatch
	};

	struct cVitaGxmShaderCompileDecision
	{
		cVitaGxmShaderCompileDecision()
			: mAdmission(eVitaGxmShaderCompileAdmission_InvalidArgument),
			  mProgram(eVitaGxmForwardProgram_Count),
			  mStage(static_cast<eVitaGxmForwardStage>(-1))
		{
		}

		eVitaGxmShaderCompileAdmission mAdmission;
		eVitaGxmForwardProgram mProgram;
		eVitaGxmForwardStage mStage;
	};

	inline const char *VitaGxmShaderCompileAdmissionName(
		eVitaGxmShaderCompileAdmission aAdmission)
	{
		switch(aAdmission)
		{
		case eVitaGxmShaderCompileAdmission_Allowed:
			return "allowed";
		case eVitaGxmShaderCompileAdmission_InvalidArgument:
			return "invalid argument";
		case eVitaGxmShaderCompileAdmission_UnsupportedName:
			return "unsupported shader name";
		case eVitaGxmShaderCompileAdmission_CatalogUnavailable:
			return "catalog unavailable";
		case eVitaGxmShaderCompileAdmission_SourceMismatch:
			return "source mismatch";
		default:
			return "invalid admission";
		}
	}

	inline bool VitaGxmForwardShaderNameHasSuffix(const char *apName,
		const char *apProgramName, const char *apSuffix)
	{
		if(apName == NULL || apProgramName == NULL || apSuffix == NULL)
			return false;
		const size_t nameSize = std::strlen(apName);
		const size_t programSize = std::strlen(apProgramName);
		const size_t suffixSize = std::strlen(apSuffix);
		return nameSize == programSize + suffixSize &&
			std::memcmp(apName, apProgramName, programSize) == 0 &&
			std::memcmp(apName + programSize, apSuffix, suffixSize) == 0;
	}

	inline bool VitaGxmForwardShaderNameMatches(
		const char *apName, const char *apProgramName,
		eVitaGxmForwardStage aStage)
	{
		if(aStage == eVitaGxmForwardStage_Vertex)
			return VitaGxmForwardShaderNameHasSuffix(
				apName, apProgramName, "Vertex") ||
				VitaGxmForwardShaderNameHasSuffix(
					apName, apProgramName, ".vert");
		if(aStage == eVitaGxmForwardStage_Fragment)
			return VitaGxmForwardShaderNameHasSuffix(
				apName, apProgramName, "Fragment") ||
				VitaGxmForwardShaderNameHasSuffix(
					apName, apProgramName, ".frag");
		return false;
	}

	/*
	 * libshacccg has process-global state and may not recover from malformed or
	 * unsupported input. Admit only an exact, identity-checked catalog source
	 * paired with its exact production or native-harness stage name.
	 */
	inline cVitaGxmShaderCompileDecision VitaGxmClassifyShaderCompile(
		const char *apName, eVitaGxmForwardStage aStage,
		const char *apSource, size_t alSourceSize)
	{
		cVitaGxmShaderCompileDecision decision;
		decision.mStage = aStage;
		if(apName == NULL || apName[0] == 0 || apSource == NULL ||
			alSourceSize == 0 ||
			(aStage != eVitaGxmForwardStage_Vertex &&
			 aStage != eVitaGxmForwardStage_Fragment))
			return decision;

		for(int programIndex = 0;
			programIndex < eVitaGxmForwardProgram_Count; ++programIndex)
		{
			const eVitaGxmForwardProgram program =
				static_cast<eVitaGxmForwardProgram>(programIndex);
			const cVitaGxmForwardProgramContract *pContract =
				VitaGxmGetForwardProgramContract(program);
			if(pContract == NULL ||
				!VitaGxmForwardShaderNameMatches(
					apName, pContract->mpName, aStage))
				continue;

			decision.mProgram = program;
			cVitaGxmForwardShaderSourceView catalog;
			if(!VitaGxmGetForwardShaderSource(program, aStage, catalog) ||
				catalog.mpSource == NULL)
			{
				decision.mAdmission =
					eVitaGxmShaderCompileAdmission_CatalogUnavailable;
				return decision;
			}
			if(catalog.mlSourceSize != alSourceSize ||
				std::memcmp(catalog.mpSource, apSource, alSourceSize) != 0)
			{
				decision.mAdmission =
					eVitaGxmShaderCompileAdmission_SourceMismatch;
				return decision;
			}

			decision.mAdmission = eVitaGxmShaderCompileAdmission_Allowed;
			return decision;
		}

		decision.mAdmission = eVitaGxmShaderCompileAdmission_UnsupportedName;
		return decision;
	}
}

#endif // HPL_VITA_GXM_SHADER_COMPILE_POLICY_H
