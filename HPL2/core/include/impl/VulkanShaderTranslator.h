/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef HPL_VULKAN_SHADER_TRANSLATOR_H
#define HPL_VULKAN_SHADER_TRANSLATOR_H

#include "system/SystemTypes.h"

#include <map>
#include <vector>

#include <stdint.h>

namespace hpl {

	enum eVulkanUniformType
	{
		eVulkanUniformType_Int,
		eVulkanUniformType_Float,
		eVulkanUniformType_Vec2,
		eVulkanUniformType_Vec3,
		eVulkanUniformType_Vec4,
		eVulkanUniformType_Mat4
	};

	struct cVulkanUniformInfo
	{
		cVulkanUniformInfo();
		cVulkanUniformInfo(const tString& asName, eVulkanUniformType aType,
						   unsigned int alOffset, unsigned int alSize);

		tString msName;
		eVulkanUniformType mType;
		unsigned int mlOffset;
		unsigned int mlSize;
	};

	struct cVulkanShaderTranslation
	{
		cVulkanShaderTranslation();

		tString msVertexSource;
		tString msFragmentSource;
		/**
		 * Fragment variant for dynamic-rendering passes with no color attachments.
		 * Legacy color outputs become private lvalues, while the original shader
		 * body and the compatibility alpha-test discard remain intact.
		 */
		tString msNoColorFragmentSource;
		std::vector<cVulkanUniformInfo> mvUniforms;
		std::map<tString, int> mSamplerUnits;
		/** Bit N is set when the translated vertex stage declares input location N. */
		unsigned int mlVertexInputMask;
		unsigned int mlUniformBufferSize;
		tString msDiagnostics;
	};

	/** Converts the small GLSL 1.20 compatibility subset used by HPL2 to GLSL 450. */
	class cVulkanShaderTranslator
	{
	public:
		/**
		 * abClipDistance selects how user clip planes are applied. When false,
		 * plane distances are interpolated and rejected in the fragment stage,
		 * for devices without the shaderClipDistance feature.
		 */
		static bool TranslatePair(const tString& asVertexSource,
							  const tString& asFragmentSource,
							  const std::map<tString, int>& aSamplerUnits,
							  cVulkanShaderTranslation& aOutput,
							  bool abClipDistance = true);

		static bool CompileToSpirV(const tString& asSource, bool abVertex,
								const tString& asDebugName,
								std::vector<uint32_t>& avOutput,
								tString& asDiagnostics);

		static unsigned int GetStd140Alignment(eVulkanUniformType aType);
		static unsigned int GetStd140Size(eVulkanUniformType aType);
	};
}

#endif // HPL_VULKAN_SHADER_TRANSLATOR_H
