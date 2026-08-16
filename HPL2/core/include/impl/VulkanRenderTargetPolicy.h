/*
 * Copyright © 2026 HPL2-handyman contributors
 *
 * Small, device-independent policies shared by the Vulkan renderer and its
 * regression tests. Keeping these decisions explicit prevents a live gamma
 * change or partial render area from silently selecting an unsafe fast path.
 */

#ifndef HPL_VULKAN_RENDER_TARGET_POLICY_H
#define HPL_VULKAN_RENDER_TARGET_POLICY_H

#include <algorithm>
#include <cmath>
#include <stdint.h>

namespace hpl {

	struct cVulkanRenderRect
	{
		cVulkanRenderRect(int alX = 0, int alY = 0,
			int alWidth = 0, int alHeight = 0)
			: mlX(alX), mlY(alY), mlWidth(alWidth), mlHeight(alHeight) {}

		bool operator==(const cVulkanRenderRect& aOther) const
		{
			return mlX == aOther.mlX && mlY == aOther.mlY &&
				mlWidth == aOther.mlWidth && mlHeight == aOther.mlHeight;
		}

		bool operator!=(const cVulkanRenderRect& aOther) const
		{
			return !(*this == aOther);
		}

		bool IsEmpty() const { return mlWidth <= 0 || mlHeight <= 0; }

		int mlX;
		int mlY;
		int mlWidth;
		int mlHeight;
	};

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

	inline cVulkanRenderRect VulkanCalculateClearRect(
		int alRenderX, int alRenderY, int alRenderWidth, int alRenderHeight,
		int alTargetWidth, int alTargetHeight, bool abScissorActive,
		int alScissorX, int alScissorY, int alScissorWidth, int alScissorHeight)
	{
		alTargetWidth = std::max(0, alTargetWidth);
		alTargetHeight = std::max(0, alTargetHeight);
		if(alRenderWidth < 0) alRenderWidth = alTargetWidth;
		if(alRenderHeight < 0) alRenderHeight = alTargetHeight;

		const int lRenderMinX = std::max(0, std::min(alRenderX, alTargetWidth));
		const int lRenderMinY = std::max(0, std::min(alRenderY, alTargetHeight));
		const long long lRenderEndX = (long long)alRenderX +
			std::max(0, alRenderWidth);
		const long long lRenderEndY = (long long)alRenderY +
			std::max(0, alRenderHeight);
		int lRenderMaxX = std::max(lRenderMinX, (int)std::max(0LL,
			std::min(lRenderEndX, (long long)alTargetWidth)));
		int lRenderMaxY = std::max(lRenderMinY, (int)std::max(0LL,
			std::min(lRenderEndY, (long long)alTargetHeight)));

		int lClearMinX = lRenderMinX;
		int lClearMinY = lRenderMinY;
		int lClearMaxX = lRenderMaxX;
		int lClearMaxY = lRenderMaxY;
		if(abScissorActive)
		{
			const long long lScissorMaxX = (long long)alScissorX +
				std::max(0, alScissorWidth);
			const long long lScissorMaxY = (long long)alScissorY +
				std::max(0, alScissorHeight);
			lClearMinX = std::max(lClearMinX, alScissorX);
			lClearMinY = std::max(lClearMinY, alScissorY);
			lClearMaxX = (int)std::min((long long)lClearMaxX, lScissorMaxX);
			lClearMaxY = (int)std::min((long long)lClearMaxY, lScissorMaxY);
		}

		return cVulkanRenderRect(lClearMinX, lClearMinY,
			std::max(0, lClearMaxX - lClearMinX),
			std::max(0, lClearMaxY - lClearMinY));
	}
}

#endif // HPL_VULKAN_RENDER_TARGET_POLICY_H
