/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "impl/VulkanDeviceFeaturePolicy.h"

#include <cstring>
#include <iostream>

int main()
{
	VkPhysicalDeviceFeatures available;
	VkPhysicalDeviceFeatures enabled;
	std::memset(&available, 0, sizeof(available));
	available.independentBlend = VK_TRUE;
	available.shaderClipDistance = VK_TRUE;

	if(!hpl::SelectVulkanDeviceFeatures(available, enabled) ||
		enabled.textureCompressionBC != VK_FALSE ||
		enabled.occlusionQueryPrecise != VK_FALSE ||
		enabled.samplerAnisotropy != VK_FALSE)
	{
		std::cerr << "Optional Vulkan features were treated as requirements\n";
		return 1;
	}

	available.textureCompressionBC = VK_TRUE;
	available.occlusionQueryPrecise = VK_TRUE;
	available.samplerAnisotropy = VK_TRUE;
	if(!hpl::SelectVulkanDeviceFeatures(available, enabled) ||
		enabled.textureCompressionBC != VK_TRUE ||
		enabled.occlusionQueryPrecise != VK_TRUE ||
		enabled.samplerAnisotropy != VK_TRUE)
	{
		std::cerr << "Supported optional Vulkan features were not enabled\n";
		return 1;
	}

	available.independentBlend = VK_FALSE;
	if(hpl::SelectVulkanDeviceFeatures(available, enabled))
	{
		std::cerr << "Missing independentBlend was accepted\n";
		return 1;
	}
	available.independentBlend = VK_TRUE;
	available.shaderClipDistance = VK_FALSE;
	if(hpl::SelectVulkanDeviceFeatures(available, enabled))
	{
		std::cerr << "Missing shaderClipDistance was accepted\n";
		return 1;
	}

	if(hpl::VulkanSwapchainNeedsRecreation(VK_SUCCESS, false, true) ||
		!hpl::VulkanSwapchainNeedsRecreation(VK_SUBOPTIMAL_KHR, false, false) ||
		hpl::VulkanSwapchainNeedsRecreation(VK_SUBOPTIMAL_KHR, false, true) ||
		!hpl::VulkanSwapchainNeedsRecreation(VK_ERROR_OUT_OF_DATE_KHR, false, true) ||
		!hpl::VulkanSwapchainNeedsRecreation(VK_SUCCESS, true, true))
	{
		std::cerr << "Vulkan swapchain recreation policy is incorrect\n";
		return 1;
	}

	std::cout << "Vulkan device feature policy tests passed\n";
	return 0;
}
