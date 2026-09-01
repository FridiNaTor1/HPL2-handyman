/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "impl/VitaGxmShaderCompilePolicy.h"

#include <cstdlib>
#include <iostream>
#include <string>

namespace
{
	int gFailures = 0;

	void Check(bool abCondition, const std::string& asMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << asMessage << "\n";
		++gFailures;
	}

	std::string StageName(const char *apProgram,
		hpl::eVitaGxmForwardStage aStage, bool abHarnessAlias)
	{
		std::string name(apProgram);
		if(aStage == hpl::eVitaGxmForwardStage_Vertex)
			name += abHarnessAlias ? ".vert" : "Vertex";
		else
			name += abHarnessAlias ? ".frag" : "Fragment";
		return name;
	}

	void TestCatalogAdmission()
	{
		using namespace hpl;
		unsigned int admittedStages = 0;
		for(int programIndex = 0;
			programIndex < eVitaGxmForwardProgram_Count; ++programIndex)
		{
			const eVitaGxmForwardProgram program =
				static_cast<eVitaGxmForwardProgram>(programIndex);
			const cVitaGxmForwardProgramContract *pContract =
				VitaGxmGetForwardProgramContract(program);
			Check(pContract != NULL, "every native program has a contract");
			if(pContract == NULL) continue;

			for(int stageIndex = 0; stageIndex < 2; ++stageIndex)
			{
				const eVitaGxmForwardStage stage = stageIndex == 0
					? eVitaGxmForwardStage_Vertex
					: eVitaGxmForwardStage_Fragment;
				cVitaGxmForwardShaderSourceView source;
				Check(VitaGxmGetForwardShaderSource(program, stage, source),
					"every native stage has an identity-checked source");
				if(source.mpSource == NULL) continue;

				for(int alias = 0; alias < 2; ++alias)
				{
					const std::string name = StageName(
						pContract->mpName, stage, alias != 0);
					const cVitaGxmShaderCompileDecision decision =
						VitaGxmClassifyShaderCompile(name.c_str(), stage,
							source.mpSource, source.mlSourceSize);
					Check(decision.mAdmission ==
						eVitaGxmShaderCompileAdmission_Allowed &&
						decision.mProgram == program && decision.mStage == stage,
						"exact production and harness catalog stages are admitted");
					if(alias == 0 && decision.mAdmission ==
						eVitaGxmShaderCompileAdmission_Allowed)
						++admittedStages;
				}
			}
		}
		Check(admittedStages ==
			static_cast<unsigned int>(eVitaGxmForwardProgram_Count) * 2u,
			"the compiler gate admits every two-stage catalog program");
	}

