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

#include "impl/VulkanTexture.h"
#include "impl/VulkanTextureCompression.h"

#include "graphics/Bitmap.h"
#include "impl/LowLevelGraphicsVulkan.h"
#include "system/LowLevelSystem.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

namespace hpl {

	namespace {

		enum eUploadConversion
		{
			eUploadConversion_None,
			eUploadConversion_RGB8ToRGBA8,
			eUploadConversion_BGR8ToBGRA8,
			eUploadConversion_RGB16ToRGBA16,
			eUploadConversion_RGB32ToRGBA32,
			eUploadConversion_DXT1ToRGBA8,
			eUploadConversion_DXT3ToRGBA8,
			eUploadConversion_DXT5ToRGBA8,
			eUploadConversion_UnsupportedDepth
		};

		struct cFormatMapping
		{
			cFormatMapping()
				: mFormat(VK_FORMAT_UNDEFINED), mlSourceBytes(0), mlStorageBytes(0),
				  mlBlockBytes(0), mbSourceCompressed(false),
				  mbStorageCompressed(false), mbDepth(false),
				  mConversion(eUploadConversion_None)
			{
				mComponents.r = VK_COMPONENT_SWIZZLE_IDENTITY;
				mComponents.g = VK_COMPONENT_SWIZZLE_IDENTITY;
				mComponents.b = VK_COMPONENT_SWIZZLE_IDENTITY;
				mComponents.a = VK_COMPONENT_SWIZZLE_IDENTITY;
			}

			VkFormat mFormat;
			VkComponentMapping mComponents;
			unsigned int mlSourceBytes;
			unsigned int mlStorageBytes;
			unsigned int mlBlockBytes;
			bool mbSourceCompressed;
			bool mbStorageCompressed;
			bool mbDepth;
			eUploadConversion mConversion;
		};

		VkComponentMapping IdentityComponents()
		{
			VkComponentMapping components;
			components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
			components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
			components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
			components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
			return components;
		}

		bool MapPixelFormat(ePixelFormat aPixelFormat, cFormatMapping& aMapping)
		{
			aMapping = cFormatMapping();
			switch (aPixelFormat)
			{
			case ePixelFormat_Alpha:
				aMapping.mFormat = VK_FORMAT_R8_UNORM;
				aMapping.mlSourceBytes = aMapping.mlStorageBytes = 1;
				aMapping.mComponents.r = VK_COMPONENT_SWIZZLE_ONE;
				aMapping.mComponents.g = VK_COMPONENT_SWIZZLE_ONE;
				aMapping.mComponents.b = VK_COMPONENT_SWIZZLE_ONE;
				aMapping.mComponents.a = VK_COMPONENT_SWIZZLE_R;
				return true;
			case ePixelFormat_Luminance:
				aMapping.mFormat = VK_FORMAT_R8_UNORM;
				aMapping.mlSourceBytes = aMapping.mlStorageBytes = 1;
				aMapping.mComponents.r = VK_COMPONENT_SWIZZLE_R;
				aMapping.mComponents.g = VK_COMPONENT_SWIZZLE_R;
				aMapping.mComponents.b = VK_COMPONENT_SWIZZLE_R;
				aMapping.mComponents.a = VK_COMPONENT_SWIZZLE_ONE;
				return true;
			case ePixelFormat_LuminanceAlpha:
				aMapping.mFormat = VK_FORMAT_R8G8_UNORM;
				aMapping.mlSourceBytes = aMapping.mlStorageBytes = 2;
				aMapping.mComponents.r = VK_COMPONENT_SWIZZLE_R;
				aMapping.mComponents.g = VK_COMPONENT_SWIZZLE_R;
				aMapping.mComponents.b = VK_COMPONENT_SWIZZLE_R;
				aMapping.mComponents.a = VK_COMPONENT_SWIZZLE_G;
				return true;
			case ePixelFormat_RGB:
				aMapping.mFormat = VK_FORMAT_R8G8B8A8_UNORM;
				aMapping.mlSourceBytes = 3;
				aMapping.mlStorageBytes = 4;
				aMapping.mConversion = eUploadConversion_RGB8ToRGBA8;
				return true;
			case ePixelFormat_RGBA:
				aMapping.mFormat = VK_FORMAT_R8G8B8A8_UNORM;
				aMapping.mlSourceBytes = aMapping.mlStorageBytes = 4;
				return true;
			case ePixelFormat_BGR:
				aMapping.mFormat = VK_FORMAT_B8G8R8A8_UNORM;
				aMapping.mlSourceBytes = 3;
				aMapping.mlStorageBytes = 4;
				aMapping.mConversion = eUploadConversion_BGR8ToBGRA8;
				return true;
			case ePixelFormat_BGRA:
				aMapping.mFormat = VK_FORMAT_B8G8R8A8_UNORM;
				aMapping.mlSourceBytes = aMapping.mlStorageBytes = 4;
				return true;
			case ePixelFormat_DXT1:
				aMapping.mFormat = VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
				aMapping.mlBlockBytes = 8;
				aMapping.mbSourceCompressed = true;
				aMapping.mbStorageCompressed = true;
				return true;
			case ePixelFormat_DXT3:
				aMapping.mFormat = VK_FORMAT_BC2_UNORM_BLOCK;
				aMapping.mlBlockBytes = 16;
				aMapping.mbSourceCompressed = true;
				aMapping.mbStorageCompressed = true;
				return true;
			case ePixelFormat_DXT5:
				aMapping.mFormat = VK_FORMAT_BC3_UNORM_BLOCK;
				aMapping.mlBlockBytes = 16;
				aMapping.mbSourceCompressed = true;
				aMapping.mbStorageCompressed = true;
				return true;
			case ePixelFormat_DXT2:
			case ePixelFormat_DXT4:
				Error("[Vulkan] Premultiplied DXT2/DXT4 data has no unambiguous HPL Vulkan mapping; use DXT3/DXT5 or uncompressed data.\n");
				return false;
			case ePixelFormat_Depth16:
				aMapping.mFormat = VK_FORMAT_D16_UNORM;
				aMapping.mlSourceBytes = aMapping.mlStorageBytes = 2;
				aMapping.mbDepth = true;
				aMapping.mConversion = eUploadConversion_UnsupportedDepth;
				return true;
			case ePixelFormat_Depth24:
				aMapping.mFormat = VK_FORMAT_X8_D24_UNORM_PACK32;
				aMapping.mlSourceBytes = 3;
				aMapping.mlStorageBytes = 4;
				aMapping.mbDepth = true;
				aMapping.mConversion = eUploadConversion_UnsupportedDepth;
				return true;
			case ePixelFormat_Depth32:
				aMapping.mFormat = VK_FORMAT_D32_SFLOAT;
				aMapping.mlSourceBytes = aMapping.mlStorageBytes = 4;
				aMapping.mbDepth = true;
				aMapping.mConversion = eUploadConversion_UnsupportedDepth;
				return true;
			case ePixelFormat_Alpha16:
				aMapping.mFormat = VK_FORMAT_R16_SFLOAT;
				aMapping.mlSourceBytes = aMapping.mlStorageBytes = 2;
				aMapping.mComponents.r = VK_COMPONENT_SWIZZLE_ONE;
				aMapping.mComponents.g = VK_COMPONENT_SWIZZLE_ONE;
				aMapping.mComponents.b = VK_COMPONENT_SWIZZLE_ONE;
				aMapping.mComponents.a = VK_COMPONENT_SWIZZLE_R;
				return true;
			case ePixelFormat_Luminance16:
				aMapping.mFormat = VK_FORMAT_R16_SFLOAT;
				aMapping.mlSourceBytes = aMapping.mlStorageBytes = 2;
				aMapping.mComponents.r = VK_COMPONENT_SWIZZLE_R;
				aMapping.mComponents.g = VK_COMPONENT_SWIZZLE_R;
				aMapping.mComponents.b = VK_COMPONENT_SWIZZLE_R;
				aMapping.mComponents.a = VK_COMPONENT_SWIZZLE_ONE;
				return true;
			case ePixelFormat_LuminanceAlpha16:
				aMapping.mFormat = VK_FORMAT_R16G16_SFLOAT;
				aMapping.mlSourceBytes = aMapping.mlStorageBytes = 4;
				aMapping.mComponents.r = VK_COMPONENT_SWIZZLE_R;
				aMapping.mComponents.g = VK_COMPONENT_SWIZZLE_R;
				aMapping.mComponents.b = VK_COMPONENT_SWIZZLE_R;
				aMapping.mComponents.a = VK_COMPONENT_SWIZZLE_G;
				return true;
			case ePixelFormat_RGB16:
				aMapping.mFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
				aMapping.mlSourceBytes = 6;
				aMapping.mlStorageBytes = 8;
				aMapping.mConversion = eUploadConversion_RGB16ToRGBA16;
				return true;
			case ePixelFormat_RGBA16:
				aMapping.mFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
				aMapping.mlSourceBytes = aMapping.mlStorageBytes = 8;
				return true;
			case ePixelFormat_Alpha32:
				aMapping.mFormat = VK_FORMAT_R32_SFLOAT;
				aMapping.mlSourceBytes = aMapping.mlStorageBytes = 4;
				aMapping.mComponents.r = VK_COMPONENT_SWIZZLE_ONE;
				aMapping.mComponents.g = VK_COMPONENT_SWIZZLE_ONE;
				aMapping.mComponents.b = VK_COMPONENT_SWIZZLE_ONE;
				aMapping.mComponents.a = VK_COMPONENT_SWIZZLE_R;
				return true;
			case ePixelFormat_Luminance32:
				aMapping.mFormat = VK_FORMAT_R32_SFLOAT;
				aMapping.mlSourceBytes = aMapping.mlStorageBytes = 4;
				aMapping.mComponents.r = VK_COMPONENT_SWIZZLE_R;
				aMapping.mComponents.g = VK_COMPONENT_SWIZZLE_R;
				aMapping.mComponents.b = VK_COMPONENT_SWIZZLE_R;
				aMapping.mComponents.a = VK_COMPONENT_SWIZZLE_ONE;
				return true;
			case ePixelFormat_LuminanceAlpha32:
				aMapping.mFormat = VK_FORMAT_R32G32_SFLOAT;
				aMapping.mlSourceBytes = aMapping.mlStorageBytes = 8;
				aMapping.mComponents.r = VK_COMPONENT_SWIZZLE_R;
				aMapping.mComponents.g = VK_COMPONENT_SWIZZLE_R;
				aMapping.mComponents.b = VK_COMPONENT_SWIZZLE_R;
				aMapping.mComponents.a = VK_COMPONENT_SWIZZLE_G;
				return true;
			case ePixelFormat_RGB32:
				aMapping.mFormat = VK_FORMAT_R32G32B32A32_SFLOAT;
				aMapping.mlSourceBytes = 12;
				aMapping.mlStorageBytes = 16;
				aMapping.mConversion = eUploadConversion_RGB32ToRGBA32;
				return true;
			case ePixelFormat_RGBA32:
				aMapping.mFormat = VK_FORMAT_R32G32B32A32_SFLOAT;
				aMapping.mlSourceBytes = aMapping.mlStorageBytes = 16;
				return true;
			default:
				Error("[Vulkan] Unsupported HPL pixel format %d.\n", (int)aPixelFormat);
				return false;
			}
		}

		unsigned int FullMipLevelCount(unsigned int alWidth, unsigned int alHeight,
			unsigned int alDepth)
		{
			unsigned int size = std::max(alWidth, std::max(alHeight, alDepth));
			unsigned int levels = 1;
			while (size > 1)
			{
				size >>= 1;
				++levels;
			}
			return levels;
		}

		unsigned int MipDimension(unsigned int alBase, unsigned int alLevel)
		{
			return std::max(1u, alBase >> alLevel);
		}

