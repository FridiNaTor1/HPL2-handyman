/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_MAP_PATH_POLICY_H
#define LUX_MAP_PATH_POLICY_H

#include <string>

inline std::string LuxNormalizeMapPathSeparators(const std::string& asPath)
{
	std::string result = asPath;
	for(size_t i = 0; i < result.size(); ++i)
	{
		if(result[i] == '\\') result[i] = '/';
	}
	return result;
}

inline std::string LuxComposeMapPath(const std::string& asMapFolder,
	const std::string& asFileName)
{
	std::string folder = LuxNormalizeMapPathSeparators(asMapFolder);
	const std::string fileName =
		LuxNormalizeMapPathSeparators(asFileName);
	if(folder.empty()) return fileName;

	while(folder.size() > 1 && folder[folder.size() - 1] == '/')
		folder.erase(folder.size() - 1);
	if(folder[folder.size() - 1] != '/') folder += '/';

	// Saved games retain cLuxMap::msFileName, which is already qualified by
	// the map folder. Prepending that folder again creates maps/maps/... and
	// eventually makes duplicate-named custom-story maps rely on basename
	// fallback. Bare and genuinely relative filenames still use the folder.
	if(fileName.size() >= folder.size() &&
		fileName.compare(0, folder.size(), folder) == 0)
	{
		return fileName;
	}
	return folder + fileName;
}

#endif
