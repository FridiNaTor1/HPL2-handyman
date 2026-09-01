/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxVitaDevLink.h"

#if defined(HPL2_VITA) && defined(HPL2_VITA_DEVLINK)

#include "LuxVitaDevLinkMapPolicy.h"
#include "LuxVitaDevLinkViewPolicy.h"

#include "LuxBase.h"
#include "LuxDebugHandler.h"
#include "LuxInputHandler.h"
#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "LuxPerformanceOverlayPolicy.h"
#include "LuxPlayer.h"

#include "engine/Engine.h"
#include "graphics/Graphics.h"
#include "graphics/LowLevelGraphics.h"
#include "graphics/RendererVitaForward.h"
#include "impl/LowLevelGraphicsVitaGxm.h"
#include "physics/CharacterBody.h"
#include "physics/PhysicsWorld.h"
#include "resources/ConfigFile.h"
#include "scene/Camera.h"
#include "scene/Scene.h"
#include "sound/Sound.h"
#include "system/LowLevelSystem.h"

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <new>
#include <psp2/appmgr.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr/thread.h>
#include <psp2/net/net.h>
#include <psp2/power.h>
#include <psp2/sysmodule.h>
#include <string>
#include <thread>
#include <vector>
#include <zlib.h>

#ifndef HPL2_VITA_DEVLINK_HOST
#error HPL2_VITA_DEVLINK_HOST must be configured for a diagnostics build
#endif
#ifndef HPL2_VITA_DEVLINK_PORT
#define HPL2_VITA_DEVLINK_PORT 27312
#endif
#ifndef HPL2_VITA_DEVLINK_TOKEN
#error HPL2_VITA_DEVLINK_TOKEN must be configured for a diagnostics build
#endif

using namespace hpl;

namespace {

	static const char* const kProtocol = "HPL2-VITA-DEVLINK/1";
	static const char* const kTitleId = "AMNE00001";
	static const char* const kUpdaterTitleId = "AMNEDV001";
	// Cross-title replacement remains mediated by SceShell on real hardware.
	// A nonnegative AppMgr result accepts only the launch request; the user must
	// still confirm closing Amnesia before the updater can start.
	static const int kReplaceApplicationLaunchFlags = 0x60000;
#if defined(HPL2_VITA_FORWARD_SCENE_CDRAM_EXPERIMENT)
	static const char* const kHandoffBuildTag =
		"res50-framecap-lightmath-lod-cdram-both-v14";
#elif defined(HPL2_VITA_FORWARD_SCENE_COLOR_CDRAM_EXPERIMENT)
	static const char* const kHandoffBuildTag =
		"res50-framecap-lightmath-lod-cdram-color-v14";
#elif defined(HPL2_VITA_FORWARD_SCENE_DEPTH_CDRAM_EXPERIMENT)
	static const char* const kHandoffBuildTag =
		"res50-framecap-lightmath-lod-cdram-depth-v14";
#else
	static const char* const kHandoffBuildTag =
		"r50-effects-audio-v16";
#endif
	static const wchar_t* const kDiagnosticsProfileName = L"VitaDevLink";
	static const char* const kRoot = "ux0:data/Amnesia/devlink";
	static const char* const kLocalLog =
		"ux0:data/Amnesia/devlink/devlink.log";
	static const char* const kGameLog =
		"ux0:data/Amnesia/debug/hpl.log";
	static const char* const kUpdaterLog =
		"ux0:data/Amnesia/devlink/updater.log";
	static const char* const kUpdatePart =
		"ux0:data/Amnesia/devlink/update.tar.part";
	static const char* const kUpdateReady =
		"ux0:data/Amnesia/devlink/update.tar.ready";
	static const unsigned int kNetMemorySize = 512u * 1024u;
	static const unsigned long long kMaximumUpdateBytes = 64ull * 1024ull * 1024ull;
	static const unsigned int kScreenshotWidth = 480u;
	static const unsigned int kScreenshotHeight = 272u;
	static const unsigned int kScreenshotPitch = kScreenshotWidth * 3u;
	static const unsigned int kScreenshotBytes =
		kScreenshotPitch * kScreenshotHeight;
	static const unsigned int kMaximumCommandBytes = 512u;
	static const unsigned int kMaximumReceiveBufferBytes = 4096u;
	static const unsigned int kMaximumOutboundLineBytes = 6144u;
	static const unsigned int kMaximumTelemetryMapBytes = 240u;
	static const unsigned int kLogChunkBytes = 8192u;
	static const unsigned int kMaximumUpdaterLogBytes = 1024u * 1024u;
	static const unsigned int kTransferChunkBytes = 64u * 1024u;
	static const SceUInt64 kUpdateInactivityTimeoutUs = 180000000ull;
	static const SceUInt64 kLogPollIntervalUs = 1000000ull;
	// Vita user-thread priorities use lower numbers for higher priority.  These
	// bounds match VitaSDK's Vita SDL backend and the Vita OpenAL backend.  Keep
	// diagnostics below its inherited priority without changing main/audio
	// scheduling, and fail open if the running firmware rejects the request.
	static const int kVitaUserThreadHighestPriority = 64;
	static const int kVitaUserThreadLowestPriority = 191;
	static const int kDevLinkPriorityDelta = 8;

	alignas(64) static unsigned char gvNetMemory[kNetMemorySize];
	// The Vita pthread implementation gives std::thread a 32 KiB stack. Keep
	// bulk network I/O out of that stack; log and update transfers are serialized
	// by the single DevLink worker and can safely share this diagnostics buffer.
	alignas(64) static unsigned char gvTransferBuffer[kTransferChunkBytes];
	std::mutex gLocalLogMutex;

	bool WriteAllToFile(SceUID alFile, const void* apData,
		std::size_t alBytes)
	{
		const unsigned char* data =
			static_cast<const unsigned char*>(apData);
		while(alBytes != 0)
		{
			const SceSize request = static_cast<SceSize>(
				std::min<std::size_t>(alBytes, kTransferChunkBytes));
			const SceSSize written = sceIoWrite(alFile, data, request);
			if(written <= 0 || static_cast<SceSize>(written) > request)
				return false;
			data += static_cast<std::size_t>(written);
			alBytes -= static_cast<std::size_t>(written);
		}
		return true;
	}

	bool ReadAllFromFile(SceUID alFile, void* apData, std::size_t alBytes)
	{
		unsigned char* data = static_cast<unsigned char*>(apData);
		while(alBytes != 0)
		{
			const SceSize request = static_cast<SceSize>(
				std::min<std::size_t>(alBytes, kTransferChunkBytes));
			const SceSSize got = sceIoRead(alFile, data, request);
			if(got <= 0 || static_cast<SceSize>(got) > request)
				return false;
			data += static_cast<std::size_t>(got);
			alBytes -= static_cast<std::size_t>(got);
		}
		return true;
	}

	void EnsureDirectories()
	{
		(void)sceIoMkdir("ux0:data/Amnesia", 0777);
		(void)sceIoMkdir("ux0:data/Amnesia/devlink", 0777);
	}

	void LocalLog(const char* apFormat, ...)
	{
		char text[1024];
		va_list args;
		va_start(args, apFormat);
		const int length = std::vsnprintf(text, sizeof(text), apFormat, args);
		va_end(args);
		if(length <= 0) return;
		const std::size_t amount = std::min<std::size_t>(
			static_cast<std::size_t>(length), sizeof(text) - 1u);

		std::lock_guard<std::mutex> lock(gLocalLogMutex);
		EnsureDirectories();
		const SceUID file = sceIoOpen(kLocalLog,
			SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0777);
		if(file < 0) return;
		if(WriteAllToFile(file, text, amount))
			(void)sceIoSyncByFd(file, 0);
		(void)sceIoClose(file);
	}

	bool ParseHex32(const char* apText, unsigned int& alValue)
	{
		if(apText == NULL || *apText == '\0') return false;
		char* end = NULL;
		errno = 0;
		const unsigned long value = std::strtoul(apText, &end, 16);
		if(errno != 0 || end == apText || *end != '\0' ||
			value > 0xFFFFFFFFul)
			return false;
		alValue = static_cast<unsigned int>(value);
		return true;
	}

	std::string EscapeJson(const std::string& asText,
		std::size_t alMaximumBytes)
	{
		std::string escaped;
		escaped.reserve(std::min(asText.size() + 8u, alMaximumBytes));
		for(std::size_t i = 0; i < asText.size(); ++i)
		{
			const unsigned char c = static_cast<unsigned char>(asText[i]);
			const char* text = NULL;
			std::size_t length = 0;
			char plain = '?';
			switch(c)
			{
			case '\\': text = "\\\\"; length = 2u; break;
			case '"': text = "\\\""; length = 2u; break;
			case '\n': text = "\\n"; length = 2u; break;
			case '\r': text = "\\r"; length = 2u; break;
			case '\t': text = "\\t"; length = 2u; break;
			default:
				plain = c >= 0x20u && c < 0x7Fu ? static_cast<char>(c) : '?';
				text = &plain;
				length = 1u;
				break;
			}
			if(length > alMaximumBytes - escaped.size()) break;
			escaped.append(text, length);
		}
		return escaped;
	}

	bool SendAll(int alSocket, const void* apData, std::size_t alSize,
		const std::atomic<bool>& abStop)
	{
		const unsigned char* data = static_cast<const unsigned char*>(apData);
		std::size_t sent = 0;
		const SceUInt64 deadline = sceKernelGetSystemTimeWide() + 5000000ull;
		while(sent < alSize && !abStop.load(std::memory_order_relaxed))
		{
			const int result = sceNetSend(alSocket, data + sent,
				static_cast<unsigned int>(std::min<std::size_t>(
					alSize - sent, 64u * 1024u)), 0);
			if(result > 0)
			{
				sent += static_cast<std::size_t>(result);
				continue;
			}
			const int netError = sceNetErrnoLoc() != NULL ?
				*sceNetErrnoLoc() : 0;
			if(result < 0 && (netError == SCE_NET_EAGAIN ||
				netError == SCE_NET_EWOULDBLOCK) &&
				sceKernelGetSystemTimeWide() < deadline)
			{
				sceKernelDelayThread(10000);
				continue;
			}
			return false;
		}
		return sent == alSize;
	}

	bool SendLine(int alSocket, const std::string& asLine,
		const std::atomic<bool>& abStop)
	{
		return asLine.size() <= kMaximumOutboundLineBytes &&
			SendAll(alSocket, asLine.data(), asLine.size(), abStop);
	}

	bool ReadHandshakeLine(int alSocket, std::string& asLine,
		const std::atomic<bool>& abStop)
	{
		asLine.clear();
		const SceUInt64 deadline = sceKernelGetSystemTimeWide() + 5000000ull;
		while(!abStop.load(std::memory_order_relaxed) &&
			sceKernelGetSystemTimeWide() < deadline)
		{
			unsigned char c = 0;
			const int result = sceNetRecv(alSocket, &c, 1, SCE_NET_MSG_DONTWAIT);
			if(result == 1)
			{
				if(c == '\n') return !asLine.empty();
				if(c == '\r') continue;
				if(asLine.size() >= kMaximumCommandBytes) return false;
				asLine += static_cast<char>(c);
				continue;
			}
			if(result == 0) return false;
			const int netError = sceNetErrnoLoc() != NULL ?
				*sceNetErrnoLoc() : 0;
			if(result < 0 && (netError == SCE_NET_EAGAIN ||
				netError == SCE_NET_EWOULDBLOCK))
			{
				sceKernelDelayThread(10000);
				continue;
			}
			return false;
		}
		return false;
	}

	struct cCpuSample
	{
		cCpuSample() : mlWall(0), mbValid(false)
		{
			std::memset(&mInfo, 0, sizeof(mInfo));
			mInfo.size = sizeof(mInfo);
		}
		SceUInt64 mlWall;
		SceKernelSystemInfo mInfo;
		bool mbValid;
	};

	struct cWorldLogicSnapshot
	{
		unsigned int mlWorldPhysicsUs;
		unsigned int mlWorldEntitiesUs;
		unsigned int mlWorldParticlesUs;
		unsigned int mlWorldLightsUs;
		unsigned int mlWorldSoundsUs;
		unsigned int mlWorldListenerUs;
		unsigned int mlWorldActiveCount;
		unsigned int mlWorldDynamicMeshCount;
		unsigned int mlWorldParticleSystemCount;
		unsigned int mlWorldLightCount;
		unsigned int mlWorldSoundEntityCount;
		unsigned int mlLogicTicks;
		unsigned int mlLogicUpdateMicroseconds;
		unsigned int mlLogicConfiguredHz;
		unsigned int mlLogicPreUpdateMicroseconds;
		unsigned int mlLogicUpdatePhaseMicroseconds;
		unsigned int mlLogicPostUpdateMicroseconds;
		unsigned int mlLogicMaximumTickMicroseconds;
		unsigned int mlSoundUpdateCalls;
		unsigned int mlSoundHandlerMicroseconds;
		unsigned int mlSoundMusicMicroseconds;
		unsigned int mlSoundLowLevelMicroseconds;
		unsigned int mlSoundMaximumHandlerMicroseconds;
		unsigned int mlSoundMaximumMusicMicroseconds;
		unsigned int mlSoundMaximumLowLevelMicroseconds;
		unsigned int mlSoundMaximumUpdateMicroseconds;
		unsigned int mlSoundMaximumUpdateHandlerMicroseconds;
		unsigned int mlSoundMaximumUpdateMusicMicroseconds;
		unsigned int mlSoundMaximumUpdateLowLevelMicroseconds;
		unsigned int mlPacingSleepCalls;
		unsigned int mlPacingRequestedMicroseconds;
		unsigned int mlPacingActualMicroseconds;
		unsigned int mlPacingMaximumOversleepMicroseconds;
		unsigned int mlPacingIdleSleepCalls;
		unsigned int mlPacingIdleRequestedMicroseconds;
		unsigned int mlPacingIdleActualMicroseconds;
		unsigned int mlPacingIdleMaximumOversleepMicroseconds;
		unsigned int mlEngineSequence;
		unsigned int mlEngineIntervalMicroseconds;
		unsigned int mlEngineOnDrawMicroseconds;
		unsigned int mlEngineSceneRenderMicroseconds;
		unsigned int mlEnginePostRenderMicroseconds;
		unsigned int mlEngineFlushMicroseconds;
		unsigned int mlEngineSwapMicroseconds;
		unsigned int mlEnginePostSwapMicroseconds;
		unsigned int mlEnginePhaseTotalMicroseconds;
		unsigned int mlEngineLogicAccountedMicroseconds;
		unsigned int mlEnginePacingAccountedMicroseconds;
		unsigned int mlEngineKnownTotalMicroseconds;
		unsigned int mlEngineUnattributedMicroseconds;
		unsigned int mlEngineKnownExcessMicroseconds;
	};

	struct cSoundWindowSnapshot
	{
		unsigned int mlPublicationSequence;
		unsigned int mlMaximumFrameMicroseconds;
		unsigned int mlMaximumFrameCalls;
		unsigned int mlMaximumFrameHandlerMicroseconds;
		unsigned int mlMaximumFrameMusicMicroseconds;
		unsigned int mlMaximumFrameLowLevelMicroseconds;
	};

	struct cPhysicsWindowSnapshot
	{
		unsigned int mlPublicationSequence;
		unsigned int mlFrames;
		unsigned int mlUpdateMicroseconds;
		unsigned int mlNewtonMicroseconds;
		unsigned int mlCharacterMicroseconds;
		unsigned int mlBodyMicroseconds;
		unsigned int mlEngineOtherMicroseconds;
		unsigned int mlRaycastEstimateMicroseconds;
		unsigned int mlPeakUpdateMicroseconds;
		unsigned int mlPeakRaycastEstimateMicroseconds;
		unsigned int mlNewtonSteps;
		unsigned int mlCharacterUpdates;
		unsigned int mlBodyUpdates;
		unsigned int mlRaycastCalls;
		unsigned int mlRaycastOutermostCalls;
		unsigned int mlRaycastSamples;
	};

	struct cViewTelemetrySnapshot
	{
		cViewTelemetrySnapshot()
			: mbValid(false), mfFeetX(0.0f), mfFeetY(0.0f), mfFeetZ(0.0f),
			  mfCameraX(0.0f), mfCameraY(0.0f), mfCameraZ(0.0f),
			  mfYaw(0.0f), mfPitch(0.0f), mfFOV(0.0f), mfRoll(0.0f)
		{
		}

		bool mbValid;
		float mfFeetX;
		float mfFeetY;
		float mfFeetZ;
		float mfCameraX;
		float mfCameraY;
		float mfCameraZ;
		float mfYaw;
		float mfPitch;
		float mfFOV;
		float mfRoll;
	};

	unsigned long long SaturatingAddMicroseconds(unsigned long long alA,
		unsigned long long alB)
	{
		const unsigned long long maximum = ~0ull;
		return alA > maximum - alB ? maximum : alA + alB;
	}

	unsigned int SaturateMicroseconds(unsigned long long alValue)
	{
		return alValue > 0xFFFFFFFFull ? 0xFFFFFFFFu :
			static_cast<unsigned int>(alValue);
	}

	unsigned long long FrameIntervalMicroseconds(float afFrameTime)
	{
		if(!std::isfinite(afFrameTime) || afFrameTime <= 0.0f) return 0;
		const double microseconds = static_cast<double>(afFrameTime) * 1000000.0;
		if(microseconds >= 4294967295.0) return 0xFFFFFFFFull;
		return static_cast<unsigned long long>(microseconds + 0.5);
	}

	cCpuSample CaptureCpuSample()
	{
		cCpuSample sample;
		sample.mlWall = sceKernelGetSystemTimeWide();
		sample.mbValid = sceKernelGetSystemInfo(&sample.mInfo) == 0;
		return sample;
	}

} // namespace

class cLuxVitaDevLinkImpl
{
public:
	enum eScreenshotState
	{
		eScreenshotState_Idle = 0,
		eScreenshotState_Requested,
		eScreenshotState_Capturing,
		eScreenshotState_Ready,
		eScreenshotState_Failed
	};

