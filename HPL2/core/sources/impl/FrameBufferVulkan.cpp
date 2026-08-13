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

#include "impl/FrameBufferVulkan.h"

#include "impl/DepthStencilBufferVulkan.h"
#include "impl/LowLevelGraphicsVulkan.h"
#include "impl/VulkanTexture.h"
#include "graphics/Texture.h"
#include "system/LowLevelSystem.h"

#include <algorithm>
#include <stdio.h>
#include <string.h>

namespace hpl {

	namespace {
		unsigned int MipDimension(int alBaseSize, unsigned int alMipLevel)
		{
			const unsigned int baseSize = alBaseSize > 0 ? (unsigned int)alBaseSize : 1;
			return std::max(1u, baseSize >> alMipLevel);
		}

		bool IsDepthFormat(VkFormat aFormat)
		{
			switch(aFormat)
			{
			case VK_FORMAT_D16_UNORM:
			case VK_FORMAT_X8_D24_UNORM_PACK32:
			case VK_FORMAT_D32_SFLOAT:
			case VK_FORMAT_D16_UNORM_S8_UINT:
			case VK_FORMAT_D24_UNORM_S8_UINT:
			case VK_FORMAT_D32_SFLOAT_S8_UINT:
				return true;
			default:
				return false;
			}
		}

		bool IsStencilFormat(VkFormat aFormat)
		{
			switch(aFormat)
			{
			case VK_FORMAT_S8_UINT:
			case VK_FORMAT_D16_UNORM_S8_UINT:
			case VK_FORMAT_D24_UNORM_S8_UINT:
			case VK_FORMAT_D32_SFLOAT_S8_UINT:
				return true;
			default:
				return false;
			}
		}

		void SourceAccessForLayout(VkImageLayout aLayout,
			VkPipelineStageFlags& aStage, VkAccessFlags& aAccess)
		{
			switch(aLayout)
			{
			case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
				aStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
				aAccess = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
					VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
				break;
			case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
			case VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL:
			case VK_IMAGE_LAYOUT_STENCIL_ATTACHMENT_OPTIMAL:
				aStage = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
					VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
				aAccess = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
					VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
				break;
			case VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL:
				aStage = VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT;
				aAccess = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
					VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
					VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
					VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
				break;
			case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
			case VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL:
			case VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL:
				aStage = VK_PIPELINE_STAGE_VERTEX_SHADER_BIT |
					VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
					VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
					VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
				aAccess = VK_ACCESS_SHADER_READ_BIT |
					VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
				break;
			case VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_STENCIL_ATTACHMENT_OPTIMAL:
			case VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_STENCIL_READ_ONLY_OPTIMAL:
				aStage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
					VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
					VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
				aAccess = VK_ACCESS_SHADER_READ_BIT |
					VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
					VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
				break;
			case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
				aStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
				aAccess = VK_ACCESS_TRANSFER_READ_BIT;
				break;
			case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
				aStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
				aAccess = VK_ACCESS_TRANSFER_WRITE_BIT;
				break;
			case VK_IMAGE_LAYOUT_GENERAL:
				aStage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
				aAccess = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
				break;
			case VK_IMAGE_LAYOUT_PREINITIALIZED:
				aStage = VK_PIPELINE_STAGE_HOST_BIT;
				aAccess = VK_ACCESS_HOST_WRITE_BIT;
				break;
			case VK_IMAGE_LAYOUT_UNDEFINED:
			default:
				aStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
				aAccess = 0;
				break;
			}
		}
	}

	cVulkanFrameBufferAttachment::cVulkanFrameBufferAttachment()
		: mpAttachment(NULL),
		  mpTexture(NULL),
		  mpDepthStencilBuffer(NULL),
		  mImage(VK_NULL_HANDLE),
		  mImageView(VK_NULL_HANDLE),
		  mFormat(VK_FORMAT_UNDEFINED),
		  mAspectMask(0),
		  mLayout(VK_IMAGE_LAYOUT_UNDEFINED),
		  mlMipLevel(0),
		  mlBaseLayer(0),
		  mlLayerCount(1),
		  mvSize(-1)
	{
	}

	cFrameBufferVulkan::cFrameBufferVulkan(const tString& asName,
		cLowLevelGraphicsVulkan* apLowLevelGraphics)
		: iFrameBuffer(asName, apLowLevelGraphics),
		  mpVulkanGraphics(apLowLevelGraphics),
		  mbCompiled(false),
		  mbIsUpdated(true)
	{
	}

