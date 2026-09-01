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

#ifndef HPL_VULKAN_CONTEXT_H
#define HPL_VULKAN_CONTEXT_H

#include <vulkan/vulkan.h>

struct SDL_Window;

namespace hpl {

	/**
	 * Creation options for cVulkanContext.
	 *
	 * The SDL window must have been created with SDL_WINDOW_VULKAN. The context
	 * does not own the window and the window must outlive the context.
	 */
	struct cVulkanContextCreateInfo
	{
		cVulkanContextCreateInfo();

		const char* mpApplicationName;
		unsigned int mlApplicationVersion;
		unsigned int mlFramesInFlight;
		bool mbEnableValidation;
		bool mbRequireWayland;
	};

	/**
	 * SDL2/Vulkan WSI bootstrap shared by HPL2's Vulkan renderer. Desktop builds
	 * use Vulkan 1.3 dynamic rendering; Android may use its Vulkan 1.1/1.2 KHR
	 * extension form when the driver advertises it.
	 *
	 * BeginFrame acquires a swapchain image and begins its command buffer.
	 * Rendering code owns the acquired image's first layout transition so its
	 * first dynamic-rendering scope can use loadOp=CLEAR without a transfer clear.
	 * EndFrameAndPresent transitions the tracked image to present layout,
	 * submits it, and presents it.
	 */
	class cVulkanContext
	{
	public:
		cVulkanContext();
		~cVulkanContext();

		bool Init(SDL_Window* apWindow, const cVulkanContextCreateInfo& aCreateInfo);
		void Shutdown();

		bool BeginFrame();
		bool EndFrameAndPresent();

		/**
		 * Submit commands recorded so far without presenting the acquired image,
		 * wait for completion, then begin a fresh command buffer for the same frame.
		 * This is intentionally separate from the renderer's non-blocking
		 * FlushRendering path and is reserved for synchronous readback/query work.
		 */
		bool SubmitFrameCommandsAndWait();

		/** Mark the swapchain dirty after an SDL resize/display event. */
		void NotifyResize();

		/**
		 * Recreate the swapchain immediately. A zero-sized drawable is treated as
		 * a temporary/minimized state rather than a fatal error.
		 */
		bool RecreateSwapchain();

		/**
		 * Select the presentation policy used the next time the swapchain is
		 * created. Changing the policy marks an initialized swapchain dirty; the
		 * caller may recreate it immediately at a frame boundary or let the normal
		 * acquire/present path do so.
		 */
		void SetPresentModePreference(bool abVsync, bool abAdaptive);

		void WaitIdle();

		/**
		 * Record a barrier for the current swapchain image and update the layout
		 * tracked by the context. This is useful to the renderer when it needs to
		 * use the acquired image outside the default color-attachment path.
		 */
		bool TransitionCurrentSwapchainImage(
			VkImageLayout aNewLayout,
			VkPipelineStageFlags aSourceStage,
			VkPipelineStageFlags aDestinationStage,
			VkAccessFlags aSourceAccess,
			VkAccessFlags aDestinationAccess);

		/**
		 * Update layout tracking after rendering code recorded its own barrier or
		 * render-pass final layout.
		 */
		void SetCurrentSwapchainImageLayout(VkImageLayout aLayout);

		bool IsInitialized() const;
		bool HasSwapchain() const;
		bool IsFrameActive() const;
		bool IsWayland() const;

		SDL_Window* GetWindow() const;
		VkInstance GetInstance() const;
		VkPhysicalDevice GetPhysicalDevice() const;
		VkDevice GetDevice() const;
		VkSurfaceKHR GetSurface() const;
		VkQueue GetGraphicsQueue() const;
		VkQueue GetPresentQueue() const;
		unsigned int GetGraphicsQueueFamily() const;
		unsigned int GetPresentQueueFamily() const;

		VkSwapchainKHR GetSwapchain() const;
		VkFormat GetSwapchainFormat() const;
		VkColorSpaceKHR GetSwapchainColorSpace() const;
		VkImageUsageFlags GetSwapchainImageUsage() const;
		VkPresentModeKHR GetPresentMode() const;
		VkExtent2D GetSwapchainExtent() const;
		uint64_t GetSwapchainGeneration() const;
		unsigned int GetSwapchainImageCount() const;
		VkImage GetSwapchainImage(unsigned int alIndex) const;
		VkImageView GetSwapchainImageView(unsigned int alIndex) const;

		unsigned int GetFramesInFlight() const;
		unsigned int GetCurrentFrameIndex() const;
		/** Monotonic identity of the command-buffer recording begun by BeginFrame. */
		uint64_t GetFrameRecordingGeneration() const;
		unsigned int GetCurrentImageIndex() const;
		VkImage GetCurrentSwapchainImage() const;
		VkImageView GetCurrentSwapchainImageView() const;
		VkImageLayout GetCurrentSwapchainImageLayout() const;
		VkCommandBuffer GetCurrentCommandBuffer() const;

		/** Dispatch dynamic rendering through the core 1.3 or KHR entry points. */
		void CmdBeginRendering(VkCommandBuffer aCommandBuffer,
			const VkRenderingInfo* apRenderingInfo) const;
		void CmdEndRendering(VkCommandBuffer aCommandBuffer) const;

	private:
		cVulkanContext(const cVulkanContext&);
		cVulkanContext& operator=(const cVulkanContext&);

		struct cImpl;
		cImpl* mpImpl;
	};
}

#endif // HPL_VULKAN_CONTEXT_H
