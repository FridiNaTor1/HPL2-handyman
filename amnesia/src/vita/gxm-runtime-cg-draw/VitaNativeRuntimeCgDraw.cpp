/*
 * Copyright (c) 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Isolated native-GXM runtime-Cg draw harness. It deliberately obtains the
 * textual forward shader catalog through the public HPL entry point and lets
 * cGpuShaderVitaGxm prepare the user's libshacccg.suprx installation through
 * VitaShaderCompilerModule. No compiled GXP payload is embedded; the optional
 * cache-enabled package may load the production cache written by a cold run.
 */

#include "graphics/Bitmap.h"
#include "graphics/GPUProgram.h"
#include "graphics/GPUShader.h"

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wreorder"
#endif
#include "graphics/FrameBuffer.h"
#include "impl/DepthStencilBufferVitaGxm.h"
#include "impl/FrameBufferVitaGxm.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include "graphics/Texture.h"
#include "graphics/VertexBuffer.h"
#include "impl/GpuProgramVitaGxm.h"
#include "impl/LowLevelGraphicsVitaGxm.h"
#include "impl/TextureVitaGxm.h"
#include "impl/VitaGxmForwardMeshPolicy.h"
#include "impl/VitaGxmForwardShaderSources.h"
#include "math/Math.h"
#include "system/LowLevelSystem.h"
#include "system/Platform.h"

#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <memory>

#ifndef HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF
#define HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF 0
#endif
#ifndef HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_FRAME_COUNT
#define HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_FRAME_COUNT 3600
#endif
#ifndef HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_REPEAT_UV
#define HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_REPEAT_UV 0
#endif
#ifndef HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_HIGH_VERTEX_INDEX
#define HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_HIGH_VERTEX_INDEX 0
#endif
#ifndef HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_LINEAR_FILTER
#define HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_LINEAR_FILTER 0
#endif
#ifndef HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_FALLBACK_MATERIAL_MAPS
#define HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_FALLBACK_MATERIAL_MAPS 0
#endif
#ifndef HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_FALLBACK_MAP_MASK
#define HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_FALLBACK_MAP_MASK 7
#endif

namespace
{
	void WriteFatalResultMarker();
}

namespace hpl
{
	/* The isolated executable intentionally omits HPL's SDL system layer. */
	static void PrintDiagnostic(FILE *apStream, const char *apPrefix,
		const char *apFormat, va_list aArguments)
	{
		if(apPrefix != NULL) fputs(apPrefix, apStream);
		vfprintf(apStream, apFormat, aArguments);
		fflush(apStream);
	}

	void Log(const char *apFormat, ...)
	{
		va_list arguments;
		va_start(arguments, apFormat);
		PrintDiagnostic(stdout, NULL, apFormat, arguments);
		va_end(arguments);
	}

	void Warning(const char *apFormat, ...)
	{
		va_list arguments;
		va_start(arguments, apFormat);
		PrintDiagnostic(stderr, "WARNING: ", apFormat, arguments);
		va_end(arguments);
	}

	void Error(const char *apFormat, ...)
	{
		va_list arguments;
		va_start(arguments, apFormat);
		PrintDiagnostic(stderr, "ERROR: ", apFormat, arguments);
		va_end(arguments);
	}

	void FatalError(const char *apFormat, ...)
	{
		va_list arguments;
		va_start(arguments, apFormat);
		PrintDiagnostic(stderr, "FATAL: ", apFormat, arguments);
		va_end(arguments);
		WriteFatalResultMarker();
		fflush(NULL);
		sceKernelExitProcess(127);
		abort();
	}

	/*
	 * CreateFromFile is part of iGpuShader's ABI but is intentionally outside
	 * this source-only harness. Supplying the one required platform symbol keeps
	 * the executable independent of the SDL-backed platform implementation.
	 */
	FILE *cPlatform::OpenFile(const tWString& asFileName,
		const tWString asMode)
	{
		(void)asFileName;
		(void)asMode;
		return NULL;
	}

	/*
	 * Minimal definitions for the two base classes used by the native shader
	 * objects. The harness owns shaders explicitly and never assigns Resources,
	 * so automatic manager destruction is intentionally disabled.
	 */
	iGpuProgram::iGpuProgram(const tString& asName,
		eGpuProgramFormat aProgramFormat)
		: msName(asName), mpResources(NULL), mlUserId(0),
		  mProgramFormat(aProgramFormat), mbAutoDestroyShaders(false)
	{
		mpShader[0] = NULL;
		mpShader[1] = NULL;
	}

	iGpuProgram::~iGpuProgram()
	{
	}

	void iGpuProgram::SetShader(eGpuShaderType aType, iGpuShader *apShader)
	{
		if(aType == eGpuShaderType_Vertex ||
			aType == eGpuShaderType_Fragment)
			mpShader[aType] = apShader;
	}

	bool iGpuShader::mbDebugInfo = false;

	void iGpuShader::AddSamplerUnit(const tString& asSamplerName, int alUnit)
	{
		cGpuShader_SamplerUnit unit;
		unit.msName = asSamplerName;
		unit.mlUnit = alUnit;
		mvSamplerUnits.push_back(unit);
	}

}

namespace
{
	static const char *kLogPrefix = "[vita-native-runtime-cg]";
	static const char *kResultMarkerPath =
		"ux0:data/amnesia-gxm-runtime-cg-result.txt";
	static const unsigned int kFrameCount = 240;
	static const unsigned int kTextureSize = 16;
	static const unsigned int kRenderTargetSize = 64;
	static const unsigned int kSecondRenderTargetSize = 32;
	static const unsigned int kCopyTextureSize = 32;
	static const unsigned int kExpectedForwardVariantCount = 11;
	static const unsigned int kExpectedForwardShaderCount = 22;
	static const unsigned int kExpectedForwardSamplerBindingCount = 33;
#if HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF
	static const unsigned int kForwardTextureProofFrameCount =
		HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_FRAME_COUNT;
#if HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_HIGH_VERTEX_INDEX
	static const unsigned int kForwardTextureProofVertexCount = 60000;
#else
	static const unsigned int kForwardTextureProofVertexCount = 4;
#endif
#endif
#if defined(HPL2_RUNTIME_CG_ENABLE_SHADER_CACHE)
	static const unsigned int kShaderCacheEnabled = 1;
#else
	static const unsigned int kShaderCacheEnabled = 0;
#endif

	struct cHarnessCounts
	{
		unsigned int mlFrames;
		unsigned int mlOffscreenDraws;
		unsigned int mlDisplayDraws;
		unsigned int mlPresents;
		unsigned int mlOffscreenCopies;
		unsigned int mlDisplayCopies;
		unsigned int mlProbeDraws;
		unsigned int mlProbePresents;
		unsigned int mlMultiTargetDraws;
		unsigned int mlMultiTargetPresents;
		unsigned int mlMultiTargetScenes;
		unsigned int mlMultiTargetDisplayScenes;
		unsigned int mlMultiTargetOffscreenScenes;
		unsigned int mlActiveSceneWaits;
		unsigned int mlBindingCacheNullChecks;
		unsigned int mlUnsupportedShaderRejections;
		unsigned int mlForwardVariantsChecked;
		unsigned int mlForwardShadersLoaded;
		unsigned int mlForwardProgramsLinked;
		unsigned int mlForwardSamplerBindingsChecked;

		cHarnessCounts()
			: mlFrames(0), mlOffscreenDraws(0), mlDisplayDraws(0),
			  mlPresents(0), mlOffscreenCopies(0), mlDisplayCopies(0),
			  mlProbeDraws(0), mlProbePresents(0), mlMultiTargetDraws(0),
			  mlMultiTargetPresents(0), mlMultiTargetScenes(0),
			  mlMultiTargetDisplayScenes(0),
			  mlMultiTargetOffscreenScenes(0), mlActiveSceneWaits(0),
			  mlBindingCacheNullChecks(0), mlUnsupportedShaderRejections(0),
			  mlForwardVariantsChecked(0),
			  mlForwardShadersLoaded(0), mlForwardProgramsLinked(0),
			  mlForwardSamplerBindingsChecked(0)
		{
		}
	};

	cHarnessCounts gHarnessCounts;
	const char *gpFailureStage = "unrecorded";
	const char *gpFailureDetail = "unrecorded";