	cFrameBufferVulkan::~cFrameBufferVulkan()
	{
	}

	void cFrameBufferVulkan::MarkChanged()
	{
		mbCompiled = false;
		mbIsUpdated = true;
		mvSize = cVector2l(-1);
	}

	void cFrameBufferVulkan::ClearTextureAttachment(
		cVulkanFrameBufferAttachment& aAttachment,
		iFrameBufferAttachment*& apLegacyAttachment)
	{
		aAttachment = cVulkanFrameBufferAttachment();
		apLegacyAttachment = NULL;
		MarkChanged();
	}

	bool cFrameBufferVulkan::AttachTexture(
		cVulkanFrameBufferAttachment& aAttachment,
		iFrameBufferAttachment*& apLegacyAttachment, iTexture* apTexture,
		int alMipmapLevel, int alBaseLayer, bool abDepthStencil)
	{
		if(apTexture == NULL)
		{
			ClearTextureAttachment(aAttachment, apLegacyAttachment);
			return true;
		}
		if(alMipmapLevel < 0 || alBaseLayer < 0)
		{
			Error("Frame buffer '%s' received a negative mip level or image layer.\n", msName.c_str());
			return false;
		}

		cVulkanTexture* texture = dynamic_cast<cVulkanTexture*>(apTexture);
		if(texture == NULL)
		{
			Error("Frame buffer '%s' cannot attach a non-Vulkan texture.\n", msName.c_str());
			return false;
		}
		if(apTexture->GetUsage() != eTextureUsage_RenderTarget)
		{
			Error("Frame buffer '%s' cannot attach texture '%s' because it was not created for render-target usage.\n",
				msName.c_str(), apTexture->GetName().c_str());
			return false;
		}
		if((unsigned int)alMipmapLevel >= texture->GetVulkanMipLevelCount() ||
			(unsigned int)alBaseLayer >= texture->GetVulkanArrayLayerCount())
		{
			Error("Frame buffer '%s' texture subresource mip %d, layer %d is out of range (%u mips, %u layers).\n",
				msName.c_str(), alMipmapLevel, alBaseLayer,
				texture->GetVulkanMipLevelCount(), texture->GetVulkanArrayLayerCount());
			return false;
		}

		const VkImageView view = texture->GetVulkanImageView(
			(unsigned int)alMipmapLevel, (unsigned int)alBaseLayer, 1);
		if(texture->GetVulkanImage() == VK_NULL_HANDLE || view == VK_NULL_HANDLE)
		{
			Error("Frame buffer '%s' texture attachment has no Vulkan image or compatible image view.\n",
				msName.c_str());
			return false;
		}

		cVulkanFrameBufferAttachment attachment;
		attachment.mpAttachment = apTexture;
		attachment.mpTexture = texture;
		attachment.mImage = texture->GetVulkanImage();
		attachment.mImageView = view;
		attachment.mFormat = texture->GetVulkanFormat();
		attachment.mAspectMask = texture->GetVulkanAspectMask();
		attachment.mLayout = texture->GetVulkanSubresourceLayout(
			(unsigned int)alMipmapLevel, (unsigned int)alBaseLayer);
		attachment.mlMipLevel = (unsigned int)alMipmapLevel;
		attachment.mlBaseLayer = (unsigned int)alBaseLayer;
		attachment.mvSize = cVector2l(
			(int)MipDimension(apTexture->GetWidth(), attachment.mlMipLevel),
			(int)MipDimension(apTexture->GetHeight(), attachment.mlMipLevel));

		const bool formatIsDepth = IsDepthFormat(attachment.mFormat) ||
			IsStencilFormat(attachment.mFormat);
		if(abDepthStencil != formatIsDepth)
		{
			Error("Frame buffer '%s' cannot use Vulkan format %d as a %s attachment.\n",
				msName.c_str(), (int)attachment.mFormat,
				abDepthStencil ? "depth/stencil" : "color");
			return false;
		}
		if((!abDepthStencil &&
			(attachment.mAspectMask & VK_IMAGE_ASPECT_COLOR_BIT) == 0) ||
			(abDepthStencil &&
			(attachment.mAspectMask & VK_IMAGE_ASPECT_DEPTH_BIT) == 0))
		{
			Error("Frame buffer '%s' texture attachment has incompatible Vulkan image aspects 0x%x.\n",
				msName.c_str(), (unsigned int)attachment.mAspectMask);
			return false;
		}

		aAttachment = attachment;
		apLegacyAttachment = apTexture;
		MarkChanged();
		return true;
	}

