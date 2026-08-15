/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "impl/VulkanDeviceFeaturePolicy.h"

#include <cstring>

namespace hpl {

	bool SelectVulkanDeviceFeatures(const VkPhysicalDeviceFeatures& aAvailable,
		VkPhysicalDeviceFeatures& aEnabled)
	{
		std::memset(&aEnabled, 0, sizeof(aEnabled));
		if(aAvailable.independentBlend != VK_TRUE ||
			aAvailable.shaderClipDistance != VK_TRUE)
			return false;

		aEnabled.independentBlend = VK_TRUE;
		aEnabled.shaderClipDistance = VK_TRUE;
		aEnabled.samplerAnisotropy = aAvailable.samplerAnisotropy;
		aEnabled.textureCompressionBC = aAvailable.textureCompressionBC;
		aEnabled.occlusionQueryPrecise = aAvailable.occlusionQueryPrecise;
		return true;
	}

	bool VulkanSwapchainNeedsRecreation(VkResult aResult,
		bool abExplicitlyDirty, bool abAcceptPersistentSuboptimal)
	{
		return abExplicitlyDirty || aResult == VK_ERROR_OUT_OF_DATE_KHR ||
			(aResult == VK_SUBOPTIMAL_KHR && !abAcceptPersistentSuboptimal);
	}
}
