/*
 * Copyright © 2009-2020 Frictional Games
 * Copyright © 2026 HPL2-handyman contributors
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 */

#include "impl/LowLevelGraphicsVulkan.h"

#include "graphics/Bitmap.h"
#include "impl/DepthStencilBufferVulkan.h"
#include "impl/FrameBufferVulkan.h"
#include "impl/OcclusionQueryVulkan.h"
#include "impl/SDLCompat.h"
#include "impl/SDLFontData.h"
#include "impl/VertexBufferVulkan.h"
#include "impl/VulkanProgram.h"
#include "impl/VulkanRenderTargetPolicy.h"
#include "impl/VulkanShader.h"
#include "impl/VulkanTexture.h"
#include "math/Math.h"
#include "system/LowLevelSystem.h"
#include "system/String.h"

#include <SDL_vulkan.h>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <vector>

namespace hpl {

	namespace {

		const VkDeviceSize glUniformRingSize = 16u * 1024u * 1024u;
		const VkDeviceSize glImmediateVertexRingSize = 32u * 1024u * 1024u;
		const VkDeviceSize glImmediateIndexRingSize = 8u * 1024u * 1024u;
		const unsigned int glMaxDescriptorSetsPerFrame = 8192;

		bool WaitForVulkanDrawable(SDL_Window* apWindow, int& alWidth, int& alHeight,
			int alExpectedWidth = 0, int alExpectedHeight = 0,
			Uint32 alTimeoutMs = 1500)
		{
			alWidth = 0;
			alHeight = 0;
			const Uint32 lStartTime = SDL_GetTicks();
			do
			{
				// Pumping updates pending Wayland configure events without removing
				// input or quit events before HPL's input subsystem is running.
				SDL_PumpEvents();
				SDL_Vulkan_GetDrawableSize(apWindow, &alWidth, &alHeight);
				const bool bExpectedSize = alExpectedWidth <= 0 || alExpectedHeight <= 0 ||
					(alWidth == alExpectedWidth && alHeight == alExpectedHeight);
				if(alWidth > 0 && alHeight > 0 && bExpectedSize) return true;
				SDL_Delay(10);
			}
			while((Uint32)(SDL_GetTicks() - lStartTime) < alTimeoutMs);
			return false;
		}

		VkDeviceSize AlignUp(VkDeviceSize alValue, VkDeviceSize alAlignment)
		{
			if(alAlignment == 0) return alValue;
			return (alValue + alAlignment - 1) & ~(alAlignment - 1);
		}

		VkCompareOp ToVulkanCompare(eDepthTestFunc aFunc)
		{
			switch(aFunc)
			{
			case eDepthTestFunc_Never: return VK_COMPARE_OP_NEVER;
			case eDepthTestFunc_Less: return VK_COMPARE_OP_LESS;
			case eDepthTestFunc_LessOrEqual: return VK_COMPARE_OP_LESS_OR_EQUAL;
			case eDepthTestFunc_Greater: return VK_COMPARE_OP_GREATER;
			case eDepthTestFunc_GreaterOrEqual: return VK_COMPARE_OP_GREATER_OR_EQUAL;
			case eDepthTestFunc_Equal: return VK_COMPARE_OP_EQUAL;
			case eDepthTestFunc_NotEqual: return VK_COMPARE_OP_NOT_EQUAL;
			case eDepthTestFunc_Always: return VK_COMPARE_OP_ALWAYS;
			default: return VK_COMPARE_OP_ALWAYS;
			}
		}

		VkCompareOp ToVulkanCompare(eStencilFunc aFunc)
		{
			return ToVulkanCompare((eDepthTestFunc)aFunc);
		}

		VkStencilOp ToVulkanStencilOp(eStencilOp aOp)
		{
			switch(aOp)
			{
			case eStencilOp_Keep: return VK_STENCIL_OP_KEEP;
			case eStencilOp_Zero: return VK_STENCIL_OP_ZERO;
			case eStencilOp_Replace: return VK_STENCIL_OP_REPLACE;
			case eStencilOp_Increment: return VK_STENCIL_OP_INCREMENT_AND_CLAMP;
			case eStencilOp_Decrement: return VK_STENCIL_OP_DECREMENT_AND_CLAMP;
			case eStencilOp_Invert: return VK_STENCIL_OP_INVERT;
			case eStencilOp_IncrementWrap: return VK_STENCIL_OP_INCREMENT_AND_WRAP;
			case eStencilOp_DecrementWrap: return VK_STENCIL_OP_DECREMENT_AND_WRAP;
			default: return VK_STENCIL_OP_KEEP;
			}
		}

		VkBlendFactor ToVulkanBlend(eBlendFunc aFactor)
		{
			switch(aFactor)
			{
			case eBlendFunc_Zero: return VK_BLEND_FACTOR_ZERO;
			case eBlendFunc_One: return VK_BLEND_FACTOR_ONE;
			case eBlendFunc_SrcColor: return VK_BLEND_FACTOR_SRC_COLOR;
			case eBlendFunc_OneMinusSrcColor: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
			case eBlendFunc_DestColor: return VK_BLEND_FACTOR_DST_COLOR;
			case eBlendFunc_OneMinusDestColor: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
			case eBlendFunc_SrcAlpha: return VK_BLEND_FACTOR_SRC_ALPHA;
			case eBlendFunc_OneMinusSrcAlpha: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
			case eBlendFunc_DestAlpha: return VK_BLEND_FACTOR_DST_ALPHA;
			case eBlendFunc_OneMinusDestAlpha: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
			case eBlendFunc_SrcAlphaSaturate: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
			default: return VK_BLEND_FACTOR_ONE;
			}
		}

		VkPrimitiveTopology ToVulkanTopology(eVertexBufferDrawType aType)
		{
			switch(aType)
			{
			case eVertexBufferDrawType_TriStrip: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
			case eVertexBufferDrawType_Line: return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
			case eVertexBufferDrawType_LineStrip: return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
			default: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
			}
		}

		struct cImmediateVertex
		{
			float mvPosition[4];
			float mvNormal[3];
			float mfNormalPad;
			float mvColor0[4];
			float mvColor1[4];
			float mvTexCoord[4][4];

			cImmediateVertex()
			{
				std::memset(this, 0, sizeof(*this));
				mvPosition[3] = 1.0f;
				mvColor0[0] = mvColor0[1] = mvColor0[2] = mvColor0[3] = 1.0f;
				mvColor1[0] = mvColor1[1] = mvColor1[2] = mvColor1[3] = 1.0f;
				for(int i = 0; i < 4; ++i) mvTexCoord[i][3] = 1.0f;
			}
		};

		/**
		 * Values used for legacy OpenGL vertex arrays which are disabled for a
		 * draw. Binding this record at instance rate makes every vertex in our
		 * single-instance draws see the same compatibility value without copying
		 * it into every cVertexBufferVulkan.
		 */
		struct cDefaultVertexAttributes
		{
			float mvNormal[3];
			float mvColor0[4];
			float mvColor1[4];
			float mvTexCoord[5][4];

			cDefaultVertexAttributes()
			{
				std::memset(this, 0, sizeof(*this));
				mvNormal[2] = 1.0f;
				for(int component = 0; component < 4; ++component)
				{
					mvColor0[component] = 1.0f;
					mvColor1[component] = 1.0f;
				}
				for(int unit = 0; unit < 5; ++unit)
					mvTexCoord[unit][3] = 1.0f;
			}
		};

		bool GetDefaultVertexAttribute(unsigned int alLocation,
			VkVertexInputAttributeDescription& aAttribute)
		{
			std::memset(&aAttribute, 0, sizeof(aAttribute));
			aAttribute.location = alLocation;
			aAttribute.binding = 1;
			switch(alLocation)
			{
			case 1:
				aAttribute.format = VK_FORMAT_R32G32B32_SFLOAT;
				aAttribute.offset = offsetof(cDefaultVertexAttributes, mvNormal);
				return true;
			case 2:
				aAttribute.format = VK_FORMAT_R32G32B32A32_SFLOAT;
				aAttribute.offset = offsetof(cDefaultVertexAttributes, mvColor0);
				return true;
			case 3:
				aAttribute.format = VK_FORMAT_R32G32B32A32_SFLOAT;
				aAttribute.offset = offsetof(cDefaultVertexAttributes, mvColor1);
				return true;
			default:
				if(alLocation >= 4 && alLocation <= 8)
				{
					aAttribute.format = VK_FORMAT_R32G32B32A32_SFLOAT;
					aAttribute.offset = offsetof(cDefaultVertexAttributes, mvTexCoord) +
						(alLocation - 4) * sizeof(float) * 4;
					return true;
				}
				return false;
			}
		}

		struct cHostRing
		{
			cHostRing()
				: mBuffer(VK_NULL_HANDLE), mMemory(VK_NULL_HANDLE), mpMapped(NULL),
				  mlSize(0), mlOffset(0)
			{
			}

			VkBuffer mBuffer;
			VkDeviceMemory mMemory;
			void* mpMapped;
			VkDeviceSize mlSize;
			VkDeviceSize mlOffset;
		};

		template<class T>
		uint64_t VulkanHandleValue(T aHandle)
		{
			static_assert(sizeof(T) <= sizeof(uint64_t),
				"Vulkan handles must fit in the descriptor cache key");
			uint64_t value = 0;
			std::memcpy(&value, &aHandle, sizeof(aHandle));
			return value;
		}

		struct cDescriptorKey
		{
			cDescriptorKey() { std::memset(this, 0, sizeof(*this)); }

			uint64_t mlProgramInstance;
			uint64_t mlProgramLink;
			uint64_t mlSubmissionGeneration;
			uint64_t mlUniformRange;
			uint64_t mvSamplers[kMaxTextureUnits];
			uint64_t mvImageViews[kMaxTextureUnits];

			bool operator<(const cDescriptorKey& aOther) const
			{
				return std::memcmp(this, &aOther, sizeof(*this)) < 0;
			}

			bool operator==(const cDescriptorKey& aOther) const
			{
				return std::memcmp(this, &aOther, sizeof(*this)) == 0;
			}
		};

		struct cFrameResources
		{
			cFrameResources()
				: mDescriptorPool(VK_NULL_HANDLE), mbHasLastDescriptorSet(false),
				  mLastDescriptorSet(VK_NULL_HANDLE)
			{
			}
			VkDescriptorPool mDescriptorPool;
			std::map<cDescriptorKey, VkDescriptorSet> mDescriptorSets;
			bool mbHasLastDescriptorSet;
			cDescriptorKey mLastDescriptorKey;
			VkDescriptorSet mLastDescriptorSet;
			cHostRing mUniformRing;
			cHostRing mVertexRing;
			cHostRing mIndexRing;
		};

		struct cGammaFrameSource
		{
			cGammaFrameSource()
				: mImage(VK_NULL_HANDLE), mMemory(VK_NULL_HANDLE),
				  mImageView(VK_NULL_HANDLE), mDescriptorSet(VK_NULL_HANDLE),
				  mImageLayout(VK_IMAGE_LAYOUT_UNDEFINED) {}

			VkImage mImage;
			VkDeviceMemory mMemory;
			VkImageView mImageView;
			VkDescriptorSet mDescriptorSet;
			VkImageLayout mImageLayout;
		};

		struct cGammaResources
		{
			cGammaResources()
				: mSampler(VK_NULL_HANDLE),
				  mDescriptorPool(VK_NULL_HANDLE),
				  mDescriptorSetLayout(VK_NULL_HANDLE),
				  mPipelineLayout(VK_NULL_HANDLE), mVertexShader(VK_NULL_HANDLE),
				  mFragmentShader(VK_NULL_HANDLE), mPipeline(VK_NULL_HANDLE),
				  mFormat(VK_FORMAT_UNDEFINED), mbAvailable(false), mbAttempted(false),
				  mbFailureReported(false), mbExtentMismatchReported(false)
			{
				mExtent.width = 0;
				mExtent.height = 0;
			}

			std::vector<cGammaFrameSource> mvSources;
			VkSampler mSampler;
			VkDescriptorPool mDescriptorPool;
			VkDescriptorSetLayout mDescriptorSetLayout;
			VkPipelineLayout mPipelineLayout;
			VkShaderModule mVertexShader;
			VkShaderModule mFragmentShader;
			VkPipeline mPipeline;
			VkFormat mFormat;
			VkExtent2D mExtent;
			bool mbAvailable;
			bool mbAttempted;
			bool mbFailureReported;
			bool mbExtentMismatchReported;
		};

		struct cPipelineKey
		{
			cPipelineKey() { std::memset(this, 0, sizeof(*this)); }

			uint64_t mlProgramInstance;
			uint64_t mlProgramLink;
			uint64_t mlVertexLayoutHash;
			unsigned int mlTopology;
			unsigned int mlColorAttachmentCount;
			unsigned int mvColorFormats[kMaxDrawColorBuffers];
			unsigned int mlDepthFormat;
			unsigned int mlStencilFormat;
			unsigned int mlColorWriteMask;
			unsigned int mbDepthWrite;
			unsigned int mbDepthTest;
			unsigned int mlDepthCompare;
			unsigned int mbCull;
			unsigned int mlFrontFace;
			unsigned int mbBlend;
			unsigned int mlSrcColorBlend;
			unsigned int mlDstColorBlend;
			unsigned int mlSrcAlphaBlend;
			unsigned int mlDstAlphaBlend;
			unsigned int mbStencil;
			unsigned int mlStencilWriteMask;
			unsigned int mlStencilRef;
			unsigned int mlFrontStencilCompareMask;
			unsigned int mlFrontStencilCompare;
			unsigned int mlFrontStencilFail;
			unsigned int mlFrontStencilDepthFail;
			unsigned int mlFrontStencilPass;
			unsigned int mlBackStencilCompareMask;
			unsigned int mlBackStencilCompare;
			unsigned int mlBackStencilFail;
			unsigned int mlBackStencilDepthFail;
			unsigned int mlBackStencilPass;
			unsigned int mbPolygonOffset;
			uint32_t mlDepthBiasBits;
			uint32_t mlSlopeBiasBits;

			bool operator<(const cPipelineKey& aOther) const
			{
				return std::memcmp(this, &aOther, sizeof(*this)) < 0;
			}

			bool operator==(const cPipelineKey& aOther) const
			{
				return std::memcmp(this, &aOther, sizeof(*this)) == 0;
			}
		};

		uint32_t FloatBits(float afValue)
		{
			uint32_t bits;
			std::memcpy(&bits, &afValue, sizeof(bits));
			return bits;
		}

		uint64_t HashVertexLayout(const VkVertexInputBindingDescription& aBinding,
								  const std::vector<VkVertexInputAttributeDescription>& avAttributes)
		{
			const unsigned char* pBinding = reinterpret_cast<const unsigned char*>(&aBinding);
			uint64_t hash = 1469598103934665603ull;
			for(size_t i = 0; i < sizeof(aBinding); ++i) hash = (hash ^ pBinding[i]) * 1099511628211ull;
			for(size_t i = 0; i < avAttributes.size(); ++i)
			{
				const unsigned char* pData = reinterpret_cast<const unsigned char*>(&avAttributes[i]);
				for(size_t j = 0; j < sizeof(avAttributes[i]); ++j)
					hash = (hash ^ pData[j]) * 1099511628211ull;
			}
			return hash;
		}

		cMatrixf MakeOrtho(float afLeft, float afRight, float afBottom, float afTop,
						   float afNear, float afFar)
		{
			cMatrixf matrix = cMatrixf::Identity;
			matrix.m[0][0] = 2.0f / (afRight - afLeft);
			matrix.m[1][1] = 2.0f / (afTop - afBottom);
			matrix.m[2][2] = -2.0f / (afFar - afNear);
			matrix.m[0][3] = -(afRight + afLeft) / (afRight - afLeft);
			matrix.m[1][3] = -(afTop + afBottom) / (afTop - afBottom);
			matrix.m[2][3] = -(afFar + afNear) / (afFar - afNear);
			return matrix;
		}

		void VulkanSourceMaskForLayout(VkImageLayout aLayout,
			VkPipelineStageFlags& aStage, VkAccessFlags& aAccess)
		{
			switch(aLayout)
			{
			case VK_IMAGE_LAYOUT_UNDEFINED:
				aStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
				aAccess = 0;
				break;
			case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
				aStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
				aAccess = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
					VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
				break;
			case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
				aStage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
				aAccess = VK_ACCESS_SHADER_READ_BIT;
				break;
			case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
				aStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
				aAccess = VK_ACCESS_TRANSFER_READ_BIT;
				break;
			case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
				aStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
				aAccess = VK_ACCESS_TRANSFER_WRITE_BIT;
				break;
			case VK_IMAGE_LAYOUT_PRESENT_SRC_KHR:
				aStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
				aAccess = 0;
				break;
			default:
				aStage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
				aAccess = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
				break;
			}
		}
	}

	struct cLowLevelGraphicsVulkan::cImpl
	{
		cImpl()
			: mpWindow(NULL), mvWindowedSize(800, 600), mlDisplay(0), mlBpp(32),
			  mlMultisampling(0), mlKnownSwapchainGeneration(0),
			  mlSubmissionGeneration(0),
			  mbFullscreen(false), mbVsync(true), mbAdaptiveVsync(false),
			  mfGamma(1.0f), mbGrab(false), mbRendering(false), mbFrameResourcesReady(false),
			  mbGammaRedirectActive(false), mbDefaultTargetNeedsClear(false),
			  mpFrameBuffer(NULL), mvFrameBufferPos(0), mvFrameBufferSize(-1),
			  mlDrawTargetCount(1), mpScreenDepth(NULL), mpWhiteTexture(NULL),
			  mpFixedVertexShader(NULL), mpFixedFragmentShader(NULL), mpFixedProgram(NULL),
			  mpBoundVertexBuffer(NULL), mlActiveTextureUnit(0), mClearColor(0, 0, 0, 1),
			  mfClearDepth(1.0f), mlClearStencil(0), mbColorWriteR(true),
			  mbColorWriteG(true), mbColorWriteB(true), mbColorWriteA(true),
			  mbDepthWrite(true), mbDepthTest(false), mDepthFunc(eDepthTestFunc_LessOrEqual),
			  mbCull(false), mCullMode(eCullMode_Clockwise), mbAlphaTest(false),
			  mAlphaFunc(eAlphaTestFunc_Greater), mfAlphaRef(0.0f), mbStencil(false),
			  mlStencilWriteMask(~0u), mlStencilRef(0), mbTwoSidedStencil(false),
			  mbScissor(false), mvScissorPos(0), mvScissorSize(0), mColor(1, 1),
			  mbBlend(false), mSrcColorBlend(eBlendFunc_One), mDstColorBlend(eBlendFunc_Zero),
			  mSrcAlphaBlend(eBlendFunc_One), mDstAlphaBlend(eBlendFunc_Zero),
			  mbPolygonOffset(false), mfDepthBias(0), mfSlopeBias(0),
			  mTextureConstantColor(1, 1), mlPreparedFrame(~0u),
			  mbHasLastPipeline(false), mLastPipeline(VK_NULL_HANDLE),
			  mBoundGraphicsPipeline(VK_NULL_HANDLE)
		{
			mvScreenSize = cVector2l(0);
			for(int i = 0; i < kMaxDrawColorBuffers; ++i) mvDrawTargets[i] = i;
			for(int i = 0; i < kMaxTextureUnits; ++i) mpTextures[i] = NULL;
			for(int i = 0; i < eMatrix_LastEnum; ++i) mvMatrices[i] = cMatrixf::Identity;
			for(int i = 0; i < kMaxClipPlanes; ++i)
			{
				mvClipPlanes[i] = cPlanef(0, 0, 0, 0);
				mbClipPlaneActive[i] = false;
			}

			mFrontStencil.compareOp = VK_COMPARE_OP_ALWAYS;
			mFrontStencil.failOp = VK_STENCIL_OP_KEEP;
			mFrontStencil.depthFailOp = VK_STENCIL_OP_KEEP;
			mFrontStencil.passOp = VK_STENCIL_OP_KEEP;
			mFrontStencil.compareMask = ~0u;
			mFrontStencil.writeMask = ~0u;
			mFrontStencil.reference = 0;
			mBackStencil = mFrontStencil;
		}

		SDL_Window* mpWindow;
		cVulkanContext mContext;
		cVector2l mvScreenSize;
		cVector2l mvWindowedSize;
		int mlDisplay;
		int mlBpp;
		int mlMultisampling;
		uint64_t mlKnownSwapchainGeneration;
		uint64_t mlSubmissionGeneration;
		bool mbFullscreen;
		bool mbVsync;
		bool mbAdaptiveVsync;
		float mfGamma;
		bool mbGrab;
		bool mbRendering;
		bool mbFrameResourcesReady;
		bool mbGammaRedirectActive;
		bool mbDefaultTargetNeedsClear;
		cColor mFrameDefaultClearColor;

		iFrameBuffer* mpFrameBuffer;
		cVector2l mvFrameBufferPos;
		cVector2l mvFrameBufferSize;
		int mvDrawTargets[kMaxDrawColorBuffers];
		int mlDrawTargetCount;
		cDepthStencilBufferVulkan* mpScreenDepth;
		cVulkanTexture* mpWhiteTexture;
		cVulkanShader* mpFixedVertexShader;
		cVulkanShader* mpFixedFragmentShader;
		cVulkanProgram* mpFixedProgram;
		cVertexBufferVulkan* mpBoundVertexBuffer;
		iTexture* mpTextures[kMaxTextureUnits];
		unsigned int mlActiveTextureUnit;

		cColor mClearColor;
		float mfClearDepth;
		int mlClearStencil;
		bool mbColorWriteR, mbColorWriteG, mbColorWriteB, mbColorWriteA;
		bool mbDepthWrite;
		bool mbDepthTest;
		eDepthTestFunc mDepthFunc;
		bool mbCull;
		eCullMode mCullMode;
		bool mbAlphaTest;
		eAlphaTestFunc mAlphaFunc;
		float mfAlphaRef;
		bool mbStencil;
		unsigned int mlStencilWriteMask;
		unsigned int mlStencilRef;
		bool mbTwoSidedStencil;
		VkStencilOpState mFrontStencil;
		VkStencilOpState mBackStencil;
		bool mbScissor;
		cVector2l mvScissorPos;
		cVector2l mvScissorSize;
		cPlanef mvClipPlanes[kMaxClipPlanes];
		bool mbClipPlaneActive[kMaxClipPlanes];
		cColor mColor;
		bool mbBlend;
		eBlendFunc mSrcColorBlend, mDstColorBlend;
		eBlendFunc mSrcAlphaBlend, mDstAlphaBlend;
		bool mbPolygonOffset;
		float mfDepthBias;
		float mfSlopeBias;
		cColor mTextureConstantColor;

		cMatrixf mvMatrices[eMatrix_LastEnum];
		std::vector<cMatrixf> mvMatrixStacks[eMatrix_LastEnum];

		std::vector<cImmediateVertex> mvBatchVertices;
		std::vector<unsigned int> mvBatchIndices;
		std::vector<cVector3f> mvBatchExtraTexCoords[kMaxTextureUnits];
		bool mbBatchExtraTexCoordActive[kMaxTextureUnits];

		std::vector<cFrameResources> mvFrameResources;
		cHostRing mDefaultVertexAttributes;
		unsigned int mlPreparedFrame;
		VkDeviceSize mlUniformAlignment;
		std::map<cPipelineKey, VkPipeline> mPipelines;
		bool mbHasLastPipeline;
		cPipelineKey mLastPipelineKey;
		VkPipeline mLastPipeline;
		VkPipeline mBoundGraphicsPipeline;
		cGammaResources mGamma;

		VkVertexInputBindingDescription mImmediateBinding;
		std::vector<VkVertexInputAttributeDescription> mvImmediateAttributes;