	void cFrameBufferVulkan::SetTexture2D(int alColorIdx, iTexture* apTexture,
		int alMipmapLevel)
	{
		if(alColorIdx < 0 || alColorIdx >= kMaxDrawColorBuffers)
		{
			Error("Frame buffer '%s' color attachment index %d is out of range.\n",
				msName.c_str(), alColorIdx);
			return;
		}
		if(apTexture != NULL && apTexture->GetType() != eTextureType_2D &&
			apTexture->GetType() != eTextureType_Rect)
		{
			Error("Frame buffer '%s' requires a 2D or rectangle texture for color attachment %d.\n",
				msName.c_str(), alColorIdx);
			return;
		}
		AttachTexture(mvColorAttachments[alColorIdx], mpColorBuffer[alColorIdx],
			apTexture, alMipmapLevel, 0, false);
	}

	void cFrameBufferVulkan::SetTexture3D(int alColorIdx, iTexture* apTexture,
		int alZ, int alMipmapLevel)
	{
		if(alColorIdx < 0 || alColorIdx >= kMaxDrawColorBuffers)
		{
			Error("Frame buffer '%s' color attachment index %d is out of range.\n",
				msName.c_str(), alColorIdx);
			return;
		}
		if(apTexture == NULL)
		{
			ClearTextureAttachment(mvColorAttachments[alColorIdx], mpColorBuffer[alColorIdx]);
			return;
		}
		if(apTexture->GetType() != eTextureType_3D)
		{
			Error("Frame buffer '%s' requires a 3D texture for color attachment %d.\n",
				msName.c_str(), alColorIdx);
			return;
		}

		// Vulkan 1.3 cannot create a 2D attachment view of a 3D image without
		// VK_EXT_image_2d_view_of_3d. Refuse the attachment explicitly instead of
		// silently rendering to the wrong slice. HPL2 currently has no 3D-FBO users.
		Error("Frame buffer '%s' cannot attach 3D texture slice %d at mip %d without VK_EXT_image_2d_view_of_3d support.\n",
			msName.c_str(), alZ, alMipmapLevel);
	}

	void cFrameBufferVulkan::SetTextureCubeMap(int alColorIdx, iTexture* apTexture,
		int alFace, int alMipmapLevel)
	{
		if(alColorIdx < 0 || alColorIdx >= kMaxDrawColorBuffers)
		{
			Error("Frame buffer '%s' color attachment index %d is out of range.\n",
				msName.c_str(), alColorIdx);
			return;
		}
		if(apTexture != NULL && apTexture->GetType() != eTextureType_CubeMap)
		{
			Error("Frame buffer '%s' requires a cube texture for color attachment %d.\n",
				msName.c_str(), alColorIdx);
			return;
		}
		if(apTexture != NULL && (alFace < 0 || alFace >= 6))
		{
			Error("Frame buffer '%s' cube face %d is out of range.\n", msName.c_str(), alFace);
			return;
		}
		AttachTexture(mvColorAttachments[alColorIdx], mpColorBuffer[alColorIdx],
			apTexture, alMipmapLevel, alFace, false);
	}

	void cFrameBufferVulkan::SetDepthTexture2D(iTexture* apTexture, int alMipmapLevel)
	{
		if(apTexture != NULL && apTexture->GetType() != eTextureType_2D &&
			apTexture->GetType() != eTextureType_Rect)
		{
			Error("Frame buffer '%s' requires a 2D depth texture.\n", msName.c_str());
			return;
		}
		const bool replacePairedStencil = mpStencilBuffer != NULL &&
			mpStencilBuffer == mpDepthBuffer;
		if(AttachTexture(mDepthAttachment, mpDepthBuffer, apTexture,
			alMipmapLevel, 0, true))
		{
			if(apTexture != NULL && (mDepthAttachment.mAspectMask & VK_IMAGE_ASPECT_STENCIL_BIT) != 0)
			{
				mStencilAttachment = mDepthAttachment;
				mpStencilBuffer = apTexture;
			}
			else if(replacePairedStencil)
			{
				mStencilAttachment = cVulkanFrameBufferAttachment();
				mpStencilBuffer = NULL;
			}
		}
	}