	cLuxVitaDevLinkImpl()
		: mbStop(false), mbStarted(false), mlSocket(-1), mbConnected(false),
		  mlWorkerInheritedPriority(-1), mlWorkerRequestedPriority(-1),
		  mlWorkerCurrentPriority(-1), mlWorkerPriorityChangeResult(-1),
		  mlWorkerAffinityMask(0), mlTelemetrySendUs(0),
		  mlTelemetrySendMaximumUs(0),
		  mlScreenshotState(eScreenshotState_Idle), mlScreenshotRequestId(0),
		  mbApplyRequested(false), mbRestartRequested(false),
		  mbLoadMapRequested(false), mbPendingFreshMap(false),
		  mbSetViewRequested(false), mlNewton30HzRequest(-1),
		  mlVsyncWaitRequest(-1), mlFrameCapRequest(-1),
		  mlTranslucentRenderingRequest(-1),
		  mlGuiRenderingRequest(-1), mlDirectLightEvaluationRequest(-1),
		  mlFastLightMathRequest(-1),
		  mlSelectiveLodRequest(-1),
		  mlCompositeGammaRequest(-1), mlCompositeProbeRequest(-1),
		  mlReadyUpdateCrc(0), mfCurrentFPS(0.0f), mfCurrentFrameMs(0.0f),
		  mfAverageFPS(0.0f), mfOnePercentLowFPS(0.0f),
		  mfMaximumFrameMs(0.0f), mlGxmArenaWaitUs(0),
		  mlGxmDisplayQueueWaitUs(0), mlGxmDisplayQueueWaitAverageUs(0),
		  mlGxmDisplayQueueWaitMaximumUs(0), mlGxmDisplayQueueBlockedPermille(0),
		  mlGxmSceneCount(0), mlGxmDisplaySceneCount(0),
		  mlGxmOffscreenSceneCount(0), mfGammaCorrection(1.0f),
		  mlGxmForwardDrawCount(0), mlGxmForwardTriangleCount(0),
		  mlGxmGuiDrawCount(0), mlGxmGuiQuadCount(0),
		  mlSceneWidth(kVitaForwardSceneWidth),
		  mlSceneHeight(kVitaForwardSceneHeight),
		  mbTranslucentRenderingEnabled(true), mbGuiRenderingEnabled(true),
		  mbDirectLightEvaluationEnabled(true),
		  mbFastLightMathEnabled(false), mbFastLightMathAvailable(false),
		  mbSelectiveLodEnabled(false),
		  mbCompositeGammaEnabled(true), mbCompositeProbeEnabled(false),
		  mbCompositeActive(false), mbEffectsComposite(false),
		  mbInternalEffectsResolve(false),
		  mfRadialBlurSize(0.0f), mfInsanityWaveAlpha(0.0f),
		  mfInsanityZoomAlpha(0.0f), mfSepiaAmount(0.0f),
		  mfImageTrailAmount(0.0f), mbImageTrailActive(false),
		  mbImageTrailHistoryReady(false),
		  mbImageTrailHistoryNeedsClear(true),
		  mlGxmSuppressedGuiDrawCount(0), mlGxmSuppressedGuiQuadCount(0),
		  mlGxmLiveTextureCount(0), mlGxmLiveMeshCount(0),
		  mlRendererListSetupUs(0), mlRendererLightListUs(0),
		  mlRendererSolidUs(0), mlRendererSolidMaterialUs(0),
		  mlRendererSolidLightSelectionUs(0),
		  mlRendererSolidProgramChoiceUs(0), mlRendererSolidSetupUs(0),
		  mlRendererSolidLightUploadUs(0), mlRendererSolidDrawUs(0),
		  mlRendererSolidEmissionUs(0), mlRendererDecalUs(0),
		  mlRendererTranslucentUs(0), mlRendererPostUs(0),
		  mlRendererCompositePreFenceUs(0), mlRendererCompositeFenceUs(0),
		  mlRendererSolidObjects(0), mlRendererTranslucentObjects(0),
		  mlRendererVisibleLights(0),
		  mlRendererSuppressedTranslucentObjects(0),
		  mlRendererDirectLightObjects(0),
		  mlRendererSuppressedDirectLightObjects(0),
		  mlRendererFastLightMathObjects(0),
		  mlRendererLodDecalCandidates(0), mlRendererLodDecalFaded(0),
		  mlRendererLodDecalCulled(0), mlRendererLodParticleCandidates(0),
		  mlRendererLodParticleFaded(0), mlRendererLodParticleCulled(0),
		  mlWorldLogicSnapshotSequence(0),
		  mlWorldPhysicsUs(0),
		  mlWorldEntitiesUs(0), mlWorldParticlesUs(0), mlWorldLightsUs(0),
		  mlWorldSoundsUs(0), mlWorldListenerUs(0), mlWorldActiveCount(0),
		  mlWorldDynamicMeshCount(0), mlWorldParticleSystemCount(0),
		  mlWorldLightCount(0), mlWorldSoundEntityCount(0), mlLogicTicks(0),
		  mlLogicUpdateMicroseconds(0), mlLogicPreUpdateMicroseconds(0),
		  mlLogicUpdatePhaseMicroseconds(0),
		  mlLogicPostUpdateMicroseconds(0),
		  mlLogicMaximumTickMicroseconds(0), mlLogicConfiguredHz(0),
		  mlSoundUpdateCalls(0), mlSoundHandlerMicroseconds(0),
		  mlSoundMusicMicroseconds(0), mlSoundLowLevelMicroseconds(0),
		  mlSoundMaximumHandlerMicroseconds(0),
		  mlSoundMaximumMusicMicroseconds(0),
		  mlSoundMaximumLowLevelMicroseconds(0),
		  mlSoundMaximumUpdateMicroseconds(0),
		  mlSoundMaximumUpdateHandlerMicroseconds(0),
		  mlSoundMaximumUpdateMusicMicroseconds(0),
		  mlSoundMaximumUpdateLowLevelMicroseconds(0),
		  mlPacingSleepCalls(0), mlPacingRequestedMicroseconds(0),
		  mlPacingActualMicroseconds(0),
		  mlPacingMaximumOversleepMicroseconds(0),
		  mlPacingIdleSleepCalls(0), mlPacingIdleRequestedMicroseconds(0),
		  mlPacingIdleActualMicroseconds(0),
		  mlPacingIdleMaximumOversleepMicroseconds(0),
		  mlEngineSequence(0), mlEngineIntervalMicroseconds(0),
		  mlEngineOnDrawMicroseconds(0), mlEngineSceneRenderMicroseconds(0),
		  mlEnginePostRenderMicroseconds(0), mlEngineFlushMicroseconds(0),
		  mlEngineSwapMicroseconds(0), mlEnginePostSwapMicroseconds(0),
		  mlEnginePhaseTotalMicroseconds(0),
		  mlEngineLogicAccountedMicroseconds(0),
		  mlEnginePacingAccountedMicroseconds(0),
		  mlEngineKnownTotalMicroseconds(0),
		  mlEngineUnattributedMicroseconds(0),
		  mlEngineKnownExcessMicroseconds(0),
		  mlLogicWindowSequence(0), mlLogicWindowFrames(0),
		  mlLogicWindowTicks(0), mlLogicWindowMicroseconds(0),
		  mlLogicWindowPreUpdateMicroseconds(0),
		  mlLogicWindowUpdatePhaseMicroseconds(0),
		  mlLogicWindowPostUpdateMicroseconds(0),
		  mlLogicWindowMaximumFrameMicroseconds(0),
		  mlLogicWindowMaximumTickMicroseconds(0),
		  mlSoundWindowSnapshotSequence(0),
		  mlSoundWindowPublicationSequence(0),
		  mlSoundWindowMaximumFrameMicroseconds(0),
		  mlSoundWindowMaximumFrameCalls(0),
		  mlSoundWindowMaximumFrameHandlerMicroseconds(0),
		  mlSoundWindowMaximumFrameMusicMicroseconds(0),
		  mlSoundWindowMaximumFrameLowLevelMicroseconds(0),
		  mlPhysicsWindowSnapshotSequence(0),
		  mlPhysicsWindowPublicationSequence(0), mlPhysicsWindowFrames(0),
		  mlPhysicsWindowUpdateMicroseconds(0),
		  mlPhysicsWindowNewtonMicroseconds(0),
		  mlPhysicsWindowCharacterMicroseconds(0),
		  mlPhysicsWindowBodyMicroseconds(0),
		  mlPhysicsWindowEngineOtherMicroseconds(0),
		  mlPhysicsWindowRaycastEstimateMicroseconds(0),
		  mlPhysicsWindowPeakUpdateMicroseconds(0),
		  mlPhysicsWindowPeakRaycastEstimateMicroseconds(0),
		  mlPhysicsWindowNewtonSteps(0), mlPhysicsWindowCharacterUpdates(0),
		  mlPhysicsWindowBodyUpdates(0), mlPhysicsWindowRaycastCalls(0),
		  mlPhysicsWindowRaycastOutermostCalls(0),
		  mlPhysicsWindowRaycastSamples(0),
		  mlTelemetrySequence(0), mlQueueWaitWindowSumUs(0),
		  mlQueueWaitWindowMaximumUs(0), mlQueueWaitWindowSamples(0),
		  mlQueueWaitWindowBlockedSamples(0),
		  mlLogicWindowFrameAccumulator(0),
		  mlLogicWindowTickAccumulator(0),
		  mlLogicWindowMicrosecondsAccumulator(0),
		  mlLogicWindowPreUpdateMicrosecondsAccumulator(0),
		  mlLogicWindowUpdatePhaseMicrosecondsAccumulator(0),
		  mlLogicWindowPostUpdateMicrosecondsAccumulator(0),
		  mlLogicWindowMaximumFrameMicrosecondsAccumulator(0),
		  mlLogicWindowMaximumTickMicrosecondsAccumulator(0),
		  mlSoundWindowMaximumFrameMicrosecondsAccumulator(0),
		  mlSoundWindowMaximumFrameCallsAccumulator(0),
		  mlSoundWindowMaximumFrameHandlerMicrosecondsAccumulator(0),
		  mlSoundWindowMaximumFrameMusicMicrosecondsAccumulator(0),
		  mlSoundWindowMaximumFrameLowLevelMicrosecondsAccumulator(0),
		  mlPhysicsWindowFrameAccumulator(0),
		  mPhysicsWindowDiagnosticsAccumulator(),
		  mlPhysicsWindowPeakUpdateMicrosecondsAccumulator(0),
		  mlPhysicsWindowPeakRaycastEstimateMicrosecondsAccumulator(0),
		  mbScriptDebugOn(false), mbNewton30HzOn(false), mbFrameCapOn(true)
	{
	}

	~cLuxVitaDevLinkImpl()
	{
		Stop();
	}

	void Start()
	{
		if(mbStarted.exchange(true)) return;
		EnsureDirectories();
		mbStop.store(false, std::memory_order_relaxed);
		try
		{
			mThread = std::thread(&cLuxVitaDevLinkImpl::WorkerBody, this);
			LocalLog("[devlink] worker started for %s:%u.\n",
				HPL2_VITA_DEVLINK_HOST,
				static_cast<unsigned int>(HPL2_VITA_DEVLINK_PORT));
		}
		catch(const std::exception& error)
		{
			mbStarted.store(false, std::memory_order_relaxed);
			LocalLog("[devlink] worker start failed: %s.\n", error.what());
		}
		catch(...)
		{
			mbStarted.store(false, std::memory_order_relaxed);
			LocalLog("[devlink] worker start failed: unknown exception.\n");
		}
	}

	void Stop()
	{
		if(!mbStarted.exchange(false)) return;
		mbStop.store(true, std::memory_order_relaxed);
		const int socket = mlSocket.load(std::memory_order_acquire);
		if(socket >= 0)
		{
			(void)sceNetSocketAbort(socket, 0);
			(void)sceNetShutdown(socket, SCE_NET_SHUT_RDWR);
		}
		if(mThread.joinable() && mThread.get_id() != std::this_thread::get_id())
			mThread.join();
		mbConnected.store(false, std::memory_order_relaxed);
	}

