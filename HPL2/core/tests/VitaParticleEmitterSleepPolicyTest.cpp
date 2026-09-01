/*
 * Focused host-runnable regression for particle-emitter sleeping on Vita.
 * The tiny model exercises the intended state transitions, while the source
 * checks keep the production integration tied to viewport acceptance rather
 * than render-list discovery.
 */

#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#ifndef HPL2_PARTICLE_EMITTER_SOURCE_PATH
#error "HPL2_PARTICLE_EMITTER_SOURCE_PATH must name ParticleEmitter.cpp"
#endif

#ifndef HPL2_PARTICLE_EMITTER_HEADER_PATH
#error "HPL2_PARTICLE_EMITTER_HEADER_PATH must name ParticleEmitter.h"
#endif

namespace
{
	int gFailures = 0;

	void Check(bool abCondition, const std::string& asMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << asMessage << "\n";
		++gFailures;
	}

	std::string ReadFile(const char* apPath)
	{
		std::ifstream file(apPath, std::ios::in | std::ios::binary);
		std::ostringstream stream;
		stream << file.rdbuf();
		return stream.str();
	}

	std::size_t CountOccurrences(const std::string& asText,
		const std::string& asNeedle)
	{
		std::size_t count = 0;
		std::size_t position = 0;
		while((position = asText.find(asNeedle, position)) !=
			std::string::npos)
		{
			++count;
			position += asNeedle.size();
		}
		return count;
	}

	struct cSleepState
	{
		cSleepState() : mlGrace(60 * 5), mlLastAcceptedFrame(-1) {}

		int mlGrace;
		int mlLastAcceptedFrame;
	};

	void AcceptViewport(cSleepState& aState, int alFrame,
		bool abDistanceFadeAccepted, unsigned int alLiveParticles)
	{
		(void)alLiveParticles;
		if(!abDistanceFadeAccepted) return;
		aState.mlLastAcceptedFrame = alFrame;
	}

	bool UpdateLogic(cSleepState& aState, int alFrame, bool abDying)
	{
		if(!abDying && alFrame != aState.mlLastAcceptedFrame)
		{
			if(aState.mlGrace <= 0) return false;
			--aState.mlGrace;
		}
		else if(aState.mlGrace < 10)
		{
			aState.mlGrace = 10;
		}
		return true;
	}

	void TestStateTransitions()
	{
		cSleepState state;
		Check(state.mlLastAcceptedFrame == -1 && state.mlGrace == 300,
			"a new emitter keeps the existing 300-tick warm-up grace and has no accepted viewport");
		Check(UpdateLogic(state, 0, false) && state.mlGrace == 299,
			"an emitter not accepted by a viewport spends one grace tick");

		state.mlGrace = 3;
		AcceptViewport(state, 7, true, 4);
		Check(UpdateLogic(state, 7, false) && state.mlGrace == 10,
			"an accepted viewport restores the existing ten-tick catch-up floor");
		Check(UpdateLogic(state, 7, false) && state.mlGrace == 10,
			"multiple catch-up logic ticks in one accepted frame stay awake");

		state.mlGrace = 2;
		AcceptViewport(state, 8, false, 4);
		Check(UpdateLogic(state, 8, false) && state.mlGrace == 1,
			"distance-fade rejection does not mark the emitter as accepted");

		state.mlGrace = 1;
		AcceptViewport(state, 9, true, 1);
		AcceptViewport(state, 9, false, 1);
		Check(UpdateLogic(state, 9, false) && state.mlGrace == 10,
			"one accepted viewport keeps a multi-viewport frame awake even if another rejects it");

		state.mlGrace = 0;
		AcceptViewport(state, 10, false, 1);
		Check(!UpdateLogic(state, 10, false) && state.mlGrace == 0,
			"an exhausted unseen emitter keeps the existing early-return sleep behavior");
		Check(UpdateLogic(state, 10, true) && state.mlGrace == 10,
			"a dying emitter remains awake so its live particles can finish");

		state.mlGrace = 0;
		AcceptViewport(state, 11, true, 0);
		Check(UpdateLogic(state, 11, false) && state.mlGrace == 10,
			"viewport acceptance is preserved for emitters with zero live particles");
	}