	void cFrameBufferVulkan::SetDepthTextureCubeMap(iTexture* apTexture,
		int alFace, int alMipmapLevel)
	{
		if(apTexture != NULL && apTexture->GetType() != eTextureType_CubeMap)
		{
			Error("Frame buffer '%s' requires a cube depth texture.\n", msName.c_str());
			return;
		}
		if(apTexture != NULL && (alFace < 0 || alFace >= 6))
		{
			Error("Frame buffer '%s' cube face %d is out of range.\n", msName.c_str(), alFace);
			return;
		}
		const bool replacePairedStencil = mpStencilBuffer != NULL &&
			mpStencilBuffer == mpDepthBuffer;
		if(AttachTexture(mDepthAttachment, mpDepthBuffer, apTexture,
			alMipmapLevel, alFace, true))
		{
			if(apTexture != NULL && (mDepthAttachment.mAspectMask & VK_IMAGE_ASPECT_STENCIL_BIT) != 0)
			{
				mStencilAttachment = mDepthAttachment;
				mpStencilBuffer = apTexture;
			}
			else if(replacePairedStencil)
			{
				mStencilAttachment = cVulkanFrameBufferAttachment();
				mpStencilBuffer = NULL;
			}
		}
	}

	bool cFrameBufferVulkan::AttachDepthStencilBuffer(iDepthStencilBuffer* apBuffer)
	{
		if(apBuffer == NULL)
		{
			mDepthAttachment = cVulkanFrameBufferAttachment();
			mStencilAttachment = cVulkanFrameBufferAttachment();
			mpDepthBuffer = NULL;
			mpStencilBuffer = NULL;
			MarkChanged();
			return true;
		}

		cDepthStencilBufferVulkan* buffer =
			dynamic_cast<cDepthStencilBufferVulkan*>(apBuffer);
		if(buffer == NULL)
		{
			Error("Frame buffer '%s' cannot attach a non-Vulkan depth/stencil buffer.\n",
				msName.c_str());
			return false;
		}
		if(buffer->GetVulkanImage() == VK_NULL_HANDLE ||
			buffer->GetVulkanImageView() == VK_NULL_HANDLE)
		{
			Error("Frame buffer '%s' depth/stencil buffer has no Vulkan image or image view.\n",
				msName.c_str());
			return false;
		}

		cVulkanFrameBufferAttachment attachment;
		attachment.mpAttachment = apBuffer;
		attachment.mpDepthStencilBuffer = buffer;
		attachment.mImage = buffer->GetVulkanImage();
		attachment.mImageView = buffer->GetVulkanImageView();
		attachment.mFormat = buffer->GetVulkanFormat();
		attachment.mAspectMask = buffer->GetVulkanAspectMask();
		attachment.mLayout = buffer->GetVulkanImageLayout();
		attachment.mvSize = apBuffer->GetSize();

		if(!IsDepthFormat(attachment.mFormat) && !IsStencilFormat(attachment.mFormat))
		{
			Error("Frame buffer '%s' depth/stencil buffer has invalid Vulkan format %d.\n",
				msName.c_str(), (int)attachment.mFormat);
			return false;
		}

		mDepthAttachment = cVulkanFrameBufferAttachment();
		mStencilAttachment = cVulkanFrameBufferAttachment();
		mpDepthBuffer = NULL;
		mpStencilBuffer = NULL;
		if((attachment.mAspectMask & VK_IMAGE_ASPECT_DEPTH_BIT) != 0)
		{
			mDepthAttachment = attachment;
			mpDepthBuffer = apBuffer;
		}
		if((attachment.mAspectMask & VK_IMAGE_ASPECT_STENCIL_BIT) != 0)
		{
			mStencilAttachment = attachment;
			mpStencilBuffer = apBuffer;
		}
		MarkChanged();
		return true;
	}

	void cFrameBufferVulkan::SetDepthStencilBuffer(iDepthStencilBuffer* apBuffer)
	{
		AttachDepthStencilBuffer(apBuffer);
	}

