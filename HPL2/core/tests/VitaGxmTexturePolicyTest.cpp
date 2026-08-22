/* Focused host tests for native Vita GXM source-texture conversion. */

#include "impl/VitaGxmTexturePolicy.h"

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

namespace {
	int gFailures = 0;

	void Check(bool abCondition, const std::string& asMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << asMessage << "\n";
		++gFailures;
	}

	void CheckPixel(hpl::eVitaGxmTextureSourceFormat aFormat,
		const unsigned char* apSource, const unsigned char* apExpected,
		const std::string& asMessage)
	{
		unsigned char converted[4] = { 0, 0, 0, 0 };
		Check(hpl::VitaGxmConvertTextureRowToRgba8(
			aFormat, apSource, 1, converted) &&
			std::memcmp(converted, apExpected, sizeof(converted)) == 0,
			asMessage);
	}
}

int main()
{
	using namespace hpl;
	const unsigned char alpha[] = { 17 };
	const unsigned char luminance[] = { 23 };
	const unsigned char luminanceAlpha[] = { 31, 37 };
	const unsigned char rgb[] = { 41, 43, 47 };
	const unsigned char rgba[] = { 53, 59, 61, 67 };
	const unsigned char bgr[] = { 71, 73, 79 };
	const unsigned char bgra[] = { 83, 89, 97, 101 };
	const unsigned char expectedAlpha[] = { 255, 255, 255, 17 };
	const unsigned char expectedLuminance[] = { 23, 23, 23, 255 };
	const unsigned char expectedLuminanceAlpha[] = { 31, 31, 31, 37 };
	const unsigned char expectedRgb[] = { 41, 43, 47, 255 };
	const unsigned char expectedRgba[] = { 53, 59, 61, 67 };
	const unsigned char expectedBgr[] = { 79, 73, 71, 255 };
	const unsigned char expectedBgra[] = { 97, 89, 83, 101 };
	CheckPixel(eVitaGxmTextureSource_Alpha8, alpha, expectedAlpha,
		"alpha expands to white RGB with the source alpha");
	CheckPixel(eVitaGxmTextureSource_Luminance8, luminance,
		expectedLuminance, "luminance expands across RGB");
	CheckPixel(eVitaGxmTextureSource_LuminanceAlpha8, luminanceAlpha,
		expectedLuminanceAlpha, "luminance-alpha preserves both channels");
	CheckPixel(eVitaGxmTextureSource_RGB8, rgb, expectedRgb,
		"RGB gains an opaque alpha channel");
	CheckPixel(eVitaGxmTextureSource_RGBA8, rgba, expectedRgba,
		"RGBA remains byte-identical");
	CheckPixel(eVitaGxmTextureSource_BGR8, bgr, expectedBgr,
		"BGR swaps red and blue");
	CheckPixel(eVitaGxmTextureSource_BGRA8, bgra, expectedBgra,
		"BGRA swaps red and blue while preserving alpha");

	uint32_t sourceRowSize = 0;
	uint32_t gpuPitch = 0;
	uint32_t gpuByteSize = 0;
	Check(VitaGxmTryTextureUploadLayout(7, 3,
		eVitaGxmTextureSource_RGB8, 24, sourceRowSize, gpuPitch,
		gpuByteSize) && sourceRowSize == 21 && gpuPitch == 32 &&
		gpuByteSize == 96,
		"upload layout separates source pitch from aligned RGBA GPU pitch");
	Check(!VitaGxmTryTextureUploadLayout(7, 3,
		eVitaGxmTextureSource_RGB8, 20, sourceRowSize, gpuPitch,
		gpuByteSize), "short source rows are rejected");
	Check(!VitaGxmTryTextureUploadLayout(1, 2,
		eVitaGxmTextureSource_RGBA8, UINT32_MAX, sourceRowSize, gpuPitch,
		gpuByteSize), "source pitch times height overflow is rejected");
	Check(!VitaGxmTryTextureUploadLayout(7, 3,
		static_cast<eVitaGxmTextureSourceFormat>(eVitaGxmTextureSource_Count),
		0, sourceRowSize, gpuPitch, gpuByteSize),
		"unknown source formats are rejected");
	Check(VitaGxmConvertTextureRowToRgba8(eVitaGxmTextureSource_RGBA8,
		NULL, 0, NULL), "an empty conversion does not dereference null pointers");
	Check(!VitaGxmConvertTextureRowToRgba8(eVitaGxmTextureSource_RGBA8,
		NULL, 1, NULL), "non-empty conversions require source and destination");

	if(gFailures != 0)
	{
		std::cerr << gFailures << " Vita GXM texture policy test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita GXM texture policy tests passed\n";
	return EXIT_SUCCESS;
}