	void PublishFrame(float afFrameTime)
	{
		unsigned long long worldPhysicsUs = 0;
		unsigned long long worldEntitiesUs = 0;
		unsigned long long worldParticlesUs = 0;
		unsigned long long worldLightsUs = 0;
		unsigned long long worldSoundsUs = 0;
		unsigned long long worldListenerUs = 0;
		unsigned int worldActiveCount = 0;
		unsigned int worldDynamicMeshCount = 0;
		unsigned int worldParticleSystemCount = 0;
		unsigned int worldLightCount = 0;
		unsigned int worldSoundEntityCount = 0;
		cVitaPhysicsUpdateDiagnostics physicsDiagnostics;
		gpBase->mpEngine->GetScene()->ConsumeVitaWorldUpdateDiagnostics(
			worldPhysicsUs, worldEntitiesUs, worldParticlesUs, worldLightsUs,
			worldSoundsUs, worldListenerUs, physicsDiagnostics, worldActiveCount,
			worldDynamicMeshCount, worldParticleSystemCount, worldLightCount,
			worldSoundEntityCount);
		mlWorldLogicSnapshotSequence.fetch_add(1u,
			std::memory_order_acq_rel);
		mlWorldPhysicsUs.store(worldPhysicsUs > 0xFFFFFFFFull ? 0xFFFFFFFFu :
			static_cast<unsigned int>(worldPhysicsUs), std::memory_order_relaxed);
		mlWorldEntitiesUs.store(worldEntitiesUs > 0xFFFFFFFFull ? 0xFFFFFFFFu :
			static_cast<unsigned int>(worldEntitiesUs), std::memory_order_relaxed);
		mlWorldParticlesUs.store(worldParticlesUs > 0xFFFFFFFFull ? 0xFFFFFFFFu :
			static_cast<unsigned int>(worldParticlesUs), std::memory_order_relaxed);
		mlWorldLightsUs.store(worldLightsUs > 0xFFFFFFFFull ? 0xFFFFFFFFu :
			static_cast<unsigned int>(worldLightsUs), std::memory_order_relaxed);
		mlWorldSoundsUs.store(worldSoundsUs > 0xFFFFFFFFull ? 0xFFFFFFFFu :
			static_cast<unsigned int>(worldSoundsUs), std::memory_order_relaxed);
		mlWorldListenerUs.store(worldListenerUs > 0xFFFFFFFFull ? 0xFFFFFFFFu :
			static_cast<unsigned int>(worldListenerUs), std::memory_order_relaxed);
		mlWorldActiveCount.store(worldActiveCount, std::memory_order_relaxed);
		mlWorldDynamicMeshCount.store(worldDynamicMeshCount,
			std::memory_order_relaxed);
		mlWorldParticleSystemCount.store(worldParticleSystemCount,
			std::memory_order_relaxed);
		mlWorldLightCount.store(worldLightCount, std::memory_order_relaxed);
		mlWorldSoundEntityCount.store(worldSoundEntityCount,
			std::memory_order_relaxed);

		unsigned int logicTicks = 0;
		unsigned long long logicUpdateMicroseconds = 0;
		unsigned long long logicPreUpdateMicroseconds = 0;
		unsigned long long logicUpdatePhaseMicroseconds = 0;
		unsigned long long logicPostUpdateMicroseconds = 0;
		unsigned long long logicMaximumTickMicroseconds = 0;
		gpBase->mpEngine->ConsumeVitaLogicUpdateDiagnostics(logicTicks,
			logicUpdateMicroseconds, logicPreUpdateMicroseconds,
			logicUpdatePhaseMicroseconds, logicPostUpdateMicroseconds,
			logicMaximumTickMicroseconds);
		mlLogicTicks.store(logicTicks, std::memory_order_relaxed);
		mlLogicUpdateMicroseconds.store(
			logicUpdateMicroseconds > 0xFFFFFFFFull
				? 0xFFFFFFFFu
				: static_cast<unsigned int>(logicUpdateMicroseconds),
			std::memory_order_relaxed);
		mlLogicPreUpdateMicroseconds.store(
			logicPreUpdateMicroseconds > 0xFFFFFFFFull
				? 0xFFFFFFFFu
				: static_cast<unsigned int>(logicPreUpdateMicroseconds),
			std::memory_order_relaxed);
		mlLogicUpdatePhaseMicroseconds.store(
			logicUpdatePhaseMicroseconds > 0xFFFFFFFFull
				? 0xFFFFFFFFu
				: static_cast<unsigned int>(logicUpdatePhaseMicroseconds),
			std::memory_order_relaxed);
		mlLogicPostUpdateMicroseconds.store(
			logicPostUpdateMicroseconds > 0xFFFFFFFFull
				? 0xFFFFFFFFu
				: static_cast<unsigned int>(logicPostUpdateMicroseconds),
			std::memory_order_relaxed);
		mlLogicMaximumTickMicroseconds.store(
			logicMaximumTickMicroseconds > 0xFFFFFFFFull
				? 0xFFFFFFFFu
				: static_cast<unsigned int>(logicMaximumTickMicroseconds),
			std::memory_order_relaxed);
		mlLogicConfiguredHz.store(static_cast<unsigned int>(
			std::max(gpBase->mpEngine->GetUpdatesPerSec(), 0)),
			std::memory_order_relaxed);

		unsigned int soundUpdateCalls = 0;
		unsigned long long soundHandlerMicroseconds = 0;
		unsigned long long soundMusicMicroseconds = 0;
		unsigned long long soundLowLevelMicroseconds = 0;
		unsigned long long soundMaximumHandlerMicroseconds = 0;
		unsigned long long soundMaximumMusicMicroseconds = 0;
		unsigned long long soundMaximumLowLevelMicroseconds = 0;
		unsigned long long soundMaximumUpdateMicroseconds = 0;
		unsigned long long soundMaximumUpdateHandlerMicroseconds = 0;
		unsigned long long soundMaximumUpdateMusicMicroseconds = 0;
		unsigned long long soundMaximumUpdateLowLevelMicroseconds = 0;
		cSound* sound = gpBase->mpEngine->GetSound();
		if(sound != NULL)
		{
			sound->ConsumeVitaUpdateDiagnostics(soundUpdateCalls,
				soundHandlerMicroseconds, soundMusicMicroseconds,
				soundLowLevelMicroseconds, soundMaximumHandlerMicroseconds,
				soundMaximumMusicMicroseconds,
				soundMaximumLowLevelMicroseconds,
				soundMaximumUpdateMicroseconds,
				soundMaximumUpdateHandlerMicroseconds,
				soundMaximumUpdateMusicMicroseconds,
				soundMaximumUpdateLowLevelMicroseconds);
		}
		mlSoundUpdateCalls.store(soundUpdateCalls, std::memory_order_relaxed);
		mlSoundHandlerMicroseconds.store(
			SaturateMicroseconds(soundHandlerMicroseconds),
			std::memory_order_relaxed);
		mlSoundMusicMicroseconds.store(
			SaturateMicroseconds(soundMusicMicroseconds),
			std::memory_order_relaxed);
		mlSoundLowLevelMicroseconds.store(
			SaturateMicroseconds(soundLowLevelMicroseconds),
			std::memory_order_relaxed);
		mlSoundMaximumHandlerMicroseconds.store(
			SaturateMicroseconds(soundMaximumHandlerMicroseconds),
			std::memory_order_relaxed);
		mlSoundMaximumMusicMicroseconds.store(
			SaturateMicroseconds(soundMaximumMusicMicroseconds),
			std::memory_order_relaxed);
		mlSoundMaximumLowLevelMicroseconds.store(
			SaturateMicroseconds(soundMaximumLowLevelMicroseconds),
			std::memory_order_relaxed);
		mlSoundMaximumUpdateMicroseconds.store(
			SaturateMicroseconds(soundMaximumUpdateMicroseconds),
			std::memory_order_relaxed);
		mlSoundMaximumUpdateHandlerMicroseconds.store(
			SaturateMicroseconds(soundMaximumUpdateHandlerMicroseconds),
			std::memory_order_relaxed);
		mlSoundMaximumUpdateMusicMicroseconds.store(
			SaturateMicroseconds(soundMaximumUpdateMusicMicroseconds),
			std::memory_order_relaxed);
		mlSoundMaximumUpdateLowLevelMicroseconds.store(
			SaturateMicroseconds(soundMaximumUpdateLowLevelMicroseconds),
			std::memory_order_relaxed);
		unsigned int pacingSleepCalls = 0;
		unsigned long long pacingRequestedMicroseconds = 0;
		unsigned long long pacingActualMicroseconds = 0;
		unsigned long long pacingMaximumOversleepMicroseconds = 0;
		unsigned int pacingIdleSleepCalls = 0;
		unsigned long long pacingIdleRequestedMicroseconds = 0;
		unsigned long long pacingIdleActualMicroseconds = 0;
		unsigned long long pacingIdleMaximumOversleepMicroseconds = 0;
		gpBase->mpEngine->ConsumeVitaFramePacingDiagnostics(pacingSleepCalls,
			pacingRequestedMicroseconds, pacingActualMicroseconds,
			pacingMaximumOversleepMicroseconds, pacingIdleSleepCalls,
			pacingIdleRequestedMicroseconds, pacingIdleActualMicroseconds,
			pacingIdleMaximumOversleepMicroseconds);
		mlPacingSleepCalls.store(pacingSleepCalls, std::memory_order_relaxed);
		mlPacingRequestedMicroseconds.store(
			pacingRequestedMicroseconds > 0xFFFFFFFFull ? 0xFFFFFFFFu :
			static_cast<unsigned int>(pacingRequestedMicroseconds),
			std::memory_order_relaxed);
		mlPacingActualMicroseconds.store(
			pacingActualMicroseconds > 0xFFFFFFFFull ? 0xFFFFFFFFu :
			static_cast<unsigned int>(pacingActualMicroseconds),
			std::memory_order_relaxed);
		mlPacingMaximumOversleepMicroseconds.store(
			pacingMaximumOversleepMicroseconds > 0xFFFFFFFFull ? 0xFFFFFFFFu :
			static_cast<unsigned int>(pacingMaximumOversleepMicroseconds),
			std::memory_order_relaxed);
		mlPacingIdleSleepCalls.store(pacingIdleSleepCalls,
			std::memory_order_relaxed);
		mlPacingIdleRequestedMicroseconds.store(
			pacingIdleRequestedMicroseconds > 0xFFFFFFFFull ? 0xFFFFFFFFu :
			static_cast<unsigned int>(pacingIdleRequestedMicroseconds),
			std::memory_order_relaxed);
		mlPacingIdleActualMicroseconds.store(
			pacingIdleActualMicroseconds > 0xFFFFFFFFull ? 0xFFFFFFFFu :
			static_cast<unsigned int>(pacingIdleActualMicroseconds),
			std::memory_order_relaxed);
		mlPacingIdleMaximumOversleepMicroseconds.store(
			pacingIdleMaximumOversleepMicroseconds > 0xFFFFFFFFull ? 0xFFFFFFFFu :
			static_cast<unsigned int>(pacingIdleMaximumOversleepMicroseconds),
			std::memory_order_relaxed);

		unsigned int engineSequence = 0;
		unsigned long long engineOnDrawMicroseconds = 0;
		unsigned long long engineSceneRenderMicroseconds = 0;
		unsigned long long enginePostRenderMicroseconds = 0;
		unsigned long long engineFlushMicroseconds = 0;
		unsigned long long engineSwapMicroseconds = 0;
		unsigned long long enginePostSwapMicroseconds = 0;
		gpBase->mpEngine->ConsumeVitaEngineFrameDiagnostics(engineSequence,
			engineOnDrawMicroseconds, engineSceneRenderMicroseconds,
			enginePostRenderMicroseconds, engineFlushMicroseconds,
			engineSwapMicroseconds, enginePostSwapMicroseconds);
		unsigned long long enginePhaseTotalMicroseconds = 0;
		enginePhaseTotalMicroseconds = SaturatingAddMicroseconds(
			enginePhaseTotalMicroseconds, engineOnDrawMicroseconds);
		enginePhaseTotalMicroseconds = SaturatingAddMicroseconds(
			enginePhaseTotalMicroseconds, engineSceneRenderMicroseconds);
		enginePhaseTotalMicroseconds = SaturatingAddMicroseconds(
			enginePhaseTotalMicroseconds, enginePostRenderMicroseconds);
		enginePhaseTotalMicroseconds = SaturatingAddMicroseconds(
			enginePhaseTotalMicroseconds, engineFlushMicroseconds);
		enginePhaseTotalMicroseconds = SaturatingAddMicroseconds(
			enginePhaseTotalMicroseconds, engineSwapMicroseconds);
		enginePhaseTotalMicroseconds = SaturatingAddMicroseconds(
			enginePhaseTotalMicroseconds, enginePostSwapMicroseconds);
		// These are the only additional non-overlapping main-thread intervals.
		// Renderer/world timings are nested in scene-render or logic, and GXM
		// queue waits are nested in swap, so subtracting them again would make
		// the residual falsely small.
		unsigned long long engineKnownTotalMicroseconds =
			SaturatingAddMicroseconds(enginePhaseTotalMicroseconds,
				logicUpdateMicroseconds);
		engineKnownTotalMicroseconds = SaturatingAddMicroseconds(
			engineKnownTotalMicroseconds, pacingActualMicroseconds);
		const unsigned long long engineIntervalMicroseconds =
			FrameIntervalMicroseconds(afFrameTime);
		const unsigned long long engineUnattributedMicroseconds =
			engineIntervalMicroseconds > engineKnownTotalMicroseconds
			? engineIntervalMicroseconds - engineKnownTotalMicroseconds : 0ull;
		const unsigned long long engineKnownExcessMicroseconds =
			engineKnownTotalMicroseconds > engineIntervalMicroseconds
			? engineKnownTotalMicroseconds - engineIntervalMicroseconds : 0ull;
		mlEngineSequence.store(engineSequence, std::memory_order_relaxed);
		mlEngineIntervalMicroseconds.store(
			SaturateMicroseconds(engineIntervalMicroseconds),
			std::memory_order_relaxed);
		mlEngineOnDrawMicroseconds.store(
			SaturateMicroseconds(engineOnDrawMicroseconds),
			std::memory_order_relaxed);
		mlEngineSceneRenderMicroseconds.store(
			SaturateMicroseconds(engineSceneRenderMicroseconds),
			std::memory_order_relaxed);
		mlEnginePostRenderMicroseconds.store(
			SaturateMicroseconds(enginePostRenderMicroseconds),
			std::memory_order_relaxed);
		mlEngineFlushMicroseconds.store(
			SaturateMicroseconds(engineFlushMicroseconds),
			std::memory_order_relaxed);
		mlEngineSwapMicroseconds.store(
			SaturateMicroseconds(engineSwapMicroseconds),
			std::memory_order_relaxed);
		mlEnginePostSwapMicroseconds.store(
			SaturateMicroseconds(enginePostSwapMicroseconds),
			std::memory_order_relaxed);
		mlEnginePhaseTotalMicroseconds.store(
			SaturateMicroseconds(enginePhaseTotalMicroseconds),
			std::memory_order_relaxed);
		mlEngineLogicAccountedMicroseconds.store(
			SaturateMicroseconds(logicUpdateMicroseconds),
			std::memory_order_relaxed);
		mlEnginePacingAccountedMicroseconds.store(
			SaturateMicroseconds(pacingActualMicroseconds),
			std::memory_order_relaxed);
		mlEngineKnownTotalMicroseconds.store(
			SaturateMicroseconds(engineKnownTotalMicroseconds),
			std::memory_order_relaxed);
		mlEngineUnattributedMicroseconds.store(
			SaturateMicroseconds(engineUnattributedMicroseconds),
			std::memory_order_relaxed);
		mlEngineKnownExcessMicroseconds.store(
			SaturateMicroseconds(engineKnownExcessMicroseconds),
			std::memory_order_relaxed);
		mlWorldLogicSnapshotSequence.fetch_add(1u,
			std::memory_order_release);

		const bool validWindowSample = std::isfinite(afFrameTime) &&
			afFrameTime >= 0.000001f && afFrameTime <= 0.250f;
		if(std::isfinite(afFrameTime) && afFrameTime > 0.250f)
		{
			mlLogicWindowFrameAccumulator = 0;
			mlLogicWindowTickAccumulator = 0;
			mlLogicWindowMicrosecondsAccumulator = 0;
			mlLogicWindowPreUpdateMicrosecondsAccumulator = 0;
			mlLogicWindowUpdatePhaseMicrosecondsAccumulator = 0;
			mlLogicWindowPostUpdateMicrosecondsAccumulator = 0;
			mlLogicWindowMaximumFrameMicrosecondsAccumulator = 0;
			mlLogicWindowMaximumTickMicrosecondsAccumulator = 0;
			ResetSoundWindowAccumulators();
			ResetPhysicsWindowAccumulators();
		}
		else if(validWindowSample)
		{
			++mlLogicWindowFrameAccumulator;
			mlLogicWindowTickAccumulator += logicTicks;
			mlLogicWindowMicrosecondsAccumulator += logicUpdateMicroseconds;
			mlLogicWindowPreUpdateMicrosecondsAccumulator +=
				logicPreUpdateMicroseconds;
			mlLogicWindowUpdatePhaseMicrosecondsAccumulator +=
				logicUpdatePhaseMicroseconds;
			mlLogicWindowPostUpdateMicrosecondsAccumulator +=
				logicPostUpdateMicroseconds;
			if(logicUpdateMicroseconds >
				mlLogicWindowMaximumFrameMicrosecondsAccumulator)
			{
				mlLogicWindowMaximumFrameMicrosecondsAccumulator =
					logicUpdateMicroseconds;
			}
			if(logicMaximumTickMicroseconds >
				mlLogicWindowMaximumTickMicrosecondsAccumulator)
			{
				mlLogicWindowMaximumTickMicrosecondsAccumulator =
					logicMaximumTickMicroseconds;
			}
			AddSoundWindowFrame(soundUpdateCalls, soundHandlerMicroseconds,
				soundMusicMicroseconds, soundLowLevelMicroseconds);
			AddPhysicsWindowFrame(physicsDiagnostics);
		}

		const bool publishMetrics = mPerformancePolicy.AddFrame(afFrameTime);
		cLowLevelGraphicsVitaGxm* graphics =
			dynamic_cast<cLowLevelGraphicsVitaGxm*>(
				gpBase->mpEngine->GetGraphics()->GetLowLevel());
		if(graphics != NULL)
		{
			const unsigned int queueWaitUs =
				graphics->GetLastDisplayQueueWaitUsForPreview();
			mlQueueWaitWindowSumUs += queueWaitUs;
			if(queueWaitUs > mlQueueWaitWindowMaximumUs)
				mlQueueWaitWindowMaximumUs = queueWaitUs;
			++mlQueueWaitWindowSamples;
			if(queueWaitUs >= 1000u)
				++mlQueueWaitWindowBlockedSamples;
		}
		if(!publishMetrics) return;
		PublishSoundWindowSnapshot();
		PublishPhysicsWindowSnapshot();
		const cLuxPerformanceOverlayMetrics& metrics =
			mPerformancePolicy.GetMetrics();
		mfCurrentFPS.store(metrics.mfCurrentFPS, std::memory_order_relaxed);
		mfCurrentFrameMs.store(metrics.mfCurrentFrameMs,
			std::memory_order_relaxed);
		mfAverageFPS.store(metrics.mfAverageFPS, std::memory_order_relaxed);
		mfOnePercentLowFPS.store(metrics.mfOnePercentLowFPS,
			std::memory_order_relaxed);
		mfMaximumFrameMs.store(metrics.mfMaximumFrameMs,
			std::memory_order_relaxed);
		mlLogicWindowFrames.store(mlLogicWindowFrameAccumulator,
			std::memory_order_relaxed);
		mlLogicWindowTicks.store(mlLogicWindowTickAccumulator,
			std::memory_order_relaxed);
		mlLogicWindowMicroseconds.store(static_cast<unsigned int>(std::min(
			mlLogicWindowMicrosecondsAccumulator, 0xFFFFFFFFull)),
			std::memory_order_relaxed);
		mlLogicWindowPreUpdateMicroseconds.store(
			static_cast<unsigned int>(std::min(
				mlLogicWindowPreUpdateMicrosecondsAccumulator, 0xFFFFFFFFull)),
			std::memory_order_relaxed);
		mlLogicWindowUpdatePhaseMicroseconds.store(
			static_cast<unsigned int>(std::min(
				mlLogicWindowUpdatePhaseMicrosecondsAccumulator, 0xFFFFFFFFull)),
			std::memory_order_relaxed);
		mlLogicWindowPostUpdateMicroseconds.store(
			static_cast<unsigned int>(std::min(
				mlLogicWindowPostUpdateMicrosecondsAccumulator, 0xFFFFFFFFull)),
			std::memory_order_relaxed);
		mlLogicWindowMaximumFrameMicroseconds.store(
			static_cast<unsigned int>(std::min(
				mlLogicWindowMaximumFrameMicrosecondsAccumulator, 0xFFFFFFFFull)),
			std::memory_order_relaxed);
		mlLogicWindowMaximumTickMicroseconds.store(
			static_cast<unsigned int>(std::min(
				mlLogicWindowMaximumTickMicrosecondsAccumulator, 0xFFFFFFFFull)),
			std::memory_order_relaxed);
		mlLogicWindowSequence.fetch_add(1u, std::memory_order_relaxed);
		if(graphics != NULL)
		{
			mlGxmArenaWaitUs.store(
				graphics->GetLastDynamicVertexWaitUsForPreview(),
				std::memory_order_relaxed);
			mlGxmDisplayQueueWaitUs.store(
				graphics->GetLastDisplayQueueWaitUsForPreview(),
				std::memory_order_relaxed);
			if(mlQueueWaitWindowSamples != 0)
			{
				mlGxmDisplayQueueWaitAverageUs.store(
					static_cast<unsigned int>(mlQueueWaitWindowSumUs /
						mlQueueWaitWindowSamples), std::memory_order_relaxed);
				mlGxmDisplayQueueBlockedPermille.store(
					(mlQueueWaitWindowBlockedSamples * 1000u) /
						mlQueueWaitWindowSamples, std::memory_order_relaxed);
			}
			mlGxmDisplayQueueWaitMaximumUs.store(mlQueueWaitWindowMaximumUs,
				std::memory_order_relaxed);
			mlGxmSceneCount.store(graphics->GetLastSceneCountForPreview(),
				std::memory_order_relaxed);
			mlGxmDisplaySceneCount.store(
				graphics->GetLastDisplaySceneCountForPreview(),
				std::memory_order_relaxed);
			mlGxmOffscreenSceneCount.store(
				graphics->GetLastOffscreenSceneCountForPreview(),
				std::memory_order_relaxed);
			mfGammaCorrection.store(graphics->GetGammaCorrection(),
				std::memory_order_relaxed);
			mlGxmForwardDrawCount.store(
				graphics->GetLastForwardDrawCountForPreview(),
				std::memory_order_relaxed);
			mlGxmForwardTriangleCount.store(
				graphics->GetLastForwardTriangleCountForPreview(),
				std::memory_order_relaxed);
			mlGxmGuiDrawCount.store(
				graphics->GetLastGuiDrawCountForPreview(),
				std::memory_order_relaxed);
			mlGxmGuiQuadCount.store(
				graphics->GetLastGuiQuadCountForPreview(),
				std::memory_order_relaxed);
			mbGuiRenderingEnabled.store(
				graphics->GetGuiRenderingEnabledForDiagnostics(),
				std::memory_order_relaxed);
			mlGxmSuppressedGuiDrawCount.store(
				graphics->GetLastSuppressedGuiDrawCountForDiagnostics(),
				std::memory_order_relaxed);
			mlGxmSuppressedGuiQuadCount.store(
				graphics->GetLastSuppressedGuiQuadCountForDiagnostics(),
				std::memory_order_relaxed);
			mlGxmLiveTextureCount.store(
				graphics->GetLiveTextureCountForPreview(),
				std::memory_order_relaxed);
			mlGxmLiveMeshCount.store(graphics->GetLiveMeshCountForPreview(),
				std::memory_order_relaxed);
		}
		cRendererVitaForward* renderer = dynamic_cast<cRendererVitaForward*>(
			gpBase->mpEngine->GetGraphics()->GetRenderer(eRenderer_Main));
		if(renderer != NULL)
		{
			mlRendererListSetupUs.store(
				renderer->GetLastRenderListSetupUsForPreview(),
				std::memory_order_relaxed);
			mlRendererLightListUs.store(
				renderer->GetLastLightListBuildUsForPreview(),
				std::memory_order_relaxed);
			mlRendererSolidUs.store(renderer->GetLastSolidPassUsForPreview(),
				std::memory_order_relaxed);
			mlRendererSolidMaterialUs.store(
				renderer->GetLastSolidMaterialUsForPreview(),
				std::memory_order_relaxed);
			mlRendererSolidLightSelectionUs.store(
				renderer->GetLastSolidLightSelectionUsForPreview(),
				std::memory_order_relaxed);
			mlRendererSolidProgramChoiceUs.store(
				renderer->GetLastSolidProgramChoiceUsForPreview(),
				std::memory_order_relaxed);
			mlRendererSolidSetupUs.store(
				renderer->GetLastSolidSetupUsForPreview(),
				std::memory_order_relaxed);
			mlRendererSolidLightUploadUs.store(
				renderer->GetLastSolidLightUploadUsForPreview(),
				std::memory_order_relaxed);
			mlRendererSolidDrawUs.store(
				renderer->GetLastSolidDrawUsForPreview(),
				std::memory_order_relaxed);
			mlRendererSolidEmissionUs.store(
				renderer->GetLastSolidEmissionUsForPreview(),
				std::memory_order_relaxed);
			mlRendererDecalUs.store(renderer->GetLastDecalPassUsForPreview(),
				std::memory_order_relaxed);
			mlRendererTranslucentUs.store(
				renderer->GetLastTranslucentPassUsForPreview(),
				std::memory_order_relaxed);
			mlRendererPostUs.store(renderer->GetLastPostProcessUsForPreview(),
				std::memory_order_relaxed);
			mlRendererSolidObjects.store(
				renderer->GetLastSolidObjectCountForPreview(),
				std::memory_order_relaxed);
			mlRendererTranslucentObjects.store(
				renderer->GetLastTranslucentObjectCountForPreview(),
				std::memory_order_relaxed);
			mlRendererVisibleLights.store(
				renderer->GetLastVisibleLightCountForPreview(),
				std::memory_order_relaxed);
			mlSceneWidth.store(renderer->GetSceneWidthForDiagnostics(),
				std::memory_order_relaxed);
			mlSceneHeight.store(renderer->GetSceneHeightForDiagnostics(),
				std::memory_order_relaxed);
			mbTranslucentRenderingEnabled.store(
				renderer->GetTranslucentRenderingEnabledForDiagnostics(),
				std::memory_order_relaxed);
			mbDirectLightEvaluationEnabled.store(
				renderer->GetDirectLightEvaluationEnabledForDiagnostics(),
				std::memory_order_relaxed);
			mbFastLightMathEnabled.store(
				renderer->GetFastLightMathEnabledForDiagnostics(),
				std::memory_order_relaxed);
			mbFastLightMathAvailable.store(
				renderer->GetFastLightMathAvailableForDiagnostics(),
				std::memory_order_relaxed);
			mbSelectiveLodEnabled.store(
				renderer->GetSelectiveLodEnabledForDiagnostics(),
				std::memory_order_relaxed);
			mbCompositeGammaEnabled.store(
				renderer->GetCompositeGammaEnabledForDiagnostics(),
				std::memory_order_relaxed);
			mbCompositeProbeEnabled.store(
				renderer->GetCompositeProbeEnabledForDiagnostics(),
				std::memory_order_relaxed);
			mbCompositeActive.store(
				renderer->GetLastCompositeActiveForDiagnostics(),
				std::memory_order_relaxed);
			mbEffectsComposite.store(
				renderer->GetLastEffectsCompositeForDiagnostics(),
				std::memory_order_relaxed);
			mbInternalEffectsResolve.store(
				renderer->GetLastInternalEffectsResolveForDiagnostics(),
				std::memory_order_relaxed);
			mfRadialBlurSize.store(renderer->GetRadialBlurSizeForDiagnostics(),
				std::memory_order_relaxed);
			mfInsanityWaveAlpha.store(
				renderer->GetInsanityWaveAlphaForDiagnostics(),
				std::memory_order_relaxed);
			mfInsanityZoomAlpha.store(
				renderer->GetInsanityZoomAlphaForDiagnostics(),
				std::memory_order_relaxed);
			mfSepiaAmount.store(renderer->GetSepiaAmountForDiagnostics(),
				std::memory_order_relaxed);
			mfImageTrailAmount.store(renderer->GetImageTrailAmountForDiagnostics(),
				std::memory_order_relaxed);
			mbImageTrailActive.store(renderer->GetImageTrailActiveForDiagnostics(),
				std::memory_order_relaxed);
			mbImageTrailHistoryReady.store(
				renderer->GetImageTrailHistoryReadyForDiagnostics(),
				std::memory_order_relaxed);
			mbImageTrailHistoryNeedsClear.store(
				renderer->GetImageTrailHistoryNeedsClearForDiagnostics(),
				std::memory_order_relaxed);
			mlRendererCompositePreFenceUs.store(
				renderer->GetLastCompositePreFenceUsForDiagnostics(),
				std::memory_order_relaxed);
			mlRendererCompositeFenceUs.store(
				renderer->GetLastCompositeFenceUsForDiagnostics(),
				std::memory_order_relaxed);
			mlRendererSuppressedTranslucentObjects.store(
				renderer->
					GetLastSuppressedTranslucentObjectCountForDiagnostics(),
				std::memory_order_relaxed);
			mlRendererDirectLightObjects.store(
				renderer->GetLastDirectLightObjectCountForDiagnostics(),
				std::memory_order_relaxed);
			mlRendererSuppressedDirectLightObjects.store(
				renderer->GetLastSuppressedDirectLightObjectCountForDiagnostics(),
				std::memory_order_relaxed);
			mlRendererFastLightMathObjects.store(
				renderer->GetLastFastLightMathObjectCountForDiagnostics(),
				std::memory_order_relaxed);
			mlRendererLodDecalCandidates.store(
				renderer->GetLastSelectiveLodDecalCandidateCountForDiagnostics(),
				std::memory_order_relaxed);
			mlRendererLodDecalFaded.store(
				renderer->GetLastSelectiveLodDecalFadedCountForDiagnostics(),
				std::memory_order_relaxed);
			mlRendererLodDecalCulled.store(
				renderer->GetLastSelectiveLodDecalCulledCountForDiagnostics(),
				std::memory_order_relaxed);
			mlRendererLodParticleCandidates.store(
				renderer->GetLastSelectiveLodParticleCandidateCountForDiagnostics(),
				std::memory_order_relaxed);
			mlRendererLodParticleFaded.store(
				renderer->GetLastSelectiveLodParticleFadedCountForDiagnostics(),
				std::memory_order_relaxed);
			mlRendererLodParticleCulled.store(
				renderer->GetLastSelectiveLodParticleCulledCountForDiagnostics(),
				std::memory_order_relaxed);
		}
		mlQueueWaitWindowSumUs = 0;
		mlQueueWaitWindowMaximumUs = 0;
		mlQueueWaitWindowSamples = 0;
		mlQueueWaitWindowBlockedSamples = 0;
		mlLogicWindowFrameAccumulator = 0;
		mlLogicWindowTickAccumulator = 0;
		mlLogicWindowMicrosecondsAccumulator = 0;
		mlLogicWindowPreUpdateMicrosecondsAccumulator = 0;
		mlLogicWindowUpdatePhaseMicrosecondsAccumulator = 0;
		mlLogicWindowPostUpdateMicrosecondsAccumulator = 0;
		mlLogicWindowMaximumFrameMicrosecondsAccumulator = 0;
		mlLogicWindowMaximumTickMicrosecondsAccumulator = 0;
		ResetSoundWindowAccumulators();
		ResetPhysicsWindowAccumulators();
	}

	void PublishRuntimeState(const std::string& asName,
		const cViewTelemetrySnapshot& aView, bool abScriptDebugOn,
		bool abNewton30HzOn, bool abFrameCapOn)
	{
		std::lock_guard<std::mutex> lock(mStateMutex);
		msMapName = asName;
		mViewTelemetry = aView;
		mbScriptDebugOn = abScriptDebugOn;
		mbNewton30HzOn = abNewton30HzOn;
		mbFrameCapOn = abFrameCapOn;
	}