		VkDeviceSize AlignUp(VkDeviceSize alValue, VkDeviceSize alAlignment)
		{
			if (alAlignment <= 1) return alValue;
			return (alValue + alAlignment - 1) / alAlignment * alAlignment;
		}

		unsigned int FindHostVisibleMemoryType(VkPhysicalDevice aPhysicalDevice,
			unsigned int alTypeBits, bool& abCoherent)
		{
			VkPhysicalDeviceMemoryProperties properties;
			vkGetPhysicalDeviceMemoryProperties(aPhysicalDevice, &properties);
			unsigned int visibleFallback = std::numeric_limits<unsigned int>::max();
			for (unsigned int i = 0; i < properties.memoryTypeCount; ++i)
			{
				if ((alTypeBits & (1u << i)) == 0) continue;
				const VkMemoryPropertyFlags flags = properties.memoryTypes[i].propertyFlags;
				if ((flags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) == 0) continue;
				if ((flags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0)
				{
					abCoherent = true;
					return i;
				}
				if (visibleFallback == std::numeric_limits<unsigned int>::max())
					visibleFallback = i;
			}
			abCoherent = false;
			return visibleFallback;
		}

		VkDeviceSize SourceDataSize(const cFormatMapping& aMapping,
			unsigned int alWidth, unsigned int alHeight, unsigned int alDepth)
		{
			if (aMapping.mbSourceCompressed)
			{
				return static_cast<VkDeviceSize>((alWidth + 3) / 4) *
					static_cast<VkDeviceSize>((alHeight + 3) / 4) *
					static_cast<VkDeviceSize>(alDepth) * aMapping.mlBlockBytes;
			}
			return static_cast<VkDeviceSize>(alWidth) * alHeight * alDepth *
				aMapping.mlSourceBytes;
		}

		VkDeviceSize StorageDataSize(const cFormatMapping& aMapping,
			unsigned int alWidth, unsigned int alHeight, unsigned int alDepth)
		{
			if (aMapping.mbStorageCompressed)
				return SourceDataSize(aMapping, alWidth, alHeight, alDepth);
			return static_cast<VkDeviceSize>(alWidth) * alHeight * alDepth *
				aMapping.mlStorageBytes;
		}

		bool AppendConvertedData(const cFormatMapping& aMapping,
			const void* apSource, VkDeviceSize alAvailableBytes,
			unsigned int alWidth, unsigned int alHeight, unsigned int alDepth,
			std::vector<unsigned char>& avDestination)
		{
			if (apSource == NULL)
			{
				Error("[Vulkan] Null texture source data was supplied for an upload.\n");
				return false;
			}

			const VkDeviceSize sourceSize = SourceDataSize(aMapping, alWidth, alHeight, alDepth);
			const VkDeviceSize storageSize = StorageDataSize(aMapping, alWidth, alHeight, alDepth);
			if (alAvailableBytes < sourceSize)
			{
				Error("[Vulkan] Texture subresource has %llu source bytes; %llu are required.\n",
					static_cast<unsigned long long>(alAvailableBytes),
					static_cast<unsigned long long>(sourceSize));
				return false;
			}
			if (storageSize > static_cast<VkDeviceSize>(std::numeric_limits<size_t>::max()) ||
				avDestination.size() > std::numeric_limits<size_t>::max() - static_cast<size_t>(storageSize))
			{
				Error("[Vulkan] Texture upload is too large for the host address space.\n");
				return false;
			}

			const unsigned char* source = static_cast<const unsigned char*>(apSource);
			const size_t oldSize = avDestination.size();
			avDestination.resize(oldSize + static_cast<size_t>(storageSize));
			unsigned char* destination = &avDestination[oldSize];

			if (aMapping.mConversion == eUploadConversion_None)
			{
				std::memcpy(destination, source, static_cast<size_t>(storageSize));
				return true;
			}
			if (aMapping.mConversion == eUploadConversion_UnsupportedDepth)
			{
				avDestination.resize(oldSize);
				Error("[Vulkan] HPL's CPU depth-data encoding is ambiguous and cannot be uploaded safely; create the depth texture with null data for render-target use.\n");
				return false;
			}
			if (aMapping.mConversion == eUploadConversion_DXT1ToRGBA8 ||
				aMapping.mConversion == eUploadConversion_DXT3ToRGBA8 ||
				aMapping.mConversion == eUploadConversion_DXT5ToRGBA8)
			{
				eVulkanDXTDecodeFormat format = eVulkanDXTDecodeFormat_DXT1;
				if (aMapping.mConversion == eUploadConversion_DXT3ToRGBA8)
					format = eVulkanDXTDecodeFormat_DXT3;
				else if (aMapping.mConversion == eUploadConversion_DXT5ToRGBA8)
					format = eVulkanDXTDecodeFormat_DXT5;
				if (DecodeVulkanDXTToRGBA8(format, source,
					static_cast<size_t>(sourceSize), alWidth, alHeight, alDepth,
					destination, static_cast<size_t>(storageSize))) return true;
				avDestination.resize(oldSize);
				return false;
			}

			const VkDeviceSize pixelCount = static_cast<VkDeviceSize>(alWidth) * alHeight * alDepth;
			if (aMapping.mConversion == eUploadConversion_RGB8ToRGBA8 ||
				aMapping.mConversion == eUploadConversion_BGR8ToBGRA8)
			{
				for (VkDeviceSize i = 0; i < pixelCount; ++i)
				{
					destination[i * 4 + 0] = source[i * 3 + 0];
					destination[i * 4 + 1] = source[i * 3 + 1];
					destination[i * 4 + 2] = source[i * 3 + 2];
					destination[i * 4 + 3] = 255;
				}
				return true;
			}
			if (aMapping.mConversion == eUploadConversion_RGB16ToRGBA16)
			{
				const unsigned char halfOne[2] = { 0x00, 0x3c };
				for (VkDeviceSize i = 0; i < pixelCount; ++i)
				{
					std::memcpy(destination + i * 8, source + i * 6, 6);
					std::memcpy(destination + i * 8 + 6, halfOne, 2);
				}
				return true;
			}
			if (aMapping.mConversion == eUploadConversion_RGB32ToRGBA32)
			{
				const float one = 1.0f;
				for (VkDeviceSize i = 0; i < pixelCount; ++i)
				{
					std::memcpy(destination + i * 16, source + i * 12, 12);
					std::memcpy(destination + i * 16 + 12, &one, sizeof(one));
				}
				return true;
			}

			avDestination.resize(oldSize);
			return false;
		}

		VkSamplerAddressMode ToAddressMode(eTextureWrap aMode)
		{
			switch (aMode)
			{
			case eTextureWrap_Repeat: return VK_SAMPLER_ADDRESS_MODE_REPEAT;
			case eTextureWrap_Clamp:
			case eTextureWrap_ClampToEdge: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
			case eTextureWrap_ClampToBorder: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
			default: return VK_SAMPLER_ADDRESS_MODE_REPEAT;
			}
		}

		VkImageLayout DefaultFinalLayout(eTextureUsage aUsage, bool abDepth)
		{
			if (aUsage == eTextureUsage_RenderTarget)
				return abDepth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
					: VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
			return VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		}

		void DestinationMasksForLayout(VkImageLayout aLayout,
			VkPipelineStageFlags& aStage, VkAccessFlags& aAccess)
		{
			switch (aLayout)
			{
			case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
				aStage = VK_PIPELINE_STAGE_VERTEX_SHADER_BIT |
					VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
				aAccess = VK_ACCESS_SHADER_READ_BIT;
				break;
			case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
				aStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
				aAccess = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
					VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
				break;
			case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
				aStage = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
					VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
				aAccess = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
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
			default:
				aStage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
				aAccess = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
				break;
			}
		}

		struct cUploadSlice
		{
			const void* mpData;
			VkDeviceSize mlDataSize;
			unsigned int mlMipLevel;
			unsigned int mlArrayLayer;
			unsigned int mlWidth;
			unsigned int mlHeight;
			unsigned int mlDepth;
		};

	}

	struct cVulkanTexture::cImpl
	{
		struct cAttachmentView
		{
			unsigned int mlMipLevel;
			unsigned int mlBaseLayer;
			unsigned int mlLayerCount;
			VkImageView mView;
		};

		struct cImageResource
		{
			cImageResource()
				: mImage(VK_NULL_HANDLE), mMemory(VK_NULL_HANDLE),
				  mMainView(VK_NULL_HANDLE)
			{
			}

			VkImage mImage;
			VkDeviceMemory mMemory;
			VkImageView mMainView;
			std::vector<cAttachmentView> mvAttachmentViews;
			std::vector<VkImageLayout> mvLayouts;
		};

		cImpl(cVulkanTexture* apOwner, cLowLevelGraphicsVulkan* apGraphics,
			eTextureType aType, eTextureUsage aUsage, const tString& asName)
			: mpOwner(apOwner), mpGraphics(apGraphics), mType(aType), mUsage(aUsage),
			  msName(asName), mPixelFormat(ePixelFormat_Unknown),
			  mAspectMask(VK_IMAGE_ASPECT_COLOR_BIT), mlMipLevels(0), mlArrayLayers(0),
			  mSampler(VK_NULL_HANDLE), mfTimeCount(0.0f), mfTimeDirection(1.0f),
			  mbContainsData(false), mbWarnedLegacyHandle(false)
		{
			mExtent.width = mExtent.height = mExtent.depth = 0;
		}

		VkDevice Device() const
		{
			return mpGraphics ? mpGraphics->GetVulkanDevice() : VK_NULL_HANDLE;
		}

		VkPhysicalDevice PhysicalDevice() const
		{
			return mpGraphics ? mpGraphics->GetVulkanPhysicalDevice() : VK_NULL_HANDLE;
		}

		unsigned int CurrentIndex() const
		{
			if (mvImages.empty()) return 0;
			int index = static_cast<int>(std::floor(mfTimeCount));
			const int count = static_cast<int>(mvImages.size());
			if (index < 0) index = 0;
			if (index >= count) index = count - 1;
			return static_cast<unsigned int>(index);
		}

		cImageResource* CurrentImage()
		{
			return mvImages.empty() ? NULL : &mvImages[CurrentIndex()];
		}

		const cImageResource* CurrentImage() const
		{
			return mvImages.empty() ? NULL : &mvImages[CurrentIndex()];
		}

		void DestroyImage(cImageResource& aImage)
		{
			const VkDevice device = Device();
			if (device != VK_NULL_HANDLE)
			{
				for (size_t i = 0; i < aImage.mvAttachmentViews.size(); ++i)
				{
					if (aImage.mvAttachmentViews[i].mView != VK_NULL_HANDLE)
						vkDestroyImageView(device, aImage.mvAttachmentViews[i].mView, NULL);
				}
				if (aImage.mMainView != VK_NULL_HANDLE)
					vkDestroyImageView(device, aImage.mMainView, NULL);
				if (aImage.mImage != VK_NULL_HANDLE)
					vkDestroyImage(device, aImage.mImage, NULL);
				if (aImage.mMemory != VK_NULL_HANDLE)
					vkFreeMemory(device, aImage.mMemory, NULL);
			}
			aImage.mImage = VK_NULL_HANDLE;
			aImage.mMemory = VK_NULL_HANDLE;
			aImage.mMainView = VK_NULL_HANDLE;
			aImage.mvAttachmentViews.clear();
			aImage.mvLayouts.clear();
		}

