/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef HPL_VULKAN_DEVICE_FEATURE_POLICY_H
#define HPL_VULKAN_DEVICE_FEATURE_POLICY_H

#include <vulkan/vulkan.h>

namespace hpl {

	/**
	 * Select core Vulkan device features used by HPL2. Independent blending and
	 * shader clip distances are renderer requirements. BC compression, precise
	 * queries and anisotropy are optional and are enabled only when advertised.
	 */
	bool SelectVulkanDeviceFeatures(const VkPhysicalDeviceFeatures& aAvailable,
		VkPhysicalDeviceFeatures& aEnabled);

	/**
	 * Decide whether a usable presentation result requires a swapchain rebuild.
	 * Android compositors may report SUBOPTIMAL indefinitely when rotating an
	 * identity-pretransformed landscape surface, so that result can be accepted
	 * there while OUT_OF_DATE and explicit lifecycle changes remain mandatory.
	 */
	bool VulkanSwapchainNeedsRecreation(VkResult aResult,
		bool abExplicitlyDirty, bool abAcceptPersistentSuboptimal);
}

#endif // HPL_VULKAN_DEVICE_FEATURE_POLICY_H