	void ServiceMainThreadCommands()
	{
		const int frameCapRequest = mlFrameCapRequest.exchange(-1,
			std::memory_order_acq_rel);
		if(frameCapRequest >= 0)
		{
			if(gpBase == NULL || gpBase->mpEngine == NULL)
			{
				LocalLog("[devlink] 30 FPS frame-cap request rejected: "
					"engine is unavailable.\n");
			}
			else
			{
				const bool enable = frameCapRequest != 0;
				gpBase->mpEngine->SetMaxRenderFPS(enable ? 30 : 0);
				LocalLog("[devlink] 30 FPS render-start frame cap=%s; "
					"fixed-rate logic remains 60 Hz.\n",
					enable ? "on" : "off");
			}
		}

		const int vsyncWaitRequest = mlVsyncWaitRequest.exchange(-1,
			std::memory_order_acq_rel);
		if(vsyncWaitRequest >= 0)
		{
			const bool enable = vsyncWaitRequest != 0;
			if(gpBase == NULL || gpBase->mpEngine == NULL ||
				gpBase->mpEngine->GetGraphics() == NULL ||
				gpBase->mpEngine->GetGraphics()->GetLowLevel() == NULL)
			{
				LocalLog("[devlink] display callback VBlank request rejected: "
					"graphics is unavailable.\n");
			}
			else
			{
				gpBase->mpEngine->GetGraphics()->GetLowLevel()->
					SetVsyncActive(enable, false);
				LocalLog("[devlink] display callback VBlank wait=%s; "
					"NEXTFRAME presentation and the independent frame-cap state "
					"are unchanged.\n",
					enable ? "on" : "off");
			}
		}

		const int translucentRenderingRequest =
			mlTranslucentRenderingRequest.exchange(-1,
				std::memory_order_acq_rel);
		const int directLightEvaluationRequest =
			mlDirectLightEvaluationRequest.exchange(-1,
				std::memory_order_acq_rel);
		const int fastLightMathRequest = mlFastLightMathRequest.exchange(-1,
			std::memory_order_acq_rel);
		const int selectiveLodRequest = mlSelectiveLodRequest.exchange(-1,
			std::memory_order_acq_rel);
		const int compositeGammaRequest = mlCompositeGammaRequest.exchange(-1,
			std::memory_order_acq_rel);
		const int compositeProbeRequest = mlCompositeProbeRequest.exchange(-1,
			std::memory_order_acq_rel);
		if(translucentRenderingRequest >= 0 ||
			directLightEvaluationRequest >= 0 || fastLightMathRequest >= 0 ||
			selectiveLodRequest >= 0 || compositeGammaRequest >= 0 ||
			compositeProbeRequest >= 0)
		{
			cRendererVitaForward* renderer = gpBase != NULL &&
				gpBase->mpEngine != NULL &&
				gpBase->mpEngine->GetGraphics() != NULL
					? dynamic_cast<cRendererVitaForward*>(
						gpBase->mpEngine->GetGraphics()->GetRenderer(
							eRenderer_Main)) : NULL;
			if(renderer == NULL)
			{
				LocalLog("[devlink] renderer A/B request rejected: Vita forward "
					"renderer is unavailable.\n");
			}
			else
			{
				if(translucentRenderingRequest >= 0)
				{
					const bool enable = translucentRenderingRequest != 0;
					renderer->SetTranslucentRenderingEnabledForDiagnostics(
						enable);
					LocalLog("[devlink] translucent rendering=%s.\n",
						enable ? "on" : "off");
				}
				if(directLightEvaluationRequest >= 0)
				{
					const bool enable = directLightEvaluationRequest != 0;
					renderer->SetDirectLightEvaluationEnabledForDiagnostics(
						enable);
					LocalLog("[devlink] direct-light evaluation=%s.\n",
						enable ? "on" : "off");
				}
				if(fastLightMathRequest >= 0)
				{
					const bool enable = fastLightMathRequest != 0;
					if(renderer->SetFastLightMathEnabledForDiagnostics(enable))
						LocalLog("[devlink] fast direct-light math=%s.\n",
							enable ? "on" : "off");
					else
						LocalLog("[devlink] fast direct-light math request "
							"rejected: diagnostic shader is unavailable.\n");
				}
				if(selectiveLodRequest >= 0)
				{
					const bool enable = selectiveLodRequest != 0;
					renderer->SetSelectiveLodEnabledForDiagnostics(enable);
					LocalLog("[devlink] selective decal/particle LOD=%s.\n",
						enable ? "on" : "off");
				}
				if(compositeGammaRequest >= 0)
				{
					const bool enable = compositeGammaRequest != 0;
					renderer->SetCompositeGammaEnabledForDiagnostics(enable);
					LocalLog("[devlink] final composite gamma=%s.\n",
						enable ? "on" : "off");
				}
				if(compositeProbeRequest >= 0)
				{
					const bool enable = compositeProbeRequest != 0;
					renderer->SetCompositeProbeEnabledForDiagnostics(enable);
					LocalLog("[devlink] final composite synchronization probe=%s.\n",
						enable ? "on" : "off");
				}
			}
		}

		const int guiRenderingRequest = mlGuiRenderingRequest.exchange(-1,
			std::memory_order_acq_rel);
		if(guiRenderingRequest >= 0)
		{
			cLowLevelGraphicsVitaGxm* graphics = gpBase != NULL &&
				gpBase->mpEngine != NULL &&
				gpBase->mpEngine->GetGraphics() != NULL
					? dynamic_cast<cLowLevelGraphicsVitaGxm*>(
						gpBase->mpEngine->GetGraphics()->GetLowLevel()) : NULL;
			if(graphics == NULL)
			{
				LocalLog("[devlink] GUI rendering A/B request rejected: native "
					"GXM graphics is unavailable.\n");
			}
			else
			{
				const bool enable = guiRenderingRequest != 0;
				graphics->SetGuiRenderingEnabledForDiagnostics(enable);
				LocalLog("[devlink] GUI rendering=%s.\n",
					enable ? "on" : "off");
			}
		}

		const int newton30HzRequest = mlNewton30HzRequest.exchange(-1,
			std::memory_order_acq_rel);
		if(newton30HzRequest >= 0)
		{
			cLuxMap* map = gpBase->mpMapHandler != NULL
				? gpBase->mpMapHandler->GetCurrentMap() : NULL;
			iPhysicsWorld* physicsWorld = map != NULL
				? map->GetPhysicsWorld() : NULL;
			if(physicsWorld == NULL)
			{
				LocalLog("[devlink] Newton cadence request rejected: no active "
					"physics world.\n");
			}
			else
			{
				const bool enable = newton30HzRequest != 0;
				physicsWorld->SetVitaNewton30HzDiagnosticsEnabled(enable);
				LocalLog("[devlink] Newton cadence switched to %s; gameplay/input/"
					"camera remain 60 Hz.\n", enable ? "30 Hz" : "60 Hz");
			}
		}

		if(mbLoadMapRequested.exchange(false, std::memory_order_acq_rel))
		{
			std::string mapPath;
			bool freshMap = false;
			{
				std::lock_guard<std::mutex> lock(mCommandMutex);
				mapPath.swap(msPendingMapPath);
				freshMap = mbPendingFreshMap;
				mbPendingFreshMap = false;
			}
			if(!mapPath.empty())
			{
				LocalLog("[devlink] main-thread loadmap '%s'.\n",
					mapPath.c_str());

				// StartGame consults the active user configuration even when a
				// concrete map is supplied (for the start position and other
				// per-profile state).  A diagnostics command can arrive while the
				// profile picker is open, where mpUserConfig is intentionally null.
				// Keep automation independent of the player's profiles and never
				// enter StartGame with that partially initialized state.
				const tWString diagnosticsProfile(kDiagnosticsProfileName);
				if(freshMap || gpBase->mpUserConfig == NULL)
				{
					// Fresh performance runs always use the fixed diagnostics profile.
					// Switching profiles saves, but never removes or overwrites, the
					// player's saves.  It also keeps autosaves produced by automation
					// out of the player's active profile.
					(void)gpBase->CreateProfile(diagnosticsProfile);
					gpBase->SetProfile(diagnosticsProfile);
					if(!gpBase->InitUserConfig())
					{
						LocalLog("[devlink] loadmap rejected: could not initialize "
							"the diagnostics profile.\n");
						return;
					}
					if(freshMap)
					{
						// The diagnostics profile is persistent so its logs and
						// autosaves remain isolated, but a stale debug-menu choice
						// must not change campaign startup scripts between runs.
						gpBase->mpUserConfig->SetBool(
							"Debug", "ScriptDebugOn", false);
						if(gpBase->mpDebugHandler != NULL)
							gpBase->mpDebugHandler
								->SetVitaDevLinkScriptDebugOn(false);
					}
				}

				// LOADMAP addresses campaign resources.  Do not let a previously
				// selected custom story redirect the global script or save path.
				if(gpBase->mpCustomStory != NULL)
					gpBase->SetCustomStory(NULL);
				// Hard mode is owned by cLuxBase rather than an updateable module, so
				// StartGame's reset broadcast does not clear it. Keep fresh runs on the
				// normal campaign rules regardless of what was active beforehand.
				if(freshMap) gpBase->mbHardMode = false;

				const std::size_t separator = mapPath.find_last_of('/');
				std::string mapFolder = separator == std::string::npos
					? std::string()
					: mapPath.substr(0, separator + 1u);
				const std::string mapFile = separator == std::string::npos
					? mapPath
					: mapPath.substr(separator + 1u);
				gpBase->mpInputHandler->ChangeState(eLuxInputState_Game);
				gpBase->mpEngine->GetUpdater()->SetContainer("Default");
				if(freshMap && mapFolder.empty())
					mapFolder = gpBase->msStartMapFolder;
				const std::string startPosition = freshMap
					? (gpBase->msStartMapPos.empty()
						? std::string("PlayerStartArea_1")
						: gpBase->msStartMapPos)
					: std::string();
				LocalLog("[devlink] loadmap mode=%s profile='%s' folder='%s' "
					"start='%s'.\n", freshMap ? "fresh" : "normal",
					cString::To8Char(gpBase->msProfileName).c_str(),
					mapFolder.c_str(), startPosition.c_str());
				gpBase->StartGame(mapFile, mapFolder, startPosition);
			}
		}

		cLuxVitaDevLinkViewRequest viewRequest;
		bool setViewRequested = false;
		{
			std::lock_guard<std::mutex> lock(mCommandMutex);
			setViewRequested = mbSetViewRequested.load(std::memory_order_relaxed);
			if(setViewRequested)
			{
				viewRequest = mPendingView;
				mbSetViewRequested.store(false, std::memory_order_release);
			}
		}
		if(setViewRequested)
		{
			cLuxMap* map = gpBase->mpMapHandler != NULL
				? gpBase->mpMapHandler->GetCurrentMap() : NULL;
			iCharacterBody* body = gpBase->mpPlayer != NULL
				? gpBase->mpPlayer->GetCharacterBody() : NULL;
			cCamera* camera = gpBase->mpPlayer != NULL
				? gpBase->mpPlayer->GetCamera() : NULL;
			if(map == NULL || body == NULL || camera == NULL)
			{
				LocalLog("[devlink] setview rejected on main thread: no active "
					"gameplay view.\n");
			}
			else
			{
				// A replay pose must not inherit movement or a one-frame force from
				// whatever the player was doing before the command arrived.  Besides
				// making samples comparable, this prevents a teleported character from
				// immediately drifting away from the requested feet position.
				body->StopMovement();
				body->SetForce(cVector3f(0.0f));
				body->SetFeetPosition(cVector3f(viewRequest.mfFeetX,
					viewRequest.mfFeetY, viewRequest.mfFeetZ));
				body->SetYaw(viewRequest.mfYaw);
				camera->SetYaw(viewRequest.mfYaw);
				camera->SetPitch(viewRequest.mfPitch);
				if(viewRequest.mbHasRollAndFOV)
				{
					gpBase->mpPlayer->SetVitaDevLinkViewProjection(
						viewRequest.mfRoll, viewRequest.mfFOV);
				}
				body->Update(0.001f);
				LocalLog("[devlink] setview applied in '%s': feet=(%.6f,%.6f,"
					"%.6f) yaw=%.6f pitch=%.6f%s.\n", map->GetName().c_str(),
					viewRequest.mfFeetX, viewRequest.mfFeetY,
					viewRequest.mfFeetZ, viewRequest.mfYaw,
					viewRequest.mfPitch,
					viewRequest.mbHasRollAndFOV ? " with roll/FOV" : "");
			}
		}

		if(mbRestartRequested.exchange(false, std::memory_order_acq_rel))
		{
			LocalLog("[devlink] restarting current app0 eboot.\n");
			// Do not leave the diagnostics worker alive across a same-title
			// LoadExec.  Apart from closing the socket deterministically, this
			// guarantees that no worker-owned I/O is still in flight while the
			// replacement process initializes its C runtime and asset loaders.
			Stop();
			const int result = sceAppMgrLoadExec(
				"app0:/eboot.bin", NULL, NULL);
			LocalLog("[devlink] sceAppMgrLoadExec returned 0x%08X.\n",
				static_cast<unsigned int>(result));
			Start();
		}

		if(mbApplyRequested.exchange(false, std::memory_order_acq_rel))
		{
			SceIoStat info;
			std::memset(&info, 0, sizeof(info));
			if(sceIoGetstat(kUpdateReady, &info) < 0 ||
				!SCE_S_ISREG(info.st_mode))
			{
				LocalLog("[devlink] apply rejected: no staged update.\n");
				return;
			}
			LocalLog("[devlink] requesting confirmation-gated handoff to %s.\n",
				kUpdaterTitleId);
			// Close the diagnostics worker and its socket before AppMgr replaces
			// this process. If every launch attempt fails, restore DevLink so the
			// PC can inspect the failure and retry without relaunching the game.
			Stop();
			int result = -1;
			for(unsigned int attempt = 0; attempt != 16u; ++attempt)
			{
				result = sceAppMgrLaunchAppByName(
					kReplaceApplicationLaunchFlags, kUpdaterTitleId, "");
				if(result >= 0) break;
				const unsigned int error = static_cast<unsigned int>(result);
				if(error != static_cast<unsigned int>(SCE_APPMGR_ERROR_BUSY) &&
					error != static_cast<unsigned int>(SCE_APPMGR_ERROR_STATE))
					break;
				if(attempt + 1u != 16u)
					sceKernelDelayThread(100 * 1000);
			}
			if(result >= 0)
				sceKernelExitProcess(0);
			LocalLog("[devlink] updater launch failed: 0x%08X.\n",
				static_cast<unsigned int>(result));
			Start();
		}
	}

	void ServiceScreenshot()
	{
		int expected = eScreenshotState_Requested;
		if(!mlScreenshotState.compare_exchange_strong(expected,
			eScreenshotState_Capturing, std::memory_order_acq_rel))
			return;

		std::vector<unsigned char> pixels;
		try
		{
			pixels.resize(kScreenshotBytes);
		}
		catch(...)
		{
			LocalLog("[devlink] screenshot allocation failed.\n");
			expected = eScreenshotState_Capturing;
			(void)mlScreenshotState.compare_exchange_strong(expected,
				eScreenshotState_Failed, std::memory_order_acq_rel);
			return;
		}
		cLowLevelGraphicsVitaGxm* graphics =
			dynamic_cast<cLowLevelGraphicsVitaGxm*>(
				gpBase->mpEngine->GetGraphics()->GetLowLevel());
		if(graphics == NULL ||
			!graphics->CopyPresentedFrameBufferToHalfRgb8(
				&pixels[0], kScreenshotPitch))
		{
			LocalLog("[devlink] screenshot readback failed.\n");
			expected = eScreenshotState_Capturing;
			(void)mlScreenshotState.compare_exchange_strong(expected,
				eScreenshotState_Failed, std::memory_order_acq_rel);
			return;
		}
		{
			std::lock_guard<std::mutex> lock(mScreenshotMutex);
			mvScreenshot.swap(pixels);
		}
		expected = eScreenshotState_Capturing;
		if(!mlScreenshotState.compare_exchange_strong(expected,
			eScreenshotState_Ready, std::memory_order_acq_rel))
		{
			std::lock_guard<std::mutex> lock(mScreenshotMutex);
			mvScreenshot.clear();
		}
	}

private:
	void ResetSoundWindowAccumulators()
	{
		mlSoundWindowMaximumFrameMicrosecondsAccumulator = 0;
		mlSoundWindowMaximumFrameCallsAccumulator = 0;
		mlSoundWindowMaximumFrameHandlerMicrosecondsAccumulator = 0;
		mlSoundWindowMaximumFrameMusicMicrosecondsAccumulator = 0;
		mlSoundWindowMaximumFrameLowLevelMicrosecondsAccumulator = 0;
	}

	void AddSoundWindowFrame(unsigned int alCalls,
		unsigned long long alHandlerMicroseconds,
		unsigned long long alMusicMicroseconds,
		unsigned long long alLowLevelMicroseconds)
	{
		unsigned long long frameMicroseconds = SaturatingAddMicroseconds(
			alHandlerMicroseconds, alMusicMicroseconds);
		frameMicroseconds = SaturatingAddMicroseconds(frameMicroseconds,
			alLowLevelMicroseconds);
		if(frameMicroseconds >
			mlSoundWindowMaximumFrameMicrosecondsAccumulator)
		{
			mlSoundWindowMaximumFrameMicrosecondsAccumulator = frameMicroseconds;
			mlSoundWindowMaximumFrameCallsAccumulator = alCalls;
			mlSoundWindowMaximumFrameHandlerMicrosecondsAccumulator =
				alHandlerMicroseconds;
			mlSoundWindowMaximumFrameMusicMicrosecondsAccumulator =
				alMusicMicroseconds;
			mlSoundWindowMaximumFrameLowLevelMicrosecondsAccumulator =
				alLowLevelMicroseconds;
		}
	}

	void PublishSoundWindowSnapshot()
	{
		mlSoundWindowSnapshotSequence.fetch_add(1u,
			std::memory_order_acq_rel);
		mlSoundWindowPublicationSequence.fetch_add(1u,
			std::memory_order_relaxed);
		mlSoundWindowMaximumFrameMicroseconds.store(SaturateMicroseconds(
			mlSoundWindowMaximumFrameMicrosecondsAccumulator),
			std::memory_order_relaxed);
		mlSoundWindowMaximumFrameCalls.store(
			mlSoundWindowMaximumFrameCallsAccumulator,
			std::memory_order_relaxed);
		mlSoundWindowMaximumFrameHandlerMicroseconds.store(
			SaturateMicroseconds(
				mlSoundWindowMaximumFrameHandlerMicrosecondsAccumulator),
			std::memory_order_relaxed);
		mlSoundWindowMaximumFrameMusicMicroseconds.store(
			SaturateMicroseconds(
				mlSoundWindowMaximumFrameMusicMicrosecondsAccumulator),
			std::memory_order_relaxed);
		mlSoundWindowMaximumFrameLowLevelMicroseconds.store(
			SaturateMicroseconds(
				mlSoundWindowMaximumFrameLowLevelMicrosecondsAccumulator),
			std::memory_order_relaxed);
		mlSoundWindowSnapshotSequence.fetch_add(1u,
			std::memory_order_release);
	}

	void ResetPhysicsWindowAccumulators()
	{
		mlPhysicsWindowFrameAccumulator = 0;
		mPhysicsWindowDiagnosticsAccumulator.Reset();
		mlPhysicsWindowPeakUpdateMicrosecondsAccumulator = 0;
		mlPhysicsWindowPeakRaycastEstimateMicrosecondsAccumulator = 0;
	}

	void AddPhysicsWindowFrame(
		const cVitaPhysicsUpdateDiagnostics& aDiagnostics)
	{
		mlPhysicsWindowFrameAccumulator =
			cVitaPhysicsUpdateDiagnostics::SaturatingAdd32(
				mlPhysicsWindowFrameAccumulator, 1u);
		mPhysicsWindowDiagnosticsAccumulator.Accumulate(aDiagnostics);
		if(aDiagnostics.mlUpdateMicroseconds >
			mlPhysicsWindowPeakUpdateMicrosecondsAccumulator)
		{
			mlPhysicsWindowPeakUpdateMicrosecondsAccumulator =
				aDiagnostics.mlUpdateMicroseconds;
		}
		const uint64_t raycastEstimate =
			aDiagnostics.GetEstimatedRaycastMicroseconds();
		if(raycastEstimate >
			mlPhysicsWindowPeakRaycastEstimateMicrosecondsAccumulator)
		{
			mlPhysicsWindowPeakRaycastEstimateMicrosecondsAccumulator =
				raycastEstimate;
		}
	}