		void DestroyAll(bool abWait)
		{
			if (abWait && mpGraphics != NULL && Device() != VK_NULL_HANDLE &&
				(!mvImages.empty() || mSampler != VK_NULL_HANDLE))
				mpGraphics->WaitDeviceIdle();

			for (size_t i = 0; i < mvImages.size(); ++i) DestroyImage(mvImages[i]);
			mvImages.clear();
			if (mSampler != VK_NULL_HANDLE && Device() != VK_NULL_HANDLE)
				vkDestroySampler(Device(), mSampler, NULL);
			mSampler = VK_NULL_HANDLE;
			mlMipLevels = 0;
			mlArrayLayers = 0;
			mExtent.width = mExtent.height = mExtent.depth = 0;
			mPixelFormat = ePixelFormat_Unknown;
			mMapping = cFormatMapping();
			mAspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
			mbContainsData = false;
			mfTimeCount = 0.0f;
			mfTimeDirection = 1.0f;
			mpOwner->mvSize = 0;
			mpOwner->mPixelFormat = ePixelFormat_Unknown;
			mpOwner->mbIsCompressed = false;
			mpOwner->mlMemorySize = 0;
		}

		bool PrepareFormat(ePixelFormat aPixelFormat)
		{
			if (!MapPixelFormat(aPixelFormat, mMapping)) return false;

			if (mMapping.mbSourceCompressed)
			{
				VkPhysicalDeviceFeatures features;
				vkGetPhysicalDeviceFeatures(PhysicalDevice(), &features);
				VkFormatProperties properties;
				vkGetPhysicalDeviceFormatProperties(PhysicalDevice(), mMapping.mFormat, &properties);
				const VkFormatFeatureFlags required = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
					VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
				if (features.textureCompressionBC != VK_TRUE ||
					(properties.optimalTilingFeatures & required) != required)
				{
					mMapping.mFormat = VK_FORMAT_R8G8B8A8_UNORM;
					mMapping.mlStorageBytes = 4;
					mMapping.mbStorageCompressed = false;
					mMapping.mComponents = IdentityComponents();
					if (aPixelFormat == ePixelFormat_DXT1)
						mMapping.mConversion = eUploadConversion_DXT1ToRGBA8;
					else if (aPixelFormat == ePixelFormat_DXT3)
						mMapping.mConversion = eUploadConversion_DXT3ToRGBA8;
					else
						mMapping.mConversion = eUploadConversion_DXT5ToRGBA8;
					Log("[Vulkan] Texture '%s' will decode BC data to RGBA8 because this GPU "
						"does not support the source compression format.\n", msName.c_str());
				}
			}

			// D24 is optional. Falling back to D32 is safe for attachment-only
			// HPL depth textures, but three-byte CPU uploads stay explicitly rejected.
			if (aPixelFormat == ePixelFormat_Depth24)
			{
				VkFormatProperties properties;
				vkGetPhysicalDeviceFormatProperties(PhysicalDevice(), mMapping.mFormat, &properties);
				if ((properties.optimalTilingFeatures &
					VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) == 0)
					mMapping.mFormat = VK_FORMAT_D32_SFLOAT;
			}

			mPixelFormat = aPixelFormat;
			mAspectMask = mMapping.mbDepth ? VK_IMAGE_ASPECT_DEPTH_BIT
				: VK_IMAGE_ASPECT_COLOR_BIT;
			return true;
		}

		VkImageType ImageType() const
		{
			if (mType == eTextureType_1D) return VK_IMAGE_TYPE_1D;
			if (mType == eTextureType_3D) return VK_IMAGE_TYPE_3D;
			return VK_IMAGE_TYPE_2D;
		}

		VkImageViewType MainViewType() const
		{
			if (mType == eTextureType_1D) return VK_IMAGE_VIEW_TYPE_1D;
			if (mType == eTextureType_3D) return VK_IMAGE_VIEW_TYPE_3D;
			if (mType == eTextureType_CubeMap) return VK_IMAGE_VIEW_TYPE_CUBE;
			return VK_IMAGE_VIEW_TYPE_2D;
		}

		VkImageUsageFlags ImageUsage() const
		{
			VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT |
				VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
			if (mUsage == eTextureUsage_RenderTarget)
			{
				usage |= mMapping.mbDepth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT
					: VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
			}
			return usage;
		}

		bool ValidateImageSupport(const VkExtent3D& aExtent, unsigned int alMipLevels,
			unsigned int alArrayLayers) const
		{
			if (mUsage == eTextureUsage_RenderTarget && mMapping.mbStorageCompressed)
			{
				Error("[Vulkan] Compressed texture '%s' cannot be a render target.\n", msName.c_str());
				return false;
			}

			VkImageCreateFlags flags = mType == eTextureType_CubeMap
				? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
			VkImageFormatProperties properties;
			VkResult result = vkGetPhysicalDeviceImageFormatProperties(PhysicalDevice(),
				mMapping.mFormat, ImageType(), VK_IMAGE_TILING_OPTIMAL,
				ImageUsage(), flags, &properties);
			if (result != VK_SUCCESS)
			{
				Error("[Vulkan] Format %d cannot create texture '%s' with image type %d and usage 0x%x (%d).\n",
					(int)mMapping.mFormat, msName.c_str(), (int)ImageType(),
					(unsigned int)ImageUsage(), (int)result);
				return false;
			}
			if (aExtent.width > properties.maxExtent.width ||
				aExtent.height > properties.maxExtent.height ||
				aExtent.depth > properties.maxExtent.depth ||
				alMipLevels > properties.maxMipLevels ||
				alArrayLayers > properties.maxArrayLayers)
			{
				Error("[Vulkan] Texture '%s' dimensions/mips/layers exceed format limits.\n",
					msName.c_str());
				return false;
			}
			return true;
		}

		bool CanGenerateMipmaps(VkFilter& aFilter) const
		{
			if (mMapping.mbStorageCompressed || mMapping.mbDepth) return false;
			VkFormatProperties properties;
			vkGetPhysicalDeviceFormatProperties(PhysicalDevice(), mMapping.mFormat, &properties);
			const VkFormatFeatureFlags required = VK_FORMAT_FEATURE_BLIT_SRC_BIT |
				VK_FORMAT_FEATURE_BLIT_DST_BIT;
			if ((properties.optimalTilingFeatures & required) != required) return false;
			if ((properties.optimalTilingFeatures &
				VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) != 0)
				aFilter = VK_FILTER_LINEAR;
			else
				aFilter = VK_FILTER_NEAREST;
			return true;
		}