		bool CreateHostRing(cLowLevelGraphicsVulkan* apOwner, cHostRing& aRing,
							VkDeviceSize alSize, VkBufferUsageFlags aUsage)
		{
			VkBufferCreateInfo bufferInfo;
			std::memset(&bufferInfo, 0, sizeof(bufferInfo));
			bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
			bufferInfo.size = alSize;
			bufferInfo.usage = aUsage;
			bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
			if(vkCreateBuffer(mContext.GetDevice(), &bufferInfo, NULL, &aRing.mBuffer) != VK_SUCCESS)
				return false;

			VkMemoryRequirements requirements;
			vkGetBufferMemoryRequirements(mContext.GetDevice(), aRing.mBuffer, &requirements);
			const unsigned int memoryType = apOwner->FindMemoryType(requirements.memoryTypeBits,
				VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
			if(memoryType == std::numeric_limits<unsigned int>::max()) return false;

			VkMemoryAllocateInfo allocation;
			std::memset(&allocation, 0, sizeof(allocation));
			allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
			allocation.allocationSize = requirements.size;
			allocation.memoryTypeIndex = memoryType;
			if(vkAllocateMemory(mContext.GetDevice(), &allocation, NULL, &aRing.mMemory) != VK_SUCCESS)
				return false;
			if(vkBindBufferMemory(mContext.GetDevice(), aRing.mBuffer, aRing.mMemory, 0) != VK_SUCCESS)
				return false;
			if(vkMapMemory(mContext.GetDevice(), aRing.mMemory, 0, alSize, 0, &aRing.mpMapped) != VK_SUCCESS)
				return false;
			aRing.mlSize = alSize;
			aRing.mlOffset = 0;
			return true;
		}

		void DestroyHostRing(cHostRing& aRing)
		{
			if(mContext.GetDevice() == VK_NULL_HANDLE) return;
			if(aRing.mpMapped != NULL) vkUnmapMemory(mContext.GetDevice(), aRing.mMemory);
			if(aRing.mBuffer != VK_NULL_HANDLE) vkDestroyBuffer(mContext.GetDevice(), aRing.mBuffer, NULL);
			if(aRing.mMemory != VK_NULL_HANDLE) vkFreeMemory(mContext.GetDevice(), aRing.mMemory, NULL);
			aRing = cHostRing();
		}

		bool BeginRendering(cLowLevelGraphicsVulkan* apOwner,
			tClearFrameBufferFlag aClearFlags = 0);
		void EndRendering(cLowLevelGraphicsVulkan* apOwner, bool abTransitionForSampling);
		cGammaFrameSource* GetCurrentGammaSource();
		const cGammaFrameSource* GetCurrentGammaSource() const;
		bool TransitionGammaImage(VkImageLayout aNewLayout,
			VkPipelineStageFlags aDestinationStage, VkAccessFlags aDestinationAccess);
		bool TransitionDefaultColorTarget(VkImageLayout aNewLayout,
			VkPipelineStageFlags aDestinationStage, VkAccessFlags aDestinationAccess);
		VkImage GetDefaultColorImage() const;
		VkImageView GetDefaultColorImageView() const;
		VkImageLayout GetDefaultColorImageLayout() const;
		bool MaterializeDefaultTargetClear();
		bool CopyRedirectedSourceToSwapchain();
		bool PrepareSampledTextures(cLowLevelGraphicsVulkan* apOwner);
		bool AllocateRing(cHostRing& aRing, VkDeviceSize alSize, VkDeviceSize alAlignment,
					  VkDeviceSize& alOffset, void*& apMapped);
		cVulkanProgram* GetDrawProgram() const;
		void UpdateCompatibilityUniforms(cVulkanProgram* apProgram,
									 bool abHasVertexColor);
		VkPipeline GetOrCreatePipeline(cLowLevelGraphicsVulkan* apOwner,
			cVulkanProgram* apProgram, eVertexBufferDrawType aDrawType,
			const VkVertexInputBindingDescription& aBinding,
			const std::vector<VkVertexInputAttributeDescription>& avAttributes);
		bool BindDrawState(cLowLevelGraphicsVulkan* apOwner,
			cVulkanProgram* apProgram, eVertexBufferDrawType aDrawType,
			const VkVertexInputBindingDescription& aBinding,
			const std::vector<VkVertexInputAttributeDescription>& avAttributes,
			bool abHasVertexColor);
		bool DrawImmediate(cLowLevelGraphicsVulkan* apOwner,
			const std::vector<cImmediateVertex>& avVertices,
			const std::vector<unsigned int>& avIndices,
			eVertexBufferDrawType aDrawType);
		void DrawQuadVertexVector(cLowLevelGraphicsVulkan* apOwner,
			const tVertexVec& avVtx, const cColor* apOverrideColor,
			const float* apOverrideTexZ, const tVector3fVec* apExtraUvs);
		bool CreateGammaResources(cLowLevelGraphicsVulkan* apOwner);
		void DestroyGammaResources();
		bool ApplyGammaPass(cLowLevelGraphicsVulkan* apOwner,
			eVulkanGammaPresentationPath aPath);
	};

	cLowLevelGraphicsVulkan::cLowLevelGraphicsVulkan()
		: mpImpl(hplNew(cImpl, ()))
	{
		for(int i = 0; i < kMaxTextureUnits; ++i)
			mpImpl->mbBatchExtraTexCoordActive[i] = false;
	}

	cLowLevelGraphicsVulkan::~cLowLevelGraphicsVulkan()
	{
		if(mpImpl == NULL) return;
		WaitDeviceIdle();
		VkDevice device = mpImpl->mContext.GetDevice();
		if(device != VK_NULL_HANDLE)
		{
			mpImpl->DestroyGammaResources();
			for(std::map<cPipelineKey, VkPipeline>::iterator it = mpImpl->mPipelines.begin();
				it != mpImpl->mPipelines.end(); ++it)
				vkDestroyPipeline(device, it->second, NULL);
			mpImpl->mPipelines.clear();
			for(size_t i = 0; i < mpImpl->mvFrameResources.size(); ++i)
			{
				cFrameResources& frame = mpImpl->mvFrameResources[i];
				mpImpl->DestroyHostRing(frame.mUniformRing);
				mpImpl->DestroyHostRing(frame.mVertexRing);
				mpImpl->DestroyHostRing(frame.mIndexRing);
				if(frame.mDescriptorPool != VK_NULL_HANDLE)
					vkDestroyDescriptorPool(device, frame.mDescriptorPool, NULL);
			}
			mpImpl->DestroyHostRing(mpImpl->mDefaultVertexAttributes);
		}

		hplDelete(mpImpl->mpFixedProgram);
		hplDelete(mpImpl->mpFixedVertexShader);
		hplDelete(mpImpl->mpFixedFragmentShader);
		hplDelete(mpImpl->mpWhiteTexture);
		hplDelete(mpImpl->mpScreenDepth);
		mpImpl->mContext.Shutdown();
		if(mpImpl->mpWindow != NULL) SDL_DestroyWindow(mpImpl->mpWindow);
		hplDelete(mpImpl);
		mpImpl = NULL;
	}

	void cLowLevelGraphicsVulkan::cImpl::DestroyGammaResources()
	{
		const VkDevice device = mContext.GetDevice();
		if(device != VK_NULL_HANDLE)
		{
			if(mGamma.mPipeline != VK_NULL_HANDLE)
				vkDestroyPipeline(device, mGamma.mPipeline, NULL);
			if(mGamma.mVertexShader != VK_NULL_HANDLE)
				vkDestroyShaderModule(device, mGamma.mVertexShader, NULL);
			if(mGamma.mFragmentShader != VK_NULL_HANDLE)
				vkDestroyShaderModule(device, mGamma.mFragmentShader, NULL);
			if(mGamma.mPipelineLayout != VK_NULL_HANDLE)
				vkDestroyPipelineLayout(device, mGamma.mPipelineLayout, NULL);
			if(mGamma.mDescriptorPool != VK_NULL_HANDLE)
				vkDestroyDescriptorPool(device, mGamma.mDescriptorPool, NULL);
			if(mGamma.mDescriptorSetLayout != VK_NULL_HANDLE)
				vkDestroyDescriptorSetLayout(device, mGamma.mDescriptorSetLayout, NULL);
			if(mGamma.mSampler != VK_NULL_HANDLE)
				vkDestroySampler(device, mGamma.mSampler, NULL);
			for(size_t i = 0; i < mGamma.mvSources.size(); ++i)
			{
				cGammaFrameSource& source = mGamma.mvSources[i];
				if(source.mImageView != VK_NULL_HANDLE)
					vkDestroyImageView(device, source.mImageView, NULL);
				if(source.mImage != VK_NULL_HANDLE)
					vkDestroyImage(device, source.mImage, NULL);
				if(source.mMemory != VK_NULL_HANDLE)
					vkFreeMemory(device, source.mMemory, NULL);
			}
		}
		mGamma = cGammaResources();
	}

	cGammaFrameSource* cLowLevelGraphicsVulkan::cImpl::GetCurrentGammaSource()
	{
		if(!mContext.IsFrameActive()) return NULL;
		const unsigned int index = mContext.GetCurrentFrameIndex();
		return index < mGamma.mvSources.size() ? &mGamma.mvSources[index] : NULL;
	}

	const cGammaFrameSource*
	cLowLevelGraphicsVulkan::cImpl::GetCurrentGammaSource() const
	{
		if(!mContext.IsFrameActive()) return NULL;
		const unsigned int index = mContext.GetCurrentFrameIndex();
		return index < mGamma.mvSources.size() ? &mGamma.mvSources[index] : NULL;
	}

	bool cLowLevelGraphicsVulkan::cImpl::TransitionGammaImage(
		VkImageLayout aNewLayout, VkPipelineStageFlags aDestinationStage,
		VkAccessFlags aDestinationAccess)
	{
		if(!mGamma.mbAvailable || !mContext.IsFrameActive()) return false;
		cGammaFrameSource* pSource = GetCurrentGammaSource();
		if(pSource == NULL || pSource->mImage == VK_NULL_HANDLE) return false;
		VkPipelineStageFlags sourceStage;
		VkAccessFlags sourceAccess;
		VulkanSourceMaskForLayout(pSource->mImageLayout, sourceStage, sourceAccess);
		VkImageMemoryBarrier barrier;
		std::memset(&barrier, 0, sizeof(barrier));
		barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
		barrier.srcAccessMask = sourceAccess;
		barrier.dstAccessMask = aDestinationAccess;
		barrier.oldLayout = pSource->mImageLayout;
		barrier.newLayout = aNewLayout;
		barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier.image = pSource->mImage;
		barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		barrier.subresourceRange.levelCount = 1;
		barrier.subresourceRange.layerCount = 1;
		vkCmdPipelineBarrier(mContext.GetCurrentCommandBuffer(), sourceStage,
			aDestinationStage, 0, 0, NULL, 0, NULL, 1, &barrier);
		pSource->mImageLayout = aNewLayout;
		return true;
	}

	bool cLowLevelGraphicsVulkan::cImpl::TransitionDefaultColorTarget(
		VkImageLayout aNewLayout, VkPipelineStageFlags aDestinationStage,
		VkAccessFlags aDestinationAccess)
	{
		if(mbGammaRedirectActive)
			return TransitionGammaImage(aNewLayout, aDestinationStage,
				aDestinationAccess);
		VkPipelineStageFlags sourceStage;
		VkAccessFlags sourceAccess;
		VulkanSourceMaskForLayout(mContext.GetCurrentSwapchainImageLayout(),
			sourceStage, sourceAccess);
		return mContext.TransitionCurrentSwapchainImage(aNewLayout, sourceStage,
			aDestinationStage, sourceAccess, aDestinationAccess);
	}

	VkImage cLowLevelGraphicsVulkan::cImpl::GetDefaultColorImage() const
	{
		if(!mbGammaRedirectActive) return mContext.GetCurrentSwapchainImage();
		const cGammaFrameSource* pSource = GetCurrentGammaSource();
		return pSource == NULL ? VK_NULL_HANDLE : pSource->mImage;
	}

	VkImageView cLowLevelGraphicsVulkan::cImpl::GetDefaultColorImageView() const
	{
		if(!mbGammaRedirectActive) return mContext.GetCurrentSwapchainImageView();
		const cGammaFrameSource* pSource = GetCurrentGammaSource();
		return pSource == NULL ? VK_NULL_HANDLE : pSource->mImageView;
	}

	VkImageLayout cLowLevelGraphicsVulkan::cImpl::GetDefaultColorImageLayout() const
	{
		if(!mbGammaRedirectActive) return mContext.GetCurrentSwapchainImageLayout();
		const cGammaFrameSource* pSource = GetCurrentGammaSource();
		return pSource == NULL ? VK_IMAGE_LAYOUT_UNDEFINED : pSource->mImageLayout;
	}

	bool cLowLevelGraphicsVulkan::cImpl::MaterializeDefaultTargetClear()
	{
		if(!mbDefaultTargetNeedsClear) return true;
		if(!mContext.IsFrameActive() || mbRendering) return false;
		assert(!mbGammaRedirectActive || (mGamma.mbAvailable &&
			GetCurrentGammaSource() != NULL &&
			mGamma.mFormat == mContext.GetSwapchainFormat() &&
			mGamma.mExtent.width == mContext.GetSwapchainExtent().width &&
			mGamma.mExtent.height == mContext.GetSwapchainExtent().height));
		if(!TransitionDefaultColorTarget(VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
			VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
			VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT)) return false;

		VkRenderingAttachmentInfo colorAttachment;
		std::memset(&colorAttachment, 0, sizeof(colorAttachment));
		colorAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
		colorAttachment.imageView = GetDefaultColorImageView();
		colorAttachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
		colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		colorAttachment.clearValue.color.float32[0] = mFrameDefaultClearColor.r;
		colorAttachment.clearValue.color.float32[1] = mFrameDefaultClearColor.g;
		colorAttachment.clearValue.color.float32[2] = mFrameDefaultClearColor.b;
		colorAttachment.clearValue.color.float32[3] = mFrameDefaultClearColor.a;
		assert(colorAttachment.imageView != VK_NULL_HANDLE);

		VkRenderingInfo renderingInfo;
		std::memset(&renderingInfo, 0, sizeof(renderingInfo));
		renderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
		renderingInfo.renderArea.extent = mContext.GetSwapchainExtent();
		renderingInfo.layerCount = 1;
		renderingInfo.colorAttachmentCount = 1;
		renderingInfo.pColorAttachments = &colorAttachment;
		VkCommandBuffer commandBuffer = mContext.GetCurrentCommandBuffer();
		mContext.CmdBeginRendering(commandBuffer, &renderingInfo);
		mContext.CmdEndRendering(commandBuffer);
		mbDefaultTargetNeedsClear = false;
		mBoundGraphicsPipeline = VK_NULL_HANDLE;
		return true;
	}

	bool cLowLevelGraphicsVulkan::cImpl::CopyRedirectedSourceToSwapchain()
	{
		if(!mbGammaRedirectActive || !mGamma.mbAvailable ||
		   !mContext.IsFrameActive()) return false;
		const cGammaFrameSource* pSource = GetCurrentGammaSource();
		if(pSource == NULL) return false;
		if(mbDefaultTargetNeedsClear && !MaterializeDefaultTargetClear())
			return false;
		if(!TransitionGammaImage(VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
			VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT))
			return false;
		VkPipelineStageFlags sourceStage;
		VkAccessFlags sourceAccess;
		VulkanSourceMaskForLayout(mContext.GetCurrentSwapchainImageLayout(),
			sourceStage, sourceAccess);
		if(!mContext.TransitionCurrentSwapchainImage(
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, sourceStage,
			VK_PIPELINE_STAGE_TRANSFER_BIT, sourceAccess,
			VK_ACCESS_TRANSFER_WRITE_BIT)) return false;

		VkImageCopy copyRegion;
		std::memset(&copyRegion, 0, sizeof(copyRegion));
		copyRegion.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		copyRegion.srcSubresource.layerCount = 1;
		copyRegion.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		copyRegion.dstSubresource.layerCount = 1;
		copyRegion.extent.width = mGamma.mExtent.width;
		copyRegion.extent.height = mGamma.mExtent.height;
		copyRegion.extent.depth = 1;
		vkCmdCopyImage(mContext.GetCurrentCommandBuffer(), pSource->mImage,
			VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
			mContext.GetCurrentSwapchainImage(),
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copyRegion);
		return true;
	}

