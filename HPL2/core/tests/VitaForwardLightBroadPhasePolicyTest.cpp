/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "graphics/VitaForwardLightBroadPhasePolicy.h"
#include "graphics/VitaForwardLightUploadPolicy.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#ifndef HPL2_VITA_FORWARD_SOURCE_PATH
#error HPL2_VITA_FORWARD_SOURCE_PATH must identify RendererVitaForward.cpp
#endif

namespace
{
	int gFailures = 0;

	void Check(bool abCondition, const char *apMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << apMessage << '\n';
		++gFailures;
	}

	std::string ReadRendererSource()
	{
		std::ifstream input(HPL2_VITA_FORWARD_SOURCE_PATH,
			std::ios::in | std::ios::binary);
		std::ostringstream source;
		source << input.rdbuf();
		Check(input.good() || input.eof(),
			"RendererVitaForward.cpp can be read");
		return source.str();
	}

	void TestConservativeBounds()
	{
		using namespace hpl;
		int stableIdentity = 7;
		const cVitaForwardLightBroadPhaseEntry entry =
			VitaForwardMakeLightBroadPhaseEntry(&stableIdentity,
				2.0f, 3.0f, 4.0f, 5.0f, 11);
		Check(entry.mpStableId == &stableIdentity &&
			entry.mlStableOrder == 11,
			"light identity and authored order are retained");
		Check(entry.mfMinX == -3.0f && entry.mfMaxX == 7.0f &&
			entry.mfMinY == -2.0f && entry.mfMaxY == 8.0f &&
			entry.mfMinZ == -1.0f && entry.mfMaxZ == 9.0f,
			"radius sphere produces a conservative three-axis AABB");
		Check(VitaForwardLightBroadPhaseMayIntersectObject(entry,
			7.0f, 9.0f, 8.0f, 10.0f, 9.0f, 11.0f),
			"touching bounds are retained for the exact intersection test");
		Check(!VitaForwardLightBroadPhaseMayIntersectObject(entry,
			7.01f, 9.0f, -1.0f, 1.0f, -1.0f, 1.0f),
			"a disjoint X interval is rejected");
		Check(!VitaForwardLightBroadPhaseMayIntersectObject(entry,
			0.0f, 1.0f, 8.01f, 10.0f, 0.0f, 1.0f),
			"a disjoint Y interval is rejected");
		Check(!VitaForwardLightBroadPhaseMayIntersectObject(entry,
			0.0f, 1.0f, 0.0f, 1.0f, 9.01f, 11.0f),
			"a disjoint Z interval is rejected");

		const cVitaForwardLightBroadPhaseEntry clamped =
			VitaForwardMakeLightBroadPhaseEntry(&stableIdentity,
				1.0f, 2.0f, 3.0f, -4.0f, 0);
		Check(clamped.mfMinX == 1.0f && clamped.mfMaxX == 1.0f,
			"negative radii fail closed to a point envelope");
	}

