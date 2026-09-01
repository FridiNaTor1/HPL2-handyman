/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_VITA_DEV_LINK_MAP_POLICY_H
#define LUX_VITA_DEV_LINK_MAP_POLICY_H

#include <cctype>
#include <string>

enum eLuxVitaDevLinkMapMode
{
	eLuxVitaDevLinkMapMode_Normal = 0,
	eLuxVitaDevLinkMapMode_Fresh
};

struct cLuxVitaDevLinkMapRequest
{
	cLuxVitaDevLinkMapRequest()
		: mMode(eLuxVitaDevLinkMapMode_Normal)
	{
	}

	eLuxVitaDevLinkMapMode mMode;
	std::string msPath;
};

inline bool LuxIsSafeRelativeMapPath(const std::string& asPath)
{
	if(asPath.empty() || asPath.size() > 240u || asPath[0] == '/' ||
		asPath.size() < 5u)
		return false;
	const std::size_t extension = asPath.size() - 4u;
	if(asPath[extension] != '.' ||
		std::tolower(static_cast<unsigned char>(asPath[extension + 1u])) != 'm' ||
		std::tolower(static_cast<unsigned char>(asPath[extension + 2u])) != 'a' ||
		std::tolower(static_cast<unsigned char>(asPath[extension + 3u])) != 'p')
		return false;

	std::size_t componentStart = 0;
	for(std::size_t i = 0; i <= asPath.size(); ++i)
	{
		if(i < asPath.size())
		{
			const unsigned char c = static_cast<unsigned char>(asPath[i]);
			if(c < 0x20u || c > 0x7Eu || c == '\\' || c == ':')
				return false;
		}
		if(i == asPath.size() || asPath[i] == '/')
		{
			const std::size_t length = i - componentStart;
			if(length == 0u ||
				(length == 1u && asPath[componentStart] == '.') ||
				(length == 2u && asPath[componentStart] == '.' &&
					asPath[componentStart + 1u] == '.'))
				return false;
			componentStart = i + 1u;
		}
	}
	return true;
}

inline bool LuxParseVitaDevLinkMapCommand(const std::string& asCommand,
	cLuxVitaDevLinkMapRequest& aRequest)
{
	static const char kNormalPrefix[] = "LOADMAP ";
	static const char kFreshPrefix[] = "LOADMAP_FRESH ";

	std::size_t prefixLength = 0u;
	eLuxVitaDevLinkMapMode mode = eLuxVitaDevLinkMapMode_Normal;
	if(asCommand.compare(0, sizeof(kFreshPrefix) - 1u, kFreshPrefix) == 0)
	{
		prefixLength = sizeof(kFreshPrefix) - 1u;
		mode = eLuxVitaDevLinkMapMode_Fresh;
	}
	else if(asCommand.compare(0, sizeof(kNormalPrefix) - 1u, kNormalPrefix) == 0)
	{
		prefixLength = sizeof(kNormalPrefix) - 1u;
	}
	else
		return false;

	const std::string path = asCommand.substr(prefixLength);
	if(!LuxIsSafeRelativeMapPath(path)) return false;
	aRequest.mMode = mode;
	aRequest.msPath = path;
	return true;
}

#endif
