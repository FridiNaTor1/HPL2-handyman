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
 *
 * Amnesia: The Dark Descent is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Amnesia: The Dark Descent. If not, see <https://www.gnu.org/licenses/>.
 */

#include "impl/VulkanContext.h"
#include "impl/VulkanDeviceFeaturePolicy.h"

#include "system/LowLevelSystem.h"

#include <SDL.h>

/*
 * HPL2 still carries SDL 2.0.4 headers, from before SDL's Vulkan API was
 * introduced.  The shipped/runtime SDL is modern, but including its
 * SDL_vulkan.h after the vendored SDL.h would mix two SDL header versions.
 * These are the stable SDL 2.0.6 ABI declarations needed by this unit.  They
 * can be removed once the vendored SDL headers are upgraded as a set.
 */
#ifndef SDL_WINDOW_VULKAN
#define SDL_WINDOW_VULKAN 0x10000000u
#endif

extern "C" {
	extern SDL_bool SDLCALL SDL_Vulkan_GetInstanceExtensions(
		SDL_Window* window, unsigned int* pCount, const char** pNames);
	extern SDL_bool SDLCALL SDL_Vulkan_CreateSurface(
		SDL_Window* window, VkInstance instance, VkSurfaceKHR* surface);
	extern void SDLCALL SDL_Vulkan_GetDrawableSize(SDL_Window* window, int* w, int* h);
}