	void TestSpatialSortAndStableRestoration()
	{
		using namespace hpl;
		int identities[4] = { 0, 1, 2, 3 };
		std::vector<cVitaForwardLightBroadPhaseEntry> entries;
		entries.push_back(VitaForwardMakeLightBroadPhaseEntry(
			&identities[0], 8.0f, 0.0f, 0.0f, 1.0f, 0));
		entries.push_back(VitaForwardMakeLightBroadPhaseEntry(
			&identities[1], 1.0f, 0.0f, 0.0f, 2.0f, 1));
		entries.push_back(VitaForwardMakeLightBroadPhaseEntry(
			&identities[2], 2.0f, 30.0f, 0.0f, 2.0f, 2));
		entries.push_back(VitaForwardMakeLightBroadPhaseEntry(
			&identities[3], 0.0f, 0.0f, 0.0f, 1.0f, 3));
		const std::vector<cVitaForwardLightBroadPhaseEntry> authoredEntries =
			entries;
		std::sort(entries.begin(), entries.end(),
			cVitaForwardLightBroadPhaseMinXLess());

		std::vector<const cVitaForwardLightBroadPhaseEntry*> candidates;
		for(size_t i = 0; i < entries.size(); ++i)
		{
			if(VitaForwardLightBroadPhaseStartsAfterObject(entries[i], 2.5f))
				break;
			if(VitaForwardLightBroadPhaseMayIntersectObject(entries[i],
				0.5f, 2.5f, -1.0f, 1.0f, -1.0f, 1.0f))
				candidates.push_back(&entries[i]);
		}
		Check(candidates.size() == 2,
			"X cutoff plus Y/Z rejection retain only conservative candidates");
		std::sort(candidates.begin(), candidates.end(),
			cVitaForwardLightBroadPhaseStableOrderLess());
		Check(candidates.size() == 2 &&
			candidates[0]->mlStableOrder == 1 &&
			candidates[1]->mlStableOrder == 3,
			"candidate processing restores the world's authored order");

		std::vector<unsigned int> stableLinearCandidates;
		for(size_t i = 0; i < authoredEntries.size(); ++i)
		{
			if(VitaForwardLightBroadPhaseMayIntersectObject(authoredEntries[i],
				0.5f, 2.5f, -1.0f, 1.0f, -1.0f, 1.0f))
			{
				stableLinearCandidates.push_back(
					authoredEntries[i].mlStableOrder);
			}
		}
		Check(stableLinearCandidates.size() == candidates.size(),
			"stable linear and sorted sweep paths retain the same candidates");
		for(size_t i = 0;
			i < stableLinearCandidates.size() && i < candidates.size(); ++i)
		{
			Check(stableLinearCandidates[i] == candidates[i]->mlStableOrder,
				"stable linear path exactly matches restored authored order");
		}
	}

	void TestStableLinearThresholdAndSpotRadiusPolicy()
	{
		using namespace hpl;
		Check(VitaForwardLightBroadPhaseUsesStableLinearScan(0) &&
			VitaForwardLightBroadPhaseUsesStableLinearScan(64),
			"stable authored-order scan includes the bounded 0..64 range");
		Check(!VitaForwardLightBroadPhaseUsesStableLinearScan(65),
			"larger light lists retain the sorted Min-X sweep");

		const float fLiveRadius = 4.0f;
		const float fFadePotentialRadius = 20.0f;
		Check(!VitaForwardSpotSelectionNeedsExpandedFrustum(
			fLiveRadius, fLiveRadius) &&
			fFadePotentialRadius > fLiveRadius,
			"fade potential remains broad-phase-only when selection is live");
		Check(!VitaForwardSpotSelectionNeedsExpandedFrustum(
			0.0001f, 0.0f),
			"the existing live-frustum epsilon boundary is retained");
		Check(VitaForwardSpotSelectionNeedsExpandedFrustum(
			8.0f, fLiveRadius),
			"a larger flicker selection envelope prepares an expanded frustum");
	}