	void PublishPhysicsWindowSnapshot()
	{
		mlPhysicsWindowSnapshotSequence.fetch_add(1u,
			std::memory_order_acq_rel);
		mlPhysicsWindowPublicationSequence.fetch_add(1u,
			std::memory_order_relaxed);
		mlPhysicsWindowFrames.store(mlPhysicsWindowFrameAccumulator,
			std::memory_order_relaxed);
		mlPhysicsWindowUpdateMicroseconds.store(SaturateMicroseconds(
			mPhysicsWindowDiagnosticsAccumulator.mlUpdateMicroseconds),
			std::memory_order_relaxed);
		mlPhysicsWindowNewtonMicroseconds.store(SaturateMicroseconds(
			mPhysicsWindowDiagnosticsAccumulator.mlNewtonMicroseconds),
			std::memory_order_relaxed);
		mlPhysicsWindowCharacterMicroseconds.store(SaturateMicroseconds(
			mPhysicsWindowDiagnosticsAccumulator.mlCharacterMicroseconds),
			std::memory_order_relaxed);
		mlPhysicsWindowBodyMicroseconds.store(SaturateMicroseconds(
			mPhysicsWindowDiagnosticsAccumulator.mlBodyMicroseconds),
			std::memory_order_relaxed);
		mlPhysicsWindowEngineOtherMicroseconds.store(SaturateMicroseconds(
			mPhysicsWindowDiagnosticsAccumulator.GetEngineOtherMicroseconds()),
			std::memory_order_relaxed);
		mlPhysicsWindowRaycastEstimateMicroseconds.store(SaturateMicroseconds(
			mPhysicsWindowDiagnosticsAccumulator.
				GetEstimatedRaycastMicroseconds()), std::memory_order_relaxed);
		mlPhysicsWindowPeakUpdateMicroseconds.store(SaturateMicroseconds(
			mlPhysicsWindowPeakUpdateMicrosecondsAccumulator),
			std::memory_order_relaxed);
		mlPhysicsWindowPeakRaycastEstimateMicroseconds.store(
			SaturateMicroseconds(
				mlPhysicsWindowPeakRaycastEstimateMicrosecondsAccumulator),
			std::memory_order_relaxed);
		mlPhysicsWindowNewtonSteps.store(
			mPhysicsWindowDiagnosticsAccumulator.mlNewtonSteps,
			std::memory_order_relaxed);
		mlPhysicsWindowCharacterUpdates.store(
			mPhysicsWindowDiagnosticsAccumulator.mlCharacterUpdates,
			std::memory_order_relaxed);
		mlPhysicsWindowBodyUpdates.store(
			mPhysicsWindowDiagnosticsAccumulator.mlBodyUpdates,
			std::memory_order_relaxed);
		mlPhysicsWindowRaycastCalls.store(
			mPhysicsWindowDiagnosticsAccumulator.mlRaycastCalls,
			std::memory_order_relaxed);
		mlPhysicsWindowRaycastOutermostCalls.store(
			mPhysicsWindowDiagnosticsAccumulator.mlRaycastOutermostCalls,
			std::memory_order_relaxed);
		mlPhysicsWindowRaycastSamples.store(
			mPhysicsWindowDiagnosticsAccumulator.mlRaycastSampledCalls,
			std::memory_order_relaxed);
		mlPhysicsWindowSnapshotSequence.fetch_add(1u,
			std::memory_order_release);
	}

	bool Connect(int& alSocket)
	{
		alSocket = sceNetSocket("hpl2_devlink", SCE_NET_AF_INET,
			SCE_NET_SOCK_STREAM, SCE_NET_IPPROTO_TCP);
		if(alSocket < 0) return false;
		mlSocket.store(alSocket, std::memory_order_release);

		const int timeoutMicros = 200000;
		(void)sceNetSetsockopt(alSocket, SCE_NET_SOL_SOCKET,
			SCE_NET_SO_RCVTIMEO, &timeoutMicros, sizeof(timeoutMicros));
		(void)sceNetSetsockopt(alSocket, SCE_NET_SOL_SOCKET,
			SCE_NET_SO_SNDTIMEO, &timeoutMicros, sizeof(timeoutMicros));

		SceNetSockaddrIn address;
		std::memset(&address, 0, sizeof(address));
		address.sin_len = sizeof(address);
		address.sin_family = SCE_NET_AF_INET;
		address.sin_port = sceNetHtons(HPL2_VITA_DEVLINK_PORT);
		if(sceNetInetPton(SCE_NET_AF_INET, HPL2_VITA_DEVLINK_HOST,
			&address.sin_addr) != 1 ||
			sceNetConnect(alSocket,
				reinterpret_cast<const SceNetSockaddr*>(&address),
				sizeof(address)) < 0)
			return false;

		// The compile stamp lets the host prove that an updater cycle actually
		// installed the newly transmitted eboot rather than reconnecting an older
		// resident build.
		char hello[192];
		std::snprintf(hello, sizeof(hello), "HELLO %s %s %s %s %s\n",
			kProtocol, kTitleId, __DATE__, __TIME__, kHandoffBuildTag);
		if(!SendLine(alSocket, hello, mbStop)) return false;
		std::string welcome;
		if(!ReadHandshakeLine(alSocket, welcome, mbStop)) return false;
		const std::string expected = std::string("WELCOME ") + kProtocol +
			" " + HPL2_VITA_DEVLINK_TOKEN;
		return welcome == expected;
	}

	void CloseSocket(int& alSocket)
	{
		if(alSocket >= 0)
		{
			(void)sceNetShutdown(alSocket, SCE_NET_SHUT_RDWR);
			(void)sceNetSocketClose(alSocket);
		}
		alSocket = -1;
		mlSocket.store(-1, std::memory_order_release);
		mbConnected.store(false, std::memory_order_relaxed);
		mlScreenshotState.store(eScreenshotState_Idle,
			std::memory_order_release);
		{
			std::lock_guard<std::mutex> lock(mScreenshotMutex);
			mvScreenshot.clear();
		}
	}