		bool CreateImage(cImageResource& aImage, const VkExtent3D& aExtent,
			unsigned int alMipLevels, unsigned int alArrayLayers)
		{
			if (!ValidateImageSupport(aExtent, alMipLevels, alArrayLayers)) return false;

			VkImageCreateInfo imageInfo;
			std::memset(&imageInfo, 0, sizeof(imageInfo));
			imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
			imageInfo.flags = mType == eTextureType_CubeMap
				? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
			imageInfo.imageType = ImageType();
			imageInfo.format = mMapping.mFormat;
			imageInfo.extent = aExtent;
			imageInfo.mipLevels = alMipLevels;
			imageInfo.arrayLayers = alArrayLayers;
			imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
			imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
			imageInfo.usage = ImageUsage();
			imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
			imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

			VkResult result = vkCreateImage(Device(), &imageInfo, NULL, &aImage.mImage);
			if (result != VK_SUCCESS)
			{
				Error("[Vulkan] vkCreateImage failed for texture '%s' (%d).\n",
					msName.c_str(), (int)result);
				return false;
			}

			VkMemoryRequirements requirements;
			vkGetImageMemoryRequirements(Device(), aImage.mImage, &requirements);
			const unsigned int memoryType = mpGraphics->FindMemoryType(
				requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
			if (memoryType == std::numeric_limits<unsigned int>::max())
			{
				Error("[Vulkan] No device-local memory type for texture '%s'.\n", msName.c_str());
				DestroyImage(aImage);
				return false;
			}

			VkMemoryAllocateInfo allocationInfo;
			std::memset(&allocationInfo, 0, sizeof(allocationInfo));
			allocationInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
			allocationInfo.allocationSize = requirements.size;
			allocationInfo.memoryTypeIndex = memoryType;
			result = vkAllocateMemory(Device(), &allocationInfo, NULL, &aImage.mMemory);
			if (result != VK_SUCCESS)
			{
				Error("[Vulkan] Device-memory allocation failed for texture '%s' (%d).\n",
					msName.c_str(), (int)result);
				DestroyImage(aImage);
				return false;
			}
			result = vkBindImageMemory(Device(), aImage.mImage, aImage.mMemory, 0);
			if (result != VK_SUCCESS)
			{
				Error("[Vulkan] vkBindImageMemory failed for texture '%s' (%d).\n",
					msName.c_str(), (int)result);
				DestroyImage(aImage);
				return false;
			}

			aImage.mvLayouts.assign(static_cast<size_t>(alMipLevels) * alArrayLayers,
				VK_IMAGE_LAYOUT_UNDEFINED);
			return CreateMainView(aImage, alMipLevels, alArrayLayers);
		}

		bool CreateMainView(cImageResource& aImage, unsigned int alMipLevels,
			unsigned int alArrayLayers)
		{
			VkImageViewCreateInfo viewInfo;
			std::memset(&viewInfo, 0, sizeof(viewInfo));
			viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
			viewInfo.image = aImage.mImage;
			viewInfo.viewType = MainViewType();
			viewInfo.format = mMapping.mFormat;
			viewInfo.components = mMapping.mComponents;
			viewInfo.subresourceRange.aspectMask = mAspectMask;
			viewInfo.subresourceRange.levelCount = alMipLevels;
			viewInfo.subresourceRange.layerCount = alArrayLayers;
			VkResult result = vkCreateImageView(Device(), &viewInfo, NULL, &aImage.mMainView);
			if (result != VK_SUCCESS)
			{
				Error("[Vulkan] Sampled image view creation failed for texture '%s' (%d).\n",
					msName.c_str(), (int)result);
				DestroyImage(aImage);
				return false;
			}
			return true;
		}

		bool CreateStagingBuffer(VkDeviceSize alSize, VkBuffer& aBuffer,
			VkDeviceMemory& aMemory, bool& abCoherent)
		{
			aBuffer = VK_NULL_HANDLE;
			aMemory = VK_NULL_HANDLE;
			abCoherent = true;

			VkBufferCreateInfo bufferInfo;
			std::memset(&bufferInfo, 0, sizeof(bufferInfo));
			bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
			bufferInfo.size = alSize;
			bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
			bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
			VkResult result = vkCreateBuffer(Device(), &bufferInfo, NULL, &aBuffer);
			if (result != VK_SUCCESS)
			{
				Error("[Vulkan] Could not create %llu-byte texture staging buffer (%d).\n",
					static_cast<unsigned long long>(alSize), (int)result);
				return false;
			}

			VkMemoryRequirements requirements;
			vkGetBufferMemoryRequirements(Device(), aBuffer, &requirements);
			const unsigned int memoryType = FindHostVisibleMemoryType(PhysicalDevice(),
				requirements.memoryTypeBits, abCoherent);
			if (memoryType == std::numeric_limits<unsigned int>::max())
			{
				Error("[Vulkan] No host-visible memory type for texture staging.\n");
				vkDestroyBuffer(Device(), aBuffer, NULL);
				aBuffer = VK_NULL_HANDLE;
				return false;
			}

			VkMemoryAllocateInfo allocationInfo;
			std::memset(&allocationInfo, 0, sizeof(allocationInfo));
			allocationInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
			allocationInfo.allocationSize = requirements.size;
			allocationInfo.memoryTypeIndex = memoryType;
			result = vkAllocateMemory(Device(), &allocationInfo, NULL, &aMemory);
			if (result != VK_SUCCESS)
			{
				Error("[Vulkan] Texture staging-memory allocation failed (%d).\n", (int)result);
				vkDestroyBuffer(Device(), aBuffer, NULL);
				aBuffer = VK_NULL_HANDLE;
				return false;
			}
			result = vkBindBufferMemory(Device(), aBuffer, aMemory, 0);
			if (result != VK_SUCCESS)
			{
				Error("[Vulkan] Texture staging-memory bind failed (%d).\n", (int)result);
				vkFreeMemory(Device(), aMemory, NULL);
				vkDestroyBuffer(Device(), aBuffer, NULL);
				aMemory = VK_NULL_HANDLE;
				aBuffer = VK_NULL_HANDLE;
				return false;
			}
			return true;
		}

		bool Transition(cImageResource& aImage, VkCommandBuffer aCommandBuffer,
			VkImageLayout aNewLayout, VkPipelineStageFlags aSourceStage,
			VkPipelineStageFlags aDestinationStage, VkAccessFlags aSourceAccess,
			VkAccessFlags aDestinationAccess, unsigned int alBaseMipLevel,
			unsigned int alMipLevelCount, unsigned int alBaseLayer,
			unsigned int alLayerCount)
		{
			if (aCommandBuffer == VK_NULL_HANDLE || aImage.mImage == VK_NULL_HANDLE)
				return false;
			if (alBaseMipLevel >= mlMipLevels || alBaseLayer >= mlArrayLayers) return false;
			if (alMipLevelCount == VK_REMAINING_MIP_LEVELS)
				alMipLevelCount = mlMipLevels - alBaseMipLevel;
			if (alLayerCount == VK_REMAINING_ARRAY_LAYERS)
				alLayerCount = mlArrayLayers - alBaseLayer;
			if (alMipLevelCount == 0 || alLayerCount == 0 ||
				alBaseMipLevel + alMipLevelCount > mlMipLevels ||
				alBaseLayer + alLayerCount > mlArrayLayers)
				return false;

			std::vector<VkImageMemoryBarrier> barriers;
			barriers.reserve(static_cast<size_t>(alMipLevelCount) * alLayerCount);
			for (unsigned int mip = alBaseMipLevel;
				mip < alBaseMipLevel + alMipLevelCount; ++mip)
			{
				for (unsigned int layer = alBaseLayer;
					layer < alBaseLayer + alLayerCount; ++layer)
				{
					const size_t index = static_cast<size_t>(mip) * mlArrayLayers + layer;
					// A same-layout barrier can be the memory dependency between
					// consecutive attachment, transfer, or cross-submission uses.
					VkImageMemoryBarrier barrier;
					std::memset(&barrier, 0, sizeof(barrier));
					barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
					barrier.srcAccessMask = aSourceAccess;
					barrier.dstAccessMask = aDestinationAccess;
					barrier.oldLayout = aImage.mvLayouts[index];
					barrier.newLayout = aNewLayout;
					barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
					barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
					barrier.image = aImage.mImage;
					barrier.subresourceRange.aspectMask = mAspectMask;
					barrier.subresourceRange.baseMipLevel = mip;
					barrier.subresourceRange.levelCount = 1;
					barrier.subresourceRange.baseArrayLayer = layer;
					barrier.subresourceRange.layerCount = 1;
					barriers.push_back(barrier);
					aImage.mvLayouts[index] = aNewLayout;
				}
			}

			if (!barriers.empty())
				vkCmdPipelineBarrier(aCommandBuffer, aSourceStage, aDestinationStage,
					0, 0, NULL, 0, NULL, static_cast<unsigned int>(barriers.size()),
					&barriers[0]);
			return true;
		}

		VkImageLayout CommonLayout(const cImageResource& aImage) const
		{
			if (aImage.mvLayouts.empty()) return VK_IMAGE_LAYOUT_UNDEFINED;
			const VkImageLayout first = aImage.mvLayouts[0];
			for (size_t i = 1; i < aImage.mvLayouts.size(); ++i)
			{
				if (aImage.mvLayouts[i] != first) return VK_IMAGE_LAYOUT_GENERAL;
			}
			return first;
		}

		bool RecordGenerateMipmaps(cImageResource& aImage,
			VkCommandBuffer aCommandBuffer, VkFilter aFilter,
			VkImageLayout aFinalLayout)
		{
			for (unsigned int layer = 0; layer < mlArrayLayers; ++layer)
			{
				for (unsigned int mip = 1; mip < mlMipLevels; ++mip)
				{
					if (!Transition(aImage, aCommandBuffer,
						VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
						VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
						VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
						mip - 1, 1, layer, 1)) return false;

					VkImageBlit blit;
					std::memset(&blit, 0, sizeof(blit));
					blit.srcSubresource.aspectMask = mAspectMask;
					blit.srcSubresource.mipLevel = mip - 1;
					blit.srcSubresource.baseArrayLayer = layer;
					blit.srcSubresource.layerCount = 1;
					blit.srcOffsets[1].x = static_cast<int>(MipDimension(mExtent.width, mip - 1));
					blit.srcOffsets[1].y = static_cast<int>(MipDimension(mExtent.height, mip - 1));
					blit.srcOffsets[1].z = static_cast<int>(MipDimension(mExtent.depth, mip - 1));
					blit.dstSubresource.aspectMask = mAspectMask;
					blit.dstSubresource.mipLevel = mip;
					blit.dstSubresource.baseArrayLayer = layer;
					blit.dstSubresource.layerCount = 1;
					blit.dstOffsets[1].x = static_cast<int>(MipDimension(mExtent.width, mip));
					blit.dstOffsets[1].y = static_cast<int>(MipDimension(mExtent.height, mip));
					blit.dstOffsets[1].z = static_cast<int>(MipDimension(mExtent.depth, mip));
					vkCmdBlitImage(aCommandBuffer, aImage.mImage,
						VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, aImage.mImage,
						VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, aFilter);
				}
			}

			VkPipelineStageFlags destinationStage;
			VkAccessFlags destinationAccess;
			DestinationMasksForLayout(aFinalLayout, destinationStage, destinationAccess);
			return Transition(aImage, aCommandBuffer, aFinalLayout,
				VK_PIPELINE_STAGE_TRANSFER_BIT, destinationStage,
				VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
				destinationAccess, 0, mlMipLevels, 0, mlArrayLayers);
		}

		bool UploadSlices(cImageResource& aImage,
			const std::vector<cUploadSlice>& avSlices, bool abGenerateMipmaps,
			VkFilter aMipmapFilter, VkImageLayout aFinalLayout)
		{
			if (avSlices.empty()) return TransitionWithoutUpload(aImage, aFinalLayout);

			std::vector<unsigned char> stagingData;
			std::vector<VkBufferImageCopy> regions;
			regions.reserve(avSlices.size());
			for (size_t i = 0; i < avSlices.size(); ++i)
			{
				const VkDeviceSize alignedOffset = AlignUp(stagingData.size(),
					mMapping.mbStorageCompressed ? mMapping.mlBlockBytes : 4);
				if (alignedOffset > stagingData.size())
					stagingData.resize(static_cast<size_t>(alignedOffset), 0);

				VkBufferImageCopy region;
				std::memset(&region, 0, sizeof(region));
				region.bufferOffset = alignedOffset;
				region.imageSubresource.aspectMask = mAspectMask;
				region.imageSubresource.mipLevel = avSlices[i].mlMipLevel;
				region.imageSubresource.baseArrayLayer = avSlices[i].mlArrayLayer;
				region.imageSubresource.layerCount = 1;
				region.imageExtent.width = avSlices[i].mlWidth;
				region.imageExtent.height = avSlices[i].mlHeight;
				region.imageExtent.depth = avSlices[i].mlDepth;

				if (!AppendConvertedData(mMapping, avSlices[i].mpData,
					avSlices[i].mlDataSize, avSlices[i].mlWidth,
					avSlices[i].mlHeight, avSlices[i].mlDepth, stagingData))
					return false;
				regions.push_back(region);
			}

			VkBuffer stagingBuffer = VK_NULL_HANDLE;
			VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
			bool coherent = true;
			if (!CreateStagingBuffer(static_cast<VkDeviceSize>(stagingData.size()),
				stagingBuffer, stagingMemory, coherent)) return false;

			void* mapped = NULL;
			VkResult result = vkMapMemory(Device(), stagingMemory, 0,
				VK_WHOLE_SIZE, 0, &mapped);
			if (result != VK_SUCCESS)
			{
				Error("[Vulkan] Mapping texture staging memory failed (%d).\n", (int)result);
				vkDestroyBuffer(Device(), stagingBuffer, NULL);
				vkFreeMemory(Device(), stagingMemory, NULL);
				return false;
			}
			std::memcpy(mapped, &stagingData[0], stagingData.size());
			if (!coherent)
			{
				VkMappedMemoryRange range;
				std::memset(&range, 0, sizeof(range));
				range.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
				range.memory = stagingMemory;
				range.offset = 0;
				range.size = VK_WHOLE_SIZE;
				result = vkFlushMappedMemoryRanges(Device(), 1, &range);
			}
			vkUnmapMemory(Device(), stagingMemory);
			if (result != VK_SUCCESS)
			{
				Error("[Vulkan] Flushing texture staging memory failed (%d).\n", (int)result);
				vkDestroyBuffer(Device(), stagingBuffer, NULL);
				vkFreeMemory(Device(), stagingMemory, NULL);
				return false;
			}

			const bool submitted = mpGraphics->ImmediateSubmit(
				[this, &aImage, stagingBuffer, &regions, abGenerateMipmaps,
				 aMipmapFilter, aFinalLayout](VkCommandBuffer commandBuffer) {
					Transition(aImage, commandBuffer, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
						VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
						0, VK_ACCESS_TRANSFER_WRITE_BIT, 0, mlMipLevels, 0, mlArrayLayers);
					vkCmdCopyBufferToImage(commandBuffer, stagingBuffer, aImage.mImage,
						VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
						static_cast<unsigned int>(regions.size()), &regions[0]);
					if (abGenerateMipmaps)
						RecordGenerateMipmaps(aImage, commandBuffer, aMipmapFilter, aFinalLayout);
					else
					{
						VkPipelineStageFlags destinationStage;
						VkAccessFlags destinationAccess;
						DestinationMasksForLayout(aFinalLayout, destinationStage, destinationAccess);
						Transition(aImage, commandBuffer, aFinalLayout,
							VK_PIPELINE_STAGE_TRANSFER_BIT, destinationStage,
							VK_ACCESS_TRANSFER_WRITE_BIT, destinationAccess,
							0, mlMipLevels, 0, mlArrayLayers);
					}
				});

			vkDestroyBuffer(Device(), stagingBuffer, NULL);
			vkFreeMemory(Device(), stagingMemory, NULL);
			if (!submitted)
			{
				std::fill(aImage.mvLayouts.begin(), aImage.mvLayouts.end(),
					VK_IMAGE_LAYOUT_UNDEFINED);
				Error("[Vulkan] Texture upload submission failed for '%s'.\n", msName.c_str());
				return false;
			}
			return true;
		}

		bool TransitionWithoutUpload(cImageResource& aImage, VkImageLayout aFinalLayout)
		{
			VkPipelineStageFlags destinationStage;
			VkAccessFlags destinationAccess;
			DestinationMasksForLayout(aFinalLayout, destinationStage, destinationAccess);
			const bool submitted = mpGraphics->ImmediateSubmit(
				[this, &aImage, aFinalLayout, destinationStage,
				 destinationAccess](VkCommandBuffer commandBuffer) {
					Transition(aImage, commandBuffer, aFinalLayout,
						VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, destinationStage,
						0, destinationAccess, 0, mlMipLevels, 0, mlArrayLayers);
				});
			if (!submitted)
			{
				std::fill(aImage.mvLayouts.begin(), aImage.mvLayouts.end(),
					VK_IMAGE_LAYOUT_UNDEFINED);
				Error("[Vulkan] Initial layout submission failed for texture '%s'.\n",
					msName.c_str());
			}
			return submitted;
		}

		bool RebuildSampler()
		{
			if (mvImages.empty()) return true;

			VkPhysicalDeviceProperties properties;
			vkGetPhysicalDeviceProperties(PhysicalDevice(), &properties);
			VkPhysicalDeviceFeatures features;
			vkGetPhysicalDeviceFeatures(PhysicalDevice(), &features);
			const bool rectangle = mType == eTextureType_Rect;
			const bool nearest = mpOwner->mFilter == eTextureFilter_Nearest;
			const bool trilinear = mpOwner->mFilter == eTextureFilter_Trilinear;

			VkSamplerCreateInfo samplerInfo;
			std::memset(&samplerInfo, 0, sizeof(samplerInfo));
			samplerInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
			samplerInfo.magFilter = nearest ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
			samplerInfo.minFilter = nearest ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
			samplerInfo.mipmapMode = trilinear ? VK_SAMPLER_MIPMAP_MODE_LINEAR
				: VK_SAMPLER_MIPMAP_MODE_NEAREST;
			samplerInfo.addressModeU = rectangle ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE
				: ToAddressMode(mpOwner->mWrapS);
			samplerInfo.addressModeV = rectangle ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE
				: ToAddressMode(mpOwner->mWrapT);
			samplerInfo.addressModeW = rectangle ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE
				: ToAddressMode(mpOwner->mWrapR);
			samplerInfo.mipLodBias = 0.0f;
			samplerInfo.anisotropyEnable = features.samplerAnisotropy == VK_TRUE &&
				!rectangle && mpOwner->mfAnisotropyDegree > 1.0f
				? VK_TRUE : VK_FALSE;
			samplerInfo.maxAnisotropy = samplerInfo.anisotropyEnable == VK_TRUE
				? std::max(1.0f, std::min(mpOwner->mfAnisotropyDegree,
					properties.limits.maxSamplerAnisotropy)) : 1.0f;
			samplerInfo.compareEnable = !rectangle &&
				mpOwner->mCompareMode == eTextureCompareMode_RToTexture ? VK_TRUE : VK_FALSE;
			samplerInfo.compareOp = mpOwner->mCompareFunc == eTextureCompareFunc_GreaterOrEqual
				? VK_COMPARE_OP_GREATER_OR_EQUAL : VK_COMPARE_OP_LESS_OR_EQUAL;
			samplerInfo.minLod = 0.0f;
			samplerInfo.maxLod = rectangle ? 0.0f : static_cast<float>(mlMipLevels - 1);
			samplerInfo.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
			// The shader translator turns legacy sampler2DRect pixel coordinates
			// into normalized sampler2D coordinates. Keep the Vulkan sampler
			// normalized too; unnormalized samplers forbid the implicit-LOD texture
			// operations used throughout HPL's shipped shaders.
			samplerInfo.unnormalizedCoordinates = VK_FALSE;

			if (rectangle) samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;

			VkSampler newSampler = VK_NULL_HANDLE;
			VkResult result = vkCreateSampler(Device(), &samplerInfo, NULL, &newSampler);
			if (result != VK_SUCCESS)
			{
				Error("[Vulkan] Sampler creation failed for texture '%s' (%d).\n",
					msName.c_str(), (int)result);
				return false;
			}
			if (mSampler != VK_NULL_HANDLE)
			{
				mpGraphics->WaitDeviceIdle();
				vkDestroySampler(Device(), mSampler, NULL);
			}
			mSampler = newSampler;
			return true;
		}

		VkImageView AttachmentView(cImageResource& aImage, unsigned int alMipLevel,
			unsigned int alBaseLayer, unsigned int alLayerCount)
		{
			if (alMipLevel >= mlMipLevels || alLayerCount == 0 ||
				alBaseLayer >= mlArrayLayers || alBaseLayer + alLayerCount > mlArrayLayers)
			{
				Error("[Vulkan] Invalid attachment view range mip=%u, layers=%u+%u for texture '%s'.\n",
					alMipLevel, alBaseLayer, alLayerCount, msName.c_str());
				return VK_NULL_HANDLE;
			}
			if (mType == eTextureType_3D)
			{
				Error("[Vulkan] A 3D texture Z slice requires VK_EXT_image_2d_view_of_3d to be used as a 2D framebuffer view for '%s'.\n",
					msName.c_str());
				return VK_NULL_HANDLE;
			}
			for (size_t i = 0; i < aImage.mvAttachmentViews.size(); ++i)
			{
				const cAttachmentView& view = aImage.mvAttachmentViews[i];
				if (view.mlMipLevel == alMipLevel && view.mlBaseLayer == alBaseLayer &&
					view.mlLayerCount == alLayerCount) return view.mView;
			}

			VkImageViewCreateInfo viewInfo;
			std::memset(&viewInfo, 0, sizeof(viewInfo));
			viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
			viewInfo.image = aImage.mImage;
			if (mType == eTextureType_1D)
				viewInfo.viewType = alLayerCount > 1 ? VK_IMAGE_VIEW_TYPE_1D_ARRAY
					: VK_IMAGE_VIEW_TYPE_1D;
			else
				viewInfo.viewType = alLayerCount > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY
					: VK_IMAGE_VIEW_TYPE_2D;
			viewInfo.format = mMapping.mFormat;
			viewInfo.components = IdentityComponents();
			viewInfo.subresourceRange.aspectMask = mAspectMask;
			viewInfo.subresourceRange.baseMipLevel = alMipLevel;
			viewInfo.subresourceRange.levelCount = 1;
			viewInfo.subresourceRange.baseArrayLayer = alBaseLayer;
			viewInfo.subresourceRange.layerCount = alLayerCount;

			cAttachmentView attachment;
			attachment.mlMipLevel = alMipLevel;
			attachment.mlBaseLayer = alBaseLayer;
			attachment.mlLayerCount = alLayerCount;
			attachment.mView = VK_NULL_HANDLE;
			VkResult result = vkCreateImageView(Device(), &viewInfo, NULL, &attachment.mView);
			if (result != VK_SUCCESS)
			{
				Error("[Vulkan] Attachment image view creation failed for texture '%s' (%d).\n",
					msName.c_str(), (int)result);
				return VK_NULL_HANDLE;
			}
			aImage.mvAttachmentViews.push_back(attachment);
			return attachment.mView;
		}

		bool BuildBitmapImage(cImageResource& aImage,
			const std::vector<cBitmap*>& avSources,
			const std::vector<unsigned int>& avImageIndices,
			unsigned int alSourceStartMip, unsigned int alProvidedMipLevels,
			bool abGenerateMipmaps, VkFilter aMipmapFilter)
		{
			if (avSources.size() != mlArrayLayers ||
				avImageIndices.size() != mlArrayLayers) return false;
			if (!CreateImage(aImage, mExtent, mlMipLevels, mlArrayLayers)) return false;

			std::vector<cUploadSlice> slices;
			slices.reserve(static_cast<size_t>(mlArrayLayers) * alProvidedMipLevels);
			for (unsigned int layer = 0; layer < mlArrayLayers; ++layer)
			{
				cBitmap* bitmap = avSources[layer];
				for (unsigned int mip = 0; mip < alProvidedMipLevels; ++mip)
				{
					cBitmapData* data = bitmap->GetData(
						static_cast<int>(avImageIndices[layer]),
						static_cast<int>(alSourceStartMip + mip));
					if (data == NULL || data->mpData == NULL || data->mlSize <= 0)
					{
						Error("[Vulkan] Bitmap data is missing for texture '%s', layer %u, mip %u.\n",
							msName.c_str(), layer, alSourceStartMip + mip);
						DestroyImage(aImage);
						return false;
					}

					cUploadSlice slice;
					slice.mpData = data->mpData;
					slice.mlDataSize = static_cast<VkDeviceSize>(data->mlSize);
					slice.mlMipLevel = mip;
					slice.mlArrayLayer = layer;
					slice.mlWidth = MipDimension(mExtent.width, mip);
					slice.mlHeight = MipDimension(mExtent.height, mip);
					slice.mlDepth = MipDimension(mExtent.depth, mip);
					slices.push_back(slice);
				}
			}

			if (!UploadSlices(aImage, slices, abGenerateMipmaps, aMipmapFilter,
				DefaultFinalLayout(mUsage, mMapping.mbDepth)))
			{
				DestroyImage(aImage);
				return false;
			}
			return true;
		}

		int EstimatedMemorySize() const
		{
			VkDeviceSize total = 0;
			for (unsigned int mip = 0; mip < mlMipLevels; ++mip)
			{
				total += StorageDataSize(mMapping,
					MipDimension(mExtent.width, mip),
					MipDimension(mExtent.height, mip),
					MipDimension(mExtent.depth, mip)) * mlArrayLayers;
			}
			total *= mvImages.empty() ? 1 : mvImages.size();
			return total > static_cast<VkDeviceSize>(std::numeric_limits<int>::max())
				? std::numeric_limits<int>::max() : static_cast<int>(total);
		}

		cVulkanTexture* mpOwner;
		cLowLevelGraphicsVulkan* mpGraphics;
		eTextureType mType;
		eTextureUsage mUsage;
		tString msName;
		ePixelFormat mPixelFormat;
		cFormatMapping mMapping;
		VkImageAspectFlags mAspectMask;
		VkExtent3D mExtent;
		unsigned int mlMipLevels;
		unsigned int mlArrayLayers;
		std::vector<cImageResource> mvImages;
		VkSampler mSampler;
		float mfTimeCount;
		float mfTimeDirection;
		bool mbContainsData;
		bool mbWarnedLegacyHandle;
	};

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTION AND IMAGE CREATION
	//////////////////////////////////////////////////////////////////////////