	bool cFrameBufferVulkan::ValidateFormat(VkFormat aFormat, bool abDepthStencil,
		const char* asAttachmentName) const
	{
		if(aFormat == VK_FORMAT_UNDEFINED || mpVulkanGraphics == NULL ||
			mpVulkanGraphics->GetVulkanPhysicalDevice() == VK_NULL_HANDLE)
		{
			Error("Frame buffer '%s' %s has no valid Vulkan format or physical device.\n",
				msName.c_str(), asAttachmentName);
			return false;
		}

		VkFormatProperties properties;
		memset(&properties, 0, sizeof(properties));
		vkGetPhysicalDeviceFormatProperties(mpVulkanGraphics->GetVulkanPhysicalDevice(),
			aFormat, &properties);
		const VkFormatFeatureFlags requiredFeature = abDepthStencil
			? VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT
			: VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT;
		if((properties.optimalTilingFeatures & requiredFeature) == 0)
		{
			Error("Frame buffer '%s' %s Vulkan format %d lacks attachment support.\n",
				msName.c_str(), asAttachmentName, (int)aFormat);
			return false;
		}
		return true;
	}

	bool cFrameBufferVulkan::ValidateAttachment(
		const cVulkanFrameBufferAttachment& aAttachment,
		const char* asAttachmentName, bool abDepthStencil,
		cVector2l& avExpectedSize) const
	{
		if(!aAttachment.IsAttached())
			return true;
		if(aAttachment.mImage == VK_NULL_HANDLE || aAttachment.mImageView == VK_NULL_HANDLE ||
			aAttachment.mvSize.x <= 0 || aAttachment.mvSize.y <= 0)
		{
			Error("Frame buffer '%s' %s has an incomplete Vulkan image attachment.\n",
				msName.c_str(), asAttachmentName);
			return false;
		}
		if(!ValidateFormat(aAttachment.mFormat, abDepthStencil, asAttachmentName))
			return false;
		if(avExpectedSize.x < 0)
			avExpectedSize = aAttachment.mvSize;
		else if(avExpectedSize != aAttachment.mvSize)
		{
			Error("Frame buffer '%s' %s size %dx%d does not match %dx%d.\n",
				msName.c_str(), asAttachmentName,
				aAttachment.mvSize.x, aAttachment.mvSize.y,
				avExpectedSize.x, avExpectedSize.y);
			return false;
		}
		return true;
	}

	bool cFrameBufferVulkan::CompileAndValidate()
	{
		mbCompiled = false;
		cVector2l expectedSize(-1);
		bool hasAttachment = false;
		for(int i = 0; i < kMaxDrawColorBuffers; ++i)
		{
			char name[32];
			snprintf(name, sizeof(name), "color attachment %d", i);
			if(!ValidateAttachment(mvColorAttachments[i], name, false, expectedSize))
				return false;
			hasAttachment = hasAttachment || mvColorAttachments[i].IsAttached();
		}
		if(!ValidateAttachment(mDepthAttachment, "depth attachment", true, expectedSize) ||
			!ValidateAttachment(mStencilAttachment, "stencil attachment", true, expectedSize))
			return false;
		hasAttachment = hasAttachment || mDepthAttachment.IsAttached() ||
			mStencilAttachment.IsAttached();

		if(!hasAttachment)
		{
			Error("Frame buffer '%s' is not complete: no attachments.\n", msName.c_str());
			return false;
		}
		if(mDepthAttachment.IsAttached() &&
			(mDepthAttachment.mAspectMask & VK_IMAGE_ASPECT_DEPTH_BIT) == 0)
		{
			Error("Frame buffer '%s' depth attachment has no depth aspect.\n", msName.c_str());
			return false;
		}
		if(mStencilAttachment.IsAttached() &&
			(mStencilAttachment.mAspectMask & VK_IMAGE_ASPECT_STENCIL_BIT) == 0)
		{
			Error("Frame buffer '%s' stencil attachment has no stencil aspect.\n", msName.c_str());
			return false;
		}

		mvSize = expectedSize;
		mbCompiled = true;
		mbIsUpdated = true;
		return true;
	}

	void cFrameBufferVulkan::PostBindUpdate()
	{
		for(int i = 0; i < kMaxDrawColorBuffers; ++i)
		{
			if(mvColorAttachments[i].mpTexture != NULL &&
				mvColorAttachments[i].mpTexture->UsesMipMaps())
				mvColorAttachments[i].mpTexture->AutoGenerateMipmaps();
		}
		if(mDepthAttachment.mpTexture != NULL && mDepthAttachment.mpTexture->UsesMipMaps())
			mDepthAttachment.mpTexture->AutoGenerateMipmaps();
	}

