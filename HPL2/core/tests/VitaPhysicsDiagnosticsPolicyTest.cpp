#include "physics/VitaPhysicsDiagnosticsPolicy.h"
#include "physics/VitaNewtonIdleStepPolicy.h"
#include "physics/VitaNewtonThreadPolicy.h"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>

#ifndef HPL2_PHYSICS_WORLD_SOURCE_PATH
#error HPL2_PHYSICS_WORLD_SOURCE_PATH must name PhysicsWorld.cpp
#endif
#ifndef HPL2_PHYSICS_NEWTON_SOURCE_PATH
#error HPL2_PHYSICS_NEWTON_SOURCE_PATH must name PhysicsWorldNewton.cpp
#endif
#ifndef HPL2_WORLD_SOURCE_PATH
#error HPL2_WORLD_SOURCE_PATH must name World.cpp
#endif
#ifndef HPL2_DEVLINK_SOURCE_PATH
#error HPL2_DEVLINK_SOURCE_PATH must name LuxVitaDevLink.cpp
#endif

namespace {
bool Expect(bool condition, const char* message)
{
	if(condition) return true;
	std::cerr << "FAIL: " << message << '\n';
	return false;
}

std::string ReadFile(const char* path)
{
	std::ifstream stream(path, std::ios::in | std::ios::binary);
	std::ostringstream contents;
	contents << stream.rdbuf();
	return contents.str();
}

bool Contains(const std::string& text, const char* token)
{
	return text.find(token) != std::string::npos;
}

std::string CorePathFromNewtonSource(const char* suffix)
{
	const std::string path = HPL2_PHYSICS_NEWTON_SOURCE_PATH;
	const std::string marker = "sources/impl/PhysicsWorldNewton.cpp";
	const std::size_t position = path.rfind(marker);
	if(position == std::string::npos) return std::string();
	return path.substr(0, position) + suffix;
}
}