	bool SendTelemetry(int alSocket, cCpuSample& aPreviousCpu)
	{
		const cCpuSample cpu = CaptureCpuSample();
		unsigned int busy[4] = {0, 0, 0, 0};
		unsigned int switches[4] = {0, 0, 0, 0};
		bool cpuValid = false;
		if(aPreviousCpu.mbValid && cpu.mbValid &&
			cpu.mlWall > aPreviousCpu.mlWall)
		{
			const SceUInt64 wall = cpu.mlWall - aPreviousCpu.mlWall;
			for(unsigned int core = 0; core < 4; ++core)
			{
				const SceUInt64 before =
					aPreviousCpu.mInfo.cpuInfo[core].idleClock;
				const SceUInt64 after = cpu.mInfo.cpuInfo[core].idleClock;
				const SceUInt64 idle = after >= before ? after - before : wall;
				const SceUInt64 active = idle < wall ? wall - idle : 0;
				busy[core] = static_cast<unsigned int>(
					(active * 100u + wall / 2u) / wall);
				switches[core] =
					cpu.mInfo.cpuInfo[core].threadSwitchCount -
					aPreviousCpu.mInfo.cpuInfo[core].threadSwitchCount;
			}
			cpuValid = true;
		}
		aPreviousCpu = cpu;

		std::string mapName;
		cViewTelemetrySnapshot view;
		bool scriptDebugOn = false;
		bool newton30HzOn = false;
		bool frameCapOn = true;
		{
			std::lock_guard<std::mutex> lock(mStateMutex);
			mapName = msMapName;
			view = mViewTelemetry;
			scriptDebugOn = mbScriptDebugOn;
			newton30HzOn = mbNewton30HzOn;
			frameCapOn = mbFrameCapOn;
		}
		const std::string escapedMapName = EscapeJson(mapName,
			kMaximumTelemetryMapBytes);
		const unsigned int sequence =
			mlTelemetrySequence.fetch_add(1, std::memory_order_relaxed) + 1u;
		cWorldLogicSnapshot worldLogic;
		unsigned int worldLogicSequence = 0;
		do
		{
			worldLogicSequence = mlWorldLogicSnapshotSequence.load(
				std::memory_order_acquire);
			if((worldLogicSequence & 1u) != 0u) continue;
			worldLogic.mlWorldPhysicsUs = mlWorldPhysicsUs.load(
				std::memory_order_relaxed);
			worldLogic.mlWorldEntitiesUs = mlWorldEntitiesUs.load(
				std::memory_order_relaxed);
			worldLogic.mlWorldParticlesUs = mlWorldParticlesUs.load(
				std::memory_order_relaxed);
			worldLogic.mlWorldLightsUs = mlWorldLightsUs.load(
				std::memory_order_relaxed);
			worldLogic.mlWorldSoundsUs = mlWorldSoundsUs.load(
				std::memory_order_relaxed);
			worldLogic.mlWorldListenerUs = mlWorldListenerUs.load(
				std::memory_order_relaxed);
			worldLogic.mlWorldActiveCount = mlWorldActiveCount.load(
				std::memory_order_relaxed);
			worldLogic.mlWorldDynamicMeshCount = mlWorldDynamicMeshCount.load(
				std::memory_order_relaxed);
			worldLogic.mlWorldParticleSystemCount =
				mlWorldParticleSystemCount.load(std::memory_order_relaxed);
			worldLogic.mlWorldLightCount = mlWorldLightCount.load(
				std::memory_order_relaxed);
			worldLogic.mlWorldSoundEntityCount = mlWorldSoundEntityCount.load(
				std::memory_order_relaxed);
			worldLogic.mlLogicTicks = mlLogicTicks.load(
				std::memory_order_relaxed);
			worldLogic.mlLogicUpdateMicroseconds =
				mlLogicUpdateMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlLogicConfiguredHz = mlLogicConfiguredHz.load(
				std::memory_order_relaxed);
			worldLogic.mlLogicPreUpdateMicroseconds =
				mlLogicPreUpdateMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlLogicUpdatePhaseMicroseconds =
				mlLogicUpdatePhaseMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlLogicPostUpdateMicroseconds =
				mlLogicPostUpdateMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlLogicMaximumTickMicroseconds =
				mlLogicMaximumTickMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlSoundUpdateCalls = mlSoundUpdateCalls.load(
				std::memory_order_relaxed);
			worldLogic.mlSoundHandlerMicroseconds =
				mlSoundHandlerMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlSoundMusicMicroseconds =
				mlSoundMusicMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlSoundLowLevelMicroseconds =
				mlSoundLowLevelMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlSoundMaximumHandlerMicroseconds =
				mlSoundMaximumHandlerMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlSoundMaximumMusicMicroseconds =
				mlSoundMaximumMusicMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlSoundMaximumLowLevelMicroseconds =
				mlSoundMaximumLowLevelMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlSoundMaximumUpdateMicroseconds =
				mlSoundMaximumUpdateMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlSoundMaximumUpdateHandlerMicroseconds =
				mlSoundMaximumUpdateHandlerMicroseconds.load(
					std::memory_order_relaxed);
			worldLogic.mlSoundMaximumUpdateMusicMicroseconds =
				mlSoundMaximumUpdateMusicMicroseconds.load(
					std::memory_order_relaxed);
			worldLogic.mlSoundMaximumUpdateLowLevelMicroseconds =
				mlSoundMaximumUpdateLowLevelMicroseconds.load(
					std::memory_order_relaxed);
			worldLogic.mlPacingSleepCalls = mlPacingSleepCalls.load(
				std::memory_order_relaxed);
			worldLogic.mlPacingRequestedMicroseconds =
				mlPacingRequestedMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlPacingActualMicroseconds =
				mlPacingActualMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlPacingMaximumOversleepMicroseconds =
				mlPacingMaximumOversleepMicroseconds.load(
					std::memory_order_relaxed);
			worldLogic.mlPacingIdleSleepCalls = mlPacingIdleSleepCalls.load(
				std::memory_order_relaxed);
			worldLogic.mlPacingIdleRequestedMicroseconds =
				mlPacingIdleRequestedMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlPacingIdleActualMicroseconds =
				mlPacingIdleActualMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlPacingIdleMaximumOversleepMicroseconds =
				mlPacingIdleMaximumOversleepMicroseconds.load(
					std::memory_order_relaxed);
			worldLogic.mlEngineSequence = mlEngineSequence.load(
				std::memory_order_relaxed);
			worldLogic.mlEngineIntervalMicroseconds =
				mlEngineIntervalMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlEngineOnDrawMicroseconds =
				mlEngineOnDrawMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlEngineSceneRenderMicroseconds =
				mlEngineSceneRenderMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlEnginePostRenderMicroseconds =
				mlEnginePostRenderMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlEngineFlushMicroseconds =
				mlEngineFlushMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlEngineSwapMicroseconds = mlEngineSwapMicroseconds.load(
				std::memory_order_relaxed);
			worldLogic.mlEnginePostSwapMicroseconds =
				mlEnginePostSwapMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlEnginePhaseTotalMicroseconds =
				mlEnginePhaseTotalMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlEngineLogicAccountedMicroseconds =
				mlEngineLogicAccountedMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlEnginePacingAccountedMicroseconds =
				mlEnginePacingAccountedMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlEngineKnownTotalMicroseconds =
				mlEngineKnownTotalMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlEngineUnattributedMicroseconds =
				mlEngineUnattributedMicroseconds.load(std::memory_order_relaxed);
			worldLogic.mlEngineKnownExcessMicroseconds =
				mlEngineKnownExcessMicroseconds.load(std::memory_order_relaxed);
		}
		while((worldLogicSequence & 1u) != 0u ||
			worldLogicSequence != mlWorldLogicSnapshotSequence.load(
				std::memory_order_acquire));
		cSoundWindowSnapshot soundWindow;
		unsigned int soundWindowSequence = 0;
		do
		{
			soundWindowSequence = mlSoundWindowSnapshotSequence.load(
				std::memory_order_acquire);
			if((soundWindowSequence & 1u) != 0u) continue;
			soundWindow.mlPublicationSequence =
				mlSoundWindowPublicationSequence.load(std::memory_order_relaxed);
			soundWindow.mlMaximumFrameMicroseconds =
				mlSoundWindowMaximumFrameMicroseconds.load(
					std::memory_order_relaxed);
			soundWindow.mlMaximumFrameCalls =
				mlSoundWindowMaximumFrameCalls.load(std::memory_order_relaxed);
			soundWindow.mlMaximumFrameHandlerMicroseconds =
				mlSoundWindowMaximumFrameHandlerMicroseconds.load(
					std::memory_order_relaxed);
			soundWindow.mlMaximumFrameMusicMicroseconds =
				mlSoundWindowMaximumFrameMusicMicroseconds.load(
					std::memory_order_relaxed);
			soundWindow.mlMaximumFrameLowLevelMicroseconds =
				mlSoundWindowMaximumFrameLowLevelMicroseconds.load(
					std::memory_order_relaxed);
		}
		while((soundWindowSequence & 1u) != 0u ||
			soundWindowSequence != mlSoundWindowSnapshotSequence.load(
				std::memory_order_acquire));
		cPhysicsWindowSnapshot physicsWindow;
		unsigned int physicsWindowSequence = 0;
		do
		{
			physicsWindowSequence = mlPhysicsWindowSnapshotSequence.load(
				std::memory_order_acquire);
			if((physicsWindowSequence & 1u) != 0u) continue;
			physicsWindow.mlPublicationSequence =
				mlPhysicsWindowPublicationSequence.load(
					std::memory_order_relaxed);
			physicsWindow.mlFrames = mlPhysicsWindowFrames.load(
				std::memory_order_relaxed);
			physicsWindow.mlUpdateMicroseconds =
				mlPhysicsWindowUpdateMicroseconds.load(
					std::memory_order_relaxed);
			physicsWindow.mlNewtonMicroseconds =
				mlPhysicsWindowNewtonMicroseconds.load(
					std::memory_order_relaxed);
			physicsWindow.mlCharacterMicroseconds =
				mlPhysicsWindowCharacterMicroseconds.load(
					std::memory_order_relaxed);
			physicsWindow.mlBodyMicroseconds =
				mlPhysicsWindowBodyMicroseconds.load(
					std::memory_order_relaxed);
			physicsWindow.mlEngineOtherMicroseconds =
				mlPhysicsWindowEngineOtherMicroseconds.load(
					std::memory_order_relaxed);
			physicsWindow.mlRaycastEstimateMicroseconds =
				mlPhysicsWindowRaycastEstimateMicroseconds.load(
					std::memory_order_relaxed);
			physicsWindow.mlPeakUpdateMicroseconds =
				mlPhysicsWindowPeakUpdateMicroseconds.load(
					std::memory_order_relaxed);
			physicsWindow.mlPeakRaycastEstimateMicroseconds =
				mlPhysicsWindowPeakRaycastEstimateMicroseconds.load(
					std::memory_order_relaxed);
			physicsWindow.mlNewtonSteps = mlPhysicsWindowNewtonSteps.load(
				std::memory_order_relaxed);
			physicsWindow.mlCharacterUpdates =
				mlPhysicsWindowCharacterUpdates.load(
					std::memory_order_relaxed);
			physicsWindow.mlBodyUpdates = mlPhysicsWindowBodyUpdates.load(
				std::memory_order_relaxed);
			physicsWindow.mlRaycastCalls = mlPhysicsWindowRaycastCalls.load(
				std::memory_order_relaxed);
			physicsWindow.mlRaycastOutermostCalls =
				mlPhysicsWindowRaycastOutermostCalls.load(
					std::memory_order_relaxed);
			physicsWindow.mlRaycastSamples =
				mlPhysicsWindowRaycastSamples.load(
					std::memory_order_relaxed);
		}
		while((physicsWindowSequence & 1u) != 0u ||
			physicsWindowSequence != mlPhysicsWindowSnapshotSequence.load(
				std::memory_order_acquire));
		const int armClock = scePowerGetArmClockFrequency();
		const int busClock = scePowerGetBusClockFrequency();
		const int gpuClock = scePowerGetGpuClockFrequency();
		const int gpuXbarClock = scePowerGetGpuXbarClockFrequency();
		const unsigned int logicWindowFrames =
			mlLogicWindowFrames.load(std::memory_order_relaxed);
		const unsigned int logicWindowTicks =
			mlLogicWindowTicks.load(std::memory_order_relaxed);
		const unsigned int logicWindowMicroseconds =
			mlLogicWindowMicroseconds.load(std::memory_order_relaxed);
		const unsigned int logicWindowPreUpdateMicroseconds =
			mlLogicWindowPreUpdateMicroseconds.load(std::memory_order_relaxed);
		const unsigned int logicWindowUpdatePhaseMicroseconds =
			mlLogicWindowUpdatePhaseMicroseconds.load(std::memory_order_relaxed);
		const unsigned int logicWindowPostUpdateMicroseconds =
			mlLogicWindowPostUpdateMicroseconds.load(std::memory_order_relaxed);
		const float logicWindowAverageMicrosecondsPerFrame = logicWindowFrames != 0
			? static_cast<float>(logicWindowMicroseconds) / logicWindowFrames
			: 0.0f;
		const float logicWindowAverageMicrosecondsPerTick = logicWindowTicks != 0
			? static_cast<float>(logicWindowMicroseconds) / logicWindowTicks
			: 0.0f;
		const float logicWindowAveragePreUpdateMicrosecondsPerTick =
			logicWindowTicks != 0
				? static_cast<float>(logicWindowPreUpdateMicroseconds) /
					logicWindowTicks : 0.0f;
		const float logicWindowAverageUpdateMicrosecondsPerTick =
			logicWindowTicks != 0
				? static_cast<float>(logicWindowUpdatePhaseMicroseconds) /
					logicWindowTicks : 0.0f;
		const float logicWindowAveragePostUpdateMicrosecondsPerTick =
			logicWindowTicks != 0
				? static_cast<float>(logicWindowPostUpdateMicroseconds) /
					logicWindowTicks : 0.0f;
		char line[kMaximumOutboundLineBytes];
		// sound_us frame order: calls, handler/music/low-level sums,
		// independent phase maxima, then the correlated maximum-update total and
		// its phases. window_peak order: publication sequence, update calls,
		// total, handler, music, low-level for the heaviest rendered interval.
		// physics_us is a one-second sum. raycast_estimate_us overlaps the
		// character/entity phases and is extrapolated from one in eight outermost
		// calls; raycast_calls remains exact and raycast_samples exposes coverage.
		const int lineLength = std::snprintf(line, sizeof(line),
			"TELEMETRY {\"seq\":%u,\"fps\":%.3f,\"frame_ms\":%.3f,"
			"\"average_fps\":%.3f,\"one_percent_low_fps\":%.3f,"
			"\"max_frame_ms\":%.3f,\"newton_hz\":%u,"
			"\"frame_cap\":%s,"
			"\"gxm_arena_wait_ms\":%.3f,"
			"\"gxm_display_queue_wait_ms\":%.3f,"
			"\"gxm_display_queue_wait_avg_ms\":%.3f,"
			"\"gxm_display_queue_wait_max_ms\":%.3f,"
			"\"gxm_display_queue_blocked_pct\":%.1f,"
			"\"gxm_scenes\":%u,\"gxm_display_scenes\":%u,"
			"\"gxm_offscreen_scenes\":%u,\"gamma\":%.3f,"
			"\"gxm_forward_draws\":%u,\"gxm_forward_triangles\":%u,"
			"\"gxm_gui_draws\":%u,\"gxm_gui_quads\":%u,"
			"\"gxm_live_textures\":%u,\"gxm_live_meshes\":%u,"
			"\"renderer_us\":{\"list\":%u,\"lights\":%u,\"solid\":%u,"
			"\"solid_material\":%u,\"solid_light_select\":%u,"
			"\"solid_program\":%u,\"solid_setup\":%u,"
			"\"solid_light_upload\":%u,\"solid_draw\":%u,"
			"\"solid_emission\":%u,"
			"\"decal\":%u,\"translucent\":%u,\"post\":%u,"
			"\"composite_pre_fence\":%u,\"composite_fence\":%u},"
			"\"renderer_objects\":{\"solid\":%u,\"translucent\":%u,"
			"\"lights\":%u},"
			"\"render_ab\":{\"scene_width\":%u,\"scene_height\":%u,"
			"\"translucent\":%s,\"gui\":%s,\"direct_light\":%s,"
			"\"fast_light_math\":%s,\"fast_light_math_available\":%s,"
			"\"selective_lod\":%s,"
			"\"composite_gamma\":%s,\"composite_probe\":%s,"
			"\"composite_active\":%s,\"effects_composite\":%s,"
			"\"internal_effects_resolve\":%s,"
			"\"lod_decal_candidates\":%u,\"lod_decal_faded\":%u,"
			"\"lod_decal_culled\":%u,"
			"\"lod_particle_candidates\":%u,\"lod_particle_faded\":%u,"
			"\"lod_particle_culled\":%u,"
			"\"translucent_suppressed\":%u,"
			"\"direct_light_objects\":%u,"
			"\"direct_light_suppressed\":%u,"
			"\"fast_light_math_objects\":%u,"
			"\"gui_skipped_draws\":%u,\"gui_skipped_quads\":%u},"
			"\"screen_effects\":{\"radial_active\":%s,"
			"\"radial_size\":%.4f,\"wave_active\":%s,"
			"\"wave_alpha\":%.4f,\"zoom_active\":%s,"
			"\"zoom_alpha\":%.4f,\"sepia_active\":%s,"
			"\"sepia_amount\":%.4f,\"image_trail_active\":%s,"
			"\"image_trail_amount\":%.4f,"
			"\"image_trail_history_ready\":%s,"
			"\"image_trail_history_needs_clear\":%s},"
			"\"world_us\":{\"physics\":%u,\"entities\":%u,"
			"\"particles\":%u,\"lights\":%u,\"sounds\":%u,"
			"\"listener\":%u},"
			"\"physics_us\":{\"sequence\":%u,\"frames\":%u,"
			"\"update\":%u,\"newton\":%u,\"characters\":%u,"
			"\"bodies\":%u,\"engine_other\":%u,"
			"\"raycast_estimate\":%u,\"peak_update\":%u,"
			"\"peak_raycast_estimate\":%u,\"newton_steps\":%u,"
			"\"character_updates\":%u,\"body_updates\":%u,"
			"\"raycast_calls\":%u,\"raycast_outermost_calls\":%u,"
			"\"raycast_samples\":%u,"
			"\"raycast_sample_stride\":8},"
			"\"world_counts\":{\"active\":%u,\"dynamic_meshes\":%u,"
			"\"particle_systems\":%u,\"lights\":%u,"
			"\"sound_entities\":%u},"
			"\"logic\":{\"ticks\":%u,\"us\":%u,\"hz\":%u,"
			"\"pre_us\":%u,\"update_us\":%u,\"post_us\":%u,"
			"\"max_tick_us\":%u,"
			"\"window\":{\"sequence\":%u,\"frames\":%u,\"ticks\":%u,"
			"\"us\":%u,\"pre_us\":%u,\"update_us\":%u,\"post_us\":%u,"
			"\"avg_us_per_frame\":%.1f,\"avg_us_per_tick\":%.1f,"
			"\"avg_pre_us_per_tick\":%.1f,"
			"\"avg_update_us_per_tick\":%.1f,"
			"\"avg_post_us_per_tick\":%.1f,"
			"\"max_frame_us\":%u,\"max_tick_us\":%u}},"
			"\"sound_us\":{\"frame\":[%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u],"
			"\"window_peak\":[%u,%u,%u,%u,%u,%u]},"
			"\"pacing\":{\"sleep_calls\":%u,\"requested_us\":%u,"
			"\"actual_us\":%u,\"max_oversleep_us\":%u,"
			"\"idle_sleep_calls\":%u,\"idle_requested_us\":%u,"
			"\"idle_actual_us\":%u,\"idle_max_oversleep_us\":%u},"
			"\"engine_us\":{\"sequence\":%u,\"valid\":%s,"
			"\"interval\":%u,\"on_draw\":%u,\"scene_render\":%u,"
			"\"post_render\":%u,\"flush\":%u,\"swap\":%u,"
			"\"post_swap\":%u,\"phase_total\":%u,"
			"\"logic_accounted\":%u,\"pacing_accounted\":%u,"
			"\"known_total\":%u,\"unattributed\":%u,"
			"\"known_excess\":%u},"
			"\"clocks_mhz\":{\"arm\":%u,\"bus\":%u,\"gpu\":%u,"
			"\"gpu_xbar\":%u},"
			"\"cpu_scope\":\"system_busy_estimate\","
			"\"cpu_valid\":%s,\"cpu\":[%u,%u,%u,%u],"
			"\"thread_switches\":[%u,%u,%u,%u],\"active_cpu_mask\":%u,"
			"\"devlink\":{\"worker_priority_inherited\":%d,"
			"\"worker_priority_requested\":%d,"
			"\"worker_priority_current\":%d,"
			"\"priority_change_result\":%d,"
			"\"worker_affinity_mask\":%u,"
			"\"telemetry_send_us\":%u,"
			"\"telemetry_send_max_us\":%u},"
			"\"view\":{\"valid\":%s,\"player_feet\":[%.6f,%.6f,%.6f],"
			"\"camera\":[%.6f,%.6f,%.6f],\"yaw\":%.6f,\"pitch\":%.6f,"
			"\"fov\":%.6f,\"roll\":%.6f},\"script_debug\":%s,"
			"\"map\":\"%s\"}\n",
			sequence,
			mfCurrentFPS.load(std::memory_order_relaxed),
			mfCurrentFrameMs.load(std::memory_order_relaxed),
			mfAverageFPS.load(std::memory_order_relaxed),
			mfOnePercentLowFPS.load(std::memory_order_relaxed),
			mfMaximumFrameMs.load(std::memory_order_relaxed),
			newton30HzOn ? 30u : 60u,
			frameCapOn ? "true" : "false",
			static_cast<float>(mlGxmArenaWaitUs.load(
				std::memory_order_relaxed)) / 1000.0f,
			static_cast<float>(mlGxmDisplayQueueWaitUs.load(
				std::memory_order_relaxed)) / 1000.0f,
			static_cast<float>(mlGxmDisplayQueueWaitAverageUs.load(
				std::memory_order_relaxed)) / 1000.0f,
			static_cast<float>(mlGxmDisplayQueueWaitMaximumUs.load(
				std::memory_order_relaxed)) / 1000.0f,
			static_cast<float>(mlGxmDisplayQueueBlockedPermille.load(
				std::memory_order_relaxed)) / 10.0f,
			mlGxmSceneCount.load(std::memory_order_relaxed),
			mlGxmDisplaySceneCount.load(std::memory_order_relaxed),
			mlGxmOffscreenSceneCount.load(std::memory_order_relaxed),
			mfGammaCorrection.load(std::memory_order_relaxed),
			mlGxmForwardDrawCount.load(std::memory_order_relaxed),
			mlGxmForwardTriangleCount.load(std::memory_order_relaxed),
			mlGxmGuiDrawCount.load(std::memory_order_relaxed),
			mlGxmGuiQuadCount.load(std::memory_order_relaxed),
			mlGxmLiveTextureCount.load(std::memory_order_relaxed),
			mlGxmLiveMeshCount.load(std::memory_order_relaxed),
			mlRendererListSetupUs.load(std::memory_order_relaxed),
			mlRendererLightListUs.load(std::memory_order_relaxed),
			mlRendererSolidUs.load(std::memory_order_relaxed),
			mlRendererSolidMaterialUs.load(std::memory_order_relaxed),
			mlRendererSolidLightSelectionUs.load(std::memory_order_relaxed),
			mlRendererSolidProgramChoiceUs.load(std::memory_order_relaxed),
			mlRendererSolidSetupUs.load(std::memory_order_relaxed),
			mlRendererSolidLightUploadUs.load(std::memory_order_relaxed),
			mlRendererSolidDrawUs.load(std::memory_order_relaxed),
			mlRendererSolidEmissionUs.load(std::memory_order_relaxed),
			mlRendererDecalUs.load(std::memory_order_relaxed),
			mlRendererTranslucentUs.load(std::memory_order_relaxed),
			mlRendererPostUs.load(std::memory_order_relaxed),
			mlRendererCompositePreFenceUs.load(std::memory_order_relaxed),
			mlRendererCompositeFenceUs.load(std::memory_order_relaxed),
			mlRendererSolidObjects.load(std::memory_order_relaxed),
			mlRendererTranslucentObjects.load(std::memory_order_relaxed),
			mlRendererVisibleLights.load(std::memory_order_relaxed),
			mlSceneWidth.load(std::memory_order_relaxed),
			mlSceneHeight.load(std::memory_order_relaxed),
			mbTranslucentRenderingEnabled.load(std::memory_order_relaxed)
				? "true" : "false",
			mbGuiRenderingEnabled.load(std::memory_order_relaxed)
				? "true" : "false",
			mbDirectLightEvaluationEnabled.load(std::memory_order_relaxed)
				? "true" : "false",
			mbFastLightMathEnabled.load(std::memory_order_relaxed)
				? "true" : "false",
			mbFastLightMathAvailable.load(std::memory_order_relaxed)
				? "true" : "false",
			mbSelectiveLodEnabled.load(std::memory_order_relaxed)
				? "true" : "false",
			mbCompositeGammaEnabled.load(std::memory_order_relaxed)
				? "true" : "false",
			mbCompositeProbeEnabled.load(std::memory_order_relaxed)
				? "true" : "false",
			mbCompositeActive.load(std::memory_order_relaxed)
				? "true" : "false",
			mbEffectsComposite.load(std::memory_order_relaxed)
				? "true" : "false",
			mbInternalEffectsResolve.load(std::memory_order_relaxed)
				? "true" : "false",
			mlRendererLodDecalCandidates.load(std::memory_order_relaxed),
			mlRendererLodDecalFaded.load(std::memory_order_relaxed),
			mlRendererLodDecalCulled.load(std::memory_order_relaxed),
			mlRendererLodParticleCandidates.load(std::memory_order_relaxed),
			mlRendererLodParticleFaded.load(std::memory_order_relaxed),
			mlRendererLodParticleCulled.load(std::memory_order_relaxed),
			mlRendererSuppressedTranslucentObjects.load(
				std::memory_order_relaxed),
			mlRendererDirectLightObjects.load(std::memory_order_relaxed),
			mlRendererSuppressedDirectLightObjects.load(
				std::memory_order_relaxed),
			mlRendererFastLightMathObjects.load(std::memory_order_relaxed),
			mlGxmSuppressedGuiDrawCount.load(std::memory_order_relaxed),
			mlGxmSuppressedGuiQuadCount.load(std::memory_order_relaxed),
			mfRadialBlurSize.load(std::memory_order_relaxed) > 0.0001f
				? "true" : "false",
			mfRadialBlurSize.load(std::memory_order_relaxed),
			mfInsanityWaveAlpha.load(std::memory_order_relaxed) > 0.0001f
				? "true" : "false",
			mfInsanityWaveAlpha.load(std::memory_order_relaxed),
			mfInsanityZoomAlpha.load(std::memory_order_relaxed) > 0.0001f
				? "true" : "false",
			mfInsanityZoomAlpha.load(std::memory_order_relaxed),
			mfSepiaAmount.load(std::memory_order_relaxed) > 0.0001f
				? "true" : "false",
			mfSepiaAmount.load(std::memory_order_relaxed),
			mbImageTrailActive.load(std::memory_order_relaxed)
				? "true" : "false",
			mfImageTrailAmount.load(std::memory_order_relaxed),
			mbImageTrailHistoryReady.load(std::memory_order_relaxed)
				? "true" : "false",
			mbImageTrailHistoryNeedsClear.load(std::memory_order_relaxed)
				? "true" : "false",
			worldLogic.mlWorldPhysicsUs,
			worldLogic.mlWorldEntitiesUs,
			worldLogic.mlWorldParticlesUs,
			worldLogic.mlWorldLightsUs,
			worldLogic.mlWorldSoundsUs,
			worldLogic.mlWorldListenerUs,
			physicsWindow.mlPublicationSequence,
			physicsWindow.mlFrames,
			physicsWindow.mlUpdateMicroseconds,
			physicsWindow.mlNewtonMicroseconds,
			physicsWindow.mlCharacterMicroseconds,
			physicsWindow.mlBodyMicroseconds,
			physicsWindow.mlEngineOtherMicroseconds,
			physicsWindow.mlRaycastEstimateMicroseconds,
			physicsWindow.mlPeakUpdateMicroseconds,
			physicsWindow.mlPeakRaycastEstimateMicroseconds,
			physicsWindow.mlNewtonSteps,
			physicsWindow.mlCharacterUpdates,
			physicsWindow.mlBodyUpdates,
			physicsWindow.mlRaycastCalls,
			physicsWindow.mlRaycastOutermostCalls,
			physicsWindow.mlRaycastSamples,
			worldLogic.mlWorldActiveCount,
			worldLogic.mlWorldDynamicMeshCount,
			worldLogic.mlWorldParticleSystemCount,
			worldLogic.mlWorldLightCount,
			worldLogic.mlWorldSoundEntityCount,
			worldLogic.mlLogicTicks,
			worldLogic.mlLogicUpdateMicroseconds,
			worldLogic.mlLogicConfiguredHz,
			worldLogic.mlLogicPreUpdateMicroseconds,
			worldLogic.mlLogicUpdatePhaseMicroseconds,
			worldLogic.mlLogicPostUpdateMicroseconds,
			worldLogic.mlLogicMaximumTickMicroseconds,
			mlLogicWindowSequence.load(std::memory_order_relaxed),
			logicWindowFrames, logicWindowTicks, logicWindowMicroseconds,
			logicWindowPreUpdateMicroseconds,
			logicWindowUpdatePhaseMicroseconds,
			logicWindowPostUpdateMicroseconds,
			logicWindowAverageMicrosecondsPerFrame,
			logicWindowAverageMicrosecondsPerTick,
			logicWindowAveragePreUpdateMicrosecondsPerTick,
			logicWindowAverageUpdateMicrosecondsPerTick,
			logicWindowAveragePostUpdateMicrosecondsPerTick,
			mlLogicWindowMaximumFrameMicroseconds.load(
				std::memory_order_relaxed),
			mlLogicWindowMaximumTickMicroseconds.load(
				std::memory_order_relaxed),
			worldLogic.mlSoundUpdateCalls,
			worldLogic.mlSoundHandlerMicroseconds,
			worldLogic.mlSoundMusicMicroseconds,
			worldLogic.mlSoundLowLevelMicroseconds,
			worldLogic.mlSoundMaximumHandlerMicroseconds,
			worldLogic.mlSoundMaximumMusicMicroseconds,
			worldLogic.mlSoundMaximumLowLevelMicroseconds,
			worldLogic.mlSoundMaximumUpdateMicroseconds,
			worldLogic.mlSoundMaximumUpdateHandlerMicroseconds,
			worldLogic.mlSoundMaximumUpdateMusicMicroseconds,
			worldLogic.mlSoundMaximumUpdateLowLevelMicroseconds,
			soundWindow.mlPublicationSequence,
			soundWindow.mlMaximumFrameCalls,
			soundWindow.mlMaximumFrameMicroseconds,
			soundWindow.mlMaximumFrameHandlerMicroseconds,
			soundWindow.mlMaximumFrameMusicMicroseconds,
			soundWindow.mlMaximumFrameLowLevelMicroseconds,
			worldLogic.mlPacingSleepCalls,
			worldLogic.mlPacingRequestedMicroseconds,
			worldLogic.mlPacingActualMicroseconds,
			worldLogic.mlPacingMaximumOversleepMicroseconds,
			worldLogic.mlPacingIdleSleepCalls,
			worldLogic.mlPacingIdleRequestedMicroseconds,
			worldLogic.mlPacingIdleActualMicroseconds,
			worldLogic.mlPacingIdleMaximumOversleepMicroseconds,
			worldLogic.mlEngineSequence,
			worldLogic.mlEngineSequence > 1u ? "true" : "false",
			worldLogic.mlEngineIntervalMicroseconds,
			worldLogic.mlEngineOnDrawMicroseconds,
			worldLogic.mlEngineSceneRenderMicroseconds,
			worldLogic.mlEnginePostRenderMicroseconds,
			worldLogic.mlEngineFlushMicroseconds,
			worldLogic.mlEngineSwapMicroseconds,
			worldLogic.mlEnginePostSwapMicroseconds,
			worldLogic.mlEnginePhaseTotalMicroseconds,
			worldLogic.mlEngineLogicAccountedMicroseconds,
			worldLogic.mlEnginePacingAccountedMicroseconds,
			worldLogic.mlEngineKnownTotalMicroseconds,
			worldLogic.mlEngineUnattributedMicroseconds,
			worldLogic.mlEngineKnownExcessMicroseconds,
			armClock > 0 ? static_cast<unsigned int>(armClock) : 0u,
			busClock > 0 ? static_cast<unsigned int>(busClock) : 0u,
			gpuClock > 0 ? static_cast<unsigned int>(gpuClock) : 0u,
			gpuXbarClock > 0 ? static_cast<unsigned int>(gpuXbarClock) : 0u,
			cpuValid ? "true" : "false", busy[0], busy[1], busy[2], busy[3],
			switches[0], switches[1], switches[2], switches[3],
			cpu.mbValid ? static_cast<unsigned int>(cpu.mInfo.activeCpuMask) : 0u,
			mlWorkerInheritedPriority.load(std::memory_order_relaxed),
			mlWorkerRequestedPriority.load(std::memory_order_relaxed),
			mlWorkerCurrentPriority.load(std::memory_order_relaxed),
			mlWorkerPriorityChangeResult.load(std::memory_order_relaxed),
			mlWorkerAffinityMask.load(std::memory_order_relaxed),
			mlTelemetrySendUs.load(std::memory_order_relaxed),
			mlTelemetrySendMaximumUs.load(std::memory_order_relaxed),
			view.mbValid ? "true" : "false",
			view.mfFeetX, view.mfFeetY, view.mfFeetZ,
			view.mfCameraX, view.mfCameraY, view.mfCameraZ,
			view.mfYaw, view.mfPitch, view.mfFOV, view.mfRoll,
			scriptDebugOn ? "true" : "false",
			escapedMapName.c_str());
		if(lineLength < 0 ||
			static_cast<std::size_t>(lineLength) >= sizeof(line))
		{
			LocalLog("telemetry line exceeded %u bytes\n",
				kMaximumOutboundLineBytes);
			return false;
		}
		return SendLine(alSocket,
			std::string(line, static_cast<std::size_t>(lineLength)), mbStop);
	}

	bool SendLogTail(int alSocket, SceOff& alLogOffset)
	{
		const SceUID file = sceIoOpen(kGameLog, SCE_O_RDONLY, 0);
		if(file < 0) return true;
		const SceOff end = sceIoLseek(file, 0, SCE_SEEK_END);
		if(end < 0)
		{
			(void)sceIoClose(file);
			return true;
		}
		if(alLogOffset < 0)
			alLogOffset = end > 65536 ? end - 65536 : 0;
		if(end < alLogOffset) alLogOffset = 0;
		if(end == alLogOffset)
		{
			(void)sceIoClose(file);
			return true;
		}
		const unsigned int wanted = static_cast<unsigned int>(
			std::min<SceOff>(end - alLogOffset, kLogChunkBytes));
		if(sceIoLseek(file, alLogOffset, SCE_SEEK_SET) != alLogOffset)
		{
			(void)sceIoClose(file);
			return true;
		}
		const SceSSize got = sceIoRead(file, gvTransferBuffer,
			static_cast<SceSize>(wanted));
		(void)sceIoClose(file);
		if(got <= 0 || static_cast<SceSize>(got) > wanted) return true;
		char header[64];
		std::snprintf(header, sizeof(header), "LOG %u\n",
			static_cast<unsigned int>(got));
		if(!SendLine(alSocket, header, mbStop) ||
			!SendAll(alSocket, gvTransferBuffer,
				static_cast<std::size_t>(got), mbStop))
			return false;
		alLogOffset += static_cast<SceOff>(got);
		return true;
	}

	bool SendUpdaterLog(int alSocket)
	{
		SceIoStat info;
		std::memset(&info, 0, sizeof(info));
		if(sceIoGetstat(kUpdaterLog, &info) < 0 ||
			!SCE_S_ISREG(info.st_mode) ||
			info.st_size < 0 ||
			static_cast<unsigned long long>(info.st_size) >
				kMaximumUpdaterLogBytes)
			return SendLine(alSocket, "UPDATERLOG 0\n", mbStop);

		const SceUID file = sceIoOpen(kUpdaterLog, SCE_O_RDONLY, 0);
		if(file < 0)
			return SendLine(alSocket, "UPDATERLOG 0\n", mbStop);
		char header[64];
		std::snprintf(header, sizeof(header), "UPDATERLOG %u\n",
			static_cast<unsigned int>(info.st_size));
		bool success = SendLine(alSocket, header, mbStop);
		unsigned int remaining = static_cast<unsigned int>(info.st_size);
		while(success && remaining != 0)
		{
			const unsigned int amount = std::min<unsigned int>(remaining,
				kTransferChunkBytes);
			if(!ReadAllFromFile(file, gvTransferBuffer, amount))
			{
				success = false;
				break;
			}
			success = SendAll(alSocket, gvTransferBuffer, amount, mbStop);
			remaining -= amount;
		}
		(void)sceIoClose(file);
		return success;
	}

