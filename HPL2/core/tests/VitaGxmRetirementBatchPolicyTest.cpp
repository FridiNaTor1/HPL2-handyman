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

#include "impl/VitaGxmRetirementBatchPolicy.h"

#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {
	int gFailures = 0;

	void Check(bool abCondition, const char* apMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << apMessage << '\n';
		++gFailures;
	}

	std::string ReadFile(const char* apPath)
	{
		std::ifstream input(apPath, std::ios::in | std::ios::binary);
		std::ostringstream contents;
		contents << input.rdbuf();
		return contents.str();
	}

	std::string FunctionBody(const std::string& aSource,
		const char* apFunction, const char* apNextFunction)
	{
		const std::string::size_type begin = aSource.find(apFunction);
		if(begin == std::string::npos) return std::string();
		const std::string::size_type end = aSource.find(apNextFunction, begin);
		if(end == std::string::npos) return std::string();
		return aSource.substr(begin, end - begin);
	}

	void TestPolicy()
	{
		hpl::cVitaGxmRetirementBatchPolicy policy;
		bool needsIdle = true;
		Check(!policy.IsScopeActive(), "a fresh policy has no active scope");
		Check(!policy.CanRetireWithoutIdleWait(),
			"standalone retirement always waits");
		Check(!policy.EndScope(), "scope underflow is rejected");

		Check(policy.BeginScope(needsIdle) && needsIdle,
			"the outer scope requests one initial idle point");
		Check(policy.GetScopeDepthForTest() == 1,
			"the outer scope records depth one");
		Check(!policy.CanRetireWithoutIdleWait(),
			"entering a scope alone does not prove GPU idleness");

		policy.MarkIdle();
		Check(policy.CanRetireWithoutIdleWait(),
			"a completed idle wait covers following retirements");
		needsIdle = true;
		Check(policy.BeginScope(needsIdle) && !needsIdle,
			"a nested scope shares the outer idle point");
		Check(policy.GetScopeDepthForTest() == 2 &&
			policy.CanRetireWithoutIdleWait(),
			"nesting preserves the idle proof");

		policy.InvalidateIdle();
		Check(!policy.CanRetireWithoutIdleWait(),
			"new GPU work invalidates the shared proof");
		needsIdle = true;
		Check(policy.BeginScope(needsIdle) && !needsIdle,
			"nesting does not falsely recreate an invalid proof");
		policy.MarkIdle();
		Check(policy.CanRetireWithoutIdleWait(),
			"a later standalone wait refreshes the active batch");

		Check(policy.EndScope() && policy.EndScope(),
			"nested scopes unwind successfully");
		Check(policy.GetScopeDepthForTest() == 1 &&
			policy.CanRetireWithoutIdleWait(),
			"the outer scope retains the refreshed proof");
		Check(policy.EndScope(), "the outer scope closes successfully");
		Check(!policy.IsScopeActive() &&
			!policy.CanRetireWithoutIdleWait(),
			"closing the outer scope restores standalone behavior");
	}

	void TestSourceWiring()
	{
		const std::string context = ReadFile(
			HPL2_VITA_GXM_CONTEXT_SOURCE_PATH);
		const std::string lowLevel = ReadFile(
			HPL2_VITA_GXM_LOW_LEVEL_SOURCE_PATH);
		const std::string lowLevelHeader = ReadFile(
			HPL2_LOW_LEVEL_GRAPHICS_HEADER_PATH);
		const std::string map = ReadFile(HPL2_LUX_MAP_SOURCE_PATH);
		const std::string mapHandler = ReadFile(
			HPL2_LUX_MAP_HANDLER_SOURCE_PATH);
		Check(!context.empty() && !lowLevel.empty() &&
			!lowLevelHeader.empty() && !map.empty() && !mapHandler.empty(),
			"all retirement wiring sources are readable");

		const std::string textureDestroy = FunctionBody(context,
			"bool cVitaGxmContext::DestroyTexture2D",
			"bool cVitaGxmContext::RetireTexture2D");
		const std::string meshDestroy = FunctionBody(context,
			"bool cVitaGxmContext::DestroyForwardMesh",
			"bool cVitaGxmContext::RetireForwardMesh");
		Check(textureDestroy.find("PrepareImmediateRetirement();") !=
			std::string::npos &&
			textureDestroy.find("sceGxmFinish") == std::string::npos,
			"immediate texture destruction uses the shared idle gate");
		Check(meshDestroy.find("PrepareImmediateRetirement();") !=
			std::string::npos &&
			meshDestroy.find("sceGxmFinish") == std::string::npos,
			"immediate forward-mesh destruction uses the shared idle gate");
		const std::string textureRetire = FunctionBody(context,
			"bool cVitaGxmContext::RetireTexture2D",
			"bool cVitaGxmContext::ExchangeTexture2DStorage");
		const std::string meshRetire = FunctionBody(context,
			"bool cVitaGxmContext::RetireForwardMesh",
			"bool cVitaGxmContext::DrawTexturedMesh");
		Check(textureRetire.find(
			"if(!mbFrameActive) return DestroyTexture2D(aTexture);") !=
			std::string::npos &&
			textureRetire.find("mpDeferredTextureRetirements") !=
			std::string::npos,
			"in-frame textures retain their deferred retirement path");
		Check(meshRetire.find(
			"if(!mbFrameActive) return DestroyForwardMesh(aMesh);") !=
			std::string::npos &&
			meshRetire.find("mpDeferredForwardMeshRetirements") !=
			std::string::npos,
			"in-frame meshes retain their deferred retirement path");

		const std::string batchBegin = FunctionBody(context,
			"bool cVitaGxmContext::BeginRetirementBatch",
			"bool cVitaGxmContext::EndRetirementBatch");
		Check(batchBegin.find("sceGxmFinish(mpContext)") !=
			std::string::npos &&
			batchBegin.find("mRetirementBatchPolicy.MarkIdle()") !=
			std::string::npos &&
			batchBegin.find("RetryDeferredTextureRetirements") !=
			std::string::npos &&
			batchBegin.find("RetryDeferredForwardMeshRetirements") !=
			std::string::npos,
			"the outer scope idles once and drains both deferred queues");
		const std::string immediateGate = FunctionBody(context,
			"void cVitaGxmContext::PrepareImmediateRetirement",
			"bool cVitaGxmContext::RegisterFrameBufferResource");
		Check(immediateGate.find(
			"CanRetireWithoutIdleWait()) return;") != std::string::npos &&
			immediateGate.find("sceGxmFinish(mpContext)") !=
			std::string::npos &&
			immediateGate.find("mRetirementBatchPolicy.MarkIdle()") !=
			std::string::npos,
			"standalone retirement waits and refreshes only an active batch");
		Check(context.find("mRetirementBatchPolicy.InvalidateIdle();") !=
			std::string::npos,
			"opening a new native frame invalidates the idle proof");

		Check(lowLevel.find(
			"cLowLevelGraphicsVitaGxm::BeginResourceRetirementBatch") !=
			std::string::npos &&
			lowLevel.find("mGxmContext.BeginRetirementBatch()") !=
			std::string::npos &&
			lowLevel.find("mGxmContext.EndRetirementBatch()") !=
			std::string::npos,
			"the optional low-level contract reaches the GXM context");
		Check(lowLevelHeader.find(
			"class cLowLevelGraphicsResourceRetirementScope") !=
			std::string::npos &&
			lowLevelHeader.find("BeginResourceRetirementBatch()") !=
			std::string::npos &&
			lowLevelHeader.find("EndResourceRetirementBatch()") !=
			std::string::npos,
			"the engine exposes a scoped optional retirement contract");

		const std::string::size_type mapDestructor = map.find(
			"cLuxMap::~cLuxMap()");
		const std::string::size_type mapScope = map.find(
			"cLowLevelGraphicsResourceRetirementScope retirementScope",
			mapDestructor);
		const std::string::size_type mapEntities = map.find(
			"STLDeleteAll(mlstTimers)", mapDestructor);
		const std::string::size_type mapWorld = map.find(
			"DestroyWorld(mpWorld)", mapDestructor);
		Check(mapDestructor != std::string::npos &&
			mapScope != std::string::npos && mapScope < mapEntities &&
			mapScope < mapWorld,
			"the complete Lux map destructor is covered by the scope");
		const std::string::size_type transitionScope = mapHandler.find(
			"cLowLevelGraphicsResourceRetirementScope retirementScope",
			mapHandler.find("void cLuxMapHandler::CheckMapChange"));
		const std::string::size_type transitionCache = mapHandler.find(
			"DestroyDataCache();", transitionScope);
		const std::string::size_type transitionMap = mapHandler.find(
			"DestroyMap(pLastMap, false);", transitionScope);
		const std::string::size_type transitionParticle = mapHandler.find(
			"GetParticleManager()->DestroyUnused(0);", transitionScope);
		const std::string::size_type transitionSound = mapHandler.find(
			"GetSoundManager()->DestroyUnused(0);", transitionScope);
		const std::string::size_type transitionEnd = mapHandler.find(
			"\n\t\t}\n#endif", transitionSound);
		const std::string::size_type destinationLoad = mapHandler.find(
			"cLuxMap *pMap = LoadMap", transitionScope);
		Check(transitionScope != std::string::npos &&
			transitionScope < transitionCache && transitionCache < transitionMap &&
			transitionMap < transitionParticle &&
			transitionParticle < transitionSound &&
			transitionSound < transitionEnd && transitionEnd < destinationLoad,
			"the Vita transition batches adjacent retirement and closes before load");
	}
}

int main()
{
	TestPolicy();
	TestSourceWiring();
	if(gFailures != 0)
	{
		std::cerr << gFailures << " retirement-batch policy test(s) failed\n";
		return 1;
	}
	std::cout << "Vita GXM retirement-batch policy tests passed\n";
	return 0;
}
