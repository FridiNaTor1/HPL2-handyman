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

#ifndef HPL_VULKAN_TEXTURE_H
#define HPL_VULKAN_TEXTURE_H

#include "graphics/Texture.h"

#include <vulkan/vulkan.h>

namespace hpl {

	class cLowLevelGraphicsVulkan;

	/** Direct-Vulkan implementation of HPL2's legacy texture contract. */
	class cVulkanTexture : public iTexture
	{
	public:
		cVulkanTexture(const tString& asName, eTextureType aType,
			eTextureUsage aUsage, cLowLevelGraphicsVulkan* apLowLevelGraphics);
		~cVulkanTexture();

		bool CreateFromBitmap(cBitmap* apBitmap);
		bool CreateAnimFromBitmapVec(std::vector<cBitmap*>* apBitmaps);
		bool CreateCubeFromBitmapVec(std::vector<cBitmap*>* apBitmaps);
		bool CreateFromRawData(const cVector3l& avSize, ePixelFormat aPixelFormat,
			unsigned char* apData);
		void SetRawData(int alLevel, const cVector3l& avOffset,
			const cVector3l& avSize, ePixelFormat aPixelFormat, void* apData);

		void SetFilter(eTextureFilter aFilter);
		void SetAnisotropyDegree(float afDegree);
		void SetWrapS(eTextureWrap aMode);
		void SetWrapT(eTextureWrap aMode);
		void SetWrapR(eTextureWrap aMode);
		void SetWrapSTR(eTextureWrap aMode);
		void SetCompareMode(eTextureCompareMode aMode);
		void SetCompareFunc(eTextureCompareFunc aFunc);
		void AutoGenerateMipmaps();

		void Update(float afTimeStep);
		bool HasAnimation();
		void NextFrame();
		void PrevFrame();
		float GetT();
		float GetTimeCount();
		void SetTimeCount(float afTime);

		/** Vulkan handles cannot be represented by HPL's legacy int handle. */
		int GetCurrentLowlevelHandle();

		bool IsValid() const;
		VkImage GetVulkanImage() const;

		/** Whole image/cubemap/volume view intended for sampled descriptors. */
		VkImageView GetVulkanMainImageView() const;

		/**
		 * Owned attachment view selecting a mip and array-layer range. Cubemap
		 * faces use layers 0..5. A 3D Z slice requires
		 * VK_EXT_image_2d_view_of_3d, so the core path returns VK_NULL_HANDLE
		 * with a diagnostic.
		 */
		VkImageView GetVulkanImageView(unsigned int alMipLevel = 0,
			unsigned int alBaseLayer = 0, unsigned int alLayerCount = 1) const;

		VkSampler GetVulkanSampler() const;
		VkFormat GetVulkanFormat() const;
		VkImageLayout GetVulkanImageLayout() const;
		VkImageLayout GetVulkanSubresourceLayout(unsigned int alMipLevel,
			unsigned int alLayer = 0) const;
		void SetVulkanImageLayout(VkImageLayout aLayout);
		VkImageAspectFlags GetVulkanAspectMask() const;
		unsigned int GetVulkanMipLevelCount() const;
		unsigned int GetVulkanArrayLayerCount() const;

		/** Record and track a barrier for the selected subresources. */
		bool TransitionLayout(VkCommandBuffer aCommandBuffer,
			VkImageLayout aNewLayout,
			VkPipelineStageFlags aSourceStage,
			VkPipelineStageFlags aDestinationStage,
			VkAccessFlags aSourceAccess,
			VkAccessFlags aDestinationAccess,
			unsigned int alBaseMipLevel = 0,
			unsigned int alMipLevelCount = VK_REMAINING_MIP_LEVELS,
			unsigned int alBaseLayer = 0,
			unsigned int alLayerCount = VK_REMAINING_ARRAY_LAYERS);

	private:
		cVulkanTexture(const cVulkanTexture&);
		cVulkanTexture& operator=(const cVulkanTexture&);

		struct cImpl;
		cImpl* mpImpl;
	};
}

#endif // HPL_VULKAN_TEXTURE_H