	const cVulkanFrameBufferAttachment& cFrameBufferVulkan::GetVulkanColorAttachment(
		unsigned int alIndex) const
	{
		static const cVulkanFrameBufferAttachment emptyAttachment;
		return alIndex < kMaxDrawColorBuffers ? mvColorAttachments[alIndex] : emptyAttachment;
	}

	const cVulkanFrameBufferAttachment& cFrameBufferVulkan::GetVulkanDepthAttachment() const
	{
		return mDepthAttachment;
	}

	const cVulkanFrameBufferAttachment& cFrameBufferVulkan::GetVulkanStencilAttachment() const
	{
		return mStencilAttachment;
	}

	unsigned int cFrameBufferVulkan::GetVulkanColorAttachmentCount() const
	{
		unsigned int count = 0;
		for(int i = 0; i < kMaxDrawColorBuffers; ++i)
			if(mvColorAttachments[i].IsAttached()) count = i + 1;
		return count;
	}

	VkFormat cFrameBufferVulkan::GetVulkanColorFormat(unsigned int alIndex) const
	{
		return alIndex < kMaxDrawColorBuffers
			? mvColorAttachments[alIndex].mFormat : VK_FORMAT_UNDEFINED;
	}

	VkFormat cFrameBufferVulkan::GetVulkanDepthFormat() const
	{
		return mDepthAttachment.mFormat;
	}

	VkFormat cFrameBufferVulkan::GetVulkanStencilFormat() const
	{
		return mStencilAttachment.mFormat;
	}

	cVulkanTexture* cFrameBufferVulkan::GetColorTexture(unsigned int alIndex) const
	{
		return alIndex < kMaxDrawColorBuffers
			? mvColorAttachments[alIndex].mpTexture : NULL;
	}

	VkImageView cFrameBufferVulkan::GetColorImageView(unsigned int alIndex) const
	{
		return alIndex < kMaxDrawColorBuffers
			? mvColorAttachments[alIndex].mImageView : VK_NULL_HANDLE;
	}

	VkImageView cFrameBufferVulkan::GetDepthImageView() const
	{
		return mDepthAttachment.IsAttached()
			? mDepthAttachment.mImageView : mStencilAttachment.mImageView;
	}

	VkImageAspectFlags cFrameBufferVulkan::GetDepthAspect() const
	{
		return mDepthAttachment.IsAttached()
			? mDepthAttachment.mAspectMask : mStencilAttachment.mAspectMask;
	}

