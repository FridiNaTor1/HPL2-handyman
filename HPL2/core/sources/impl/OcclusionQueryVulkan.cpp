/*
 * Copyright © 2009-2020 Frictional Games
 * Copyright © 2026 HPL2-handyman contributors
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "impl/OcclusionQueryVulkan.h"

#include "impl/LowLevelGraphicsVulkan.h"
#include "impl/VulkanRenderTargetPolicy.h"
#include "system/LowLevelSystem.h"

#include <cassert>
#include <limits.h>
#include <stdint.h>
#include <string.h>

namespace hpl {

	cOcclusionQueryVulkan::cOcclusionQueryVulkan(cLowLevelGraphicsVulkan* apLowLevelGraphics)
		: mpVulkanGraphics(apLowLevelGraphics),
		  mQueryPool(VK_NULL_HANDLE),
		  mlLastSampleCount(0),
		  mlEndSubmissionGeneration(0),
		  mbActive(false),
		  mbHasPendingResult(false),
		  mbResultsAreFetched(true),
		  mbPreciseResults(false)
	{
		if(mpVulkanGraphics == NULL || mpVulkanGraphics->GetVulkanDevice() == VK_NULL_HANDLE)
		{
			Error("Could not create Vulkan occlusion query: Vulkan device is unavailable.\n");
			return;
		}
		VkPhysicalDeviceFeatures features;
		vkGetPhysicalDeviceFeatures(mpVulkanGraphics->GetVulkanPhysicalDevice(), &features);
		mbPreciseResults = features.occlusionQueryPrecise == VK_TRUE;

		VkQueryPoolCreateInfo createInfo;
		memset(&createInfo, 0, sizeof(createInfo));
		createInfo.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
		createInfo.queryType = VK_QUERY_TYPE_OCCLUSION;
		createInfo.queryCount = 1;

		const VkResult result = vkCreateQueryPool(mpVulkanGraphics->GetVulkanDevice(),
			&createInfo, NULL, &mQueryPool);
		if(result != VK_SUCCESS)
		{
			mQueryPool = VK_NULL_HANDLE;
			Error("Could not create Vulkan occlusion query pool (VkResult %d).\n", (int)result);
		}
	}

	cOcclusionQueryVulkan::~cOcclusionQueryVulkan()
	{
		if(mQueryPool == VK_NULL_HANDLE || mpVulkanGraphics == NULL)
			return;

		// Query pools may still be referenced by submitted frame command buffers.
		// Resource destruction is rare, so an idle wait is the simple safe policy.
		if(mbActive)
		{
			Warning("Destroying an active Vulkan occlusion query; closing it before device idle.\n");
			const VkCommandBuffer commandBuffer = mpVulkanGraphics->GetCurrentCommandBuffer();
			if(commandBuffer != VK_NULL_HANDLE)
			{
				vkCmdEndQuery(commandBuffer, mQueryPool, 0);
				mbHasPendingResult = true;
			}
			mbActive = false;
		}
		// Device idle does not submit a command buffer that is still being
		// recorded. Submit any ended query before destroying the referenced pool.
		if(mbHasPendingResult)
			mpVulkanGraphics->SubmitFrameCommandsAndWait();

		mpVulkanGraphics->WaitDeviceIdle();
		const VkDevice device = mpVulkanGraphics->GetVulkanDevice();
		if(device != VK_NULL_HANDLE)
			vkDestroyQueryPool(device, mQueryPool, NULL);
		mQueryPool = VK_NULL_HANDLE;
	}

	void cOcclusionQueryVulkan::Begin()
	{
		if(mQueryPool == VK_NULL_HANDLE || mpVulkanGraphics == NULL)
			return;
		if(mbActive)
		{
			Warning("Attempted to begin an already active Vulkan occlusion query.\n");
			return;
		}
		if(mbHasPendingResult && !FetchResults())
		{
			Warning("Attempted to reuse a Vulkan occlusion query before its previous result was ready.\n");
			return;
		}

		// HPL can defer small draws in its batch. Flush before changing query state
		// so work preceding Begin is not accidentally counted by this query.
		mpVulkanGraphics->FlushRendering();
		if(!mpVulkanGraphics->EnsureFrameActive())
		{
			Warning("Could not begin Vulkan occlusion query: no active frame.\n");
			return;
		}

		const VkCommandBuffer commandBuffer = mpVulkanGraphics->GetCurrentCommandBuffer();
		if(commandBuffer == VK_NULL_HANDLE)
		{
			Warning("Could not begin Vulkan occlusion query: no command buffer.\n");
			return;
		}

		// The reset is ordered after prior uses on the graphics queue and does not
		// require Vulkan's optional hostQueryReset feature. FetchResults flushes the
		// command stream before inspecting availability, so it cannot observe a
		// result until this reset and the new query have executed.
		vkCmdResetQueryPool(commandBuffer, mQueryPool, 0, 1);
		// Binding the first draw may transition sampled textures, which ends the
		// current dynamic-rendering instance. Complete those transitions before
		// beginning the query so Begin/End remain in one rendering instance.
		if(!mpVulkanGraphics->PrepareRenderingForDraw())
		{
			Warning("Could not begin Vulkan occlusion query: draw rendering could not be prepared.\n");
			return;
		}
		vkCmdBeginQuery(commandBuffer, mQueryPool, 0,
			mbPreciseResults ? VK_QUERY_CONTROL_PRECISE_BIT : 0);

		mlLastSampleCount = 0;
		mbActive = true;
		mbHasPendingResult = false;
		mbResultsAreFetched = false;
	}

	void cOcclusionQueryVulkan::End()
	{
		if(mQueryPool == VK_NULL_HANDLE || mpVulkanGraphics == NULL || !mbActive)
			return;

		// Vertex-buffer draws are recorded immediately. The query must be ended
		// before FlushRendering submits this command buffer; Vulkan forbids ending
		// a command buffer while a query is still active.
		const VkCommandBuffer commandBuffer = mpVulkanGraphics->GetCurrentCommandBuffer();
		if(commandBuffer == VK_NULL_HANDLE)
		{
			Warning("Could not end Vulkan occlusion query: no command buffer.\n");
			return;
		}

		vkCmdEndQuery(commandBuffer, mQueryPool, 0);
		mbActive = false;
		mbHasPendingResult = true;
		mlEndSubmissionGeneration =
			mpVulkanGraphics->GetVulkanSubmissionGeneration();
	}

	bool cOcclusionQueryVulkan::FetchResults()
	{
		if(mbResultsAreFetched)
			return true;
		if(mQueryPool == VK_NULL_HANDLE || mpVulkanGraphics == NULL)
		{
			mlLastSampleCount = 0;
			mbResultsAreFetched = true;
			return true;
		}
		if(mbActive || !mbHasPendingResult)
			return false;

		// A reused pool can still expose the previous use's available=1 until the
		// queued reset/end executes. Never inspect host availability while the End
		// recorded above belongs to the current, unsubmitted completion epoch.
		mpVulkanGraphics->FlushRendering();
		if(VulkanQueryEndNeedsSubmission(
			mpVulkanGraphics->GetVulkanSubmissionGeneration(),
			mlEndSubmissionGeneration))
		{
			if(!mpVulkanGraphics->SubmitFrameCommandsAndWait()) return false;
			assert(mpVulkanGraphics->GetVulkanSubmissionGeneration() !=
				mlEndSubmissionGeneration);
		}

		struct cQueryResult
		{
			uint64_t mlSamples;
			uint64_t mlAvailable;
		} queryResult = { 0, 0 };

		VkResult result = vkGetQueryPoolResults(
			mpVulkanGraphics->GetVulkanDevice(), mQueryPool, 0, 1,
			sizeof(queryResult), &queryResult, sizeof(queryResult),
			VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);

		if(result == VK_NOT_READY || queryResult.mlAvailable == 0)
		{
			// HPL has both opportunistic and synchronously-polled query consumers.
			// One explicit submit/wait makes every query already recorded in this
			// batch available; later FetchResults calls avoid another queue stall.
			if(!mpVulkanGraphics->SubmitFrameCommandsAndWait()) return false;
			queryResult.mlSamples = 0;
			queryResult.mlAvailable = 0;
			result = vkGetQueryPoolResults(
				mpVulkanGraphics->GetVulkanDevice(), mQueryPool, 0, 1,
				sizeof(queryResult), &queryResult, sizeof(queryResult),
				VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);
		}

		if(result == VK_NOT_READY || queryResult.mlAvailable == 0)
			return false;
		if(result != VK_SUCCESS)
		{
			Warning("Could not fetch Vulkan occlusion query result (VkResult %d).\n", (int)result);
			mlLastSampleCount = 0;
			mbHasPendingResult = false;
			mbResultsAreFetched = true;
			return true;
		}

		mlLastSampleCount = queryResult.mlSamples > UINT_MAX
			? UINT_MAX : (unsigned int)queryResult.mlSamples;
		mbHasPendingResult = false;
		mbResultsAreFetched = true;
		return true;
	}

	unsigned int cOcclusionQueryVulkan::GetSampleCount()
	{
		return mlLastSampleCount;
	}
}
