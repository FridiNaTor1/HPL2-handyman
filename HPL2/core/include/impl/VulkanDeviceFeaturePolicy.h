/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef HPL_VULKAN_DEVICE_FEATURE_POLICY_H
#define HPL_VULKAN_DEVICE_FEATURE_POLICY_H

#include <vulkan/vulkan.h>

namespace hpl {

	enum eVulkanDynamicRenderingPath
	{
		eVulkanDynamicRenderingPath_Unavailable = 0,
		eVulkanDynamicRenderingPath_Core13,
		eVulkanDynamicRenderingPath_KhrExtension
	};

	/**
	 * Select core Vulkan device features used by HPL2. Independent blending is a
	 * renderer requirement. Shader clip distances, BC compression, precise queries
	 * and anisotropy are optional and are enabled only when advertised. Without
	 * clip distances (Arm Mali), clip planes are evaluated in the fragment stage.
	 */
	bool SelectVulkanDeviceFeatures(const VkPhysicalDeviceFeatures& aAvailable,
		VkPhysicalDeviceFeatures& aEnabled);

	/**
	 * Select the legal dynamic-rendering entry-point family for an instance and
	 * physical device. Vulkan 1.3 exposes the commands in core. Vulkan 1.1 and
	 * 1.2 devices may expose the identical API through VK_KHR_dynamic_rendering.
	 * Vulkan 1.1 also needs that extension's depth/stencil-resolve and
	 * render-pass-2 dependencies; Vulkan 1.2 promotes both dependencies to core.
	 */
	eVulkanDynamicRenderingPath SelectVulkanDynamicRenderingPath(
		unsigned int alInstanceApiVersion, unsigned int alDeviceApiVersion,
		bool abHasKhrExtension, bool abHasDepthStencilResolveExtension,
		bool abHasCreateRenderPass2Extension, bool abDynamicRenderingFeature);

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