	cVulkanTexture::cVulkanTexture(const tString& asName, eTextureType aType,
		eTextureUsage aUsage, cLowLevelGraphicsVulkan* apLowLevelGraphics)
		: iTexture(asName, _W(""), aType, aUsage, apLowLevelGraphics),
		  mpImpl(hplNew(cImpl, (this, apLowLevelGraphics, aType, aUsage, asName)))
	{
	}

	cVulkanTexture::~cVulkanTexture()
	{
		if (mpImpl != NULL)
		{
			mpImpl->DestroyAll(true);
			hplDelete(mpImpl)
			mpImpl = NULL;
		}
	}

	bool cVulkanTexture::CreateFromRawData(const cVector3l& avSize,
		ePixelFormat aPixelFormat, unsigned char* apData)
	{
		if (mpImpl->Device() == VK_NULL_HANDLE || mpImpl->PhysicalDevice() == VK_NULL_HANDLE)
		{
			Error("[Vulkan] Cannot create texture '%s' without a Vulkan device.\n", msName.c_str());
			return false;
		}

		mpImpl->DestroyAll(true);
		if (!mpImpl->PrepareFormat(aPixelFormat)) return false;

		mpImpl->mExtent.width = static_cast<unsigned int>(std::max(1, avSize.x));
		mpImpl->mExtent.height = static_cast<unsigned int>(std::max(1, avSize.y));
		mpImpl->mExtent.depth = static_cast<unsigned int>(std::max(1, avSize.z));
		if (mType == eTextureType_1D)
		{
			mpImpl->mExtent.height = 1;
			mpImpl->mExtent.depth = 1;
		}
		else if (mType != eTextureType_3D)
		{
			mpImpl->mExtent.depth = 1;
		}

		mpImpl->mlArrayLayers = mType == eTextureType_CubeMap ? 6u : 1u;
		if (mType == eTextureType_CubeMap && apData != NULL)
		{
			Error("[Vulkan] Raw cubemap creation for '%s' is ambiguous; use CreateCubeFromBitmapVec or a six-image bitmap.\n",
				msName.c_str());
			mpImpl->DestroyAll(false);
			return false;
		}

		mpImpl->mlMipLevels = mbUseMipMaps && mType != eTextureType_Rect
			? FullMipLevelCount(mpImpl->mExtent.width, mpImpl->mExtent.height,
				mpImpl->mExtent.depth) : 1;
		bool generateMipmaps = apData != NULL && mpImpl->mlMipLevels > 1;
		VkFilter mipmapFilter = VK_FILTER_LINEAR;
		if (generateMipmaps && !mpImpl->CanGenerateMipmaps(mipmapFilter))
		{
			Warning("[Vulkan] Texture '%s' format %d cannot generate mipmaps; using only the base level.\n",
				msName.c_str(), (int)mpImpl->mMapping.mFormat);
			mpImpl->mlMipLevels = 1;
			mbUseMipMaps = false;
			generateMipmaps = false;
		}

		cImpl::cImageResource image;
		if (!mpImpl->CreateImage(image, mpImpl->mExtent, mpImpl->mlMipLevels,
			mpImpl->mlArrayLayers))
		{
			mpImpl->DestroyAll(false);
			return false;
		}

		std::vector<cUploadSlice> slices;
		if (apData != NULL)
		{
			cUploadSlice slice;
			slice.mpData = apData;
			slice.mlDataSize = SourceDataSize(mpImpl->mMapping,
				mpImpl->mExtent.width, mpImpl->mExtent.height, mpImpl->mExtent.depth);
			slice.mlMipLevel = 0;
			slice.mlArrayLayer = 0;
			slice.mlWidth = mpImpl->mExtent.width;
			slice.mlHeight = mpImpl->mExtent.height;
			slice.mlDepth = mpImpl->mExtent.depth;
			slices.push_back(slice);
		}

		if (!mpImpl->UploadSlices(image, slices, generateMipmaps, mipmapFilter,
			DefaultFinalLayout(mUsage, mpImpl->mMapping.mbDepth)))
		{
			mpImpl->DestroyImage(image);
			mpImpl->DestroyAll(false);
			return false;
		}
		mpImpl->mvImages.push_back(image);
		if (!mpImpl->RebuildSampler())
		{
			mpImpl->DestroyAll(false);
			return false;
		}

		mvSize.x = static_cast<int>(mpImpl->mExtent.width);
		mvSize.y = static_cast<int>(mpImpl->mExtent.height);
		mvSize.z = static_cast<int>(mpImpl->mExtent.depth);
		mPixelFormat = aPixelFormat;
		mbIsCompressed = mpImpl->mMapping.mbStorageCompressed;
		mpImpl->mbContainsData = true;
		mlMemorySize = mpImpl->EstimatedMemorySize();
		Log("[Vulkan] Created texture '%s': %dx%dx%d, format %d -> VkFormat %d, %u mips, %u layers.\n",
			msName.c_str(), mvSize.x, mvSize.y, mvSize.z, (int)mPixelFormat,
			(int)mpImpl->mMapping.mFormat, mpImpl->mlMipLevels, mpImpl->mlArrayLayers);
		return true;
	}