	bool cFrameBufferVulkan::BuildRenderingInfo(VkRenderingInfo& aRenderingInfo,
		VkRenderingAttachmentInfo* apColorAttachments,
		unsigned int alColorAttachmentCapacity,
		VkRenderingAttachmentInfo* apDepthAttachment,
		VkRenderingAttachmentInfo* apStencilAttachment,
		const VkClearValue* apColorClearValues,
		const VkClearValue* apDepthStencilClearValue,
		VkAttachmentLoadOp aLoadOp, VkAttachmentStoreOp aStoreOp) const
	{
		if(!mbCompiled)
		{
			Error("Frame buffer '%s' must compile before building Vulkan rendering info.\n",
				msName.c_str());
			return false;
		}

		const unsigned int colorCount = GetVulkanColorAttachmentCount();
		if(colorCount > alColorAttachmentCapacity ||
			(colorCount > 0 && apColorAttachments == NULL))
		{
			Error("Frame buffer '%s' rendering-info color attachment storage is too small.\n",
				msName.c_str());
			return false;
		}

		for(unsigned int i = 0; i < colorCount; ++i)
		{
			VkRenderingAttachmentInfo& info = apColorAttachments[i];
			memset(&info, 0, sizeof(info));
			info.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
			if(mvColorAttachments[i].IsAttached())
			{
				info.imageView = mvColorAttachments[i].mImageView;
				info.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
				info.loadOp = aLoadOp;
				info.storeOp = aStoreOp;
				if(apColorClearValues != NULL) info.clearValue = apColorClearValues[i];
			}
			else
			{
				info.imageView = VK_NULL_HANDLE;
				info.imageLayout = VK_IMAGE_LAYOUT_UNDEFINED;
				info.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
				info.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
			}
		}

		if(apDepthAttachment != NULL)
		{
			memset(apDepthAttachment, 0, sizeof(*apDepthAttachment));
			apDepthAttachment->sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
			if(mDepthAttachment.IsAttached())
			{
				apDepthAttachment->imageView = mDepthAttachment.mImageView;
				apDepthAttachment->imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
				apDepthAttachment->loadOp = aLoadOp;
				apDepthAttachment->storeOp = aStoreOp;
				if(apDepthStencilClearValue != NULL)
					apDepthAttachment->clearValue = *apDepthStencilClearValue;
			}
		}
		if(apStencilAttachment != NULL)
		{
			memset(apStencilAttachment, 0, sizeof(*apStencilAttachment));
			apStencilAttachment->sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
			if(mStencilAttachment.IsAttached())
			{
				apStencilAttachment->imageView = mStencilAttachment.mImageView;
				apStencilAttachment->imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
				apStencilAttachment->loadOp = aLoadOp;
				apStencilAttachment->storeOp = aStoreOp;
				if(apDepthStencilClearValue != NULL)
					apStencilAttachment->clearValue = *apDepthStencilClearValue;
			}
		}

		memset(&aRenderingInfo, 0, sizeof(aRenderingInfo));
		aRenderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
		aRenderingInfo.renderArea.offset.x = 0;
		aRenderingInfo.renderArea.offset.y = 0;
		aRenderingInfo.renderArea.extent.width = (unsigned int)mvSize.x;
		aRenderingInfo.renderArea.extent.height = (unsigned int)mvSize.y;
		aRenderingInfo.layerCount = 1;
		aRenderingInfo.colorAttachmentCount = colorCount;
		aRenderingInfo.pColorAttachments = colorCount > 0 ? apColorAttachments : NULL;
		aRenderingInfo.pDepthAttachment = mDepthAttachment.IsAttached()
			? apDepthAttachment : NULL;
		aRenderingInfo.pStencilAttachment = mStencilAttachment.IsAttached()
			? apStencilAttachment : NULL;

		if((mDepthAttachment.IsAttached() && apDepthAttachment == NULL) ||
			(mStencilAttachment.IsAttached() && apStencilAttachment == NULL))
		{
			Error("Frame buffer '%s' rendering-info depth/stencil storage is missing.\n",
				msName.c_str());
			return false;
		}
		return true;
	}

	bool cFrameBufferVulkan::TransitionAttachment(
		cVulkanFrameBufferAttachment& aAttachment,
		VkCommandBuffer aCommandBuffer, VkImageLayout aNewLayout,
		VkPipelineStageFlags aDestinationStage, VkAccessFlags aDestinationAccess)
	{
		if(!aAttachment.IsAttached()) return true;
		if(aCommandBuffer == VK_NULL_HANDLE || aAttachment.mImage == VK_NULL_HANDLE)
			return false;

		VkImageLayout oldLayout = aAttachment.mLayout;
		if(aAttachment.mpTexture != NULL)
			oldLayout = aAttachment.mpTexture->GetVulkanSubresourceLayout(
				aAttachment.mlMipLevel, aAttachment.mlBaseLayer);
		else if(aAttachment.mpDepthStencilBuffer != NULL)
			oldLayout = aAttachment.mpDepthStencilBuffer->GetVulkanImageLayout();
		if(oldLayout == aNewLayout)
		{
			// A layout transition is also the memory dependency between two
			// rendering uses. Attachment-only depth buffers deliberately remain in
			// the same layout after a pass, so retain the barrier even when no
			// layout change is needed.
			VkPipelineStageFlags sourceStage;
			VkAccessFlags sourceAccess;
			SourceAccessForLayout(oldLayout, sourceStage, sourceAccess);
			VkImageMemoryBarrier barrier;
			memset(&barrier, 0, sizeof(barrier));
			barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
			barrier.srcAccessMask = sourceAccess;
			barrier.dstAccessMask = aDestinationAccess;
			barrier.oldLayout = oldLayout;
			barrier.newLayout = aNewLayout;
			barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barrier.image = aAttachment.mImage;
			barrier.subresourceRange.aspectMask = aAttachment.mAspectMask;
			barrier.subresourceRange.baseMipLevel = aAttachment.mlMipLevel;
			barrier.subresourceRange.levelCount = 1;
			barrier.subresourceRange.baseArrayLayer = aAttachment.mlBaseLayer;
			barrier.subresourceRange.layerCount = aAttachment.mlLayerCount;
			vkCmdPipelineBarrier(aCommandBuffer, sourceStage, aDestinationStage,
				0, 0, NULL, 0, NULL, 1, &barrier);
			aAttachment.mLayout = aNewLayout;
			return true;
		}

		VkPipelineStageFlags sourceStage;
		VkAccessFlags sourceAccess;
		SourceAccessForLayout(oldLayout, sourceStage, sourceAccess);
		if(aAttachment.mpTexture != NULL)
		{
			if(!aAttachment.mpTexture->TransitionLayout(aCommandBuffer, aNewLayout,
				sourceStage, aDestinationStage, sourceAccess, aDestinationAccess,
				aAttachment.mlMipLevel, 1, aAttachment.mlBaseLayer,
				aAttachment.mlLayerCount))
				return false;
		}
		else if(aAttachment.mpDepthStencilBuffer != NULL)
		{
			if(!aAttachment.mpDepthStencilBuffer->TransitionLayout(aCommandBuffer,
				aNewLayout, sourceStage, aDestinationStage, sourceAccess,
				aDestinationAccess))
				return false;
		}
		else
		{
			return false;
		}

		aAttachment.mLayout = aNewLayout;
		return true;
	}