	bool WriteResultMarkerPayload(const char *apPayload)
	{
		if(apPayload == NULL) return false;
		const size_t payloadSize = strlen(apPayload);
		if(payloadSize == 0 || payloadSize > 1024) return false;

		fflush(NULL);
		const SceUID descriptor = sceIoOpen(kResultMarkerPath,
			SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
		if(descriptor < 0) return false;

		size_t offset = 0;
		bool succeeded = true;
		while(offset < payloadSize)
		{
			const SceSSize written = sceIoWrite(descriptor,
				apPayload + offset,
				static_cast<SceSize>(payloadSize - offset));
			if(written <= 0)
			{
				succeeded = false;
				break;
			}
			offset += static_cast<size_t>(written);
		}
		if(succeeded && sceIoSyncByFd(descriptor, 0) < 0)
			succeeded = false;
		if(sceIoClose(descriptor) < 0) succeeded = false;
		/* SyncByFd is authoritative; the device sync adds host-visible ordering. */
		sceIoSync("ux0:", 0);
		return succeeded && offset == payloadSize;
	}

	bool ResetResultMarker()
	{
		/*
		 * Truncate first so even an interrupted remove can never leave a stale
		 * PASS. Then remove and verify that the terminal writer starts clean.
		 */
		const SceUID descriptor = sceIoOpen(kResultMarkerPath,
			SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
		if(descriptor < 0) return false;
		bool succeeded = sceIoSyncByFd(descriptor, 0) >= 0;
		if(sceIoClose(descriptor) < 0) succeeded = false;
		if(!succeeded || sceIoRemove(kResultMarkerPath) < 0) return false;
		sceIoSync("ux0:", 0);
		SceIoStat markerStatus;
		return sceIoGetstat(kResultMarkerPath, &markerStatus) < 0;
	}

	bool FormatAndWriteResultMarker(int alResult)
	{
		char marker[768];
		const unsigned int drawCount =
			gHarnessCounts.mlOffscreenDraws +
			gHarnessCounts.mlDisplayDraws;
		const unsigned int totalDrawCount =
			drawCount + gHarnessCounts.mlProbeDraws +
			gHarnessCounts.mlMultiTargetDraws;
		const unsigned int totalPresentCount =
			gHarnessCounts.mlPresents + gHarnessCounts.mlProbePresents +
			gHarnessCounts.mlMultiTargetPresents;
		const unsigned int totalFrameCount =
			gHarnessCounts.mlFrames + gHarnessCounts.mlProbePresents +
			gHarnessCounts.mlMultiTargetPresents;
		const int formatted = alResult == 0
			? snprintf(marker, sizeof(marker),
				"RESULT PASS code=0 frames=%u draws=%u "
				"offscreen_draws=%u display_draws=%u presents=%u "
				"total_frames=%u total_draws=%u total_presents=%u "
				"offscreen_copies=%u display_copies=%u "
				"probe_draws=%u probe_presents=%u active_scene_waits=%u "
				"multi_target_draws=%u multi_target_presents=%u "
				"multi_target_scenes=%u multi_target_display_scenes=%u "
				"multi_target_offscreen_scenes=%u "
				"shader_cache=%u "
				"binding_cache_null_checks=%u unsupported_shader_rejections=%u "
				"forward_variants_checked=%u "
				"forward_shaders_loaded=%u forward_programs_linked=%u "
				"forward_sampler_bindings_checked=%u\n",
				gHarnessCounts.mlFrames, drawCount,
				gHarnessCounts.mlOffscreenDraws,
				gHarnessCounts.mlDisplayDraws,
				gHarnessCounts.mlPresents,
				totalFrameCount, totalDrawCount, totalPresentCount,
				gHarnessCounts.mlOffscreenCopies,
				gHarnessCounts.mlDisplayCopies,
				gHarnessCounts.mlProbeDraws,
				gHarnessCounts.mlProbePresents,
				gHarnessCounts.mlActiveSceneWaits,
				gHarnessCounts.mlMultiTargetDraws,
				gHarnessCounts.mlMultiTargetPresents,
				gHarnessCounts.mlMultiTargetScenes,
				gHarnessCounts.mlMultiTargetDisplayScenes,
				gHarnessCounts.mlMultiTargetOffscreenScenes,
				kShaderCacheEnabled,
				gHarnessCounts.mlBindingCacheNullChecks,
				gHarnessCounts.mlUnsupportedShaderRejections,
				gHarnessCounts.mlForwardVariantsChecked,
				gHarnessCounts.mlForwardShadersLoaded,
				gHarnessCounts.mlForwardProgramsLinked,
				gHarnessCounts.mlForwardSamplerBindingsChecked)
			: snprintf(marker, sizeof(marker),
				"RESULT FAIL code=%d stage=%s detail=\"%s\" "
				"frames=%u draws=%u offscreen_draws=%u "
				"display_draws=%u presents=%u offscreen_copies=%u "
				"total_frames=%u total_draws=%u total_presents=%u "
				"display_copies=%u probe_draws=%u probe_presents=%u "
				"active_scene_waits=%u binding_cache_null_checks=%u "
				"multi_target_draws=%u multi_target_presents=%u "
				"multi_target_scenes=%u multi_target_display_scenes=%u "
				"multi_target_offscreen_scenes=%u "
				"shader_cache=%u "
				"unsupported_shader_rejections=%u forward_variants_checked=%u "
				"forward_shaders_loaded=%u "
				"forward_programs_linked=%u "
				"forward_sampler_bindings_checked=%u\n",
				alResult, gpFailureStage, gpFailureDetail,
				gHarnessCounts.mlFrames, drawCount,
				gHarnessCounts.mlOffscreenDraws,
				gHarnessCounts.mlDisplayDraws,
				gHarnessCounts.mlPresents,
				gHarnessCounts.mlOffscreenCopies,
				totalFrameCount, totalDrawCount, totalPresentCount,
				gHarnessCounts.mlDisplayCopies,
				gHarnessCounts.mlProbeDraws,
				gHarnessCounts.mlProbePresents,
				gHarnessCounts.mlActiveSceneWaits,
				gHarnessCounts.mlBindingCacheNullChecks,
				gHarnessCounts.mlMultiTargetDraws,
				gHarnessCounts.mlMultiTargetPresents,
				gHarnessCounts.mlMultiTargetScenes,
				gHarnessCounts.mlMultiTargetDisplayScenes,
				gHarnessCounts.mlMultiTargetOffscreenScenes,
				kShaderCacheEnabled,
				gHarnessCounts.mlUnsupportedShaderRejections,
				gHarnessCounts.mlForwardVariantsChecked,
				gHarnessCounts.mlForwardShadersLoaded,
				gHarnessCounts.mlForwardProgramsLinked,
				gHarnessCounts.mlForwardSamplerBindingsChecked);
		if(formatted <= 0 ||
			static_cast<size_t>(formatted) >= sizeof(marker))
			return false;
		return WriteResultMarkerPayload(marker);
	}

	void WriteFatalResultMarker()
	{
		gpFailureStage = "fatal-error";
		gpFailureDetail = "HPL FatalError";
		(void)FormatAndWriteResultMarker(127);
	}

	enum eHarnessResult
	{
		eHarnessResult_Success = 0,
		eHarnessResult_ResultMarkerReset = 1,
		eHarnessResult_ResultMarkerWrite = 2,
		eHarnessResult_GxmInit = 10,
		eHarnessResult_UnsupportedShaderAdmission = 11,
		eHarnessResult_SourceCatalog = 20,
		eHarnessResult_ForwardVariantSource = 21,
		eHarnessResult_VertexShaderFactory = 30,
		eHarnessResult_FragmentShaderFactory = 31,
		eHarnessResult_ForwardVariantShaderFactory = 32,
		eHarnessResult_VertexCompile = 40,
		eHarnessResult_FragmentCompile = 41,
		eHarnessResult_ForwardVariantCompile = 42,
		eHarnessResult_ProgramFactory = 50,
		eHarnessResult_ProgramLink = 51,
		eHarnessResult_ForwardVariantProgramFactory = 52,
		eHarnessResult_ForwardVariantLink = 53,
		eHarnessResult_ProgramParameters = 60,
		eHarnessResult_ForwardVariantSamplers = 61,
		eHarnessResult_ForwardVariantTeardown = 62,
		eHarnessResult_Texture = 70,
		eHarnessResult_VertexBufferFactory = 80,
		eHarnessResult_VertexBufferCompile = 81,
		eHarnessResult_DynamicQuadFactory = 82,
		eHarnessResult_DynamicQuadCompile = 83,
		eHarnessResult_RenderTargetTexture = 90,
		eHarnessResult_DepthBuffer = 91,
		eHarnessResult_FrameBuffer = 92,
		eHarnessResult_CopyTexture = 93,
		eHarnessResult_SetupFailureCount = 94,
		eHarnessResult_ProbeOffscreenCopy = 95,
		eHarnessResult_ProbeActiveSceneWait = 96,
		eHarnessResult_ProbeOffscreenPresent = 97,
		eHarnessResult_ProbeMultiOffscreen = 98,
		eHarnessResult_OffscreenDraw = 100,
		eHarnessResult_DisplaySample = 101,
		eHarnessResult_DisplayCopy = 102,
		eHarnessResult_Present = 103,
		eHarnessResult_Teardown = 110
	};

	void LogPass(const char *apStage)
	{
		printf("%s PASS stage=%s\n", kLogPrefix, apStage);
		fflush(stdout);
	}

	int LogFailure(const char *apStage, const char *apDetail,
		eHarnessResult aResult)
	{
		gpFailureStage = apStage != NULL ? apStage : "unrecorded";
		gpFailureDetail = apDetail != NULL ? apDetail : "-";
		printf("%s FAIL stage=%s detail=%s code=%d\n", kLogPrefix,
			gpFailureStage, gpFailureDetail,
			static_cast<int>(aResult));
		fflush(stdout);
		return static_cast<int>(aResult);
	}

	bool ValidateSourceView(
		const hpl::cVitaGxmForwardShaderSourceView& aView)
	{
		return aView.mpSource != NULL && aView.mlSourceSize != 0 &&
			aView.mpSource[aView.mlSourceSize] == '\0' &&
			hpl::VitaGxmForwardShaderSourceFnv1a64(
				aView.mpSource, aView.mlSourceSize) ==
				aView.mlExpectedFnv1a64;
	}

	bool ValidateForwardSamplerBindings(
		hpl::cGpuProgramVitaGxm& aProgram,
		hpl::eVitaGxmForwardProgram aForwardProgram,
		unsigned int& alBindingsChecked)
	{
		alBindingsChecked = 0;
		if(!aProgram.IsLinked() ||
			aProgram.GetForwardProgram() != aForwardProgram ||
			!hpl::VitaGxmValidateForwardProgramContract(aForwardProgram))
			return false;

		const uint32_t expectedCount =
			hpl::VitaGxmGetForwardSamplerCount(aForwardProgram);
		if(aProgram.GetSamplerBindingCount() != expectedCount) return false;
		for(uint32_t i = 0; i < expectedCount; ++i)
		{
			const hpl::cVitaGxmForwardSamplerContract *pExpected =
				hpl::VitaGxmGetForwardSampler(aForwardProgram, i);
			unsigned int textureUnit = 0;
			unsigned int resourceIndex = 0;
			bool cube = false;
			if(pExpected == NULL ||
				!aProgram.GetSamplerBinding(i, textureUnit, resourceIndex, cube) ||
				textureUnit != pExpected->mlTextureUnit ||
				resourceIndex != pExpected->mlTextureUnit ||
				cube != (pExpected->mDimension ==
					hpl::eVitaGxmForwardSamplerDimension_Cube) ||
				!aProgram.SetSamplerToUnit(pExpected->mpName,
					static_cast<int>(pExpected->mlTextureUnit)))
				return false;

			const unsigned int wrongUnit = pExpected->mlTextureUnit == 0 ? 1 : 0;
			if(aProgram.SetSamplerToUnit(pExpected->mpName,
				static_cast<int>(wrongUnit)))
				return false;
			++alBindingsChecked;
		}
		return true;
	}

	unsigned int GetExpectedForwardSamplerBindingCount()
	{
		unsigned int count = 0;
		for(unsigned int program = 0;
			program < static_cast<unsigned int>(
				hpl::eVitaGxmForwardProgram_Count); ++program)
		{
			count += hpl::VitaGxmGetForwardSamplerCount(
				static_cast<hpl::eVitaGxmForwardProgram>(program));
		}
		return count;
	}

	bool SetFloat(hpl::iGpuProgram& aProgram, const char *apName,
		float afValue)
	{
		const int id = aProgram.GetVariableId(apName);
		return id >= 0 && aProgram.SetFloat(id, afValue);
	}

	bool SetVec2(hpl::iGpuProgram& aProgram, const char *apName,
		float afX, float afY)
	{
		const int id = aProgram.GetVariableId(apName);
		return id >= 0 && aProgram.SetVec2f(id, afX, afY);
	}

	bool SetVec3(hpl::iGpuProgram& aProgram, const char *apName,
		float afX, float afY, float afZ)
	{
		const int id = aProgram.GetVariableId(apName);
		return id >= 0 && aProgram.SetVec3f(id, afX, afY, afZ);
	}

	bool SetVec4(hpl::iGpuProgram& aProgram, const char *apName,
		float afX, float afY, float afZ, float afW)
	{
		const int id = aProgram.GetVariableId(apName);
		return id >= 0 && aProgram.SetVec4f(id, afX, afY, afZ, afW);
	}

	bool SetMatrix(hpl::iGpuProgram& aProgram, const char *apName,
		const hpl::cMatrixf& aMatrix)
	{
		const int id = aProgram.GetVariableId(apName);
		return id >= 0 && aProgram.SetMatrixf(id, aMatrix);
	}

	bool ConfigureSolidProgram(hpl::iGpuProgram& aProgram)
	{
		if(!aProgram.SetSamplerToUnit("uDiffuseMap", 0) ||
			!aProgram.SetSamplerToUnit("uNormalMap", 1) ||
			!aProgram.SetSamplerToUnit("uSpecularMap", 2) ||
			!aProgram.SetSamplerToUnit("uAuxMap", 3))
			return false;

		const hpl::cMatrixf identity = hpl::cMatrixf::Identity;
		return SetMatrix(aProgram, "uUvMatrix", identity) &&
			SetFloat(aProgram, "uHasDiffuse", 1.0f) &&
			SetFloat(aProgram, "uHasNormal", 0.0f) &&
			SetFloat(aProgram, "uHasSpecular", 0.0f) &&
			SetFloat(aProgram, "uAuxMode", 0.0f) &&
			SetFloat(aProgram, "uIlluminationAmount", 0.0f) &&
			SetFloat(aProgram, "uCoverage", 1.0f) &&
			SetFloat(aProgram, "uEmissionOnly", 0.0f) &&
			SetVec3(aProgram, "uBoxAmbient", 0.18f, 0.20f, 0.24f) &&
			SetVec4(aProgram, "uLightPositionRadius0",
				0.0f, 0.0f, 1.4f, 0.35f) &&
			SetVec4(aProgram, "uLightColor0", 0.95f, 0.75f, 0.45f, 0.0f) &&
			SetVec4(aProgram, "uLightDirectionCone0",
				0.0f, 0.0f, 1.0f, -2.0f) &&
			SetVec4(aProgram, "uLightPositionRadius1",
				0.0f, 0.0f, 0.0f, 1.0f) &&
			SetVec4(aProgram, "uLightPositionRadius2",
				0.0f, 0.0f, 0.0f, 1.0f) &&
			SetVec4(aProgram, "uLightPositionRadius3",
				0.0f, 0.0f, 0.0f, 1.0f) &&
			SetVec4(aProgram, "uLightColor1", 0.0f, 0.0f, 0.0f, 0.0f) &&
			SetVec4(aProgram, "uLightColor2", 0.0f, 0.0f, 0.0f, 0.0f) &&
			SetVec4(aProgram, "uLightColor3", 0.0f, 0.0f, 0.0f, 0.0f) &&
			SetVec4(aProgram, "uLightFalloffModes",
				0.0f, 0.0f, 0.0f, 0.0f) &&
			SetVec4(aProgram, "uLightDirectionCone1",
				0.0f, 0.0f, 1.0f, -2.0f) &&
			SetVec4(aProgram, "uLightDirectionCone2",
				0.0f, 0.0f, 1.0f, -2.0f) &&
			SetVec4(aProgram, "uLightDirectionCone3",
				0.0f, 0.0f, 1.0f, -2.0f) &&
			SetFloat(aProgram, "uFogEnabled", 0.0f) &&
			SetVec2(aProgram, "uFogStartLength", 0.0f, 1.0f) &&
			SetVec4(aProgram, "uFogColor", 0.0f, 0.0f, 0.0f, 0.0f) &&
			SetFloat(aProgram, "uFogFalloff", 1.0f) &&
			SetFloat(aProgram, "uInverseGamma", 1.0f);
	}

	void FillTexture(unsigned char *apPixels)
	{
		for(unsigned int y = 0; y < kTextureSize; ++y)
		{
			for(unsigned int x = 0; x < kTextureSize; ++x)
			{
				unsigned char *pPixel =
					&apPixels[(y * kTextureSize + x) * 4];
				const bool alternate = (((x / 4) ^ (y / 4)) & 1u) != 0;
				pPixel[0] = alternate ? 240 : 48;
				pPixel[1] = alternate ? 96 : 210;
				pPixel[2] = alternate ? 48 : 255;
				pPixel[3] = 255;
			}
		}
	}

	void PopulateQuad(hpl::iVertexBuffer& aBuffer)
	{
		aBuffer.CreateElementArray(hpl::eVertexBufferElement_Position,
			hpl::eVertexBufferElementFormat_Float, 4);
		aBuffer.CreateElementArray(hpl::eVertexBufferElement_Normal,
			hpl::eVertexBufferElementFormat_Float, 3);
		aBuffer.CreateElementArray(hpl::eVertexBufferElement_Color0,
			hpl::eVertexBufferElementFormat_Float, 4);
		aBuffer.CreateElementArray(hpl::eVertexBufferElement_Texture0,
			hpl::eVertexBufferElementFormat_Float, 3);
		aBuffer.CreateElementArray(hpl::eVertexBufferElement_Texture1Tangent,
			hpl::eVertexBufferElementFormat_Float, 4);

		const hpl::cVector3f positions[4] = {
			hpl::cVector3f(-0.72f, -0.72f, 0.0f),
			hpl::cVector3f( 0.72f, -0.72f, 0.0f),
			hpl::cVector3f( 0.72f,  0.72f, 0.0f),
			hpl::cVector3f(-0.72f,  0.72f, 0.0f)
		};
		const hpl::cVector3f texCoords[4] = {
			hpl::cVector3f(0.0f, 1.0f, 0.0f),
			hpl::cVector3f(1.0f, 1.0f, 0.0f),
			hpl::cVector3f(1.0f, 0.0f, 0.0f),
			hpl::cVector3f(0.0f, 0.0f, 0.0f)
		};
		const hpl::cColor colors[4] = {
			hpl::cColor(1.0f, 0.55f, 0.35f, 1.0f),
			hpl::cColor(0.35f, 1.0f, 0.55f, 1.0f),
			hpl::cColor(0.45f, 0.65f, 1.0f, 1.0f),
			hpl::cColor(1.0f, 0.90f, 0.35f, 1.0f)
		};
		for(unsigned int i = 0; i < 4; ++i)
		{
			aBuffer.AddVertexVec4f(hpl::eVertexBufferElement_Position,
				positions[i], 1.0f);
			aBuffer.AddVertexVec3f(hpl::eVertexBufferElement_Normal,
				hpl::cVector3f(0.0f, 0.0f, 1.0f));
			aBuffer.AddVertexColor(hpl::eVertexBufferElement_Color0,
				colors[i]);
			aBuffer.AddVertexVec3f(hpl::eVertexBufferElement_Texture0,
				texCoords[i]);
			aBuffer.AddVertexVec4f(
				hpl::eVertexBufferElement_Texture1Tangent,
				hpl::cVector3f(1.0f, 0.0f, 0.0f), 1.0f);
		}
		const unsigned int indices[6] = { 0, 1, 2, 2, 3, 0 };
		for(unsigned int i = 0; i < 6; ++i) aBuffer.AddIndex(indices[i]);
	}

#if HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF
	unsigned short ForwardProofColor565(unsigned int alBlockX,
		unsigned int alBlockY, unsigned int alBlockWidth,
		unsigned int alBlockHeight)
	{
		if(alBlockX == 0) return 0xF800u;
		if(alBlockX + 1 == alBlockWidth) return 0xFFE0u;
		if(alBlockY == 0) return 0x07E0u;
		if(alBlockY + 1 == alBlockHeight) return 0x001Fu;
		if((alBlockX * alBlockHeight) / alBlockWidth == alBlockY)
			return 0xF81Fu;
		static const unsigned short palette[7] = {
			0xF800u, 0x07E0u, 0x001Fu, 0xFFE0u,
			0xF81Fu, 0x07FFu, 0xFFFFu
		};
		const unsigned int coarseX = alBlockX / 2u;
		const unsigned int coarseY = alBlockY / 2u;
		return palette[(coarseX + coarseY * 3u +
			((coarseX ^ coarseY) & 3u)) % 7u];
	}

	void ExpandForwardProofColor565(unsigned short alColor,
		unsigned char& alRed, unsigned char& alGreen,
		unsigned char& alBlue)
	{
		const unsigned int red = (alColor >> 11) & 31u;
		const unsigned int green = (alColor >> 5) & 63u;
		const unsigned int blue = alColor & 31u;
		alRed = static_cast<unsigned char>((red << 3) | (red >> 2));
		alGreen = static_cast<unsigned char>((green << 2) | (green >> 4));
		alBlue = static_cast<unsigned char>((blue << 3) | (blue >> 2));
	}

	void FillForwardTextureProof(unsigned int alWidth,
		unsigned int alHeight, unsigned char* apRgba8,
		unsigned char* apBc1)
	{
		const unsigned int blockWidth = alWidth / 4u;
		const unsigned int blockHeight = alHeight / 4u;
		for(unsigned int blockY = 0; blockY < blockHeight; ++blockY)
		{
			for(unsigned int blockX = 0; blockX < blockWidth; ++blockX)
			{
				const unsigned short color = ForwardProofColor565(blockX,
					blockY, blockWidth, blockHeight);
				unsigned char* pBlock = apBc1 +
					(blockY * blockWidth + blockX) * 8u;
				pBlock[0] = static_cast<unsigned char>(color & 0xffu);
				pBlock[1] = static_cast<unsigned char>(color >> 8);
				memset(pBlock + 2, 0, 6);

				unsigned char red = 0;
				unsigned char green = 0;
				unsigned char blue = 0;
				ExpandForwardProofColor565(color, red, green, blue);
				for(unsigned int localY = 0; localY < 4; ++localY)
				{
					for(unsigned int localX = 0; localX < 4; ++localX)
					{
						unsigned char* pPixel = apRgba8 +
							(((blockY * 4u + localY) * alWidth +
							(blockX * 4u + localX)) * 4u);
						pPixel[0] = red;
						pPixel[1] = green;
						pPixel[2] = blue;
						pPixel[3] = 255;
					}
				}
			}
		}
	}

	unsigned int ForwardProofHash(const unsigned char* apBytes,
		unsigned int alByteCount)
	{
		unsigned int hash = 2166136261u;
		for(unsigned int i = 0; i < alByteCount; ++i)
		{
			hash ^= apBytes[i];
			hash *= 16777619u;
		}
		return hash;
	}

	bool CreateForwardTextureProofPair(
		hpl::cLowLevelGraphicsVitaGxm& aGraphics,
		unsigned int alWidth, unsigned int alHeight,
		const char* apRgbaName, const char* apBc1Name,
		std::unique_ptr<hpl::iTexture>& apRgbaTexture,
		std::unique_ptr<hpl::iTexture>& apBc1Texture)
	{
		const unsigned int rgbaByteSize = alWidth * alHeight * 4u;
		const unsigned int bc1ByteSize = alWidth * alHeight / 2u;
		unsigned char* pRgba8 =
			static_cast<unsigned char*>(malloc(rgbaByteSize));
		unsigned char* pBc1 =
			static_cast<unsigned char*>(malloc(bc1ByteSize));
		if(pRgba8 == NULL || pBc1 == NULL)
		{
			free(pBc1);
			free(pRgba8);
			return false;
		}
		FillForwardTextureProof(alWidth, alHeight, pRgba8, pBc1);
		printf("%s forward-texture-proof source=%ux%u rgba-fnv=%08x "
			"bc1-fnv=%08x\n", kLogPrefix, alWidth, alHeight,
			ForwardProofHash(pRgba8, rgbaByteSize),
			ForwardProofHash(pBc1, bc1ByteSize));
		fflush(stdout);

		apRgbaTexture.reset(aGraphics.CreateTexture(apRgbaName,
			hpl::eTextureType_2D, hpl::eTextureUsage_Normal));
		apBc1Texture.reset(aGraphics.CreateTexture(apBc1Name,
			hpl::eTextureType_2D, hpl::eTextureUsage_Normal));
		if(!apRgbaTexture.get() || !apBc1Texture.get())
		{
			free(pBc1);
			free(pRgba8);
			return false;
		}
		apRgbaTexture->SetUseMipMaps(false);
		apRgbaTexture->SetFilter(
#if HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_LINEAR_FILTER
			hpl::eTextureFilter_Bilinear);
#else
			hpl::eTextureFilter_Nearest);
#endif
		apRgbaTexture->SetWrapSTR(
#if HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_REPEAT_UV
			hpl::eTextureWrap_Repeat);
#else
			hpl::eTextureWrap_Clamp);
#endif
		apBc1Texture->SetUseMipMaps(false);
		apBc1Texture->SetFilter(
#if HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_LINEAR_FILTER
			hpl::eTextureFilter_Bilinear);
#else
			hpl::eTextureFilter_Nearest);
#endif
		apBc1Texture->SetWrapSTR(
#if HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_REPEAT_UV
			hpl::eTextureWrap_Repeat);
#else
			hpl::eTextureWrap_Clamp);