	bool cVulkanTexture::CreateFromBitmap(cBitmap* apBitmap)
	{
		if (apBitmap == NULL)
		{
			Error("[Vulkan] Null bitmap supplied for texture '%s'.\n", msName.c_str());
			return false;
		}
		if (mType == eTextureType_CubeMap && apBitmap->GetNumOfImages() < 6)
		{
			Error("[Vulkan] Cubemap '%s' needs six bitmap images; %d were supplied.\n",
				msName.c_str(), apBitmap->GetNumOfImages());
			return false;
		}

		mpImpl->DestroyAll(true);
		if (!mpImpl->PrepareFormat(apBitmap->GetPixelFormat())) return false;

		unsigned int sourceStartMip = 0;
		const unsigned int bitmapMipLevels = static_cast<unsigned int>(
			std::max(1, apBitmap->GetNumOfMipMaps()));
		if (mlSizeDownScaleLevel > 0)
		{
			if (bitmapMipLevels > 1)
				sourceStartMip = std::min(mlSizeDownScaleLevel, bitmapMipLevels - 1);
			else
				Warning("[Vulkan] Texture downscale level %u for '%s' requires source mipmaps; using its full-size base image.\n",
					mlSizeDownScaleLevel, msName.c_str());
		}

		const cVector3l& bitmapSize = apBitmap->GetSize();
		mpImpl->mExtent.width = MipDimension(static_cast<unsigned int>(std::max(1, bitmapSize.x)),
			sourceStartMip);
		mpImpl->mExtent.height = MipDimension(static_cast<unsigned int>(std::max(1, bitmapSize.y)),
			sourceStartMip);
		mpImpl->mExtent.depth = MipDimension(static_cast<unsigned int>(std::max(1, bitmapSize.z)),
			sourceStartMip);
		if (mType == eTextureType_1D)
		{
			mpImpl->mExtent.height = 1;
			mpImpl->mExtent.depth = 1;
		}
		else if (mType != eTextureType_3D)
			mpImpl->mExtent.depth = 1;

		mpImpl->mlArrayLayers = mType == eTextureType_CubeMap ? 6u : 1u;
		unsigned int providedMipLevels = mbUseMipMaps && mType != eTextureType_Rect
			? bitmapMipLevels - sourceStartMip : 1;
		providedMipLevels = std::min(providedMipLevels,
			FullMipLevelCount(mpImpl->mExtent.width, mpImpl->mExtent.height,
				mpImpl->mExtent.depth));
		bool generateMipmaps = false;
		VkFilter mipmapFilter = VK_FILTER_LINEAR;
		if (mbUseMipMaps && mType != eTextureType_Rect && providedMipLevels == 1)
		{
			generateMipmaps = mpImpl->CanGenerateMipmaps(mipmapFilter);
			if (!generateMipmaps)
			{
				Warning("[Vulkan] Texture '%s' has no usable mip chain and its format cannot be blitted; mipmapping is disabled.\n",
					msName.c_str());
				mbUseMipMaps = false;
			}
		}
		mpImpl->mlMipLevels = generateMipmaps
			? FullMipLevelCount(mpImpl->mExtent.width, mpImpl->mExtent.height,
				mpImpl->mExtent.depth) : providedMipLevels;
		mbUseMipMaps = mpImpl->mlMipLevels > 1;

		std::vector<cBitmap*> sources(mpImpl->mlArrayLayers, apBitmap);
		std::vector<unsigned int> imageIndices(mpImpl->mlArrayLayers, 0);
		for (unsigned int layer = 0; layer < mpImpl->mlArrayLayers; ++layer)
			imageIndices[layer] = layer;

		cImpl::cImageResource image;
		if (!mpImpl->BuildBitmapImage(image, sources, imageIndices,
			sourceStartMip, providedMipLevels, generateMipmaps, mipmapFilter))
		{
			mpImpl->DestroyAll(false);
			return false;
		}
		mpImpl->mvImages.push_back(image);
		if (!mpImpl->RebuildSampler())
		{
			mpImpl->DestroyAll(false);
			return false;
		}

		mvSize.x = static_cast<int>(mpImpl->mExtent.width);
		mvSize.y = static_cast<int>(mpImpl->mExtent.height);
		mvSize.z = static_cast<int>(mpImpl->mExtent.depth);
		mPixelFormat = apBitmap->GetPixelFormat();
		mbIsCompressed = mpImpl->mMapping.mbStorageCompressed;
		mpImpl->mbContainsData = true;
		mlMemorySize = mpImpl->EstimatedMemorySize();
		return true;
	}

	bool cVulkanTexture::CreateCubeFromBitmapVec(std::vector<cBitmap*>* apBitmaps)
	{
		if (mType != eTextureType_CubeMap || apBitmaps == NULL || apBitmaps->size() < 6)
		{
			Error("[Vulkan] CreateCubeFromBitmapVec for '%s' requires a cubemap texture and six bitmaps.\n",
				msName.c_str());
			return false;
		}
		for (unsigned int i = 0; i < 6; ++i)
		{
			if ((*apBitmaps)[i] == NULL)
			{
				Error("[Vulkan] Cubemap '%s' face %u is null.\n", msName.c_str(), i);
				return false;
			}
		}

		cBitmap* first = (*apBitmaps)[0];
		for (unsigned int i = 1; i < 6; ++i)
		{
			cBitmap* face = (*apBitmaps)[i];
			if (face->GetSize() != first->GetSize() ||
				face->GetPixelFormat() != first->GetPixelFormat())
			{
				Error("[Vulkan] Cubemap '%s' faces do not share size and pixel format.\n",
					msName.c_str());
				return false;
			}
		}

		mpImpl->DestroyAll(true);
		if (!mpImpl->PrepareFormat(first->GetPixelFormat())) return false;
		unsigned int sourceMipCount = static_cast<unsigned int>(
			std::max(1, first->GetNumOfMipMaps()));
		for (unsigned int i = 1; i < 6; ++i)
			sourceMipCount = std::min(sourceMipCount,
				static_cast<unsigned int>(std::max(1, (*apBitmaps)[i]->GetNumOfMipMaps())));

		unsigned int sourceStartMip = 0;
		if (mlSizeDownScaleLevel > 0 && sourceMipCount > 1)
			sourceStartMip = std::min(mlSizeDownScaleLevel, sourceMipCount - 1);
		else if (mlSizeDownScaleLevel > 0)
			Warning("[Vulkan] Cubemap downscale for '%s' requires source mipmaps and was ignored.\n",
				msName.c_str());

		mpImpl->mExtent.width = MipDimension(
			static_cast<unsigned int>(std::max(1, first->GetWidth())), sourceStartMip);
		mpImpl->mExtent.height = MipDimension(
			static_cast<unsigned int>(std::max(1, first->GetHeight())), sourceStartMip);
		mpImpl->mExtent.depth = 1;
		if (mpImpl->mExtent.width != mpImpl->mExtent.height)
		{
			Error("[Vulkan] Cubemap '%s' faces must be square, not %ux%u.\n",
				msName.c_str(), mpImpl->mExtent.width, mpImpl->mExtent.height);
			mpImpl->DestroyAll(false);
			return false;
		}
		mpImpl->mlArrayLayers = 6;

		unsigned int providedMipLevels = mbUseMipMaps
			? sourceMipCount - sourceStartMip : 1;
		providedMipLevels = std::min(providedMipLevels,
			FullMipLevelCount(mpImpl->mExtent.width, mpImpl->mExtent.height, 1));
		bool generateMipmaps = false;
		VkFilter mipmapFilter = VK_FILTER_LINEAR;
		if (mbUseMipMaps && providedMipLevels == 1)
		{
			generateMipmaps = mpImpl->CanGenerateMipmaps(mipmapFilter);
			if (!generateMipmaps)
			{
				Warning("[Vulkan] Cubemap '%s' cannot generate a mip chain; mipmapping is disabled.\n",
					msName.c_str());
				mbUseMipMaps = false;
			}
		}
		mpImpl->mlMipLevels = generateMipmaps
			? FullMipLevelCount(mpImpl->mExtent.width, mpImpl->mExtent.height, 1)
			: providedMipLevels;
		mbUseMipMaps = mpImpl->mlMipLevels > 1;

		std::vector<cBitmap*> sources(6);
		std::vector<unsigned int> imageIndices(6, 0);
		for (unsigned int i = 0; i < 6; ++i) sources[i] = (*apBitmaps)[i];
		cImpl::cImageResource image;
		if (!mpImpl->BuildBitmapImage(image, sources, imageIndices,
			sourceStartMip, providedMipLevels, generateMipmaps, mipmapFilter))
		{
			mpImpl->DestroyAll(false);
			return false;
		}
		mpImpl->mvImages.push_back(image);
		if (!mpImpl->RebuildSampler())
		{
			mpImpl->DestroyAll(false);
			return false;
		}

		mvSize.x = static_cast<int>(mpImpl->mExtent.width);
		mvSize.y = static_cast<int>(mpImpl->mExtent.height);
		mvSize.z = 1;
		mPixelFormat = first->GetPixelFormat();
		mbIsCompressed = mpImpl->mMapping.mbStorageCompressed;
		mpImpl->mbContainsData = true;
		mlMemorySize = mpImpl->EstimatedMemorySize();
		return true;
	}