	bool cFrameBufferVulkan::TransitionToAttachmentLayouts(VkCommandBuffer aCommandBuffer)
	{
		if(!mbCompiled || aCommandBuffer == VK_NULL_HANDLE) return false;
		for(int i = 0; i < kMaxDrawColorBuffers; ++i)
		{
			if(!TransitionAttachment(mvColorAttachments[i], aCommandBuffer,
				VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
				VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
				VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
					VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT))
				return false;
		}
		if(!TransitionAttachment(mDepthAttachment, aCommandBuffer,
			VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
			VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
				VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
			VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
				VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT))
			return false;
		// Packed depth/stencil aliases one image and one transition. Only issue a
		// separate stencil transition when it is actually a different resource.
		if(mStencilAttachment.IsAttached() &&
			mStencilAttachment.mImage != mDepthAttachment.mImage &&
			!TransitionAttachment(mStencilAttachment, aCommandBuffer,
				VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
				VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
					VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
				VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
					VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT))
			return false;
		if(mStencilAttachment.mImage == mDepthAttachment.mImage)
			mStencilAttachment.mLayout = mDepthAttachment.mLayout;
		return true;
	}

	bool cFrameBufferVulkan::TransitionToShaderReadLayouts(VkCommandBuffer aCommandBuffer)
	{
		if(!mbCompiled || aCommandBuffer == VK_NULL_HANDLE) return false;
		for(int i = 0; i < kMaxDrawColorBuffers; ++i)
		{
			if(!TransitionAttachment(mvColorAttachments[i], aCommandBuffer,
				VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
				VK_PIPELINE_STAGE_VERTEX_SHADER_BIT |
					VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
				VK_ACCESS_SHADER_READ_BIT))
				return false;
		}
		// Depth/stencil textures can be sampled after the render pass. A
		// cDepthStencilBufferVulkan is an attachment-only renderbuffer, though,
		// so keep it in its attachment layout rather than advertising shader
		// access that its VkImage was not created to support.
		if(mDepthAttachment.mpTexture != NULL &&
			!TransitionAttachment(mDepthAttachment, aCommandBuffer,
				VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
				VK_PIPELINE_STAGE_VERTEX_SHADER_BIT |
					VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
				VK_ACCESS_SHADER_READ_BIT))
			return false;
		if(mStencilAttachment.IsAttached() &&
			mStencilAttachment.mImage != mDepthAttachment.mImage &&
			mStencilAttachment.mpTexture != NULL &&
			!TransitionAttachment(mStencilAttachment, aCommandBuffer,
				VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
				VK_PIPELINE_STAGE_VERTEX_SHADER_BIT |
					VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
				VK_ACCESS_SHADER_READ_BIT))
			return false;
		if(mStencilAttachment.mImage == mDepthAttachment.mImage)
			mStencilAttachment.mLayout = mDepthAttachment.mLayout;
		return true;
	}
}
