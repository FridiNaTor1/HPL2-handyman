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

#ifndef HPL_FRAME_BUFFER_VULKAN_H
#define HPL_FRAME_BUFFER_VULKAN_H

#include "graphics/FrameBuffer.h"

#include <vulkan/vulkan.h>

namespace hpl {

	class cLowLevelGraphicsVulkan;
	class cVulkanTexture;
	class cDepthStencilBufferVulkan;

	/** One selected image subresource attached to a Vulkan framebuffer. */
	struct cVulkanFrameBufferAttachment
	{
		cVulkanFrameBufferAttachment();

		iFrameBufferAttachment* mpAttachment;
		cVulkanTexture* mpTexture;
		cDepthStencilBufferVulkan* mpDepthStencilBuffer;
		VkImage mImage;
		VkImageView mImageView;
		VkFormat mFormat;
		VkImageAspectFlags mAspectMask;
		VkImageLayout mLayout;
		unsigned int mlMipLevel;
		unsigned int mlBaseLayer;
		unsigned int mlLayerCount;
		cVector2l mvSize;

		bool IsAttached() const { return mpAttachment != NULL; }
	};

	/**
	 * Logical Vulkan framebuffer for dynamic rendering.
	 *
	 * Vulkan 1.3 dynamic rendering does not need a VkFramebuffer object. This
	 * class instead validates and tracks the exact mip/face/layer attached at
	 * every HPL slot, supplies VkRenderingAttachmentInfo records, and owns the
	 * attachment layout transitions recorded at render begin/end.
	 */
	class cFrameBufferVulkan : public iFrameBuffer
	{
	public:
		cFrameBufferVulkan(const tString& asName, cLowLevelGraphicsVulkan* apLowLevelGraphics);
		~cFrameBufferVulkan();

		void SetTexture2D(int alColorIdx, iTexture* apTexture, int alMipmapLevel = 0);
		void SetTexture3D(int alColorIdx, iTexture* apTexture, int alZ, int alMipmapLevel = 0);
		void SetTextureCubeMap(int alColorIdx, iTexture* apTexture, int alFace, int alMipmapLevel = 0);

		void SetDepthTexture2D(iTexture* apTexture, int alMipmapLevel = 0);
		void SetDepthTextureCubeMap(iTexture* apTexture, int alFace, int alMipmapLevel = 0);
		void SetDepthStencilBuffer(iDepthStencilBuffer* apBuffer);

		bool CompileAndValidate();
		void PostBindUpdate();

		bool IsCompiled() const { return mbCompiled; }
		bool GetIsUpdated() const { return mbIsUpdated; }
		void SetIsUpdated(bool abX) { mbIsUpdated = abX; }

		const cVulkanFrameBufferAttachment& GetVulkanColorAttachment(unsigned int alIndex) const;
		const cVulkanFrameBufferAttachment& GetVulkanDepthAttachment() const;
		const cVulkanFrameBufferAttachment& GetVulkanStencilAttachment() const;
		unsigned int GetVulkanColorAttachmentCount() const;
		VkFormat GetVulkanColorFormat(unsigned int alIndex) const;
		VkFormat GetVulkanDepthFormat() const;
		VkFormat GetVulkanStencilFormat() const;

		// Concise backend-facing attachment accessors.
		unsigned int GetColorAttachmentCount() const { return GetVulkanColorAttachmentCount(); }
		cVulkanTexture* GetColorTexture(unsigned int alIndex) const;
		VkImageView GetColorImageView(unsigned int alIndex) const;
		VkFormat GetColorFormat(unsigned int alIndex) const { return GetVulkanColorFormat(alIndex); }
		cVulkanTexture* GetDepthTexture() const { return mDepthAttachment.mpTexture; }
		cDepthStencilBufferVulkan* GetDepthStencilBuffer() const
		{
			return mDepthAttachment.mpDepthStencilBuffer != NULL
				? mDepthAttachment.mpDepthStencilBuffer : mStencilAttachment.mpDepthStencilBuffer;
		}
		VkImageView GetDepthImageView() const;
		VkFormat GetDepthFormat() const { return GetVulkanDepthFormat(); }
		VkImageAspectFlags GetDepthAspect() const;

		/** Populate dynamic-rendering descriptors for the currently selected views. */
		bool BuildRenderingInfo(VkRenderingInfo& aRenderingInfo,
			VkRenderingAttachmentInfo* apColorAttachments,
			unsigned int alColorAttachmentCapacity,
			VkRenderingAttachmentInfo* apDepthAttachment,
			VkRenderingAttachmentInfo* apStencilAttachment,
			const VkClearValue* apColorClearValues = NULL,
			const VkClearValue* apDepthStencilClearValue = NULL,
			VkAttachmentLoadOp aLoadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
			VkAttachmentStoreOp aStoreOp = VK_ATTACHMENT_STORE_OP_STORE) const;

		/** Transition attached images to dynamic-rendering attachment layouts. */
		bool TransitionToAttachmentLayouts(VkCommandBuffer aCommandBuffer);

		/** Transition attached textures back to shader-readable layouts. */
		bool TransitionToShaderReadLayouts(VkCommandBuffer aCommandBuffer);
		bool TransitionForRendering(VkCommandBuffer aCommandBuffer)
		{
			return TransitionToAttachmentLayouts(aCommandBuffer);
		}
		bool TransitionForSampling(VkCommandBuffer aCommandBuffer)
		{
			return TransitionToShaderReadLayouts(aCommandBuffer);
		}

	private:
		cFrameBufferVulkan(const cFrameBufferVulkan&);
		cFrameBufferVulkan& operator=(const cFrameBufferVulkan&);

		void ClearTextureAttachment(cVulkanFrameBufferAttachment& aAttachment,
			iFrameBufferAttachment*& apLegacyAttachment);
		bool AttachTexture(cVulkanFrameBufferAttachment& aAttachment,
			iFrameBufferAttachment*& apLegacyAttachment, iTexture* apTexture,
			int alMipmapLevel, int alBaseLayer, bool abDepthStencil);
		bool AttachDepthStencilBuffer(iDepthStencilBuffer* apBuffer);
		bool ValidateAttachment(const cVulkanFrameBufferAttachment& aAttachment,
			const char* asAttachmentName, bool abDepthStencil, cVector2l& avExpectedSize) const;
		bool ValidateFormat(VkFormat aFormat, bool abDepthStencil,
			const char* asAttachmentName) const;
		bool TransitionAttachment(cVulkanFrameBufferAttachment& aAttachment,
			VkCommandBuffer aCommandBuffer, VkImageLayout aNewLayout,
			VkPipelineStageFlags aDestinationStage, VkAccessFlags aDestinationAccess);
		void MarkChanged();

		cLowLevelGraphicsVulkan* mpVulkanGraphics;
		cVulkanFrameBufferAttachment mvColorAttachments[kMaxDrawColorBuffers];
		cVulkanFrameBufferAttachment mDepthAttachment;
		cVulkanFrameBufferAttachment mStencilAttachment;
		bool mbCompiled;
		bool mbIsUpdated;
	};
}

#endif // HPL_FRAME_BUFFER_VULKAN_H