#endif

		const bool rgbaCreated = apRgbaTexture->CreateFromRawData(
			hpl::cVector3l(static_cast<int>(alWidth),
				static_cast<int>(alHeight), 1),
			hpl::ePixelFormat_RGBA, pRgba8);
		hpl::cBitmap bitmap;
		bitmap.SetSize(hpl::cVector3l(static_cast<int>(alWidth),
			static_cast<int>(alHeight), 1));
		bitmap.SetPixelFormat(hpl::ePixelFormat_DXT1);
		bitmap.SetBytesPerPixel(0);
		bitmap.SetIsCompressed(true);
		bitmap.SetUpData(1, 1);
		hpl::cBitmapData* pLevel = bitmap.GetData(0, 0);
		if(pLevel != NULL)
			pLevel->SetData(pBc1, static_cast<int>(bc1ByteSize));
		const bool bc1Created = pLevel != NULL &&
			apBc1Texture->CreateFromBitmap(&bitmap);
		free(pBc1);
		free(pRgba8);
		return rgbaCreated && bc1Created;
	}

	void PopulateForwardTextureProofQuad(hpl::iVertexBuffer& aBuffer,
		float afLeft, float afRight, float afBottom, float afTop)
	{
		aBuffer.CreateElementArray(hpl::eVertexBufferElement_Position,
			hpl::eVertexBufferElementFormat_Float, 4);
		aBuffer.CreateElementArray(hpl::eVertexBufferElement_Normal,
			hpl::eVertexBufferElementFormat_Float, 3);
		aBuffer.CreateElementArray(hpl::eVertexBufferElement_Color0,
			hpl::eVertexBufferElementFormat_Float, 4);
		aBuffer.CreateElementArray(hpl::eVertexBufferElement_Texture0,
			hpl::eVertexBufferElementFormat_Float, 3);
		aBuffer.CreateElementArray(
			hpl::eVertexBufferElement_Texture1Tangent,
			hpl::eVertexBufferElementFormat_Float, 4);
		const hpl::cVector3f positions[4] = {
			hpl::cVector3f(afLeft, afBottom, 0.0f),
			hpl::cVector3f(afRight, afBottom, 0.0f),
			hpl::cVector3f(afRight, afTop, 0.0f),
			hpl::cVector3f(afLeft, afTop, 0.0f)
		};
		const hpl::cVector3f texCoords[4] = {
#if HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_REPEAT_UV
			hpl::cVector3f(-7.25f, 13.5f, 0.0f),
			hpl::cVector3f(11.75f, 13.5f, 0.0f),
			hpl::cVector3f(11.75f, -5.5f, 0.0f),
			hpl::cVector3f(-7.25f, -5.5f, 0.0f)
#else
			hpl::cVector3f(0.0f, 1.0f, 0.0f),
			hpl::cVector3f(1.0f, 1.0f, 0.0f),
			hpl::cVector3f(1.0f, 0.0f, 0.0f),
			hpl::cVector3f(0.0f, 0.0f, 0.0f)
#endif
		};
		const unsigned int firstVisibleVertex =
			kForwardTextureProofVertexCount - 4u;
#if HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_HIGH_VERTEX_INDEX
		// Only the final four vertices are indexed. The unused prefix places all
		// five production attributes, especially TEXCOORD0 at byte offset 44 in
		// the 72-byte ABI, beyond the four-MiB boundary without changing shaders.
		for(unsigned int i = 0; i < firstVisibleVertex; ++i)
		{
			aBuffer.AddVertexVec4f(hpl::eVertexBufferElement_Position,
				hpl::cVector3f(4.0f, 4.0f, 0.0f), 1.0f);
			aBuffer.AddVertexVec3f(hpl::eVertexBufferElement_Normal,
				hpl::cVector3f(0.0f, 0.0f, 1.0f));
			aBuffer.AddVertexColor(hpl::eVertexBufferElement_Color0,
				hpl::cColor(1.0f));
			aBuffer.AddVertexVec3f(hpl::eVertexBufferElement_Texture0,
				hpl::cVector3f(0.25f, 0.75f, 0.0f));
			aBuffer.AddVertexVec4f(
				hpl::eVertexBufferElement_Texture1Tangent,
				hpl::cVector3f(1.0f, 0.0f, 0.0f), 1.0f);
		}
#endif
		for(unsigned int i = 0; i < 4; ++i)
		{
			aBuffer.AddVertexVec4f(hpl::eVertexBufferElement_Position,
				positions[i], 1.0f);
			aBuffer.AddVertexVec3f(hpl::eVertexBufferElement_Normal,
				hpl::cVector3f(0.0f, 0.0f, 1.0f));
			aBuffer.AddVertexColor(hpl::eVertexBufferElement_Color0,
				hpl::cColor(1.0f));
			aBuffer.AddVertexVec3f(hpl::eVertexBufferElement_Texture0,
				texCoords[i]);
			aBuffer.AddVertexVec4f(
				hpl::eVertexBufferElement_Texture1Tangent,
				hpl::cVector3f(1.0f, 0.0f, 0.0f), 1.0f);
		}
		const unsigned int indices[6] = {
			firstVisibleVertex + 0u, firstVisibleVertex + 1u,
			firstVisibleVertex + 2u, firstVisibleVertex + 2u,
			firstVisibleVertex + 3u, firstVisibleVertex + 0u
		};
		for(unsigned int i = 0; i < 6; ++i) aBuffer.AddIndex(indices[i]);
	}

	int RunForwardTextureProof(hpl::cLowLevelGraphicsVitaGxm& aGraphics,
		hpl::iGpuProgram& aProgram)
	{
		static const unsigned int widths[4] = { 256, 256, 256, 256 };
		static const unsigned int heights[4] = { 256, 256, 512, 512 };
		static const float lefts[4] = { -0.97f, -0.43f, 0.11f, 0.56f };
		static const float rights[4] = { -0.47f, 0.03f, 0.49f, 0.94f };
		std::unique_ptr<hpl::iTexture> textures[4];
		std::unique_ptr<hpl::iVertexBuffer> buffers[4];
		printf("%s forward-texture-proof vertex-count=%u first-index=%u "
			"texcoord-byte-offset=%u fallback-map-mask=%u\n", kLogPrefix,
			kForwardTextureProofVertexCount,
			kForwardTextureProofVertexCount - 4u,
			(kForwardTextureProofVertexCount - 4u) *
				hpl::kVitaGxmForwardVertexStride +
				hpl::kVitaGxmForwardTexCoordOffset,
			static_cast<unsigned int>(
#if HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_FALLBACK_MATERIAL_MAPS
				HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_FALLBACK_MAP_MASK
#else
				0
#endif
			));
		fflush(stdout);
		if(!CreateForwardTextureProofPair(aGraphics, widths[0], heights[0],
			"forward-proof-square-rgba", "forward-proof-square-bc1",
			textures[0], textures[1]) ||
			!CreateForwardTextureProofPair(aGraphics, widths[2], heights[2],
				"forward-proof-rectangle-rgba",
				"forward-proof-rectangle-bc1", textures[2], textures[3]))
		{
			return LogFailure("10-forward-texture-proof", "texture creation",
				eHarnessResult_Texture);
		}

		for(unsigned int i = 0; i < 4; ++i)
		{
			buffers[i].reset(aGraphics.CreateVertexBuffer(
				hpl::eVertexBufferType_Hardware,
				hpl::eVertexBufferDrawType_Tri,
				hpl::eVertexBufferUsageType_Static,
				static_cast<int>(kForwardTextureProofVertexCount), 6));
			if(!buffers[i].get())
				return LogFailure("11-forward-texture-proof",
					"vertex buffer factory", eHarnessResult_VertexBufferFactory);
			PopulateForwardTextureProofQuad(*buffers[i], lefts[i], rights[i],
				-0.72f, 0.72f);
			if(!buffers[i]->Compile(0))
				return LogFailure("12-forward-texture-proof",
					"72-byte vertex buffer", eHarnessResult_VertexBufferCompile);
		}

		if(!SetVec3(aProgram, "uBoxAmbient", 1.0f, 1.0f, 1.0f) ||
			!SetVec4(aProgram, "uLightColor0", 0.0f, 0.0f, 0.0f, 0.0f) ||
			!SetVec4(aProgram, "uLightColor1", 0.0f, 0.0f, 0.0f, 0.0f) ||
			!SetVec4(aProgram, "uLightColor2", 0.0f, 0.0f, 0.0f, 0.0f) ||
			!SetVec4(aProgram, "uLightColor3", 0.0f, 0.0f, 0.0f, 0.0f))
		{
			return LogFailure("13-forward-texture-proof", "uniform override",
				eHarnessResult_ProgramParameters);
		}

		aGraphics.SetIdentityMatrix(hpl::eMatrix_ModelView);
		aGraphics.SetIdentityMatrix(hpl::eMatrix_Projection);
		aGraphics.SetDepthTestActive(false);
		aGraphics.SetDepthWriteActive(false);
		aGraphics.SetCullActive(false);
		aGraphics.SetBlendActive(false);
		aProgram.Bind();
		const unsigned int failureBaseline =
			aGraphics.GetReportedFailureCountForPreview();
		bool failed = failureBaseline != 0;
		for(unsigned int frame = 0;
			frame < kForwardTextureProofFrameCount && !failed; ++frame)
		{
			aGraphics.SetClearColor(hpl::cColor(0.015f, 0.02f, 0.035f, 1.0f));
			aGraphics.ClearFrameBuffer(eClearFrameBufferFlag_Color |
				eClearFrameBufferFlag_Depth);
			for(unsigned int panel = 0; panel < 4 && !failed; ++panel)
			{
				const float sampleMaterialMaps = panel >= 2 ? 1.0f : 0.0f;
				if(!SetFloat(aProgram, "uHasNormal", sampleMaterialMaps) ||
					!SetFloat(aProgram, "uHasSpecular", sampleMaterialMaps))
				{
					failed = true;
					break;
				}
				aGraphics.SetTexture(0, textures[panel].get());
				for(unsigned int unit = 1; unit < 4; ++unit)
				{
					hpl::iTexture* pMaterialMap = textures[panel].get();
#if HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_FALLBACK_MATERIAL_MAPS
					if((HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_FALLBACK_MAP_MASK &
						(1u << (unit - 1u))) != 0)
						pMaterialMap = NULL;
#endif
					aGraphics.SetTexture(unit, pMaterialMap);
				}
				buffers[panel]->Draw();
				failed = aGraphics.GetReportedFailureCountForPreview() !=
					failureBaseline;
				if(!failed) ++gHarnessCounts.mlDisplayDraws;
			}
			aGraphics.SwapBuffers();
			failed = failed ||
				aGraphics.GetReportedFailureCountForPreview() != failureBaseline;
			if(!failed)
			{
				++gHarnessCounts.mlFrames;
				++gHarnessCounts.mlPresents;
			}
		}
		aGraphics.WaitAndFinishRendering();
		aProgram.UnBind();
		for(unsigned int unit = 0; unit < 4; ++unit)
			aGraphics.SetTexture(unit, NULL);
		if(failed)
			return LogFailure("14-forward-texture-proof", "draw/present",
				eHarnessResult_Present);
		LogPass("14-forward-texture-proof");
		return static_cast<int>(eHarnessResult_Success);
	}