int main()
{
	using hpl::cVitaPhysicsUpdateDiagnostics;
	bool ok = true;
	ok &= Expect(hpl::kVitaNewtonApplicationCpuCores == 3 &&
		hpl::kVitaNewtonRequestedWorkerThreads == 1,
		"Vita Newton should use the measured inline path");
	ok &= Expect(hpl::ResolveVitaNewtonWorkerThreads(0) == 1 &&
		hpl::ResolveVitaNewtonWorkerThreads(1) == 1 &&
		hpl::ResolveVitaNewtonWorkerThreads(2) == 1 &&
		hpl::ResolveVitaNewtonWorkerThreads(3) == 1 &&
		hpl::ResolveVitaNewtonWorkerThreads(64) == 1,
		"Vita Newton worker policy should remain on the inline path");
	ok &= Expect(hpl::kVitaNewtonIdleMaintenanceIntervalTicks == 15 &&
		hpl::kVitaNewtonIdleMaintenanceResetTicks == 14 &&
		hpl::VitaNewtonBodyRequiresStep(true, false) &&
		hpl::VitaNewtonBodyRequiresStep(false, true) &&
		!hpl::VitaNewtonBodyRequiresStep(false, false) &&
		hpl::VitaNewtonIdleStepDue(true, 14) &&
		hpl::VitaNewtonIdleStepDue(false, 0) &&
		!hpl::VitaNewtonIdleStepDue(false, 14) &&
		hpl::VitaNewtonNextIdleMaintenanceCountdown(true, 0) == 14 &&
		hpl::VitaNewtonNextIdleMaintenanceCountdown(false, 14) == 13 &&
		hpl::VitaNewtonNextIdleMaintenanceCountdown(false, 0) == 0,
		"sleeping rigid worlds should retain a bounded four-Hz maintenance solve");
	int idleCountdown = 0;
	int idleSteps = 0;
	for(int tick = 0; tick < 30; ++tick)
	{
		const bool step = hpl::VitaNewtonIdleStepDue(false, idleCountdown);
		if(step) ++idleSteps;
		idleCountdown = hpl::VitaNewtonNextIdleMaintenanceCountdown(
			step, idleCountdown);
	}
	ok &= Expect(idleSteps == 2 && idleCountdown == 0,
		"thirty sleeping ticks should run exactly two maintenance solves");
	cVitaPhysicsUpdateDiagnostics sample;
	ok &= Expect(sample.mlUpdateMicroseconds == 0 &&
		sample.mlRaycastCalls == 0 && sample.mlRaycastSampledCalls == 0,
		"default diagnostics must be empty");
	sample.mlUpdateMicroseconds = 100;
	sample.mlNewtonMicroseconds = 40;
	sample.mlCharacterMicroseconds = 20;
	sample.mlBodyMicroseconds = 10;
	sample.mlRaycastSampleMicroseconds = 40;
	sample.mlRaycastCalls = 10;
	sample.mlRaycastOutermostCalls = 10;
	sample.mlRaycastSampledCalls = 2;
	ok &= Expect(sample.GetEngineOtherMicroseconds() == 30,
		"engine remainder must exclude disjoint measured work");
	ok &= Expect(sample.GetEstimatedRaycastMicroseconds() == 200,
		"sampled ray timing must scale by exact call/sample counts");
	sample.mlNewtonMicroseconds = 80;
	ok &= Expect(sample.GetEngineOtherMicroseconds() == 0,
		"timer jitter must clamp the engine remainder");

	cVitaPhysicsUpdateDiagnostics sum;
	sum.mlUpdateMicroseconds = std::numeric_limits<uint64_t>::max() - 4;
	sum.mlRaycastCalls = std::numeric_limits<uint32_t>::max() - 1;
	cVitaPhysicsUpdateDiagnostics add;
	add.mlUpdateMicroseconds = 10;
	add.mlRaycastCalls = 5;
	sum.Accumulate(add);
	ok &= Expect(sum.mlUpdateMicroseconds ==
		std::numeric_limits<uint64_t>::max() && sum.mlRaycastCalls ==
		std::numeric_limits<uint32_t>::max(),
		"diagnostic windows must saturate instead of wrapping");
	ok &= Expect(hpl::kVitaPhysicsRaycastTimingSampleStride == 8u,
		"ray timing must use two timer reads per eight outermost calls");
	cVitaPhysicsUpdateDiagnostics extremeScale;
	extremeScale.mlRaycastSampleMicroseconds =
		std::numeric_limits<uint64_t>::max();
	extremeScale.mlRaycastCalls = std::numeric_limits<uint32_t>::max();
	extremeScale.mlRaycastOutermostCalls =
		std::numeric_limits<uint32_t>::max();
	extremeScale.mlRaycastSampledCalls =
		std::numeric_limits<uint32_t>::max();
	ok &= Expect(extremeScale.GetEstimatedRaycastMicroseconds() ==
		std::numeric_limits<uint64_t>::max(),
		"fractional ray scaling must remain overflow-safe at integer limits");

	const std::string physics = ReadFile(HPL2_PHYSICS_WORLD_SOURCE_PATH);
	const std::string newton = ReadFile(HPL2_PHYSICS_NEWTON_SOURCE_PATH);
	const std::string body = ReadFile(CorePathFromNewtonSource(
		"sources/impl/PhysicsBodyNewton.cpp").c_str());
	const std::string material = ReadFile(CorePathFromNewtonSource(
		"sources/impl/PhysicsMaterialNewton.cpp").c_str());
	const std::string joint = ReadFile(CorePathFromNewtonSource(
		"include/impl/PhysicsJointNewton.h").c_str());
	const std::string slider = ReadFile(CorePathFromNewtonSource(
		"sources/impl/PhysicsJointSliderNewton.cpp").c_str());
	const std::string screw = ReadFile(CorePathFromNewtonSource(
		"sources/impl/PhysicsJointScrewNewton.cpp").c_str());
	const std::string dependencyPatch = ReadFile(CorePathFromNewtonSource(
		"cmake/PatchLegacyDependenciesVita.cmake").c_str());
	const std::string world = ReadFile(HPL2_WORLD_SOURCE_PATH);
	const std::string devlink = ReadFile(HPL2_DEVLINK_SOURCE_PATH);
	const std::string vitaRendererPath = CorePathFromNewtonSource(
		"sources/graphics/RendererVitaForward.cpp");
	const std::string vitaGraphicsPath = CorePathFromNewtonSource(
		"sources/impl/LowLevelGraphicsVitaGxm.cpp");
	const std::string particleEmitterPath = CorePathFromNewtonSource(
		"sources/scene/ParticleEmitter.cpp");
	const std::string vitaRenderer = ReadFile(vitaRendererPath.c_str());
	const std::string vitaGraphics = ReadFile(vitaGraphicsPath.c_str());
	const std::string particleEmitter = ReadFile(particleEmitterPath.c_str());
	ok &= Expect(Contains(physics,
		"#if defined(HPL2_VITA) && defined(HPL2_VITA_DEBUG_DIAGNOSTICS)"),
		"physics timers must be absent from desktop and release builds");
	const std::size_t updateStart = physics.find(
		"void iPhysicsWorld::Update(float afTimeStep)");
	const std::size_t consumeStart = physics.find(
		"void iPhysicsWorld::ConsumeVitaUpdateDiagnostics");
	ok &= Expect(updateStart != std::string::npos &&
		consumeStart != std::string::npos && consumeStart > updateStart &&
		physics.substr(updateStart, consumeStart - updateStart).find(
			"mVitaLastUpdateDiagnostics.Reset()") == std::string::npos,
		"pre-physics game raycasts must survive until scene consumption");
	ok &= Expect(Contains(physics, "ConsumeVitaUpdateDiagnostics") &&
		Contains(physics, "mVitaLastUpdateDiagnostics.Reset();"),
		"scene consumption must reset the interval transactionally");
	ok &= Expect(Contains(newton, "AddVitaNewtonUpdateDiagnostics(") &&
		Contains(newton, "const SceUInt64 lNewtonStart") &&
		Contains(newton, "BeginVitaRaycastDiagnostics()") &&
		Contains(newton, "EndVitaRaycastDiagnostics(bSampleRaycast"),
		"Newton and sampled outermost ray boundaries must stay instrumented");
	ok &= Expect(Contains(newton,
		"NewtonSetThreadsCount(mpNewtonWorld, lRequestedThreads)") &&
		Contains(newton, "NewtonGetThreadsCount(mpNewtonWorld)") &&
		Contains(newton, "[vita-physics] Newton workers requested=%d active=%d") &&
		Contains(newton, "mfMaxTimeStep = 1.0f/60.0f") &&
		Contains(newton, "VitaNewtonBodyRequiresStep(") &&
		Contains(newton, "VitaNewtonIdleStepDue(") &&
		Contains(newton, "pBody->GetEnabled()") &&
		Contains(newton, "pBody->HasVitaNewtonWorkPending()") &&
		Contains(newton, "ClearVitaNewtonWorkPending()") &&
		Contains(body, "mbVitaNewtonWorkPending = true") &&
		Contains(body, "Enable();"),
		"Vita must keep 60 Hz awake-body physics and gate only sleeping-world maintenance");
	ok &= Expect(Contains(body, "mbVitaDeferredTransform = true") &&
		Contains(body, "FlushVitaDeferredTransform()") &&
		Contains(body, "const bool bUseCallback = mbUseCallback") &&
		Contains(body, "mbUseCallback = false") &&
		Contains(body, "mbUseCallback = bUseCallback") &&
		!Contains(body, "mbVitaUseTransformCallback") &&
		Contains(body, "const cPlanef* pSurfacePlane") &&
		!Contains(body, "static cPlanef gSurfacePlane"),
		"deferred scene propagation must globally suppress recursive Newton writes and avoid shared buoyancy state");
	ok &= Expect(!Contains(material,
		"cNewtonLockBodyUntilReturn criticalLock1") &&
		!Contains(material,
		"NewtonWorldCriticalSectionLock (NewtonBodyGetWorld (pBody1))") &&
		Contains(material, "cNewtonLockBodyUntilReturn criticalLock(apBody1)"),
		"material callbacks must take Newton's world lock exactly once");
	ok &= Expect(Contains(joint,
		"NewtonWorldCriticalSectionLock(pJointData->mpNewtonWorld)") &&
		Contains(joint,
		"NewtonWorldCriticalSectionUnlock(pJointData->mpNewtonWorld)"),
		"Vita custom-joint client state must be serialized across Newton workers");
	ok &= Expect(Contains(joint,
		"class cVitaNewtonJointCallbackCriticalSection") &&
		Contains(joint, "NewtonWorldCriticalSectionLock(mpWorld)") &&
		Contains(joint, "NewtonWorldCriticalSectionUnlock(mpWorld)") &&
		Contains(slider,
			"cVitaNewtonJointCallbackCriticalSection callbackCriticalSection") &&
		Contains(slider, "pSliderJoint->mpNewtonWorld") &&
		Contains(screw,
			"cVitaNewtonJointCallbackCriticalSection callbackCriticalSection") &&
		Contains(screw, "pScrewJoint->mpNewtonWorld"),
		"Vita native slider and screw callbacks must serialize HPL limit state across Newton workers");
	ok &= Expect(Contains(dependencyPatch, "sem_init(&m_workSemaphore") &&
		Contains(dependencyPatch, "sem_wait(&m_workSemaphore)") &&
		Contains(dependencyPatch, "sem_post(&m_workSemaphore)") &&
		Contains(dependencyPatch, "sem_destroy(&m_workSemaphore)") &&
		Contains(dependencyPatch,
			"pthread_attr_setstacksize(&workerAttributes, workerStackSize)") &&
		Contains(dependencyPatch,
			"const size_t workerStackSize = 256 * 1024") &&
		Contains(dependencyPatch, "__sync_lock_release((int32_t*)spin)") &&
		Contains(dependencyPatch, "__sync_synchronize();"),
		"Vita Newton workers must block while idle, have safe stacks, and publish results with ARM memory ordering");
	ok &= Expect(Contains(world,
		"mpPhysicsWorld->ConsumeVitaUpdateDiagnostics(aPhysicsDiagnostics)"),
		"world aggregation must retain rays outside physics Update");
	ok &= Expect(Contains(devlink, "AddPhysicsWindowFrame(physicsDiagnostics)") &&
		Contains(devlink, "PublishPhysicsWindowSnapshot()") &&
		Contains(devlink, "\\\"physics_us\\\"") &&
		Contains(devlink, "\\\"raycast_samples\\\"") &&
		Contains(devlink, "asCommand == \"PHYSICS 30\"") &&
		Contains(devlink, "asCommand == \"PHYSICS 60\"") &&
		Contains(devlink, "\\\"newton_hz\\\":%u") &&
		Contains(devlink, "GetVitaNewton30HzDiagnosticsEnabled()"),
		"DevLink must publish coherent one-second windows and sample coverage");
	ok &= Expect(Contains(devlink, "asCommand == \"TRANSLUCENT ON\"") &&
		Contains(devlink, "asCommand == \"TRANSLUCENT OFF\"") &&
		Contains(devlink, "asCommand == \"GUI ON\"") &&
		Contains(devlink, "asCommand == \"GUI OFF\"") &&
		Contains(devlink, "asCommand == \"DIRECTLIGHT ON\"") &&
		Contains(devlink, "asCommand == \"DIRECTLIGHT OFF\"") &&
		Contains(devlink, "asCommand == \"LIGHTMATH ON\"") &&
		Contains(devlink, "asCommand == \"LIGHTMATH OFF\"") &&
		Contains(devlink, "asCommand == \"LOD ON\"") &&
		Contains(devlink, "asCommand == \"LOD OFF\"") &&
		Contains(devlink,
			"SetTranslucentRenderingEnabledForDiagnostics") &&
		Contains(devlink, "SetGuiRenderingEnabledForDiagnostics") &&
		Contains(devlink,
			"SetDirectLightEvaluationEnabledForDiagnostics") &&
		Contains(devlink, "SetFastLightMathEnabledForDiagnostics") &&
		Contains(devlink, "SetSelectiveLodEnabledForDiagnostics") &&
		Contains(devlink, "\\\"render_ab\\\"") &&
		Contains(devlink, "\\\"gui_skipped_quads\\\"") &&
		Contains(devlink, "\\\"direct_light_suppressed\\\"") &&
		Contains(devlink, "\\\"fast_light_math_available\\\"") &&
		Contains(devlink, "\\\"fast_light_math_objects\\\"") &&
		Contains(devlink, "\\\"selective_lod\\\"") &&
		Contains(devlink, "\\\"lod_decal_candidates\\\"") &&
		Contains(devlink, "\\\"lod_particle_culled\\\""),
		"DevLink must expose bounded renderer A/B controls and label their state");
	ok &= Expect(Contains(devlink, "asCommand == \"FRAMECAP ON\"") &&
		Contains(devlink, "asCommand == \"FRAMECAP OFF\"") &&
		Contains(devlink, "SetMaxRenderFPS(enable ? 30 : 0)") &&
		Contains(devlink, "\\\"frame_cap\\\":%s"),
		"DevLink must independently toggle and label the diagnostics-only 30 FPS render cap");
	ok &= Expect(Contains(vitaRenderer,
		"mbTranslucentRenderingEnabledForDiagnostics(true)") &&
		Contains(vitaRenderer,
			"mbDirectLightEvaluationEnabledForDiagnostics(true)") &&
		Contains(vitaRenderer,
			"mbFastLightMathEnabledForDiagnostics(false)") &&
		Contains(vitaRenderer, "mpForwardFastLightMathProgram") &&
		Contains(vitaRenderer,
			"#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)\n\t\tif(!mbTranslucentRenderingEnabledForDiagnostics)") &&
		Contains(vitaRenderer,
			"#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)\n\t\tif(lActiveLightCount > 0)") &&
		Contains(vitaGraphics, "mbGuiRenderingEnabledForDiagnostics(true)") &&
		Contains(vitaGraphics,
			"#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)\n\t\tif(!mbGuiRenderingEnabledForDiagnostics)"),
		"shipping renderer controls default on, fast light math defaults to the current path, and all remain diagnostics-only");
	const std::size_t particleViewportUpdate = vitaRenderer.find(
		"pObject->UpdateGraphicsForViewport(");
	const std::size_t particleLodEvaluation = vitaRenderer.find(
		"EvaluateSelectiveLodForDiagnostics(pObject,",
		particleViewportUpdate == std::string::npos ? 0 : particleViewportUpdate);
	ok &= Expect(Contains(vitaRenderer,
		"mbSelectiveLodEnabledForDiagnostics(false)") &&
		Contains(vitaRenderer, "pObject->IsStatic()") &&
		Contains(vitaRenderer, "HasAuthoredDistanceFade()") &&
		Contains(vitaRenderer, "GetVitaRendererLifetimeId()") &&
		Contains(vitaRenderer, "mSelectiveLodHistory.clear()") &&
		particleViewportUpdate != std::string::npos &&
		particleLodEvaluation != std::string::npos &&
		particleViewportUpdate < particleLodEvaluation &&
		Contains(particleEmitter, "GetFadeAtDistance()"),
		"selective LOD must default off, preserve authored fades, and run after particle viewport bookkeeping");

	char fragment[1024];
	const unsigned int maximum = std::numeric_limits<unsigned int>::max();
	const int fragmentLength = std::snprintf(fragment, sizeof(fragment),
		"\"physics_us\":{\"sequence\":%u,\"frames\":%u,"
		"\"update\":%u,\"newton\":%u,\"characters\":%u,"
		"\"bodies\":%u,\"engine_other\":%u,"
		"\"raycast_estimate\":%u,\"peak_update\":%u,"
		"\"peak_raycast_estimate\":%u,\"newton_steps\":%u,"
		"\"character_updates\":%u,\"body_updates\":%u,"
		"\"raycast_calls\":%u,\"raycast_outermost_calls\":%u,"
		"\"raycast_samples\":%u,"
		"\"raycast_sample_stride\":8},",
		maximum, maximum, maximum, maximum, maximum, maximum, maximum,
		maximum, maximum, maximum, maximum, maximum, maximum, maximum,
		maximum, maximum);
	// The immediately preceding full-format audit measured 4,019 bytes with
	// every numeric/map field maximized. Account explicitly for additions since
	// that audit: the physics window and renderer A/B state including LOD.
	const std::size_t previousWorstCaseBytes = 4019u;
	char renderFragment[1024];
	const int renderFragmentLength = std::snprintf(renderFragment,
		sizeof(renderFragment),
		"\"render_ab\":{\"scene_width\":%u,\"scene_height\":%u,"
		"\"translucent\":false,\"gui\":false,\"direct_light\":false,"
		"\"fast_light_math\":false,\"fast_light_math_available\":false,"
		"\"selective_lod\":false,"
		"\"lod_decal_candidates\":%u,\"lod_decal_faded\":%u,"
		"\"lod_decal_culled\":%u,"
		"\"lod_particle_candidates\":%u,\"lod_particle_faded\":%u,"
		"\"lod_particle_culled\":%u,"
		"\"translucent_suppressed\":%u,"
		"\"direct_light_objects\":%u,"
		"\"direct_light_suppressed\":%u,"
		"\"fast_light_math_objects\":%u,"
		"\"gui_skipped_draws\":%u,\"gui_skipped_quads\":%u},",
		maximum, maximum, maximum, maximum, maximum, maximum, maximum,
		maximum, maximum, maximum, maximum, maximum, maximum, maximum);
	const std::size_t outboundBufferBytes = 6144u;
	ok &= Expect(fragmentLength > 0 && renderFragmentLength > 0 &&
		previousWorstCaseBytes + static_cast<std::size_t>(fragmentLength) +
			static_cast<std::size_t>(renderFragmentLength) + 1u <
			outboundBufferBytes,
		"worst-case telemetry must retain fixed-buffer headroom");
	ok &= Expect(Contains(devlink, "kMaximumOutboundLineBytes = 6144u"),
		"DevLink buffer size must match the worst-case audit");

	if(!ok) return 1;
	std::cout << "Vita physics diagnostics tests passed; telemetry headroom "
		<< outboundBufferBytes - previousWorstCaseBytes -
			static_cast<std::size_t>(fragmentLength) -
			static_cast<std::size_t>(renderFragmentLength) - 1u << " bytes.\n";
	return 0;
}