	void TestFailClosedInputs()
	{
		using namespace hpl;
		cVitaGxmForwardShaderSourceView source;
		Check(VitaGxmGetForwardShaderSource(eVitaGxmForwardProgram_Solid,
			eVitaGxmForwardStage_Fragment, source),
			"solid fragment source is available for negative tests");
		if(source.mpSource == NULL) return;

		const char *unsupportedNames[] = {
			"_test_array_support_frag.glsl",
			"deferred_base_vtx.glsl",
			"VitaForwardSolidFragment.extra",
			"VitaForwardSolidVertex",
			"vitaforwardsolidfragment"
		};
		for(size_t i = 0; i < sizeof(unsupportedNames) /
			sizeof(unsupportedNames[0]); ++i)
		{
			const cVitaGxmShaderCompileDecision decision =
				VitaGxmClassifyShaderCompile(unsupportedNames[i],
					eVitaGxmForwardStage_Fragment,
					source.mpSource, source.mlSourceSize);
			Check(decision.mAdmission ==
				eVitaGxmShaderCompileAdmission_UnsupportedName,
				"desktop, suffixed, and wrong-stage names fail before compilation");
		}

		std::string changed(source.mpSource, source.mlSourceSize);
		changed[changed.size() / 2] =
			changed[changed.size() / 2] == 'x' ? 'y' : 'x';
		cVitaGxmShaderCompileDecision decision = VitaGxmClassifyShaderCompile(
			"VitaForwardSolidFragment", eVitaGxmForwardStage_Fragment,
			changed.data(), changed.size());
		Check(decision.mAdmission ==
			eVitaGxmShaderCompileAdmission_SourceMismatch,
			"one-byte source drift fails closed");

		decision = VitaGxmClassifyShaderCompile(
			"VitaForwardSolidFragment", eVitaGxmForwardStage_Fragment,
			source.mpSource, source.mlSourceSize - 1);
		Check(decision.mAdmission ==
			eVitaGxmShaderCompileAdmission_SourceMismatch,
			"truncated catalog source fails closed");
		std::string appended(source.mpSource, source.mlSourceSize);
		appended.push_back('\n');
		decision = VitaGxmClassifyShaderCompile(
			"VitaForwardSolidFragment", eVitaGxmForwardStage_Fragment,
			appended.data(), appended.size());
		Check(decision.mAdmission ==
			eVitaGxmShaderCompileAdmission_SourceMismatch,
			"catalog source with appended bytes fails closed");
		changed.assign(source.mpSource, source.mlSourceSize);
		changed[changed.size() / 2] = '\0';
		decision = VitaGxmClassifyShaderCompile(
			"VitaForwardSolidFragment", eVitaGxmForwardStage_Fragment,
			changed.data(), changed.size());
		Check(decision.mAdmission ==
			eVitaGxmShaderCompileAdmission_SourceMismatch,
			"embedded NUL in catalog-sized input fails closed");

		cVitaGxmForwardShaderSourceView translucent;
		Check(VitaGxmGetForwardShaderSource(
			eVitaGxmForwardProgram_Translucent,
			eVitaGxmForwardStage_Fragment, translucent),
			"translucent fragment source is available for cross-source test");
		if(translucent.mpSource != NULL)
		{
			decision = VitaGxmClassifyShaderCompile(
				"VitaForwardSolidFragment", eVitaGxmForwardStage_Fragment,
				translucent.mpSource, translucent.mlSourceSize);
			Check(decision.mAdmission ==
				eVitaGxmShaderCompileAdmission_SourceMismatch,
				"another catalog program's source fails under the wrong name");
		}

		const char desktopSource[] =
			"#version 120\nvoid main(){gl_FragColor=vec4(1.0);}\n";
		decision = VitaGxmClassifyShaderCompile(
			"VitaForwardSolidFragment", eVitaGxmForwardStage_Fragment,
			desktopSource, sizeof(desktopSource) - 1);
		Check(decision.mAdmission ==
			eVitaGxmShaderCompileAdmission_SourceMismatch,
			"desktop GLSL under an allowed name still fails closed");

		decision = VitaGxmClassifyShaderCompile(NULL,
			eVitaGxmForwardStage_Fragment, source.mpSource, source.mlSourceSize);
		Check(decision.mAdmission ==
			eVitaGxmShaderCompileAdmission_InvalidArgument,
			"null name fails closed");
		decision = VitaGxmClassifyShaderCompile("VitaForwardSolidFragment",
			eVitaGxmForwardStage_Fragment, NULL, source.mlSourceSize);
		Check(decision.mAdmission ==
			eVitaGxmShaderCompileAdmission_InvalidArgument,
			"null source fails closed");
		decision = VitaGxmClassifyShaderCompile("VitaForwardSolidFragment",
			static_cast<eVitaGxmForwardStage>(99),
			source.mpSource, source.mlSourceSize);
		Check(decision.mAdmission ==
			eVitaGxmShaderCompileAdmission_InvalidArgument,
			"invalid stage fails closed");
	}
}

int main()
{
	TestCatalogAdmission();
	TestFailClosedInputs();
	if(gFailures != 0)
	{
		std::cerr << gFailures <<
			" Vita GXM shader compile policy test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita GXM shader compile policy tests passed\n";
	return EXIT_SUCCESS;
}
