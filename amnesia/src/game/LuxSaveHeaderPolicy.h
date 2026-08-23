/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_SAVE_HEADER_POLICY_H
#define LUX_SAVE_HEADER_POLICY_H

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

// Vita needs the destination map before it can afford to materialize a large
// save. Keep this parser independent of engine and TinyXML headers so the
// bounded-prefix contract can be regression-tested on a host build.
struct cLuxSaveMapHeader
{
	std::string msMapFolder;
	std::string msMapFile;
};

namespace LuxSaveHeaderPolicy
{
	static const size_t kMaxPrefixBytes = 16u * 1024u;

	inline bool MatchesResidentMap(const cLuxSaveMapHeader& aHeader,
		const std::string& asResidentFolder,
		const std::string& asResidentFile)
	{
		// Both values are stored verbatim in the save. Fail closed instead of
		// folding paths: distinct custom stories may use the same map basename,
		// and case or separator changes can identify different filesystems entries.
		return !asResidentFolder.empty() && !asResidentFile.empty() &&
			aHeader.msMapFolder == asResidentFolder &&
			aHeader.msMapFile == asResidentFile;
	}

	struct cXmlFrame
	{
		cXmlFrame(const std::string& asElement, bool abSaveClass,
			bool abMapClass)
			: msElement(asElement), mbSaveClass(abSaveClass),
			  mbMapClass(abMapClass)
		{
		}

		std::string msElement;
		bool mbSaveClass;
		bool mbMapClass;
	};

	inline bool IsSpace(char aChar)
	{
		return aChar == ' ' || aChar == '\t' || aChar == '\r' ||
			aChar == '\n';
	}

	inline bool IsNameStart(char aChar)
	{
		return (aChar >= 'a' && aChar <= 'z') ||
			(aChar >= 'A' && aChar <= 'Z') || aChar == '_' ||
			aChar == ':';
	}

	inline bool IsNameChar(char aChar)
	{
		return IsNameStart(aChar) || (aChar >= '0' && aChar <= '9') ||
			aChar == '-' || aChar == '.';
	}

	inline bool HasMapExtension(const std::string& asPath)
	{
		if(asPath.size() < 4) return false;
		const size_t lSuffix = asPath.size() - 4;
		return asPath[lSuffix] == '.' &&
			(asPath[lSuffix + 1] == 'm' || asPath[lSuffix + 1] == 'M') &&
			(asPath[lSuffix + 2] == 'a' || asPath[lSuffix + 2] == 'A') &&
			(asPath[lSuffix + 3] == 'p' || asPath[lSuffix + 3] == 'P');
	}

	inline void SkipSpace(const std::string& asXml, size_t& alPos)
	{
		while(alPos < asXml.size() && IsSpace(asXml[alPos])) ++alPos;
	}

	inline bool ReadName(const std::string& asXml, size_t& alPos,
		std::string& asName)
	{
		if(alPos >= asXml.size() || !IsNameStart(asXml[alPos]))
			return false;
		const size_t lStart = alPos++;
		while(alPos < asXml.size() && IsNameChar(asXml[alPos])) ++alPos;
		asName.assign(asXml, lStart, alPos - lStart);
		return true;
	}

	inline bool AppendCodePoint(unsigned long alCodePoint,
		std::string& asOutput)
	{
		if(alCodePoint == 0 || alCodePoint > 0x10fffful ||
			(alCodePoint >= 0xd800ul && alCodePoint <= 0xdffful))
		{
			return false;
		}
		if(alCodePoint <= 0x7ful)
		{
			asOutput += static_cast<char>(alCodePoint);
		}
		else if(alCodePoint <= 0x7fful)
		{
			asOutput += static_cast<char>(0xc0ul | (alCodePoint >> 6));
			asOutput += static_cast<char>(0x80ul | (alCodePoint & 0x3ful));
		}
		else if(alCodePoint <= 0xfffful)
		{
			asOutput += static_cast<char>(0xe0ul | (alCodePoint >> 12));
			asOutput += static_cast<char>(0x80ul |
				((alCodePoint >> 6) & 0x3ful));
			asOutput += static_cast<char>(0x80ul | (alCodePoint & 0x3ful));
		}
		else
		{
			asOutput += static_cast<char>(0xf0ul | (alCodePoint >> 18));
			asOutput += static_cast<char>(0x80ul |
				((alCodePoint >> 12) & 0x3ful));
			asOutput += static_cast<char>(0x80ul |
				((alCodePoint >> 6) & 0x3ful));
			asOutput += static_cast<char>(0x80ul | (alCodePoint & 0x3ful));
		}
		return true;
	}

