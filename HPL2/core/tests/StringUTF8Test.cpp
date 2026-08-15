/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "system/StringUTF8.h"

#include <iostream>

namespace {

	bool ExpectCodePoints(const hpl::tString& asUTF8,
		const unsigned int* apExpected, size_t alExpectedCount,
		const char* apDescription)
	{
		const hpl::tWString sDecoded = hpl::DecodeUTF8ToWide(asUTF8);
		size_t lExpectedUnits = 0;
		for(size_t i = 0; i < alExpectedCount; ++i)
			lExpectedUnits += sizeof(wchar_t) == 2 && apExpected[i] > 0xffff ? 2 : 1;

		if(sDecoded.size() != lExpectedUnits)
		{
			std::cerr << apDescription << " produced " << sDecoded.size()
				<< " wchar units, expected " << lExpectedUnits << "\n";
			return false;
		}

		size_t lUnit = 0;
		for(size_t i = 0; i < alExpectedCount; ++i)
		{
			const unsigned int lExpected = apExpected[i];
			unsigned int lActual = static_cast<unsigned int>(sDecoded[lUnit++]);
			if(sizeof(wchar_t) == 2 && lExpected > 0xffff)
			{
				const unsigned int lLow = static_cast<unsigned int>(sDecoded[lUnit++]);
				lActual = 0x10000 + ((lActual - 0xd800) << 10) + (lLow - 0xdc00);
			}
			if(lActual != lExpected)
			{
				std::cerr << apDescription << " code point " << i << " was 0x"
					<< std::hex << lActual << ", expected 0x" << lExpected << std::dec << "\n";
				return false;
			}
		}
		return true;
	}

	bool TestUTF8Encoding()
	{
		hpl::tWString sValid;
		sValid.push_back(static_cast<wchar_t>('A'));
		sValid.push_back(static_cast<wchar_t>(0xe9));
		sValid.push_back(static_cast<wchar_t>(0x20ac));
		if(sizeof(wchar_t) == 2)
		{
			sValid.push_back(static_cast<wchar_t>(0xd83d));
			sValid.push_back(static_cast<wchar_t>(0xde42));
		}
		else
		{
			sValid.push_back(static_cast<wchar_t>(0x1f642));
		}

		const hpl::tString sExpected("A\xc3\xa9\xe2\x82\xac\xf0\x9f\x99\x82", 10);
		if(hpl::EncodeWideToUTF8(sValid) != sExpected)
		{
			std::cerr << "valid wide string did not encode as UTF-8\n";
			return false;
		}

		hpl::tWString sInvalid;
		sInvalid.push_back(static_cast<wchar_t>(0xd800));
		if(sizeof(wchar_t) == 4)
			sInvalid.push_back(static_cast<wchar_t>(0x110000));
		const hpl::tString sReplacement("\xef\xbf\xbd", 3);
		const hpl::tString sInvalidResult = hpl::EncodeWideToUTF8(sInvalid);
		const size_t lReplacementCount = sizeof(wchar_t) == 4 ? 2 : 1;
		hpl::tString sInvalidExpected;
		for(size_t i = 0; i < lReplacementCount; ++i) sInvalidExpected += sReplacement;
		if(sInvalidResult != sInvalidExpected)
		{
			std::cerr << "invalid wide scalar was not replaced during UTF-8 encoding\n";
			return false;
		}
		return true;
	}
}

int main()
{
	const unsigned int kValid[] = { 'A', 0xe9, 0x20ac, 0x1f642 };
	const unsigned int kReplacement[] = { 0xfffd };
	const unsigned int kTruncated[] = { 0xfffd, 0xfffd };
	const unsigned int kBadContinuation[] = { 0xfffd, '(', 0xfffd };
	const unsigned int kEmbeddedNull[] = { 0 };

	if(!ExpectCodePoints(hpl::tString("A\xc3\xa9\xe2\x82\xac\xf0\x9f\x99\x82", 10),
		kValid, 4, "valid UTF-8") ||
		!ExpectCodePoints(hpl::tString("\xc0\xaf", 2), kReplacement, 1, "overlong UTF-8") ||
		!ExpectCodePoints(hpl::tString("\xed\xa0\x80", 3), kReplacement, 1, "UTF-8 surrogate") ||
		!ExpectCodePoints(hpl::tString("\xf4\x90\x80\x80", 4), kReplacement, 1, "out-of-range UTF-8") ||
		!ExpectCodePoints(hpl::tString("\xe2\x82", 2), kTruncated, 2, "truncated UTF-8") ||
		!ExpectCodePoints(hpl::tString("\xe2\x28\xa1", 3), kBadContinuation, 3, "bad UTF-8 continuation") ||
		!ExpectCodePoints(hpl::tString("\0", 1), kEmbeddedNull, 1, "embedded null") ||
		!TestUTF8Encoding())
		return 1;

	std::cout << "UTF-8 string tests passed\n";
	return 0;
}
