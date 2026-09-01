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

	eVulkanDynamicRenderingPath SelectVulkanDynamicRenderingPath(
		unsigned int alInstanceApiVersion, unsigned int alDeviceApiVersion,
		bool abHasKhrExtension, bool abHasDepthStencilResolveExtension,
		bool abHasCreateRenderPass2Extension, bool abDynamicRenderingFeature)
	{
		if(!abDynamicRenderingFeature)
			return eVulkanDynamicRenderingPath_Unavailable;
		if(alInstanceApiVersion >= VK_API_VERSION_1_3 &&
			alDeviceApiVersion >= VK_API_VERSION_1_3)
			return eVulkanDynamicRenderingPath_Core13;
		if(alInstanceApiVersion >= VK_API_VERSION_1_1 &&
			alDeviceApiVersion >= VK_API_VERSION_1_1 && abHasKhrExtension)
		{
			const bool dependenciesAreCore =
				alInstanceApiVersion >= VK_API_VERSION_1_2 &&
				alDeviceApiVersion >= VK_API_VERSION_1_2;
			if(dependenciesAreCore || (abHasDepthStencilResolveExtension &&
				abHasCreateRenderPass2Extension))
				return eVulkanDynamicRenderingPath_KhrExtension;
		}
		return eVulkanDynamicRenderingPath_Unavailable;
	}

	bool VulkanSwapchainNeedsRecreation(VkResult aResult,
		bool abExplicitlyDirty, bool abAcceptPersistentSuboptimal)
	{
		return abExplicitlyDirty || aResult == VK_ERROR_OUT_OF_DATE_KHR ||
			(aResult == VK_SUBOPTIMAL_KHR && !abAcceptPersistentSuboptimal);
	}
}