	bool cLowLevelGraphicsVulkan::cImpl::CreateGammaResources(
		cLowLevelGraphicsVulkan* apOwner)
	{
		DestroyGammaResources();
		mGamma.mbAttempted = true;
		const VkDevice device = mContext.GetDevice();
		if(device == VK_NULL_HANDLE) return false;

		mGamma.mFormat = mContext.GetSwapchainFormat();
		mGamma.mExtent = mContext.GetSwapchainExtent();
		if(mGamma.mFormat == VK_FORMAT_UNDEFINED ||
		   mGamma.mExtent.width == 0 || mGamma.mExtent.height == 0)
			return false;

		VkFormatProperties formatProperties;
		vkGetPhysicalDeviceFormatProperties(mContext.GetPhysicalDevice(),
			mGamma.mFormat, &formatProperties);
		const VkFormatFeatureFlags requiredFormatFeatures =
			VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
			VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
			VK_FORMAT_FEATURE_TRANSFER_SRC_BIT |
			VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
		if((formatProperties.optimalTilingFeatures & requiredFormatFeatures) !=
		   requiredFormatFeatures)
		{
			Warning("[Vulkan] Swapchain format %d cannot back the sampled gamma image "
				"(features 0x%x).\n", (int)mGamma.mFormat,
				(unsigned int)formatProperties.optimalTilingFeatures);
			return false;
		}

		VkImageCreateInfo imageInfo;
		std::memset(&imageInfo, 0, sizeof(imageInfo));
		imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
		imageInfo.imageType = VK_IMAGE_TYPE_2D;
		imageInfo.format = mGamma.mFormat;
		imageInfo.extent.width = mGamma.mExtent.width;
		imageInfo.extent.height = mGamma.mExtent.height;
		imageInfo.extent.depth = 1;
		imageInfo.mipLevels = 1;
		imageInfo.arrayLayers = 1;
		imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
		imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
		imageInfo.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
			VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
			VK_IMAGE_USAGE_TRANSFER_DST_BIT;
		imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
		imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		const unsigned int sourceCount = mContext.GetFramesInFlight();
		if(sourceCount == 0) return false;
		mGamma.mvSources.resize(sourceCount);
		for(unsigned int i = 0; i < sourceCount; ++i)
		{
			cGammaFrameSource& source = mGamma.mvSources[i];
			if(vkCreateImage(device, &imageInfo, NULL, &source.mImage) != VK_SUCCESS)
				return false;

			VkMemoryRequirements memoryRequirements;
			vkGetImageMemoryRequirements(device, source.mImage, &memoryRequirements);
			const unsigned int memoryType = apOwner->FindMemoryType(
				memoryRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
			if(memoryType == std::numeric_limits<unsigned int>::max()) return false;
			VkMemoryAllocateInfo memoryInfo;
			std::memset(&memoryInfo, 0, sizeof(memoryInfo));
			memoryInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
			memoryInfo.allocationSize = memoryRequirements.size;
			memoryInfo.memoryTypeIndex = memoryType;
			if(vkAllocateMemory(device, &memoryInfo, NULL, &source.mMemory) != VK_SUCCESS ||
			   vkBindImageMemory(device, source.mImage, source.mMemory, 0) != VK_SUCCESS)
				return false;

			VkImageViewCreateInfo viewInfo;
			std::memset(&viewInfo, 0, sizeof(viewInfo));
			viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
			viewInfo.image = source.mImage;
			viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
			viewInfo.format = mGamma.mFormat;
			viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
			viewInfo.subresourceRange.levelCount = 1;
			viewInfo.subresourceRange.layerCount = 1;
			if(vkCreateImageView(device, &viewInfo, NULL, &source.mImageView) != VK_SUCCESS)
				return false;
		}

		VkSamplerCreateInfo samplerInfo;
		std::memset(&samplerInfo, 0, sizeof(samplerInfo));
		samplerInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
		samplerInfo.magFilter = VK_FILTER_NEAREST;
		samplerInfo.minFilter = VK_FILTER_NEAREST;
		samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
		samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		samplerInfo.maxLod = 0.0f;
		if(vkCreateSampler(device, &samplerInfo, NULL, &mGamma.mSampler) != VK_SUCCESS)
			return false;

		VkDescriptorSetLayoutBinding descriptorBinding;
		std::memset(&descriptorBinding, 0, sizeof(descriptorBinding));
		descriptorBinding.binding = 0;
		descriptorBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		descriptorBinding.descriptorCount = 1;
		descriptorBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
		VkDescriptorSetLayoutCreateInfo descriptorLayoutInfo;
		std::memset(&descriptorLayoutInfo, 0, sizeof(descriptorLayoutInfo));
		descriptorLayoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
		descriptorLayoutInfo.bindingCount = 1;
		descriptorLayoutInfo.pBindings = &descriptorBinding;
		if(vkCreateDescriptorSetLayout(device, &descriptorLayoutInfo, NULL,
			&mGamma.mDescriptorSetLayout) != VK_SUCCESS) return false;

		VkDescriptorPoolSize poolSize;
		poolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		poolSize.descriptorCount = sourceCount;
		VkDescriptorPoolCreateInfo poolInfo;
		std::memset(&poolInfo, 0, sizeof(poolInfo));
		poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
		poolInfo.maxSets = sourceCount;
		poolInfo.poolSizeCount = 1;
		poolInfo.pPoolSizes = &poolSize;
		if(vkCreateDescriptorPool(device, &poolInfo, NULL,
			&mGamma.mDescriptorPool) != VK_SUCCESS) return false;

		VkDescriptorSetAllocateInfo descriptorAllocateInfo;
		std::memset(&descriptorAllocateInfo, 0, sizeof(descriptorAllocateInfo));
		descriptorAllocateInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
		descriptorAllocateInfo.descriptorPool = mGamma.mDescriptorPool;
		std::vector<VkDescriptorSetLayout> descriptorLayouts(sourceCount,
			mGamma.mDescriptorSetLayout);
		std::vector<VkDescriptorSet> descriptorSets(sourceCount, VK_NULL_HANDLE);
		descriptorAllocateInfo.descriptorSetCount = sourceCount;
		descriptorAllocateInfo.pSetLayouts = &descriptorLayouts[0];
		if(vkAllocateDescriptorSets(device, &descriptorAllocateInfo,
			&descriptorSets[0]) != VK_SUCCESS) return false;

		std::vector<VkDescriptorImageInfo> descriptorImages(sourceCount);
		std::vector<VkWriteDescriptorSet> descriptorWrites(sourceCount);
		for(unsigned int i = 0; i < sourceCount; ++i)
		{
			mGamma.mvSources[i].mDescriptorSet = descriptorSets[i];
			descriptorImages[i].sampler = mGamma.mSampler;
			descriptorImages[i].imageView = mGamma.mvSources[i].mImageView;
			descriptorImages[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
			std::memset(&descriptorWrites[i], 0, sizeof(descriptorWrites[i]));
			descriptorWrites[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			descriptorWrites[i].dstSet = descriptorSets[i];
			descriptorWrites[i].dstBinding = 0;
			descriptorWrites[i].descriptorCount = 1;
			descriptorWrites[i].descriptorType =
				VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			descriptorWrites[i].pImageInfo = &descriptorImages[i];
		}
		vkUpdateDescriptorSets(device, sourceCount, &descriptorWrites[0], 0, NULL);

		VkPushConstantRange gammaPushConstant;
		gammaPushConstant.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
		gammaPushConstant.offset = 0;
		gammaPushConstant.size = sizeof(float);
		VkPipelineLayoutCreateInfo pipelineLayoutInfo;
		std::memset(&pipelineLayoutInfo, 0, sizeof(pipelineLayoutInfo));
		pipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
		pipelineLayoutInfo.setLayoutCount = 1;
		pipelineLayoutInfo.pSetLayouts = &mGamma.mDescriptorSetLayout;
		pipelineLayoutInfo.pushConstantRangeCount = 1;
		pipelineLayoutInfo.pPushConstantRanges = &gammaPushConstant;
		if(vkCreatePipelineLayout(device, &pipelineLayoutInfo, NULL,
			&mGamma.mPipelineLayout) != VK_SUCCESS) return false;

		static const char* gammaVertexSource =
			"#version 450\n"
			"layout(location=0) out vec2 hplGammaTexCoord;\n"
			"void main(){\n"
			" vec2 p = gl_VertexIndex == 0 ? vec2(-1.0,-1.0) : "
			"(gl_VertexIndex == 1 ? vec2(3.0,-1.0) : vec2(-1.0,3.0));\n"
			" gl_Position=vec4(p,0.0,1.0); hplGammaTexCoord=p*0.5+0.5;\n"
			"}\n";
		static const char* gammaFragmentSource =
			"#version 450\n"
			"layout(set=0,binding=0) uniform sampler2D hplGammaSource;\n"
			"layout(push_constant) uniform HplGammaPush { float inverseGamma; } hplGamma;\n"
			"layout(location=0) in vec2 hplGammaTexCoord;\n"
			"layout(location=0) out vec4 hplGammaOutput;\n"
			"void main(){ vec4 c=texture(hplGammaSource,hplGammaTexCoord); "
			"hplGammaOutput=vec4(pow(max(c.rgb,vec3(0.0)),"
			"vec3(hplGamma.inverseGamma)),c.a); }\n";

		std::vector<uint32_t> shaderCode;
		tString shaderDiagnostics;
		if(!cVulkanShaderTranslator::CompileToSpirV(gammaVertexSource, true,
			"HPL Vulkan final gamma vertex", shaderCode, shaderDiagnostics))
		{
			Error("[Vulkan] Could not compile the final gamma vertex shader:\n%s\n",
				shaderDiagnostics.c_str());
			return false;
		}
		VkShaderModuleCreateInfo shaderInfo;
		std::memset(&shaderInfo, 0, sizeof(shaderInfo));
		shaderInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
		shaderInfo.codeSize = shaderCode.size() * sizeof(uint32_t);
		shaderInfo.pCode = shaderCode.empty() ? NULL : &shaderCode[0];
		if(vkCreateShaderModule(device, &shaderInfo, NULL,
			&mGamma.mVertexShader) != VK_SUCCESS) return false;

		shaderCode.clear();
		shaderDiagnostics.clear();
		if(!cVulkanShaderTranslator::CompileToSpirV(gammaFragmentSource, false,
			"HPL Vulkan final gamma fragment", shaderCode, shaderDiagnostics))
		{
			Error("[Vulkan] Could not compile the final gamma fragment shader:\n%s\n",
				shaderDiagnostics.c_str());
			return false;
		}
		shaderInfo.codeSize = shaderCode.size() * sizeof(uint32_t);
		shaderInfo.pCode = shaderCode.empty() ? NULL : &shaderCode[0];
		if(vkCreateShaderModule(device, &shaderInfo, NULL,
			&mGamma.mFragmentShader) != VK_SUCCESS) return false;

		VkPipelineShaderStageCreateInfo shaderStages[2];
		std::memset(shaderStages, 0, sizeof(shaderStages));
		shaderStages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		shaderStages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
		shaderStages[0].module = mGamma.mVertexShader;
		shaderStages[0].pName = "main";
		shaderStages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		shaderStages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
		shaderStages[1].module = mGamma.mFragmentShader;
		shaderStages[1].pName = "main";

		VkPipelineVertexInputStateCreateInfo vertexInput;
		std::memset(&vertexInput, 0, sizeof(vertexInput));
		vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
		VkPipelineInputAssemblyStateCreateInfo inputAssembly;
		std::memset(&inputAssembly, 0, sizeof(inputAssembly));
		inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
		inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
		VkPipelineViewportStateCreateInfo viewportState;
		std::memset(&viewportState, 0, sizeof(viewportState));
		viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
		viewportState.viewportCount = 1;
		viewportState.scissorCount = 1;
		VkPipelineRasterizationStateCreateInfo rasterization;
		std::memset(&rasterization, 0, sizeof(rasterization));
		rasterization.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
		rasterization.polygonMode = VK_POLYGON_MODE_FILL;
		rasterization.cullMode = VK_CULL_MODE_NONE;
		rasterization.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
		rasterization.lineWidth = 1.0f;
		VkPipelineMultisampleStateCreateInfo multisample;
		std::memset(&multisample, 0, sizeof(multisample));
		multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
		multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
		VkPipelineDepthStencilStateCreateInfo depthStencil;
		std::memset(&depthStencil, 0, sizeof(depthStencil));
		depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
		VkPipelineColorBlendAttachmentState blendAttachment;
		std::memset(&blendAttachment, 0, sizeof(blendAttachment));
		blendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT |
			VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
		VkPipelineColorBlendStateCreateInfo blendState;
		std::memset(&blendState, 0, sizeof(blendState));
		blendState.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
		blendState.attachmentCount = 1;
		blendState.pAttachments = &blendAttachment;
		const VkDynamicState dynamicStates[2] = {
			VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR
		};
		VkPipelineDynamicStateCreateInfo dynamicState;
		std::memset(&dynamicState, 0, sizeof(dynamicState));
		dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
		dynamicState.dynamicStateCount = 2;
		dynamicState.pDynamicStates = dynamicStates;
		VkPipelineRenderingCreateInfo renderingInfo;
		std::memset(&renderingInfo, 0, sizeof(renderingInfo));
		renderingInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
		renderingInfo.colorAttachmentCount = 1;
		renderingInfo.pColorAttachmentFormats = &mGamma.mFormat;
		VkGraphicsPipelineCreateInfo pipelineInfo;
		std::memset(&pipelineInfo, 0, sizeof(pipelineInfo));
		pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
		pipelineInfo.pNext = &renderingInfo;
		pipelineInfo.stageCount = 2;
		pipelineInfo.pStages = shaderStages;
		pipelineInfo.pVertexInputState = &vertexInput;
		pipelineInfo.pInputAssemblyState = &inputAssembly;
		pipelineInfo.pViewportState = &viewportState;
		pipelineInfo.pRasterizationState = &rasterization;
		pipelineInfo.pMultisampleState = &multisample;
		pipelineInfo.pDepthStencilState = &depthStencil;
		pipelineInfo.pColorBlendState = &blendState;
		pipelineInfo.pDynamicState = &dynamicState;
		pipelineInfo.layout = mGamma.mPipelineLayout;
		if(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &pipelineInfo,
			NULL, &mGamma.mPipeline) != VK_SUCCESS) return false;

		mGamma.mbAvailable = true;
		assert(mGamma.mvSources.size() == mContext.GetFramesInFlight());
		for(size_t i = 0; i < mGamma.mvSources.size(); ++i)
			assert(mGamma.mvSources[i].mImage != VK_NULL_HANDLE &&
				mGamma.mvSources[i].mDescriptorSet != VK_NULL_HANDLE);
		Log(" [Vulkan] Final gamma pass ready at %ux%u with %u frame sources "
			"(live range 0.30-2.00).\n", mGamma.mExtent.width,
			mGamma.mExtent.height, sourceCount);
		return true;
	}

	bool cLowLevelGraphicsVulkan::cImpl::ApplyGammaPass(
		cLowLevelGraphicsVulkan*, eVulkanGammaPresentationPath aPath)
	{
		if(aPath == eVulkanGammaPresentationPath_None ||
		   !mGamma.mbAvailable || !mContext.IsFrameActive()) return false;
		cGammaFrameSource* pSource = GetCurrentGammaSource();
		if(pSource == NULL || pSource->mImage == VK_NULL_HANDLE ||
		   pSource->mDescriptorSet == VK_NULL_HANDLE) return false;
		const bool copySwapchain =
			aPath == eVulkanGammaPresentationPath_CopySwapchain;
		if(copySwapchain &&
		   (mContext.GetSwapchainImageUsage() & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) == 0)
			return false;
		assert(copySwapchain ? !mbGammaRedirectActive : mbGammaRedirectActive);
		const VkExtent2D extent = mContext.GetSwapchainExtent();
		if(mContext.GetSwapchainFormat() != mGamma.mFormat ||
		   extent.width != mGamma.mExtent.width || extent.height != mGamma.mExtent.height)
		{
			if(!mGamma.mbExtentMismatchReported)
			{
				Warning("[Vulkan] Skipping gamma after an unsupported live swapchain "
					"change (%ux%u format %d; gamma image is %ux%u format %d).\n",
					extent.width, extent.height, (int)mContext.GetSwapchainFormat(),
					mGamma.mExtent.width, mGamma.mExtent.height, (int)mGamma.mFormat);
				mGamma.mbExtentMismatchReported = true;
			}
			return false;
		}

		VkCommandBuffer commandBuffer = mContext.GetCurrentCommandBuffer();
		if(commandBuffer == VK_NULL_HANDLE) return false;
		if(copySwapchain)
		{
			VkPipelineStageFlags swapchainSourceStage;
			VkAccessFlags swapchainSourceAccess;
			VulkanSourceMaskForLayout(mContext.GetCurrentSwapchainImageLayout(),
				swapchainSourceStage, swapchainSourceAccess);
			if(!mContext.TransitionCurrentSwapchainImage(
				VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, swapchainSourceStage,
				VK_PIPELINE_STAGE_TRANSFER_BIT, swapchainSourceAccess,
				VK_ACCESS_TRANSFER_READ_BIT) ||
			   !TransitionGammaImage(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
				VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT))
				return false;

			VkImageCopy copyRegion;
			std::memset(&copyRegion, 0, sizeof(copyRegion));
			copyRegion.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
			copyRegion.srcSubresource.layerCount = 1;
			copyRegion.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
			copyRegion.dstSubresource.layerCount = 1;
			copyRegion.extent.width = extent.width;
			copyRegion.extent.height = extent.height;
			copyRegion.extent.depth = 1;
			vkCmdCopyImage(commandBuffer, mContext.GetCurrentSwapchainImage(),
				VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, pSource->mImage,
				VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copyRegion);
		}
		else if(mbDefaultTargetNeedsClear && !MaterializeDefaultTargetClear())
		{
			return false;
		}

		if(!TransitionGammaImage(VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
			VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT))
			return false;
		VkPipelineStageFlags swapchainSourceStage;
		VkAccessFlags swapchainSourceAccess;
		VulkanSourceMaskForLayout(mContext.GetCurrentSwapchainImageLayout(),
			swapchainSourceStage, swapchainSourceAccess);
		if(!mContext.TransitionCurrentSwapchainImage(
			VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, swapchainSourceStage,
			VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, swapchainSourceAccess,
			VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT)) return false;

		VkRenderingAttachmentInfo colorAttachment;
		std::memset(&colorAttachment, 0, sizeof(colorAttachment));
		colorAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
		colorAttachment.imageView = mContext.GetCurrentSwapchainImageView();
		colorAttachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
		colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		VkRenderingInfo renderingInfo;
		std::memset(&renderingInfo, 0, sizeof(renderingInfo));
		renderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
		renderingInfo.renderArea.extent = extent;
		renderingInfo.layerCount = 1;
		renderingInfo.colorAttachmentCount = 1;
		renderingInfo.pColorAttachments = &colorAttachment;
		mContext.CmdBeginRendering(commandBuffer, &renderingInfo);

		vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
			mGamma.mPipeline);
		vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
			mGamma.mPipelineLayout, 0, 1, &pSource->mDescriptorSet, 0, NULL);
		const float gamma = std::max(0.3f, std::min(2.0f, mfGamma));
		const float inverseGamma = 1.0f / gamma;
		vkCmdPushConstants(commandBuffer, mGamma.mPipelineLayout,
			VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(inverseGamma), &inverseGamma);
		VkViewport viewport;
		viewport.x = 0.0f;
		viewport.y = 0.0f;
		viewport.width = (float)extent.width;
		viewport.height = (float)extent.height;
		viewport.minDepth = 0.0f;
		viewport.maxDepth = 1.0f;
		vkCmdSetViewport(commandBuffer, 0, 1, &viewport);
		VkRect2D scissor;
		std::memset(&scissor, 0, sizeof(scissor));
		scissor.extent = extent;
		vkCmdSetScissor(commandBuffer, 0, 1, &scissor);
		vkCmdDraw(commandBuffer, 3, 1, 0, 0);
		mContext.CmdEndRendering(commandBuffer);
		return true;
	}

	bool cLowLevelGraphicsVulkan::Init(int alWidth, int alHeight, int alDisplay, int alBpp,
		int abFullscreen, int alMultisampling, eGpuProgramFormat,
		const tString& asWindowCaption, const cVector2l& avWindowPos)
	{
		mpImpl->mvWindowedSize = cVector2l(
			alWidth > 0 ? alWidth : 800, alHeight > 0 ? alHeight : 600);
		mpImpl->mlDisplay = alDisplay;
		mpImpl->mlBpp = alBpp;
		mpImpl->mlMultisampling = std::max(0, alMultisampling);
		mpImpl->mbFullscreen = false;

		// Keep the startup window non-resizable: user-selected live mode changes go
		// through SetDisplayMode, which provides a frame boundary and lets cGraphics
		// rebuild every screen-sized renderer and post-effect resource atomically.
		const cSDLWindowStartupMode startupMode = ResolveSDLWindowStartupMode(
			alWidth, alHeight, alDisplay, abFullscreen != 0);
		mpImpl->mlDisplay = startupMode.mlDisplay;
		const Uint32 flags = SDL_WINDOW_VULKAN | SDL_WINDOW_SHOWN;
		const int x = avWindowPos.x >= 0 ? avWindowPos.x
			: SDL_WINDOWPOS_CENTERED_DISPLAY(startupMode.mlDisplay);
		const int y = avWindowPos.y >= 0 ? avWindowPos.y
			: SDL_WINDOWPOS_CENTERED_DISPLAY(startupMode.mlDisplay);
		Log(" Setting native Vulkan video mode: requested %d x %d, startup %d x %d - %d bpp%s\n",
			alWidth, alHeight, startupMode.mlWidth, startupMode.mlHeight, alBpp,
			startupMode.mbDesktopFullscreen ? " (desktop fullscreen)" : "");
		mpImpl->mpWindow = SDL_CreateWindow(asWindowCaption.c_str(), x, y,
			startupMode.mlWidth, startupMode.mlHeight, flags);
		if(mpImpl->mpWindow == NULL)
		{
			Error("Unable to create the SDL Vulkan window: %s\n", SDL_GetError());
			return false;
		}
		ApplyRegisteredSDLWindowIcon(mpImpl->mpWindow);

		// Creating a configured windowed xdg_toplevel first avoids depending on
		// KWin's initial 0x0 fullscreen configure path. Promote it only after SDL
		// has completed that initial configure. If fullscreen is rejected, the
		// resolved desktop dimensions above form a usable native-sized fallback.
		SDL_ClearError();
		if(!ApplySDLWindowStartupFullscreen(mpImpl->mpWindow, startupMode))
		{
			const char* pError = SDL_GetError();
			Warning("Could not enter the requested startup fullscreen mode%s%s; "
				"continuing with the native-sized window fallback.\n",
				pError != NULL && pError[0] != '\0' ? ": " : "",
				pError != NULL ? pError : "");
			SDL_ClearError();
			if(SDLWindowFullscreenActive(mpImpl->mpWindow))
				SDL_SetWindowFullscreen(mpImpl->mpWindow, 0);
			SDL_SetWindowSize(mpImpl->mpWindow, startupMode.mlWidth, startupMode.mlHeight);
		}
		mpImpl->mbFullscreen = SDLWindowFullscreenActive(mpImpl->mpWindow);
		if(!mpImpl->mbFullscreen)
		{
			int windowWidth = 0;
			int windowHeight = 0;
			SDL_GetWindowSize(mpImpl->mpWindow, &windowWidth, &windowHeight);
			if(windowWidth > 0 && windowHeight > 0)
				mpImpl->mvWindowedSize = cVector2l(windowWidth, windowHeight);
		}

		int drawableWidth = 0;
		int drawableHeight = 0;
		const int expectedFullscreenWidth =
			mpImpl->mbFullscreen && startupMode.mbDesktopFullscreen
				? startupMode.mlDesktopWidth : 0;
		const int expectedFullscreenHeight =
			mpImpl->mbFullscreen && startupMode.mbDesktopFullscreen
				? startupMode.mlDesktopHeight : 0;
		if(!WaitForVulkanDrawable(mpImpl->mpWindow, drawableWidth, drawableHeight,
			expectedFullscreenWidth, expectedFullscreenHeight))
		{
			// A renderer initialized against a deferred 0x0 drawable used to
			// allocate its permanent screen-sized resources at 1x1. Prefer a
			// recoverable native-sized window over that invalid partial startup.
			if(mpImpl->mbFullscreen)
			{
				Warning("The compositor did not configure a fullscreen Vulkan drawable; "
					"retrying as a native-sized window.\n");
				SDL_SetWindowFullscreen(mpImpl->mpWindow, 0);
				SDL_SetWindowSize(mpImpl->mpWindow, startupMode.mlWidth, startupMode.mlHeight);
				mpImpl->mbFullscreen = false;
			}
			if(!WaitForVulkanDrawable(mpImpl->mpWindow, drawableWidth, drawableHeight))
			{
				Error("The SDL Vulkan window did not produce a usable drawable (%dx%d).\n",
					drawableWidth, drawableHeight);
				return false;
			}
		}
		Log(" SDL Vulkan drawable configured: %d x %d%s.\n",
			drawableWidth, drawableHeight,
			mpImpl->mbFullscreen ? " fullscreen" : " windowed");

		cVulkanContextCreateInfo contextInfo;
		contextInfo.mpApplicationName = "Amnesia: The Dark Descent";
		contextInfo.mlFramesInFlight = 3;
		contextInfo.mbRequireWayland = SDLVideoDriverIsWayland();
		const char* pValidation = getenv("HPL2_VULKAN_VALIDATION");
		contextInfo.mbEnableValidation = pValidation != NULL && strcmp(pValidation, "0") != 0;
		if(!mpImpl->mContext.Init(mpImpl->mpWindow, contextInfo)) return false;
		if(!mpImpl->mContext.HasSwapchain())
		{
			// The drawable was valid immediately above, so a deferred swapchain
			// should only be a transient configure race. Give SDL one more event
			// pump and retry, but never publish a fabricated 1x1 screen extent.
			if(!WaitForVulkanDrawable(mpImpl->mpWindow, drawableWidth, drawableHeight,
				expectedFullscreenWidth, expectedFullscreenHeight) ||
			   !mpImpl->mContext.RecreateSwapchain() ||
			   !mpImpl->mContext.HasSwapchain())
			{
				Error("Vulkan startup could not create a swapchain for the configured drawable.\n");
				return false;
			}
		}

		const VkExtent2D extent = mpImpl->mContext.GetSwapchainExtent();
		mpImpl->mvScreenSize = cVector2l((int)extent.width, (int)extent.height);
		if(mpImpl->mvScreenSize.x <= 0 || mpImpl->mvScreenSize.y <= 0)
		{
			Error("Vulkan returned an invalid startup swapchain extent (%dx%d).\n",
				mpImpl->mvScreenSize.x, mpImpl->mvScreenSize.y);
			return false;
		}

		VkPhysicalDeviceProperties properties;
		vkGetPhysicalDeviceProperties(mpImpl->mContext.GetPhysicalDevice(), &properties);
		mpImpl->mlUniformAlignment = std::max<VkDeviceSize>(16,
			properties.limits.minUniformBufferOffsetAlignment);

		mpImpl->mvFrameResources.resize(mpImpl->mContext.GetFramesInFlight());
		for(size_t i = 0; i < mpImpl->mvFrameResources.size(); ++i)
		{
			cFrameResources& frame = mpImpl->mvFrameResources[i];
			VkDescriptorPoolSize poolSizes[2];
			poolSizes[0].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
			poolSizes[0].descriptorCount = glMaxDescriptorSetsPerFrame;
			poolSizes[1].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			poolSizes[1].descriptorCount = glMaxDescriptorSetsPerFrame * kMaxTextureUnits;
			VkDescriptorPoolCreateInfo poolInfo;
			std::memset(&poolInfo, 0, sizeof(poolInfo));
			poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
			poolInfo.maxSets = glMaxDescriptorSetsPerFrame;
			poolInfo.poolSizeCount = 2;
			poolInfo.pPoolSizes = poolSizes;
			if(vkCreateDescriptorPool(GetVulkanDevice(), &poolInfo, NULL, &frame.mDescriptorPool) != VK_SUCCESS ||
			   !mpImpl->CreateHostRing(this, frame.mUniformRing, glUniformRingSize,
					VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT) ||
			   !mpImpl->CreateHostRing(this, frame.mVertexRing, glImmediateVertexRingSize,
					VK_BUFFER_USAGE_VERTEX_BUFFER_BIT) ||
			   !mpImpl->CreateHostRing(this, frame.mIndexRing, glImmediateIndexRingSize,
					VK_BUFFER_USAGE_INDEX_BUFFER_BIT))
			{
				Error("Could not create Vulkan per-frame upload resources.\n");
				return false;
			}
		}
		mpImpl->mbFrameResourcesReady = true;

		if(!mpImpl->CreateHostRing(this, mpImpl->mDefaultVertexAttributes,
			sizeof(cDefaultVertexAttributes), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT))
		{
			Error("Could not create Vulkan default vertex-attribute buffer.\n");
			return false;
		}
		const cDefaultVertexAttributes defaultVertexAttributes;
		std::memcpy(mpImpl->mDefaultVertexAttributes.mpMapped,
			&defaultVertexAttributes, sizeof(defaultVertexAttributes));

		mpImpl->mImmediateBinding.binding = 0;
		mpImpl->mImmediateBinding.stride = sizeof(cImmediateVertex);
		mpImpl->mImmediateBinding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
		const struct { unsigned int location; VkFormat format; size_t offset; } attributes[] = {
			{0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(cImmediateVertex, mvPosition)},
			{1, VK_FORMAT_R32G32B32_SFLOAT, offsetof(cImmediateVertex, mvNormal)},
			{2, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(cImmediateVertex, mvColor0)},
			{3, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(cImmediateVertex, mvColor1)},
			{4, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(cImmediateVertex, mvTexCoord[0])},
			{5, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(cImmediateVertex, mvTexCoord[1])},
			{6, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(cImmediateVertex, mvTexCoord[2])},
			{7, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(cImmediateVertex, mvTexCoord[3])}
		};
		for(size_t i = 0; i < sizeof(attributes) / sizeof(attributes[0]); ++i)
		{
			VkVertexInputAttributeDescription attribute;
			attribute.location = attributes[i].location;
			attribute.binding = 0;
			attribute.format = attributes[i].format;
			attribute.offset = (unsigned int)attributes[i].offset;
			mpImpl->mvImmediateAttributes.push_back(attribute);
		}

		mpImpl->mpScreenDepth = hplNew(cDepthStencilBufferVulkan,
			(this, mpImpl->mvScreenSize, 24, 8));
		mpImpl->mpWhiteTexture = hplNew(cVulkanTexture,
			("__hpl_vulkan_white", eTextureType_2D, eTextureUsage_Normal, this));
		unsigned char white[] = {255, 255, 255, 255};
		if(!mpImpl->mpWhiteTexture->CreateFromRawData(cVector3l(1, 1, 1),
				ePixelFormat_RGBA, white))
		{
			Error("Could not create Vulkan fallback white texture.\n");
			return false;
		}

		static const char* fixedVertexSource =
			"#version 120\n"
			"varying vec4 hplFixedVertexColor;\n"
			"void main(){ gl_Position=ftransform(); gl_TexCoord[0]=gl_MultiTexCoord0; "
			"hplFixedVertexColor=gl_Color; }\n";
		static const char* fixedFragmentSource =
			"#version 120\n"
			"uniform sampler2D hplFixedTexture;\n"
			"uniform vec4 hplFixedTexCoordScale;\n"
			"varying vec4 hplFixedVertexColor;\n"
			"void main(){ gl_FragColor=texture2D(hplFixedTexture,"
			"gl_TexCoord[0].xy * hplFixedTexCoordScale.xy) * "
			"hplFixedVertexColor * hplFixedColor; }\n";
		mpImpl->mpFixedVertexShader = hplNew(cVulkanShader,
			("__hpl_fixed_vertex", eGpuShaderType_Vertex, this));
		mpImpl->mpFixedFragmentShader = hplNew(cVulkanShader,
			("__hpl_fixed_fragment", eGpuShaderType_Fragment, this));
		mpImpl->mpFixedFragmentShader->AddSamplerUnit("hplFixedTexture", 0);
		mpImpl->mpFixedProgram = hplNew(cVulkanProgram,
			("__hpl_fixed_program", GetVulkanDevice(), this));
		mpImpl->mpFixedProgram->SetAutoDestroyShaders(false);
		if(!mpImpl->mpFixedVertexShader->CreateFromString(fixedVertexSource) ||
		   !mpImpl->mpFixedFragmentShader->CreateFromString(fixedFragmentSource)) return false;
		mpImpl->mpFixedProgram->SetShader(eGpuShaderType_Vertex, mpImpl->mpFixedVertexShader);
		mpImpl->mpFixedProgram->SetShader(eGpuShaderType_Fragment, mpImpl->mpFixedFragmentShader);
		if(!mpImpl->mpFixedProgram->Link()) return false;

		if(!mpImpl->CreateGammaResources(this))
		{
			mpImpl->DestroyGammaResources();
			mpImpl->mGamma.mbAttempted = true;
			mpImpl->mGamma.mbFailureReported = true;
			Warning("[Vulkan] Final gamma resources are unavailable; gamma 1.00 will "
				"remain neutral, but other gamma values cannot be displayed.\n");
		}
		mpImpl->mlKnownSwapchainGeneration =
			mpImpl->mContext.GetSwapchainGeneration();

		ShowCursor(false);
		Log(" [Vulkan] Native %s renderer initialized at %dx%d.\n",
			mpImpl->mContext.IsWayland() ? "Wayland" : "platform",
			mpImpl->mvScreenSize.x, mpImpl->mvScreenSize.y);
		return true;
	}

	eGpuProgramFormat cLowLevelGraphicsVulkan::GetGpuProgramFormat()
	{
		return eGpuProgramFormat_GLSL;
	}