	inline bool DecodeEntity(const std::string& asXml, size_t& alPos,
		std::string& asOutput)
	{
		const size_t lSemicolon = asXml.find(';', alPos);
		if(lSemicolon == std::string::npos) return false;
		const std::string sEntity =
			asXml.substr(alPos, lSemicolon - alPos);
		alPos = lSemicolon + 1;

		if(sEntity == "amp") asOutput += '&';
		else if(sEntity == "lt") asOutput += '<';
		else if(sEntity == "gt") asOutput += '>';
		else if(sEntity == "quot") asOutput += '"';
		else if(sEntity == "apos") asOutput += '\'';
		else if(sEntity.size() >= 2 && sEntity[0] == '#')
		{
			size_t lDigit = 1;
			unsigned long lBase = 10;
			if(lDigit < sEntity.size() &&
				(sEntity[lDigit] == 'x' || sEntity[lDigit] == 'X'))
			{
				lBase = 16;
				++lDigit;
			}
			if(lDigit == sEntity.size()) return false;
			unsigned long lValue = 0;
			for(; lDigit < sEntity.size(); ++lDigit)
			{
				const char c = sEntity[lDigit];
				unsigned long lPart = 0;
				if(c >= '0' && c <= '9') lPart = c - '0';
				else if(lBase == 16 && c >= 'a' && c <= 'f')
					lPart = 10 + c - 'a';
				else if(lBase == 16 && c >= 'A' && c <= 'F')
					lPart = 10 + c - 'A';
				else return false;
				if(lPart >= lBase || lValue > (0x10fffful - lPart) / lBase)
					return false;
				lValue = lValue * lBase + lPart;
			}
			if(!AppendCodePoint(lValue, asOutput)) return false;
		}
		else return false;
		return true;
	}

	inline bool ReadQuotedValue(const std::string& asXml, size_t& alPos,
		std::string& asValue)
	{
		if(alPos >= asXml.size() ||
			(asXml[alPos] != '"' && asXml[alPos] != '\'')) return false;
		const char lQuote = asXml[alPos++];
		asValue.clear();
		while(alPos < asXml.size() && asXml[alPos] != lQuote)
		{
			if(asXml[alPos] == '&')
			{
				++alPos;
				if(!DecodeEntity(asXml, alPos, asValue)) return false;
			}
			else
			{
				if(asXml[alPos] == '<') return false;
				asValue += asXml[alPos++];
			}
		}
		if(alPos >= asXml.size()) return false;
		++alPos;
		return true;
	}

	inline const std::string* FindAttribute(
		const std::vector<std::pair<std::string, std::string> >& avAttributes,
		const char* apName)
	{
		for(size_t i = 0; i < avAttributes.size(); ++i)
		{
			if(avAttributes[i].first == apName) return &avAttributes[i].second;
		}
		return NULL;
	}

	inline bool ParseStartTag(const std::string& asXml, size_t& alPos,
		std::string& asElement,
		std::vector<std::pair<std::string, std::string> >& avAttributes,
		bool& abSelfClosing)
	{
		if(!ReadName(asXml, alPos, asElement)) return false;
		avAttributes.clear();
		abSelfClosing = false;
		while(alPos < asXml.size())
		{
			SkipSpace(asXml, alPos);
			if(alPos >= asXml.size()) return false;
			if(asXml[alPos] == '>')
			{
				++alPos;
				return true;
			}
			if(asXml[alPos] == '/')
			{
				++alPos;
				SkipSpace(asXml, alPos);
				if(alPos >= asXml.size() || asXml[alPos] != '>') return false;
				++alPos;
				abSelfClosing = true;
				return true;
			}

			std::string sName;
			std::string sValue;
			if(!ReadName(asXml, alPos, sName)) return false;
			SkipSpace(asXml, alPos);
			if(alPos >= asXml.size() || asXml[alPos] != '=') return false;
			++alPos;
			SkipSpace(asXml, alPos);
			if(!ReadQuotedValue(asXml, alPos, sValue)) return false;
			if(FindAttribute(avAttributes, sName.c_str()) != NULL) return false;
			avAttributes.push_back(std::make_pair(sName, sValue));
		}
		return false;
	}