	bool SendScreenshot(int alSocket)
	{
		const int state = mlScreenshotState.load(std::memory_order_acquire);
		if(state == eScreenshotState_Failed)
		{
			mlScreenshotState.store(eScreenshotState_Idle,
				std::memory_order_release);
			return SendLine(alSocket, "ERROR SCREENSHOT capture_failed\n", mbStop);
		}
		if(state == eScreenshotState_Capturing) return true;
		if(state != eScreenshotState_Ready) return true;

		std::vector<unsigned char> pixels;
		{
			std::lock_guard<std::mutex> lock(mScreenshotMutex);
			pixels.swap(mvScreenshot);
		}
		if(pixels.size() != kScreenshotBytes)
		{
			mlScreenshotState.store(eScreenshotState_Idle,
				std::memory_order_release);
			return SendLine(alSocket, "ERROR SCREENSHOT invalid_buffer\n", mbStop);
		}

		uLong crc = crc32(0L, Z_NULL, 0);
		crc = crc32(crc, &pixels[0], static_cast<uInt>(pixels.size()));
		char header[128];
		std::snprintf(header, sizeof(header),
			"SCREENSHOT_RGB %u %u %u %u %08x\n",
			mlScreenshotRequestId.load(std::memory_order_relaxed),
			kScreenshotWidth, kScreenshotHeight,
			static_cast<unsigned int>(pixels.size()),
			static_cast<unsigned int>(crc));
		const bool success = SendLine(alSocket, header, mbStop) &&
			SendAll(alSocket, &pixels[0], pixels.size(), mbStop);
		mlScreenshotState.store(eScreenshotState_Idle,
			std::memory_order_release);
		return success;
	}