	int cLowLevelGraphicsVulkan::GetCaps(eGraphicCaps aType)
	{
		// HPL consumes occlusion results while it is still recording the frame.
		// Vulkan cannot make those results visible without a submit/wait; answer
		// this backend-constant capability before querying physical-device state.
		if(aType == eGraphicCaps_NonBlockingOcclusionQueries) return 0;

		VkPhysicalDeviceProperties properties;
		vkGetPhysicalDeviceProperties(GetVulkanPhysicalDevice(), &properties);
		VkPhysicalDeviceFeatures features;
		vkGetPhysicalDeviceFeatures(GetVulkanPhysicalDevice(), &features);
		switch(aType)
		{
		case eGraphicCaps_TextureTargetRectangle:
		case eGraphicCaps_VertexBufferObject:
		case eGraphicCaps_TwoSideStencil:
		case eGraphicCaps_Multisampling:
		case eGraphicCaps_AutoGenerateMipMaps:
		case eGraphicCaps_RenderToTexture:
		case eGraphicCaps_PackedDepthStencil:
		case eGraphicCaps_TextureFloat:
		case eGraphicCaps_PolygonOffset:
		case eGraphicCaps_ShaderModel_2:
		case eGraphicCaps_ShaderModel_3: return 1;
		case eGraphicCaps_TextureCompression:
		case eGraphicCaps_TextureCompression_DXTC:
			return features.textureCompressionBC == VK_TRUE ? 1 : 0;
		case eGraphicCaps_AnisotropicFiltering:
			return features.samplerAnisotropy == VK_TRUE ? 1 : 0;
		case eGraphicCaps_ShaderModel_4: return mbForceShaderModel3And4Off ? 0 : 1;
		case eGraphicCaps_MaxTextureImageUnits:
		case eGraphicCaps_MaxTextureCoordUnits: return kMaxTextureUnits;
		case eGraphicCaps_MaxUserClipPlanes: return 4;
		case eGraphicCaps_MaxAnisotropicFiltering:
			return features.samplerAnisotropy == VK_TRUE
				? (int)properties.limits.maxSamplerAnisotropy : 1;
		case eGraphicCaps_MaxDrawBuffers:
		case eGraphicCaps_MaxColorRenderTargets:
			return std::min<int>(kMaxDrawColorBuffers, properties.limits.maxColorAttachments);
		case eGraphicCaps_RenderTargetTextureYOriginTop: return 1;
		case eGraphicCaps_OGL_ATIFragmentShader: return 0;
		default: return 0;
		}
	}

	void cLowLevelGraphicsVulkan::ShowCursor(bool abX)
	{
		SDL_ShowCursor(abX ? SDL_ENABLE : SDL_DISABLE);
	}

	void cLowLevelGraphicsVulkan::SetWindowGrab(bool abX)
	{
		mpImpl->mbGrab = abX;
		if(mpImpl->mpWindow != NULL)
			SDL_SetWindowGrab(mpImpl->mpWindow, abX ? SDL_TRUE : SDL_FALSE);
	}

	void cLowLevelGraphicsVulkan::SetRelativeMouse(bool abX)
	{
		if(SDL_SetRelativeMouseMode(abX ? SDL_TRUE : SDL_FALSE) < 0)
			Warning("Could not %s Vulkan-window relative mouse mode: %s\n",
				abX ? "enable" : "disable", SDL_GetError());
	}

	void cLowLevelGraphicsVulkan::SetWindowCaption(const tString& asName)
	{
		if(mpImpl->mpWindow != NULL) SDL_SetWindowTitle(mpImpl->mpWindow, asName.c_str());
	}

	bool cLowLevelGraphicsVulkan::GetWindowMouseFocus()
	{
		return mpImpl->mpWindow != NULL &&
			(SDL_GetWindowFlags(mpImpl->mpWindow) & SDL_WINDOW_MOUSE_FOCUS) != 0;
	}

	bool cLowLevelGraphicsVulkan::GetWindowInputFocus()
	{
		return mpImpl->mpWindow != NULL &&
			(SDL_GetWindowFlags(mpImpl->mpWindow) & SDL_WINDOW_INPUT_FOCUS) != 0;
	}

	bool cLowLevelGraphicsVulkan::GetWindowIsVisible()
	{
		return mpImpl->mpWindow != NULL &&
			(SDL_GetWindowFlags(mpImpl->mpWindow) & SDL_WINDOW_SHOWN) != 0;
	}

	int cLowLevelGraphicsVulkan::GetMultisampling() { return mpImpl->mlMultisampling; }
	cVector2f cLowLevelGraphicsVulkan::GetScreenSizeFloat()
	{
		return cVector2f((float)mpImpl->mvScreenSize.x, (float)mpImpl->mvScreenSize.y);
	}
	const cVector2l& cLowLevelGraphicsVulkan::GetScreenSizeInt() { return mpImpl->mvScreenSize; }
	bool cLowLevelGraphicsVulkan::GetFullscreenModeActive() { return mpImpl->mbFullscreen; }

	bool cLowLevelGraphicsVulkan::SynchronizeSwapchainResources()
	{
		const uint64_t generation = mpImpl->mContext.GetSwapchainGeneration();
		if(generation == 0 || !mpImpl->mContext.HasSwapchain()) return false;
		if(generation == mpImpl->mlKnownSwapchainGeneration) return true;

		const VkExtent2D extent = mpImpl->mContext.GetSwapchainExtent();
		if(extent.width == 0 || extent.height == 0 ||
		   extent.width > (unsigned int)std::numeric_limits<int>::max() ||
		   extent.height > (unsigned int)std::numeric_limits<int>::max())
		{
			Error("[Vulkan] Refusing invalid replacement swapchain extent %ux%u.\n",
				extent.width, extent.height);
			return false;
		}

		const cVector2l oldSize = mpImpl->mvScreenSize;
		const cVector2l newSize((int)extent.width, (int)extent.height);
		const bool sizeChanged = oldSize.x != newSize.x || oldSize.y != newSize.y;
		if(sizeChanged)
		{
			cDepthStencilBufferVulkan* pNewScreenDepth =
				hplNew(cDepthStencilBufferVulkan, (this, newSize, 24, 8));
			if(pNewScreenDepth == NULL || !pNewScreenDepth->IsValid())
			{
				hplDelete(pNewScreenDepth);
				Error("[Vulkan] Could not create the %dx%d screen depth/stencil "
					"attachment for the new display mode.\n", newSize.x, newSize.y);
				return false;
			}

			mpImpl->mContext.WaitIdle();
			cDepthStencilBufferVulkan* pOldScreenDepth = mpImpl->mpScreenDepth;
			mpImpl->mpScreenDepth = pNewScreenDepth;
			hplDelete(pOldScreenDepth);
		}

		const bool gammaDescriptionChanged =
			mpImpl->mGamma.mFormat != mpImpl->mContext.GetSwapchainFormat() ||
			mpImpl->mGamma.mExtent.width != extent.width ||
			mpImpl->mGamma.mExtent.height != extent.height;
		const bool gammaResourcesChanged = gammaDescriptionChanged;
		if(gammaResourcesChanged)
		{
			mpImpl->mContext.WaitIdle();
			if(!mpImpl->CreateGammaResources(this))
			{
				mpImpl->DestroyGammaResources();
				mpImpl->mGamma.mbAttempted = true;
				mpImpl->mGamma.mbFailureReported = true;
				Warning("[Vulkan] Gamma resources could not be rebuilt for the "
					"%dx%d display mode; presenting with neutral output gamma.\n",
					newSize.x, newSize.y);
			}
		}

		mpImpl->mvScreenSize = newSize;
		if(sizeChanged)
		{
			if(mpImpl->mvScissorSize.x == oldSize.x &&
			   mpImpl->mvScissorSize.y == oldSize.y)
				mpImpl->mvScissorSize = newSize;
			if(mpImpl->mpFrameBuffer == NULL)
			{
				mpImpl->mvFrameBufferPos = cVector2l(0, 0);
				mpImpl->mvFrameBufferSize = cVector2l(-1, -1);
			}
		}

		mpImpl->mbFullscreen = SDLWindowFullscreenActive(mpImpl->mpWindow);
		const int actualDisplay = SDL_GetWindowDisplayIndex(mpImpl->mpWindow);
		if(actualDisplay >= 0) mpImpl->mlDisplay = actualDisplay;
		if(!mpImpl->mbFullscreen)
		{
			int windowWidth = 0;
			int windowHeight = 0;
			SDL_GetWindowSize(mpImpl->mpWindow, &windowWidth, &windowHeight);
			if(windowWidth > 0 && windowHeight > 0)
				mpImpl->mvWindowedSize = cVector2l(windowWidth, windowHeight);
		}
		mpImpl->mlKnownSwapchainGeneration = generation;
		return true;
	}

