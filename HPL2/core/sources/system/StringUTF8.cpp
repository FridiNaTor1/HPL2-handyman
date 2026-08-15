/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "system/StringUTF8.h"

#include <climits>

namespace hpl {
	namespace {
		const unsigned int kUnicodeReplacementCharacter = 0xfffd;

		void AppendWideCodePoint(tWString& asOutput, unsigned int alCodePoint)
		{
#if WCHAR_MAX <= 0xffff
			if(alCodePoint <= 0xffff)
			{
				asOutput.push_back(static_cast<wchar_t>(alCodePoint));
				return;
			}

			alCodePoint -= 0x10000;
			asOutput.push_back(static_cast<wchar_t>(0xd800 + (alCodePoint >> 10)));
			asOutput.push_back(static_cast<wchar_t>(0xdc00 + (alCodePoint & 0x3ff)));
#else
			asOutput.push_back(static_cast<wchar_t>(alCodePoint));
#endif
		}

		bool IsUTF8Continuation(unsigned char alByte)
		{
			return (alByte & 0xc0) == 0x80;
		}

		void AppendUTF8CodePoint(tString& asOutput, unsigned int alCodePoint)
		{
			if(alCodePoint > 0x10ffff ||
				(alCodePoint >= 0xd800 && alCodePoint <= 0xdfff))
				alCodePoint = kUnicodeReplacementCharacter;

			if(alCodePoint <= 0x7f)
			{
				asOutput.push_back(static_cast<char>(alCodePoint));
			}
			else if(alCodePoint <= 0x7ff)
			{
				asOutput.push_back(static_cast<char>(0xc0 | (alCodePoint >> 6)));
				asOutput.push_back(static_cast<char>(0x80 | (alCodePoint & 0x3f)));
			}
			else if(alCodePoint <= 0xffff)
			{
				asOutput.push_back(static_cast<char>(0xe0 | (alCodePoint >> 12)));
				asOutput.push_back(static_cast<char>(0x80 | ((alCodePoint >> 6) & 0x3f)));
				asOutput.push_back(static_cast<char>(0x80 | (alCodePoint & 0x3f)));
			}
			else
			{
				asOutput.push_back(static_cast<char>(0xf0 | (alCodePoint >> 18)));
				asOutput.push_back(static_cast<char>(0x80 | ((alCodePoint >> 12) & 0x3f)));
				asOutput.push_back(static_cast<char>(0x80 | ((alCodePoint >> 6) & 0x3f)));
				asOutput.push_back(static_cast<char>(0x80 | (alCodePoint & 0x3f)));
			}
		}
	}

	tWString DecodeUTF8ToWide(const tString& asString)
	{
		tWString sOutput;
		sOutput.reserve(asString.size());

		const unsigned char* pBytes = reinterpret_cast<const unsigned char*>(asString.data());
		const size_t lSize = asString.size();
		size_t lPos = 0;
		while(lPos < lSize)
		{
			const unsigned char lLead = pBytes[lPos];
			unsigned int lCodePoint = 0;
			size_t lLength = 0;
			unsigned int lMinimum = 0;

			if(lLead <= 0x7f)
			{
				lCodePoint = lLead;
				lLength = 1;
			}
			else if(lLead >= 0xc0 && lLead <= 0xdf)
			{
				lCodePoint = lLead & 0x1f;
				lLength = 2;
				lMinimum = 0x80;
			}
			else if(lLead >= 0xe0 && lLead <= 0xef)
			{
				lCodePoint = lLead & 0x0f;
				lLength = 3;
				lMinimum = 0x800;
			}
			else if(lLead >= 0xf0 && lLead <= 0xf7)
			{
				lCodePoint = lLead & 0x07;
				lLength = 4;
				lMinimum = 0x10000;
			}
			else
			{
				AppendWideCodePoint(sOutput, kUnicodeReplacementCharacter);
				++lPos;
				continue;
			}

			if(lPos + lLength > lSize)
			{
				AppendWideCodePoint(sOutput, kUnicodeReplacementCharacter);
				++lPos;
				continue;
			}

			bool bValidContinuations = true;
			for(size_t i = 1; i < lLength; ++i)
			{
				if(!IsUTF8Continuation(pBytes[lPos + i]))
				{
					bValidContinuations = false;
					break;
				}
				lCodePoint = (lCodePoint << 6) | (pBytes[lPos + i] & 0x3f);
			}

			if(!bValidContinuations)
			{
				AppendWideCodePoint(sOutput, kUnicodeReplacementCharacter);
				++lPos;
				continue;
			}

			if(lCodePoint < lMinimum || lCodePoint > 0x10ffff ||
				(lCodePoint >= 0xd800 && lCodePoint <= 0xdfff))
			{
				AppendWideCodePoint(sOutput, kUnicodeReplacementCharacter);
				lPos += lLength;
				continue;
			}

			AppendWideCodePoint(sOutput, lCodePoint);
			lPos += lLength;
		}

		return sOutput;
	}

	tString EncodeWideToUTF8(const tWString& asString)
	{
		tString sOutput;
		sOutput.reserve(asString.size());
		for(size_t i = 0; i < asString.size(); ++i)
		{
#if WCHAR_MAX > 0xffff
			AppendUTF8CodePoint(sOutput, static_cast<unsigned int>(asString[i]));
#else
			unsigned int lCodePoint = static_cast<unsigned int>(asString[i]);
			if(lCodePoint >= 0xd800 && lCodePoint <= 0xdbff && i + 1 < asString.size())
			{
				const unsigned int lLow = static_cast<unsigned int>(asString[i + 1]);
				if(lLow >= 0xdc00 && lLow <= 0xdfff)
				{
					lCodePoint = 0x10000 + ((lCodePoint - 0xd800) << 10) + (lLow - 0xdc00);
					++i;
				}
			}
			AppendUTF8CodePoint(sOutput, lCodePoint);
#endif
		}
		return sOutput;
	}
}
