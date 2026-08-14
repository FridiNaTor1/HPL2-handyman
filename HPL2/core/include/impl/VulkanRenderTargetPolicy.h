/*
 * Copyright © 2026 HPL2-handyman contributors
 *
 * Small, device-independent policies shared by the Vulkan renderer and its
 * regression tests. Keeping these decisions explicit prevents a live gamma
 * change or partial render area from silently selecting an unsafe fast path.
 */

#ifndef HPL_VULKAN_RENDER_TARGET_POLICY_H
#define HPL_VULKAN_RENDER_TARGET_POLICY_H

#include <cmath>
#include <stdint.h>

namespace hpl {

	struct cVulkanProgramCacheIdentity
	{
		cVulkanProgramCacheIdentity(uint64_t alInstance = 0,
			uint64_t alLink = 0)
			: mlInstance(alInstance), mlLink(alLink) {}

		bool operator==(const cVulkanProgramCacheIdentity& aOther) const
		{
			return mlInstance == aOther.mlInstance && mlLink == aOther.mlLink;
		}
		bool operator!=(const cVulkanProgramCacheIdentity& aOther) const
		{
			return !(*this == aOther);
		}

		uint64_t mlInstance;
		uint64_t mlLink;
	};

	enum eVulkanGammaPresentationPath
	{
		eVulkanGammaPresentationPath_None,
		eVulkanGammaPresentationPath_RedirectedSource,
		eVulkanGammaPresentationPath_CopySwapchain
	};

	inline bool VulkanGammaCorrectionRequired(float afGamma)
	{
		return std::fabs(afGamma - 1.0f) > 0.0001f;
	}

	inline bool VulkanShouldRedirectDefaultTarget(float afGamma,
		bool abGammaSourceAvailable,
		bool abSwapchainTransferSourceAvailable = true)
	{
		// Without transfer-source swapchain images there is no late-toggle copy
		// fallback, so a neutral frame stays redirectable until presentation.
		return abGammaSourceAvailable &&
			(VulkanGammaCorrectionRequired(afGamma) ||
			 !abSwapchainTransferSourceAvailable);
	}

	inline bool VulkanQueryEndNeedsSubmission(uint64_t alCurrentGeneration,
		uint64_t alEndGeneration)
	{
		return alCurrentGeneration == alEndGeneration;
	}

	inline bool VulkanBufferUpdateNeedsRename(
		uint64_t alAllocationRecordingGeneration,
		uint64_t alCurrentRecordingGeneration, bool abHasAllocation)
	{
		return abHasAllocation && alCurrentRecordingGeneration != 0 &&
			alAllocationRecordingGeneration == alCurrentRecordingGeneration;
	}

	inline eVulkanGammaPresentationPath VulkanChooseGammaPresentationPath(
		bool abFrameWasRedirected, float afCurrentGamma,
		bool abGammaSourceAvailable, bool abSwapchainTransferSourceAvailable)
	{
		if(abFrameWasRedirected)
			return abGammaSourceAvailable
				? eVulkanGammaPresentationPath_RedirectedSource
				: eVulkanGammaPresentationPath_None;
		if(VulkanGammaCorrectionRequired(afCurrentGamma) &&
		   abGammaSourceAvailable && abSwapchainTransferSourceAvailable)
			return eVulkanGammaPresentationPath_CopySwapchain;
		return eVulkanGammaPresentationPath_None;
	}

	inline bool VulkanRenderAreaCoversTarget(int alPositionX, int alPositionY,
		int alWidth, int alHeight, int alTargetWidth, int alTargetHeight)
	{
		if(alWidth < 0) alWidth = alTargetWidth;
		if(alHeight < 0) alHeight = alTargetHeight;
		return alTargetWidth > 0 && alTargetHeight > 0 &&
			alPositionX == 0 && alPositionY == 0 &&
			alWidth == alTargetWidth && alHeight == alTargetHeight;
	}
}

#endif // HPL_VULKAN_RENDER_TARGET_POLICY_H