	bool cLowLevelGraphicsVulkan::PresentActiveFrame()
	{
		if(!mpImpl->mContext.IsFrameActive())
			return SynchronizeSwapchainResources();

		mpImpl->EndRendering(this, true);
		if(mpImpl->mbDefaultTargetNeedsClear &&
		   !mpImpl->MaterializeDefaultTargetClear())
		{
			Error("[Vulkan] Could not materialize the default-target clear before present.\n");
			return false;
		}
		const eVulkanGammaPresentationPath gammaPath =
			VulkanChooseGammaPresentationPath(mpImpl->mbGammaRedirectActive,
				mpImpl->mfGamma, mpImpl->mGamma.mbAvailable,
				(mpImpl->mContext.GetSwapchainImageUsage() &
					VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0);
		if(gammaPath != eVulkanGammaPresentationPath_None &&
		   !mpImpl->ApplyGammaPass(this, gammaPath))
		{
			if(!mpImpl->mbGammaRedirectActive ||
			   !mpImpl->CopyRedirectedSourceToSwapchain())
			{
				Error("[Vulkan] The final gamma pass and safe presentation fallback both failed.\n");
				return false;
			}
			if(!mpImpl->mGamma.mbFailureReported)
			{
				Warning("[Vulkan] The final gamma pass could not be recorded; "
					"presenting this frame without gamma correction.\n");
				mpImpl->mGamma.mbFailureReported = true;
			}
		}
		else if(gammaPath == eVulkanGammaPresentationPath_None &&
			VulkanGammaCorrectionRequired(mpImpl->mfGamma) &&
			!mpImpl->mGamma.mbFailureReported)
		{
			Warning("[Vulkan] Gamma correction is unavailable for this frame; "
				"presenting neutral output.\n");
			mpImpl->mGamma.mbFailureReported = true;
		}
		const bool presented = mpImpl->mContext.EndFrameAndPresent();
		if(presented) ++mpImpl->mlSubmissionGeneration;
		mpImpl->mBoundGraphicsPipeline = VK_NULL_HANDLE;
		mpImpl->mlPreparedFrame = ~0u;
		mpImpl->mbGammaRedirectActive = false;
		mpImpl->mbDefaultTargetNeedsClear = false;
		if(!presented) return false;
		return SynchronizeSwapchainResources();
	}

	bool cLowLevelGraphicsVulkan::SetDisplayMode(const cVideoMode& aVideoMode,
		bool abFullscreen)
	{
		if(mpImpl->mpWindow == NULL || !mpImpl->mContext.HasSwapchain())
		{
			Error("[Vulkan] Cannot change display mode before window initialization.\n");
			return false;
		}

		// cGraphics normally arrives here after WaitAndFinishRendering(), whose
		// partial flush intentionally retains the acquired image. Present that
		// image before changing the WSI objects so its acquire semaphore and image
		// ownership have a normal frame boundary.
		if(!PresentActiveFrame())
		{
			Error("[Vulkan] Could not finish the active frame before changing mode.\n");
			return false;
		}
		mpImpl->mContext.WaitIdle();

		const bool oldFullscreen = SDLWindowFullscreenActive(mpImpl->mpWindow);
		const Uint32 oldWindowFlags = SDL_GetWindowFlags(mpImpl->mpWindow);
		const bool oldDesktopFullscreen = oldFullscreen &&
			(oldWindowFlags & SDL_WINDOW_FULLSCREEN_DESKTOP) ==
				SDL_WINDOW_FULLSCREEN_DESKTOP;
		const int oldDisplay = mpImpl->mlDisplay;
		const cVector2l oldScreenSize = mpImpl->mvScreenSize;
		cVector2l oldWindowedSize = mpImpl->mvWindowedSize;
		if(!oldFullscreen)
		{
			int windowWidth = 0;
			int windowHeight = 0;
			SDL_GetWindowSize(mpImpl->mpWindow, &windowWidth, &windowHeight);
			if(windowWidth > 0 && windowHeight > 0)
				oldWindowedSize = cVector2l(windowWidth, windowHeight);
		}
		mpImpl->mvWindowedSize = oldWindowedSize;

		cVector2l requestedSize = aVideoMode.mvScreenSize;
		if(!abFullscreen && (requestedSize.x <= 0 || requestedSize.y <= 0))
			requestedSize = oldWindowedSize;
		const cSDLWindowStartupMode targetMode = ResolveSDLWindowStartupMode(
			requestedSize.x, requestedSize.y, aVideoMode.mlDisplay, abFullscreen);

		const cSDLWindowStartupMode rollbackMode = ResolveSDLWindowStartupMode(
			oldFullscreen && oldDesktopFullscreen ? 0 :
				(oldFullscreen ? oldScreenSize.x : oldWindowedSize.x),
			oldFullscreen && oldDesktopFullscreen ? 0 :
				(oldFullscreen ? oldScreenSize.y : oldWindowedSize.y),
			oldDisplay, oldFullscreen);

		const cSDLWindowStartupMode fallbackMode = ResolveSDLWindowStartupMode(
			oldWindowedSize.x > 0 ? oldWindowedSize.x : 800,
			oldWindowedSize.y > 0 ? oldWindowedSize.y : 600,
			oldDisplay, false);

		// The supplied mode has already been validated by SDL's resolver. This
		// lambda additionally waits for a nonzero Vulkan drawable, replaces the
		// swapchain, and only then publishes the matching low-level resources.
		const std::function<bool (const cSDLWindowStartupMode&)> applyMode =
			[this](const cSDLWindowStartupMode& mode) -> bool
		{
			SDL_ClearError();
			if(!ApplySDLWindowMode(mpImpl->mpWindow, mode)) return false;
			int drawableWidth = 0;
			int drawableHeight = 0;
			// ApplySDLWindowMode already accepted the compositor's stable logical
			// geometry (including SDL's closest exclusive mode). Match that actual
			// result rather than assuming a custom request was available verbatim.
			int expectedWidth = 0;
			int expectedHeight = 0;
			SDL_GetWindowSize(mpImpl->mpWindow, &expectedWidth, &expectedHeight);
			if(!WaitForVulkanDrawable(mpImpl->mpWindow, drawableWidth, drawableHeight,
				expectedWidth, expectedHeight)) return false;

			const uint64_t oldGeneration =
				mpImpl->mContext.GetSwapchainGeneration();
			mpImpl->mContext.NotifyResize();
			if(!mpImpl->mContext.RecreateSwapchain() ||
			   mpImpl->mContext.GetSwapchainGeneration() == oldGeneration)
				return false;
			return SynchronizeSwapchainResources();
		};

		if(applyMode(targetMode))
		{
			Log("[Vulkan] Display mode active: %dx%d on display %d (%s).\n",
				mpImpl->mvScreenSize.x, mpImpl->mvScreenSize.y, mpImpl->mlDisplay,
				mpImpl->mbFullscreen ? "fullscreen" : "windowed");
			return true;
		}

		const char* pTargetError = SDL_GetError();
		Warning("[Vulkan] Display mode request failed%s%s; restoring the previous mode.\n",
			pTargetError != NULL && pTargetError[0] != '\0' ? ": " : "",
			pTargetError != NULL ? pTargetError : "");
		if(applyMode(rollbackMode))
		{
			mpImpl->mvWindowedSize = oldWindowedSize;
			return false;
		}

		Error("[Vulkan] Previous display mode could not be restored; falling back "
			"to a safe window.\n");
		if(applyMode(fallbackMode))
		{
			mpImpl->mvWindowedSize = cVector2l(fallbackMode.mlWidth,
				fallbackMode.mlHeight);
			return false;
		}

		// Publish the observable state even after a catastrophic compositor/WSI
		// failure so callers never retain a stale fullscreen flag.
		mpImpl->mbFullscreen = SDLWindowFullscreenActive(mpImpl->mpWindow);
		const int actualDisplay = SDL_GetWindowDisplayIndex(mpImpl->mpWindow);
		if(actualDisplay >= 0) mpImpl->mlDisplay = actualDisplay;
		Error("[Vulkan] Safe-window fallback also failed; the current drawable may "
			"be unusable.\n");
		return false;
	}

	void cLowLevelGraphicsVulkan::SetVsyncActive(bool abX, bool abAdaptive)
	{
		abAdaptive = abX && abAdaptive;
		if(mpImpl->mbVsync == abX && mpImpl->mbAdaptiveVsync == abAdaptive)
			return;
		mpImpl->mbVsync = abX;
		mpImpl->mbAdaptiveVsync = abAdaptive;
		mpImpl->mContext.SetPresentModePreference(abX, abAdaptive);

		if(!mpImpl->mContext.HasSwapchain() || mpImpl->mContext.IsFrameActive())
			return;
		if(!mpImpl->mContext.RecreateSwapchain())
		{
			Warning("[Vulkan] Could not immediately apply the requested presentation "
				"mode; it will be retried at the next swapchain recreation.\n");
			return;
		}
		if(!SynchronizeSwapchainResources())
			Error("[Vulkan] Could not synchronize resources after changing the "
				"presentation mode.\n");
	}

	void cLowLevelGraphicsVulkan::SetMultisamplingActive(bool) {}

	void cLowLevelGraphicsVulkan::SetGammaCorrection(float afX)
	{
		// Native Wayland has no per-window hardware gamma ramp. Match SDL's gamma
		// response in the Vulkan final-present pass, clamped to the game's UI range.
		mpImpl->mfGamma = std::isfinite(afX)
			? std::max(0.3f, std::min(2.0f, afX)) : 1.0f;
		// The frame policy is immutable once the logical default target has been
		// touched. Before that point a menu slider change can still choose the
		// zero-copy source (or return to the neutral swapchain path) safely.
		if(mpImpl->mContext.IsFrameActive() &&
		   mpImpl->mbDefaultTargetNeedsClear)
		{
			mpImpl->mbGammaRedirectActive = VulkanShouldRedirectDefaultTarget(
				mpImpl->mfGamma, mpImpl->mGamma.mbAvailable,
				(mpImpl->mContext.GetSwapchainImageUsage() &
				 VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0);
		}
	}

	float cLowLevelGraphicsVulkan::GetGammaCorrection() { return mpImpl->mfGamma; }

	iFontData* cLowLevelGraphicsVulkan::CreateFontData(const tString& asName)
	{
		return hplNew(cSDLFontData, (asName, this));
	}

	iGpuProgram* cLowLevelGraphicsVulkan::CreateGpuProgram(const tString& asName)
	{
		return hplNew(cVulkanProgram, (asName, GetVulkanDevice(), this));
	}

	iGpuShader* cLowLevelGraphicsVulkan::CreateGpuShader(const tString& asName,
		eGpuShaderType aType)
	{
		return hplNew(cVulkanShader, (asName, aType, this));
	}

	iTexture* cLowLevelGraphicsVulkan::CreateTexture(const tString& asName,
		eTextureType aType, eTextureUsage aUsage)
	{
		return hplNew(cVulkanTexture, (asName, aType, aUsage, this));
	}

	iVertexBuffer* cLowLevelGraphicsVulkan::CreateVertexBuffer(eVertexBufferType aType,
		eVertexBufferDrawType aDrawType, eVertexBufferUsageType aUsageType,
		int alReserveVtxSize, int alReserveIdxSize)
	{
		return hplNew(cVertexBufferVulkan,
			(this, aType, aDrawType, aUsageType, alReserveVtxSize, alReserveIdxSize));
	}

	iFrameBuffer* cLowLevelGraphicsVulkan::CreateFrameBuffer(const tString& asName)
	{
		return hplNew(cFrameBufferVulkan, (asName, this));
	}

	iDepthStencilBuffer* cLowLevelGraphicsVulkan::CreateDepthStencilBuffer(
		const cVector2l& avSize, int alDepthBits, int alStencilBits)
	{
		return hplNew(cDepthStencilBufferVulkan, (this, avSize, alDepthBits, alStencilBits));
	}

	iOcclusionQuery* cLowLevelGraphicsVulkan::CreateOcclusionQuery()
	{
		return hplNew(cOcclusionQueryVulkan, (this));
	}

	bool cLowLevelGraphicsVulkan::cImpl::AllocateRing(cHostRing& aRing,
		VkDeviceSize alSize, VkDeviceSize alAlignment, VkDeviceSize& alOffset,
		void*& apMapped)
	{
		const VkDeviceSize offset = AlignUp(aRing.mlOffset, alAlignment);
		if(alSize > aRing.mlSize || offset > aRing.mlSize - alSize)
		{
			Error("[Vulkan] Per-frame upload ring exhausted (%llu requested, %llu/%llu used).\n",
				(unsigned long long)alSize, (unsigned long long)offset,
				(unsigned long long)aRing.mlSize);
			return false;
		}
		alOffset = offset;
		apMapped = static_cast<unsigned char*>(aRing.mpMapped) + offset;
		aRing.mlOffset = offset + alSize;
		return true;
	}

	bool cLowLevelGraphicsVulkan::EnsureFrameActive()
	{
		if(mpImpl->mContext.IsFrameActive()) return true;
		// A failed resource synchronization must remain a hard frame gate. Retry
		// it before acquisition on every later attempt so a successful BeginFrame
		// can never render with depth/gamma state from an older swapchain.
		if(mpImpl->mlKnownSwapchainGeneration !=
		   mpImpl->mContext.GetSwapchainGeneration() &&
		   !SynchronizeSwapchainResources())
			return false;
		const uint64_t oldGeneration = mpImpl->mContext.GetSwapchainGeneration();
		if(!mpImpl->mContext.BeginFrame())
		{
			if(mpImpl->mContext.GetSwapchainGeneration() != oldGeneration)
				(void)SynchronizeSwapchainResources();
			return false;
		}
		mpImpl->mBoundGraphicsPipeline = VK_NULL_HANDLE;
		mpImpl->mbGammaRedirectActive = VulkanShouldRedirectDefaultTarget(
			mpImpl->mfGamma, mpImpl->mGamma.mbAvailable,
			(mpImpl->mContext.GetSwapchainImageUsage() &
			 VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0);
		mpImpl->mbDefaultTargetNeedsClear = true;
		mpImpl->mFrameDefaultClearColor = mpImpl->mClearColor;
		assert(!mpImpl->mbGammaRedirectActive ||
			(mpImpl->mGamma.mbAvailable &&
			 mpImpl->GetCurrentGammaSource() != NULL));

		const unsigned int frameIndex = mpImpl->mContext.GetCurrentFrameIndex();
		if(frameIndex >= mpImpl->mvFrameResources.size()) return false;
		if(mpImpl->mlPreparedFrame != frameIndex)
		{
			cFrameResources& frame = mpImpl->mvFrameResources[frameIndex];
			vkResetDescriptorPool(GetVulkanDevice(), frame.mDescriptorPool, 0);
			frame.mDescriptorSets.clear();
			frame.mbHasLastDescriptorSet = false;
			frame.mLastDescriptorSet = VK_NULL_HANDLE;
			frame.mUniformRing.mlOffset = 0;
			frame.mVertexRing.mlOffset = 0;
			frame.mIndexRing.mlOffset = 0;
			mpImpl->mlPreparedFrame = frameIndex;
		}
		return true;
	}

	bool cLowLevelGraphicsVulkan::EnsureRenderingActive()
	{
		return mpImpl->BeginRendering(this);
	}

	bool cLowLevelGraphicsVulkan::PrepareRenderingForDraw()
	{
		return mpImpl->PrepareSampledTextures(this);
	}

	bool cLowLevelGraphicsVulkan::cImpl::BeginRendering(cLowLevelGraphicsVulkan* apOwner,
		tClearFrameBufferFlag aClearFlags)
	{
		if(mbRendering)
		{
			assert(aClearFlags == 0);
			return aClearFlags == 0;
		}
		if(!apOwner->EnsureFrameActive()) return false;
		VkCommandBuffer commandBuffer = mContext.GetCurrentCommandBuffer();
		if(commandBuffer == VK_NULL_HANDLE) return false;
		const bool defaultTarget = mpFrameBuffer == NULL;

		cVector2l targetSize = defaultTarget
			? cVector2l((int)mContext.GetSwapchainExtent().width,
				(int)mContext.GetSwapchainExtent().height)
			: mpFrameBuffer->GetSize();
		const cVulkanRenderRect renderRect = VulkanCalculateClearRect(
			mvFrameBufferPos.x, mvFrameBufferPos.y,
			mvFrameBufferSize.x, mvFrameBufferSize.y,
			targetSize.x, targetSize.y, false, 0, 0, 0, 0);
		const cVector2l renderPos(renderRect.mlX, renderRect.mlY);
		const cVector2l renderSize(renderRect.mlWidth, renderRect.mlHeight);
		const bool fullRenderArea = VulkanRenderAreaCoversTarget(renderPos.x,
			renderPos.y, renderSize.x, renderSize.y, targetSize.x, targetSize.y);
		if(defaultTarget && mbDefaultTargetNeedsClear && !fullRenderArea &&
		   !MaterializeDefaultTargetClear()) return false;
		const bool foldDefaultClear = defaultTarget && mbDefaultTargetNeedsClear;
		const bool clearColor = foldDefaultClear ||
			(aClearFlags & eClearFrameBufferFlag_Color) != 0;
		const cColor& colorClearValue =
			(aClearFlags & eClearFrameBufferFlag_Color) != 0
				? mClearColor : mFrameDefaultClearColor;

		VkRenderingAttachmentInfo colorAttachments[kMaxDrawColorBuffers];
		std::memset(colorAttachments, 0, sizeof(colorAttachments));
		VkRenderingAttachmentInfo depthAttachment;
		VkRenderingAttachmentInfo stencilAttachment;
		std::memset(&depthAttachment, 0, sizeof(depthAttachment));
		std::memset(&stencilAttachment, 0, sizeof(stencilAttachment));
		VkRenderingInfo renderingInfo;
		std::memset(&renderingInfo, 0, sizeof(renderingInfo));
		renderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
		renderingInfo.layerCount = 1;

		if(defaultTarget)
		{
			if(!TransitionDefaultColorTarget(VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
				VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
				VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
					VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT)) return false;
			colorAttachments[0].sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
			colorAttachments[0].imageView = GetDefaultColorImageView();
			colorAttachments[0].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
			colorAttachments[0].loadOp = clearColor
				? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
			colorAttachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
			colorAttachments[0].clearValue.color.float32[0] = colorClearValue.r;
			colorAttachments[0].clearValue.color.float32[1] = colorClearValue.g;
			colorAttachments[0].clearValue.color.float32[2] = colorClearValue.b;
			colorAttachments[0].clearValue.color.float32[3] = colorClearValue.a;
			assert(colorAttachments[0].imageView != VK_NULL_HANDLE);
			renderingInfo.colorAttachmentCount = 1;
			renderingInfo.pColorAttachments = colorAttachments;

			if(mpScreenDepth != NULL && mpScreenDepth->IsValid())
			{
				if(!mpScreenDepth->TransitionLayout(commandBuffer,
					VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
					VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
					VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
						VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT, 0,
					VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
						VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT)) return false;
				depthAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
				depthAttachment.imageView = mpScreenDepth->GetVulkanImageView();
				depthAttachment.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
				depthAttachment.loadOp =
					(aClearFlags & eClearFrameBufferFlag_Depth) != 0
						? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
				depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
				depthAttachment.clearValue.depthStencil.depth = mfClearDepth;
				depthAttachment.clearValue.depthStencil.stencil =
					(unsigned int)mlClearStencil;
				renderingInfo.pDepthAttachment = &depthAttachment;
				if((mpScreenDepth->GetVulkanAspectMask() & VK_IMAGE_ASPECT_STENCIL_BIT) != 0)
				{
					stencilAttachment = depthAttachment;
					stencilAttachment.loadOp =
						(aClearFlags & eClearFrameBufferFlag_Stencil) != 0
							? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
					renderingInfo.pStencilAttachment = &stencilAttachment;
				}
			}
		}
		else
		{
			cFrameBufferVulkan* pFrameBuffer = dynamic_cast<cFrameBufferVulkan*>(mpFrameBuffer);
			if(pFrameBuffer == NULL || !pFrameBuffer->IsCompiled())
			{
				Error("[Vulkan] Attempted to render to an invalid Vulkan framebuffer.\n");
				return false;
			}
			if(!pFrameBuffer->TransitionForRendering(commandBuffer)) return false;
			const int outputCount = std::max(0, std::min(kMaxDrawColorBuffers, mlDrawTargetCount));
			for(int output = 0; output < outputCount; ++output)
			{
				const int attachment = mvDrawTargets[output];
				VkRenderingAttachmentInfo& info = colorAttachments[output];
				info.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
				if(attachment >= 0 && attachment < kMaxDrawColorBuffers)
				{
					info.imageView = pFrameBuffer->GetColorImageView(attachment);
					info.imageLayout = info.imageView == VK_NULL_HANDLE
						? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
					info.loadOp = info.imageView == VK_NULL_HANDLE
						? VK_ATTACHMENT_LOAD_OP_DONT_CARE
						: (clearColor ? VK_ATTACHMENT_LOAD_OP_CLEAR
							: VK_ATTACHMENT_LOAD_OP_LOAD);
					info.storeOp = info.imageView == VK_NULL_HANDLE
						? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE;
					info.clearValue.color.float32[0] = colorClearValue.r;
					info.clearValue.color.float32[1] = colorClearValue.g;
					info.clearValue.color.float32[2] = colorClearValue.b;
					info.clearValue.color.float32[3] = colorClearValue.a;
				}
			}
			renderingInfo.colorAttachmentCount = outputCount;
			renderingInfo.pColorAttachments = outputCount > 0 ? colorAttachments : NULL;

			if(pFrameBuffer->GetDepthImageView() != VK_NULL_HANDLE)
			{
				depthAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
				depthAttachment.imageView = pFrameBuffer->GetDepthImageView();
				depthAttachment.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
				depthAttachment.loadOp =
					(aClearFlags & eClearFrameBufferFlag_Depth) != 0
						? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
				depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
				depthAttachment.clearValue.depthStencil.depth = mfClearDepth;
				depthAttachment.clearValue.depthStencil.stencil =
					(unsigned int)mlClearStencil;
				if((pFrameBuffer->GetDepthAspect() & VK_IMAGE_ASPECT_DEPTH_BIT) != 0)
					renderingInfo.pDepthAttachment = &depthAttachment;
				if((pFrameBuffer->GetDepthAspect() & VK_IMAGE_ASPECT_STENCIL_BIT) != 0)
				{
					stencilAttachment = depthAttachment;
					stencilAttachment.loadOp =
						(aClearFlags & eClearFrameBufferFlag_Stencil) != 0
							? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
					renderingInfo.pStencilAttachment = &stencilAttachment;
				}
			}
		}

		renderingInfo.renderArea.offset.x = renderPos.x;
		renderingInfo.renderArea.offset.y = renderPos.y;
		renderingInfo.renderArea.extent.width = (unsigned int)renderSize.x;
		renderingInfo.renderArea.extent.height = (unsigned int)renderSize.y;
		mContext.CmdBeginRendering(commandBuffer, &renderingInfo);
		mbRendering = true;
		if(foldDefaultClear) mbDefaultTargetNeedsClear = false;
		return true;
	}

	void cLowLevelGraphicsVulkan::cImpl::EndRendering(cLowLevelGraphicsVulkan*,
		bool abTransitionForSampling)
	{
		if(!mbRendering || !mContext.IsFrameActive()) return;
		VkCommandBuffer commandBuffer = mContext.GetCurrentCommandBuffer();
		mContext.CmdEndRendering(commandBuffer);
		mbRendering = false;
		if(abTransitionForSampling && mpFrameBuffer != NULL)
		{
			cFrameBufferVulkan* pFrameBuffer = dynamic_cast<cFrameBufferVulkan*>(mpFrameBuffer);
			if(pFrameBuffer != NULL) pFrameBuffer->TransitionForSampling(commandBuffer);
		}
	}

	cVulkanProgram* cLowLevelGraphicsVulkan::cImpl::GetDrawProgram() const
	{
		cVulkanProgram* pProgram = cVulkanProgram::GetCurrentProgram();
		return pProgram != NULL ? pProgram : mpFixedProgram;
	}

	void cLowLevelGraphicsVulkan::cImpl::UpdateCompatibilityUniforms(
		cVulkanProgram* apProgram, bool abHasVertexColor)
	{
		if(apProgram == NULL) return;
		apProgram->SetBuiltInMatrix("hplModelViewMatrix", mvMatrices[eMatrix_ModelView]);
		apProgram->SetBuiltInMatrix("hplProjectionMatrix", mvMatrices[eMatrix_Projection]);
		apProgram->SetBuiltInMatrix("hplTextureMatrix", mvMatrices[eMatrix_Texture]);
		cVector2l targetSize = mpFrameBuffer != NULL ? mpFrameBuffer->GetSize() : mvScreenSize;
		const float viewport[4] = {(float)targetSize.x, (float)targetSize.y,
			1.0f / std::max(1, targetSize.x), 1.0f / std::max(1, targetSize.y)};
		const float fixedColor[4] = {mColor.r, mColor.g, mColor.b, mColor.a};
		const float textureColor[4] = {mTextureConstantColor.r, mTextureConstantColor.g,
			mTextureConstantColor.b, mTextureConstantColor.a};
		const float renderState[4] = {mbAlphaTest ? 1.0f : 0.0f, (float)mAlphaFunc,
			mfAlphaRef, abHasVertexColor ? 1.0f : 0.0f};
		apProgram->SetBuiltInVec4("hplViewport", viewport);
		apProgram->SetBuiltInVec4("hplFixedColor", fixedColor);
		apProgram->SetBuiltInVec4("hplTextureConstantColor", textureColor);
		apProgram->SetBuiltInVec4("hplRenderState", renderState);
		for(int i = 0; i < 4; ++i)
		{
			float plane[4] = {0, 0, 0, 1};
			if(mbClipPlaneActive[i])
			{
				plane[0] = mvClipPlanes[i].a;
				plane[1] = mvClipPlanes[i].b;
				plane[2] = mvClipPlanes[i].c;
				plane[3] = mvClipPlanes[i].d;
			}
			apProgram->SetBuiltInVec4("hplClipPlane" + cString::ToString(i), plane);
		}
	}

	VkPipeline cLowLevelGraphicsVulkan::cImpl::GetOrCreatePipeline(
		cLowLevelGraphicsVulkan* apOwner, cVulkanProgram* apProgram,
		eVertexBufferDrawType aDrawType,
		const VkVertexInputBindingDescription& aBinding,
		const std::vector<VkVertexInputAttributeDescription>& avAttributes)
	{
		if(apProgram == NULL || !apProgram->IsLinked()) return VK_NULL_HANDLE;

		cPipelineKey key;
		const cVulkanProgramCacheIdentity programIdentity =
			apProgram->GetCacheIdentity();
		key.mlProgramInstance = programIdentity.mlInstance;
		key.mlProgramLink = programIdentity.mlLink;
		key.mlVertexLayoutHash = HashVertexLayout(aBinding, avAttributes);
		key.mlTopology = (unsigned int)ToVulkanTopology(aDrawType);
		unsigned int actualVertexInputMask = 0;
		for(size_t i = 0; i < avAttributes.size(); ++i)
			if(avAttributes[i].location < 32)
				actualVertexInputMask |= 1u << avAttributes[i].location;
		const unsigned int requiredVertexInputMask =
			apProgram->GetTranslation().mlVertexInputMask;
		const unsigned int missingVertexInputMask =
			requiredVertexInputMask & ~actualVertexInputMask;
		if((missingVertexInputMask & 1u) != 0)
		{
			Error("[Vulkan] Program '%s' requires position input 0, but the vertex "
				"layout does not provide it.\n", apProgram->GetName().c_str());
			return VK_NULL_HANDLE;
		}

		if(mpFrameBuffer == NULL)
		{
			key.mlColorAttachmentCount = 1;
			key.mvColorFormats[0] = (unsigned int)mContext.GetSwapchainFormat();
			if(mpScreenDepth != NULL)
			{
				key.mlDepthFormat = (unsigned int)mpScreenDepth->GetVulkanFormat();
				if((mpScreenDepth->GetVulkanAspectMask() & VK_IMAGE_ASPECT_STENCIL_BIT) != 0)
					key.mlStencilFormat = key.mlDepthFormat;
			}
		}
		else
		{
			cFrameBufferVulkan* pFrameBuffer = dynamic_cast<cFrameBufferVulkan*>(mpFrameBuffer);
			if(pFrameBuffer == NULL) return VK_NULL_HANDLE;
			key.mlColorAttachmentCount = std::max(0, std::min(kMaxDrawColorBuffers,
				mlDrawTargetCount));
			for(unsigned int output = 0; output < key.mlColorAttachmentCount; ++output)
			{
				const int attachment = mvDrawTargets[output];
				key.mvColorFormats[output] = attachment >= 0 && attachment < kMaxDrawColorBuffers
					? (unsigned int)pFrameBuffer->GetColorFormat(attachment)
					: (unsigned int)VK_FORMAT_UNDEFINED;
			}
			key.mlDepthFormat = (unsigned int)pFrameBuffer->GetVulkanDepthFormat();
			key.mlStencilFormat = (unsigned int)pFrameBuffer->GetVulkanStencilFormat();
		}

		key.mlColorWriteMask = (mbColorWriteR ? VK_COLOR_COMPONENT_R_BIT : 0) |
			(mbColorWriteG ? VK_COLOR_COMPONENT_G_BIT : 0) |
			(mbColorWriteB ? VK_COLOR_COMPONENT_B_BIT : 0) |
			(mbColorWriteA ? VK_COLOR_COMPONENT_A_BIT : 0);
		key.mbDepthWrite = mbDepthWrite;
		key.mbDepthTest = mbDepthTest;
		key.mlDepthCompare = (unsigned int)ToVulkanCompare(mDepthFunc);
		key.mbCull = mbCull;
		// HPL's eCullMode names the winding to reject. The OpenGL backend keeps
		// GL_BACK culling active and therefore selects the opposite winding as
		// the front face. Preserve that contract after the shader-space Vulkan
		// Y conversion; mapping the enum directly culls every fullscreen quad.
		key.mlFrontFace = (unsigned int)(mCullMode == eCullMode_Clockwise
			? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE);
		key.mbBlend = mbBlend;
		key.mlSrcColorBlend = (unsigned int)ToVulkanBlend(mSrcColorBlend);
		key.mlDstColorBlend = (unsigned int)ToVulkanBlend(mDstColorBlend);
		key.mlSrcAlphaBlend = (unsigned int)ToVulkanBlend(mSrcAlphaBlend);
		key.mlDstAlphaBlend = (unsigned int)ToVulkanBlend(mDstAlphaBlend);
		key.mbStencil = mbStencil;
		key.mlStencilWriteMask = mlStencilWriteMask;
		key.mlStencilRef = mlStencilRef;
		key.mlFrontStencilCompareMask = mFrontStencil.compareMask;
		key.mlFrontStencilCompare = mFrontStencil.compareOp;
		key.mlFrontStencilFail = mFrontStencil.failOp;
		key.mlFrontStencilDepthFail = mFrontStencil.depthFailOp;
		key.mlFrontStencilPass = mFrontStencil.passOp;
		key.mlBackStencilCompareMask = mBackStencil.compareMask;
		key.mlBackStencilCompare = mBackStencil.compareOp;
		key.mlBackStencilFail = mBackStencil.failOp;
		key.mlBackStencilDepthFail = mBackStencil.depthFailOp;
		key.mlBackStencilPass = mBackStencil.passOp;
		key.mbPolygonOffset = mbPolygonOffset;
		key.mlDepthBiasBits = FloatBits(mfDepthBias);
		key.mlSlopeBiasBits = FloatBits(mfSlopeBias);

		if(mbHasLastPipeline && key == mLastPipelineKey) return mLastPipeline;
		std::map<cPipelineKey, VkPipeline>::const_iterator found = mPipelines.find(key);
		if(found != mPipelines.end())
		{
			mbHasLastPipeline = true;
			mLastPipelineKey = key;
			mLastPipeline = found->second;
			return found->second;
		}
		if(missingVertexInputMask != 0)
		{
			Log("[Vulkan] Program '%s' requires vertex inputs 0x%04x; layout "
				"0x%04x uses compatibility defaults for 0x%04x.\n",
				apProgram->GetName().c_str(), requiredVertexInputMask,
				actualVertexInputMask, missingVertexInputMask);
		}

		// The attribute copy and compatibility-default expansion are needed only
		// when a new VkPipeline is actually created. Keeping them below both cache
		// hit paths avoids a heap allocation on ordinary draws.
		std::vector<VkVertexInputAttributeDescription> pipelineAttributes = avAttributes;
		for(unsigned int location = 1; location < 32; ++location)
		{
			if((missingVertexInputMask & (1u << location)) == 0) continue;
			VkVertexInputAttributeDescription defaultAttribute;
			if(!GetDefaultVertexAttribute(location, defaultAttribute))
			{
				Error("[Vulkan] Program '%s' requires unsupported default vertex input %u.\n",
					apProgram->GetName().c_str(), location);
				return VK_NULL_HANDLE;
			}
			pipelineAttributes.push_back(defaultAttribute);
		}
		VkVertexInputBindingDescription pipelineBindings[2];
		pipelineBindings[0] = aBinding;
		pipelineBindings[1].binding = 1;
		pipelineBindings[1].stride = sizeof(cDefaultVertexAttributes);
		pipelineBindings[1].inputRate = VK_VERTEX_INPUT_RATE_INSTANCE;

		VkPipelineShaderStageCreateInfo stages[2];
		std::memset(stages, 0, sizeof(stages));
		stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
		stages[0].module = apProgram->GetVertexModule();
		stages[0].pName = "main";
		const VkShaderModule fragmentModule = key.mlColorAttachmentCount == 0
			? apProgram->GetNoColorFragmentModule()
			: apProgram->GetFragmentModule();
		if(fragmentModule == VK_NULL_HANDLE)
		{
			Error("[Vulkan] Program '%s' has no fragment module for a %s pass.\n",
				apProgram->GetName().c_str(),
				key.mlColorAttachmentCount == 0 ? "no-color" : "color");
			return VK_NULL_HANDLE;
		}
		stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
		stages[1].module = fragmentModule;
		stages[1].pName = "main";

		VkPipelineVertexInputStateCreateInfo vertexInput;
		std::memset(&vertexInput, 0, sizeof(vertexInput));
		vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
		vertexInput.vertexBindingDescriptionCount = missingVertexInputMask != 0 ? 2 : 1;
		vertexInput.pVertexBindingDescriptions = pipelineBindings;
		vertexInput.vertexAttributeDescriptionCount = (unsigned int)pipelineAttributes.size();
		vertexInput.pVertexAttributeDescriptions = pipelineAttributes.empty()
			? NULL : &pipelineAttributes[0];

		VkPipelineInputAssemblyStateCreateInfo inputAssembly;
		std::memset(&inputAssembly, 0, sizeof(inputAssembly));
		inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
		inputAssembly.topology = ToVulkanTopology(aDrawType);

		VkPipelineViewportStateCreateInfo viewportState;
		std::memset(&viewportState, 0, sizeof(viewportState));
		viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
		viewportState.viewportCount = 1;
		viewportState.scissorCount = 1;

		VkPipelineRasterizationStateCreateInfo raster;
		std::memset(&raster, 0, sizeof(raster));
		raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
		raster.polygonMode = VK_POLYGON_MODE_FILL;
		raster.cullMode = mbCull ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE;
		raster.frontFace = (VkFrontFace)key.mlFrontFace;
		raster.depthBiasEnable = mbPolygonOffset ? VK_TRUE : VK_FALSE;
		raster.depthBiasConstantFactor = mfDepthBias;
		raster.depthBiasSlopeFactor = mfSlopeBias;
		raster.lineWidth = 1.0f;

		VkPipelineMultisampleStateCreateInfo multisample;
		std::memset(&multisample, 0, sizeof(multisample));
		multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
		multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

		VkPipelineDepthStencilStateCreateInfo depthStencil;
		std::memset(&depthStencil, 0, sizeof(depthStencil));
		depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
		depthStencil.depthTestEnable = mbDepthTest ? VK_TRUE : VK_FALSE;
		depthStencil.depthWriteEnable = mbDepthWrite ? VK_TRUE : VK_FALSE;
		depthStencil.depthCompareOp = ToVulkanCompare(mDepthFunc);
		depthStencil.stencilTestEnable = mbStencil ? VK_TRUE : VK_FALSE;
		depthStencil.front = mFrontStencil;
		depthStencil.back = mBackStencil;
		depthStencil.front.writeMask = mlStencilWriteMask;
		depthStencil.back.writeMask = mlStencilWriteMask;
		depthStencil.front.reference = mlStencilRef;
		depthStencil.back.reference = mlStencilRef;

		std::vector<VkPipelineColorBlendAttachmentState> blendAttachments(
			key.mlColorAttachmentCount);
		for(size_t i = 0; i < blendAttachments.size(); ++i)
		{
			VkPipelineColorBlendAttachmentState& blend = blendAttachments[i];
			std::memset(&blend, 0, sizeof(blend));
			blend.blendEnable = mbBlend ? VK_TRUE : VK_FALSE;
			blend.srcColorBlendFactor = ToVulkanBlend(mSrcColorBlend);
			blend.dstColorBlendFactor = ToVulkanBlend(mDstColorBlend);
			blend.colorBlendOp = VK_BLEND_OP_ADD;
			blend.srcAlphaBlendFactor = ToVulkanBlend(mSrcAlphaBlend);
			blend.dstAlphaBlendFactor = ToVulkanBlend(mDstAlphaBlend);
			blend.alphaBlendOp = VK_BLEND_OP_ADD;
			blend.colorWriteMask = key.mlColorWriteMask;
		}
		VkPipelineColorBlendStateCreateInfo blendState;
		std::memset(&blendState, 0, sizeof(blendState));
		blendState.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
		blendState.attachmentCount = (unsigned int)blendAttachments.size();
		blendState.pAttachments = blendAttachments.empty() ? NULL : &blendAttachments[0];

		const VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT,
			VK_DYNAMIC_STATE_SCISSOR};
		VkPipelineDynamicStateCreateInfo dynamicState;
		std::memset(&dynamicState, 0, sizeof(dynamicState));
		dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
		dynamicState.dynamicStateCount = 2;
		dynamicState.pDynamicStates = dynamicStates;

		VkPipelineRenderingCreateInfo rendering;
		std::memset(&rendering, 0, sizeof(rendering));
		rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
		rendering.colorAttachmentCount = key.mlColorAttachmentCount;
		rendering.pColorAttachmentFormats = key.mlColorAttachmentCount > 0
			? reinterpret_cast<const VkFormat*>(key.mvColorFormats) : NULL;
		rendering.depthAttachmentFormat = (VkFormat)key.mlDepthFormat;
		rendering.stencilAttachmentFormat = (VkFormat)key.mlStencilFormat;

		VkGraphicsPipelineCreateInfo createInfo;
		std::memset(&createInfo, 0, sizeof(createInfo));
		createInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
		createInfo.pNext = &rendering;
		createInfo.stageCount = 2;
		createInfo.pStages = stages;
		createInfo.pVertexInputState = &vertexInput;
		createInfo.pInputAssemblyState = &inputAssembly;
		createInfo.pViewportState = &viewportState;
		createInfo.pRasterizationState = &raster;
		createInfo.pMultisampleState = &multisample;
		createInfo.pDepthStencilState = &depthStencil;
		createInfo.pColorBlendState = &blendState;
		createInfo.pDynamicState = &dynamicState;
		createInfo.layout = apProgram->GetPipelineLayout();

		VkPipeline pipeline = VK_NULL_HANDLE;
		const VkResult result = vkCreateGraphicsPipelines(apOwner->GetVulkanDevice(),
			VK_NULL_HANDLE, 1, &createInfo, NULL, &pipeline);
		if(result != VK_SUCCESS)
		{
			Error("[Vulkan] Could not create graphics pipeline for '%s' (VkResult %d).\n",
				apProgram->GetName().c_str(), (int)result);
			return VK_NULL_HANDLE;
		}
		mPipelines[key] = pipeline;
		mbHasLastPipeline = true;
		mLastPipelineKey = key;
		mLastPipeline = pipeline;
		return pipeline;
	}

	bool cLowLevelGraphicsVulkan::cImpl::BindDrawState(
		cLowLevelGraphicsVulkan* apOwner, cVulkanProgram* apProgram,
		eVertexBufferDrawType aDrawType,
		const VkVertexInputBindingDescription& aBinding,
		const std::vector<VkVertexInputAttributeDescription>& avAttributes,
		bool abHasVertexColor)
	{
		if(apProgram == NULL || !apProgram->IsLinked())
			return false;

		cVulkanTexture* textures[kMaxTextureUnits];
		for(int unit = 0; unit < kMaxTextureUnits; ++unit)
		{
			textures[unit] = dynamic_cast<cVulkanTexture*>(mpTextures[unit]);
			if(textures[unit] == NULL) textures[unit] = mpWhiteTexture;
		}
		if(!PrepareSampledTextures(apOwner)) return false;
		VkCommandBuffer commandBuffer = mContext.GetCurrentCommandBuffer();

		VkPipeline pipeline = GetOrCreatePipeline(apOwner, apProgram, aDrawType,
			aBinding, avAttributes);
		if(pipeline == VK_NULL_HANDLE) return false;
		if(mBoundGraphicsPipeline != pipeline)
		{
			vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
			mBoundGraphicsPipeline = pipeline;
		}

		UpdateCompatibilityUniforms(apProgram, abHasVertexColor);
		if(apProgram == mpFixedProgram)
		{
			float texCoordScale[4] = {1.0f, 1.0f, 1.0f, 1.0f};
			if(textures[0] != NULL && textures[0]->GetType() == eTextureType_Rect)
			{
				texCoordScale[0] = 1.0f / (float)std::max(1, textures[0]->GetWidth());
				texCoordScale[1] = 1.0f / (float)std::max(1, textures[0]->GetHeight());
			}
			apProgram->SetBuiltInVec4("hplFixedTexCoordScale", texCoordScale);
		}
		const unsigned int frameIndex = mContext.GetCurrentFrameIndex();
		cFrameResources& frame = mvFrameResources[frameIndex];
		VkDeviceSize uniformOffset = 0;
		void* pUniformData = NULL;
		const VkDeviceSize uniformSize = apProgram->GetUniformDataSize();
		if(!AllocateRing(frame.mUniformRing, uniformSize, mlUniformAlignment,
			uniformOffset, pUniformData)) return false;
		std::memcpy(pUniformData, &apProgram->GetUniformData()[0], (size_t)uniformSize);

		const cVulkanProgramCacheIdentity programIdentity = apProgram->GetCacheIdentity();
		cDescriptorKey descriptorKey;
		descriptorKey.mlProgramInstance = programIdentity.mlInstance;
		descriptorKey.mlProgramLink = programIdentity.mlLink;
		descriptorKey.mlSubmissionGeneration = mlSubmissionGeneration;
		descriptorKey.mlUniformRange = uniformSize;
		VkDescriptorImageInfo imageInfos[kMaxTextureUnits];
		for(int unit = 0; unit < kMaxTextureUnits; ++unit)
		{
			imageInfos[unit].sampler = textures[unit]->GetVulkanSampler();
			imageInfos[unit].imageView = textures[unit]->GetVulkanMainImageView();
			imageInfos[unit].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
			descriptorKey.mvSamplers[unit] = VulkanHandleValue(imageInfos[unit].sampler);
			descriptorKey.mvImageViews[unit] = VulkanHandleValue(imageInfos[unit].imageView);
		}

		VkDescriptorSet descriptorSet = VK_NULL_HANDLE;
		if(frame.mbHasLastDescriptorSet && descriptorKey == frame.mLastDescriptorKey)
		{
			descriptorSet = frame.mLastDescriptorSet;
		}
		else
		{
			std::map<cDescriptorKey, VkDescriptorSet>::const_iterator found =
				frame.mDescriptorSets.find(descriptorKey);
			if(found != frame.mDescriptorSets.end()) descriptorSet = found->second;
		}

		if(descriptorSet == VK_NULL_HANDLE)
		{
			VkDescriptorSetAllocateInfo allocateInfo;
			std::memset(&allocateInfo, 0, sizeof(allocateInfo));
			allocateInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
			allocateInfo.descriptorPool = frame.mDescriptorPool;
			allocateInfo.descriptorSetCount = 1;
			VkDescriptorSetLayout descriptorLayout = apProgram->GetDescriptorSetLayout();
			allocateInfo.pSetLayouts = &descriptorLayout;
			if(vkAllocateDescriptorSets(apOwner->GetVulkanDevice(), &allocateInfo,
				&descriptorSet) != VK_SUCCESS)
			{
				Error("[Vulkan] Per-frame descriptor pool exhausted.\n");
				return false;
			}

			VkDescriptorBufferInfo bufferInfo;
			bufferInfo.buffer = frame.mUniformRing.mBuffer;
			bufferInfo.offset = 0;
			bufferInfo.range = uniformSize;
			VkWriteDescriptorSet writes[1 + kMaxTextureUnits];
			std::memset(writes, 0, sizeof(writes));
			writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			writes[0].dstSet = descriptorSet;
			writes[0].dstBinding = 0;
			writes[0].descriptorCount = 1;
			writes[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
			writes[0].pBufferInfo = &bufferInfo;
			for(int unit = 0; unit < kMaxTextureUnits; ++unit)
			{
				writes[unit + 1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
				writes[unit + 1].dstSet = descriptorSet;
				writes[unit + 1].dstBinding = unit + 1;
				writes[unit + 1].descriptorCount = 1;
				writes[unit + 1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
				writes[unit + 1].pImageInfo = &imageInfos[unit];
			}
			vkUpdateDescriptorSets(apOwner->GetVulkanDevice(), 1 + kMaxTextureUnits,
				writes, 0, NULL);
			frame.mDescriptorSets.insert(std::make_pair(descriptorKey, descriptorSet));
		}
		frame.mbHasLastDescriptorSet = true;
		frame.mLastDescriptorKey = descriptorKey;
		frame.mLastDescriptorSet = descriptorSet;
		const unsigned int dynamicOffset = (unsigned int)uniformOffset;
		vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
			apProgram->GetPipelineLayout(), 0, 1, &descriptorSet, 1, &dynamicOffset);

		cVector2l targetSize = mpFrameBuffer != NULL ? mpFrameBuffer->GetSize() : mvScreenSize;
		cVector2l viewportPos = mvFrameBufferPos;
		cVector2l viewportSize = mvFrameBufferSize;
		if(viewportSize.x < 0 || viewportSize.y < 0) viewportSize = targetSize;
		VkViewport viewport;
		viewport.x = (float)viewportPos.x;
		viewport.y = (float)viewportPos.y;
		viewport.width = (float)viewportSize.x;
		viewport.height = (float)viewportSize.y;
		viewport.minDepth = 0.0f;
		viewport.maxDepth = 1.0f;
		vkCmdSetViewport(commandBuffer, 0, 1, &viewport);

		VkRect2D scissor;
		if(mbScissor)
		{
			scissor.offset.x = std::max(0, mvScissorPos.x);
			scissor.offset.y = std::max(0, mvScissorPos.y);
			scissor.extent.width = (unsigned int)std::max(0,
				std::min(mvScissorSize.x, targetSize.x - scissor.offset.x));
			scissor.extent.height = (unsigned int)std::max(0,
				std::min(mvScissorSize.y, targetSize.y - scissor.offset.y));
		}
		else
		{
			scissor.offset.x = viewportPos.x;
			scissor.offset.y = viewportPos.y;
			scissor.extent.width = (unsigned int)viewportSize.x;
			scissor.extent.height = (unsigned int)viewportSize.y;
		}
		vkCmdSetScissor(commandBuffer, 0, 1, &scissor);
		return true;
	}

	bool cLowLevelGraphicsVulkan::cImpl::PrepareSampledTextures(
		cLowLevelGraphicsVulkan* apOwner)
	{
		if(!apOwner->EnsureFrameActive()) return false;

		VkCommandBuffer commandBuffer = mContext.GetCurrentCommandBuffer();
		if(commandBuffer == VK_NULL_HANDLE) return false;
		for(int unit = 0; unit < kMaxTextureUnits; ++unit)
		{
			cVulkanTexture* pTexture = dynamic_cast<cVulkanTexture*>(mpTextures[unit]);
			if(pTexture == NULL) pTexture = mpWhiteTexture;
			if(pTexture != NULL && pTexture->GetVulkanImageLayout() !=
				VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
			{
				EndRendering(apOwner, false);
				if(!pTexture->TransitionLayout(commandBuffer,
					VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
					VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
					VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
					VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT)) return false;
			}
		}

		return BeginRendering(apOwner);
	}

	bool cLowLevelGraphicsVulkan::cImpl::DrawImmediate(
		cLowLevelGraphicsVulkan* apOwner,
		const std::vector<cImmediateVertex>& avVertices,
		const std::vector<unsigned int>& avIndices,
		eVertexBufferDrawType aDrawType)
	{
		if(avVertices.empty()) return true;
		cVulkanProgram* pProgram = GetDrawProgram();
		if(!BindDrawState(apOwner, pProgram, aDrawType, mImmediateBinding,
			mvImmediateAttributes, true)) return false;

		cFrameResources& frame = mvFrameResources[mContext.GetCurrentFrameIndex()];
		VkDeviceSize vertexOffset = 0;
		void* pVertexMemory = NULL;
		const VkDeviceSize vertexSize = avVertices.size() * sizeof(cImmediateVertex);
		if(!AllocateRing(frame.mVertexRing, vertexSize, 16, vertexOffset, pVertexMemory))
			return false;
		std::memcpy(pVertexMemory, &avVertices[0], (size_t)vertexSize);
		VkCommandBuffer commandBuffer = mContext.GetCurrentCommandBuffer();
		const VkBuffer vertexBuffers[2] = {
			frame.mVertexRing.mBuffer, mDefaultVertexAttributes.mBuffer
		};
		const VkDeviceSize vertexOffsets[2] = {vertexOffset, 0};
		vkCmdBindVertexBuffers(commandBuffer, 0, 2, vertexBuffers, vertexOffsets);

		if(!avIndices.empty())
		{
			VkDeviceSize indexOffset = 0;
			void* pIndexMemory = NULL;
			const VkDeviceSize indexSize = avIndices.size() * sizeof(unsigned int);
			if(!AllocateRing(frame.mIndexRing, indexSize, sizeof(unsigned int),
				indexOffset, pIndexMemory)) return false;
			std::memcpy(pIndexMemory, &avIndices[0], (size_t)indexSize);
			vkCmdBindIndexBuffer(commandBuffer, frame.mIndexRing.mBuffer,
				indexOffset, VK_INDEX_TYPE_UINT32);
			vkCmdDrawIndexed(commandBuffer, (unsigned int)avIndices.size(), 1, 0, 0, 0);
		}
		else
		{
			vkCmdDraw(commandBuffer, (unsigned int)avVertices.size(), 1, 0, 0);
		}
		return true;
	}

	void cLowLevelGraphicsVulkan::SetBoundVertexBuffer(cVertexBufferVulkan* apBuffer)
	{
		mpImpl->mpBoundVertexBuffer = apBuffer;
	}

	bool cLowLevelGraphicsVulkan::DrawVertexBuffer(cVertexBufferVulkan* apBuffer,
		eVertexBufferDrawType aDrawType, const unsigned int* apOverrideIndices,
		int alOverrideCount)
	{
		if(apBuffer == NULL || !apBuffer->IsCompiled()) return false;
		if(!EnsureFrameActive() || !apBuffer->PrepareForDraw()) return false;
		cVulkanProgram* pProgram = mpImpl->GetDrawProgram();
		const bool hasVertexColor =
			(apBuffer->GetVertexElementFlags() & eVertexElementFlag_Color0) != 0;

		const unsigned int* pSourceIndices = apOverrideIndices;
		int sourceCount = alOverrideCount;
		if(pSourceIndices == NULL)
		{
			pSourceIndices = apBuffer->GetIndices();
			sourceCount = apBuffer->GetDrawIndexCount();
		}

		std::vector<unsigned int> sequential;
		if(pSourceIndices == NULL && apBuffer->GetUploadedVertexNum() > 0)
		{
			sequential.resize(apBuffer->GetUploadedVertexNum());
			for(size_t i = 0; i < sequential.size(); ++i) sequential[i] = (unsigned int)i;
			pSourceIndices = &sequential[0];
			sourceCount = (int)sequential.size();
		}

		std::vector<unsigned int> converted;
		eVertexBufferDrawType pipelineDrawType = aDrawType;
		if(pSourceIndices != NULL && sourceCount > 0)
		{
			switch(aDrawType)
			{
			case eVertexBufferDrawType_Quad:
				pipelineDrawType = eVertexBufferDrawType_Tri;
				for(int i = 0; i + 3 < sourceCount; i += 4)
				{
					converted.push_back(pSourceIndices[i]);
					converted.push_back(pSourceIndices[i + 1]);
					converted.push_back(pSourceIndices[i + 2]);
					converted.push_back(pSourceIndices[i + 2]);
					converted.push_back(pSourceIndices[i + 3]);
					converted.push_back(pSourceIndices[i]);
				}
				break;
			case eVertexBufferDrawType_QuadStrip:
				pipelineDrawType = eVertexBufferDrawType_Tri;
				for(int i = 0; i + 3 < sourceCount; i += 2)
				{
					converted.push_back(pSourceIndices[i]);
					converted.push_back(pSourceIndices[i + 1]);
					converted.push_back(pSourceIndices[i + 3]);
					converted.push_back(pSourceIndices[i]);
					converted.push_back(pSourceIndices[i + 3]);
					converted.push_back(pSourceIndices[i + 2]);
				}
				break;
			case eVertexBufferDrawType_TriFan:
				pipelineDrawType = eVertexBufferDrawType_Tri;
				for(int i = 1; i + 1 < sourceCount; ++i)
				{
					converted.push_back(pSourceIndices[0]);
					converted.push_back(pSourceIndices[i]);
					converted.push_back(pSourceIndices[i + 1]);
				}
				break;
			case eVertexBufferDrawType_LineLoop:
				pipelineDrawType = eVertexBufferDrawType_Line;
				for(int i = 0; i < sourceCount; ++i)
				{
					converted.push_back(pSourceIndices[i]);
					converted.push_back(pSourceIndices[(i + 1) % sourceCount]);
				}
				break;
			default:
				break;
			}
		}

		if(!mpImpl->BindDrawState(this, pProgram, pipelineDrawType,
			apBuffer->GetVulkanBindingDescription(),
			apBuffer->GetVulkanAttributeDescriptions(), hasVertexColor)) return false;
		VkCommandBuffer commandBuffer = GetCurrentCommandBuffer();
		if(apBuffer->GetVulkanVertexBuffer() == VK_NULL_HANDLE) return false;
		const VkBuffer vertexBuffers[2] = {
			apBuffer->GetVulkanVertexBuffer(),
			mpImpl->mDefaultVertexAttributes.mBuffer
		};
		const VkDeviceSize vertexOffsets[2] = {0, 0};
		vkCmdBindVertexBuffers(commandBuffer, 0, 2, vertexBuffers, vertexOffsets);

		const bool needsUpload = apOverrideIndices != NULL || !converted.empty() ||
			(pSourceIndices == (sequential.empty() ? NULL : &sequential[0]));
		if(needsUpload && pSourceIndices != NULL)
		{
			const unsigned int* pIndices = !converted.empty() ? &converted[0] : pSourceIndices;
			const int count = !converted.empty() ? (int)converted.size() : sourceCount;
			cFrameResources& frame = mpImpl->mvFrameResources[
				mpImpl->mContext.GetCurrentFrameIndex()];
			VkDeviceSize indexOffset = 0;
			void* pIndexMemory = NULL;
			const VkDeviceSize indexSize = count * sizeof(unsigned int);
			if(!mpImpl->AllocateRing(frame.mIndexRing, indexSize, sizeof(unsigned int),
				indexOffset, pIndexMemory)) return false;
			std::memcpy(pIndexMemory, pIndices, (size_t)indexSize);
			vkCmdBindIndexBuffer(commandBuffer, frame.mIndexRing.mBuffer,
				indexOffset, VK_INDEX_TYPE_UINT32);
			vkCmdDrawIndexed(commandBuffer, count, 1, 0, 0, 0);
		}
		else if(apBuffer->GetVulkanIndexBuffer() != VK_NULL_HANDLE && sourceCount > 0)
		{
			vkCmdBindIndexBuffer(commandBuffer, apBuffer->GetVulkanIndexBuffer(), 0,
				VK_INDEX_TYPE_UINT32);
			vkCmdDrawIndexed(commandBuffer, sourceCount, 1, 0, 0, 0);
		}
		else
		{
			vkCmdDraw(commandBuffer, apBuffer->GetUploadedVertexNum(), 1, 0, 0);
		}
		return true;
	}

	void cLowLevelGraphicsVulkan::ClearFrameBuffer(tClearFrameBufferFlag aFlags)
	{
		if(!EnsureFrameActive()) return;
		mpImpl->EndRendering(this, false);
		if(aFlags == 0) return;
		cVector2l targetSize;
		if(mpImpl->mpFrameBuffer != NULL)
			targetSize = mpImpl->mpFrameBuffer->GetSize();
		else
		{
			const VkExtent2D swapchainExtent = mpImpl->mContext.GetSwapchainExtent();
			targetSize = cVector2l((int)swapchainExtent.width,
				(int)swapchainExtent.height);
		}
		const cVulkanRenderRect renderArea = VulkanCalculateClearRect(
			mpImpl->mvFrameBufferPos.x, mpImpl->mvFrameBufferPos.y,
			mpImpl->mvFrameBufferSize.x, mpImpl->mvFrameBufferSize.y,
			targetSize.x, targetSize.y, false, 0, 0, 0, 0);
		const cVulkanRenderRect clearRect = VulkanCalculateClearRect(
			mpImpl->mvFrameBufferPos.x, mpImpl->mvFrameBufferPos.y,
			mpImpl->mvFrameBufferSize.x, mpImpl->mvFrameBufferSize.y,
			targetSize.x, targetSize.y, mpImpl->mbScissor,
			mpImpl->mvScissorPos.x, mpImpl->mvScissorPos.y,
			mpImpl->mvScissorSize.x, mpImpl->mvScissorSize.y);
		if(clearRect.IsEmpty()) return;
		if(clearRect == renderArea)
		{
			// Attachment loadOp clears apply to the dynamic render area, not the
			// complete allocation. This is the cheapest path for both full and
			// logical-size clears and avoids loading tiles that are immediately
			// discarded.
			mpImpl->BeginRendering(this, aFlags);
			return;
		}
		VkCommandBuffer commandBuffer = GetCurrentCommandBuffer();
		std::vector<VkClearAttachment> clears;

		if(mpImpl->mpFrameBuffer == NULL)
		{
			if((aFlags & eClearFrameBufferFlag_Color) != 0)
			{
				VkClearAttachment clear;
				std::memset(&clear, 0, sizeof(clear));
				clear.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
				clear.colorAttachment = 0;
				clear.clearValue.color.float32[0] = mpImpl->mClearColor.r;
				clear.clearValue.color.float32[1] = mpImpl->mClearColor.g;
				clear.clearValue.color.float32[2] = mpImpl->mClearColor.b;
				clear.clearValue.color.float32[3] = mpImpl->mClearColor.a;
				clears.push_back(clear);
			}
			if((aFlags & (eClearFrameBufferFlag_Depth | eClearFrameBufferFlag_Stencil)) != 0 &&
			   mpImpl->mpScreenDepth != NULL && mpImpl->mpScreenDepth->IsValid())
			{
				VkClearAttachment clear;
				std::memset(&clear, 0, sizeof(clear));
				if((aFlags & eClearFrameBufferFlag_Depth) != 0)
					clear.aspectMask |= VK_IMAGE_ASPECT_DEPTH_BIT;
				if((aFlags & eClearFrameBufferFlag_Stencil) != 0)
					clear.aspectMask |= VK_IMAGE_ASPECT_STENCIL_BIT;
				clear.aspectMask &= mpImpl->mpScreenDepth->GetVulkanAspectMask();
				clear.clearValue.depthStencil.depth = mpImpl->mfClearDepth;
				clear.clearValue.depthStencil.stencil =
					(unsigned int)mpImpl->mlClearStencil;
				if(clear.aspectMask != 0) clears.push_back(clear);
			}
		}
		else
		{
			cFrameBufferVulkan* pFrameBuffer =
				dynamic_cast<cFrameBufferVulkan*>(mpImpl->mpFrameBuffer);
			if(pFrameBuffer == NULL || !pFrameBuffer->TransitionForRendering(commandBuffer)) return;
			if((aFlags & eClearFrameBufferFlag_Color) != 0)
			{
				for(int output = 0; output < mpImpl->mlDrawTargetCount; ++output)
				{
					const int attachment = mpImpl->mvDrawTargets[output];
					if(attachment < 0 || attachment >= kMaxDrawColorBuffers ||
					   pFrameBuffer->GetColorImageView(attachment) == VK_NULL_HANDLE) continue;
					VkClearAttachment clear;
					std::memset(&clear, 0, sizeof(clear));
					clear.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
					clear.colorAttachment = output;
					clear.clearValue.color.float32[0] = mpImpl->mClearColor.r;
					clear.clearValue.color.float32[1] = mpImpl->mClearColor.g;
					clear.clearValue.color.float32[2] = mpImpl->mClearColor.b;
					clear.clearValue.color.float32[3] = mpImpl->mClearColor.a;
					clears.push_back(clear);
				}
			}
			if((aFlags & (eClearFrameBufferFlag_Depth | eClearFrameBufferFlag_Stencil)) != 0 &&
			   pFrameBuffer->GetDepthImageView() != VK_NULL_HANDLE)
			{
				VkClearAttachment clear;
				std::memset(&clear, 0, sizeof(clear));
				if((aFlags & eClearFrameBufferFlag_Depth) != 0)
					clear.aspectMask |= VK_IMAGE_ASPECT_DEPTH_BIT;
				if((aFlags & eClearFrameBufferFlag_Stencil) != 0)
					clear.aspectMask |= VK_IMAGE_ASPECT_STENCIL_BIT;
				clear.aspectMask &= pFrameBuffer->GetDepthAspect();
				clear.clearValue.depthStencil.depth = mpImpl->mfClearDepth;
				clear.clearValue.depthStencil.stencil = (unsigned int)mpImpl->mlClearStencil;
				if(clear.aspectMask != 0) clears.push_back(clear);
			}
		}

		if(!clears.empty() && mpImpl->BeginRendering(this))
		{
			VkClearRect rect;
			std::memset(&rect, 0, sizeof(rect));
			rect.rect.offset.x = clearRect.mlX;
			rect.rect.offset.y = clearRect.mlY;
			rect.rect.extent.width = (unsigned int)clearRect.mlWidth;
			rect.rect.extent.height = (unsigned int)clearRect.mlHeight;
			rect.layerCount = 1;
			vkCmdClearAttachments(commandBuffer, (unsigned int)clears.size(),
				&clears[0], 1, &rect);
		}
	}

	void cLowLevelGraphicsVulkan::SetClearColor(const cColor& aCol) { mpImpl->mClearColor = aCol; }
	void cLowLevelGraphicsVulkan::SetClearDepth(float afDepth) { mpImpl->mfClearDepth = afDepth; }
	void cLowLevelGraphicsVulkan::SetClearStencil(int alVal) { mpImpl->mlClearStencil = alVal; }

	void cLowLevelGraphicsVulkan::FlushRendering()
	{
		if(!mpImpl->mContext.IsFrameActive()) return;
		// Vulkan commands are already recorded as draw calls arrive. Closing the
		// dynamic-rendering scope is enough to preserve HPL's ordering contract;
		// submitting and waiting here would serialize every frame before present.
		mpImpl->EndRendering(this, false);
	}

	bool cLowLevelGraphicsVulkan::SubmitFrameCommandsAndWait()
	{
		if(!mpImpl->mContext.IsFrameActive())
		{
			// A query can belong to an already submitted frame. There is no current
			// command buffer to submit in that case, but its queue work must finish
			// before a synchronous result consumer proceeds.
			mpImpl->mContext.WaitIdle();
			++mpImpl->mlSubmissionGeneration;
			return true;
		}

		mpImpl->EndRendering(this, false);
		if(mpImpl->mContext.SubmitFrameCommandsAndWait())
		{
			mpImpl->mBoundGraphicsPipeline = VK_NULL_HANDLE;
			++mpImpl->mlSubmissionGeneration;
			return true;
		}
		Error("[Vulkan] Failed to submit and wait for partial-frame commands.\n");
		return false;
	}

	uint64_t cLowLevelGraphicsVulkan::GetVulkanSubmissionGeneration() const
	{
		return mpImpl->mlSubmissionGeneration;
	}

	void cLowLevelGraphicsVulkan::InvalidatePipelinesForProgram(
		const cVulkanProgram* apProgram)
	{
		if(apProgram == NULL || mpImpl == NULL) return;
		const uint64_t instance = apProgram->GetCacheIdentity().mlInstance;
		WaitDeviceIdle();
		const VkDevice device = GetVulkanDevice();
		for(std::map<cPipelineKey, VkPipeline>::iterator it = mpImpl->mPipelines.begin();
			it != mpImpl->mPipelines.end();)
		{
			if(it->first.mlProgramInstance != instance)
			{
				++it;
				continue;
			}
			if(device != VK_NULL_HANDLE && it->second != VK_NULL_HANDLE)
				vkDestroyPipeline(device, it->second, NULL);
			mpImpl->mPipelines.erase(it++);
		}
		mpImpl->mbHasLastPipeline = false;
		mpImpl->mLastPipeline = VK_NULL_HANDLE;
		mpImpl->mBoundGraphicsPipeline = VK_NULL_HANDLE;
	}

	void cLowLevelGraphicsVulkan::WaitAndFinishRendering()
	{
		if(mpImpl->mContext.IsFrameActive()) SubmitFrameCommandsAndWait();
		mpImpl->mContext.WaitIdle();
	}

	void cLowLevelGraphicsVulkan::SwapBuffers()
	{
		if(!PresentActiveFrame())
			Error("[Vulkan] Failed to present frame.\n");
	}

	void cLowLevelGraphicsVulkan::SetCurrentFrameBuffer(iFrameBuffer* apFrameBuffer,
		const cVector2l& avPos, const cVector2l& avSize)
	{
		const bool frameBufferChanged = mpImpl->mpFrameBuffer != apFrameBuffer;
		if(mpImpl->mpFrameBuffer == apFrameBuffer && mpImpl->mvFrameBufferPos == avPos &&
		   mpImpl->mvFrameBufferSize == avSize) return;
		mpImpl->EndRendering(this, mpImpl->mpFrameBuffer != NULL);
		if(mpImpl->mpFrameBuffer != NULL)
			mpImpl->mpFrameBuffer->PostBindUpdate();
		mpImpl->mpFrameBuffer = apFrameBuffer;
		mpImpl->mvFrameBufferPos = avPos;
		mpImpl->mvFrameBufferSize = avSize;
		if(apFrameBuffer != NULL)
		{
			cFrameBufferVulkan* pFrameBuffer = dynamic_cast<cFrameBufferVulkan*>(apFrameBuffer);
			if(pFrameBuffer == NULL || (!pFrameBuffer->IsCompiled() &&
			   !pFrameBuffer->CompileAndValidate()))
				Error("[Vulkan] Could not bind framebuffer '%s'.\n", apFrameBuffer->GetName().c_str());
			else if(frameBufferChanged)
			{
				// FrameBufferGL::CompileAndValidate selects every attached color
				// buffer as a draw target. Mirror that FBO state here so legacy
				// callers get all MRT outputs without an explicit
				// SetFrameBufferDrawTargets call.
				mpImpl->mlDrawTargetCount = 0;
				const unsigned int attachmentCount = pFrameBuffer->GetColorAttachmentCount();
				for(unsigned int attachment = 0;
					attachment < attachmentCount &&
					mpImpl->mlDrawTargetCount < kMaxDrawColorBuffers; ++attachment)
				{
					if(pFrameBuffer->GetColorImageView(attachment) == VK_NULL_HANDLE) continue;
					mpImpl->mvDrawTargets[mpImpl->mlDrawTargetCount++] = (int)attachment;
				}
			}
		}
		else if(frameBufferChanged)
		{
			mpImpl->mlDrawTargetCount = 1;
			mpImpl->mvDrawTargets[0] = 0;
		}
	}

	iFrameBuffer* cLowLevelGraphicsVulkan::GetCurrentFrameBuffer()
	{
		return mpImpl->mpFrameBuffer;
	}

	void cLowLevelGraphicsVulkan::SetFrameBufferDrawTargets(int* apTargets,
		int alNumOfTargets)
	{
		mpImpl->EndRendering(this, false);
		mpImpl->mlDrawTargetCount = std::max(0, std::min(kMaxDrawColorBuffers,
			alNumOfTargets));
		for(int i = 0; i < mpImpl->mlDrawTargetCount; ++i)
			mpImpl->mvDrawTargets[i] = apTargets != NULL ? apTargets[i] : i;
	}

	void cLowLevelGraphicsVulkan::CopyFrameBufferToTexure(iTexture* apTex,
		const cVector2l& avPos, const cVector2l& avSize, const cVector2l& avTexOffset)
	{
		cVulkanTexture* pTexture = dynamic_cast<cVulkanTexture*>(apTex);
		if(pTexture == NULL || !pTexture->IsValid() || !EnsureFrameActive()) return;
		mpImpl->EndRendering(this, false);
		if(mpImpl->mpFrameBuffer == NULL &&
		   !mpImpl->MaterializeDefaultTargetClear()) return;
		VkCommandBuffer commandBuffer = GetCurrentCommandBuffer();

		VkImage sourceImage = VK_NULL_HANDLE;
		VkImageLayout oldSourceLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		cVulkanTexture* pSourceTexture = NULL;
		if(mpImpl->mpFrameBuffer == NULL)
		{
			sourceImage = mpImpl->GetDefaultColorImage();
			oldSourceLayout = mpImpl->GetDefaultColorImageLayout();
			mpImpl->TransitionDefaultColorTarget(VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
				VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);
		}
		else
		{
			cFrameBufferVulkan* pFrameBuffer = dynamic_cast<cFrameBufferVulkan*>(mpImpl->mpFrameBuffer);
			if(pFrameBuffer == NULL) return;
			pSourceTexture = pFrameBuffer->GetColorTexture(0);
			if(pSourceTexture == NULL) return;
			sourceImage = pSourceTexture->GetVulkanImage();
			oldSourceLayout = pSourceTexture->GetVulkanImageLayout();
			pSourceTexture->TransitionLayout(commandBuffer, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
				VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
				VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT);
		}
		const VkImageLayout oldDestLayout = pTexture->GetVulkanImageLayout();
		pTexture->TransitionLayout(commandBuffer, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
			VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
			VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
			VK_ACCESS_TRANSFER_WRITE_BIT);

		VkImageCopy region;
		std::memset(&region, 0, sizeof(region));
		region.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		region.srcSubresource.layerCount = 1;
		region.srcOffset.x = avPos.x;
		region.srcOffset.y = avPos.y;
		region.dstSubresource.aspectMask = pTexture->GetVulkanAspectMask();
		region.dstSubresource.layerCount = 1;
		region.dstOffset.x = avTexOffset.x;
		region.dstOffset.y = avTexOffset.y;
		region.extent.width = (unsigned int)std::max(0, avSize.x);
		region.extent.height = (unsigned int)std::max(0, avSize.y);
		region.extent.depth = 1;
		vkCmdCopyImage(commandBuffer, sourceImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
			pTexture->GetVulkanImage(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

		pTexture->TransitionLayout(commandBuffer, oldDestLayout,
			VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
			VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT);
		if(pSourceTexture != NULL)
			pSourceTexture->TransitionLayout(commandBuffer, oldSourceLayout,
				VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
				VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_MEMORY_READ_BIT |
					VK_ACCESS_MEMORY_WRITE_BIT);
		else
			mpImpl->TransitionDefaultColorTarget(oldSourceLayout,
				VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
				VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
	}

	cBitmap* cLowLevelGraphicsVulkan::CopyFrameBufferToBitmap(
		const cVector2l& avScreenPos, const cVector2l& avScreenSize)
	{
		if(!EnsureFrameActive()) return NULL;
		mpImpl->EndRendering(this, false);
		if(mpImpl->mpFrameBuffer == NULL &&
		   !mpImpl->MaterializeDefaultTargetClear()) return NULL;

		VkImage sourceImage = VK_NULL_HANDLE;
		VkFormat sourceFormat = VK_FORMAT_UNDEFINED;
		VkImageLayout oldSourceLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		cVulkanTexture* pSourceTexture = NULL;
		cVector2l targetSize = mpImpl->mvScreenSize;
		if(mpImpl->mpFrameBuffer == NULL)
		{
			sourceImage = mpImpl->GetDefaultColorImage();
			sourceFormat = mpImpl->mContext.GetSwapchainFormat();
			oldSourceLayout = mpImpl->GetDefaultColorImageLayout();
		}
		else
		{
			cFrameBufferVulkan* pFrameBuffer =
				dynamic_cast<cFrameBufferVulkan*>(mpImpl->mpFrameBuffer);
			if(pFrameBuffer == NULL) return NULL;
			pSourceTexture = pFrameBuffer->GetColorTexture(0);
			if(pSourceTexture == NULL) return NULL;
			sourceImage = pSourceTexture->GetVulkanImage();
			sourceFormat = pSourceTexture->GetVulkanFormat();
			oldSourceLayout = pSourceTexture->GetVulkanImageLayout();
			targetSize = pFrameBuffer->GetSize();
		}

		const bool sourceIsRgba = sourceFormat == VK_FORMAT_R8G8B8A8_UNORM ||
			sourceFormat == VK_FORMAT_R8G8B8A8_SRGB;
		const bool sourceIsBgra = sourceFormat == VK_FORMAT_B8G8R8A8_UNORM ||
			sourceFormat == VK_FORMAT_B8G8R8A8_SRGB;
		if(sourceImage == VK_NULL_HANDLE || (!sourceIsRgba && !sourceIsBgra))
		{
			Warning("[Vulkan] Framebuffer readback does not support VkFormat %d.\n",
				(int)sourceFormat);
			return NULL;
		}

		cVector2l viewportSize = mpImpl->mvFrameBufferSize;
		if(viewportSize.x <= 0 || viewportSize.y <= 0) viewportSize = targetSize;
		cVector2l copySize = avScreenSize;
		if(copySize.x <= 0) copySize.x = viewportSize.x;
		if(copySize.y <= 0) copySize.y = viewportSize.y;
		cVector2l copyPos = mpImpl->mvFrameBufferPos + avScreenPos;
		copyPos.x = std::max(0, std::min(copyPos.x, targetSize.x));
		copyPos.y = std::max(0, std::min(copyPos.y, targetSize.y));
		copySize.x = std::max(0, std::min(copySize.x, targetSize.x - copyPos.x));
		copySize.y = std::max(0, std::min(copySize.y, targetSize.y - copyPos.y));
		if(copySize.x == 0 || copySize.y == 0) return NULL;

		const VkDeviceSize dataSize = (VkDeviceSize)copySize.x *
			(VkDeviceSize)copySize.y * 4u;
		VkBuffer readbackBuffer = VK_NULL_HANDLE;
		VkDeviceMemory readbackMemory = VK_NULL_HANDLE;
		VkBufferCreateInfo bufferInfo;
		std::memset(&bufferInfo, 0, sizeof(bufferInfo));
		bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
		bufferInfo.size = dataSize;
		bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
		bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
		VkResult result = vkCreateBuffer(GetVulkanDevice(), &bufferInfo, NULL,
			&readbackBuffer);
		if(result != VK_SUCCESS) return NULL;

		VkMemoryRequirements requirements;
		vkGetBufferMemoryRequirements(GetVulkanDevice(), readbackBuffer, &requirements);
		const unsigned int memoryType = FindMemoryType(requirements.memoryTypeBits,
			VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
		if(memoryType == std::numeric_limits<unsigned int>::max())
		{
			vkDestroyBuffer(GetVulkanDevice(), readbackBuffer, NULL);
			return NULL;
		}
		VkMemoryAllocateInfo allocationInfo;
		std::memset(&allocationInfo, 0, sizeof(allocationInfo));
		allocationInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
		allocationInfo.allocationSize = requirements.size;
		allocationInfo.memoryTypeIndex = memoryType;
		result = vkAllocateMemory(GetVulkanDevice(), &allocationInfo, NULL,
			&readbackMemory);
		if(result == VK_SUCCESS)
			result = vkBindBufferMemory(GetVulkanDevice(), readbackBuffer,
				readbackMemory, 0);
		if(result != VK_SUCCESS)
		{
			if(readbackMemory != VK_NULL_HANDLE)
				vkFreeMemory(GetVulkanDevice(), readbackMemory, NULL);
			vkDestroyBuffer(GetVulkanDevice(), readbackBuffer, NULL);
			return NULL;
		}

		VkCommandBuffer commandBuffer = GetCurrentCommandBuffer();
		if(pSourceTexture != NULL)
			pSourceTexture->TransitionLayout(commandBuffer,
				VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
				VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
				VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT);
		else
			mpImpl->TransitionDefaultColorTarget(
				VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
				VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);

		VkBufferImageCopy copyRegion;
		std::memset(&copyRegion, 0, sizeof(copyRegion));
		copyRegion.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		copyRegion.imageSubresource.layerCount = 1;
		copyRegion.imageOffset.x = copyPos.x;
		copyRegion.imageOffset.y = copyPos.y;
		copyRegion.imageExtent.width = (unsigned int)copySize.x;
		copyRegion.imageExtent.height = (unsigned int)copySize.y;
		copyRegion.imageExtent.depth = 1;
		vkCmdCopyImageToBuffer(commandBuffer, sourceImage,
			VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readbackBuffer, 1, &copyRegion);

		if(pSourceTexture != NULL)
			pSourceTexture->TransitionLayout(commandBuffer, oldSourceLayout,
				VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
				VK_ACCESS_TRANSFER_READ_BIT,
				VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT);
		else
			mpImpl->TransitionDefaultColorTarget(oldSourceLayout,
				VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
				VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);

		if(!SubmitFrameCommandsAndWait())
		{
			mpImpl->mContext.WaitIdle();
			vkFreeMemory(GetVulkanDevice(), readbackMemory, NULL);
			vkDestroyBuffer(GetVulkanDevice(), readbackBuffer, NULL);
			return NULL;
		}

		void* pMapped = NULL;
		result = vkMapMemory(GetVulkanDevice(), readbackMemory, 0, dataSize, 0,
			&pMapped);
		cBitmap* pBitmap = NULL;
		if(result == VK_SUCCESS)
		{
			pBitmap = hplNew(cBitmap, ());
			pBitmap->CreateData(cVector3l(copySize.x, copySize.y, 1),
				ePixelFormat_RGBA, 0, 0);
			const unsigned char* pSource = static_cast<const unsigned char*>(pMapped);
			unsigned char* pDestination = pBitmap->GetData(0, 0)->mpData;
			const size_t rowBytes = (size_t)copySize.x * 4u;
			for(int y = 0; y < copySize.y; ++y)
			{
				const unsigned char* pSourceRow = pSource +
					(size_t)y * rowBytes;
				// Preserve the legacy glReadPixels bottom-up bitmap convention.
				unsigned char* pDestinationRow = pDestination +
					(size_t)(copySize.y - 1 - y) * rowBytes;
				if(sourceIsRgba)
					std::memcpy(pDestinationRow, pSourceRow, rowBytes);
				else
				{
					for(int x = 0; x < copySize.x; ++x)
					{
						pDestinationRow[x * 4 + 0] = pSourceRow[x * 4 + 2];
						pDestinationRow[x * 4 + 1] = pSourceRow[x * 4 + 1];
						pDestinationRow[x * 4 + 2] = pSourceRow[x * 4 + 0];
						pDestinationRow[x * 4 + 3] = pSourceRow[x * 4 + 3];
					}
				}
			}
			vkUnmapMemory(GetVulkanDevice(), readbackMemory);
		}
		else
			Error("[Vulkan] Could not map framebuffer readback memory (%d).\n",
				(int)result);

		vkFreeMemory(GetVulkanDevice(), readbackMemory, NULL);
		vkDestroyBuffer(GetVulkanDevice(), readbackBuffer, NULL);
		return pBitmap;
	}

	void cLowLevelGraphicsVulkan::SetColorWriteActive(bool abR, bool abG,
		bool abB, bool abA)
	{
		mpImpl->mbColorWriteR = abR; mpImpl->mbColorWriteG = abG;
		mpImpl->mbColorWriteB = abB; mpImpl->mbColorWriteA = abA;
	}
	void cLowLevelGraphicsVulkan::SetDepthWriteActive(bool abX) { mpImpl->mbDepthWrite = abX; }
	void cLowLevelGraphicsVulkan::SetCullActive(bool abX) { mpImpl->mbCull = abX; }
	void cLowLevelGraphicsVulkan::SetCullMode(eCullMode aMode) { mpImpl->mCullMode = aMode; }
	void cLowLevelGraphicsVulkan::SetDepthTestActive(bool abX) { mpImpl->mbDepthTest = abX; }
	void cLowLevelGraphicsVulkan::SetDepthTestFunc(eDepthTestFunc aFunc) { mpImpl->mDepthFunc = aFunc; }
	void cLowLevelGraphicsVulkan::SetAlphaTestActive(bool abX) { mpImpl->mbAlphaTest = abX; }
	void cLowLevelGraphicsVulkan::SetAlphaTestFunc(eAlphaTestFunc aFunc, float afRef)
	{
		mpImpl->mAlphaFunc = aFunc; mpImpl->mfAlphaRef = afRef;
	}
	void cLowLevelGraphicsVulkan::SetStencilActive(bool abX) { mpImpl->mbStencil = abX; }
	void cLowLevelGraphicsVulkan::SetStencilWriteMask(unsigned int alMask)
	{
		mpImpl->mlStencilWriteMask = alMask;
	}
	void cLowLevelGraphicsVulkan::SetStencil(eStencilFunc aFunc, int alRef,
		unsigned int aMask, eStencilOp aFailOp, eStencilOp aZFailOp,
		eStencilOp aZPassOp)
	{
		mpImpl->mbTwoSidedStencil = false;
		mpImpl->mlStencilRef = (unsigned int)alRef;
		mpImpl->mFrontStencil.compareOp = ToVulkanCompare(aFunc);
		mpImpl->mFrontStencil.compareMask = aMask;
		mpImpl->mFrontStencil.failOp = ToVulkanStencilOp(aFailOp);
		mpImpl->mFrontStencil.depthFailOp = ToVulkanStencilOp(aZFailOp);
		mpImpl->mFrontStencil.passOp = ToVulkanStencilOp(aZPassOp);
		mpImpl->mBackStencil = mpImpl->mFrontStencil;
	}
	void cLowLevelGraphicsVulkan::SetStencilTwoSide(eStencilFunc aFrontFunc,
		eStencilFunc aBackFunc, int alRef, unsigned int aMask,
		eStencilOp aFrontFailOp, eStencilOp aFrontZFailOp,
		eStencilOp aFrontZPassOp, eStencilOp aBackFailOp,
		eStencilOp aBackZFailOp, eStencilOp aBackZPassOp)
	{
		mpImpl->mbTwoSidedStencil = true;
		mpImpl->mlStencilRef = (unsigned int)alRef;
		mpImpl->mFrontStencil.compareOp = ToVulkanCompare(aFrontFunc);
		mpImpl->mFrontStencil.compareMask = aMask;
		mpImpl->mFrontStencil.failOp = ToVulkanStencilOp(aFrontFailOp);
		mpImpl->mFrontStencil.depthFailOp = ToVulkanStencilOp(aFrontZFailOp);
		mpImpl->mFrontStencil.passOp = ToVulkanStencilOp(aFrontZPassOp);
		mpImpl->mBackStencil.compareOp = ToVulkanCompare(aBackFunc);
		mpImpl->mBackStencil.compareMask = aMask;
		mpImpl->mBackStencil.failOp = ToVulkanStencilOp(aBackFailOp);
		mpImpl->mBackStencil.depthFailOp = ToVulkanStencilOp(aBackZFailOp);
		mpImpl->mBackStencil.passOp = ToVulkanStencilOp(aBackZPassOp);
	}
	void cLowLevelGraphicsVulkan::SetScissorActive(bool abX) { mpImpl->mbScissor = abX; }
	void cLowLevelGraphicsVulkan::SetScissorRect(const cVector2l& avPos,
		const cVector2l& avSize)
	{
		mpImpl->mvScissorPos = avPos; mpImpl->mvScissorSize = avSize;
	}
	void cLowLevelGraphicsVulkan::SetClipPlane(int alIdx, const cPlanef& aPlane)
	{
		if(alIdx >= 0 && alIdx < kMaxClipPlanes) mpImpl->mvClipPlanes[alIdx] = aPlane;
	}
	cPlanef cLowLevelGraphicsVulkan::GetClipPlane(int alIdx)
	{
		return alIdx >= 0 && alIdx < kMaxClipPlanes ? mpImpl->mvClipPlanes[alIdx] : cPlanef();
	}
	void cLowLevelGraphicsVulkan::SetClipPlaneActive(int alIdx, bool abX)
	{
		if(alIdx >= 0 && alIdx < kMaxClipPlanes) mpImpl->mbClipPlaneActive[alIdx] = abX;
	}
	void cLowLevelGraphicsVulkan::SetColor(const cColor& aColor) { mpImpl->mColor = aColor; }
	void cLowLevelGraphicsVulkan::SetBlendActive(bool abX) { mpImpl->mbBlend = abX; }
	void cLowLevelGraphicsVulkan::SetBlendFunc(eBlendFunc aSrcFactor,
		eBlendFunc aDestFactor)
	{
		mpImpl->mSrcColorBlend = mpImpl->mSrcAlphaBlend = aSrcFactor;
		mpImpl->mDstColorBlend = mpImpl->mDstAlphaBlend = aDestFactor;
	}
	void cLowLevelGraphicsVulkan::SetBlendFuncSeparate(eBlendFunc aSrcFactorColor,
		eBlendFunc aDestFactorColor, eBlendFunc aSrcFactorAlpha,
		eBlendFunc aDestFactorAlpha)
	{
		mpImpl->mSrcColorBlend = aSrcFactorColor;
		mpImpl->mDstColorBlend = aDestFactorColor;
		mpImpl->mSrcAlphaBlend = aSrcFactorAlpha;
		mpImpl->mDstAlphaBlend = aDestFactorAlpha;
	}
	void cLowLevelGraphicsVulkan::SetPolygonOffsetActive(bool abX)
	{
		mpImpl->mbPolygonOffset = abX;
	}
	void cLowLevelGraphicsVulkan::SetPolygonOffset(float afBias, float afSlopeScaleBias)
	{
		mpImpl->mfDepthBias = afBias; mpImpl->mfSlopeBias = afSlopeScaleBias;
	}

	void cLowLevelGraphicsVulkan::PushMatrix(eMatrix aMtxType)
	{
		if(aMtxType >= 0 && aMtxType < eMatrix_LastEnum)
			mpImpl->mvMatrixStacks[aMtxType].push_back(mpImpl->mvMatrices[aMtxType]);
	}
	void cLowLevelGraphicsVulkan::PopMatrix(eMatrix aMtxType)
	{
		if(aMtxType < 0 || aMtxType >= eMatrix_LastEnum ||
		   mpImpl->mvMatrixStacks[aMtxType].empty()) return;
		mpImpl->mvMatrices[aMtxType] = mpImpl->mvMatrixStacks[aMtxType].back();
		mpImpl->mvMatrixStacks[aMtxType].pop_back();
	}
	void cLowLevelGraphicsVulkan::SetIdentityMatrix(eMatrix aMtxType)
	{
		if(aMtxType >= 0 && aMtxType < eMatrix_LastEnum)
			mpImpl->mvMatrices[aMtxType] = cMatrixf::Identity;
	}
	void cLowLevelGraphicsVulkan::SetMatrix(eMatrix aMtxType, const cMatrixf& aMtx)
	{
		if(aMtxType >= 0 && aMtxType < eMatrix_LastEnum)
			mpImpl->mvMatrices[aMtxType] = aMtx;
	}
	void cLowLevelGraphicsVulkan::SetOrthoProjection(const cVector2f& avSize,
		float afMin, float afMax)
	{
		mpImpl->mvMatrices[eMatrix_Projection] = MakeOrtho(0, avSize.x,
			avSize.y, 0, afMin, afMax);
	}
	void cLowLevelGraphicsVulkan::SetOrthoProjection(const cVector3f& avMin,
		const cVector3f& avMax)
	{
		mpImpl->mvMatrices[eMatrix_Projection] = MakeOrtho(avMin.x, avMax.x,
			avMax.y, avMin.y, avMin.z, avMax.z);
	}

	void cLowLevelGraphicsVulkan::SetTexture(unsigned int alUnit, iTexture* apTex)
	{
		if(alUnit >= kMaxTextureUnits) return;
		mpImpl->mpTextures[alUnit] = apTex;
	}
	void cLowLevelGraphicsVulkan::SetActiveTextureUnit(unsigned int alUnit)
	{
		if(alUnit < kMaxTextureUnits) mpImpl->mlActiveTextureUnit = alUnit;
	}
	void cLowLevelGraphicsVulkan::SetTextureEnv(eTextureParam, int)
	{
		// Shipped HPL game paths use the default fixed modulate mode. Custom
		// texture-env combiners were part of the old editor-facing GL interface.
	}
	void cLowLevelGraphicsVulkan::SetTextureConstantColor(const cColor& aColor)
	{
		mpImpl->mTextureConstantColor = aColor;
	}

	static cImmediateVertex ImmediateFromVertex(const cVertex& aVertex)
	{
		cImmediateVertex result;
		result.mvPosition[0] = aVertex.pos.x; result.mvPosition[1] = aVertex.pos.y;
		result.mvPosition[2] = aVertex.pos.z;
		result.mvNormal[0] = aVertex.norm.x; result.mvNormal[1] = aVertex.norm.y;
		result.mvNormal[2] = aVertex.norm.z;
		result.mvColor0[0] = aVertex.col.r; result.mvColor0[1] = aVertex.col.g;
		result.mvColor0[2] = aVertex.col.b; result.mvColor0[3] = aVertex.col.a;
		result.mvTexCoord[0][0] = aVertex.tex.x;
		result.mvTexCoord[0][1] = aVertex.tex.y;
		result.mvTexCoord[0][2] = aVertex.tex.z;
		return result;
	}

	void cLowLevelGraphicsVulkan::DrawTriangle(tVertexVec& avVtx)
	{
		if(avVtx.size() < 3) return;
		std::vector<cImmediateVertex> vertices(3);
		for(int i = 0; i < 3; ++i) vertices[i] = ImmediateFromVertex(avVtx[i]);
		mpImpl->DrawImmediate(this, vertices, std::vector<unsigned int>(),
			eVertexBufferDrawType_Tri);
	}
	void cLowLevelGraphicsVulkan::DrawQuad(const cVector3f& avPos,
		const cVector2f& avSize, const cColor& aColor)
	{
		DrawQuad(avPos, avSize, cVector2f(0), cVector2f(1), aColor);
	}
	void cLowLevelGraphicsVulkan::DrawQuad(const cVector3f& avPos,
		const cVector2f& avSize, const cVector2f& avMinTexCoord,
		const cVector2f& avMaxTexCoord, const cColor& aColor)
	{
		std::vector<cImmediateVertex> vertices(4);
		const float positions[4][2] = {{avPos.x, avPos.y}, {avPos.x + avSize.x, avPos.y},
			{avPos.x + avSize.x, avPos.y + avSize.y}, {avPos.x, avPos.y + avSize.y}};
		const float uvs[4][2] = {{avMinTexCoord.x, avMinTexCoord.y},
			{avMaxTexCoord.x, avMinTexCoord.y}, {avMaxTexCoord.x, avMaxTexCoord.y},
			{avMinTexCoord.x, avMaxTexCoord.y}};
		for(int i = 0; i < 4; ++i)
		{
			vertices[i].mvPosition[0] = positions[i][0];
			vertices[i].mvPosition[1] = positions[i][1];
			vertices[i].mvPosition[2] = avPos.z;
			vertices[i].mvTexCoord[0][0] = uvs[i][0];
			vertices[i].mvTexCoord[0][1] = uvs[i][1];
			vertices[i].mvColor0[0] = aColor.r; vertices[i].mvColor0[1] = aColor.g;
			vertices[i].mvColor0[2] = aColor.b; vertices[i].mvColor0[3] = aColor.a;
		}
		const unsigned int indicesRaw[] = {0, 1, 2, 2, 3, 0};
		std::vector<unsigned int> indices(indicesRaw, indicesRaw + 6);
		mpImpl->DrawImmediate(this, vertices, indices, eVertexBufferDrawType_Tri);
	}
	void cLowLevelGraphicsVulkan::DrawQuad(const cVector3f& avPos,
		const cVector2f& avSize, const cVector2f& avMinTexCoord0,
		const cVector2f& avMaxTexCoord0, const cVector2f& avMinTexCoord1,
		const cVector2f& avMaxTexCoord1, const cColor& aColor)
	{
		std::vector<cImmediateVertex> vertices(4);
		const float positions[4][2] = {{avPos.x, avPos.y}, {avPos.x + avSize.x, avPos.y},
			{avPos.x + avSize.x, avPos.y + avSize.y}, {avPos.x, avPos.y + avSize.y}};
		const float uvs0[4][2] = {{avMinTexCoord0.x, avMinTexCoord0.y},
			{avMaxTexCoord0.x, avMinTexCoord0.y}, {avMaxTexCoord0.x, avMaxTexCoord0.y},
			{avMinTexCoord0.x, avMaxTexCoord0.y}};
		const float uvs1[4][2] = {{avMinTexCoord1.x, avMinTexCoord1.y},
			{avMaxTexCoord1.x, avMinTexCoord1.y}, {avMaxTexCoord1.x, avMaxTexCoord1.y},
			{avMinTexCoord1.x, avMaxTexCoord1.y}};
		for(int i = 0; i < 4; ++i)
		{
			vertices[i].mvPosition[0] = positions[i][0];
			vertices[i].mvPosition[1] = positions[i][1]; vertices[i].mvPosition[2] = avPos.z;
			vertices[i].mvTexCoord[0][0] = uvs0[i][0]; vertices[i].mvTexCoord[0][1] = uvs0[i][1];
			vertices[i].mvTexCoord[1][0] = uvs1[i][0]; vertices[i].mvTexCoord[1][1] = uvs1[i][1];
			vertices[i].mvColor0[0] = aColor.r; vertices[i].mvColor0[1] = aColor.g;
			vertices[i].mvColor0[2] = aColor.b; vertices[i].mvColor0[3] = aColor.a;
		}
		const unsigned int indicesRaw[] = {0, 1, 2, 2, 3, 0};
		mpImpl->DrawImmediate(this, vertices,
			std::vector<unsigned int>(indicesRaw, indicesRaw + 6), eVertexBufferDrawType_Tri);
	}

	void cLowLevelGraphicsVulkan::cImpl::DrawQuadVertexVector(
		cLowLevelGraphicsVulkan* apOwner, const tVertexVec& avVtx,
		const cColor* apOverrideColor, const float* apOverrideTexZ,
		const tVector3fVec* apExtraUvs)
	{
		if(avVtx.size() < 4) return;
		std::vector<cImmediateVertex> vertices(4);
		for(int i = 0; i < 4; ++i)
		{
			vertices[i] = ImmediateFromVertex(avVtx[i]);
			if(apOverrideColor != NULL)
			{
				vertices[i].mvColor0[0] = apOverrideColor->r;
				vertices[i].mvColor0[1] = apOverrideColor->g;
				vertices[i].mvColor0[2] = apOverrideColor->b;
				vertices[i].mvColor0[3] = apOverrideColor->a;
			}
			if(apOverrideTexZ != NULL) vertices[i].mvTexCoord[0][2] = *apOverrideTexZ;
			if(apExtraUvs != NULL)
			{
				const int units = std::min(3, (int)apExtraUvs->size() / 4);
				for(int unit = 0; unit < units; ++unit)
				{
					const cVector3f& uv = (*apExtraUvs)[unit * 4 + i];
					vertices[i].mvTexCoord[unit + 1][0] = uv.x;
					vertices[i].mvTexCoord[unit + 1][1] = uv.y;
					vertices[i].mvTexCoord[unit + 1][2] = uv.z;
				}
			}
		}
		const unsigned int raw[] = {0, 1, 2, 2, 3, 0};
		DrawImmediate(apOwner, vertices,
			std::vector<unsigned int>(raw, raw + 6), eVertexBufferDrawType_Tri);
	}
	void cLowLevelGraphicsVulkan::DrawQuad(const tVertexVec& avVtx)
	{
		mpImpl->DrawQuadVertexVector(this, avVtx, NULL, NULL, NULL);
	}
	void cLowLevelGraphicsVulkan::DrawQuad(const tVertexVec& avVtx, const cColor aCol)
	{
		mpImpl->DrawQuadVertexVector(this, avVtx, &aCol, NULL, NULL);
	}
	void cLowLevelGraphicsVulkan::DrawQuad(const tVertexVec& avVtx, float afZ)
	{
		mpImpl->DrawQuadVertexVector(this, avVtx, NULL, &afZ, NULL);
	}
	void cLowLevelGraphicsVulkan::DrawQuad(const tVertexVec& avVtx, float afZ,
		const cColor& aCol)
	{
		mpImpl->DrawQuadVertexVector(this, avVtx, &aCol, &afZ, NULL);
	}
	void cLowLevelGraphicsVulkan::DrawQuadMultiTex(const tVertexVec& avVtx,
		const tVector3fVec& avExtraUvs)
	{
		mpImpl->DrawQuadVertexVector(this, avVtx, NULL, NULL, &avExtraUvs);
	}

	void cLowLevelGraphicsVulkan::DrawLine(const cVector3f& avBegin,
		const cVector3f& avEnd, cColor aCol)
	{
		DrawLine(avBegin, aCol, avEnd, aCol);
	}

	void cLowLevelGraphicsVulkan::DrawLine(const cVector3f& avBegin,
		const cColor& aBeginCol, const cVector3f& avEnd, const cColor& aEndCol)
	{
		std::vector<cImmediateVertex> vertices(2);
		const cVector3f positions[2] = {avBegin, avEnd};
		const cColor colors[2] = {aBeginCol, aEndCol};
		for(int i = 0; i < 2; ++i)
		{
			vertices[i].mvPosition[0] = positions[i].x;
			vertices[i].mvPosition[1] = positions[i].y;
			vertices[i].mvPosition[2] = positions[i].z;
			vertices[i].mvColor0[0] = colors[i].r;
			vertices[i].mvColor0[1] = colors[i].g;
			vertices[i].mvColor0[2] = colors[i].b;
			vertices[i].mvColor0[3] = colors[i].a;
		}
		mpImpl->DrawImmediate(this, vertices, std::vector<unsigned int>(),
			eVertexBufferDrawType_Line);
	}

	void cLowLevelGraphicsVulkan::DrawBoxMinMax(const cVector3f& avMin,
		const cVector3f& avMax, cColor aCol)
	{
		const cVector3f corners[8] = {
			cVector3f(avMin.x, avMin.y, avMin.z), cVector3f(avMax.x, avMin.y, avMin.z),
			cVector3f(avMax.x, avMax.y, avMin.z), cVector3f(avMin.x, avMax.y, avMin.z),
			cVector3f(avMin.x, avMin.y, avMax.z), cVector3f(avMax.x, avMin.y, avMax.z),
			cVector3f(avMax.x, avMax.y, avMax.z), cVector3f(avMin.x, avMax.y, avMax.z)
		};
		const unsigned int edges[24] = {
			0,1, 1,2, 2,3, 3,0, 4,5, 5,6, 6,7, 7,4,
			0,4, 1,5, 2,6, 3,7
		};
		std::vector<cImmediateVertex> vertices(8);
		for(int i = 0; i < 8; ++i)
		{
			vertices[i].mvPosition[0] = corners[i].x;
			vertices[i].mvPosition[1] = corners[i].y;
			vertices[i].mvPosition[2] = corners[i].z;
			vertices[i].mvColor0[0] = aCol.r; vertices[i].mvColor0[1] = aCol.g;
			vertices[i].mvColor0[2] = aCol.b; vertices[i].mvColor0[3] = aCol.a;
		}
		mpImpl->DrawImmediate(this, vertices,
			std::vector<unsigned int>(edges, edges + 24), eVertexBufferDrawType_Line);
	}

	static void AppendCircle(std::vector<cImmediateVertex>& avVertices,
		const cVector3f& avPos, float afRadius, int alAxis, const cColor& aColor)
	{
		const int segments = 32;
		for(int segment = 0; segment < segments; ++segment)
		{
			const float angles[2] = {
				k2Pif * (float)segment / (float)segments,
				k2Pif * (float)(segment + 1) / (float)segments
			};
			for(int endpoint = 0; endpoint < 2; ++endpoint)
			{
				cVector3f position = avPos;
				const float sine = std::sin(angles[endpoint]) * afRadius;
				const float cosine = std::cos(angles[endpoint]) * afRadius;
				if(alAxis == 0) { position.y += sine; position.z += cosine; }
				if(alAxis == 1) { position.x += cosine; position.z += sine; }
				if(alAxis == 2) { position.x += cosine; position.y += sine; }
				cImmediateVertex vertex;
				vertex.mvPosition[0] = position.x; vertex.mvPosition[1] = position.y;
				vertex.mvPosition[2] = position.z;
				vertex.mvColor0[0] = aColor.r; vertex.mvColor0[1] = aColor.g;
				vertex.mvColor0[2] = aColor.b; vertex.mvColor0[3] = aColor.a;
				avVertices.push_back(vertex);
			}
		}
	}

	void cLowLevelGraphicsVulkan::DrawSphere(const cVector3f& avPos,
		float afRadius, cColor aCol)
	{
		DrawSphere(avPos, afRadius, aCol, aCol, aCol);
	}

	void cLowLevelGraphicsVulkan::DrawSphere(const cVector3f& avPos,
		float afRadius, cColor aColX, cColor aColY, cColor aColZ)
	{
		std::vector<cImmediateVertex> vertices;
		vertices.reserve(32 * 2 * 3);
		AppendCircle(vertices, avPos, afRadius, 0, aColX);
		AppendCircle(vertices, avPos, afRadius, 1, aColY);
		AppendCircle(vertices, avPos, afRadius, 2, aColZ);
		mpImpl->DrawImmediate(this, vertices, std::vector<unsigned int>(),
			eVertexBufferDrawType_Line);
	}

	void cLowLevelGraphicsVulkan::DrawLineQuad(const cRect2f& aRect,
		float afZ, cColor aCol)
	{
		DrawLineQuad(cVector3f(aRect.x, aRect.y, afZ),
			cVector2f(aRect.w, aRect.h), aCol);
	}

	void cLowLevelGraphicsVulkan::DrawLineQuad(const cVector3f& avPos,
		const cVector2f& avSize, cColor aCol)
	{
		const cVector3f positions[5] = {
			avPos, cVector3f(avPos.x + avSize.x, avPos.y, avPos.z),
			cVector3f(avPos.x + avSize.x, avPos.y + avSize.y, avPos.z),
			cVector3f(avPos.x, avPos.y + avSize.y, avPos.z), avPos
		};
		std::vector<cImmediateVertex> vertices(5);
		for(int i = 0; i < 5; ++i)
		{
			vertices[i].mvPosition[0] = positions[i].x;
			vertices[i].mvPosition[1] = positions[i].y;
			vertices[i].mvPosition[2] = positions[i].z;
			vertices[i].mvColor0[0] = aCol.r; vertices[i].mvColor0[1] = aCol.g;
			vertices[i].mvColor0[2] = aCol.b; vertices[i].mvColor0[3] = aCol.a;
		}
		mpImpl->DrawImmediate(this, vertices, std::vector<unsigned int>(),
			eVertexBufferDrawType_LineStrip);
	}

	void cLowLevelGraphicsVulkan::AddVertexToBatch(const cVertex* apVtx)
	{
		if(apVtx != NULL) mpImpl->mvBatchVertices.push_back(ImmediateFromVertex(*apVtx));
	}

	void cLowLevelGraphicsVulkan::AddVertexToBatch(const cVertex* apVtx,
		const cVector3f* avTransform)
	{
		if(apVtx == NULL) return;
		cImmediateVertex vertex = ImmediateFromVertex(*apVtx);
		if(avTransform != NULL)
		{
			vertex.mvPosition[0] += avTransform->x;
			vertex.mvPosition[1] += avTransform->y;
			vertex.mvPosition[2] += avTransform->z;
		}
		mpImpl->mvBatchVertices.push_back(vertex);
	}

	void cLowLevelGraphicsVulkan::AddVertexToBatch(const cVertex* apVtx,
		const cMatrixf* apMatrix)
	{
		if(apVtx == NULL) return;
		cImmediateVertex vertex = ImmediateFromVertex(*apVtx);
		if(apMatrix != NULL)
		{
			const cVector3f position = cMath::MatrixMul(*apMatrix, apVtx->pos);
			const cVector3f normal = cMath::MatrixMul3x3(*apMatrix, apVtx->norm);
			vertex.mvPosition[0] = position.x; vertex.mvPosition[1] = position.y;
			vertex.mvPosition[2] = position.z;
			vertex.mvNormal[0] = normal.x; vertex.mvNormal[1] = normal.y;
			vertex.mvNormal[2] = normal.z;
		}
		mpImpl->mvBatchVertices.push_back(vertex);
	}

	void cLowLevelGraphicsVulkan::AddVertexToBatch_Size2D(const cVertex* apVtx,
		const cVector3f* avTransform, const cColor* apCol,
		const float& afW, const float& afH)
	{
		if(apVtx == NULL || avTransform == NULL || apCol == NULL) return;
		cImmediateVertex vertex = ImmediateFromVertex(*apVtx);
		vertex.mvPosition[0] = avTransform->x + afW;
		vertex.mvPosition[1] = avTransform->y + afH;
		vertex.mvPosition[2] = avTransform->z;
		vertex.mvColor0[0] = apCol->r; vertex.mvColor0[1] = apCol->g;
		vertex.mvColor0[2] = apCol->b; vertex.mvColor0[3] = apCol->a;
		mpImpl->mvBatchVertices.push_back(vertex);
	}

	void cLowLevelGraphicsVulkan::AddVertexToBatch_Raw(const cVector3f& avPos,
		const cColor& aColor, const cVector3f& avTex)
	{
		cImmediateVertex vertex;
		vertex.mvPosition[0] = avPos.x; vertex.mvPosition[1] = avPos.y;
		vertex.mvPosition[2] = avPos.z;
		vertex.mvColor0[0] = aColor.r; vertex.mvColor0[1] = aColor.g;
		vertex.mvColor0[2] = aColor.b; vertex.mvColor0[3] = aColor.a;
		vertex.mvTexCoord[0][0] = avTex.x; vertex.mvTexCoord[0][1] = avTex.y;
		vertex.mvTexCoord[0][2] = avTex.z;
		mpImpl->mvBatchVertices.push_back(vertex);
	}

	void cLowLevelGraphicsVulkan::AddIndexToBatch(int alIndex)
	{
		if(alIndex >= 0) mpImpl->mvBatchIndices.push_back((unsigned int)alIndex);
	}

	void cLowLevelGraphicsVulkan::AddTexCoordToBatch(unsigned int alUnit,
		const cVector3f* apCoord)
	{
		if(alUnit < kMaxTextureUnits && apCoord != NULL)
			mpImpl->mvBatchExtraTexCoords[alUnit].push_back(*apCoord);
	}

	void cLowLevelGraphicsVulkan::SetBatchTextureUnitActive(unsigned int alUnit,
		bool abActive)
	{
		if(alUnit < kMaxTextureUnits) mpImpl->mbBatchExtraTexCoordActive[alUnit] = abActive;
	}

	static void ApplyBatchExtraTexCoords(
		std::vector<cImmediateVertex>& avVertices,
		std::vector<cVector3f>* apExtraTexCoords, const bool* apActive)
	{
		for(unsigned int unit = 0; unit < kMaxTextureUnits; ++unit)
		{
			if(!apActive[unit]) continue;
			const size_t count = std::min(avVertices.size(), apExtraTexCoords[unit].size());
			for(size_t vertex = 0; vertex < count; ++vertex)
			{
				avVertices[vertex].mvTexCoord[unit][0] = apExtraTexCoords[unit][vertex].x;
				avVertices[vertex].mvTexCoord[unit][1] = apExtraTexCoords[unit][vertex].y;
				avVertices[vertex].mvTexCoord[unit][2] = apExtraTexCoords[unit][vertex].z;
			}
		}
	}

	void cLowLevelGraphicsVulkan::FlushTriBatch(tVtxBatchFlag aTypeFlags,
		bool abAutoClear)
	{
		(void)aTypeFlags;
		ApplyBatchExtraTexCoords(mpImpl->mvBatchVertices,
			mpImpl->mvBatchExtraTexCoords, mpImpl->mbBatchExtraTexCoordActive);
		mpImpl->DrawImmediate(this, mpImpl->mvBatchVertices, mpImpl->mvBatchIndices,
			eVertexBufferDrawType_Tri);
		if(abAutoClear) ClearBatch();
	}

	void cLowLevelGraphicsVulkan::FlushQuadBatch(tVtxBatchFlag aTypeFlags,
		bool abAutoClear)
	{
		(void)aTypeFlags;
		ApplyBatchExtraTexCoords(mpImpl->mvBatchVertices,
			mpImpl->mvBatchExtraTexCoords, mpImpl->mbBatchExtraTexCoordActive);
		std::vector<unsigned int> triangles;
		triangles.reserve((mpImpl->mvBatchIndices.size() / 4) * 6);
		for(size_t i = 0; i + 3 < mpImpl->mvBatchIndices.size(); i += 4)
		{
			triangles.push_back(mpImpl->mvBatchIndices[i]);
			triangles.push_back(mpImpl->mvBatchIndices[i + 1]);
			triangles.push_back(mpImpl->mvBatchIndices[i + 2]);
			triangles.push_back(mpImpl->mvBatchIndices[i + 2]);
			triangles.push_back(mpImpl->mvBatchIndices[i + 3]);
			triangles.push_back(mpImpl->mvBatchIndices[i]);
		}
		mpImpl->DrawImmediate(this, mpImpl->mvBatchVertices, triangles,
			eVertexBufferDrawType_Tri);
		if(abAutoClear) ClearBatch();
	}

	void cLowLevelGraphicsVulkan::ClearBatch()
	{
		mpImpl->mvBatchVertices.clear();
		mpImpl->mvBatchIndices.clear();
		for(unsigned int unit = 0; unit < kMaxTextureUnits; ++unit)
			mpImpl->mvBatchExtraTexCoords[unit].clear();
	}

	cVulkanContext& cLowLevelGraphicsVulkan::GetVulkanContext() { return mpImpl->mContext; }
	const cVulkanContext& cLowLevelGraphicsVulkan::GetVulkanContext() const { return mpImpl->mContext; }
	VkDevice cLowLevelGraphicsVulkan::GetVulkanDevice() const { return mpImpl->mContext.GetDevice(); }
	VkPhysicalDevice cLowLevelGraphicsVulkan::GetVulkanPhysicalDevice() const
	{
		return mpImpl->mContext.GetPhysicalDevice();
	}
	VkCommandBuffer cLowLevelGraphicsVulkan::GetCurrentCommandBuffer() const
	{
		return mpImpl->mContext.GetCurrentCommandBuffer();
	}

	unsigned int cLowLevelGraphicsVulkan::FindMemoryType(unsigned int alTypeBits,
		VkMemoryPropertyFlags aRequiredProperties) const
	{
		VkPhysicalDeviceMemoryProperties properties;
		vkGetPhysicalDeviceMemoryProperties(GetVulkanPhysicalDevice(), &properties);
		for(unsigned int i = 0; i < properties.memoryTypeCount; ++i)
		{
			if((alTypeBits & (1u << i)) != 0 &&
			   (properties.memoryTypes[i].propertyFlags & aRequiredProperties) == aRequiredProperties)
				return i;
		}
		Error("[Vulkan] No memory type satisfies flags 0x%x for type mask 0x%x.\n",
			(unsigned int)aRequiredProperties, alTypeBits);
		return std::numeric_limits<unsigned int>::max();
	}

	bool cLowLevelGraphicsVulkan::ImmediateSubmit(
		const std::function<void(VkCommandBuffer)>& aRecorder)
	{
		if(!aRecorder || GetVulkanDevice() == VK_NULL_HANDLE ||
		   mpImpl->mContext.GetGraphicsQueue() == VK_NULL_HANDLE)
			return false;
		// Preserve API ordering with work already recorded for this frame. Device
		// idle alone cannot complete an unsubmitted command buffer.
		if(mpImpl->mContext.IsFrameActive() && !SubmitFrameCommandsAndWait())
			return false;

		const VkDevice device = GetVulkanDevice();
		VkCommandPool commandPool = VK_NULL_HANDLE;
		VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
		VkFence fence = VK_NULL_HANDLE;
		bool success = false;

		VkCommandPoolCreateInfo poolInfo;
		std::memset(&poolInfo, 0, sizeof(poolInfo));
		poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
		poolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
		poolInfo.queueFamilyIndex = mpImpl->mContext.GetGraphicsQueueFamily();
		VkResult result = vkCreateCommandPool(device, &poolInfo, NULL, &commandPool);
		if(result != VK_SUCCESS)
		{
			Error("[Vulkan] Immediate submit could not create a command pool (%d).\n", (int)result);
			return false;
		}

		VkCommandBufferAllocateInfo allocateInfo;
		std::memset(&allocateInfo, 0, sizeof(allocateInfo));
		allocateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
		allocateInfo.commandPool = commandPool;
		allocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		allocateInfo.commandBufferCount = 1;
		result = vkAllocateCommandBuffers(device, &allocateInfo, &commandBuffer);

		if(result == VK_SUCCESS)
		{
			VkCommandBufferBeginInfo beginInfo;
			std::memset(&beginInfo, 0, sizeof(beginInfo));
			beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
			beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
			result = vkBeginCommandBuffer(commandBuffer, &beginInfo);
		}
		if(result == VK_SUCCESS)
		{
			aRecorder(commandBuffer);
			result = vkEndCommandBuffer(commandBuffer);
		}
		if(result == VK_SUCCESS)
		{
			VkFenceCreateInfo fenceInfo;
			std::memset(&fenceInfo, 0, sizeof(fenceInfo));
			fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
			result = vkCreateFence(device, &fenceInfo, NULL, &fence);
		}
		if(result == VK_SUCCESS)
		{
			VkSubmitInfo submitInfo;
			std::memset(&submitInfo, 0, sizeof(submitInfo));
			submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
			submitInfo.commandBufferCount = 1;
			submitInfo.pCommandBuffers = &commandBuffer;
			result = vkQueueSubmit(mpImpl->mContext.GetGraphicsQueue(), 1, &submitInfo, fence);
		}
		if(result == VK_SUCCESS)
			result = vkWaitForFences(device, 1, &fence, VK_TRUE,
				std::numeric_limits<unsigned long long>::max());

		success = result == VK_SUCCESS;
		if(!success)
			Error("[Vulkan] Synchronous immediate submission failed (%d).\n", (int)result);

		if(fence != VK_NULL_HANDLE) vkDestroyFence(device, fence, NULL);
		if(commandBuffer != VK_NULL_HANDLE)
			vkFreeCommandBuffers(device, commandPool, 1, &commandBuffer);
		vkDestroyCommandPool(device, commandPool, NULL);
		return success;
	}

	void cLowLevelGraphicsVulkan::WaitDeviceIdle()
	{
		// Resource teardown callers need both submitted work and the current
		// recording to stop referencing the object they are about to destroy.
		if(mpImpl->mContext.IsFrameActive() && !SubmitFrameCommandsAndWait())
			Warning("[Vulkan] Could not finish the active command buffer before device idle.\n");
		mpImpl->mContext.WaitIdle();
	}

}
