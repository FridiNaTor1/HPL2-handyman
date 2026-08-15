/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "impl/VulkanTextureCompression.h"

#include <cstring>
#include <iostream>

namespace {

	bool ExpectPixel(const unsigned char* apPixels, unsigned int alIndex,
		unsigned int alR, unsigned int alG, unsigned int alB, unsigned int alA,
		const char* apDescription)
	{
		const unsigned char* pixel = apPixels + alIndex * 4;
		if (pixel[0] == alR && pixel[1] == alG && pixel[2] == alB && pixel[3] == alA)
			return true;
		std::cerr << apDescription << " pixel " << alIndex << " was ("
			<< static_cast<unsigned int>(pixel[0]) << ","
			<< static_cast<unsigned int>(pixel[1]) << ","
			<< static_cast<unsigned int>(pixel[2]) << ","
			<< static_cast<unsigned int>(pixel[3]) << ")\n";
		return false;
	}

	bool TestDXT1OpaqueAndEdges()
	{
		// RGB565 red, green, followed by indices 0,1,2,3 across each row.
		const unsigned char block[8] = {
			0x00, 0xf8, 0xe0, 0x07, 0xe4, 0xe4, 0xe4, 0xe4
		};
		unsigned char output[3 * 2 * 4 + 4];
		std::memset(output, 0xcd, sizeof(output));
		if (!hpl::DecodeVulkanDXTToRGBA8(hpl::eVulkanDXTDecodeFormat_DXT1,
			block, sizeof(block), 3, 2, 1, output, 3 * 2 * 4)) return false;
		return ExpectPixel(output, 0, 255, 0, 0, 255, "DXT1 opaque") &&
			ExpectPixel(output, 1, 0, 255, 0, 255, "DXT1 opaque") &&
			ExpectPixel(output, 2, 170, 85, 0, 255, "DXT1 opaque") &&
			output[24] == 0xcd && output[27] == 0xcd;
	}

	bool TestDXT1Transparent()
	{
		const unsigned char block[8] = {
			0x00, 0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff
		};
		unsigned char output[4 * 4 * 4];
		return hpl::DecodeVulkanDXTToRGBA8(hpl::eVulkanDXTDecodeFormat_DXT1,
			block, sizeof(block), 4, 4, 1, output, sizeof(output)) &&
			ExpectPixel(output, 0, 0, 0, 0, 0, "DXT1 transparent");
	}

	bool TestDXT3Alpha()
	{
		const unsigned char block[16] = {
			0x50, 0xfa, 0x50, 0xfa, 0x50, 0xfa, 0x50, 0xfa,
			0x00, 0xf8, 0xe0, 0x07, 0x00, 0x00, 0x00, 0x00
		};
		unsigned char output[4 * 4 * 4];
		return hpl::DecodeVulkanDXTToRGBA8(hpl::eVulkanDXTDecodeFormat_DXT3,
			block, sizeof(block), 4, 4, 1, output, sizeof(output)) &&
			ExpectPixel(output, 0, 255, 0, 0, 0, "DXT3 alpha") &&
			ExpectPixel(output, 1, 255, 0, 0, 85, "DXT3 alpha") &&
			ExpectPixel(output, 2, 255, 0, 0, 170, "DXT3 alpha") &&
			ExpectPixel(output, 3, 255, 0, 0, 255, "DXT3 alpha");
	}

	bool TestDXT5Alpha()
	{
		// Alpha indices 0,1,2,7 then zero. The first four values are
		// 255, 0, 218 and 36 for endpoints 255/0.
		const unsigned long long alphaIndices = 0ull | (1ull << 3) |
			(2ull << 6) | (7ull << 9);
		unsigned char block[16] = { 255, 0, 0, 0, 0, 0, 0, 0,
			0x00, 0xf8, 0xe0, 0x07, 0, 0, 0, 0 };
		for (unsigned int i = 0; i < 6; ++i)
			block[i + 2] = static_cast<unsigned char>((alphaIndices >> (i * 8)) & 0xff);
		unsigned char output[4 * 4 * 4];
		return hpl::DecodeVulkanDXTToRGBA8(hpl::eVulkanDXTDecodeFormat_DXT5,
			block, sizeof(block), 4, 4, 1, output, sizeof(output)) &&
			ExpectPixel(output, 0, 255, 0, 0, 255, "DXT5 alpha") &&
			ExpectPixel(output, 1, 255, 0, 0, 0, "DXT5 alpha") &&
			ExpectPixel(output, 2, 255, 0, 0, 218, "DXT5 alpha") &&
			ExpectPixel(output, 3, 255, 0, 0, 36, "DXT5 alpha");
	}
}

int main()
{
	if (!TestDXT1OpaqueAndEdges() || !TestDXT1Transparent() ||
		!TestDXT3Alpha() || !TestDXT5Alpha()) return 1;
	std::cout << "Vulkan texture compression tests passed\n";
	return 0;
}