#endif

	void PopulateDynamicQuad(hpl::iVertexBuffer& aBuffer)
	{
		aBuffer.CreateElementArray(hpl::eVertexBufferElement_Position,
			hpl::eVertexBufferElementFormat_Float, 4);
		aBuffer.CreateElementArray(hpl::eVertexBufferElement_Color0,
			hpl::eVertexBufferElementFormat_Float, 4);
		aBuffer.CreateElementArray(hpl::eVertexBufferElement_Texture0,
			hpl::eVertexBufferElementFormat_Float, 3);

		const hpl::cVector3f positions[4] = {
			hpl::cVector3f(-0.84f, -0.84f, 0.0f),
			hpl::cVector3f( 0.84f, -0.84f, 0.0f),
			hpl::cVector3f( 0.84f,  0.84f, 0.0f),
			hpl::cVector3f(-0.84f,  0.84f, 0.0f)
		};
		const hpl::cVector3f texCoords[4] = {
			hpl::cVector3f(0.0f, 1.0f, 0.0f),
			hpl::cVector3f(1.0f, 1.0f, 0.0f),
			hpl::cVector3f(1.0f, 0.0f, 0.0f),
			hpl::cVector3f(0.0f, 0.0f, 0.0f)
		};
		for(unsigned int i = 0; i < 4; ++i)
		{
			aBuffer.AddVertexVec4f(hpl::eVertexBufferElement_Position,
				positions[i], 1.0f);
			aBuffer.AddVertexColor(hpl::eVertexBufferElement_Color0,
				hpl::cColor(1.0f));
			aBuffer.AddVertexVec3f(hpl::eVertexBufferElement_Texture0,
				texCoords[i]);
			aBuffer.AddIndex(i);
		}
		/* Four source quad indices canonicalize to six triangle-list indices. */
		aBuffer.SetElementNum(4);
	}

	bool MutateDynamicQuad(hpl::iVertexBuffer& aBuffer, float afPulse)
	{
		float *pPositions = aBuffer.GetFloatArray(
			hpl::eVertexBufferElement_Position);
		float *pColors = aBuffer.GetFloatArray(
			hpl::eVertexBufferElement_Color0);
		if(pPositions == NULL || pColors == NULL) return false;

		const float scale = 0.76f + afPulse * 0.08f;
		const float x[4] = { -scale, scale, scale, -scale };
		const float y[4] = { -scale, -scale, scale, scale };
		for(unsigned int i = 0; i < 4; ++i)
		{
			pPositions[i * 4 + 0] = x[i];
			pPositions[i * 4 + 1] = y[i];
			pPositions[i * 4 + 2] = 0.0f;
			pPositions[i * 4 + 3] = 1.0f;
			pColors[i * 4 + 0] = 0.72f + afPulse * 0.28f;
			pColors[i * 4 + 1] = 0.82f + (1.0f - afPulse) * 0.18f;
			pColors[i * 4 + 2] = 1.0f;
			pColors[i * 4 + 3] = 1.0f;
		}
		aBuffer.UpdateData(
			eVertexElementFlag_Position | eVertexElementFlag_Color0, false);
		return true;
	}

	bool IsLinearRgbaTexture(hpl::iTexture *apTexture,
		unsigned int alWidth, unsigned int alHeight)
	{
		hpl::cTextureVitaGxm *pTexture =
			dynamic_cast<hpl::cTextureVitaGxm *>(apTexture);
		const hpl::cVitaGxmTexture2D *pNative = pTexture != NULL
			? pTexture->GetNativeTextureForPreview() : NULL;
		const SceGxmTexture *pDescriptor = pNative != NULL
			? pNative->GetNativeTexture() : NULL;
		return pNative != NULL && pNative->IsValid() && !pNative->IsCube() &&
			!pNative->IsCompressed() && pNative->GetWidth() == alWidth &&
			pNative->GetHeight() == alHeight && pDescriptor != NULL &&
			sceGxmTextureGetType(pDescriptor) == SCE_GXM_TEXTURE_LINEAR &&
			sceGxmTextureGetFormat(pDescriptor) ==
				SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR;
	}

	int RunHarness()
	{
		{
			hpl::cLowLevelGraphicsVitaGxm graphics;
			if(!graphics.Init(960, 544, 0, 32, 1, 0,
				hpl::eGpuProgramFormat_CG,
				"Amnesia native runtime Cg draw", hpl::cVector2l(0)))
			{
				return LogFailure("01-gxm-init", "Init",
					eHarnessResult_GxmInit);
			}
			// Compiler-coverage builds disable persistent GXP hits. The explicit cache
			// variant leaves production behavior enabled for unattended cold/warm runs.
			graphics.SetShaderCacheEnabled(kShaderCacheEnabled != 0);
			LogPass("01-gxm-init");

			static const char gUnsupportedDesktopFragment[] =
				"#version 120\n"
				"uniform vec4 uArray[2];\n"
				"void main(void){ gl_FragColor = uArray[0]; }\n";
			std::unique_ptr<hpl::iGpuShader> unsupportedShader(
				graphics.CreateGpuShader("_test_array_support_frag.glsl",
					hpl::eGpuShaderType_Fragment));
			if(!unsupportedShader.get())
			{
				return LogFailure("02-unsupported-shader-rejection",
					"CreateGpuShader",
					eHarnessResult_UnsupportedShaderAdmission);
			}
			if(unsupportedShader->CreateFromString(
				gUnsupportedDesktopFragment, "main", true))
			{
				return LogFailure("02-unsupported-shader-rejection",
					"unsupported desktop GLSL was admitted",
					eHarnessResult_UnsupportedShaderAdmission);
			}
			unsupportedShader.reset();
			++gHarnessCounts.mlUnsupportedShaderRejections;
			LogPass("02-unsupported-shader-rejection");

			hpl::cVitaGxmForwardShaderSourceView vertexSource;
			hpl::cVitaGxmForwardShaderSourceView fragmentSource;
			if(!hpl::VitaGxmGetForwardShaderSource(
				hpl::eVitaGxmForwardProgram_Solid,
				hpl::eVitaGxmForwardStage_Vertex, vertexSource) ||
				!hpl::VitaGxmGetForwardShaderSource(
					hpl::eVitaGxmForwardProgram_Solid,
					hpl::eVitaGxmForwardStage_Fragment, fragmentSource) ||
				!ValidateSourceView(vertexSource) ||
				!ValidateSourceView(fragmentSource))
			{
				return LogFailure("02-source-catalog", "VitaForwardSolid",
					eHarnessResult_SourceCatalog);
			}
			LogPass("02-source-catalog");

			std::unique_ptr<hpl::iGpuShader> vertexShader(
				graphics.CreateGpuShader("VitaForwardSolid.vert",
					hpl::eGpuShaderType_Vertex));
			if(!vertexShader.get())
			{
				return LogFailure("03-vertex-shader-factory", "CreateGpuShader",
					eHarnessResult_VertexShaderFactory);
			}
			LogPass("03-vertex-shader-factory");

			std::unique_ptr<hpl::iGpuShader> fragmentShader(
				graphics.CreateGpuShader("VitaForwardSolid.frag",
					hpl::eGpuShaderType_Fragment));
			if(!fragmentShader.get())
			{
				return LogFailure("04-fragment-shader-factory",
					"CreateGpuShader", eHarnessResult_FragmentShaderFactory);
			}
			LogPass("04-fragment-shader-factory");

			if(!vertexShader->CreateFromString(vertexSource.mpSource,
				"main", true))
			{
				return LogFailure("05-runtime-cg-vertex", "libshacccg/compiler",
					eHarnessResult_VertexCompile);
			}
			++gHarnessCounts.mlForwardShadersLoaded;
			LogPass("05-runtime-cg-vertex");
			if(!fragmentShader->CreateFromString(fragmentSource.mpSource,
				"main", true))
			{
				return LogFailure("06-runtime-cg-fragment",
					"libshacccg/compiler", eHarnessResult_FragmentCompile);
			}
			++gHarnessCounts.mlForwardShadersLoaded;
			LogPass("06-runtime-cg-fragment");

			std::unique_ptr<hpl::iGpuProgram> program(
				graphics.CreateGpuProgram("VitaForwardSolid"));
			if(!program.get())
			{
				return LogFailure("07-program-factory", "CreateGpuProgram",
					eHarnessResult_ProgramFactory);
			}
			program->SetAutoDestroyShaders(false);
			program->SetShader(hpl::eGpuShaderType_Vertex,
				vertexShader.get());
			program->SetShader(hpl::eGpuShaderType_Fragment,
				fragmentShader.get());
			if(!program->Link())
			{
				return LogFailure("08-program-link", "reflection/patcher",
					eHarnessResult_ProgramLink);
			}
			++gHarnessCounts.mlForwardProgramsLinked;
			LogPass("08-program-link");

			hpl::cGpuProgramVitaGxm *pSolidNativeProgram =
				dynamic_cast<hpl::cGpuProgramVitaGxm *>(program.get());
			unsigned int solidSamplerBindings = 0;
			if(pSolidNativeProgram == NULL ||
				!ValidateForwardSamplerBindings(*pSolidNativeProgram,
					hpl::eVitaGxmForwardProgram_Solid,
					solidSamplerBindings))
			{
				return LogFailure("09-forward-sampler-bindings",
					"VitaForwardSolid",
					eHarnessResult_ForwardVariantSamplers);
			}
			gHarnessCounts.mlForwardSamplerBindingsChecked +=
				solidSamplerBindings;
			++gHarnessCounts.mlForwardVariantsChecked;

			if(!ConfigureSolidProgram(*program))
			{
				return LogFailure("09-program-parameters", "uniform/sampler",
					eHarnessResult_ProgramParameters);
			}
			LogPass("09-program-parameters");

#if HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF
			graphics.FinalizeShaderCatalogStartup();
			LogPass("09-forward-texture-proof-catalog-finalized");
			const int textureProofResult =
				RunForwardTextureProof(graphics, *program);
			graphics.WaitAndFinishRendering();
			const bool programReleased =
				pSolidNativeProgram->DestroyNativeObjects();
			program.reset();
			fragmentShader.reset();
			vertexShader.reset();
			if(textureProofResult != 0) return textureProofResult;
			if(!programReleased ||
				graphics.GetReportedFailureCountForPreview() != 0)
			{
				return LogFailure("26-forward-texture-proof-teardown",
					"program/backend", eHarnessResult_Teardown);
			}
			LogPass("26-forward-texture-proof-teardown");
			return static_cast<int>(eHarnessResult_Success);
#endif

			for(unsigned int programIndex =
				static_cast<unsigned int>(
					hpl::eVitaGxmForwardProgram_Solid) + 1;
				programIndex < static_cast<unsigned int>(
					hpl::eVitaGxmForwardProgram_Count); ++programIndex)
			{
				const hpl::eVitaGxmForwardProgram forwardProgram =
					static_cast<hpl::eVitaGxmForwardProgram>(programIndex);
				const hpl::cVitaGxmForwardProgramContract *pContract =
					hpl::VitaGxmGetForwardProgramContract(forwardProgram);
				if(pContract == NULL)
				{
					return LogFailure("09-forward-source-catalog",
						"program contract",
						eHarnessResult_ForwardVariantSource);
				}

				hpl::cVitaGxmForwardShaderSourceView variantVertexSource;
				hpl::cVitaGxmForwardShaderSourceView variantFragmentSource;
				if(!hpl::VitaGxmGetForwardShaderSource(forwardProgram,
					hpl::eVitaGxmForwardStage_Vertex,
					variantVertexSource) ||
					!hpl::VitaGxmGetForwardShaderSource(forwardProgram,
						hpl::eVitaGxmForwardStage_Fragment,
						variantFragmentSource) ||
					!ValidateSourceView(variantVertexSource) ||
					!ValidateSourceView(variantFragmentSource))
				{
					return LogFailure("09-forward-source-catalog",
						pContract->mpName,
						eHarnessResult_ForwardVariantSource);
				}

				hpl::tString variantVertexName = pContract->mpName;
				variantVertexName += ".vert";
				hpl::tString variantFragmentName = pContract->mpName;
				variantFragmentName += ".frag";
				std::unique_ptr<hpl::iGpuShader> variantVertexShader(
					graphics.CreateGpuShader(variantVertexName,
						hpl::eGpuShaderType_Vertex));
				std::unique_ptr<hpl::iGpuShader> variantFragmentShader(
					graphics.CreateGpuShader(variantFragmentName,
						hpl::eGpuShaderType_Fragment));
				if(!variantVertexShader.get() || !variantFragmentShader.get())
				{
					return LogFailure("09-forward-shader-factory",
						pContract->mpName,
						eHarnessResult_ForwardVariantShaderFactory);
				}
				if(!variantVertexShader->CreateFromString(
					variantVertexSource.mpSource, "main", true))
				{
					return LogFailure("09-forward-runtime-cg-vertex",
						pContract->mpName,
						eHarnessResult_ForwardVariantCompile);
				}
				++gHarnessCounts.mlForwardShadersLoaded;
				if(!variantFragmentShader->CreateFromString(
					variantFragmentSource.mpSource, "main", true))
				{
					return LogFailure("09-forward-runtime-cg-fragment",
						pContract->mpName,
						eHarnessResult_ForwardVariantCompile);
				}
				++gHarnessCounts.mlForwardShadersLoaded;

				std::unique_ptr<hpl::iGpuProgram> variantProgram(
					graphics.CreateGpuProgram(pContract->mpName));
				if(!variantProgram.get())
				{
					return LogFailure("09-forward-program-factory",
						pContract->mpName,
						eHarnessResult_ForwardVariantProgramFactory);
				}
				variantProgram->SetAutoDestroyShaders(false);
				variantProgram->SetShader(hpl::eGpuShaderType_Vertex,
					variantVertexShader.get());
				variantProgram->SetShader(hpl::eGpuShaderType_Fragment,
					variantFragmentShader.get());
				if(!variantProgram->Link())
				{
					return LogFailure("09-forward-program-link",
						pContract->mpName,
						eHarnessResult_ForwardVariantLink);
				}
				++gHarnessCounts.mlForwardProgramsLinked;

				hpl::cGpuProgramVitaGxm *pNativeVariant =
					dynamic_cast<hpl::cGpuProgramVitaGxm *>(
						variantProgram.get());
				unsigned int samplerBindings = 0;
				if(pNativeVariant == NULL ||
					!ValidateForwardSamplerBindings(*pNativeVariant,
						forwardProgram, samplerBindings))
				{
					return LogFailure("09-forward-sampler-bindings",
						pContract->mpName,
						eHarnessResult_ForwardVariantSamplers);
				}
				gHarnessCounts.mlForwardSamplerBindingsChecked +=
					samplerBindings;
				++gHarnessCounts.mlForwardVariantsChecked;
				if(!pNativeVariant->DestroyNativeObjects())
				{
					return LogFailure("09-forward-native-teardown",
						pContract->mpName,
						eHarnessResult_ForwardVariantTeardown);
				}
			}

			const unsigned int expectedForwardVariants =
				static_cast<unsigned int>(
					hpl::eVitaGxmForwardProgram_Count);
			const unsigned int expectedForwardSamplerBindings =
				GetExpectedForwardSamplerBindingCount();
			if(expectedForwardVariants != kExpectedForwardVariantCount ||
				expectedForwardVariants * 2 != kExpectedForwardShaderCount ||
				expectedForwardSamplerBindings !=
					kExpectedForwardSamplerBindingCount ||
				gHarnessCounts.mlForwardVariantsChecked !=
				expectedForwardVariants ||
				gHarnessCounts.mlForwardShadersLoaded !=
					expectedForwardVariants * 2 ||
				gHarnessCounts.mlForwardProgramsLinked !=
					expectedForwardVariants ||
				gHarnessCounts.mlForwardSamplerBindingsChecked !=
					expectedForwardSamplerBindings)
			{
				return LogFailure("09-forward-program-matrix",
					"aggregate count",
						eHarnessResult_ForwardVariantSamplers);
			}
			graphics.FinalizeShaderCatalogStartup();
			LogPass("09-forward-program-matrix");

			unsigned char pixels[kTextureSize * kTextureSize * 4];
			FillTexture(pixels);
			std::unique_ptr<hpl::iTexture> texture(graphics.CreateTexture(
				"runtime-cg-checker", hpl::eTextureType_2D,
				hpl::eTextureUsage_Normal));
			if(!texture.get() || !texture->CreateFromRawData(
				hpl::cVector3l(static_cast<int>(kTextureSize),
					static_cast<int>(kTextureSize), 1),
				hpl::ePixelFormat_RGBA, pixels))
			{
				return LogFailure("10-texture", "RGBA upload",
					eHarnessResult_Texture);
			}
			for(unsigned int unit = 0; unit < 4; ++unit)
				graphics.SetTexture(unit, texture.get());
			LogPass("10-texture");

			std::unique_ptr<hpl::iVertexBuffer> vertexBuffer(
				graphics.CreateVertexBuffer(hpl::eVertexBufferType_Hardware,
					hpl::eVertexBufferDrawType_Tri,
					hpl::eVertexBufferUsageType_Static, 4, 6));
			if(!vertexBuffer.get())
			{
				return LogFailure("11-vertex-buffer-factory",
					"CreateVertexBuffer", eHarnessResult_VertexBufferFactory);
			}
			PopulateQuad(*vertexBuffer);
			if(!vertexBuffer->Compile(0))
			{
				return LogFailure("12-vertex-buffer-compile", "72-byte mesh",
					eHarnessResult_VertexBufferCompile);
			}
			LogPass("12-vertex-buffer-compile");

			std::unique_ptr<hpl::iVertexBuffer> dynamicQuad(
				graphics.CreateVertexBuffer(hpl::eVertexBufferType_Hardware,
					hpl::eVertexBufferDrawType_Quad,
					hpl::eVertexBufferUsageType_Dynamic, 4, 4));
			if(!dynamicQuad.get())
			{
				return LogFailure("13-dynamic-quad-factory",
					"Hardware/Dynamic/Quad", eHarnessResult_DynamicQuadFactory);
			}
			LogPass("13-dynamic-quad-factory");
			PopulateDynamicQuad(*dynamicQuad);
			if(!dynamicQuad->Compile(0) || dynamicQuad->GetElementNum() != 4)
			{
				return LogFailure("14-dynamic-quad-compile",
					"minimal streams/quad canonicalization",
					eHarnessResult_DynamicQuadCompile);
			}
			LogPass("14-dynamic-quad-compile");

			std::unique_ptr<hpl::iTexture> renderTargetTexture(
				graphics.CreateTexture("runtime-cg-offscreen-color",
					hpl::eTextureType_2D, hpl::eTextureUsage_RenderTarget));
			if(!renderTargetTexture.get() ||
				!renderTargetTexture->CreateFromRawData(
					hpl::cVector3l(static_cast<int>(kRenderTargetSize),
						static_cast<int>(kRenderTargetSize), 1),
					hpl::ePixelFormat_RGBA, NULL) ||
				!IsLinearRgbaTexture(renderTargetTexture.get(),
					kRenderTargetSize, kRenderTargetSize))
			{
				return LogFailure("15-render-target-texture",
					"64x64 linear RGBA8", eHarnessResult_RenderTargetTexture);
			}
			LogPass("15-render-target-texture");

			std::unique_ptr<hpl::iDepthStencilBuffer> depthBuffer(
				graphics.CreateDepthStencilBuffer(
					hpl::cVector2l(static_cast<int>(kRenderTargetSize),
						static_cast<int>(kRenderTargetSize)), 16, 0));
			hpl::cDepthStencilBufferVitaGxm *pNativeDepth =
				dynamic_cast<hpl::cDepthStencilBufferVitaGxm *>(
					depthBuffer.get());
			if(pNativeDepth == NULL || !pNativeDepth->IsValid())
			{
				return LogFailure("16-depth-buffer", "64x64 D16",
					eHarnessResult_DepthBuffer);
			}
			LogPass("16-depth-buffer");

			std::unique_ptr<hpl::iFrameBuffer> frameBuffer(
				graphics.CreateFrameBuffer("runtime-cg-offscreen"));
			hpl::cFrameBufferVitaGxm *pNativeFrameBuffer =
				dynamic_cast<hpl::cFrameBufferVitaGxm *>(frameBuffer.get());
			if(pNativeFrameBuffer == NULL)
			{
				return LogFailure("17-framebuffer", "native factory",
					eHarnessResult_FrameBuffer);
			}
			frameBuffer->SetTexture2D(0, renderTargetTexture.get());
			frameBuffer->SetDepthStencilBuffer(depthBuffer.get());
			if(!frameBuffer->CompileAndValidate() ||
				!pNativeFrameBuffer->IsCompiled() ||
				frameBuffer->GetSize() != hpl::cVector2l(
					static_cast<int>(kRenderTargetSize),
					static_cast<int>(kRenderTargetSize)))
			{
				return LogFailure("17-framebuffer",
					"color/depth compile", eHarnessResult_FrameBuffer);
			}
			LogPass("17-framebuffer");

			std::unique_ptr<hpl::iTexture> secondRenderTargetTexture(
				graphics.CreateTexture("runtime-cg-offscreen-color-b",
					hpl::eTextureType_2D, hpl::eTextureUsage_RenderTarget));
			if(!secondRenderTargetTexture.get() ||
				!secondRenderTargetTexture->CreateFromRawData(
					hpl::cVector3l(static_cast<int>(kSecondRenderTargetSize),
						static_cast<int>(kSecondRenderTargetSize), 1),
					hpl::ePixelFormat_RGBA, NULL) ||
				!IsLinearRgbaTexture(secondRenderTargetTexture.get(),
					kSecondRenderTargetSize, kSecondRenderTargetSize))
			{
				return LogFailure("17b-render-target-texture",
					"32x32 linear RGBA8", eHarnessResult_RenderTargetTexture);
			}

			std::unique_ptr<hpl::iDepthStencilBuffer> secondDepthBuffer(
				graphics.CreateDepthStencilBuffer(
					hpl::cVector2l(static_cast<int>(kSecondRenderTargetSize),
						static_cast<int>(kSecondRenderTargetSize)), 16, 0));
			hpl::cDepthStencilBufferVitaGxm *pSecondNativeDepth =
				dynamic_cast<hpl::cDepthStencilBufferVitaGxm *>(
					secondDepthBuffer.get());
			if(pSecondNativeDepth == NULL || !pSecondNativeDepth->IsValid())
			{
				return LogFailure("17b-depth-buffer", "32x32 D16",
					eHarnessResult_DepthBuffer);
			}

			std::unique_ptr<hpl::iFrameBuffer> secondFrameBuffer(
				graphics.CreateFrameBuffer("runtime-cg-offscreen-b"));
			hpl::cFrameBufferVitaGxm *pSecondNativeFrameBuffer =
				dynamic_cast<hpl::cFrameBufferVitaGxm *>(
					secondFrameBuffer.get());
			if(pSecondNativeFrameBuffer == NULL)
			{
				return LogFailure("17b-framebuffer", "native factory",
					eHarnessResult_FrameBuffer);
			}
			secondFrameBuffer->SetTexture2D(0,
				secondRenderTargetTexture.get());
			secondFrameBuffer->SetDepthStencilBuffer(secondDepthBuffer.get());
			if(!secondFrameBuffer->CompileAndValidate() ||
				!pSecondNativeFrameBuffer->IsCompiled() ||
				secondFrameBuffer->GetSize() != hpl::cVector2l(
					static_cast<int>(kSecondRenderTargetSize),
					static_cast<int>(kSecondRenderTargetSize)))
			{
				return LogFailure("17b-framebuffer", "color/depth compile",
					eHarnessResult_FrameBuffer);
			}
			LogPass("17b-second-framebuffer");

			std::unique_ptr<hpl::iTexture> copyTexture(graphics.CreateTexture(
				"runtime-cg-display-copy", hpl::eTextureType_2D,
				hpl::eTextureUsage_Normal));
			if(!copyTexture.get() || !copyTexture->CreateFromRawData(
				hpl::cVector3l(static_cast<int>(kCopyTextureSize),
					static_cast<int>(kCopyTextureSize), 1),
				hpl::ePixelFormat_RGBA, NULL) ||
				!IsLinearRgbaTexture(copyTexture.get(), kCopyTextureSize,
					kCopyTextureSize))
			{
				return LogFailure("18-copy-texture", "32x32 linear RGBA8",
					eHarnessResult_CopyTexture);
			}
			LogPass("18-copy-texture");

			graphics.SetIdentityMatrix(hpl::eMatrix_ModelView);
			graphics.SetIdentityMatrix(hpl::eMatrix_Projection);
			graphics.SetDepthTestActive(true);
			graphics.SetDepthWriteActive(true);
			graphics.SetCullActive(false);
			graphics.SetBlendActive(false);
			graphics.SetClearDepth(1.0f);
			program->Bind();
			const unsigned int failureBaseline =
				graphics.GetReportedFailureCountForPreview();
			if(failureBaseline != 0)
			{
				return LogFailure("18-backend-failure-baseline",
					"resource setup reported a backend failure",
					eHarnessResult_SetupFailureCount);
			}
			const char *pFailureStage = NULL;
			const char *pFailureDetail = NULL;
			eHarnessResult failureResult = eHarnessResult_Success;
			hpl::cVitaGxmContext& context = graphics.GetGxmContextForPreview();

			/*
			 * Exercise the production multi-target sequence in one logical frame.
			 * Each scene submits a real draw; B samples A, and the resumed display
			 * samples B before presentation. Snapshot the native accounting before
			 * EndFrame deliberately resets it.
			 */
			for(unsigned int unit = 0; unit < 4; ++unit)
				graphics.SetTexture(unit, texture.get());
			graphics.SetClearColor(hpl::cColor(0.03f, 0.06f, 0.11f, 1.0f));
			graphics.ClearFrameBuffer(eClearFrameBufferFlag_Color |
				eClearFrameBufferFlag_Depth);
			if(graphics.GetReportedFailureCountForPreview() != failureBaseline ||
				graphics.GetCurrentFrameBuffer() != NULL ||
				!context.IsDisplaySceneActive() ||
				context.GetSceneCountForPreview() != 1 ||
				context.GetDisplaySceneCountForPreview() != 1 ||
				context.GetOffscreenSceneCountForPreview() != 0)
			{
				pFailureStage = "19-multi-offscreen-transition";
				pFailureDetail = "initial display scene/accounting";
				failureResult = eHarnessResult_ProbeMultiOffscreen;
			}
			if(pFailureStage == NULL)
			{
				vertexBuffer->Draw();
				if(graphics.GetReportedFailureCountForPreview() != failureBaseline)
				{
					pFailureStage = "19-multi-offscreen-transition";
					pFailureDetail = "initial display draw";
					failureResult = eHarnessResult_ProbeMultiOffscreen;
				}
				else
				{
					++gHarnessCounts.mlMultiTargetDraws;
				}
			}

			if(pFailureStage == NULL)
			{
				graphics.SetCurrentFrameBuffer(frameBuffer.get());
				if(graphics.GetCurrentFrameBuffer() != frameBuffer.get() ||
					context.IsDisplaySceneActive() ||
					context.GetActiveSceneWidth() != kRenderTargetSize ||
					context.GetActiveSceneHeight() != kRenderTargetSize ||
					context.GetSceneCountForPreview() != 2 ||
					context.GetDisplaySceneCountForPreview() != 1 ||
					context.GetOffscreenSceneCountForPreview() != 1 ||
					graphics.GetReportedFailureCountForPreview() != failureBaseline)
				{
					pFailureStage = "19-multi-offscreen-transition";
					pFailureDetail = "display-to-offscreen-A/accounting";
					failureResult = eHarnessResult_ProbeMultiOffscreen;
				}
			}
			if(pFailureStage == NULL)
			{
				graphics.SetClearColor(hpl::cColor(0.28f, 0.04f, 0.10f, 1.0f));
				graphics.ClearFrameBuffer(eClearFrameBufferFlag_Color |
					eClearFrameBufferFlag_Depth);
				vertexBuffer->Draw();
				if(graphics.GetReportedFailureCountForPreview() != failureBaseline)
				{
					pFailureStage = "19-multi-offscreen-transition";
					pFailureDetail = "offscreen-A clear/draw";
					failureResult = eHarnessResult_ProbeMultiOffscreen;
				}
				else
				{
					++gHarnessCounts.mlMultiTargetDraws;
				}
			}

			if(pFailureStage == NULL)
			{
				graphics.SetCurrentFrameBuffer(secondFrameBuffer.get());
				if(graphics.GetCurrentFrameBuffer() != secondFrameBuffer.get() ||
					context.IsDisplaySceneActive() ||
					context.GetActiveSceneWidth() != kSecondRenderTargetSize ||
					context.GetActiveSceneHeight() != kSecondRenderTargetSize ||
					context.GetSceneCountForPreview() != 3 ||
					context.GetDisplaySceneCountForPreview() != 1 ||
					context.GetOffscreenSceneCountForPreview() != 2 ||
					graphics.GetReportedFailureCountForPreview() != failureBaseline)
				{
					pFailureStage = "19-multi-offscreen-transition";
					pFailureDetail = "offscreen-A-to-B/accounting";
					failureResult = eHarnessResult_ProbeMultiOffscreen;
				}
			}
			if(pFailureStage == NULL)
			{
				for(unsigned int unit = 0; unit < 4; ++unit)
					graphics.SetTexture(unit, renderTargetTexture.get());
				graphics.SetClearColor(hpl::cColor(0.03f, 0.24f, 0.12f, 1.0f));
				graphics.ClearFrameBuffer(eClearFrameBufferFlag_Color |
					eClearFrameBufferFlag_Depth);
				vertexBuffer->Draw();
				if(graphics.GetReportedFailureCountForPreview() != failureBaseline)
				{
					pFailureStage = "19-multi-offscreen-transition";
					pFailureDetail = "offscreen-B sample-A/draw";
					failureResult = eHarnessResult_ProbeMultiOffscreen;
				}
				else
				{
					++gHarnessCounts.mlMultiTargetDraws;
				}
			}

			if(pFailureStage == NULL)
			{
				graphics.SetCurrentFrameBuffer(NULL);
				if(graphics.GetCurrentFrameBuffer() != NULL ||
					!context.IsDisplaySceneActive() ||
					context.GetActiveSceneWidth() !=
						hpl::cVitaGxmContext::kScreenWidth ||
					context.GetActiveSceneHeight() !=
						hpl::cVitaGxmContext::kScreenHeight ||
					context.GetSceneCountForPreview() != 4 ||
					context.GetDisplaySceneCountForPreview() != 2 ||
					context.GetOffscreenSceneCountForPreview() != 2 ||
					graphics.GetReportedFailureCountForPreview() != failureBaseline)
				{
					pFailureStage = "19-multi-offscreen-transition";
					pFailureDetail = "offscreen-B-to-display/accounting";
					failureResult = eHarnessResult_ProbeMultiOffscreen;
				}
			}
			if(pFailureStage == NULL)
			{
				gHarnessCounts.mlMultiTargetScenes =
					context.GetSceneCountForPreview();
				gHarnessCounts.mlMultiTargetDisplayScenes =
					context.GetDisplaySceneCountForPreview();
				gHarnessCounts.mlMultiTargetOffscreenScenes =
					context.GetOffscreenSceneCountForPreview();
				for(unsigned int unit = 0; unit < 4; ++unit)
					graphics.SetTexture(unit, secondRenderTargetTexture.get());
				vertexBuffer->Draw();
				if(graphics.GetReportedFailureCountForPreview() != failureBaseline)
				{
					pFailureStage = "19-multi-offscreen-transition";
					pFailureDetail = "resumed display sample-B/draw";
					failureResult = eHarnessResult_ProbeMultiOffscreen;
				}
				else
				{
					++gHarnessCounts.mlMultiTargetDraws;
				}
			}
			if(pFailureStage == NULL)
			{
				graphics.SwapBuffers();
				if(graphics.GetReportedFailureCountForPreview() != failureBaseline ||
					graphics.GetCurrentFrameBuffer() != NULL ||
					context.IsFrameActive())
				{
					pFailureStage = "19-multi-offscreen-transition";
					pFailureDetail = "display presentation/cache reset";
					failureResult = eHarnessResult_ProbeMultiOffscreen;
				}
				else
				{
					++gHarnessCounts.mlMultiTargetPresents;
				}
			}
			if(pFailureStage == NULL)
			{
				graphics.WaitAndFinishRendering();
				if(graphics.GetReportedFailureCountForPreview() != failureBaseline ||
					gHarnessCounts.mlMultiTargetDraws != 4 ||
					gHarnessCounts.mlMultiTargetPresents != 1 ||
					gHarnessCounts.mlMultiTargetScenes != 4 ||
					gHarnessCounts.mlMultiTargetDisplayScenes != 2 ||
					gHarnessCounts.mlMultiTargetOffscreenScenes != 2)
				{
					pFailureStage = "19-multi-offscreen-transition";
					pFailureDetail = "exact draw/scene/present counts";
					failureResult = eHarnessResult_ProbeMultiOffscreen;
				}
			}

			/*
			 * Exercise the three scene-lifecycle edge cases once before the
			 * measured 240-frame run. The copy and synchronization must preserve
			 * the active offscreen binding; presenting that still-bound target must
			 * restore the display and clear the low-level framebuffer cache.
			 */
			if(pFailureStage == NULL)
			{
				for(unsigned int unit = 0; unit < 4; ++unit)
					graphics.SetTexture(unit, texture.get());
				graphics.SetCurrentFrameBuffer(frameBuffer.get());
				if(graphics.GetCurrentFrameBuffer() != frameBuffer.get() ||
					graphics.GetReportedFailureCountForPreview() != failureBaseline)
				{
					pFailureStage = "19-probe-offscreen-copy";
					pFailureDetail = "offscreen bind";
					failureResult = eHarnessResult_ProbeOffscreenCopy;
				}
			}
			if(pFailureStage == NULL)
			{
				graphics.SetClearColor(hpl::cColor(0.22f, 0.04f, 0.14f, 1.0f));
				graphics.ClearFrameBuffer(
					eClearFrameBufferFlag_Color |
					eClearFrameBufferFlag_Depth);
				vertexBuffer->Draw();
				if(graphics.GetReportedFailureCountForPreview() != failureBaseline)
				{
					pFailureStage = "19-probe-offscreen-copy";
					pFailureDetail = "offscreen clear/draw";
					failureResult = eHarnessResult_ProbeOffscreenCopy;
				}
				else
				{
					++gHarnessCounts.mlProbeDraws;
				}
			}
			if(pFailureStage == NULL)
			{
				graphics.CopyFrameBufferToTexure(copyTexture.get(),
					hpl::cVector2l(8, 8), hpl::cVector2l(16, 16),
					hpl::cVector2l(0, 0));
				if(graphics.GetReportedFailureCountForPreview() != failureBaseline ||
					graphics.GetCurrentFrameBuffer() != frameBuffer.get())
				{
					pFailureStage = "19-probe-offscreen-copy";
					pFailureDetail = "active offscreen 8,8 16x16 transfer";
					failureResult = eHarnessResult_ProbeOffscreenCopy;
				}
				else
				{
					++gHarnessCounts.mlOffscreenCopies;
				}
			}
			if(pFailureStage == NULL)
			{
				graphics.WaitAndFinishRendering();
				if(graphics.GetReportedFailureCountForPreview() != failureBaseline ||
					graphics.GetCurrentFrameBuffer() != frameBuffer.get())
				{
					pFailureStage = "20-probe-active-scene-wait";
					pFailureDetail = "active offscreen synchronization";
					failureResult = eHarnessResult_ProbeActiveSceneWait;
				}
				else
				{
					++gHarnessCounts.mlActiveSceneWaits;
				}
			}
			if(pFailureStage == NULL)
			{
				/* Intentionally leave frameBuffer bound for this presentation. */
				graphics.SwapBuffers();
				if(graphics.GetReportedFailureCountForPreview() != failureBaseline ||
					graphics.GetCurrentFrameBuffer() != NULL)
				{
					pFailureStage = "21-probe-offscreen-bound-present";
					pFailureDetail = "present/cache restore";
					failureResult = eHarnessResult_ProbeOffscreenPresent;
				}
				else
				{
					++gHarnessCounts.mlProbePresents;
					++gHarnessCounts.mlBindingCacheNullChecks;
				}
			}

			for(unsigned int frame = 0;
				frame < kFrameCount && pFailureStage == NULL; ++frame)
			{
				if(frame == 0)
				{
					if(graphics.GetCurrentFrameBuffer() != NULL)
					{
						pFailureStage = "21-probe-offscreen-bound-present";
						pFailureDetail = "next-phase binding cache";
						failureResult = eHarnessResult_ProbeOffscreenPresent;
						break;
					}
					++gHarnessCounts.mlBindingCacheNullChecks;
				}
				const unsigned int phase = frame % 120;
				const float pulse = phase < 60
					? static_cast<float>(phase) / 60.0f
					: static_cast<float>(120 - phase) / 60.0f;
				graphics.SetClearColor(hpl::cColor(0.025f + pulse * 0.035f,
					0.045f + pulse * 0.020f, 0.085f + pulse * 0.045f, 1.0f));
				graphics.ClearFrameBuffer(
					eClearFrameBufferFlag_Color |
					eClearFrameBufferFlag_Depth);
				if(graphics.GetReportedFailureCountForPreview() != failureBaseline)
				{
					pFailureStage = "25-present-240-frames";
					pFailureDetail = "display begin/clear";
					failureResult = eHarnessResult_Present;
				}

				if(pFailureStage == NULL)
				{
					for(unsigned int unit = 0; unit < 4; ++unit)
						graphics.SetTexture(unit, texture.get());
					graphics.SetCurrentFrameBuffer(frameBuffer.get());
					if(graphics.GetCurrentFrameBuffer() != frameBuffer.get() ||
						graphics.GetReportedFailureCountForPreview() !=
							failureBaseline)
					{
						pFailureStage = "22-offscreen-240-frames";
						pFailureDetail = "display-to-offscreen switch";
						failureResult = eHarnessResult_OffscreenDraw;
					}
				}

				if(graphics.GetCurrentFrameBuffer() == frameBuffer.get())
				{
					graphics.SetClearColor(hpl::cColor(
						0.12f + pulse * 0.18f, 0.04f, 0.16f, 1.0f));
					graphics.ClearFrameBuffer(
						eClearFrameBufferFlag_Color |
						eClearFrameBufferFlag_Depth);
					vertexBuffer->Draw();
					if(pFailureStage == NULL &&
						graphics.GetReportedFailureCountForPreview() !=
							failureBaseline)
						{
							pFailureStage = "22-offscreen-240-frames";
						pFailureDetail = "offscreen clear/draw";
						failureResult = eHarnessResult_OffscreenDraw;
					}
					if(pFailureStage == NULL)
						++gHarnessCounts.mlOffscreenDraws;
					graphics.SetCurrentFrameBuffer(NULL);
					if(pFailureStage == NULL &&
						(graphics.GetCurrentFrameBuffer() != NULL ||
						 graphics.GetReportedFailureCountForPreview() !=
							failureBaseline))
					{
						pFailureStage = "23-dynamic-display-sample-240-frames";
						pFailureDetail = "offscreen-to-display switch";
						failureResult = eHarnessResult_DisplaySample;
					}
				}

				if(pFailureStage == NULL &&
					graphics.GetCurrentFrameBuffer() == NULL)
				{
					for(unsigned int unit = 0; unit < 4; ++unit)
						graphics.SetTexture(unit, renderTargetTexture.get());
					if(!MutateDynamicQuad(*dynamicQuad, pulse))
					{
						pFailureStage = "23-dynamic-display-sample-240-frames";
						pFailureDetail = "CPU mutation";
						failureResult = eHarnessResult_DisplaySample;
					}
					else
					{
						dynamicQuad->Draw();
						if(graphics.GetReportedFailureCountForPreview() !=
							failureBaseline)
						{
							pFailureStage =
								"23-dynamic-display-sample-240-frames";
							pFailureDetail = "UpdateData/transient quad draw";
							failureResult = eHarnessResult_DisplaySample;
						}
						else
						{
							++gHarnessCounts.mlDisplayDraws;
						}
					}
				}

				if(pFailureStage == NULL && frame == 0)
				{
					graphics.CopyFrameBufferToTexure(copyTexture.get(),
						hpl::cVector2l(16, 16),
						hpl::cVector2l(static_cast<int>(kCopyTextureSize),
							static_cast<int>(kCopyTextureSize)),
						hpl::cVector2l(0, 0));
					if(graphics.GetReportedFailureCountForPreview() !=
						failureBaseline)
					{
						pFailureStage = "24-bounded-display-copy";
						pFailureDetail = "16,16 32x32 transfer";
						failureResult = eHarnessResult_DisplayCopy;
					}
					else
					{
						++gHarnessCounts.mlDisplayCopies;
					}
				}

				graphics.SwapBuffers();
				if(pFailureStage == NULL &&
					graphics.GetReportedFailureCountForPreview() != failureBaseline)
				{
					pFailureStage = "25-present-240-frames";
					pFailureDetail = "EndFrame/present";
					failureResult = eHarnessResult_Present;
				}
				if(pFailureStage != NULL) break;
				++gHarnessCounts.mlPresents;
				++gHarnessCounts.mlFrames;
			}
			graphics.WaitAndFinishRendering();
			if(pFailureStage == NULL &&
				(gHarnessCounts.mlOffscreenDraws != kFrameCount ||
				 gHarnessCounts.mlDisplayDraws != kFrameCount))
			{
				pFailureStage = "23-dynamic-display-sample-240-frames";
				pFailureDetail = "draw count";
				failureResult = eHarnessResult_DisplaySample;
			}
			if(pFailureStage == NULL && gHarnessCounts.mlDisplayCopies != 1)
			{
				pFailureStage = "24-bounded-display-copy";
				pFailureDetail = "copy count";
				failureResult = eHarnessResult_DisplayCopy;
			}
			if(pFailureStage == NULL &&
				(gHarnessCounts.mlPresents != kFrameCount ||
				 gHarnessCounts.mlFrames != kFrameCount))
			{
				pFailureStage = "25-present-240-frames";
				pFailureDetail = "present count";
				failureResult = eHarnessResult_Present;
			}
			if(pFailureStage == NULL &&
				(gHarnessCounts.mlMultiTargetDraws != 4 ||
				 gHarnessCounts.mlMultiTargetPresents != 1 ||
				 gHarnessCounts.mlMultiTargetScenes != 4 ||
				 gHarnessCounts.mlMultiTargetDisplayScenes != 2 ||
				 gHarnessCounts.mlMultiTargetOffscreenScenes != 2))
			{
				pFailureStage = "19-multi-offscreen-transition";
				pFailureDetail = "terminal exact count check";
				failureResult = eHarnessResult_ProbeMultiOffscreen;
			}
			if(pFailureStage == NULL &&
				(gHarnessCounts.mlOffscreenCopies != 1 ||
				 gHarnessCounts.mlProbeDraws != 1 ||
				 gHarnessCounts.mlProbePresents != 1 ||
				 gHarnessCounts.mlActiveSceneWaits != 1 ||
				 gHarnessCounts.mlBindingCacheNullChecks != 2))
			{
				pFailureStage = "21-probe-offscreen-bound-present";
				pFailureDetail = "probe count";
				failureResult = eHarnessResult_ProbeOffscreenPresent;
			}

			/* A failed probe may have left a scene open; close it before teardown. */
			if(pFailureStage != NULL)
			{
				graphics.SwapBuffers();
				graphics.WaitAndFinishRendering();
			}

			program->UnBind();
			for(unsigned int unit = 0; unit < 4; ++unit)
				graphics.SetTexture(unit, NULL);
			dynamicQuad.reset();
			vertexBuffer.reset();
			bool nativeResourcesReleased =
				pSecondNativeFrameBuffer->ReleaseNativeResources();
			secondFrameBuffer.reset();
			nativeResourcesReleased =
				pNativeFrameBuffer->ReleaseNativeResources() &&
				nativeResourcesReleased;
			frameBuffer.reset();
			nativeResourcesReleased =
				pSecondNativeDepth->ReleaseNativeResources() &&
				nativeResourcesReleased;
			secondDepthBuffer.reset();
			nativeResourcesReleased =
				pNativeDepth->ReleaseNativeResources() &&
				nativeResourcesReleased;
			depthBuffer.reset();
			copyTexture.reset();
			secondRenderTargetTexture.reset();
			renderTargetTexture.reset();
			texture.reset();
			graphics.WaitAndFinishRendering();
			hpl::cGpuProgramVitaGxm *pNativeProgram =
				dynamic_cast<hpl::cGpuProgramVitaGxm *>(program.get());
			if(pNativeProgram == NULL ||
				!pNativeProgram->DestroyNativeObjects())
				nativeResourcesReleased = false;
			program.reset();
			fragmentShader.reset();
			vertexShader.reset();

			if(pFailureStage != NULL)
			{
				return LogFailure(pFailureStage, pFailureDetail, failureResult);
			}
			if(!nativeResourcesReleased ||
				graphics.GetReportedFailureCountForPreview() != failureBaseline)
			{
				return LogFailure("26-native-teardown",
					"framebuffer/depth/program objects",
					eHarnessResult_Teardown);
			}

			LogPass("19-multi-offscreen-transition");
			LogPass("19-probe-offscreen-copy");
			LogPass("20-probe-active-scene-wait");
			LogPass("21-probe-offscreen-bound-present");
			LogPass("22-offscreen-240-frames");
			LogPass("23-dynamic-display-sample-240-frames");
			LogPass("24-bounded-display-copy");
			LogPass("25-present-240-frames");
		}

		LogPass("26-native-teardown");
		return static_cast<int>(eHarnessResult_Success);
	}
}

