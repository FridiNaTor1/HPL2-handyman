/*
 * Copyright © 2009-2020 Frictional Games
 * Copyright © 2026 HPL2-handyman contributors
 *
 * GPL-3.0-or-later
 */

#include "impl/VulkanShader.h"

#include "system/LowLevelSystem.h"
#include "system/Platform.h"

namespace hpl {

	cVulkanShader::cVulkanShader(const tString& asName, eGpuShaderType aType,
								   iLowLevelGraphics* apLowLevelGraphics)
		: iGpuShader(asName, _W(""), aType, eGpuProgramFormat_GLSL),
		  mpLowLevelGraphics(apLowLevelGraphics)
	{
	}

	cVulkanShader::~cVulkanShader()
	{
	}

	bool cVulkanShader::CreateFromFile(const tWString& asFile, const tString& asEntry,
									 bool abPrintInfoIfFail)
	{
		FILE* pFile = cPlatform::OpenFile(asFile, _W("rb"));
		if(pFile == NULL)
		{
			if(abPrintInfoIfFail) Error("Could not open Vulkan shader file %ls\n", asFile.c_str());
			return false;
		}

		fseek(pFile, 0, SEEK_END);
		const long lFileSize = ftell(pFile);
		rewind(pFile);
		if(lFileSize < 0)
		{
			fclose(pFile);
			return false;
		}

		tString sData;
		sData.resize((size_t)lFileSize);
		const size_t lRead = lFileSize > 0
			? fread(&sData[0], 1, (size_t)lFileSize, pFile)
			: 0;
		fclose(pFile);
		if(lRead != (size_t)lFileSize)
		{
			if(abPrintInfoIfFail) Error("Could not read Vulkan shader file %ls\n", asFile.c_str());
			return false;
		}

		SetFullPath(asFile);
		return CreateFromString(sData.c_str(), asEntry, abPrintInfoIfFail);
	}

	bool cVulkanShader::CreateFromString(const char* apStringData, const tString& asEntry,
									   bool abPrintInfoIfFail)
	{
		if(apStringData == NULL || apStringData[0] == '\0')
		{
			if(abPrintInfoIfFail) Error("Vulkan shader '%s' has no source\n", msName.c_str());
			return false;
		}

		msSource = apStringData;
		msEntryPoint = asEntry;
		return true;
	}
}