	void TestProductionIntegration()
	{
		const std::string source =
			ReadFile(HPL2_PARTICLE_EMITTER_SOURCE_PATH);
		const std::string header =
			ReadFile(HPL2_PARTICLE_EMITTER_HEADER_PATH);

		Check(!source.empty() && !header.empty(),
			"particle emitter source and header are readable");
		Check(CountOccurrences(header,
			"int mlLastViewportAcceptedFrame;") == 1,
			"the emitter owns one viewport-acceptance frame stamp");
		const std::size_t headerGuard = header.rfind(
			"#if defined(HPL2_VITA)",
			header.find("int mlLastViewportAcceptedFrame;"));
		const std::size_t headerStamp = header.find(
			"int mlLastViewportAcceptedFrame;");
		const std::size_t headerGuardEnd = header.find("#endif", headerStamp);
		Check(headerGuard != std::string::npos &&
			headerStamp != std::string::npos &&
			headerGuard < headerStamp && headerStamp < headerGuardEnd,
			"the extra frame stamp is Vita-only");
		Check(CountOccurrences(source,
			"mlLastViewportAcceptedFrame = -1;") == 1,
			"the viewport-acceptance stamp starts before any frame is seen");
		const std::size_t initialization = source.find(
			"mlLastViewportAcceptedFrame = -1;");
		const std::size_t initializationGuard = source.rfind(
			"#if defined(HPL2_VITA)", initialization);
		const std::size_t initializationGuardEnd = source.find(
			"#endif", initialization);
		Check(initializationGuard != std::string::npos &&
			initializationGuard < initialization &&
			initialization < initializationGuardEnd,
			"the new frame-stamp initialization changes only Vita objects");
		Check(source.find("mlSleepCount = 60*5;") != std::string::npos,
			"the existing 300-tick warm-up grace remains unchanged");
		const std::size_t logicBegin = source.find(
			"void iParticleEmitter::UpdateLogic(float afTimeStep)");
		const std::size_t logicEnd = source.find(
			"void iParticleEmitter::KillInstantly()", logicBegin);
		Check(logicBegin != std::string::npos &&
			logicEnd != std::string::npos && logicEnd > logicBegin,
			"the particle logic method can be isolated");
		if(logicBegin != std::string::npos && logicEnd != std::string::npos)
		{
			const std::string logic = source.substr(logicBegin,
				logicEnd - logicBegin);
			const std::size_t vitaGuard = logic.find(
				"#if defined(HPL2_VITA)");
			const std::size_t vitaFrame = logic.find(
				"lLastSleepVisibleFrame = mlLastViewportAcceptedFrame;");
			const std::size_t desktopGuard = logic.find("#else", vitaFrame);
			const std::size_t desktopFrame = logic.find(
				"lLastSleepVisibleFrame = mlRenderFrameCount;",
				desktopGuard);
			const std::size_t guardEnd = logic.find("#endif", desktopFrame);
			Check(vitaGuard != std::string::npos &&
				vitaGuard < vitaFrame && vitaFrame < desktopGuard &&
				desktopGuard < desktopFrame && desktopFrame < guardEnd,
				"Vita sleeping uses viewport acceptance while desktop keeps its render-list behavior");
			Check(logic.find("iRenderer::GetRenderFrameCount() != "
				"lLastSleepVisibleFrame") != std::string::npos,
				"sleeping compares the current frame against the platform-selected visibility stamp");
			Check(logic.find("!= mlRenderFrameCount") == std::string::npos,
				"Vita sleeping cannot directly fall back to the inherited stamp");
			Check(logic.find("if(IsDying()==false") != std::string::npos &&
				logic.find("if(mlSleepCount <= 0)return;") !=
					std::string::npos &&
				logic.find("if(mlSleepCount<10) mlSleepCount =10;") !=
					std::string::npos,
				"dying, exhausted-grace, and catch-up behavior remain in place");
		}

		const std::size_t viewportBegin = source.find(
			"bool iParticleEmitter::UpdateGraphicsForViewport(");
		const std::size_t viewportEnd = source.find(
			"iVertexBuffer* iParticleEmitter::GetVertexBuffer()",
			viewportBegin);
		Check(viewportBegin != std::string::npos &&
			viewportEnd != std::string::npos && viewportEnd > viewportBegin,
			"the viewport update method can be isolated");
		if(viewportBegin != std::string::npos &&
			viewportEnd != std::string::npos)
		{
			const std::string viewport = source.substr(viewportBegin,
				viewportEnd - viewportBegin);
			const std::size_t rejection = viewport.find(
				"if(colorMul.a <= 0)");
			const std::size_t rejectedReturn = viewport.find(
				"return false;", rejection);
			const std::size_t acceptance = viewport.find(
				"mlLastViewportAcceptedFrame = "
				"iRenderer::GetRenderFrameCount();");
			const std::size_t rendering = viewport.find("// RENDERING");
			const std::size_t acceptanceGuard = viewport.rfind(
				"#if defined(HPL2_VITA)", acceptance);
			const std::size_t acceptanceGuardEnd = viewport.find(
				"#endif", acceptance);
			Check(rejection != std::string::npos &&
				rejectedReturn != std::string::npos &&
				acceptance != std::string::npos &&
				acceptance > rejectedReturn && acceptance < rendering,
				"the frame is accepted only after distance-fade rejection and before particle-count-dependent rendering");
			Check(acceptanceGuard != std::string::npos &&
				acceptanceGuard > rejectedReturn &&
				acceptanceGuard < acceptance &&
				acceptance < acceptanceGuardEnd,
				"viewport acceptance changes only the Vita path");
			Check(CountOccurrences(viewport,
				"mlLastViewportAcceptedFrame =") == 1,
				"no rejected or secondary viewport path rewrites the acceptance stamp");
		}
	}
}

int main()
{
	TestStateTransitions();
	TestProductionIntegration();

	if(gFailures != 0)
	{
		std::cerr << "VitaParticleEmitterSleepPolicyTest: " <<
			gFailures << " failure(s)\n";
		return 1;
	}

	std::cout << "VitaParticleEmitterSleepPolicyTest: passed\n";
	return 0;
}