	void TestStaticInfluenceRevisionPolicy()
	{
		using namespace hpl;
		int sharedVertexBuffer = 0;
		cVitaForwardRenderableCacheIdentity firstRenderable;
		firstRenderable.mlLifetimeId = 41;
		firstRenderable.mlUniqueId = -1;
		firstRenderable.mlRenderType = 3;
		firstRenderable.mpVertexBuffer = &sharedVertexBuffer;
		cVitaForwardRenderableCacheIdentity sameRenderable = firstRenderable;
		cVitaForwardRenderableCacheIdentity reusedAddress = firstRenderable;
		reusedAddress.mlLifetimeId = 42;
		Check(VitaForwardRenderableCacheIdentityMatches(firstRenderable,
				sameRenderable) &&
			!VitaForwardRenderableCacheIdentityMatches(firstRenderable,
				reusedAddress),
			"an allocator-reused address cannot retain a prior renderable lifetime");
		sameRenderable = firstRenderable;
		sameRenderable.mpVertexBuffer = NULL;
		Check(!VitaForwardRenderableCacheIdentityMatches(firstRenderable,
				sameRenderable),
			"defensive renderable metadata changes still invalidate the cache");

		int firstIdentity = 1;
		int secondIdentity = 2;
		cVitaForwardStaticLightState first;
		first.mpStableId = &firstIdentity;
		first.mlUniqueId = 17;
		first.mlType = 2;
		first.mlAuthoredOrder = 4;
		first.mfSelectionRadius = 8.0f;
		first.mfSelectionIntensity = 0.75f;
		first.mfPotentialRadius = 12.0f;
		first.mfPotentialIntensity = 1.0f;
		first.mvPosition[0] = 3.0f;
		first.mvWorldMatrix[0] = 1.0f;
		first.mfSpotFov = 0.9f;
		first.mfSpotAspect = 1.25f;
		first.mfSpotNear = 0.1f;
		cVitaForwardStaticLightState same = first;
		Check(VitaForwardStaticLightStateMatches(first, same),
			"an unchanged static-light snapshot reuses cached influence");
		same.mvWorldMatrix[9] = 0.25f;
		Check(!VitaForwardStaticLightStateMatches(first, same),
			"a raw transform change invalidates static influence");
		same = first;
		same.mlSpotUsesExpandedEnvelope = 1;
		Check(!VitaForwardStaticLightStateMatches(first, same),
			"switching exact spotlight envelope paths invalidates influence");

		cVitaForwardStaticLightState states[2] = { first, first };
		states[1].mpStableId = &secondIdentity;
		states[1].mlAuthoredOrder = 9;
		cVitaForwardStaticLightState copies[2] = { states[0], states[1] };
		Check(VitaForwardStaticLightStateListsMatch(states, 2, copies, 2),
			"an exact authored static-light list retains its revision");
		copies[1].mlAuthoredOrder = 10;
		Check(!VitaForwardStaticLightStateListsMatch(states, 2, copies, 2) &&
			!VitaForwardStaticLightStateListsMatch(states, 2, copies, 1),
			"authored-order and membership changes advance the revision");
		Check(VitaForwardNextStaticLightRevision(0) == 1 &&
			VitaForwardNextStaticLightRevision(~0u) == 1,
			"the monotonic revision reserves zero across wraparound");
		Check(VitaForwardCachedStaticCandidatePrecedesLive(true, 2, true, 7) &&
			!VitaForwardCachedStaticCandidatePrecedesLive(true, 9, true, 7) &&
			VitaForwardCachedStaticCandidatePrecedesLive(true, 9, false, 0) &&
			!VitaForwardCachedStaticCandidatePrecedesLive(false, 0, true, 7),
			"cached and live candidates merge in exact authored order");

		const bool isStatic[8] = { true, false, true, true,
			false, true, false, true };
		const bool intersects[8] = { true, true, false, true,
			true, true, false, true };
		const float ambientContribution[8] = { 0.125f, 0.0625f, 0.03125f,
			0.015625f, 0.0078125f, 0.00390625f, 0.001953125f,
			0.0009765625f };
		std::vector<unsigned int> oldOrder;
		std::vector<unsigned int> cachedStaticOrder;
		std::vector<unsigned int> liveOrder;
		float oldAmbient = 0.0f;
		for(unsigned int i = 0; i < 8; ++i)
		{
			if(!intersects[i]) continue;
			oldOrder.push_back(i);
			oldAmbient += ambientContribution[i];
			(isStatic[i] ? cachedStaticOrder : liveOrder).push_back(i);
		}
		std::vector<unsigned int> mergedOrder;
		float mergedAmbient = 0.0f;
		std::size_t staticIndex = 0;
		std::size_t liveIndex = 0;
		while(staticIndex < cachedStaticOrder.size() ||
			liveIndex < liveOrder.size())
		{
			const bool hasStatic = staticIndex < cachedStaticOrder.size();
			const bool hasLive = liveIndex < liveOrder.size();
			const unsigned int staticOrder = hasStatic
				? cachedStaticOrder[staticIndex] : 0;
			const unsigned int currentLiveOrder = hasLive
				? liveOrder[liveIndex] : 0;
			const unsigned int order =
				VitaForwardCachedStaticCandidatePrecedesLive(hasStatic,
					staticOrder, hasLive, currentLiveOrder)
					? cachedStaticOrder[staticIndex++] : liveOrder[liveIndex++];
			mergedOrder.push_back(order);
			mergedAmbient += ambientContribution[order];
		}
		Check(mergedOrder == oldOrder && mergedAmbient == oldAmbient,
			"cached/live differential retains candidate and floating accumulation order");

		cVitaForwardObjectBoundsState bounds;
		bounds.mfMinX = -1.0f;
		bounds.mfMaxX = 1.0f;
		bounds.mfCenterX = 0.0f;
		cVitaForwardObjectBoundsState movedCenter = bounds;
		movedCenter.mfCenterX = 0.25f;
		cVitaForwardObjectBoundsState movedExtent = bounds;
		movedExtent.mfMaxZ = 0.5f;
		Check(VitaForwardObjectBoundsStateMatches(bounds, bounds) &&
			!VitaForwardObjectBoundsStateMatches(bounds, movedCenter) &&
			!VitaForwardObjectBoundsStateMatches(bounds, movedExtent),
			"cached scores key both exact AABB extents and world center");
	}

