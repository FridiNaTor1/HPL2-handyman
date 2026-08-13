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

#ifndef HPL_VULKAN_SHADER_H
#define HPL_VULKAN_SHADER_H

#include "graphics/GPUShader.h"

namespace hpl {

	class iLowLevelGraphics;

	/**
	 * Vulkan shaders retain HPL's already-preprocessed GLSL source.  Vulkan
	 * requires a linked vertex/fragment view of the interface, so compilation is
	 * deliberately deferred to cVulkanProgram::Link().
	 */
	class cVulkanShader : public iGpuShader
	{
	public:
		cVulkanShader(const tString& asName, eGpuShaderType aType,
					  iLowLevelGraphics* apLowLevelGraphics);
		~cVulkanShader();

		bool SamplerNeedsTextureUnitSetup() { return true; }
		bool CreateFromFile(const tWString& asFile, const tString& asEntry="main",
						bool abPrintInfoIfFail=true);
		bool CreateFromString(const char* apStringData, const tString& asEntry="main",
						  bool abPrintInfoIfFail=true);
		bool Reload() { return false; }
		void Unload() { msSource.clear(); }
		void Destroy() { Unload(); }

		const tString& GetSource() const { return msSource; }
		const tString& GetEntryPoint() const { return msEntryPoint; }

	private:
		iLowLevelGraphics* mpLowLevelGraphics;
		tString msSource;
		tString msEntryPoint;
	};
}

#endif // HPL_VULKAN_SHADER_H
