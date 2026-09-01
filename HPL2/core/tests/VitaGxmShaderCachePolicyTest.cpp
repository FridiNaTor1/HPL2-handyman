/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "impl/VitaGxmShaderCachePolicy.h"

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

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
		hpl::eVitaGxmForwardStage aStage)
	{
		std::string name(apProgram);
		name += aStage == hpl::eVitaGxmForwardStage_Vertex
			? "Vertex" : "Fragment";
		return name;
	}

	std::vector<unsigned char> MakeProgram(size_t alSize)
	{
		std::vector<unsigned char> program(alSize, 0);
		if(alSize >= hpl::kVitaGxmShaderCacheMinimumProgramSize)
		{
			program[0] = 'G';
			program[1] = 'X';
			program[2] = 'P';
			program[3] = 0;
			hpl::VitaGxmShaderCacheWriteU32(&program[8],
				static_cast<uint32_t>(alSize));
			for(size_t i = 12; i < alSize; ++i)
				program[i] = static_cast<unsigned char>((i * 37u) & 0xffu);
		}
		return program;
	}

	bool BuildFixture(hpl::eVitaGxmForwardProgram aProgram,
		hpl::eVitaGxmForwardStage aStage,
		hpl::cVitaGxmShaderCacheKey& aKey,
		hpl::cVitaGxmShaderCacheEnvelope& aEnvelope,
		std::vector<unsigned char>& aHeader,
		std::vector<unsigned char>& aProgramBytes)
	{
		using namespace hpl;
		const cVitaGxmForwardProgramContract *pContract =
			VitaGxmGetForwardProgramContract(aProgram);
		cVitaGxmForwardShaderSourceView source;
		if(pContract == NULL ||
			!VitaGxmGetForwardShaderSource(aProgram, aStage, source))
			return false;
		const std::string name = StageName(pContract->mpName, aStage);
		const cVitaGxmShaderCompileDecision decision =
			VitaGxmClassifyShaderCompile(name.c_str(), aStage,
				source.mpSource, source.mlSourceSize);
		if(!VitaGxmMakeShaderCacheKey(decision, source.mpSource,
			source.mlSourceSize, aKey)) return false;

		aProgramBytes = MakeProgram(96u +
			static_cast<size_t>(aProgram) * 4u +
			static_cast<size_t>(aStage));
		aEnvelope = cVitaGxmShaderCacheEnvelope();
		aEnvelope.mKey = aKey;
		aEnvelope.mlProgramSize =
			static_cast<uint32_t>(aProgramBytes.size());
		aEnvelope.mlProgramFnv1a64 = VitaGxmShaderCacheFnv1a64(
			&aProgramBytes[0], aProgramBytes.size());
		aHeader.assign(kVitaGxmShaderCacheEnvelopeSize, 0);
		return VitaGxmEncodeShaderCacheEnvelope(aEnvelope,
			&aHeader[0], aHeader.size());
	}

	void TestEveryCatalogKeyRoundTrips()
	{
		using namespace hpl;
		unsigned int roundTrips = 0;
		for(int programIndex = 0;
			programIndex < eVitaGxmForwardProgram_Count; ++programIndex)
		{
			for(int stageIndex = 0; stageIndex < 2; ++stageIndex)
			{
				const eVitaGxmForwardProgram program =
					static_cast<eVitaGxmForwardProgram>(programIndex);
				const eVitaGxmForwardStage stage = stageIndex == 0
					? eVitaGxmForwardStage_Vertex
					: eVitaGxmForwardStage_Fragment;
				cVitaGxmShaderCacheKey key;
				cVitaGxmShaderCacheEnvelope expected;
				std::vector<unsigned char> header;
				std::vector<unsigned char> programBytes;
				Check(BuildFixture(program, stage, key, expected,
					header, programBytes),
					"every exact catalog stage produces a cache envelope");
				if(header.empty()) continue;

				cVitaGxmShaderCacheEnvelope decoded;
				Check(VitaGxmDecodeShaderCacheEnvelope(&header[0], header.size(),
					key, header.size() + programBytes.size(), decoded) ==
						eVitaGxmShaderCacheValidation_Valid,
					"every exact catalog envelope round-trips");
				Check(VitaGxmShaderCacheKeysEqual(decoded.mKey, key) &&
					decoded.mlProgramSize == expected.mlProgramSize &&
					decoded.mlProgramFnv1a64 == expected.mlProgramFnv1a64,
					"decoded envelope preserves key and payload identity");
				Check(VitaGxmValidateShaderCachePayload(decoded,
					&programBytes[0], programBytes.size()) ==
						eVitaGxmShaderCacheValidation_Valid,
					"exact raw declared-size GXP payload is accepted");
				++roundTrips;
			}
		}
		Check(roundTrips ==
			static_cast<unsigned int>(eVitaGxmForwardProgram_Count) * 2u,
			"the cache policy round-trips every two-stage catalog program");
	}

	void TestEnvelopeFailsClosed()
	{
		using namespace hpl;
		cVitaGxmShaderCacheKey key;
		cVitaGxmShaderCacheEnvelope expected;
		std::vector<unsigned char> header;
		std::vector<unsigned char> programBytes;
		Check(BuildFixture(eVitaGxmForwardProgram_Solid,
			eVitaGxmForwardStage_Fragment, key, expected, header, programBytes),
			"negative-test fixture is available");
		if(header.empty()) return;

		cVitaGxmShaderCacheEnvelope decoded;
		std::vector<unsigned char> changed = header;
		changed[0] ^= 1u;
		Check(VitaGxmDecodeShaderCacheEnvelope(&changed[0], changed.size(), key,
			changed.size() + programBytes.size(), decoded) ==
				eVitaGxmShaderCacheValidation_InvalidMagic,
			"bad cache magic is rejected");

		changed = header;
		VitaGxmShaderCacheWriteU32(&changed[8],
			kVitaGxmShaderCacheFormatVersion + 1u);
		Check(VitaGxmDecodeShaderCacheEnvelope(&changed[0], changed.size(), key,
			changed.size() + programBytes.size(), decoded) ==
				eVitaGxmShaderCacheValidation_UnsupportedVersion,
			"unknown cache format is rejected");

		changed = header;
		VitaGxmShaderCacheWriteU32(&changed[28],
			kVitaGxmShaderCacheCompileProfile + 1u);
		Check(VitaGxmDecodeShaderCacheEnvelope(&changed[0], changed.size(), key,
			changed.size() + programBytes.size(), decoded) ==
				eVitaGxmShaderCacheValidation_InvalidHeader,
			"different compile profile is rejected");

		cVitaGxmShaderCacheKey wrongKey = key;
		wrongKey.mStage = eVitaGxmForwardStage_Vertex;
		Check(VitaGxmDecodeShaderCacheEnvelope(&header[0], header.size(), wrongKey,
			header.size() + programBytes.size(), decoded) ==
				eVitaGxmShaderCacheValidation_KeyMismatch,
			"wrong expected stage is rejected");
		wrongKey = key;
		wrongKey.mlSourceFnv1a64 ^= 1u;
		Check(VitaGxmDecodeShaderCacheEnvelope(&header[0], header.size(), wrongKey,
			header.size() + programBytes.size(), decoded) ==
				eVitaGxmShaderCacheValidation_KeyMismatch,
			"source-identity drift is rejected");

		Check(VitaGxmDecodeShaderCacheEnvelope(&header[0], header.size(), key,
			header.size() + programBytes.size() - 1u, decoded) ==
				eVitaGxmShaderCacheValidation_FileSizeMismatch,
			"partial cache file is rejected");
		Check(VitaGxmDecodeShaderCacheEnvelope(&header[0], header.size(), key,
			header.size() + programBytes.size() + 1u, decoded) ==
				eVitaGxmShaderCacheValidation_FileSizeMismatch,
			"cache file with trailing bytes is rejected");

		Check(VitaGxmDecodeShaderCacheEnvelope(&header[0], header.size(), key,
			header.size() + programBytes.size(), decoded) ==
				eVitaGxmShaderCacheValidation_Valid,
			"valid fixture decodes before payload negatives");
		changed = programBytes;
		changed[changed.size() - 1] ^= 1u;
		Check(VitaGxmValidateShaderCachePayload(decoded,
			&changed[0], changed.size()) ==
				eVitaGxmShaderCacheValidation_ProgramHashMismatch,
			"one-byte GXP corruption is rejected");

		changed = programBytes;
		changed[0] = 'B';
		decoded.mlProgramFnv1a64 = VitaGxmShaderCacheFnv1a64(
			&changed[0], changed.size());
		Check(VitaGxmValidateShaderCachePayload(decoded,
			&changed[0], changed.size()) ==
				eVitaGxmShaderCacheValidation_InvalidGxp,
			"non-GXP payload is rejected even with a matching envelope hash");

		changed = programBytes;
		VitaGxmShaderCacheWriteU32(&changed[8],
			static_cast<uint32_t>(changed.size() - 1u));
		decoded.mlProgramFnv1a64 = VitaGxmShaderCacheFnv1a64(
			&changed[0], changed.size());
		Check(VitaGxmValidateShaderCachePayload(decoded,
			&changed[0], changed.size()) ==
				eVitaGxmShaderCacheValidation_InvalidGxp,
			"GXP internal size must equal the entire raw payload");
	}

	void TestCanonicalPathsAndFallbackOrder()
	{
		using namespace hpl;
		cVitaGxmShaderCacheKey key;
		cVitaGxmShaderCacheEnvelope envelope;
		std::vector<unsigned char> header;
		std::vector<unsigned char> programBytes;
		Check(BuildFixture(eVitaGxmForwardProgram_Solid,
			eVitaGxmForwardStage_Fragment, key, envelope, header, programBytes),
			"path fixture is available");
		char sourceHash[17];
		const int sourceHashLength = snprintf(sourceHash, sizeof(sourceHash),
			"%08X%08X", static_cast<uint32_t>(key.mlSourceFnv1a64 >> 32),
			static_cast<uint32_t>(key.mlSourceFnv1a64));
		Check(sourceHashLength == 16,
			"path fixture source identity has a fixed-width spelling");
		const std::string writablePath =
			std::string("ux0:data/Amnesia/gxm-shader-cache-v1/") +
			"VitaForwardSolid.frag." + sourceHash + ".h2gxp";
		const std::string bundledPath =
			std::string("app0:/gxm-shader-cache-v1/") +
			"VitaForwardSolid.frag." + sourceHash + ".h2gxp";

		char path[kVitaGxmShaderCacheMaximumPath];
		Check(VitaGxmBuildShaderCachePath(key,
			eVitaGxmShaderCacheLocation_Writable, path, sizeof(path), false) &&
			std::string(path) == writablePath,
			"writable entries use the canonical ux0 path");
		Check(VitaGxmBuildShaderCachePath(key,
			eVitaGxmShaderCacheLocation_Writable, path, sizeof(path), true) &&
			std::string(path) == writablePath + ".tmp",
			"only the writable cache has an atomic temporary path");
		Check(VitaGxmBuildShaderCachePath(key,
			eVitaGxmShaderCacheLocation_Bundled, path, sizeof(path), false) &&
			std::string(path) == bundledPath,
			"bundled entries use the canonical read-only app0 path");
		Check(!VitaGxmBuildShaderCachePath(key,
			eVitaGxmShaderCacheLocation_Bundled, path, sizeof(path), true),
			"the read-only bundled cache cannot create temporary paths");
		char shortPath[8];
		Check(!VitaGxmBuildShaderCachePath(key,
			eVitaGxmShaderCacheLocation_Writable, shortPath,
			sizeof(shortPath), false),
			"truncated cache paths fail closed");

		Check(!VitaGxmShouldProbeBundledShaderCache(
			eVitaGxmShaderCacheEntryState_Valid) &&
			VitaGxmShouldProbeBundledShaderCache(
				eVitaGxmShaderCacheEntryState_Missing) &&
			VitaGxmShouldProbeBundledShaderCache(
				eVitaGxmShaderCacheEntryState_Rejected),
			"a valid writable entry is the only state that skips app0");
		Check(VitaGxmSelectShaderCacheEntry(
			eVitaGxmShaderCacheEntryState_Valid,
			eVitaGxmShaderCacheEntryState_Valid) ==
				eVitaGxmShaderCacheSelection_Writable,
			"validated writable cache has first priority");
		Check(VitaGxmSelectShaderCacheEntry(
			eVitaGxmShaderCacheEntryState_Missing,
			eVitaGxmShaderCacheEntryState_Valid) ==
				eVitaGxmShaderCacheSelection_Bundled &&
			VitaGxmSelectShaderCacheEntry(
				eVitaGxmShaderCacheEntryState_Rejected,
				eVitaGxmShaderCacheEntryState_Valid) ==
				eVitaGxmShaderCacheSelection_Bundled,
			"validated app0 cache follows missing or rejected writable data");
		Check(VitaGxmSelectShaderCacheEntry(
			eVitaGxmShaderCacheEntryState_Missing,
			eVitaGxmShaderCacheEntryState_Missing) ==
				eVitaGxmShaderCacheSelection_Compile &&
			VitaGxmSelectShaderCacheEntry(
				eVitaGxmShaderCacheEntryState_Rejected,
				eVitaGxmShaderCacheEntryState_Rejected) ==
				eVitaGxmShaderCacheSelection_Compile,
			"compiler recovery is last after both cache locations fail");
		Check(std::string(VitaGxmShaderCacheEntryStateName(
			eVitaGxmShaderCacheEntryState_Missing)) == "missing" &&
			std::string(VitaGxmShaderCacheEntryStateName(
				eVitaGxmShaderCacheEntryState_Rejected)) == "rejected",
			"cache diagnostics distinguish missing from rejected entries");

		cVitaGxmShaderCacheEnvelope decoded;
		Check(VitaGxmDecodeShaderCacheEnvelope(&header[0], header.size(), key,
			header.size() + programBytes.size(), decoded) ==
				eVitaGxmShaderCacheValidation_Valid,
			"fallback corruption fixture decodes");
		std::vector<unsigned char> corruptProgram = programBytes;
		corruptProgram[corruptProgram.size() - 1] ^= 1u;
		const eVitaGxmShaderCacheEntryState writableCorrupt =
			VitaGxmValidateShaderCachePayload(decoded, &corruptProgram[0],
				corruptProgram.size()) == eVitaGxmShaderCacheValidation_Valid
				? eVitaGxmShaderCacheEntryState_Valid
				: eVitaGxmShaderCacheEntryState_Rejected;
		const eVitaGxmShaderCacheEntryState bundledValid =
			VitaGxmValidateShaderCachePayload(decoded, &programBytes[0],
				programBytes.size()) == eVitaGxmShaderCacheValidation_Valid
				? eVitaGxmShaderCacheEntryState_Valid
				: eVitaGxmShaderCacheEntryState_Rejected;
		Check(writableCorrupt == eVitaGxmShaderCacheEntryState_Rejected &&
			bundledValid == eVitaGxmShaderCacheEntryState_Valid &&
			VitaGxmSelectShaderCacheEntry(writableCorrupt, bundledValid) ==
				eVitaGxmShaderCacheSelection_Bundled,
			"one-byte writable corruption falls through to validated app0 data");
	}

	void TestNonCatalogDecisionCannotMakeKey()
	{
		using namespace hpl;
		cVitaGxmShaderCompileDecision decision;
		cVitaGxmShaderCacheKey key;
		Check(!VitaGxmMakeShaderCacheKey(decision, "x", 1, key),
			"unadmitted shader cannot address the cache");
		decision.mAdmission = eVitaGxmShaderCompileAdmission_Allowed;
		decision.mProgram = eVitaGxmForwardProgram_Count;
		decision.mStage = eVitaGxmForwardStage_Vertex;
		Check(!VitaGxmMakeShaderCacheKey(decision, "x", 1, key),
			"out-of-range program cannot address the cache");
		decision.mProgram = eVitaGxmForwardProgram_Solid;
		Check(!VitaGxmMakeShaderCacheKey(decision, "x", 1, key),
			"an allowed-looking decision still needs exact catalog source bytes");
	}
}

int main()
{
	TestEveryCatalogKeyRoundTrips();
	TestEnvelopeFailsClosed();
	TestCanonicalPathsAndFallbackOrder();
	TestNonCatalogDecisionCannotMakeKey();
	if(gFailures != 0)
	{
		std::cerr << gFailures <<
			" Vita GXM shader cache policy test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita GXM shader cache policy tests passed\n";
	return EXIT_SUCCESS;
}