	bool ReceiveUpdate(int alSocket, unsigned long long alSize,
		unsigned int alExpectedCrc, std::vector<unsigned char>& avBuffered)
	{
		if(alSize == 0 || alSize > kMaximumUpdateBytes)
			return SendLine(alSocket, "ERROR UPDATE invalid_size\n", mbStop);
		EnsureDirectories();
		(void)sceIoRemove(kUpdatePart);
		const SceUID file = sceIoOpen(kUpdatePart,
			SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
		if(file < 0)
			return SendLine(alSocket, "ERROR UPDATE open_failed\n", mbStop);
		LocalLog("[devlink] receiving update: %llu bytes, CRC32 %08x.\n",
			alSize, alExpectedCrc);

		uLong crc = crc32(0L, Z_NULL, 0);
		unsigned long long received = 0;
		if(!avBuffered.empty())
		{
			const std::size_t take = static_cast<std::size_t>(
				std::min<unsigned long long>(alSize, avBuffered.size()));
			if(!WriteAllToFile(file, &avBuffered[0], take))
			{
				(void)sceIoClose(file);
				(void)sceIoRemove(kUpdatePart);
				LocalLog("[devlink] update write failed after %llu/%llu bytes.\n",
					received, alSize);
				return SendLine(alSocket, "ERROR UPDATE write_failed\n", mbStop);
			}
			crc = crc32(crc, &avBuffered[0], static_cast<uInt>(take));
			received += take;
			avBuffered.erase(avBuffered.begin(), avBuffered.begin() + take);
		}

		SceUInt64 activityDeadline =
			sceKernelGetSystemTimeWide() + kUpdateInactivityTimeoutUs;
		unsigned long long nextProgress = 1024ull * 1024ull;
		bool success = true;
		const char* failure = "integrity_failed";
		while(received < alSize && !mbStop.load(std::memory_order_relaxed))
		{
			const unsigned int wanted = static_cast<unsigned int>(
				std::min<unsigned long long>(kTransferChunkBytes, alSize - received));
			const int result = sceNetRecv(alSocket, gvTransferBuffer, wanted, 0);
			if(result > 0)
			{
				if(!WriteAllToFile(file, gvTransferBuffer,
					static_cast<std::size_t>(result)))
				{
					failure = "write_failed";
					success = false;
					break;
				}
				crc = crc32(crc, gvTransferBuffer, static_cast<uInt>(result));
				received += static_cast<unsigned int>(result);
				activityDeadline = sceKernelGetSystemTimeWide() +
					kUpdateInactivityTimeoutUs;
				if(received >= nextProgress || received == alSize)
				{
					LocalLog("[devlink] update progress: %llu/%llu bytes.\n",
						received, alSize);
					nextProgress = received + 1024ull * 1024ull;
				}
				continue;
			}
			if(result == 0)
			{
				failure = "connection_closed";
				success = false;
				break;
			}
			const int netError = sceNetErrnoLoc() != NULL ?
				*sceNetErrnoLoc() : 0;
			if((netError == SCE_NET_EAGAIN ||
				netError == SCE_NET_EWOULDBLOCK) &&
				sceKernelGetSystemTimeWide() < activityDeadline)
			{
				sceKernelDelayThread(10000);
				continue;
			}
			failure = (netError == SCE_NET_EAGAIN ||
				netError == SCE_NET_EWOULDBLOCK) ?
				"receive_timeout" : "receive_failed";
			success = false;
			break;
		}
		if(success && sceIoSyncByFd(file, 0) < 0)
		{
			failure = "flush_failed";
			success = false;
		}
		if(sceIoClose(file) < 0 && success)
		{
			failure = "flush_failed";
			success = false;
		}
		if(!success || received != alSize ||
			static_cast<unsigned int>(crc) != alExpectedCrc)
		{
			(void)sceIoRemove(kUpdatePart);
			if(success) failure = "integrity_failed";
			LocalLog("[devlink] update %s after %llu/%llu bytes; CRC32 %08x.\n",
				failure, received, alSize, static_cast<unsigned int>(crc));
			char line[96];
			std::snprintf(line, sizeof(line), "ERROR UPDATE %s\n", failure);
			return SendLine(alSocket, line, mbStop);
		}
		(void)sceIoRemove(kUpdateReady);
		if(sceIoRename(kUpdatePart, kUpdateReady) < 0)
		{
			(void)sceIoRemove(kUpdatePart);
			return SendLine(alSocket, "ERROR UPDATE rename_failed\n", mbStop);
		}
		mlReadyUpdateCrc.store(alExpectedCrc, std::memory_order_release);
		LocalLog("[devlink] update staged: %llu bytes, CRC32 %08x.\n",
			alSize, alExpectedCrc);
		char line[64];
		std::snprintf(line, sizeof(line), "STAGED %08x\n", alExpectedCrc);
		return SendLine(alSocket, line, mbStop);
	}

	bool ProcessCommand(int alSocket, const std::string& asCommand,
		std::vector<unsigned char>& avBuffered)
	{
		if(asCommand.compare(0, 11, "SCREENSHOT ") == 0)
		{
			char* end = NULL;
			const unsigned long id = std::strtoul(asCommand.c_str() + 11,
				&end, 10);
			if(end == asCommand.c_str() + 11 || *end != '\0' ||
				id > 0xFFFFFFFFul)
				return SendLine(alSocket, "ERROR SCREENSHOT invalid_id\n", mbStop);
			if(mlScreenshotState.load(std::memory_order_acquire) !=
				eScreenshotState_Idle)
				return SendLine(alSocket, "ERROR SCREENSHOT busy\n", mbStop);
			mlScreenshotRequestId.store(static_cast<unsigned int>(id),
				std::memory_order_relaxed);
			int expected = eScreenshotState_Idle;
			if(!mlScreenshotState.compare_exchange_strong(expected,
				eScreenshotState_Requested, std::memory_order_acq_rel))
				return SendLine(alSocket, "ERROR SCREENSHOT busy\n", mbStop);
			return SendLine(alSocket, "ACCEPTED SCREENSHOT\n", mbStop);
		}
		if(asCommand == "RESTART")
		{
			mbRestartRequested.store(true, std::memory_order_release);
			return SendLine(alSocket, "ACCEPTED RESTART\n", mbStop);
		}
		if(asCommand.compare(0, 8, "LOADMAP ") == 0 ||
			asCommand.compare(0, 14, "LOADMAP_FRESH ") == 0)
		{
			cLuxVitaDevLinkMapRequest request;
			if(!LuxParseVitaDevLinkMapCommand(asCommand, request))
				return SendLine(alSocket,
					asCommand.compare(0, 14, "LOADMAP_FRESH ") == 0
						? "ERROR LOADMAP_FRESH invalid_path\n"
						: "ERROR LOADMAP invalid_path\n", mbStop);
			if(mbLoadMapRequested.load(std::memory_order_acquire))
				return SendLine(alSocket,
					request.mMode == eLuxVitaDevLinkMapMode_Fresh
						? "ERROR LOADMAP_FRESH busy\n"
						: "ERROR LOADMAP busy\n", mbStop);
			{
				std::lock_guard<std::mutex> lock(mCommandMutex);
				msPendingMapPath = request.msPath;
				mbPendingFreshMap =
					request.mMode == eLuxVitaDevLinkMapMode_Fresh;
			}
			mbLoadMapRequested.store(true, std::memory_order_release);
			return SendLine(alSocket,
				request.mMode == eLuxVitaDevLinkMapMode_Fresh
					? "ACCEPTED LOADMAP_FRESH\n"
						: "ACCEPTED LOADMAP\n", mbStop);
		}
		if(asCommand.compare(0, 8, "SETVIEW ") == 0)
		{
			cLuxVitaDevLinkViewRequest request;
			if(!LuxParseVitaDevLinkViewCommand(asCommand, request))
				return SendLine(alSocket, "ERROR SETVIEW invalid_pose\n", mbStop);
			bool busy = false;
			{
				std::lock_guard<std::mutex> lock(mCommandMutex);
				busy = mbSetViewRequested.load(std::memory_order_relaxed);
				if(!busy)
				{
					mPendingView = request;
					mbSetViewRequested.store(true, std::memory_order_release);
				}
			}
			if(busy)
				return SendLine(alSocket, "ERROR SETVIEW busy\n", mbStop);
			return SendLine(alSocket, "ACCEPTED SETVIEW\n", mbStop);
		}
		if(asCommand == "PHYSICS 30" || asCommand == "PHYSICS 60")
		{
			mlNewton30HzRequest.store(asCommand == "PHYSICS 30" ? 1 : 0,
				std::memory_order_release);
			return SendLine(alSocket,
				asCommand == "PHYSICS 30"
					? "ACCEPTED PHYSICS 30\n"
					: "ACCEPTED PHYSICS 60\n", mbStop);
		}
		if(asCommand == "VSYNC ON" || asCommand == "VSYNC OFF")
		{
			mlVsyncWaitRequest.store(asCommand == "VSYNC ON" ? 1 : 0,
				std::memory_order_release);
			return SendLine(alSocket,
				asCommand == "VSYNC ON"
					? "ACCEPTED VSYNC ON\n"
					: "ACCEPTED VSYNC OFF\n", mbStop);
		}
		if(asCommand == "FRAMECAP ON" || asCommand == "FRAMECAP OFF")
		{
			mlFrameCapRequest.store(asCommand == "FRAMECAP ON" ? 1 : 0,
				std::memory_order_release);
			return SendLine(alSocket,
				asCommand == "FRAMECAP ON"
					? "ACCEPTED FRAMECAP ON\n"
					: "ACCEPTED FRAMECAP OFF\n", mbStop);
		}
		if(asCommand == "TRANSLUCENT ON" ||
			asCommand == "TRANSLUCENT OFF")
		{
			mlTranslucentRenderingRequest.store(
				asCommand == "TRANSLUCENT ON" ? 1 : 0,
				std::memory_order_release);
			return SendLine(alSocket,
				asCommand == "TRANSLUCENT ON"
					? "ACCEPTED TRANSLUCENT ON\n"
					: "ACCEPTED TRANSLUCENT OFF\n", mbStop);
		}
		if(asCommand == "GUI ON" || asCommand == "GUI OFF")
		{
			mlGuiRenderingRequest.store(asCommand == "GUI ON" ? 1 : 0,
				std::memory_order_release);
			return SendLine(alSocket,
				asCommand == "GUI ON"
					? "ACCEPTED GUI ON\n"
					: "ACCEPTED GUI OFF\n", mbStop);
		}
		if(asCommand == "DIRECTLIGHT ON" || asCommand == "DIRECTLIGHT OFF")
		{
			mlDirectLightEvaluationRequest.store(
				asCommand == "DIRECTLIGHT ON" ? 1 : 0,
				std::memory_order_release);
			return SendLine(alSocket,
				asCommand == "DIRECTLIGHT ON"
					? "ACCEPTED DIRECTLIGHT ON\n"
					: "ACCEPTED DIRECTLIGHT OFF\n", mbStop);
		}
		if(asCommand == "LIGHTMATH ON" || asCommand == "LIGHTMATH OFF")
		{
			mlFastLightMathRequest.store(asCommand == "LIGHTMATH ON" ? 1 : 0,
				std::memory_order_release);
			return SendLine(alSocket,
				asCommand == "LIGHTMATH ON"
					? "ACCEPTED LIGHTMATH ON\n"
					: "ACCEPTED LIGHTMATH OFF\n", mbStop);
		}
		if(asCommand == "LOD ON" || asCommand == "LOD OFF")
		{
			mlSelectiveLodRequest.store(asCommand == "LOD ON" ? 1 : 0,
				std::memory_order_release);
			return SendLine(alSocket,
				asCommand == "LOD ON"
					? "ACCEPTED LOD ON\n"
					: "ACCEPTED LOD OFF\n", mbStop);
		}
		if(asCommand == "COMPOSITEGAMMA ON" ||
			asCommand == "COMPOSITEGAMMA OFF")
		{
			mlCompositeGammaRequest.store(
				asCommand == "COMPOSITEGAMMA ON" ? 1 : 0,
				std::memory_order_release);
			return SendLine(alSocket,
				asCommand == "COMPOSITEGAMMA ON"
					? "ACCEPTED COMPOSITEGAMMA ON\n"
					: "ACCEPTED COMPOSITEGAMMA OFF\n", mbStop);
		}
		if(asCommand == "COMPOSITEPROBE ON" ||
			asCommand == "COMPOSITEPROBE OFF")
		{
			mlCompositeProbeRequest.store(
				asCommand == "COMPOSITEPROBE ON" ? 1 : 0,
				std::memory_order_release);
			return SendLine(alSocket,
				asCommand == "COMPOSITEPROBE ON"
					? "ACCEPTED COMPOSITEPROBE ON\n"
					: "ACCEPTED COMPOSITEPROBE OFF\n", mbStop);
		}
		if(asCommand.compare(0, 7, "UPDATE ") == 0)
		{
			unsigned long long size = 0;
			char crcText[16] = {0};
			char trailing = 0;
			if(std::sscanf(asCommand.c_str() + 7, "%llu %15s %c",
				&size, crcText, &trailing) != 2)
				return SendLine(alSocket, "ERROR UPDATE invalid_header\n", mbStop);
			unsigned int crc = 0;
			if(!ParseHex32(crcText, crc))
				return SendLine(alSocket, "ERROR UPDATE invalid_crc\n", mbStop);
			return ReceiveUpdate(alSocket, size, crc, avBuffered);
		}
		if(asCommand.compare(0, 6, "APPLY ") == 0)
		{
			unsigned int crc = 0;
			if(!ParseHex32(asCommand.c_str() + 6, crc) ||
				crc == 0 || crc !=
					mlReadyUpdateCrc.load(std::memory_order_acquire))
				return SendLine(alSocket, "ERROR APPLY no_matching_update\n", mbStop);
			mbApplyRequested.store(true, std::memory_order_release);
			return SendLine(alSocket, "ACCEPTED APPLY\n", mbStop);
		}
		if(asCommand == "PING")
			return SendLine(alSocket, "PONG\n", mbStop);
		return SendLine(alSocket, "ERROR COMMAND unsupported\n", mbStop);
	}

	bool RunConnection(int alSocket)
	{
		mbConnected.store(true, std::memory_order_relaxed);
		LocalLog("[devlink] authenticated PC connection established.\n");
		std::vector<unsigned char> receiveBuffer;
		receiveBuffer.reserve(kMaximumReceiveBufferBytes);
		cCpuSample previousCpu = CaptureCpuSample();
		SceUInt64 nextTelemetry = sceKernelGetSystemTimeWide();
		SceUInt64 nextLogCheck = nextTelemetry;
		SceOff logOffset = -1;
		if(!SendUpdaterLog(alSocket)) return false;

		while(!mbStop.load(std::memory_order_relaxed))
		{
			if(!SendScreenshot(alSocket)) return false;
			const SceUInt64 now = sceKernelGetSystemTimeWide();
			if(now >= nextTelemetry)
			{
				const SceUInt64 sendStart = sceKernelGetSystemTimeWide();
				const bool sent = SendTelemetry(alSocket, previousCpu);
				const unsigned int sendUs = SaturateMicroseconds(
					sceKernelGetSystemTimeWide() - sendStart);
				mlTelemetrySendUs.store(sendUs, std::memory_order_relaxed);
				if(sendUs > mlTelemetrySendMaximumUs.load(
					std::memory_order_relaxed))
					mlTelemetrySendMaximumUs.store(sendUs,
						std::memory_order_relaxed);
				if(!sent) return false;
				nextTelemetry = now + 1000000ull;
			}
			if(now >= nextLogCheck)
			{
				if(!SendLogTail(alSocket, logOffset)) return false;
				nextLogCheck = now + kLogPollIntervalUs;
			}

			unsigned char incoming[1024];
			const int result = sceNetRecv(alSocket, incoming,
				sizeof(incoming), SCE_NET_MSG_DONTWAIT);
			if(result == 0) return false;
			if(result < 0)
			{
				const int netError = sceNetErrnoLoc() != NULL ?
					*sceNetErrnoLoc() : 0;
				if(netError != SCE_NET_EAGAIN &&
					netError != SCE_NET_EWOULDBLOCK)
					return false;
				sceKernelDelayThread(10000);
				continue;
			}
			if(receiveBuffer.size() + static_cast<std::size_t>(result) >
				kMaximumReceiveBufferBytes)
				return false;
			receiveBuffer.insert(receiveBuffer.end(), incoming,
				incoming + result);

			while(true)
			{
				std::vector<unsigned char>::iterator newline =
					std::find(receiveBuffer.begin(), receiveBuffer.end(), '\n');
				if(newline == receiveBuffer.end()) break;
				const std::size_t lineSize = static_cast<std::size_t>(
					newline - receiveBuffer.begin());
				if(lineSize == 0 || lineSize > kMaximumCommandBytes) return false;
				std::string command(receiveBuffer.begin(), newline);
				if(!command.empty() && command[command.size() - 1] == '\r')
					command.resize(command.size() - 1);
				receiveBuffer.erase(receiveBuffer.begin(), newline + 1);
				if(!ProcessCommand(alSocket, command, receiveBuffer)) return false;
			}
		}
		return true;
	}

	void WorkerBody()
	{
		const SceUID workerThread = sceKernelGetThreadId();
		SceKernelThreadInfo inheritedInfo;
		std::memset(&inheritedInfo, 0, sizeof(inheritedInfo));
		inheritedInfo.size = sizeof(inheritedInfo);
		const int inheritedInfoResult = sceKernelGetThreadInfo(workerThread,
			&inheritedInfo);
		int inheritedPriority = inheritedInfoResult == 0 ?
			inheritedInfo.currentPriority : sceKernelGetThreadCurrentPriority();
		mlWorkerInheritedPriority.store(inheritedPriority,
			std::memory_order_relaxed);

		int requestedPriority = -1;
		int priorityChangeResult = inheritedInfoResult;
		if(inheritedPriority >= kVitaUserThreadHighestPriority &&
			inheritedPriority <= kVitaUserThreadLowestPriority)
		{
			requestedPriority = std::min(kVitaUserThreadLowestPriority,
				inheritedPriority + kDevLinkPriorityDelta);
			priorityChangeResult = requestedPriority == inheritedPriority ? 0 :
				sceKernelChangeThreadPriority(workerThread, requestedPriority);
		}
		mlWorkerRequestedPriority.store(requestedPriority,
			std::memory_order_relaxed);
		mlWorkerPriorityChangeResult.store(priorityChangeResult,
			std::memory_order_relaxed);

		SceKernelThreadInfo currentInfo;
		std::memset(&currentInfo, 0, sizeof(currentInfo));
		currentInfo.size = sizeof(currentInfo);
		const int currentInfoResult = sceKernelGetThreadInfo(workerThread,
			&currentInfo);
		const int currentPriority = currentInfoResult == 0 ?
			currentInfo.currentPriority : sceKernelGetThreadCurrentPriority();
		const int affinityMask = currentInfoResult == 0 ?
			currentInfo.currentCpuAffinityMask :
			sceKernelGetThreadCpuAffinityMask(workerThread);
		mlWorkerCurrentPriority.store(currentPriority,
			std::memory_order_relaxed);
		mlWorkerAffinityMask.store(affinityMask >= 0 ?
			static_cast<unsigned int>(affinityMask) : 0u,
			std::memory_order_relaxed);
		LocalLog("[devlink] worker scheduling: inherited-priority=%d "
			"requested-priority=%d current-priority=%d affinity=0x%08X "
			"change-result=0x%08X.\n", inheritedPriority, requestedPriority,
			currentPriority, affinityMask >= 0 ?
				static_cast<unsigned int>(affinityMask) : 0u,
			static_cast<unsigned int>(priorityChangeResult));

		bool ownModule = false;
		bool ownNet = false;
		if(sceSysmoduleIsLoaded(SCE_SYSMODULE_NET) < 0)
		{
			const int moduleResult = sceSysmoduleLoadModule(SCE_SYSMODULE_NET);
			if(moduleResult < 0)
			{
				LocalLog("[devlink] SCE_SYSMODULE_NET load failed: 0x%08X.\n",
					static_cast<unsigned int>(moduleResult));
				return;
			}
			ownModule = true;
		}
		SceNetInitParam netParams;
		netParams.memory = gvNetMemory;
		netParams.size = sizeof(gvNetMemory);
		netParams.flags = 0;
		const int netResult = sceNetInit(&netParams);
		if(netResult >= 0)
			ownNet = true;
		else if(netResult != static_cast<int>(SCE_NET_ERROR_EALREADY))
		{
			LocalLog("[devlink] sceNetInit failed: 0x%08X.\n",
				static_cast<unsigned int>(netResult));
			if(ownModule) (void)sceSysmoduleUnloadModule(SCE_SYSMODULE_NET);
			return;
		}

		while(!mbStop.load(std::memory_order_relaxed))
		{
			int socket = -1;
			if(Connect(socket))
				(void)RunConnection(socket);
			else if(!mbStop.load(std::memory_order_relaxed))
				LocalLog("[devlink] connection/authentication failed; retrying.\n");
			CloseSocket(socket);
			for(unsigned int i = 0; i < 200u &&
				!mbStop.load(std::memory_order_relaxed); ++i)
				sceKernelDelayThread(10000);
		}

		if(ownNet) (void)sceNetTerm();
		if(ownModule) (void)sceSysmoduleUnloadModule(SCE_SYSMODULE_NET);
		LocalLog("[devlink] worker stopped.\n");
	}

	std::atomic<bool> mbStop;
	std::atomic<bool> mbStarted;
	std::atomic<int> mlSocket;
	std::atomic<bool> mbConnected;
	std::thread mThread;
	std::atomic<int> mlWorkerInheritedPriority;
	std::atomic<int> mlWorkerRequestedPriority;
	std::atomic<int> mlWorkerCurrentPriority;
	std::atomic<int> mlWorkerPriorityChangeResult;
	std::atomic<unsigned int> mlWorkerAffinityMask;
	std::atomic<unsigned int> mlTelemetrySendUs;
	std::atomic<unsigned int> mlTelemetrySendMaximumUs;

	std::atomic<int> mlScreenshotState;
	std::atomic<unsigned int> mlScreenshotRequestId;
	std::atomic<bool> mbApplyRequested;
	std::atomic<bool> mbRestartRequested;
	std::atomic<bool> mbLoadMapRequested;
	bool mbPendingFreshMap;
	std::atomic<bool> mbSetViewRequested;
	std::atomic<int> mlNewton30HzRequest;
	std::atomic<int> mlVsyncWaitRequest;
	std::atomic<int> mlFrameCapRequest;
	std::atomic<int> mlTranslucentRenderingRequest;
	std::atomic<int> mlGuiRenderingRequest;
	std::atomic<int> mlDirectLightEvaluationRequest;
	std::atomic<int> mlFastLightMathRequest;
	std::atomic<int> mlSelectiveLodRequest;
	std::atomic<int> mlCompositeGammaRequest;
	std::atomic<int> mlCompositeProbeRequest;
	std::atomic<unsigned int> mlReadyUpdateCrc;
	std::mutex mCommandMutex;
	std::string msPendingMapPath;
	cLuxVitaDevLinkViewRequest mPendingView;
	std::mutex mScreenshotMutex;
	std::vector<unsigned char> mvScreenshot;

	cLuxPerformanceOverlayPolicy mPerformancePolicy;
	std::atomic<float> mfCurrentFPS;
	std::atomic<float> mfCurrentFrameMs;
	std::atomic<float> mfAverageFPS;
	std::atomic<float> mfOnePercentLowFPS;
	std::atomic<float> mfMaximumFrameMs;
	std::atomic<unsigned int> mlGxmArenaWaitUs;
	std::atomic<unsigned int> mlGxmDisplayQueueWaitUs;
	std::atomic<unsigned int> mlGxmDisplayQueueWaitAverageUs;
	std::atomic<unsigned int> mlGxmDisplayQueueWaitMaximumUs;
	std::atomic<unsigned int> mlGxmDisplayQueueBlockedPermille;
	std::atomic<unsigned int> mlGxmSceneCount;
	std::atomic<unsigned int> mlGxmDisplaySceneCount;
	std::atomic<unsigned int> mlGxmOffscreenSceneCount;
	std::atomic<float> mfGammaCorrection;
	std::atomic<unsigned int> mlGxmForwardDrawCount;
	std::atomic<unsigned int> mlGxmForwardTriangleCount;
	std::atomic<unsigned int> mlGxmGuiDrawCount;
	std::atomic<unsigned int> mlGxmGuiQuadCount;
	std::atomic<unsigned int> mlSceneWidth;
	std::atomic<unsigned int> mlSceneHeight;
	std::atomic<bool> mbTranslucentRenderingEnabled;
	std::atomic<bool> mbGuiRenderingEnabled;
	std::atomic<bool> mbDirectLightEvaluationEnabled;
	std::atomic<bool> mbFastLightMathEnabled;
	std::atomic<bool> mbFastLightMathAvailable;
	std::atomic<bool> mbSelectiveLodEnabled;
	std::atomic<bool> mbCompositeGammaEnabled;
	std::atomic<bool> mbCompositeProbeEnabled;
	std::atomic<bool> mbCompositeActive;
	std::atomic<bool> mbEffectsComposite;
	std::atomic<bool> mbInternalEffectsResolve;
	std::atomic<float> mfRadialBlurSize;
	std::atomic<float> mfInsanityWaveAlpha;
	std::atomic<float> mfInsanityZoomAlpha;
	std::atomic<float> mfSepiaAmount;
	std::atomic<float> mfImageTrailAmount;
	std::atomic<bool> mbImageTrailActive;
	std::atomic<bool> mbImageTrailHistoryReady;
	std::atomic<bool> mbImageTrailHistoryNeedsClear;
	std::atomic<unsigned int> mlGxmSuppressedGuiDrawCount;
	std::atomic<unsigned int> mlGxmSuppressedGuiQuadCount;
	std::atomic<unsigned int> mlGxmLiveTextureCount;
	std::atomic<unsigned int> mlGxmLiveMeshCount;
	std::atomic<unsigned int> mlRendererListSetupUs;
	std::atomic<unsigned int> mlRendererLightListUs;
	std::atomic<unsigned int> mlRendererSolidUs;
	std::atomic<unsigned int> mlRendererSolidMaterialUs;
	std::atomic<unsigned int> mlRendererSolidLightSelectionUs;
	std::atomic<unsigned int> mlRendererSolidProgramChoiceUs;
	std::atomic<unsigned int> mlRendererSolidSetupUs;
	std::atomic<unsigned int> mlRendererSolidLightUploadUs;
	std::atomic<unsigned int> mlRendererSolidDrawUs;
	std::atomic<unsigned int> mlRendererSolidEmissionUs;
	std::atomic<unsigned int> mlRendererDecalUs;
	std::atomic<unsigned int> mlRendererTranslucentUs;
	std::atomic<unsigned int> mlRendererPostUs;
	std::atomic<unsigned int> mlRendererCompositePreFenceUs;
	std::atomic<unsigned int> mlRendererCompositeFenceUs;
	std::atomic<unsigned int> mlRendererSolidObjects;
	std::atomic<unsigned int> mlRendererTranslucentObjects;
	std::atomic<unsigned int> mlRendererVisibleLights;
	std::atomic<unsigned int> mlRendererSuppressedTranslucentObjects;
	std::atomic<unsigned int> mlRendererDirectLightObjects;
	std::atomic<unsigned int> mlRendererSuppressedDirectLightObjects;
	std::atomic<unsigned int> mlRendererFastLightMathObjects;
	std::atomic<unsigned int> mlRendererLodDecalCandidates;
	std::atomic<unsigned int> mlRendererLodDecalFaded;
	std::atomic<unsigned int> mlRendererLodDecalCulled;
	std::atomic<unsigned int> mlRendererLodParticleCandidates;
	std::atomic<unsigned int> mlRendererLodParticleFaded;
	std::atomic<unsigned int> mlRendererLodParticleCulled;
	std::atomic<unsigned int> mlWorldLogicSnapshotSequence;
	std::atomic<unsigned int> mlWorldPhysicsUs;
	std::atomic<unsigned int> mlWorldEntitiesUs;
	std::atomic<unsigned int> mlWorldParticlesUs;
	std::atomic<unsigned int> mlWorldLightsUs;
	std::atomic<unsigned int> mlWorldSoundsUs;
	std::atomic<unsigned int> mlWorldListenerUs;
	std::atomic<unsigned int> mlWorldActiveCount;
	std::atomic<unsigned int> mlWorldDynamicMeshCount;
	std::atomic<unsigned int> mlWorldParticleSystemCount;
	std::atomic<unsigned int> mlWorldLightCount;
	std::atomic<unsigned int> mlWorldSoundEntityCount;
	std::atomic<unsigned int> mlLogicTicks;
	std::atomic<unsigned int> mlLogicUpdateMicroseconds;
	std::atomic<unsigned int> mlLogicPreUpdateMicroseconds;
	std::atomic<unsigned int> mlLogicUpdatePhaseMicroseconds;
	std::atomic<unsigned int> mlLogicPostUpdateMicroseconds;
	std::atomic<unsigned int> mlLogicMaximumTickMicroseconds;
	std::atomic<unsigned int> mlLogicConfiguredHz;
	std::atomic<unsigned int> mlSoundUpdateCalls;
	std::atomic<unsigned int> mlSoundHandlerMicroseconds;
	std::atomic<unsigned int> mlSoundMusicMicroseconds;
	std::atomic<unsigned int> mlSoundLowLevelMicroseconds;
	std::atomic<unsigned int> mlSoundMaximumHandlerMicroseconds;
	std::atomic<unsigned int> mlSoundMaximumMusicMicroseconds;
	std::atomic<unsigned int> mlSoundMaximumLowLevelMicroseconds;
	std::atomic<unsigned int> mlSoundMaximumUpdateMicroseconds;
	std::atomic<unsigned int> mlSoundMaximumUpdateHandlerMicroseconds;
	std::atomic<unsigned int> mlSoundMaximumUpdateMusicMicroseconds;
	std::atomic<unsigned int> mlSoundMaximumUpdateLowLevelMicroseconds;
	std::atomic<unsigned int> mlPacingSleepCalls;
	std::atomic<unsigned int> mlPacingRequestedMicroseconds;
	std::atomic<unsigned int> mlPacingActualMicroseconds;
	std::atomic<unsigned int> mlPacingMaximumOversleepMicroseconds;
	std::atomic<unsigned int> mlPacingIdleSleepCalls;
	std::atomic<unsigned int> mlPacingIdleRequestedMicroseconds;
	std::atomic<unsigned int> mlPacingIdleActualMicroseconds;
	std::atomic<unsigned int> mlPacingIdleMaximumOversleepMicroseconds;
	std::atomic<unsigned int> mlEngineSequence;
	std::atomic<unsigned int> mlEngineIntervalMicroseconds;
	std::atomic<unsigned int> mlEngineOnDrawMicroseconds;
	std::atomic<unsigned int> mlEngineSceneRenderMicroseconds;
	std::atomic<unsigned int> mlEnginePostRenderMicroseconds;
	std::atomic<unsigned int> mlEngineFlushMicroseconds;
	std::atomic<unsigned int> mlEngineSwapMicroseconds;
	std::atomic<unsigned int> mlEnginePostSwapMicroseconds;
	std::atomic<unsigned int> mlEnginePhaseTotalMicroseconds;
	std::atomic<unsigned int> mlEngineLogicAccountedMicroseconds;
	std::atomic<unsigned int> mlEnginePacingAccountedMicroseconds;
	std::atomic<unsigned int> mlEngineKnownTotalMicroseconds;
	std::atomic<unsigned int> mlEngineUnattributedMicroseconds;
	std::atomic<unsigned int> mlEngineKnownExcessMicroseconds;
	std::atomic<unsigned int> mlLogicWindowSequence;
	std::atomic<unsigned int> mlLogicWindowFrames;
	std::atomic<unsigned int> mlLogicWindowTicks;
	std::atomic<unsigned int> mlLogicWindowMicroseconds;
	std::atomic<unsigned int> mlLogicWindowPreUpdateMicroseconds;
	std::atomic<unsigned int> mlLogicWindowUpdatePhaseMicroseconds;
	std::atomic<unsigned int> mlLogicWindowPostUpdateMicroseconds;
	std::atomic<unsigned int> mlLogicWindowMaximumFrameMicroseconds;
	std::atomic<unsigned int> mlLogicWindowMaximumTickMicroseconds;
	std::atomic<unsigned int> mlSoundWindowSnapshotSequence;
	std::atomic<unsigned int> mlSoundWindowPublicationSequence;
	std::atomic<unsigned int> mlSoundWindowMaximumFrameMicroseconds;
	std::atomic<unsigned int> mlSoundWindowMaximumFrameCalls;
	std::atomic<unsigned int> mlSoundWindowMaximumFrameHandlerMicroseconds;
	std::atomic<unsigned int> mlSoundWindowMaximumFrameMusicMicroseconds;
	std::atomic<unsigned int> mlSoundWindowMaximumFrameLowLevelMicroseconds;
	std::atomic<unsigned int> mlPhysicsWindowSnapshotSequence;
	std::atomic<unsigned int> mlPhysicsWindowPublicationSequence;
	std::atomic<unsigned int> mlPhysicsWindowFrames;
	std::atomic<unsigned int> mlPhysicsWindowUpdateMicroseconds;
	std::atomic<unsigned int> mlPhysicsWindowNewtonMicroseconds;
	std::atomic<unsigned int> mlPhysicsWindowCharacterMicroseconds;
	std::atomic<unsigned int> mlPhysicsWindowBodyMicroseconds;
	std::atomic<unsigned int> mlPhysicsWindowEngineOtherMicroseconds;
	std::atomic<unsigned int> mlPhysicsWindowRaycastEstimateMicroseconds;
	std::atomic<unsigned int> mlPhysicsWindowPeakUpdateMicroseconds;
	std::atomic<unsigned int> mlPhysicsWindowPeakRaycastEstimateMicroseconds;
	std::atomic<unsigned int> mlPhysicsWindowNewtonSteps;
	std::atomic<unsigned int> mlPhysicsWindowCharacterUpdates;
	std::atomic<unsigned int> mlPhysicsWindowBodyUpdates;
	std::atomic<unsigned int> mlPhysicsWindowRaycastCalls;
	std::atomic<unsigned int> mlPhysicsWindowRaycastOutermostCalls;
	std::atomic<unsigned int> mlPhysicsWindowRaycastSamples;
	std::atomic<unsigned int> mlTelemetrySequence;
	unsigned long long mlQueueWaitWindowSumUs;
	unsigned int mlQueueWaitWindowMaximumUs;
	unsigned int mlQueueWaitWindowSamples;
	unsigned int mlQueueWaitWindowBlockedSamples;
	unsigned int mlLogicWindowFrameAccumulator;
	unsigned int mlLogicWindowTickAccumulator;
	unsigned long long mlLogicWindowMicrosecondsAccumulator;
	unsigned long long mlLogicWindowPreUpdateMicrosecondsAccumulator;
	unsigned long long mlLogicWindowUpdatePhaseMicrosecondsAccumulator;
	unsigned long long mlLogicWindowPostUpdateMicrosecondsAccumulator;
	unsigned long long mlLogicWindowMaximumFrameMicrosecondsAccumulator;
	unsigned long long mlLogicWindowMaximumTickMicrosecondsAccumulator;
	unsigned long long mlSoundWindowMaximumFrameMicrosecondsAccumulator;
	unsigned int mlSoundWindowMaximumFrameCallsAccumulator;
	unsigned long long mlSoundWindowMaximumFrameHandlerMicrosecondsAccumulator;
	unsigned long long mlSoundWindowMaximumFrameMusicMicrosecondsAccumulator;
	unsigned long long mlSoundWindowMaximumFrameLowLevelMicrosecondsAccumulator;
	unsigned int mlPhysicsWindowFrameAccumulator;
	cVitaPhysicsUpdateDiagnostics mPhysicsWindowDiagnosticsAccumulator;
	unsigned long long mlPhysicsWindowPeakUpdateMicrosecondsAccumulator;
	unsigned long long mlPhysicsWindowPeakRaycastEstimateMicrosecondsAccumulator;
	std::mutex mStateMutex;
	std::string msMapName;
	cViewTelemetrySnapshot mViewTelemetry;
	bool mbScriptDebugOn;
	bool mbNewton30HzOn;
	bool mbFrameCapOn;
};

cLuxVitaDevLink::cLuxVitaDevLink()
	: iLuxUpdateable("VitaDevLink"), mpImpl(hplNew(cLuxVitaDevLinkImpl, ()))
{
	// The initial MainMenu container is entered before cEngine::Run broadcasts
	// OnStart.  Starting here lets diagnostics connect and stream the existing
	// log while the expensive menu map is still loading.  Start() is idempotent,
	// so the normal updater lifecycle remains the owner of the eventual stop.
	mpImpl->Start();
}

cLuxVitaDevLink::~cLuxVitaDevLink()
{
	hplDelete(mpImpl);
}

void cLuxVitaDevLink::OnStart()
{
	mpImpl->Start();
}

void cLuxVitaDevLink::OnExit()
{
	mpImpl->Stop();
}

void cLuxVitaDevLink::OnDraw(float afFrameTime)
{
	mpImpl->PublishFrame(afFrameTime);
}

void cLuxVitaDevLink::OnPostBufferSwap()
{
	mpImpl->ServiceScreenshot();
}

void cLuxVitaDevLink::Update(float afTimeStep)
{
	(void)afTimeStep;
	std::string mapName;
	cViewTelemetrySnapshot view;
	bool scriptDebugOn = false;
	bool newton30HzOn = false;
	bool frameCapOn = true;
	if(gpBase->mpEngine != NULL)
		frameCapOn = gpBase->mpEngine->GetMaxRenderFPS() > 0;
	if(gpBase->mpDebugHandler != NULL)
		scriptDebugOn = gpBase->mpDebugHandler->GetScriptDebugOn();
	if(gpBase->mpMapHandler != NULL)
	{
		cLuxMap* map = gpBase->mpMapHandler->GetCurrentMap();
		if(map != NULL)
		{
			mapName = map->GetName();
			iPhysicsWorld* physicsWorld = map->GetPhysicsWorld();
			newton30HzOn = physicsWorld != NULL &&
				physicsWorld->GetVitaNewton30HzDiagnosticsEnabled();
			iCharacterBody* body = gpBase->mpPlayer != NULL
				? gpBase->mpPlayer->GetCharacterBody() : NULL;
			cCamera* camera = gpBase->mpPlayer != NULL
				? gpBase->mpPlayer->GetCamera() : NULL;
			if(body != NULL && camera != NULL)
			{
				const cVector3f feet = body->GetFeetPosition();
				const cVector3f cameraPosition = camera->GetPosition();
				view.mfFeetX = feet.x;
				view.mfFeetY = feet.y;
				view.mfFeetZ = feet.z;
				view.mfCameraX = cameraPosition.x;
				view.mfCameraY = cameraPosition.y;
				view.mfCameraZ = cameraPosition.z;
				view.mfYaw = camera->GetYaw();
				view.mfPitch = camera->GetPitch();
				view.mfFOV = camera->GetFOV();
				view.mfRoll = camera->GetRoll();
				view.mbValid =
					std::isfinite(view.mfFeetX) &&
					std::isfinite(view.mfFeetY) &&
					std::isfinite(view.mfFeetZ) &&
					std::isfinite(view.mfCameraX) &&
					std::isfinite(view.mfCameraY) &&
					std::isfinite(view.mfCameraZ) &&
					std::isfinite(view.mfYaw) &&
					std::isfinite(view.mfPitch) &&
					std::isfinite(view.mfFOV) &&
					std::isfinite(view.mfRoll);
				if(!view.mbValid) view = cViewTelemetrySnapshot();
			}
		}
	}
	mpImpl->PublishRuntimeState(mapName, view, scriptDebugOn, newton30HzOn,
		frameCapOn);
	mpImpl->ServiceMainThreadCommands();
}

void cLuxVitaDevLink::OnPauseUpdate(float afTimeStep)
{
	Update(afTimeStep);
}

#endif