	inline bool ParseMapHeaderPrefix(const std::string& asXml,
		cLuxSaveMapHeader& aHeader)
	{
		aHeader.msMapFolder.clear();
		aHeader.msMapFile.clear();
		if(asXml.empty() || asXml.size() > kMaxPrefixBytes) return false;
		std::string sMapFolder;
		std::string sMapFile;

		size_t lPos = 0;
		if(asXml.size() >= 3 &&
			static_cast<unsigned char>(asXml[0]) == 0xefu &&
			static_cast<unsigned char>(asXml[1]) == 0xbbu &&
			static_cast<unsigned char>(asXml[2]) == 0xbfu)
		{
			lPos = 3;
		}

		std::vector<cXmlFrame> vStack;
		bool bRootSeen = false;
		bool bFolderSeen = false;
		bool bFileSeen = false;
		while(lPos < asXml.size())
		{
			if(asXml[lPos] != '<')
			{
				if(!IsSpace(asXml[lPos])) return false;
				++lPos;
				continue;
			}
			if(asXml.compare(lPos, 4, "<!--") == 0)
			{
				const size_t lEnd = asXml.find("-->", lPos + 4);
				if(lEnd == std::string::npos) return false;
				lPos = lEnd + 3;
				continue;
			}
			if(asXml.compare(lPos, 2, "<?") == 0)
			{
				const size_t lEnd = asXml.find("?>", lPos + 2);
				if(lEnd == std::string::npos) return false;
				lPos = lEnd + 2;
				continue;
			}
			if(asXml.compare(lPos, 2, "<!") == 0) return false;

			lPos++;
			if(lPos < asXml.size() && asXml[lPos] == '/')
			{
				++lPos;
				std::string sEndName;
				if(!ReadName(asXml, lPos, sEndName)) return false;
				SkipSpace(asXml, lPos);
				if(lPos >= asXml.size() || asXml[lPos] != '>' ||
					vStack.empty() || vStack.back().msElement != sEndName)
				{
					return false;
				}
				++lPos;
				vStack.pop_back();
				continue;
			}

			std::string sElement;
			std::vector<std::pair<std::string, std::string> > vAttributes;
			bool bSelfClosing = false;
			if(!ParseStartTag(asXml, lPos, sElement, vAttributes,
				bSelfClosing)) return false;

			const std::string* pType = FindAttribute(vAttributes, "type");
			const std::string* pName = FindAttribute(vAttributes, "name");
			const std::string* pValue = FindAttribute(vAttributes, "val");
			bool bSaveClass = false;
			bool bMapClass = false;

			if(vStack.empty())
			{
				if(bRootSeen || sElement != "SaveGame" || bSelfClosing)
					return false;
				bRootSeen = true;
			}
			else if(vStack.size() == 1)
			{
				if(!vStack[0].mbSaveClass &&
					(sElement != "class" || pType == NULL ||
					 *pType != "cLuxSaveGame_SaveData" || bSelfClosing))
				{
					return false;
				}
				bSaveClass = true;
			}
			else if(vStack.size() == 2 && vStack[1].mbSaveClass)
			{
				if(sElement == "var" && pName != NULL &&
					*pName == "msMapFolder")
				{
					if(bFolderSeen || pType == NULL || *pType != "4" ||
						pValue == NULL || pValue->empty() || !bSelfClosing)
						return false;
					sMapFolder = *pValue;
					bFolderSeen = true;
				}
				else if(sElement == "class" && pName != NULL &&
					*pName == "mMap")
				{
					if(pType == NULL || *pType != "cLuxSavedMap" ||
						bSelfClosing) return false;
					bMapClass = true;
				}
			}
			else if(vStack.size() == 3 && vStack[2].mbMapClass &&
				sElement == "var" && pName != NULL &&
				*pName == "msFileName")
			{
				if(bFileSeen || pType == NULL || *pType != "4" ||
					pValue == NULL || pValue->empty() || !bSelfClosing)
					return false;
				sMapFile = *pValue;
				bFileSeen = true;
			}

			if(bFolderSeen && bFileSeen)
			{
				if(!HasMapExtension(sMapFile)) return false;
				aHeader.msMapFolder.swap(sMapFolder);
				aHeader.msMapFile.swap(sMapFile);
				return true;
			}
			if(!bSelfClosing)
				vStack.push_back(cXmlFrame(sElement, bSaveClass, bMapClass));
		}
		return false;
	}
}

#endif