int main()
{
	if(!ResetResultMarker())
	{
		const int resetResult = LogFailure("00-result-marker-reset",
			"truncate/remove/verify",
			eHarnessResult_ResultMarkerReset);
		if(!FormatAndWriteResultMarker(resetResult))
		{
			printf("%s FAIL stage=00-result-marker-write "
				"detail=reset-failure-marker code=%d\n",
				kLogPrefix,
				static_cast<int>(eHarnessResult_ResultMarkerWrite));
		}
		fflush(NULL);
		sceKernelExitProcess(resetResult);
		return resetResult;
	}

	printf("%s BEGIN frames=%u shader=VitaForwardSolid mode=runtime-cg "
		"shader_cache=%u\n", kLogPrefix, kFrameCount, kShaderCacheEnabled);
	fflush(stdout);
	int result = RunHarness();
	if(!FormatAndWriteResultMarker(result))
	{
		if(result == 0)
		{
			result = LogFailure("27-result-marker-write",
				"open/write/sync/close",
				eHarnessResult_ResultMarkerWrite);
		}
		else
		{
			printf("%s FAIL stage=27-result-marker-write "
				"detail=after-harness-failure code=%d\n",
				kLogPrefix,
				static_cast<int>(eHarnessResult_ResultMarkerWrite));
			fflush(stdout);
		}
		/* One bounded retry permits a transient close/sync failure to recover. */
		(void)FormatAndWriteResultMarker(result);
	}
	printf("%s RESULT %s code=%d\n", kLogPrefix,
		result == 0 ? "PASS" : "FAIL", result);
	fflush(NULL);
	sceKernelExitProcess(result);
	return result;
}
