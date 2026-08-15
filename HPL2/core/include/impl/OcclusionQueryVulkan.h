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

#ifndef HPL_OCCLUSION_QUERY_VULKAN_H
#define HPL_OCCLUSION_QUERY_VULKAN_H

#include "graphics/OcclusionQuery.h"

#include <vulkan/vulkan.h>

namespace hpl {

	class cLowLevelGraphicsVulkan;

	/** Vulkan occlusion query backed by one slot in a VkQueryPool. */
	class cOcclusionQueryVulkan : public iOcclusionQuery
	{
	public:
		explicit cOcclusionQueryVulkan(cLowLevelGraphicsVulkan* apLowLevelGraphics);
		~cOcclusionQueryVulkan();

		void Begin();
		void End();
		bool FetchResults();
		unsigned int GetSampleCount();

		VkQueryPool GetVulkanQueryPool() const { return mQueryPool; }
		bool IsValid() const { return mQueryPool != VK_NULL_HANDLE; }
		bool IsActive() const { return mbActive; }

	private:
		cOcclusionQueryVulkan(const cOcclusionQueryVulkan&);
		cOcclusionQueryVulkan& operator=(const cOcclusionQueryVulkan&);

		cLowLevelGraphicsVulkan* mpVulkanGraphics;
		VkQueryPool mQueryPool;
		unsigned int mlLastSampleCount;
		uint64_t mlEndSubmissionGeneration;
		bool mbActive;
		bool mbHasPendingResult;
		bool mbResultsAreFetched;
		bool mbPreciseResults;
	};
}

#endif // HPL_OCCLUSION_QUERY_VULKAN_H