	bool cVulkanTexture::CreateAnimFromBitmapVec(std::vector<cBitmap*>* apBitmaps)
	{
		if (apBitmaps == NULL || apBitmaps->empty() || (*apBitmaps)[0] == NULL)
		{
			Error("[Vulkan] Animated texture '%s' has no bitmap frames.\n", msName.c_str());
			return false;
		}
		cBitmap* first = (*apBitmaps)[0];
		for (size_t i = 0; i < apBitmaps->size(); ++i)
		{
			cBitmap* bitmap = (*apBitmaps)[i];
			if (bitmap == NULL || bitmap->GetSize() != first->GetSize() ||
				bitmap->GetPixelFormat() != first->GetPixelFormat() ||
				(mType == eTextureType_CubeMap && bitmap->GetNumOfImages() < 6))
			{
				Error("[Vulkan] Animated texture '%s' frame %u is null or incompatible.\n",
					msName.c_str(), (unsigned int)i);
				return false;
			}
		}

		mpImpl->DestroyAll(true);
		if (!mpImpl->PrepareFormat(first->GetPixelFormat())) return false;
		unsigned int sourceMipCount = static_cast<unsigned int>(
			std::max(1, first->GetNumOfMipMaps()));
		for (size_t i = 1; i < apBitmaps->size(); ++i)
			sourceMipCount = std::min(sourceMipCount,
				static_cast<unsigned int>(std::max(1, (*apBitmaps)[i]->GetNumOfMipMaps())));

		unsigned int sourceStartMip = 0;
		if (mlSizeDownScaleLevel > 0 && sourceMipCount > 1)
			sourceStartMip = std::min(mlSizeDownScaleLevel, sourceMipCount - 1);
		else if (mlSizeDownScaleLevel > 0)
			Warning("[Vulkan] Animated texture downscale for '%s' requires source mipmaps and was ignored.\n",
				msName.c_str());

		const cVector3l& sourceSize = first->GetSize();
		mpImpl->mExtent.width = MipDimension(
			static_cast<unsigned int>(std::max(1, sourceSize.x)), sourceStartMip);
		mpImpl->mExtent.height = MipDimension(
			static_cast<unsigned int>(std::max(1, sourceSize.y)), sourceStartMip);
		mpImpl->mExtent.depth = MipDimension(
			static_cast<unsigned int>(std::max(1, sourceSize.z)), sourceStartMip);
		if (mType == eTextureType_1D)
		{
			mpImpl->mExtent.height = 1;
			mpImpl->mExtent.depth = 1;
		}
		else if (mType != eTextureType_3D)
			mpImpl->mExtent.depth = 1;
		mpImpl->mlArrayLayers = mType == eTextureType_CubeMap ? 6u : 1u;

		unsigned int providedMipLevels = mbUseMipMaps && mType != eTextureType_Rect
			? sourceMipCount - sourceStartMip : 1;
		providedMipLevels = std::min(providedMipLevels,
			FullMipLevelCount(mpImpl->mExtent.width, mpImpl->mExtent.height,
				mpImpl->mExtent.depth));
		bool generateMipmaps = false;
		VkFilter mipmapFilter = VK_FILTER_LINEAR;
		if (mbUseMipMaps && mType != eTextureType_Rect && providedMipLevels == 1)
		{
			generateMipmaps = mpImpl->CanGenerateMipmaps(mipmapFilter);
			if (!generateMipmaps) mbUseMipMaps = false;
		}
		mpImpl->mlMipLevels = generateMipmaps
			? FullMipLevelCount(mpImpl->mExtent.width, mpImpl->mExtent.height,
				mpImpl->mExtent.depth) : providedMipLevels;
		mbUseMipMaps = mpImpl->mlMipLevels > 1;

		for (size_t frame = 0; frame < apBitmaps->size(); ++frame)
		{
			std::vector<cBitmap*> sources(mpImpl->mlArrayLayers, (*apBitmaps)[frame]);
			std::vector<unsigned int> imageIndices(mpImpl->mlArrayLayers, 0);
			for (unsigned int layer = 0; layer < mpImpl->mlArrayLayers; ++layer)
				imageIndices[layer] = layer;
			cImpl::cImageResource image;
			if (!mpImpl->BuildBitmapImage(image, sources, imageIndices,
				sourceStartMip, providedMipLevels, generateMipmaps, mipmapFilter))
			{
				mpImpl->DestroyAll(false);
				return false;
			}
			mpImpl->mvImages.push_back(image);
		}
		if (!mpImpl->RebuildSampler())
		{
			mpImpl->DestroyAll(false);
			return false;
		}

		mvSize.x = static_cast<int>(mpImpl->mExtent.width);
		mvSize.y = static_cast<int>(mpImpl->mExtent.height);
		mvSize.z = static_cast<int>(mpImpl->mExtent.depth);
		mPixelFormat = first->GetPixelFormat();
		mbIsCompressed = mpImpl->mMapping.mbStorageCompressed;
		mpImpl->mbContainsData = true;
		mlMemorySize = mpImpl->EstimatedMemorySize();
		return true;
	}

	//////////////////////////////////////////////////////////////////////////
	// UPDATES, SAMPLER STATE, AND ANIMATION
	//////////////////////////////////////////////////////////////////////////

