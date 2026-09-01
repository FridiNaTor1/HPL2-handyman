/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_VITA_MATERIAL_CACHE_POLICY_H
#define LUX_VITA_MATERIAL_CACHE_POLICY_H

#include "resources/VitaMaterialTexturePolicy.h"

#include <string>

inline std::string LuxVitaMaterialCacheLowerAscii(const char* apText)
{
	std::string result = apText == NULL ? "" : apText;
	for(std::string::size_type i = 0; i < result.size(); ++i)
	{
		if(result[i] >= 'A' && result[i] <= 'Z')
			result[i] = static_cast<char>(result[i] - 'A' + 'a');
	}
	return result;
}

/**
 * Converts one authored material texture unit into the DDS basename used by
 * FileSearcher. Only retained, non-animated 2D units can use the Vita direct
 * selected-mip path, so every accepted result is a sound eager-cache candidate.
 *
 * The Type and AnimMode defaults deliberately mirror cMaterialManager: unknown
 * values fall back to 2D and no animation, respectively. FileSearcher resolves
 * authored absolute/editor paths by basename plus their matching path suffix;
 * retaining the basename lets the scanner include every potentially selected
 * retail duplicate without guessing from texture filenames.
 */
inline bool LuxVitaTryRetainedStatic2DDdsReference(
	const char* apSemantic, const char* apType, const char* apAnimMode,
	const char* apFile, std::string& asDdsBaseName)
{
	if(apSemantic == NULL || apFile == NULL) return false;

	const std::string semantic = LuxVitaMaterialCacheLowerAscii(apSemantic);
	hpl::eMaterialTexture materialTexture;
	if(semantic == "diffuse")
		materialTexture = hpl::eMaterialTexture_Diffuse;
	else if(semantic == "nmap")
		materialTexture = hpl::eMaterialTexture_NMap;
	else if(semantic == "specular")
		materialTexture = hpl::eMaterialTexture_Specular;
	else if(semantic == "alpha")
		materialTexture = hpl::eMaterialTexture_Alpha;
	else if(semantic == "height")
		materialTexture = hpl::eMaterialTexture_Height;
	else if(semantic == "illumination")
		materialTexture = hpl::eMaterialTexture_Illumination;
	else if(semantic == "cubemap")
		materialTexture = hpl::eMaterialTexture_CubeMap;
	else if(semantic == "dissolvealpha")
		materialTexture = hpl::eMaterialTexture_DissolveAlpha;
	else if(semantic == "cubemapalpha")
		materialTexture = hpl::eMaterialTexture_CubeMapAlpha;
	else if(semantic == "special")
		materialTexture = hpl::eMaterialTexture_Special;
	else
		return false;
	if(!hpl::VitaMaterialTextureShouldLoad(materialTexture)) return false;

	const std::string type = apType == NULL ? "" :
		LuxVitaMaterialCacheLowerAscii(apType);
	if(type == "cube" || type == "1d" || type == "3d") return false;
	const std::string animMode = apAnimMode == NULL ? "" :
		LuxVitaMaterialCacheLowerAscii(apAnimMode);
	if(animMode == "loop" || animMode == "oscillate") return false;

	std::string file = apFile;
	const std::string::size_type slash = file.find_last_of("/\\");
	if(slash != std::string::npos) file.erase(0, slash + 1);
	file = LuxVitaMaterialCacheLowerAscii(file.c_str());
	if(file.empty() || file == "." || file == "..") return false;
	const std::string::size_type dot = file.find_last_of('.');
	if(dot == std::string::npos)
		file += ".dds";
	else if(file.substr(dot) != ".dds")
		return false;

	asDdsBaseName = file;
	return true;
}

#endif // LUX_VITA_MATERIAL_CACHE_POLICY_H