	void TestFrameLightUploadPacketIdentity()
	{
		using namespace hpl;
		int lightIdentity = 1;
		int otherLightIdentity = 2;
		int viewIdentity = 3;
		int otherViewIdentity = 4;
		cVitaForwardFrameLightUploadPacket packet;
		packet.mpStableId = &lightIdentity;
		packet.mpViewIdentity = &viewIdentity;
		packet.mlStableOrder = 7;
		packet.mlGeneration = 19;
		packet.mlRenderFrame = 23;
		packet.mfPositionX = 1.25f;
		packet.mfInverseRadius = 0.125f;
		packet.mfColorA = 0.0f;
		packet.mfCone = -2.0f;
		packet.mfPackedFalloffMode = 9.0f;

		Check(VitaForwardFrameLightUploadPacketMatches(packet,
			&lightIdentity, &viewIdentity, 7, 19, 23),
			"a packet matches its light, view, stable slot and render generation");
		Check(packet.mfPositionX == 1.25f &&
			packet.mfInverseRadius == 0.125f && packet.mfColorA == 0.0f &&
			packet.mfCone == -2.0f && packet.mfPackedFalloffMode == 9.0f,
			"packet values are retained without conversion or recomputation");
		Check(!VitaForwardFrameLightUploadPacketMatches(packet,
			&otherLightIdentity, &viewIdentity, 7, 19, 23) &&
			!VitaForwardFrameLightUploadPacketMatches(packet,
				&lightIdentity, &otherViewIdentity, 7, 19, 23) &&
			!VitaForwardFrameLightUploadPacketMatches(packet,
				&lightIdentity, &viewIdentity, 8, 19, 23) &&
			!VitaForwardFrameLightUploadPacketMatches(packet,
				&lightIdentity, &viewIdentity, 7, 20, 23) &&
			!VitaForwardFrameLightUploadPacketMatches(packet,
				&lightIdentity, &viewIdentity, 7, 19, 24),
			"any stale light/view/order/generation metadata rejects the cache");
	}