#include <algorithm>
#include <atomic>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace hpl {

	namespace {

		const char* const gsWaylandSurfaceExtension = "VK_KHR_wayland_surface";
		const unsigned int glInvalidQueueFamily = std::numeric_limits<unsigned int>::max();
#if defined(__ANDROID__)
		const unsigned int glMinimumVulkanApiVersion = VK_API_VERSION_1_1;
#else
		const unsigned int glMinimumVulkanApiVersion = VK_API_VERSION_1_3;
#endif

		const char* VkResultName(VkResult aResult)
		{
			switch (aResult)
			{
			case VK_SUCCESS: return "VK_SUCCESS";
			case VK_NOT_READY: return "VK_NOT_READY";
			case VK_TIMEOUT: return "VK_TIMEOUT";
			case VK_EVENT_SET: return "VK_EVENT_SET";
			case VK_EVENT_RESET: return "VK_EVENT_RESET";
			case VK_INCOMPLETE: return "VK_INCOMPLETE";
			case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
			case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
			case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
			case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
			case VK_ERROR_MEMORY_MAP_FAILED: return "VK_ERROR_MEMORY_MAP_FAILED";
			case VK_ERROR_LAYER_NOT_PRESENT: return "VK_ERROR_LAYER_NOT_PRESENT";
			case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
			case VK_ERROR_FEATURE_NOT_PRESENT: return "VK_ERROR_FEATURE_NOT_PRESENT";
			case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
			case VK_ERROR_TOO_MANY_OBJECTS: return "VK_ERROR_TOO_MANY_OBJECTS";
			case VK_ERROR_FORMAT_NOT_SUPPORTED: return "VK_ERROR_FORMAT_NOT_SUPPORTED";
			case VK_ERROR_FRAGMENTED_POOL: return "VK_ERROR_FRAGMENTED_POOL";
#ifdef VK_ERROR_UNKNOWN
			case VK_ERROR_UNKNOWN: return "VK_ERROR_UNKNOWN";
#endif
			case VK_ERROR_SURFACE_LOST_KHR: return "VK_ERROR_SURFACE_LOST_KHR";
			case VK_ERROR_NATIVE_WINDOW_IN_USE_KHR: return "VK_ERROR_NATIVE_WINDOW_IN_USE_KHR";
			case VK_SUBOPTIMAL_KHR: return "VK_SUBOPTIMAL_KHR";
			case VK_ERROR_OUT_OF_DATE_KHR: return "VK_ERROR_OUT_OF_DATE_KHR";
			case VK_ERROR_INCOMPATIBLE_DISPLAY_KHR: return "VK_ERROR_INCOMPATIBLE_DISPLAY_KHR";
#ifdef VK_ERROR_VALIDATION_FAILED_EXT
			case VK_ERROR_VALIDATION_FAILED_EXT: return "VK_ERROR_VALIDATION_FAILED_EXT";
#endif
			default: return "unknown VkResult";
			}
		}

		bool HasExtension(const std::vector<VkExtensionProperties>& avExtensions, const char* apName)
		{
			for (size_t i = 0; i < avExtensions.size(); ++i)
			{
				if (std::strcmp(avExtensions[i].extensionName, apName) == 0) return true;
			}
			return false;
		}

		bool HasLayer(const std::vector<VkLayerProperties>& avLayers, const char* apName)
		{
			for (size_t i = 0; i < avLayers.size(); ++i)
			{
				if (std::strcmp(avLayers[i].layerName, apName) == 0) return true;
			}
			return false;
		}

		bool HasName(const std::vector<const char*>& avNames, const char* apName)
		{
			for (size_t i = 0; i < avNames.size(); ++i)
			{
				if (std::strcmp(avNames[i], apName) == 0) return true;
			}
			return false;
		}

		VKAPI_ATTR VkBool32 VKAPI_CALL VulkanDebugCallback(
			VkDebugUtilsMessageSeverityFlagBitsEXT aSeverity,
			VkDebugUtilsMessageTypeFlagsEXT,
			const VkDebugUtilsMessengerCallbackDataEXT* apCallbackData,
			void*)
		{
			const char* pMessage = apCallbackData && apCallbackData->pMessage
				? apCallbackData->pMessage : "(no validation message)";

			if ((aSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) != 0)
				Error("[Vulkan validation] %s\n", pMessage);
			else if ((aSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) != 0)
				Warning("[Vulkan validation] %s\n", pMessage);
			else
				Log("[Vulkan validation] %s\n", pMessage);

			return VK_FALSE;
		}

		VkDebugUtilsMessengerCreateInfoEXT MakeDebugMessengerCreateInfo()
		{
			VkDebugUtilsMessengerCreateInfoEXT info;
			std::memset(&info, 0, sizeof(info));
			info.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
			info.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
				VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
			info.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
				VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
				VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
			info.pfnUserCallback = VulkanDebugCallback;
			return info;
		}

		struct cQueueFamilies
		{
			cQueueFamilies()
				: mlGraphics(glInvalidQueueFamily), mlPresent(glInvalidQueueFamily)
			{
			}

			bool IsComplete() const
			{
				return mlGraphics != glInvalidQueueFamily && mlPresent != glInvalidQueueFamily;
			}

			unsigned int mlGraphics;
			unsigned int mlPresent;
		};

		struct cSwapchainSupport
		{
			VkSurfaceCapabilitiesKHR mCapabilities;
			std::vector<VkSurfaceFormatKHR> mvFormats;
			std::vector<VkPresentModeKHR> mvPresentModes;

			cSwapchainSupport()
			{
				std::memset(&mCapabilities, 0, sizeof(mCapabilities));
			}
		};

		struct cFrameData
		{
			cFrameData()
				: mCommandBuffer(VK_NULL_HANDLE), mImageAvailable(VK_NULL_HANDLE),
				  mInFlight(VK_NULL_HANDLE)
			{
			}

			VkCommandBuffer mCommandBuffer;
			VkSemaphore mImageAvailable;
			VkFence mInFlight;
		};

		VkSurfaceFormatKHR ChooseSurfaceFormat(const std::vector<VkSurfaceFormatKHR>& avFormats)
		{
			// VK_FORMAT_UNDEFINED is the legacy WSI indication that the application
			// may choose any format while retaining the reported color space.
			if (avFormats.size() == 1 && avFormats[0].format == VK_FORMAT_UNDEFINED)
			{
				VkSurfaceFormatKHR chosen;
				chosen.format = VK_FORMAT_B8G8R8A8_UNORM;
				chosen.colorSpace = avFormats[0].colorSpace;
				return chosen;
			}

			VkSurfaceFormatKHR chosen = avFormats[0];

			for (size_t i = 0; i < avFormats.size(); ++i)
			{
				if (avFormats[i].format == VK_FORMAT_B8G8R8A8_UNORM &&
					avFormats[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
					return avFormats[i];
			}

			for (size_t i = 0; i < avFormats.size(); ++i)
			{
				if (avFormats[i].format == VK_FORMAT_R8G8B8A8_UNORM &&
					avFormats[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
					return avFormats[i];
			}

			return chosen;
		}

		bool HasPresentMode(const std::vector<VkPresentModeKHR>& avModes,
			VkPresentModeKHR aMode)
		{
			return std::find(avModes.begin(), avModes.end(), aMode) != avModes.end();
		}

		const char* PresentModeName(VkPresentModeKHR aMode)
		{
			switch(aMode)
			{
			case VK_PRESENT_MODE_IMMEDIATE_KHR: return "immediate";
			case VK_PRESENT_MODE_MAILBOX_KHR: return "mailbox";
			case VK_PRESENT_MODE_FIFO_KHR: return "FIFO";
			case VK_PRESENT_MODE_FIFO_RELAXED_KHR: return "FIFO relaxed";
			default: return "unknown";
			}
		}

		VkPresentModeKHR ChoosePresentMode(const std::vector<VkPresentModeKHR>& avModes,
			bool abVsync, bool abAdaptive)
		{
			if(abVsync)
			{
				if(abAdaptive && HasPresentMode(avModes, VK_PRESENT_MODE_FIFO_RELAXED_KHR))
					return VK_PRESENT_MODE_FIFO_RELAXED_KHR;
				return VK_PRESENT_MODE_FIFO_KHR;
			}

			// Immediate is the only core mode that is genuinely decoupled from
			// vertical blanking. Prefer it for an explicitly unlocked request;
			// mailbox remains the low-latency tear-free fallback, followed by the
			// specification-guaranteed FIFO mode.
			if(HasPresentMode(avModes, VK_PRESENT_MODE_IMMEDIATE_KHR))
				return VK_PRESENT_MODE_IMMEDIATE_KHR;
			if(HasPresentMode(avModes, VK_PRESENT_MODE_MAILBOX_KHR))
				return VK_PRESENT_MODE_MAILBOX_KHR;
			return VK_PRESENT_MODE_FIFO_KHR;
		}

		VkCompositeAlphaFlagBitsKHR ChooseCompositeAlpha(VkCompositeAlphaFlagsKHR aSupported)
		{
			const VkCompositeAlphaFlagBitsKHR modes[] = {
				VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
				VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
				VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
				VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR
			};

			for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); ++i)
			{
				if ((aSupported & modes[i]) != 0) return modes[i];
			}
			return VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
		}

		void SourceMaskForLayout(VkImageLayout aLayout,
			VkPipelineStageFlags& aStage, VkAccessFlags& aAccess)
		{
			switch (aLayout)
			{
			case VK_IMAGE_LAYOUT_UNDEFINED:
				aStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
				aAccess = 0;
				break;
			case VK_IMAGE_LAYOUT_PRESENT_SRC_KHR:
				aStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
				aAccess = 0;
				break;
			case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
				// BeginFrame's transfer clear is made available before entering this
				// layout. Include it here as well as any later attachment writes so the
				// clear-only path has an explicit dependency into presentation.
				aStage = VK_PIPELINE_STAGE_TRANSFER_BIT |
					VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
				aAccess = VK_ACCESS_TRANSFER_WRITE_BIT |
					VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
				break;
			case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
				aStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
				aAccess = VK_ACCESS_TRANSFER_WRITE_BIT;
				break;
			case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
				aStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
				aAccess = VK_ACCESS_TRANSFER_READ_BIT;
				break;
			case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
				aStage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
				aAccess = VK_ACCESS_SHADER_READ_BIT;
				break;
			default:
				aStage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
				aAccess = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
				break;
			}
		}

	}

	struct cVulkanContext::cImpl
	{
		cImpl()
			: mpWindow(NULL), mbInitialized(false), mbWayland(false), mbFrameActive(false),
			  mbAcquireWaitPending(false),
			  mbSwapchainDirty(false), mbSurfaceDirty(false), mbSurfaceAvailable(true),
			  mbEventWatchInstalled(false), mbExtentMismatchReported(false),
			  mbValidationEnabled(false), mbDeviceLost(false),
			  mbVsyncEnabled(true), mbAdaptiveVsync(false),
			  mlFramesInFlight(0), mlCurrentFrame(0), mlCurrentImage(0),
			  mlFrameRecordingGeneration(0), mlInstanceApiVersion(VK_API_VERSION_1_0),
			  mDynamicRenderingPath(eVulkanDynamicRenderingPath_Unavailable),
			  mInstance(VK_NULL_HANDLE), mDebugMessenger(VK_NULL_HANDLE),
			  mSurface(VK_NULL_HANDLE), mPhysicalDevice(VK_NULL_HANDLE),
			  mDevice(VK_NULL_HANDLE), mGraphicsQueue(VK_NULL_HANDLE),
			  mPresentQueue(VK_NULL_HANDLE), mlGraphicsQueueFamily(glInvalidQueueFamily),
			  mlPresentQueueFamily(glInvalidQueueFamily), mCommandPool(VK_NULL_HANDLE),
			  mpCmdBeginRendering(NULL), mpCmdEndRendering(NULL),
			  mSwapchain(VK_NULL_HANDLE), mSwapchainFormat(VK_FORMAT_UNDEFINED),
			  mSwapchainImageUsage(0), mlSwapchainGeneration(0),
			  mPresentMode(VK_PRESENT_MODE_FIFO_KHR),
			  mSwapchainColorSpace(VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
		{
			mSwapchainExtent.width = 0;
			mSwapchainExtent.height = 0;
			mAndroidLockedExtent.width = 0;
			mAndroidLockedExtent.height = 0;
		}

#if defined(__ANDROID__)
		static int SDLCALL AndroidLifecycleEventWatch(void* apUserData, SDL_Event* apEvent)
		{
			cImpl* pImpl = static_cast<cImpl*>(apUserData);
			if(pImpl == NULL || apEvent == NULL) return 1;

			switch(apEvent->type)
			{
			case SDL_APP_WILLENTERBACKGROUND:
			case SDL_APP_DIDENTERBACKGROUND:
				pImpl->mbSurfaceAvailable.store(false, std::memory_order_release);
				pImpl->mbSurfaceDirty.store(true, std::memory_order_release);
				break;
			case SDL_APP_WILLENTERFOREGROUND:
			case SDL_APP_DIDENTERFOREGROUND:
				pImpl->mbSurfaceAvailable.store(true, std::memory_order_release);
				pImpl->mbSurfaceDirty.store(true, std::memory_order_release);
				break;
			case SDL_WINDOWEVENT:
				if(apEvent->window.event == SDL_WINDOWEVENT_RESTORED ||
				   apEvent->window.event == SDL_WINDOWEVENT_SHOWN)
				{
					pImpl->mbSurfaceAvailable.store(true, std::memory_order_release);
					pImpl->mbSurfaceDirty.store(true, std::memory_order_release);
				}
				break;
			default:
				break;
			}
			return 1;
		}
#endif

		bool VkSucceeded(VkResult aResult, const char* apOperation) const
		{
			if (aResult == VK_SUCCESS) return true;
			Error("[Vulkan] %s failed: %s (%d).\n", apOperation, VkResultName(aResult), (int)aResult);
			return false;
		}

		bool QuerySwapchainSupport(VkPhysicalDevice aPhysicalDevice, cSwapchainSupport& aSupport) const
		{
			VkResult result = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(
				aPhysicalDevice, mSurface, &aSupport.mCapabilities);
			if (!VkSucceeded(result, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR")) return false;

			unsigned int count = 0;
			result = vkGetPhysicalDeviceSurfaceFormatsKHR(aPhysicalDevice, mSurface, &count, NULL);
			if (result != VK_SUCCESS && result != VK_INCOMPLETE)
				return VkSucceeded(result, "vkGetPhysicalDeviceSurfaceFormatsKHR(count)");

			aSupport.mvFormats.resize(count);
			if (count > 0)
			{
				result = vkGetPhysicalDeviceSurfaceFormatsKHR(
					aPhysicalDevice, mSurface, &count, &aSupport.mvFormats[0]);
				if (result != VK_SUCCESS && result != VK_INCOMPLETE)
					return VkSucceeded(result, "vkGetPhysicalDeviceSurfaceFormatsKHR");
				aSupport.mvFormats.resize(count);
			}

			count = 0;
			result = vkGetPhysicalDeviceSurfacePresentModesKHR(aPhysicalDevice, mSurface, &count, NULL);
			if (result != VK_SUCCESS && result != VK_INCOMPLETE)
				return VkSucceeded(result, "vkGetPhysicalDeviceSurfacePresentModesKHR(count)");

			aSupport.mvPresentModes.resize(count);
			if (count > 0)
			{
				result = vkGetPhysicalDeviceSurfacePresentModesKHR(
					aPhysicalDevice, mSurface, &count, &aSupport.mvPresentModes[0]);
				if (result != VK_SUCCESS && result != VK_INCOMPLETE)
					return VkSucceeded(result, "vkGetPhysicalDeviceSurfacePresentModesKHR");
				aSupport.mvPresentModes.resize(count);
			}

			return true;
		}

		bool FindQueueFamilies(VkPhysicalDevice aPhysicalDevice, cQueueFamilies& aFamilies) const
		{
			unsigned int count = 0;
			vkGetPhysicalDeviceQueueFamilyProperties(aPhysicalDevice, &count, NULL);
			if (count == 0) return false;

			std::vector<VkQueueFamilyProperties> properties(count);
			vkGetPhysicalDeviceQueueFamilyProperties(aPhysicalDevice, &count, &properties[0]);

			// Prefer one queue family that can both render and present. It avoids an
			// ownership transfer on the common Wayland/Mesa path.
			for (unsigned int i = 0; i < count; ++i)
			{
				VkBool32 present = VK_FALSE;
				VkResult result = vkGetPhysicalDeviceSurfaceSupportKHR(aPhysicalDevice, i, mSurface, &present);
				if (result != VK_SUCCESS) continue;
				if (properties[i].queueCount > 0 &&
					(properties[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0 && present == VK_TRUE)
				{
					aFamilies.mlGraphics = i;
					aFamilies.mlPresent = i;
					return true;
				}
			}

			for (unsigned int i = 0; i < count; ++i)
			{
				if (properties[i].queueCount == 0) continue;
				if (aFamilies.mlGraphics == glInvalidQueueFamily &&
					(properties[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0)
					aFamilies.mlGraphics = i;

				VkBool32 present = VK_FALSE;
				VkResult result = vkGetPhysicalDeviceSurfaceSupportKHR(aPhysicalDevice, i, mSurface, &present);
				if (result == VK_SUCCESS && present == VK_TRUE &&
					aFamilies.mlPresent == glInvalidQueueFamily)
					aFamilies.mlPresent = i;
			}

			return aFamilies.IsComplete();
		}

		bool CreateInstance(const cVulkanContextCreateInfo& aCreateInfo)
		{
			PFN_vkEnumerateInstanceVersion pEnumerateInstanceVersion =
				reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
					vkGetInstanceProcAddr(VK_NULL_HANDLE, "vkEnumerateInstanceVersion"));
			unsigned int loaderVersion = VK_API_VERSION_1_0;
			if (pEnumerateInstanceVersion != NULL &&
				pEnumerateInstanceVersion(&loaderVersion) != VK_SUCCESS)
			{
				Error("[Vulkan] vkEnumerateInstanceVersion failed.\n");
				return false;
			}
			if (loaderVersion < glMinimumVulkanApiVersion)
			{
				Error("[Vulkan] Vulkan %u.%u or newer is required on this platform; "
					"the loader reports %u.%u.%u.\n",
					VK_VERSION_MAJOR(glMinimumVulkanApiVersion),
					VK_VERSION_MINOR(glMinimumVulkanApiVersion),
					VK_VERSION_MAJOR(loaderVersion), VK_VERSION_MINOR(loaderVersion),
					VK_VERSION_PATCH(loaderVersion));
				return false;
			}
			mlInstanceApiVersion = std::min(loaderVersion,
				static_cast<unsigned int>(VK_API_VERSION_1_3));

			unsigned int sdlExtensionCount = 0;
			if (SDL_Vulkan_GetInstanceExtensions(mpWindow, &sdlExtensionCount, NULL) != SDL_TRUE)
			{
				Error("[Vulkan] SDL_Vulkan_GetInstanceExtensions(count) failed: %s\n", SDL_GetError());
				return false;
			}

			std::vector<const char*> extensions(sdlExtensionCount);
			if (sdlExtensionCount > 0 &&
				SDL_Vulkan_GetInstanceExtensions(mpWindow, &sdlExtensionCount, &extensions[0]) != SDL_TRUE)
			{
				Error("[Vulkan] SDL_Vulkan_GetInstanceExtensions(names) failed: %s\n", SDL_GetError());
				return false;
			}
			extensions.resize(sdlExtensionCount);

			if (aCreateInfo.mbRequireWayland && !HasName(extensions, gsWaylandSurfaceExtension))
			{
				Error("[Vulkan] SDL did not request %s for this window; it is not a native Wayland Vulkan window.\n",
					gsWaylandSurfaceExtension);
				return false;
			}

			unsigned int availableExtensionCount = 0;
			VkResult result = vkEnumerateInstanceExtensionProperties(NULL, &availableExtensionCount, NULL);
			if (!VkSucceeded(result, "vkEnumerateInstanceExtensionProperties(count)")) return false;
			std::vector<VkExtensionProperties> availableExtensions(availableExtensionCount);
			if (availableExtensionCount > 0)
			{
				result = vkEnumerateInstanceExtensionProperties(
					NULL, &availableExtensionCount, &availableExtensions[0]);
				if (result != VK_SUCCESS && result != VK_INCOMPLETE)
					return VkSucceeded(result, "vkEnumerateInstanceExtensionProperties");
				availableExtensions.resize(availableExtensionCount);
			}

			for (size_t i = 0; i < extensions.size(); ++i)
			{
				if (!HasExtension(availableExtensions, extensions[i]))
				{
					Error("[Vulkan] SDL requires unavailable instance extension '%s'.\n", extensions[i]);
					return false;
				}
			}

			std::vector<const char*> layers;
			if (aCreateInfo.mbEnableValidation)
			{
				unsigned int layerCount = 0;
				result = vkEnumerateInstanceLayerProperties(&layerCount, NULL);
				if (!VkSucceeded(result, "vkEnumerateInstanceLayerProperties(count)")) return false;
				std::vector<VkLayerProperties> availableLayers(layerCount);
				if (layerCount > 0)
				{
					result = vkEnumerateInstanceLayerProperties(&layerCount, &availableLayers[0]);
					if (result != VK_SUCCESS && result != VK_INCOMPLETE)
						return VkSucceeded(result, "vkEnumerateInstanceLayerProperties");
					availableLayers.resize(layerCount);
				}

				if (HasLayer(availableLayers, "VK_LAYER_KHRONOS_validation"))
				{
					layers.push_back("VK_LAYER_KHRONOS_validation");
					mbValidationEnabled = true;
				}
				else
				{
					Warning("[Vulkan] Validation was requested, but VK_LAYER_KHRONOS_validation is not installed; continuing without it.\n");
				}
			}

			if (mbValidationEnabled && HasExtension(availableExtensions, VK_EXT_DEBUG_UTILS_EXTENSION_NAME) &&
				!HasName(extensions, VK_EXT_DEBUG_UTILS_EXTENSION_NAME))
				extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);

			VkApplicationInfo appInfo;
			std::memset(&appInfo, 0, sizeof(appInfo));
			appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
			appInfo.pApplicationName = msApplicationName.c_str();
			appInfo.applicationVersion = aCreateInfo.mlApplicationVersion;
			appInfo.pEngineName = "HPL2";
			appInfo.engineVersion = VK_MAKE_VERSION(2, 0, 0);
			appInfo.apiVersion = mlInstanceApiVersion;

			VkDebugUtilsMessengerCreateInfoEXT debugInfo = MakeDebugMessengerCreateInfo();
			VkInstanceCreateInfo createInfo;
			std::memset(&createInfo, 0, sizeof(createInfo));
			createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
			createInfo.pApplicationInfo = &appInfo;
			createInfo.enabledExtensionCount = static_cast<unsigned int>(extensions.size());
			createInfo.ppEnabledExtensionNames = extensions.empty() ? NULL : &extensions[0];
			createInfo.enabledLayerCount = static_cast<unsigned int>(layers.size());
			createInfo.ppEnabledLayerNames = layers.empty() ? NULL : &layers[0];
			if (mbValidationEnabled && HasName(extensions, VK_EXT_DEBUG_UTILS_EXTENSION_NAME))
				createInfo.pNext = &debugInfo;

			result = vkCreateInstance(&createInfo, NULL, &mInstance);
			if (!VkSucceeded(result, "vkCreateInstance")) return false;

			Log("[Vulkan] Created Vulkan %u.%u instance (loader %u.%u.%u, "
				"%u SDL WSI extensions).\n",
				VK_VERSION_MAJOR(mlInstanceApiVersion),
				VK_VERSION_MINOR(mlInstanceApiVersion),
				VK_VERSION_MAJOR(loaderVersion), VK_VERSION_MINOR(loaderVersion),
				VK_VERSION_PATCH(loaderVersion), sdlExtensionCount);

			if (mbValidationEnabled && HasName(extensions, VK_EXT_DEBUG_UTILS_EXTENSION_NAME))
			{
				PFN_vkCreateDebugUtilsMessengerEXT pCreateDebugMessenger =
					reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
						vkGetInstanceProcAddr(mInstance, "vkCreateDebugUtilsMessengerEXT"));
				if (pCreateDebugMessenger != NULL)
				{
					result = pCreateDebugMessenger(mInstance, &debugInfo, NULL, &mDebugMessenger);
					if (!VkSucceeded(result, "vkCreateDebugUtilsMessengerEXT"))
						mDebugMessenger = VK_NULL_HANDLE;
				}
			}

			return true;
		}

		bool CreateSurface()
		{
			if (SDL_Vulkan_CreateSurface(mpWindow, mInstance, &mSurface) != SDL_TRUE)
			{
				Error("[Vulkan] SDL_Vulkan_CreateSurface failed: %s\n", SDL_GetError());
				return false;
			}
			Log("[Vulkan] SDL created a native %s VkSurfaceKHR.\n", mbWayland ? "Wayland" : "platform");
			return true;
		}

		bool SelectPhysicalDevice()
		{
			unsigned int deviceCount = 0;
			VkResult result = vkEnumeratePhysicalDevices(mInstance, &deviceCount, NULL);
			if (!VkSucceeded(result, "vkEnumeratePhysicalDevices(count)")) return false;
			if (deviceCount == 0)
			{
				Error("[Vulkan] No Vulkan physical devices were found.\n");
				return false;
			}

			std::vector<VkPhysicalDevice> devices(deviceCount);
			result = vkEnumeratePhysicalDevices(mInstance, &deviceCount, &devices[0]);
			if (!VkSucceeded(result, "vkEnumeratePhysicalDevices")) return false;

			unsigned int bestScore = 0;
			VkPhysicalDevice bestDevice = VK_NULL_HANDLE;
			cQueueFamilies bestFamilies;
			eVulkanDynamicRenderingPath bestDynamicRenderingPath =
				eVulkanDynamicRenderingPath_Unavailable;

			for (unsigned int i = 0; i < deviceCount; ++i)
			{
				VkPhysicalDeviceProperties properties;
				VkPhysicalDeviceFeatures features;
				vkGetPhysicalDeviceProperties(devices[i], &properties);
				vkGetPhysicalDeviceFeatures(devices[i], &features);

				std::string rejection;
				if (properties.apiVersion < glMinimumVulkanApiVersion)
					rejection += "the platform's minimum Vulkan API is not supported; ";
				VkPhysicalDeviceFeatures selectedFeatures;
				if (!SelectVulkanDeviceFeatures(features, selectedFeatures))
				{
					if (features.independentBlend != VK_TRUE)
						rejection += "independentBlend is unavailable; ";
				}

				cQueueFamilies families;
				if (!FindQueueFamilies(devices[i], families))
					rejection += "no graphics/present queue combination; ";

				unsigned int extensionCount = 0;
				result = vkEnumerateDeviceExtensionProperties(devices[i], NULL, &extensionCount, NULL);
				std::vector<VkExtensionProperties> deviceExtensions;
				if (result == VK_SUCCESS)
				{
					deviceExtensions.resize(extensionCount);
					if (extensionCount > 0)
						result = vkEnumerateDeviceExtensionProperties(
							devices[i], NULL, &extensionCount, &deviceExtensions[0]);
				}
				if (result != VK_SUCCESS || !HasExtension(deviceExtensions, VK_KHR_SWAPCHAIN_EXTENSION_NAME))
					rejection += "VK_KHR_swapchain is unavailable; ";

				const bool hasDynamicRenderingExtension = result == VK_SUCCESS &&
					HasExtension(deviceExtensions, VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME);
				const bool hasDepthStencilResolveExtension = result == VK_SUCCESS &&
					HasExtension(deviceExtensions,
						VK_KHR_DEPTH_STENCIL_RESOLVE_EXTENSION_NAME);
				const bool hasCreateRenderPass2Extension = result == VK_SUCCESS &&
					HasExtension(deviceExtensions,
						VK_KHR_CREATE_RENDERPASS_2_EXTENSION_NAME);
				const bool dynamicDependenciesAreCore =
					mlInstanceApiVersion >= VK_API_VERSION_1_2 &&
					properties.apiVersion >= VK_API_VERSION_1_2;
				if(hasDynamicRenderingExtension && !dynamicDependenciesAreCore)
				{
					if(!hasCreateRenderPass2Extension)
						rejection += "VK_KHR_create_renderpass2 is required by "
							"VK_KHR_dynamic_rendering on Vulkan 1.1; ";
					if(!hasDepthStencilResolveExtension)
						rejection += "VK_KHR_depth_stencil_resolve is required by "
							"VK_KHR_dynamic_rendering on Vulkan 1.1; ";
				}
				const bool canUseCoreDynamicRendering =
					mlInstanceApiVersion >= VK_API_VERSION_1_3 &&
					properties.apiVersion >= VK_API_VERSION_1_3;
				VkBool32 dynamicRenderingFeature = VK_FALSE;
				if(canUseCoreDynamicRendering)
				{
					VkPhysicalDeviceVulkan13Features features13;
					std::memset(&features13, 0, sizeof(features13));
					features13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
					VkPhysicalDeviceFeatures2 features2;
					std::memset(&features2, 0, sizeof(features2));
					features2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
					features2.pNext = &features13;
					vkGetPhysicalDeviceFeatures2(devices[i], &features2);
					dynamicRenderingFeature = features13.dynamicRendering;
				}
				else if(properties.apiVersion >= VK_API_VERSION_1_1 &&
					mlInstanceApiVersion >= VK_API_VERSION_1_1 &&
					hasDynamicRenderingExtension)
				{
					VkPhysicalDeviceDynamicRenderingFeaturesKHR dynamicFeatures;
					std::memset(&dynamicFeatures, 0, sizeof(dynamicFeatures));
					dynamicFeatures.sType =
						VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES_KHR;
					VkPhysicalDeviceFeatures2 features2;
					std::memset(&features2, 0, sizeof(features2));
					features2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
					features2.pNext = &dynamicFeatures;
					vkGetPhysicalDeviceFeatures2(devices[i], &features2);
					dynamicRenderingFeature = dynamicFeatures.dynamicRendering;
				}
				const eVulkanDynamicRenderingPath dynamicRenderingPath =
					SelectVulkanDynamicRenderingPath(mlInstanceApiVersion,
						properties.apiVersion, hasDynamicRenderingExtension,
						hasDepthStencilResolveExtension,
						hasCreateRenderPass2Extension,
						dynamicRenderingFeature == VK_TRUE);
				if(dynamicRenderingPath == eVulkanDynamicRenderingPath_Unavailable)
					rejection += "dynamic rendering is unavailable in core or "
						"VK_KHR_dynamic_rendering; ";

				cSwapchainSupport support;
				if (rejection.empty() && !QuerySwapchainSupport(devices[i], support))
					rejection += "surface capabilities could not be queried; ";
				if (rejection.empty() && (support.mvFormats.empty() || support.mvPresentModes.empty()))
					rejection += "surface has no format or present mode; ";
				const VkImageUsageFlags requiredUsage =
					VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
				if (rejection.empty() &&
					(support.mCapabilities.supportedUsageFlags & requiredUsage) != requiredUsage)
					rejection += "surface images cannot be color attachments and transfer destinations; ";

				if (!rejection.empty())
				{
					Warning("[Vulkan] Rejecting GPU '%s': %s\n", properties.deviceName, rejection.c_str());
					continue;
				}

				unsigned int score = properties.limits.maxImageDimension2D / 1024;
				if (properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) score += 1000;
				else if (properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) score += 500;
				if (families.mlGraphics == families.mlPresent) score += 100;

				Log("[Vulkan] Compatible GPU: '%s', Vulkan %u.%u.%u, score %u.\n",
					properties.deviceName, VK_VERSION_MAJOR(properties.apiVersion),
					VK_VERSION_MINOR(properties.apiVersion), VK_VERSION_PATCH(properties.apiVersion), score);

				if (bestDevice == VK_NULL_HANDLE || score > bestScore)
				{
					bestDevice = devices[i];
					bestScore = score;
					bestFamilies = families;
					bestDynamicRenderingPath = dynamicRenderingPath;
				}
			}

			if (bestDevice == VK_NULL_HANDLE)
			{
				Error("[Vulkan] No device satisfies HPL2's Vulkan renderer requirements.\n");
				return false;
			}

			mPhysicalDevice = bestDevice;
			mDynamicRenderingPath = bestDynamicRenderingPath;
			mlGraphicsQueueFamily = bestFamilies.mlGraphics;
			mlPresentQueueFamily = bestFamilies.mlPresent;

			VkPhysicalDeviceProperties properties;
			vkGetPhysicalDeviceProperties(mPhysicalDevice, &properties);
			Log("[Vulkan] Selected GPU '%s' (graphics queue %u, present queue %u).\n",
				properties.deviceName, mlGraphicsQueueFamily, mlPresentQueueFamily);
			return true;
		}

		bool CreateDevice()
		{
			const float queuePriority = 1.0f;
			std::vector<unsigned int> queueFamilies;
			queueFamilies.push_back(mlGraphicsQueueFamily);
			if (mlPresentQueueFamily != mlGraphicsQueueFamily)
				queueFamilies.push_back(mlPresentQueueFamily);

			std::vector<VkDeviceQueueCreateInfo> queueInfos(queueFamilies.size());
			for (size_t i = 0; i < queueFamilies.size(); ++i)
			{
				std::memset(&queueInfos[i], 0, sizeof(queueInfos[i]));
				queueInfos[i].sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
				queueInfos[i].queueFamilyIndex = queueFamilies[i];
				queueInfos[i].queueCount = 1;
				queueInfos[i].pQueuePriorities = &queuePriority;
			}

			VkPhysicalDeviceFeatures availableFeatures;
			vkGetPhysicalDeviceFeatures(mPhysicalDevice, &availableFeatures);
			VkPhysicalDeviceFeatures features;
			if (!SelectVulkanDeviceFeatures(availableFeatures, features))
			{
				Error("[Vulkan] Selected device lost a required core feature.\n");
				return false;
			}

			VkPhysicalDeviceVulkan13Features features13;
			std::memset(&features13, 0, sizeof(features13));
			features13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
			features13.dynamicRendering = VK_TRUE;
			VkPhysicalDeviceDynamicRenderingFeaturesKHR dynamicFeatures;
			std::memset(&dynamicFeatures, 0, sizeof(dynamicFeatures));
			dynamicFeatures.sType =
				VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES_KHR;
			dynamicFeatures.dynamicRendering = VK_TRUE;

			std::vector<const char*> extensions;
			extensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
			const void* pDynamicFeatures = &features13;
			if(mDynamicRenderingPath == eVulkanDynamicRenderingPath_KhrExtension)
			{
				extensions.push_back(VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME);
				VkPhysicalDeviceProperties properties;
				vkGetPhysicalDeviceProperties(mPhysicalDevice, &properties);
				if(mlInstanceApiVersion < VK_API_VERSION_1_2 ||
					properties.apiVersion < VK_API_VERSION_1_2)
				{
					extensions.push_back(
						VK_KHR_CREATE_RENDERPASS_2_EXTENSION_NAME);
					extensions.push_back(
						VK_KHR_DEPTH_STENCIL_RESOLVE_EXTENSION_NAME);
				}
				pDynamicFeatures = &dynamicFeatures;
			}
			else if(mDynamicRenderingPath != eVulkanDynamicRenderingPath_Core13)
			{
				Error("[Vulkan] Selected device has no dynamic-rendering path.\n");
				return false;
			}
			VkDeviceCreateInfo createInfo;
			std::memset(&createInfo, 0, sizeof(createInfo));
			createInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
			createInfo.queueCreateInfoCount = static_cast<unsigned int>(queueInfos.size());
			createInfo.pQueueCreateInfos = &queueInfos[0];
			createInfo.enabledExtensionCount =
				static_cast<unsigned int>(extensions.size());
			createInfo.ppEnabledExtensionNames = &extensions[0];
			createInfo.pEnabledFeatures = &features;
			createInfo.pNext = pDynamicFeatures;

			VkResult result = vkCreateDevice(mPhysicalDevice, &createInfo, NULL, &mDevice);
			if (!VkSucceeded(result, "vkCreateDevice")) return false;

			const bool useKhrDynamicRendering =
				mDynamicRenderingPath == eVulkanDynamicRenderingPath_KhrExtension;
			mpCmdBeginRendering = reinterpret_cast<PFN_vkCmdBeginRenderingKHR>(
				vkGetDeviceProcAddr(mDevice, useKhrDynamicRendering
					? "vkCmdBeginRenderingKHR" : "vkCmdBeginRendering"));
			mpCmdEndRendering = reinterpret_cast<PFN_vkCmdEndRenderingKHR>(
				vkGetDeviceProcAddr(mDevice, useKhrDynamicRendering
					? "vkCmdEndRenderingKHR" : "vkCmdEndRendering"));
			if(mpCmdBeginRendering == NULL || mpCmdEndRendering == NULL)
			{
				Error("[Vulkan] The selected %s dynamic-rendering entry points are unavailable.\n",
					useKhrDynamicRendering ? "KHR" : "core 1.3");
				return false;
			}

			vkGetDeviceQueue(mDevice, mlGraphicsQueueFamily, 0, &mGraphicsQueue);
			vkGetDeviceQueue(mDevice, mlPresentQueueFamily, 0, &mPresentQueue);
			if (features.shaderClipDistance != VK_TRUE)
				Log("[Vulkan] Shader clip distances are unavailable; clip planes will be evaluated per fragment.\n");
			if (features.textureCompressionBC != VK_TRUE)
				Log("[Vulkan] BC texture compression is unavailable; DXT textures will be decoded to RGBA8 during upload.\n");
			if (features.occlusionQueryPrecise != VK_TRUE)
				Log("[Vulkan] Precise occlusion queries are unavailable; conservative query results will be used.\n");
			if (features.samplerAnisotropy != VK_TRUE)
				Log("[Vulkan] Sampler anisotropy is unavailable; texture filtering will use 1x.\n");
			Log("[Vulkan] Logical device and presentation queues are ready "
				"(%s dynamic rendering).\n",
				useKhrDynamicRendering ? "VK_KHR" : "core 1.3");
			return true;
		}

		bool CreateCommandResources()
		{
			VkCommandPoolCreateInfo poolInfo;
			std::memset(&poolInfo, 0, sizeof(poolInfo));
			poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
			poolInfo.queueFamilyIndex = mlGraphicsQueueFamily;
			poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT |
				VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;

			VkResult result = vkCreateCommandPool(mDevice, &poolInfo, NULL, &mCommandPool);
			if (!VkSucceeded(result, "vkCreateCommandPool")) return false;

			mvFrames.resize(mlFramesInFlight);
			std::vector<VkCommandBuffer> commandBuffers(mlFramesInFlight);
			VkCommandBufferAllocateInfo allocateInfo;
			std::memset(&allocateInfo, 0, sizeof(allocateInfo));
			allocateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
			allocateInfo.commandPool = mCommandPool;
			allocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
			allocateInfo.commandBufferCount = mlFramesInFlight;

			result = vkAllocateCommandBuffers(mDevice, &allocateInfo, &commandBuffers[0]);
			if (!VkSucceeded(result, "vkAllocateCommandBuffers")) return false;
			for (unsigned int i = 0; i < mlFramesInFlight; ++i)
				mvFrames[i].mCommandBuffer = commandBuffers[i];

			return true;
		}

		bool CreateSyncObjects()
		{
			VkSemaphoreCreateInfo semaphoreInfo;
			std::memset(&semaphoreInfo, 0, sizeof(semaphoreInfo));
			semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

			VkFenceCreateInfo fenceInfo;
			std::memset(&fenceInfo, 0, sizeof(fenceInfo));
			fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
			fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

			for (unsigned int i = 0; i < mlFramesInFlight; ++i)
			{
				VkResult result = vkCreateSemaphore(
					mDevice, &semaphoreInfo, NULL, &mvFrames[i].mImageAvailable);
				if (!VkSucceeded(result, "vkCreateSemaphore(image available)")) return false;
				result = vkCreateFence(mDevice, &fenceInfo, NULL, &mvFrames[i].mInFlight);
				if (!VkSucceeded(result, "vkCreateFence(in flight)")) return false;
			}

			Log("[Vulkan] Allocated %u frame command buffers and synchronization sets.\n",
				mlFramesInFlight);
			return true;
		}

		void DestroySyncObjects()
		{
			if(mDevice == VK_NULL_HANDLE) return;
			for(size_t i = 0; i < mvFrames.size(); ++i)
			{
				if(mvFrames[i].mImageAvailable != VK_NULL_HANDLE)
					vkDestroySemaphore(mDevice, mvFrames[i].mImageAvailable, NULL);
				if(mvFrames[i].mInFlight != VK_NULL_HANDLE)
					vkDestroyFence(mDevice, mvFrames[i].mInFlight, NULL);
				mvFrames[i].mImageAvailable = VK_NULL_HANDLE;
				mvFrames[i].mInFlight = VK_NULL_HANDLE;
			}
			mbAcquireWaitPending = false;
		}

		VkExtent2D ChooseExtent(const VkSurfaceCapabilitiesKHR& aCapabilities,
			int alDrawableWidth, int alDrawableHeight) const
		{
			if (aCapabilities.currentExtent.width != std::numeric_limits<unsigned int>::max())
				return aCapabilities.currentExtent;

			VkExtent2D extent;
			extent.width = static_cast<unsigned int>(alDrawableWidth);
			extent.height = static_cast<unsigned int>(alDrawableHeight);
			extent.width = std::max(aCapabilities.minImageExtent.width,
				std::min(aCapabilities.maxImageExtent.width, extent.width));
			extent.height = std::max(aCapabilities.minImageExtent.height,
				std::min(aCapabilities.maxImageExtent.height, extent.height));
			return extent;
		}

		enum eSwapchainResult
		{
			eSwapchainResult_Success,
			eSwapchainResult_Deferred,
			eSwapchainResult_Failed
		};

		eSwapchainResult CreateOrRecreateSwapchain()
		{
			int drawableWidth = 0;
			int drawableHeight = 0;
			SDL_Vulkan_GetDrawableSize(mpWindow, &drawableWidth, &drawableHeight);
			if (drawableWidth <= 0 || drawableHeight <= 0)
			{
				mbSwapchainDirty = true;
				Log("[Vulkan] Swapchain creation deferred while the Wayland drawable is %dx%d.\n",
					drawableWidth, drawableHeight);
				return eSwapchainResult_Deferred;
			}

			cSwapchainSupport support;
			if (!QuerySwapchainSupport(mPhysicalDevice, support)) return eSwapchainResult_Failed;
			if (support.mvFormats.empty() || support.mvPresentModes.empty())
			{
				Error("[Vulkan] The Wayland surface currently exposes no swapchain format or present mode.\n");
				return eSwapchainResult_Failed;
			}

			const VkImageUsageFlags requiredUsage =
				VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
			if ((support.mCapabilities.supportedUsageFlags & requiredUsage) != requiredUsage)
			{
				Error("[Vulkan] Surface swapchain images do not support required usage flags 0x%x (available 0x%x).\n",
					(unsigned int)requiredUsage,
					(unsigned int)support.mCapabilities.supportedUsageFlags);
				return eSwapchainResult_Failed;
			}

			const VkSurfaceFormatKHR surfaceFormat = ChooseSurfaceFormat(support.mvFormats);
			const VkPresentModeKHR presentMode = ChoosePresentMode(
				support.mvPresentModes, mbVsyncEnabled, mbAdaptiveVsync);
			const VkExtent2D extent = ChooseExtent(support.mCapabilities, drawableWidth, drawableHeight);

#if defined(__ANDROID__)
			// Renderer, post-effect, GUI, and camera resources in this legacy engine
			// are sized once above the low-level backend. The Activity is fixed to
			// landscape/non-resizable, so a different drawable is normally a brief
			// system-UI transition. Defer instead of publishing an extent that would
			// make those upper resources stale; resume once the original size returns.
			if(mAndroidLockedExtent.width != 0 &&
			   (extent.width != mAndroidLockedExtent.width ||
				extent.height != mAndroidLockedExtent.height))
			{
				mbSwapchainDirty = true;
				if(!mbExtentMismatchReported)
				{
					Warning("[Vulkan] Deferring Android drawable extent %ux%u; "
						"the active renderer is locked to %ux%u.\n",
						extent.width, extent.height, mAndroidLockedExtent.width,
						mAndroidLockedExtent.height);
					mbExtentMismatchReported = true;
				}
				return eSwapchainResult_Deferred;
			}
			mbExtentMismatchReported = false;
#endif

			unsigned int imageCount = support.mCapabilities.minImageCount + 1;
			if (support.mCapabilities.maxImageCount > 0 && imageCount > support.mCapabilities.maxImageCount)
				imageCount = support.mCapabilities.maxImageCount;

			VkImageUsageFlags imageUsage = requiredUsage;
			if ((support.mCapabilities.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0)
				imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;

			unsigned int queueFamilies[] = { mlGraphicsQueueFamily, mlPresentQueueFamily };
			VkSwapchainCreateInfoKHR createInfo;
			std::memset(&createInfo, 0, sizeof(createInfo));
			createInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
			createInfo.surface = mSurface;
			createInfo.minImageCount = imageCount;
			createInfo.imageFormat = surfaceFormat.format;
			createInfo.imageColorSpace = surfaceFormat.colorSpace;
			createInfo.imageExtent = extent;
			createInfo.imageArrayLayers = 1;
			createInfo.imageUsage = imageUsage;
			if (mlGraphicsQueueFamily != mlPresentQueueFamily)
			{
				createInfo.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
				createInfo.queueFamilyIndexCount = 2;
				createInfo.pQueueFamilyIndices = queueFamilies;
			}
			else
			{
				createInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
			}
#if defined(__ANDROID__)
			// HPL renders in the logical landscape drawable orientation and does
			// not pre-rotate its projection or GUI. Request identity when Android
			// exposes it so SurfaceFlinger performs the display rotation.
			createInfo.preTransform =
				(support.mCapabilities.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) != 0
				? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
				: support.mCapabilities.currentTransform;
			Log("[Vulkan] Android surface transforms: supported=0x%x current=0x%x selected=0x%x.\n",
				(unsigned int)support.mCapabilities.supportedTransforms,
				(unsigned int)support.mCapabilities.currentTransform,
				(unsigned int)createInfo.preTransform);
#else
			createInfo.preTransform = support.mCapabilities.currentTransform;
#endif
			createInfo.compositeAlpha = ChooseCompositeAlpha(support.mCapabilities.supportedCompositeAlpha);
			createInfo.presentMode = presentMode;
			createInfo.clipped = VK_TRUE;
			createInfo.oldSwapchain = mSwapchain;

			VkSwapchainKHR newSwapchain = VK_NULL_HANDLE;
			VkResult result = vkCreateSwapchainKHR(mDevice, &createInfo, NULL, &newSwapchain);
			if (!VkSucceeded(result, "vkCreateSwapchainKHR")) return eSwapchainResult_Failed;

			unsigned int newImageCount = 0;
			result = vkGetSwapchainImagesKHR(mDevice, newSwapchain, &newImageCount, NULL);
			if (!VkSucceeded(result, "vkGetSwapchainImagesKHR(count)"))
			{
				vkDestroySwapchainKHR(mDevice, newSwapchain, NULL);
				// A successful vkCreateSwapchainKHR retires oldSwapchain even if a
				// later setup step fails. Do not leave that retired handle reusable.
				DestroySwapchain();
				return eSwapchainResult_Failed;
			}
			if (newImageCount == 0)
			{
				Error("[Vulkan] The newly created swapchain returned no images.\n");
				vkDestroySwapchainKHR(mDevice, newSwapchain, NULL);
				DestroySwapchain();
				return eSwapchainResult_Failed;
			}

			std::vector<VkImage> newImages(newImageCount);
			result = vkGetSwapchainImagesKHR(mDevice, newSwapchain, &newImageCount, &newImages[0]);
			if (!VkSucceeded(result, "vkGetSwapchainImagesKHR"))
			{
				vkDestroySwapchainKHR(mDevice, newSwapchain, NULL);
				DestroySwapchain();
				return eSwapchainResult_Failed;
			}
			newImages.resize(newImageCount);

			std::vector<VkImageView> newViews(newImageCount, VK_NULL_HANDLE);
			for (unsigned int i = 0; i < newImageCount; ++i)
			{
				VkImageViewCreateInfo viewInfo;
				std::memset(&viewInfo, 0, sizeof(viewInfo));
				viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
				viewInfo.image = newImages[i];
				viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
				viewInfo.format = surfaceFormat.format;
				viewInfo.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
				viewInfo.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
				viewInfo.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
				viewInfo.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
				viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
				viewInfo.subresourceRange.baseMipLevel = 0;
				viewInfo.subresourceRange.levelCount = 1;
				viewInfo.subresourceRange.baseArrayLayer = 0;
				viewInfo.subresourceRange.layerCount = 1;

				result = vkCreateImageView(mDevice, &viewInfo, NULL, &newViews[i]);
				if (result != VK_SUCCESS)
				{
					Error("[Vulkan] vkCreateImageView for swapchain image %u failed: %s (%d).\n",
						i, VkResultName(result), (int)result);
					for (unsigned int j = 0; j < i; ++j)
						vkDestroyImageView(mDevice, newViews[j], NULL);
					vkDestroySwapchainKHR(mDevice, newSwapchain, NULL);
					DestroySwapchain();
					return eSwapchainResult_Failed;
				}
			}

			// A frame fence only proves that rendering has completed; it does not
			// prove that the presentation engine has consumed its wait semaphore.
			// Associate render-finished semaphores with swapchain images instead.
			// Reacquiring an image is the WSI guarantee that makes its semaphore
			// safe to signal again.
			std::vector<VkSemaphore> newRenderFinished(newImageCount, VK_NULL_HANDLE);
			VkSemaphoreCreateInfo semaphoreInfo;
			std::memset(&semaphoreInfo, 0, sizeof(semaphoreInfo));
			semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
			for(unsigned int i = 0; i < newImageCount; ++i)
			{
				result = vkCreateSemaphore(mDevice, &semaphoreInfo, NULL,
					&newRenderFinished[i]);
				if(result != VK_SUCCESS)
				{
					Error("[Vulkan] vkCreateSemaphore for swapchain image %u failed: %s (%d).\n",
						i, VkResultName(result), (int)result);
					for(unsigned int j = 0; j < i; ++j)
						vkDestroySemaphore(mDevice, newRenderFinished[j], NULL);
					for(size_t j = 0; j < newViews.size(); ++j)
						vkDestroyImageView(mDevice, newViews[j], NULL);
					vkDestroySwapchainKHR(mDevice, newSwapchain, NULL);
					DestroySwapchain();
					return eSwapchainResult_Failed;
				}
			}

			for (size_t i = 0; i < mvSwapchainImageViews.size(); ++i)
				vkDestroyImageView(mDevice, mvSwapchainImageViews[i], NULL);
			for(size_t i = 0; i < mvSwapchainRenderFinished.size(); ++i)
				vkDestroySemaphore(mDevice, mvSwapchainRenderFinished[i], NULL);
			if (mSwapchain != VK_NULL_HANDLE)
				vkDestroySwapchainKHR(mDevice, mSwapchain, NULL);

			mSwapchain = newSwapchain;
			mSwapchainFormat = surfaceFormat.format;
			mSwapchainImageUsage = imageUsage;
			mSwapchainColorSpace = surfaceFormat.colorSpace;
			mSwapchainExtent = extent;
#if defined(__ANDROID__)
			if(mAndroidLockedExtent.width == 0) mAndroidLockedExtent = extent;
#endif
			mPresentMode = presentMode;
			mvSwapchainImages.swap(newImages);
			mvSwapchainImageViews.swap(newViews);
			mvSwapchainRenderFinished.swap(newRenderFinished);
			mvSwapchainImageLayouts.assign(newImageCount, VK_IMAGE_LAYOUT_UNDEFINED);
			mvSwapchainImageFences.assign(newImageCount, VK_NULL_HANDLE);
			mlCurrentImage = 0;
			mbSwapchainDirty = false;
			++mlSwapchainGeneration;
			if(mlSwapchainGeneration == 0) ++mlSwapchainGeneration;

			const VkPresentModeKHR preferredMode = !mbVsyncEnabled
				? VK_PRESENT_MODE_IMMEDIATE_KHR
				: (mbAdaptiveVsync ? VK_PRESENT_MODE_FIFO_RELAXED_KHR
					: VK_PRESENT_MODE_FIFO_KHR);
			if(presentMode != preferredMode)
			{
				Log("[Vulkan] Requested %s presentation is unavailable; using %s.\n",
					PresentModeName(preferredMode), PresentModeName(presentMode));
			}
			Log("[Vulkan] Swapchain ready: %ux%u, %u images, format %d, color space %d, %s presentation.\n",
				extent.width, extent.height, newImageCount, (int)surfaceFormat.format,
				(int)surfaceFormat.colorSpace, PresentModeName(presentMode));
			return eSwapchainResult_Success;
		}

		bool RecreateSwapchain()
		{
			if (mDevice == VK_NULL_HANDLE || mbDeviceLost) return false;
			if (mbFrameActive)
			{
				Error("[Vulkan] Cannot recreate the swapchain while a frame command buffer is active.\n");
				return false;
			}

			VkResult result = vkDeviceWaitIdle(mDevice);
			if (result == VK_ERROR_DEVICE_LOST) mbDeviceLost = true;
			if (!VkSucceeded(result, "vkDeviceWaitIdle before swapchain recreation")) return false;

			const eSwapchainResult swapchainResult = CreateOrRecreateSwapchain();
			return swapchainResult != eSwapchainResult_Failed;
		}

		bool RecreateSurface()
		{
			if(!mbSurfaceDirty.load(std::memory_order_acquire)) return true;
			if(!mbSurfaceAvailable.load(std::memory_order_acquire)) return false;
			if(mInstance == VK_NULL_HANDLE || mDevice == VK_NULL_HANDLE ||
			   mPhysicalDevice == VK_NULL_HANDLE || mbDeviceLost || mbFrameActive)
				return false;

			int drawableWidth = 0;
			int drawableHeight = 0;
			SDL_Vulkan_GetDrawableSize(mpWindow, &drawableWidth, &drawableHeight);
			if(drawableWidth <= 0 || drawableHeight <= 0) return false;

			VkResult result = vkDeviceWaitIdle(mDevice);
			if(result == VK_ERROR_DEVICE_LOST) mbDeviceLost = true;
			if(!VkSucceeded(result, "vkDeviceWaitIdle before surface recreation"))
				return false;

			DestroySwapchain();
			// Device-idle followed by rebuilding the synchronization set makes every
			// semaphore state known after replacing a lost surface.
			DestroySyncObjects();
			if(!CreateSyncObjects()) return false;
			if(mSurface != VK_NULL_HANDLE)
			{
				vkDestroySurfaceKHR(mInstance, mSurface, NULL);
				mSurface = VK_NULL_HANDLE;
			}
			if(!CreateSurface()) return false;

			VkBool32 presentSupported = VK_FALSE;
			result = vkGetPhysicalDeviceSurfaceSupportKHR(mPhysicalDevice,
				mlPresentQueueFamily, mSurface, &presentSupported);
			if(result != VK_SUCCESS || presentSupported != VK_TRUE)
			{
				Error("[Vulkan] Recreated Android surface is not supported by the selected present queue.\n");
				return false;
			}

			cSwapchainSupport support;
			if(!QuerySwapchainSupport(mPhysicalDevice, support) ||
			   support.mvFormats.empty() || support.mvPresentModes.empty())
			{
				Error("[Vulkan] Recreated Android surface has no usable swapchain support.\n");
				return false;
			}

			mbSurfaceDirty.store(false, std::memory_order_release);
			mbSwapchainDirty = true;
			const eSwapchainResult swapchainResult = CreateOrRecreateSwapchain();
			if(swapchainResult == eSwapchainResult_Failed)
			{
				mbSurfaceDirty.store(true, std::memory_order_release);
				return false;
			}
			Log("[Vulkan] Native surface and swapchain were recreated after a surface change.\n");
			return swapchainResult == eSwapchainResult_Success;
		}

		bool RecordTransition(VkImageLayout aNewLayout,
			VkPipelineStageFlags aSourceStage, VkPipelineStageFlags aDestinationStage,
			VkAccessFlags aSourceAccess, VkAccessFlags aDestinationAccess)
		{
			if (!mbFrameActive || mlCurrentFrame >= mvFrames.size() ||
				mlCurrentImage >= mvSwapchainImages.size())
				return false;

			const VkImageLayout oldLayout = mvSwapchainImageLayouts[mlCurrentImage];

			VkImageMemoryBarrier barrier;
			std::memset(&barrier, 0, sizeof(barrier));
			barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
			barrier.srcAccessMask = aSourceAccess;
			barrier.dstAccessMask = aDestinationAccess;
			barrier.oldLayout = oldLayout;
			barrier.newLayout = aNewLayout;
			barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barrier.image = mvSwapchainImages[mlCurrentImage];
			barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
			barrier.subresourceRange.baseMipLevel = 0;
			barrier.subresourceRange.levelCount = 1;
			barrier.subresourceRange.baseArrayLayer = 0;
			barrier.subresourceRange.layerCount = 1;

			vkCmdPipelineBarrier(mvFrames[mlCurrentFrame].mCommandBuffer,
				aSourceStage, aDestinationStage, 0, 0, NULL, 0, NULL, 1, &barrier);
			mvSwapchainImageLayouts[mlCurrentImage] = aNewLayout;
			return true;
		}

		void ConsumeAcquireSemaphoreAfterAbort()
		{
			if (mlCurrentFrame >= mvFrames.size()) return;
			cFrameData& frame = mvFrames[mlCurrentFrame];
			const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
			VkSubmitInfo submitInfo;
			std::memset(&submitInfo, 0, sizeof(submitInfo));
			submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
			submitInfo.waitSemaphoreCount = 1;
			submitInfo.pWaitSemaphores = &frame.mImageAvailable;
			submitInfo.pWaitDstStageMask = &waitStage;
			VkResult result = vkQueueSubmit(mGraphicsQueue, 1, &submitInfo, VK_NULL_HANDLE);
			if (result == VK_SUCCESS) result = vkQueueWaitIdle(mGraphicsQueue);
			if (result == VK_ERROR_DEVICE_LOST) mbDeviceLost = true;
			if (result != VK_SUCCESS)
				Error("[Vulkan] Failed to consume an acquired image semaphore after abort: %s (%d).\n",
					VkResultName(result), (int)result);
			mbSwapchainDirty = true;
		}

		bool RecoverFenceAfterSubmitFailure(unsigned int alFrameIndex, VkFence aOldFence)
		{
			if (mDevice == VK_NULL_HANDLE || mbDeviceLost || alFrameIndex >= mvFrames.size()) return false;
			VkResult result = vkDeviceWaitIdle(mDevice);
			if (result == VK_ERROR_DEVICE_LOST)
			{
				mbDeviceLost = true;
				return false;
			}
			if (result != VK_SUCCESS) return false;

			for (size_t i = 0; i < mvSwapchainImageFences.size(); ++i)
			{
				if (mvSwapchainImageFences[i] == aOldFence)
					mvSwapchainImageFences[i] = VK_NULL_HANDLE;
			}

			vkDestroyFence(mDevice, aOldFence, NULL);
			mvFrames[alFrameIndex].mInFlight = VK_NULL_HANDLE;

			VkFenceCreateInfo fenceInfo;
			std::memset(&fenceInfo, 0, sizeof(fenceInfo));
			fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
			fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
			result = vkCreateFence(mDevice, &fenceInfo, NULL, &mvFrames[alFrameIndex].mInFlight);
			if (result != VK_SUCCESS)
			{
				Error("[Vulkan] Could not rebuild a frame fence after submit failure: %s (%d).\n",
					VkResultName(result), (int)result);
				return false;
			}
			return true;
		}

		void DestroySwapchain()
		{
			if (mDevice != VK_NULL_HANDLE)
			{
				for(size_t i = 0; i < mvSwapchainRenderFinished.size(); ++i)
				{
					if(mvSwapchainRenderFinished[i] != VK_NULL_HANDLE)
						vkDestroySemaphore(mDevice, mvSwapchainRenderFinished[i], NULL);
				}
				for (size_t i = 0; i < mvSwapchainImageViews.size(); ++i)
				{
					if (mvSwapchainImageViews[i] != VK_NULL_HANDLE)
						vkDestroyImageView(mDevice, mvSwapchainImageViews[i], NULL);
				}
				if (mSwapchain != VK_NULL_HANDLE)
					vkDestroySwapchainKHR(mDevice, mSwapchain, NULL);
			}

			mSwapchain = VK_NULL_HANDLE;
			mSwapchainFormat = VK_FORMAT_UNDEFINED;
			mSwapchainImageUsage = 0;
			mPresentMode = VK_PRESENT_MODE_FIFO_KHR;
			mSwapchainExtent.width = 0;
			mSwapchainExtent.height = 0;
			mvSwapchainImages.clear();
			mvSwapchainImageViews.clear();
			mvSwapchainRenderFinished.clear();
			mvSwapchainImageLayouts.clear();
			mvSwapchainImageFences.clear();
		}

		void Shutdown()
		{
#if defined(__ANDROID__)
			if(mbEventWatchInstalled)
			{
				SDL_DelEventWatch(AndroidLifecycleEventWatch, this);
				mbEventWatchInstalled = false;
			}
#endif
			if (mDevice != VK_NULL_HANDLE && !mbDeviceLost)
			{
				VkResult result = vkDeviceWaitIdle(mDevice);
				if (result != VK_SUCCESS)
					Warning("[Vulkan] vkDeviceWaitIdle during shutdown returned %s (%d).\n",
						VkResultName(result), (int)result);
			}

			DestroySwapchain();

			if (mDevice != VK_NULL_HANDLE)
			{
				DestroySyncObjects();
				if (mCommandPool != VK_NULL_HANDLE)
					vkDestroyCommandPool(mDevice, mCommandPool, NULL);
				vkDestroyDevice(mDevice, NULL);
			}

			if (mSurface != VK_NULL_HANDLE && mInstance != VK_NULL_HANDLE)
				vkDestroySurfaceKHR(mInstance, mSurface, NULL);

			if (mDebugMessenger != VK_NULL_HANDLE && mInstance != VK_NULL_HANDLE)
			{
				PFN_vkDestroyDebugUtilsMessengerEXT pDestroyDebugMessenger =
					reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
						vkGetInstanceProcAddr(mInstance, "vkDestroyDebugUtilsMessengerEXT"));
				if (pDestroyDebugMessenger != NULL)
					pDestroyDebugMessenger(mInstance, mDebugMessenger, NULL);
			}

			if (mInstance != VK_NULL_HANDLE)
				vkDestroyInstance(mInstance, NULL);

			mpWindow = NULL;
			mbInitialized = false;
			mbWayland = false;
			mbFrameActive = false;
			mbAcquireWaitPending = false;
			mbSwapchainDirty = false;
			mbSurfaceDirty.store(false, std::memory_order_release);
			mbSurfaceAvailable.store(true, std::memory_order_release);
			mbExtentMismatchReported = false;
			mbValidationEnabled = false;
			mbDeviceLost = false;
			mbVsyncEnabled = true;
			mbAdaptiveVsync = false;
			mlFramesInFlight = 0;
			mlCurrentFrame = 0;
			mlCurrentImage = 0;
			mlFrameRecordingGeneration = 0;
			mlInstanceApiVersion = VK_API_VERSION_1_0;
			mDynamicRenderingPath = eVulkanDynamicRenderingPath_Unavailable;
			mlSwapchainGeneration = 0;
			mAndroidLockedExtent.width = 0;
			mAndroidLockedExtent.height = 0;
			mInstance = VK_NULL_HANDLE;
			mDebugMessenger = VK_NULL_HANDLE;
			mSurface = VK_NULL_HANDLE;
			mPhysicalDevice = VK_NULL_HANDLE;
			mDevice = VK_NULL_HANDLE;
			mGraphicsQueue = VK_NULL_HANDLE;
			mPresentQueue = VK_NULL_HANDLE;
			mlGraphicsQueueFamily = glInvalidQueueFamily;
			mlPresentQueueFamily = glInvalidQueueFamily;
			mCommandPool = VK_NULL_HANDLE;
			mpCmdBeginRendering = NULL;
			mpCmdEndRendering = NULL;
			mPresentMode = VK_PRESENT_MODE_FIFO_KHR;
			mvFrames.clear();
			msApplicationName.clear();
		}

		SDL_Window* mpWindow;
		std::string msApplicationName;
		bool mbInitialized;
		bool mbWayland;
		bool mbFrameActive;
		bool mbAcquireWaitPending;
		bool mbSwapchainDirty;
		std::atomic<bool> mbSurfaceDirty;
		std::atomic<bool> mbSurfaceAvailable;
		bool mbEventWatchInstalled;
		bool mbExtentMismatchReported;
		bool mbValidationEnabled;
		bool mbDeviceLost;
		bool mbVsyncEnabled;
		bool mbAdaptiveVsync;
		unsigned int mlFramesInFlight;
		unsigned int mlCurrentFrame;
		unsigned int mlCurrentImage;
		uint64_t mlFrameRecordingGeneration;
		unsigned int mlInstanceApiVersion;
		eVulkanDynamicRenderingPath mDynamicRenderingPath;

		VkInstance mInstance;
		VkDebugUtilsMessengerEXT mDebugMessenger;
		VkSurfaceKHR mSurface;
		VkPhysicalDevice mPhysicalDevice;
		VkDevice mDevice;
		VkQueue mGraphicsQueue;
		VkQueue mPresentQueue;
		unsigned int mlGraphicsQueueFamily;
		unsigned int mlPresentQueueFamily;
		VkCommandPool mCommandPool;
		PFN_vkCmdBeginRenderingKHR mpCmdBeginRendering;
		PFN_vkCmdEndRenderingKHR mpCmdEndRendering;

		VkSwapchainKHR mSwapchain;
		VkFormat mSwapchainFormat;
		VkImageUsageFlags mSwapchainImageUsage;
		uint64_t mlSwapchainGeneration;
		VkPresentModeKHR mPresentMode;
		VkColorSpaceKHR mSwapchainColorSpace;
		VkExtent2D mSwapchainExtent;
		VkExtent2D mAndroidLockedExtent;
		std::vector<VkImage> mvSwapchainImages;
		std::vector<VkImageView> mvSwapchainImageViews;
		std::vector<VkSemaphore> mvSwapchainRenderFinished;
		std::vector<VkImageLayout> mvSwapchainImageLayouts;
		std::vector<VkFence> mvSwapchainImageFences;
		std::vector<cFrameData> mvFrames;
	};

	cVulkanContextCreateInfo::cVulkanContextCreateInfo()
		: mpApplicationName("HPL2"), mlApplicationVersion(VK_MAKE_VERSION(1, 0, 0)),
		  mlFramesInFlight(2), mbEnableValidation(false), mbRequireWayland(true)
	{
	}

	cVulkanContext::cVulkanContext()
		: mpImpl(hplNew(cImpl, ()))
	{
	}

	cVulkanContext::~cVulkanContext()
	{
		Shutdown();
		hplDelete(mpImpl)
		mpImpl = NULL;
	}

	bool cVulkanContext::Init(SDL_Window* apWindow, const cVulkanContextCreateInfo& aCreateInfo)
	{
		if (mpImpl->mbInitialized || mpImpl->mInstance != VK_NULL_HANDLE)
		{
			Error("[Vulkan] cVulkanContext::Init called on an initialized context.\n");
			return false;
		}
		if (apWindow == NULL)
		{
			Error("[Vulkan] Cannot initialize with a null SDL_Window.\n");
			return false;
		}
		if ((SDL_GetWindowFlags(apWindow) & SDL_WINDOW_VULKAN) == 0)
		{
			Error("[Vulkan] SDL window was not created with SDL_WINDOW_VULKAN.\n");
			return false;
		}

		const char* pVideoDriver = SDL_GetCurrentVideoDriver();
		mpImpl->mbWayland = pVideoDriver != NULL && std::strcmp(pVideoDriver, "wayland") == 0;
		if (aCreateInfo.mbRequireWayland && !mpImpl->mbWayland)
		{
			Error("[Vulkan] Native Wayland was required, but SDL is using video driver '%s'.\n",
				pVideoDriver ? pVideoDriver : "(none)");
			return false;
		}

		mpImpl->mpWindow = apWindow;
		mpImpl->msApplicationName = aCreateInfo.mpApplicationName && aCreateInfo.mpApplicationName[0]
			? aCreateInfo.mpApplicationName : "HPL2";
		mpImpl->mlFramesInFlight = std::max(1u, std::min(4u, aCreateInfo.mlFramesInFlight));

		Log("[Vulkan] Initializing direct Vulkan WSI through SDL video driver '%s'.\n",
			pVideoDriver ? pVideoDriver : "(none)");

		if (!mpImpl->CreateInstance(aCreateInfo) ||
			!mpImpl->CreateSurface() ||
			!mpImpl->SelectPhysicalDevice() ||
			!mpImpl->CreateDevice() ||
			!mpImpl->CreateCommandResources() ||
			!mpImpl->CreateSyncObjects())
		{
			mpImpl->Shutdown();
			return false;
		}

		const cImpl::eSwapchainResult swapchainResult = mpImpl->CreateOrRecreateSwapchain();
		if (swapchainResult == cImpl::eSwapchainResult_Failed)
		{
			mpImpl->Shutdown();
			return false;
		}

		mpImpl->mbInitialized = true;
#if defined(__ANDROID__)
		SDL_AddEventWatch(cImpl::AndroidLifecycleEventWatch, mpImpl);
		mpImpl->mbEventWatchInstalled = true;
#endif
		Log("[Vulkan] Vulkan context initialized%s.\n",
			swapchainResult == cImpl::eSwapchainResult_Deferred ? "; swapchain is deferred" : "");
		return true;
	}

	void cVulkanContext::Shutdown()
	{
		if (mpImpl == NULL) return;
		if (mpImpl->mInstance != VK_NULL_HANDLE || mpImpl->mDevice != VK_NULL_HANDLE)
			Log("[Vulkan] Shutting down Vulkan context.\n");
		mpImpl->Shutdown();
	}

	bool cVulkanContext::BeginFrame()
	{
		if (!mpImpl->mbInitialized || mpImpl->mbDeviceLost)
		{
			Error("[Vulkan] BeginFrame called without a usable initialized context.\n");
			return false;
		}
		if (mpImpl->mbFrameActive)
		{
			Error("[Vulkan] BeginFrame called while another frame is active.\n");
			return false;
		}

		if(mpImpl->mbSurfaceDirty.load(std::memory_order_acquire))
		{
			// Stop at a frame boundary after replacement. The upper renderer can
			// rebuild extent-dependent depth/gamma resources before acquisition.
			mpImpl->RecreateSurface();
			return false;
		}

		if (mpImpl->mbSwapchainDirty || mpImpl->mSwapchain == VK_NULL_HANDLE)
		{
			const uint64_t oldGeneration = mpImpl->mlSwapchainGeneration;
			if (!mpImpl->RecreateSwapchain()) return false;
			if (mpImpl->mbSwapchainDirty || mpImpl->mSwapchain == VK_NULL_HANDLE)
				return false; // Normal while the Wayland surface is minimized/zero-sized.
			if(mpImpl->mlSwapchainGeneration != oldGeneration)
				return false;
		}

		cFrameData& frame = mpImpl->mvFrames[mpImpl->mlCurrentFrame];
		VkResult result = vkWaitForFences(mpImpl->mDevice, 1, &frame.mInFlight, VK_TRUE, UINT64_MAX);
		if (result == VK_ERROR_DEVICE_LOST) mpImpl->mbDeviceLost = true;
		if (!mpImpl->VkSucceeded(result, "vkWaitForFences(frame)")) return false;

		for (unsigned int attempt = 0; attempt < 2; ++attempt)
		{
			result = vkAcquireNextImageKHR(mpImpl->mDevice, mpImpl->mSwapchain, UINT64_MAX,
				frame.mImageAvailable, VK_NULL_HANDLE, &mpImpl->mlCurrentImage);
			if (result == VK_ERROR_OUT_OF_DATE_KHR)
			{
				mpImpl->mbSwapchainDirty = true;
				if (!mpImpl->RecreateSwapchain()) return false;
				return false;
			}
			if (result == VK_ERROR_SURFACE_LOST_KHR)
			{
				mpImpl->mbSurfaceDirty.store(true, std::memory_order_release);
				return false;
			}
			if (result == VK_SUBOPTIMAL_KHR)
			{
#if !defined(__ANDROID__)
				mpImpl->mbSwapchainDirty = true;
#endif
				break;
			}
			if (result == VK_ERROR_DEVICE_LOST) mpImpl->mbDeviceLost = true;
			if (!mpImpl->VkSucceeded(result, "vkAcquireNextImageKHR")) return false;
			break;
		}
		if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)
		{
			Error("[Vulkan] Could not acquire a swapchain image after recreation.\n");
			return false;
		}
		mpImpl->mbAcquireWaitPending = true;

		if (mpImpl->mlCurrentImage >= mpImpl->mvSwapchainImageFences.size())
		{
			Error("[Vulkan] Driver returned out-of-range swapchain image index %u.\n",
				mpImpl->mlCurrentImage);
			mpImpl->ConsumeAcquireSemaphoreAfterAbort();
			return false;
		}

		const VkFence imageFence = mpImpl->mvSwapchainImageFences[mpImpl->mlCurrentImage];
		if (imageFence != VK_NULL_HANDLE && imageFence != frame.mInFlight)
		{
			result = vkWaitForFences(mpImpl->mDevice, 1, &imageFence, VK_TRUE, UINT64_MAX);
			if (result == VK_ERROR_DEVICE_LOST) mpImpl->mbDeviceLost = true;
			if (!mpImpl->VkSucceeded(result, "vkWaitForFences(swapchain image)"))
			{
				mpImpl->ConsumeAcquireSemaphoreAfterAbort();
				return false;
			}
		}

		result = vkResetCommandBuffer(frame.mCommandBuffer, 0);
		if (!mpImpl->VkSucceeded(result, "vkResetCommandBuffer"))
		{
			mpImpl->ConsumeAcquireSemaphoreAfterAbort();
			return false;
		}

		VkCommandBufferBeginInfo beginInfo;
		std::memset(&beginInfo, 0, sizeof(beginInfo));
		beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
		beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
		result = vkBeginCommandBuffer(frame.mCommandBuffer, &beginInfo);
		if (!mpImpl->VkSucceeded(result, "vkBeginCommandBuffer"))
		{
			mpImpl->ConsumeAcquireSemaphoreAfterAbort();
			return false;
		}

		++mpImpl->mlFrameRecordingGeneration;
		if(mpImpl->mlFrameRecordingGeneration == 0)
			++mpImpl->mlFrameRecordingGeneration;
		mpImpl->mbFrameActive = true;
		return true;
	}

	bool cVulkanContext::EndFrameAndPresent()
	{
		if (!mpImpl->mbInitialized || !mpImpl->mbFrameActive || mpImpl->mbDeviceLost)
		{
			Error("[Vulkan] EndFrameAndPresent called without an active usable frame.\n");
			return false;
		}

		cFrameData& frame = mpImpl->mvFrames[mpImpl->mlCurrentFrame];
		VkPipelineStageFlags sourceStage;
		VkAccessFlags sourceAccess;
		SourceMaskForLayout(mpImpl->mvSwapchainImageLayouts[mpImpl->mlCurrentImage],
			sourceStage, sourceAccess);
		if (!mpImpl->RecordTransition(VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
			sourceStage, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, sourceAccess, 0))
		{
			mpImpl->mbFrameActive = false;
			return false;
		}

		VkResult result = vkEndCommandBuffer(frame.mCommandBuffer);
		if (!mpImpl->VkSucceeded(result, "vkEndCommandBuffer"))
		{
			mpImpl->mbFrameActive = false;
			mpImpl->ConsumeAcquireSemaphoreAfterAbort();
			return false;
		}

		result = vkResetFences(mpImpl->mDevice, 1, &frame.mInFlight);
		if (!mpImpl->VkSucceeded(result, "vkResetFences(frame)"))
		{
			mpImpl->mbFrameActive = false;
			mpImpl->ConsumeAcquireSemaphoreAfterAbort();
			return false;
		}

		VkFence oldImageFence = mpImpl->mvSwapchainImageFences[mpImpl->mlCurrentImage];
		mpImpl->mvSwapchainImageFences[mpImpl->mlCurrentImage] = frame.mInFlight;
		// The first command touching an acquired WSI image is commonly an image
		// layout transition. Its synchronization scope is not limited to the
		// eventual transfer/color-attachment access stages, so keep the acquire
		// semaphore wait ahead of every command in this submission.
		const VkPipelineStageFlags waitStages = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
		VkSubmitInfo submitInfo;
		std::memset(&submitInfo, 0, sizeof(submitInfo));
		submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
		submitInfo.waitSemaphoreCount = mpImpl->mbAcquireWaitPending ? 1u : 0u;
		submitInfo.pWaitSemaphores = mpImpl->mbAcquireWaitPending ? &frame.mImageAvailable : NULL;
		submitInfo.pWaitDstStageMask = mpImpl->mbAcquireWaitPending ? &waitStages : NULL;
		submitInfo.commandBufferCount = 1;
		submitInfo.pCommandBuffers = &frame.mCommandBuffer;
		submitInfo.signalSemaphoreCount = 1;
		const VkSemaphore renderFinished =
			mpImpl->mvSwapchainRenderFinished[mpImpl->mlCurrentImage];
		submitInfo.pSignalSemaphores = &renderFinished;

		result = vkQueueSubmit(mpImpl->mGraphicsQueue, 1, &submitInfo, frame.mInFlight);
		mpImpl->mbAcquireWaitPending = false;
		mpImpl->mbFrameActive = false;
		if (result != VK_SUCCESS)
		{
			Error("[Vulkan] vkQueueSubmit failed: %s (%d).\n", VkResultName(result), (int)result);
			mpImpl->mvSwapchainImageFences[mpImpl->mlCurrentImage] = oldImageFence;
			if (result == VK_ERROR_DEVICE_LOST) mpImpl->mbDeviceLost = true;
			else mpImpl->RecoverFenceAfterSubmitFailure(mpImpl->mlCurrentFrame, frame.mInFlight);
			return false;
		}

		VkPresentInfoKHR presentInfo;
		std::memset(&presentInfo, 0, sizeof(presentInfo));
		presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
		presentInfo.waitSemaphoreCount = 1;
		presentInfo.pWaitSemaphores = &renderFinished;
		presentInfo.swapchainCount = 1;
		presentInfo.pSwapchains = &mpImpl->mSwapchain;
		presentInfo.pImageIndices = &mpImpl->mlCurrentImage;

		result = vkQueuePresentKHR(mpImpl->mPresentQueue, &presentInfo);
		if(result == VK_ERROR_SURFACE_LOST_KHR)
		{
			mpImpl->mbSurfaceDirty.store(true, std::memory_order_release);
			mpImpl->mlCurrentFrame = (mpImpl->mlCurrentFrame + 1) % mpImpl->mlFramesInFlight;
			return false;
		}
		// Identity pre-transform can remain persistently suboptimal while an
		// Android compositor rotates the image. It is still a usable path there.
		const bool needsRecreation = VulkanSwapchainNeedsRecreation(result,
			mpImpl->mbSwapchainDirty,
#if defined(__ANDROID__)
			true
#else
			false
#endif
		);
		if (result == VK_ERROR_DEVICE_LOST) mpImpl->mbDeviceLost = true;
		if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR &&
			result != VK_ERROR_OUT_OF_DATE_KHR)
		{
			Error("[Vulkan] vkQueuePresentKHR failed: %s (%d).\n", VkResultName(result), (int)result);
			return false;
		}

		mpImpl->mlCurrentFrame = (mpImpl->mlCurrentFrame + 1) % mpImpl->mlFramesInFlight;
		if (needsRecreation)
		{
			mpImpl->mbSwapchainDirty = true;
			return mpImpl->RecreateSwapchain();
		}

		return true;
	}

	bool cVulkanContext::SubmitFrameCommandsAndWait()
	{
		if (!mpImpl->mbInitialized || !mpImpl->mbFrameActive || mpImpl->mbDeviceLost)
			return false;

		cFrameData& frame = mpImpl->mvFrames[mpImpl->mlCurrentFrame];
		VkResult result = vkEndCommandBuffer(frame.mCommandBuffer);
		if (!mpImpl->VkSucceeded(result, "vkEndCommandBuffer(partial flush)"))
		{
			mpImpl->mbFrameActive = false;
			return false;
		}

		// Match the normal present submission: an acquired swapchain image may be
		// transitioned before its first transfer or attachment access.
		const VkPipelineStageFlags waitStages = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
		VkSubmitInfo submitInfo;
		std::memset(&submitInfo, 0, sizeof(submitInfo));
		submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
		submitInfo.waitSemaphoreCount = mpImpl->mbAcquireWaitPending ? 1u : 0u;
		submitInfo.pWaitSemaphores = mpImpl->mbAcquireWaitPending ? &frame.mImageAvailable : NULL;
		submitInfo.pWaitDstStageMask = mpImpl->mbAcquireWaitPending ? &waitStages : NULL;
		submitInfo.commandBufferCount = 1;
		submitInfo.pCommandBuffers = &frame.mCommandBuffer;

		result = vkQueueSubmit(mpImpl->mGraphicsQueue, 1, &submitInfo, VK_NULL_HANDLE);
		mpImpl->mbAcquireWaitPending = false;
		if (result == VK_SUCCESS) result = vkQueueWaitIdle(mpImpl->mGraphicsQueue);
		if (result == VK_ERROR_DEVICE_LOST) mpImpl->mbDeviceLost = true;
		if (!mpImpl->VkSucceeded(result, "Vulkan partial-frame submit/wait"))
		{
			mpImpl->mbFrameActive = false;
			return false;
		}

		result = vkResetCommandBuffer(frame.mCommandBuffer, 0);
		if (!mpImpl->VkSucceeded(result, "vkResetCommandBuffer after partial flush"))
		{
			mpImpl->mbFrameActive = false;
			return false;
		}
		VkCommandBufferBeginInfo beginInfo;
		std::memset(&beginInfo, 0, sizeof(beginInfo));
		beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
		beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
		result = vkBeginCommandBuffer(frame.mCommandBuffer, &beginInfo);
		if (!mpImpl->VkSucceeded(result, "vkBeginCommandBuffer after partial flush"))
		{
			mpImpl->mbFrameActive = false;
			return false;
		}
		++mpImpl->mlFrameRecordingGeneration;
		if(mpImpl->mlFrameRecordingGeneration == 0)
			++mpImpl->mlFrameRecordingGeneration;
		return true;
	}

	void cVulkanContext::NotifyResize()
	{
		if (mpImpl->mbInitialized) mpImpl->mbSwapchainDirty = true;
	}

	bool cVulkanContext::RecreateSwapchain()
	{
		return mpImpl->mbInitialized && mpImpl->RecreateSwapchain();
	}

	void cVulkanContext::SetPresentModePreference(bool abVsync, bool abAdaptive)
	{
		abAdaptive = abVsync && abAdaptive;
		if(mpImpl->mbVsyncEnabled == abVsync &&
		   mpImpl->mbAdaptiveVsync == abAdaptive)
			return;

		mpImpl->mbVsyncEnabled = abVsync;
		mpImpl->mbAdaptiveVsync = abAdaptive;
		if(mpImpl->mbInitialized) mpImpl->mbSwapchainDirty = true;
	}

	void cVulkanContext::WaitIdle()
	{
		if (mpImpl->mDevice == VK_NULL_HANDLE || mpImpl->mbDeviceLost) return;
		VkResult result = vkDeviceWaitIdle(mpImpl->mDevice);
		if (result == VK_ERROR_DEVICE_LOST) mpImpl->mbDeviceLost = true;
		if (result != VK_SUCCESS)
			Error("[Vulkan] vkDeviceWaitIdle failed: %s (%d).\n", VkResultName(result), (int)result);
	}

	bool cVulkanContext::TransitionCurrentSwapchainImage(
		VkImageLayout aNewLayout, VkPipelineStageFlags aSourceStage,
		VkPipelineStageFlags aDestinationStage, VkAccessFlags aSourceAccess,
		VkAccessFlags aDestinationAccess)
	{
		if (!mpImpl->mbFrameActive)
		{
			Error("[Vulkan] A swapchain transition was requested outside BeginFrame/EndFrame.\n");
			return false;
		}
		return mpImpl->RecordTransition(aNewLayout, aSourceStage, aDestinationStage,
			aSourceAccess, aDestinationAccess);
	}

	void cVulkanContext::SetCurrentSwapchainImageLayout(VkImageLayout aLayout)
	{
		if (!mpImpl->mbFrameActive || mpImpl->mlCurrentImage >= mpImpl->mvSwapchainImageLayouts.size())
		{
			Error("[Vulkan] Layout tracking can only be changed for an active frame.\n");
			return;
		}
		mpImpl->mvSwapchainImageLayouts[mpImpl->mlCurrentImage] = aLayout;
	}

	bool cVulkanContext::IsInitialized() const { return mpImpl->mbInitialized; }
	bool cVulkanContext::HasSwapchain() const { return mpImpl->mSwapchain != VK_NULL_HANDLE; }
	bool cVulkanContext::IsFrameActive() const { return mpImpl->mbFrameActive; }
	bool cVulkanContext::IsWayland() const { return mpImpl->mbWayland; }
	SDL_Window* cVulkanContext::GetWindow() const { return mpImpl->mpWindow; }
	VkInstance cVulkanContext::GetInstance() const { return mpImpl->mInstance; }
	VkPhysicalDevice cVulkanContext::GetPhysicalDevice() const { return mpImpl->mPhysicalDevice; }
	VkDevice cVulkanContext::GetDevice() const { return mpImpl->mDevice; }
	VkSurfaceKHR cVulkanContext::GetSurface() const { return mpImpl->mSurface; }
	VkQueue cVulkanContext::GetGraphicsQueue() const { return mpImpl->mGraphicsQueue; }
	VkQueue cVulkanContext::GetPresentQueue() const { return mpImpl->mPresentQueue; }
	unsigned int cVulkanContext::GetGraphicsQueueFamily() const { return mpImpl->mlGraphicsQueueFamily; }
	unsigned int cVulkanContext::GetPresentQueueFamily() const { return mpImpl->mlPresentQueueFamily; }
	VkSwapchainKHR cVulkanContext::GetSwapchain() const { return mpImpl->mSwapchain; }
	VkFormat cVulkanContext::GetSwapchainFormat() const { return mpImpl->mSwapchainFormat; }
	VkColorSpaceKHR cVulkanContext::GetSwapchainColorSpace() const { return mpImpl->mSwapchainColorSpace; }
	VkImageUsageFlags cVulkanContext::GetSwapchainImageUsage() const
	{
		return mpImpl->mSwapchainImageUsage;
	}
	VkPresentModeKHR cVulkanContext::GetPresentMode() const
	{
		return mpImpl->mPresentMode;
	}
	VkExtent2D cVulkanContext::GetSwapchainExtent() const { return mpImpl->mSwapchainExtent; }
	uint64_t cVulkanContext::GetSwapchainGeneration() const
	{
		return mpImpl->mlSwapchainGeneration;
	}
	unsigned int cVulkanContext::GetSwapchainImageCount() const
	{
		return static_cast<unsigned int>(mpImpl->mvSwapchainImages.size());
	}
	VkImage cVulkanContext::GetSwapchainImage(unsigned int alIndex) const
	{
		return alIndex < mpImpl->mvSwapchainImages.size()
			? mpImpl->mvSwapchainImages[alIndex] : VK_NULL_HANDLE;
	}
	VkImageView cVulkanContext::GetSwapchainImageView(unsigned int alIndex) const
	{
		return alIndex < mpImpl->mvSwapchainImageViews.size()
			? mpImpl->mvSwapchainImageViews[alIndex] : VK_NULL_HANDLE;
	}
	unsigned int cVulkanContext::GetFramesInFlight() const { return mpImpl->mlFramesInFlight; }
	unsigned int cVulkanContext::GetCurrentFrameIndex() const { return mpImpl->mlCurrentFrame; }
	uint64_t cVulkanContext::GetFrameRecordingGeneration() const
	{
		return mpImpl->mlFrameRecordingGeneration;
	}
	unsigned int cVulkanContext::GetCurrentImageIndex() const { return mpImpl->mlCurrentImage; }
	VkImage cVulkanContext::GetCurrentSwapchainImage() const
	{
		return GetSwapchainImage(mpImpl->mlCurrentImage);
	}
	VkImageView cVulkanContext::GetCurrentSwapchainImageView() const
	{
		return GetSwapchainImageView(mpImpl->mlCurrentImage);
	}
	VkImageLayout cVulkanContext::GetCurrentSwapchainImageLayout() const
	{
		return mpImpl->mlCurrentImage < mpImpl->mvSwapchainImageLayouts.size()
			? mpImpl->mvSwapchainImageLayouts[mpImpl->mlCurrentImage] : VK_IMAGE_LAYOUT_UNDEFINED;
	}
	VkCommandBuffer cVulkanContext::GetCurrentCommandBuffer() const
	{
		return mpImpl->mbFrameActive && mpImpl->mlCurrentFrame < mpImpl->mvFrames.size()
			? mpImpl->mvFrames[mpImpl->mlCurrentFrame].mCommandBuffer : VK_NULL_HANDLE;
	}

	void cVulkanContext::CmdBeginRendering(VkCommandBuffer aCommandBuffer,
		const VkRenderingInfo* apRenderingInfo) const
	{
		if(mpImpl->mpCmdBeginRendering == NULL)
		{
			Error("[Vulkan] Dynamic rendering was requested without an entry point.\n");
			return;
		}
		mpImpl->mpCmdBeginRendering(aCommandBuffer, apRenderingInfo);
	}

	void cVulkanContext::CmdEndRendering(VkCommandBuffer aCommandBuffer) const
	{
		if(mpImpl->mpCmdEndRendering == NULL)
		{
			Error("[Vulkan] Dynamic rendering was ended without an entry point.\n");
			return;
		}
		mpImpl->mpCmdEndRendering(aCommandBuffer);
	}

}