	void cVulkanTexture::SetRawData(int alLevel, const cVector3l& avOffset,
		const cVector3l& avSize, ePixelFormat aPixelFormat, void* apData)
	{
		if (!IsValid() || apData == NULL)
		{
			Error("[Vulkan] SetRawData for texture '%s' requires a valid texture and non-null data.\n",
				msName.c_str());
			return;
		}
		if (HasAnimation() || mType == eTextureType_CubeMap)
		{
			Error("[Vulkan] SetRawData cannot choose an animation frame/cubemap face for texture '%s'; this legacy API is unsupported for that resource.\n",
				msName.c_str());
			return;
		}
		if (alLevel < 0 || static_cast<unsigned int>(alLevel) >= mpImpl->mlMipLevels)
		{
			Error("[Vulkan] SetRawData mip %d is outside texture '%s' (%u mips).\n",
				alLevel, msName.c_str(), mpImpl->mlMipLevels);
			return;
		}
		if (aPixelFormat != mPixelFormat)
		{
			Error("[Vulkan] SetRawData format conversion from %d to texture '%s' format %d is unsupported.\n",
				(int)aPixelFormat, msName.c_str(), (int)mPixelFormat);
			return;
		}
		if (mpImpl->mMapping.mbStorageCompressed || mpImpl->mMapping.mbDepth)
		{
			Error("[Vulkan] SetRawData does not support compressed/depth subresource updates for texture '%s'.\n",
				msName.c_str());
			return;
		}

		const unsigned int mipWidth = MipDimension(mpImpl->mExtent.width,
			static_cast<unsigned int>(alLevel));
		const unsigned int mipHeight = MipDimension(mpImpl->mExtent.height,
			static_cast<unsigned int>(alLevel));
		const unsigned int mipDepth = MipDimension(mpImpl->mExtent.depth,
			static_cast<unsigned int>(alLevel));
		if (avOffset.x < 0 || avOffset.y < 0 || avOffset.z < 0 ||
			avSize.x <= 0 || avSize.y <= 0 || avSize.z <= 0 ||
			static_cast<unsigned int>(avOffset.x + avSize.x) > mipWidth ||
			static_cast<unsigned int>(avOffset.y + avSize.y) > mipHeight ||
			static_cast<unsigned int>(avOffset.z + avSize.z) > mipDepth)
		{
			Error("[Vulkan] SetRawData region (%d,%d,%d)+(%d,%d,%d) is outside texture '%s' mip %d (%ux%ux%u).\n",
				avOffset.x, avOffset.y, avOffset.z, avSize.x, avSize.y, avSize.z,
				msName.c_str(), alLevel, mipWidth, mipHeight, mipDepth);
			return;
		}

		std::vector<unsigned char> converted;
		const VkDeviceSize sourceSize = SourceDataSize(mpImpl->mMapping,
			static_cast<unsigned int>(avSize.x), static_cast<unsigned int>(avSize.y),
			static_cast<unsigned int>(avSize.z));
		if (!AppendConvertedData(mpImpl->mMapping, apData, sourceSize,
			static_cast<unsigned int>(avSize.x), static_cast<unsigned int>(avSize.y),
			static_cast<unsigned int>(avSize.z), converted)) return;

		VkBuffer stagingBuffer = VK_NULL_HANDLE;
		VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
		bool coherent = true;
		if (!mpImpl->CreateStagingBuffer(converted.size(), stagingBuffer,
			stagingMemory, coherent)) return;
		void* mapped = NULL;
		VkResult result = vkMapMemory(mpImpl->Device(), stagingMemory, 0,
			VK_WHOLE_SIZE, 0, &mapped);
		if (result == VK_SUCCESS)
		{
			std::memcpy(mapped, &converted[0], converted.size());
			if (!coherent)
			{
				VkMappedMemoryRange range;
				std::memset(&range, 0, sizeof(range));
				range.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
				range.memory = stagingMemory;
				range.size = VK_WHOLE_SIZE;
				result = vkFlushMappedMemoryRanges(mpImpl->Device(), 1, &range);
			}
			vkUnmapMemory(mpImpl->Device(), stagingMemory);
		}
		if (result != VK_SUCCESS)
		{
			Error("[Vulkan] SetRawData staging map/flush failed for '%s' (%d).\n",
				msName.c_str(), (int)result);
			vkDestroyBuffer(mpImpl->Device(), stagingBuffer, NULL);
			vkFreeMemory(mpImpl->Device(), stagingMemory, NULL);
			return;
		}

		cImpl::cImageResource* image = mpImpl->CurrentImage();
		const size_t layoutIndex = static_cast<size_t>(alLevel) * mpImpl->mlArrayLayers;
		const VkImageLayout oldLayout = image->mvLayouts[layoutIndex];
		VkPipelineStageFlags oldStage;
		VkAccessFlags oldAccess;
		DestinationMasksForLayout(oldLayout, oldStage, oldAccess);
		const bool submitted = mpImpl->mpGraphics->ImmediateSubmit(
			[this, image, stagingBuffer, alLevel, avOffset, avSize,
			 oldLayout, oldStage, oldAccess](VkCommandBuffer commandBuffer) {
				mpImpl->Transition(*image, commandBuffer,
					VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, oldStage,
					VK_PIPELINE_STAGE_TRANSFER_BIT, oldAccess,
					VK_ACCESS_TRANSFER_WRITE_BIT,
					static_cast<unsigned int>(alLevel), 1, 0, 1);
				VkBufferImageCopy copy;
				std::memset(&copy, 0, sizeof(copy));
				copy.imageSubresource.aspectMask = mpImpl->mAspectMask;
				copy.imageSubresource.mipLevel = static_cast<unsigned int>(alLevel);
				copy.imageSubresource.layerCount = 1;
				copy.imageOffset.x = avOffset.x;
				copy.imageOffset.y = avOffset.y;
				copy.imageOffset.z = avOffset.z;
				copy.imageExtent.width = static_cast<unsigned int>(avSize.x);
				copy.imageExtent.height = static_cast<unsigned int>(avSize.y);
				copy.imageExtent.depth = static_cast<unsigned int>(avSize.z);
				vkCmdCopyBufferToImage(commandBuffer, stagingBuffer, image->mImage,
					VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
				mpImpl->Transition(*image, commandBuffer, oldLayout,
					VK_PIPELINE_STAGE_TRANSFER_BIT, oldStage,
					VK_ACCESS_TRANSFER_WRITE_BIT, oldAccess,
					static_cast<unsigned int>(alLevel), 1, 0, 1);
			});
		vkDestroyBuffer(mpImpl->Device(), stagingBuffer, NULL);
		vkFreeMemory(mpImpl->Device(), stagingMemory, NULL);
		if (!submitted)
		{
			image->mvLayouts[layoutIndex] = oldLayout;
			Error("[Vulkan] SetRawData submission failed for texture '%s'.\n", msName.c_str());
		}
	}

	void cVulkanTexture::SetFilter(eTextureFilter aFilter)
	{
		if (aFilter < eTextureFilter_Nearest || aFilter >= eTextureFilter_LastEnum)
		{
			Error("[Vulkan] Invalid texture filter %d for '%s'.\n", (int)aFilter, msName.c_str());
			return;
		}
		if (mFilter == aFilter) return;
		mFilter = aFilter;
		mpImpl->RebuildSampler();
	}

	void cVulkanTexture::SetAnisotropyDegree(float afDegree)
	{
		if (afDegree < 1.0f)
		{
			Warning("[Vulkan] Texture anisotropy below 1 is invalid; clamping '%s' to 1.\n",
				msName.c_str());
			afDegree = 1.0f;
		}
		VkPhysicalDeviceProperties properties;
		if (mpImpl->PhysicalDevice() != VK_NULL_HANDLE)
			vkGetPhysicalDeviceProperties(mpImpl->PhysicalDevice(), &properties);
		else
			std::memset(&properties, 0, sizeof(properties));
		if (properties.limits.maxSamplerAnisotropy > 0.0f)
			afDegree = std::min(afDegree, properties.limits.maxSamplerAnisotropy);
		if (mfAnisotropyDegree == afDegree) return;
		mfAnisotropyDegree = afDegree;
		mpImpl->RebuildSampler();
	}

	void cVulkanTexture::SetWrapS(eTextureWrap aMode)
	{
		if (mType == eTextureType_Rect) return;
		mWrapS = aMode;
		mpImpl->RebuildSampler();
	}

	void cVulkanTexture::SetWrapT(eTextureWrap aMode)
	{
		if (mType == eTextureType_Rect) return;
		mWrapT = aMode;
		mpImpl->RebuildSampler();
	}

	void cVulkanTexture::SetWrapR(eTextureWrap aMode)
	{
		if (mType == eTextureType_Rect) return;
		mWrapR = aMode;
		mpImpl->RebuildSampler();
	}

	void cVulkanTexture::SetWrapSTR(eTextureWrap aMode)
	{
		if (mType == eTextureType_Rect) return;
		mWrapS = mWrapT = mWrapR = aMode;
		mpImpl->RebuildSampler();
	}

	void cVulkanTexture::SetCompareMode(eTextureCompareMode aMode)
	{
		if (aMode == eTextureCompareMode_RToTexture &&
			IsValid() && (mpImpl->mAspectMask & VK_IMAGE_ASPECT_DEPTH_BIT) == 0)
		{
			Warning("[Vulkan] Enabling comparison sampling on non-depth texture '%s'.\n",
				msName.c_str());
		}
		mCompareMode = aMode;
		mpImpl->RebuildSampler();
	}

	void cVulkanTexture::SetCompareFunc(eTextureCompareFunc aFunc)
	{
		mCompareFunc = aFunc;
		mpImpl->RebuildSampler();
	}

	void cVulkanTexture::AutoGenerateMipmaps()
	{
		if (!IsValid() || !mbUseMipMaps || mpImpl->mlMipLevels <= 1) return;
		if (HasAnimation())
		{
			Error("[Vulkan] Runtime mipmap generation across animated texture '%s' is not supported by this legacy API.\n",
				msName.c_str());
			return;
		}
		VkFilter filter = VK_FILTER_LINEAR;
		if (!mpImpl->CanGenerateMipmaps(filter))
		{
			Error("[Vulkan] Texture '%s' format %d does not support Vulkan blit mipmap generation.\n",
				msName.c_str(), (int)mpImpl->mMapping.mFormat);
			return;
		}
		cImpl::cImageResource* image = mpImpl->CurrentImage();
		const VkImageLayout finalLayout = DefaultFinalLayout(mUsage, mpImpl->mMapping.mbDepth);
		const bool submitted = mpImpl->mpGraphics->ImmediateSubmit(
			[this, image, filter, finalLayout](VkCommandBuffer commandBuffer) {
				// All destination levels must be writable. Base level is expected to
				// contain the latest render/upload result.
				mpImpl->Transition(*image, commandBuffer,
					VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
					VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
					VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
					VK_ACCESS_TRANSFER_WRITE_BIT,
					0, mpImpl->mlMipLevels, 0, mpImpl->mlArrayLayers);
				mpImpl->RecordGenerateMipmaps(*image, commandBuffer, filter, finalLayout);
			});
		if (!submitted)
			Error("[Vulkan] Runtime mipmap generation failed for texture '%s'.\n",
				msName.c_str());
	}

	void cVulkanTexture::Update(float afTimeStep)
	{
		if (!HasAnimation()) return;
		const float frameTime = mfFrameTime > 0.0f ? mfFrameTime : 1.0f;
		mpImpl->mfTimeCount += afTimeStep / frameTime * mpImpl->mfTimeDirection;
		const float frameCount = static_cast<float>(mpImpl->mvImages.size());
		if (mpImpl->mfTimeDirection > 0.0f && mpImpl->mfTimeCount >= frameCount)
		{
			if (mAnimMode == eTextureAnimMode_Loop)
				mpImpl->mfTimeCount = std::fmod(mpImpl->mfTimeCount, frameCount);
			else
			{
				mpImpl->mfTimeCount = frameCount - 1.0f;
				mpImpl->mfTimeDirection = -1.0f;
			}
		}
		else if (mpImpl->mfTimeDirection < 0.0f && mpImpl->mfTimeCount < 0.0f)
		{
			mpImpl->mfTimeCount = mpImpl->mvImages.size() > 1 ? 1.0f : 0.0f;
			mpImpl->mfTimeDirection = 1.0f;
		}
	}

	bool cVulkanTexture::HasAnimation()
	{
		return mpImpl->mvImages.size() > 1;
	}

	void cVulkanTexture::NextFrame()
	{
		if (!HasAnimation()) return;
		mpImpl->mfTimeCount += 1.0f;
		const float count = static_cast<float>(mpImpl->mvImages.size());
		if (mpImpl->mfTimeCount >= count)
			mpImpl->mfTimeCount = mAnimMode == eTextureAnimMode_Loop ? 0.0f : count - 1.0f;
	}

	void cVulkanTexture::PrevFrame()
	{
		if (!HasAnimation()) return;
		mpImpl->mfTimeCount -= 1.0f;
		if (mpImpl->mfTimeCount < 0.0f)
			mpImpl->mfTimeCount = mAnimMode == eTextureAnimMode_Loop
				? static_cast<float>(mpImpl->mvImages.size() - 1) : 0.0f;
	}

	float cVulkanTexture::GetT()
	{
		return mpImpl->mfTimeCount - std::floor(mpImpl->mfTimeCount);
	}

	float cVulkanTexture::GetTimeCount() { return mpImpl->mfTimeCount; }

	void cVulkanTexture::SetTimeCount(float afTime)
	{
		if (mpImpl->mvImages.empty())
			mpImpl->mfTimeCount = 0.0f;
		else
			mpImpl->mfTimeCount = std::max(0.0f,
				std::min(afTime, static_cast<float>(mpImpl->mvImages.size()) - 0.0001f));
	}

	int cVulkanTexture::GetCurrentLowlevelHandle()
	{
		if (!mpImpl->mbWarnedLegacyHandle)
		{
			Warning("[Vulkan] Texture '%s' requested an OpenGL-style integer handle; Vulkan handles must use GetVulkanImage/View/Sampler. Returning 0.\n",
				msName.c_str());
			mpImpl->mbWarnedLegacyHandle = true;
		}
		return 0;
	}

	//////////////////////////////////////////////////////////////////////////
	// VULKAN INTEROP
	//////////////////////////////////////////////////////////////////////////

	bool cVulkanTexture::IsValid() const
	{
		const cImpl::cImageResource* image = mpImpl->CurrentImage();
		return mpImpl->mbContainsData && image != NULL &&
			image->mImage != VK_NULL_HANDLE && image->mMemory != VK_NULL_HANDLE &&
			image->mMainView != VK_NULL_HANDLE && mpImpl->mSampler != VK_NULL_HANDLE;
	}

	VkImage cVulkanTexture::GetVulkanImage() const
	{
		const cImpl::cImageResource* image = mpImpl->CurrentImage();
		return image ? image->mImage : VK_NULL_HANDLE;
	}

	VkImageView cVulkanTexture::GetVulkanMainImageView() const
	{
		const cImpl::cImageResource* image = mpImpl->CurrentImage();
		return image ? image->mMainView : VK_NULL_HANDLE;
	}

	VkImageView cVulkanTexture::GetVulkanImageView(unsigned int alMipLevel,
		unsigned int alBaseLayer, unsigned int alLayerCount) const
	{
		cImpl::cImageResource* image = const_cast<cImpl*>(mpImpl)->CurrentImage();
		return image ? const_cast<cImpl*>(mpImpl)->AttachmentView(*image,
			alMipLevel, alBaseLayer, alLayerCount) : VK_NULL_HANDLE;
	}

	VkSampler cVulkanTexture::GetVulkanSampler() const { return mpImpl->mSampler; }
	VkFormat cVulkanTexture::GetVulkanFormat() const { return mpImpl->mMapping.mFormat; }

	VkImageLayout cVulkanTexture::GetVulkanImageLayout() const
	{
		const cImpl::cImageResource* image = mpImpl->CurrentImage();
		return image ? mpImpl->CommonLayout(*image) : VK_IMAGE_LAYOUT_UNDEFINED;
	}

	VkImageLayout cVulkanTexture::GetVulkanSubresourceLayout(
		unsigned int alMipLevel, unsigned int alLayer) const
	{
		const cImpl::cImageResource* image = mpImpl->CurrentImage();
		if (image == NULL || alMipLevel >= mpImpl->mlMipLevels ||
			alLayer >= mpImpl->mlArrayLayers) return VK_IMAGE_LAYOUT_UNDEFINED;
		return image->mvLayouts[static_cast<size_t>(alMipLevel) *
			mpImpl->mlArrayLayers + alLayer];
	}

	void cVulkanTexture::SetVulkanImageLayout(VkImageLayout aLayout)
	{
		cImpl::cImageResource* image = mpImpl->CurrentImage();
		if (image == NULL) return;
		std::fill(image->mvLayouts.begin(), image->mvLayouts.end(), aLayout);
	}

	VkImageAspectFlags cVulkanTexture::GetVulkanAspectMask() const
	{
		return mpImpl->mAspectMask;
	}

	unsigned int cVulkanTexture::GetVulkanMipLevelCount() const
	{
		return mpImpl->mlMipLevels;
	}

	unsigned int cVulkanTexture::GetVulkanArrayLayerCount() const
	{
		return mpImpl->mlArrayLayers;
	}

	bool cVulkanTexture::TransitionLayout(VkCommandBuffer aCommandBuffer,
		VkImageLayout aNewLayout, VkPipelineStageFlags aSourceStage,
		VkPipelineStageFlags aDestinationStage, VkAccessFlags aSourceAccess,
		VkAccessFlags aDestinationAccess, unsigned int alBaseMipLevel,
		unsigned int alMipLevelCount, unsigned int alBaseLayer,
		unsigned int alLayerCount)
	{
		cImpl::cImageResource* image = mpImpl->CurrentImage();
		if (image == NULL)
		{
			Error("[Vulkan] Cannot transition invalid texture '%s'.\n", msName.c_str());
			return false;
		}
		if (!mpImpl->Transition(*image, aCommandBuffer, aNewLayout,
			aSourceStage, aDestinationStage, aSourceAccess, aDestinationAccess,
			alBaseMipLevel, alMipLevelCount, alBaseLayer, alLayerCount))
		{
			Error("[Vulkan] Invalid layout transition range for texture '%s'.\n", msName.c_str());
			return false;
		}
		return true;
	}

}