	void TestRendererIntegration()
	{
		const std::string source = ReadRendererSource();
		const std::string::size_type build =
			source.find("void cRendererVitaForward::BuildFrameLightLists");
		const std::string::size_type score =
			source.find("float cRendererVitaForward::CalculateLightScore", build);
		const std::string buildBody =
			build != std::string::npos && score != std::string::npos
				? source.substr(build, score - build) : std::string();
		Check(buildBody.find("LightPotentialRadius(pLight)") !=
				std::string::npos &&
			buildBody.find("LightSelectionRadius(pLight)") !=
				std::string::npos &&
			buildBody.find("VitaForwardMakeLightBroadPhaseEntry") !=
				std::string::npos &&
			buildBody.find("mvFrameLocalLightBroadPhaseStable.push_back") !=
				std::string::npos &&
			buildBody.find("cVitaForwardLightBroadPhaseMinXLess") !=
				std::string::npos,
			"frame setup keeps authored and sorted conservative potential bounds");
		Check(buildBody.find("BuildStaticLightState") != std::string::npos &&
			buildBody.find("VitaForwardStaticLightStateListsMatch") !=
				std::string::npos &&
			buildBody.find("VitaForwardNextStaticLightRevision") !=
				std::string::npos &&
			buildBody.find("mvFrameDynamicLocalLightBroadPhaseStable") !=
				std::string::npos,
			"frame setup partitions live lights and advances an exact static revision");
		Check(buildBody.find(
				"mvFrameLocalLightBroadPhase =\n\t\t\t\tmvFrameLocalLightBroadPhaseStable") !=
				std::string::npos &&
			buildBody.find(
				"mvFrameStaticLocalLightBroadPhase =\n\t\t\t\tmvFrameStaticLocalLightBroadPhaseStable") !=
				std::string::npos &&
			buildBody.find(
				"mvFrameDynamicLocalLightBroadPhase =\n\t\t\t\tmvFrameDynamicLocalLightBroadPhaseStable") !=
				std::string::npos,
			"sorted Min-X arrays are materialized only for the large-list path");
		const std::string::size_type cachedFrustumBuild = buildBody.find(
			"BuildSpotSelectionEnvelopeFrustum");
		Check(cachedFrustumBuild != std::string::npos &&
			buildBody.find("fSelectionRadius, envelopeFrustum",
				cachedFrustumBuild) != std::string::npos &&
			buildBody.find("fPotentialRadius, envelopeFrustum",
				cachedFrustumBuild) == std::string::npos,
			"expanded spot frusta cache the exact selection radius, not fade potential");

		const std::string::size_type select =
			source.find("void cRendererVitaForward::SelectLightsForObject");
		const std::string::size_type upload =
			source.find("void cRendererVitaForward::UploadObjectLights", select);
		const std::string selectBody =
			select != std::string::npos && upload != std::string::npos
				? source.substr(select, upload - select) : std::string();
		const std::string::size_type lightingStart = source.find(
			"void cRendererVitaForward::PrepareLightCacheEntry");
		const std::string lightingBody = lightingStart != std::string::npos &&
			upload != std::string::npos
				? source.substr(lightingStart, upload - lightingStart)
				: std::string();
		const std::string::size_type linearPolicy = lightingBody.find(
			"VitaForwardLightBroadPhaseUsesStableLinearScan");
		const std::string::size_type stableBounds = lightingBody.find(
			"mvFrameLocalLightBroadPhaseStable");
		const std::string::size_type stableSort = lightingBody.find(
			"cVitaForwardLightBroadPhaseStableOrderLess");
		const std::string::size_type exactTest = lightingBody.find(
			"LightSelectionIntersects(pLight, apObject,");
		Check(linearPolicy != std::string::npos &&
			stableBounds != std::string::npos &&
			stableSort != std::string::npos && exactTest != std::string::npos,
			"selection has a direct stable path and retains the sorted large-map path");
		Check(lightingBody.find("entry.mlStableOrder") !=
			std::string::npos,
			"light-slot tie breaking retains original world order");
		Check(lightingBody.find("mvFrameExpandedSpotEnvelopeRefs") !=
				std::string::npos &&
			lightingBody.find("pCachedSpotEnvelope") != std::string::npos,
			"exact spotlight tests consume the prepared per-frame envelope");
		Check(lightingBody.find("VitaForwardObjectBoundsStateMatches") !=
				std::string::npos &&
			lightingBody.find("GetVitaRendererLifetimeId") !=
				std::string::npos &&
			lightingBody.find(
				"VitaForwardRenderableCacheIdentityMatches") !=
				std::string::npos &&
			lightingBody.find("mvStaticCandidates") != std::string::npos &&
			lightingBody.find("mvFrameDynamicLocalLightBroadPhaseStable") !=
				std::string::npos &&
			selectBody.find("VitaForwardCachedStaticCandidatePrecedesLive") !=
				std::string::npos &&
			selectBody.find("LightCenterAttenuation(pLight") !=
				std::string::npos,
			"selection proves renderable lifetime, caches static influence, merges live lights in authored order, and recomputes ambient");
		Check(selectBody.find("const bool bUseStaticInfluenceCache =\n"
			"\t\t\t!mvStaticLightStateSnapshot.empty()") !=
				std::string::npos &&
			selectBody.find("apObject->IsStatic() &&") == std::string::npos,
			"exact bounds-keyed influence reuse also covers transform-stable dynamic renderables");

		const std::string::size_type packetBuild = source.find(
			"void cRendererVitaForward::BuildFrameLightUploadPacket");
		const std::string::size_type packetUpload = source.find(
			"void cRendererVitaForward::UploadObjectLights", packetBuild);
		const std::string packetBuildBody = packetBuild != std::string::npos &&
			packetUpload != std::string::npos
				? source.substr(packetBuild, packetUpload - packetBuild)
				: std::string();
		Check(buildBody.find("BuildFrameLightUploadPacket(pLight") !=
				std::string::npos &&
			buildBody.find("mvFrameLightUploadPackets.push_back") !=
				std::string::npos,
			"frame setup builds one upload packet in stable local-light order");
		Check(packetBuildBody.find(
				"MatrixMul(mtxView,\n\t\t\tapLight->GetWorldPosition())") !=
				std::string::npos &&
			packetBuildBody.find("1.0f / cMath::Max(apLight->GetRadius()") !=
				std::string::npos &&
			packetBuildBody.find("apLight->GetDiffuseColor()") !=
				std::string::npos &&
			packetBuildBody.find("PlayerHands_PointLight_1") !=
				std::string::npos &&
			packetBuildBody.find("MatrixMul(mtxView,\n\t\t\t\tapLight->GetWorldMatrix())") !=
				std::string::npos &&
			packetBuildBody.find("GetCosHalfFOV()") != std::string::npos &&
			packetBuildBody.find("VitaForwardPackFalloffModes") !=
				std::string::npos,
			"packet builder retains the exact live position/radius/color/cone/falloff calculations");

		const std::string uploadBody = packetUpload != std::string::npos
			? source.substr(packetUpload) : std::string();
		Check(uploadBody.find("VitaForwardFrameLightUploadPacketMatches") !=
				std::string::npos &&
			uploadBody.find("BuildFrameLightUploadPacket(pLight") !=
				std::string::npos &&
			uploadBody.find("pPacket->mfPositionX") != std::string::npos &&
			uploadBody.find("pPacket->mfPackedFalloffMode") !=
				std::string::npos,
			"uniform upload consumes the frame packet and keeps an exact fallback");
	}
}

int main()
{
	TestConservativeBounds();
	TestSpatialSortAndStableRestoration();
	TestStableLinearThresholdAndSpotRadiusPolicy();
	TestStaticInfluenceRevisionPolicy();
	TestFrameLightUploadPacketIdentity();
	TestRendererIntegration();
	if(gFailures != 0)
	{
		std::cerr << gFailures <<
			" Vita forward light broad-phase policy test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita forward light broad-phase policy tests passed\n";
	return EXIT_SUCCESS;
}
