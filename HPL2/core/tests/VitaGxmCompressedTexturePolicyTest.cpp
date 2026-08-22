/* Focused host tests for native Vita GXM BC mip layout and swizzling. */

#include "impl/VitaGxmCompressedTexturePolicy.h"

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {
	int gFailures = 0;

	void Check(bool abCondition, const std::string& asMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << asMessage << "\n";
		++gFailures;
	}
}

int main()
{
	using namespace hpl;
	Check(VitaGxmCompressedBlockBytes(eVitaGxmBlockCompression_BC1) == 8,
		"BC1 uses eight-byte blocks");
	Check(VitaGxmCompressedBlockBytes(eVitaGxmBlockCompression_BC2) == 16 &&
		VitaGxmCompressedBlockBytes(eVitaGxmBlockCompression_BC3) == 16,
		"BC2 and BC3 use sixteen-byte blocks");
	Check(VitaGxmFullMipCount(4096, 1) == 13 &&
		VitaGxmFullMipCount(1, 1) == 1 && VitaGxmFullMipCount(0, 1) == 0,
		"full mip counts are bounded by the largest dimension");

	cVitaGxmCompressedMipLayout levels[13];
	uint32_t totalSize = 0;
	Check(VitaGxmTryCompressedMipChainLayout(100, 60,
		eVitaGxmBlockCompression_BC1, 3, levels, 13, totalSize),
		"non-power-of-two BC1 chain has a valid padded layout");
	Check(levels[0].mlWidth == 100 && levels[0].mlHeight == 60 &&
		levels[0].mlSourceBlockWidth == 25 &&
		levels[0].mlSourceBlockHeight == 15 &&
		levels[0].mlStorageBlockWidth == 32 &&
		levels[0].mlStorageBlockHeight == 16 &&
		levels[0].mlSourceByteSize == 3000 &&
		levels[0].mlStorageByteSize == 4096 &&
		levels[0].mlStorageOffset == 0,
		"base level separates source blocks from power-of-two storage");
	Check(levels[1].mlWidth == 50 && levels[1].mlHeight == 30 &&
		levels[1].mlSourceBlockWidth == 13 &&
		levels[1].mlSourceBlockHeight == 8 &&
		levels[1].mlStorageBlockWidth == 16 &&
		levels[1].mlStorageBlockHeight == 8 &&
		levels[1].mlSourceByteSize == 832 &&
		levels[1].mlStorageByteSize == 1024 &&
		levels[1].mlStorageOffset == 4096,
		"second level begins after padded base storage");
	Check(levels[2].mlStorageOffset == 5120 && totalSize == 5376,
		"mip chain storage is contiguous and checked");
	Check(VitaGxmTryCompressedMipChainLayout(9, 9,
		eVitaGxmBlockCompression_BC1, 2, levels, 13, totalSize) &&
		levels[0].mlStorageBlockWidth == 4 &&
		levels[0].mlStorageBlockHeight == 4 &&
		levels[1].mlWidth == 4 && levels[1].mlHeight == 4 &&
		levels[1].mlStorageBlockWidth == 2 &&
		levels[1].mlStorageBlockHeight == 2 && totalSize == 160,
		"padded base dimensions are halved instead of repadded per mip");
	Check(!VitaGxmTryCompressedMipChainLayout(100, 60,
		eVitaGxmBlockCompression_BC1, 8, levels, 13, totalSize),
		"chains longer than the mathematical full chain are rejected");
	Check(!VitaGxmTryCompressedMipChainLayout(4097, 1,
		eVitaGxmBlockCompression_BC1, 1, levels, 13, totalSize),
		"dimensions beyond the GXM limit are rejected");

	uint32_t index = 0;
	Check(VitaGxmTryCompressedBlockIndex(0, 0, 4, 4, index) && index == 0,
		"Morton origin is zero");
	Check(VitaGxmTryCompressedBlockIndex(1, 0, 4, 4, index) && index == 2,
		"GXM places X in the odd Morton bits");
	Check(VitaGxmTryCompressedBlockIndex(0, 1, 4, 4, index) && index == 1,
		"GXM places Y in the even Morton bits");
	Check(VitaGxmTryCompressedBlockIndex(4, 1, 8, 4, index) && index == 17,
		"wide rectangular swizzles append square Morton tiles");
	Check(VitaGxmTryCompressedBlockIndex(1, 4, 4, 8, index) && index == 18,
		"tall rectangular swizzles append square Morton tiles");
	Check(!VitaGxmTryCompressedBlockIndex(0, 0, 3, 4, index),
		"non-power-of-two storage grids are rejected");

	cVitaGxmCompressedMipLayout swizzleLayout;
	swizzleLayout.mlWidth = 16;
	swizzleLayout.mlHeight = 16;
	swizzleLayout.mlSourceBlockWidth = 4;
	swizzleLayout.mlSourceBlockHeight = 4;
	swizzleLayout.mlStorageBlockWidth = 4;
	swizzleLayout.mlStorageBlockHeight = 4;
	swizzleLayout.mlSourceByteSize = 16 * 8;
	swizzleLayout.mlStorageByteSize = 16 * 8;
	swizzleLayout.mlStorageOffset = 0;
	std::vector<unsigned char> source(swizzleLayout.mlSourceByteSize);
	std::vector<unsigned char> destination(swizzleLayout.mlStorageByteSize);
	for(uint32_t block = 0; block < 16; ++block)
		memset(&source[block * 8], static_cast<int>(block), 8);
	Check(VitaGxmSwizzleCompressedMip(eVitaGxmBlockCompression_BC1,
		swizzleLayout, &source[0], source.size(), &destination[0],
		destination.size()), "BC1 source blocks swizzle successfully");
	const unsigned char expectedBlocks[16] = {
		0, 4, 1, 5, 8, 12, 9, 13, 2, 6, 3, 7, 10, 14, 11, 15
	};
	for(uint32_t block = 0; block < 16; ++block)
		Check(destination[block * 8] == expectedBlocks[block],
			"swizzled BC1 block order matches rectangular Morton order");
	Check(!VitaGxmSwizzleCompressedMip(eVitaGxmBlockCompression_BC1,
		swizzleLayout, &source[0], source.size() - 1, &destination[0],
		destination.size()), "short source data is rejected atomically");
	Check(!VitaGxmSwizzleCompressedMip(eVitaGxmBlockCompression_BC1,
		swizzleLayout, &source[0], source.size() + 1, &destination[0],
		destination.size()), "oversized source views are rejected");

	std::vector<unsigned char> rejectionDestination(
		swizzleLayout.mlStorageByteSize, 0xA5);
	const std::vector<unsigned char> rejectionSentinel =
		rejectionDestination;
	cVitaGxmCompressedMipLayout forgedLayout = swizzleLayout;
	forgedLayout.mlSourceByteSize = 1;
	Check(!VitaGxmSwizzleCompressedMip(eVitaGxmBlockCompression_BC1,
		forgedLayout, &source[0], forgedLayout.mlSourceByteSize,
		&rejectionDestination[0], rejectionDestination.size()) &&
		rejectionDestination == rejectionSentinel,
		"forged source products are rejected before destination writes");
	forgedLayout = swizzleLayout;
	forgedLayout.mlStorageByteSize = 8;
	Check(!VitaGxmSwizzleCompressedMip(eVitaGxmBlockCompression_BC1,
		forgedLayout, &source[0], source.size(), &rejectionDestination[0],
		forgedLayout.mlStorageByteSize) &&
		rejectionDestination == rejectionSentinel,
		"forged storage products are rejected before destination writes");
	forgedLayout = swizzleLayout;
	forgedLayout.mlSourceBlockWidth = 3;
	forgedLayout.mlStorageBlockWidth = 3;
	forgedLayout.mlSourceByteSize = 3 * 4 * 8;
	forgedLayout.mlStorageByteSize = 3 * 4 * 8;
	Check(!VitaGxmSwizzleCompressedMip(eVitaGxmBlockCompression_BC1,
		forgedLayout, &source[0], forgedLayout.mlSourceByteSize,
		&rejectionDestination[0], forgedLayout.mlStorageByteSize) &&
		rejectionDestination == rejectionSentinel,
		"non-power-of-two storage grids are rejected before writes");
	forgedLayout = swizzleLayout;
	forgedLayout.mlSourceBlockWidth = 0x80000000u;
	forgedLayout.mlSourceBlockHeight = 2;
	forgedLayout.mlStorageBlockWidth = 0x80000000u;
	forgedLayout.mlStorageBlockHeight = 2;
	forgedLayout.mlSourceByteSize = 1;
	forgedLayout.mlStorageByteSize = 1;
	Check(!VitaGxmSwizzleCompressedMip(eVitaGxmBlockCompression_BC1,
		forgedLayout, &source[0], 1, &rejectionDestination[0], 1) &&
		rejectionDestination == rejectionSentinel,
		"overflowing forged layout products are rejected before writes");
	forgedLayout.mlSourceBlockWidth = 0x40000000u;
	forgedLayout.mlSourceBlockHeight = 0x40000000u;
	forgedLayout.mlStorageBlockWidth = 0x40000000u;
	forgedLayout.mlStorageBlockHeight = 0x40000000u;
	forgedLayout.mlSourceByteSize = 0;
	forgedLayout.mlStorageByteSize = 0;
	Check(!VitaGxmSwizzleCompressedMip(eVitaGxmBlockCompression_BC3,
		forgedLayout, &source[0], 0, &rejectionDestination[0], 0) &&
		rejectionDestination == rejectionSentinel,
		"products that would wrap uint64 are rejected before iteration");
	Check(!VitaGxmTryCompressedBlockIndex(0, 0, 0x80000000u, 2,
		index), "overflowing storage block grids are rejected");

	cVitaGxmCompressedMipLayout paddedLayout;
	Check(VitaGxmTryCompressedMipChainLayout(5, 5,
		eVitaGxmBlockCompression_BC3, 1, &paddedLayout, 1, totalSize),
		"NPOT BC3 padding layout is valid");
	std::vector<unsigned char> bc3Source(paddedLayout.mlSourceByteSize);
	std::vector<unsigned char> bc3Destination(
		paddedLayout.mlStorageByteSize, 0xCC);
	for(uint32_t block = 0;
		block < paddedLayout.mlSourceBlockWidth *
			paddedLayout.mlSourceBlockHeight; ++block)
	{
		for(uint32_t byte = 0; byte < 16; ++byte)
			bc3Source[block * 16 + byte] =
				static_cast<unsigned char>(block * 16 + byte);
	}
	Check(VitaGxmSwizzleCompressedMip(eVitaGxmBlockCompression_BC3,
		paddedLayout, &bc3Source[0], bc3Source.size(),
		&bc3Destination[0], bc3Destination.size()),
		"BC3 blocks swizzle as opaque sixteen-byte elements");
	unsigned int nonZeroPaddingBytes = 0;
	for(uint32_t y = 0; y < paddedLayout.mlStorageBlockHeight; ++y)
	{
		for(uint32_t x = 0; x < paddedLayout.mlStorageBlockWidth; ++x)
		{
			if(x < paddedLayout.mlSourceBlockWidth &&
				y < paddedLayout.mlSourceBlockHeight)
				continue;
			uint32_t block = 0;
			Check(VitaGxmTryCompressedBlockIndex(x, y,
				paddedLayout.mlStorageBlockWidth,
				paddedLayout.mlStorageBlockHeight, block),
				"padded BC3 coordinate has a Morton destination");
			for(uint32_t byte = 0; byte < 16; ++byte)
				if(bc3Destination[block * 16 + byte] != 0)
					++nonZeroPaddingBytes;
		}
	}
	Check(nonZeroPaddingBytes == 0,
		"NPOT destination blocks remain deterministically zero padded");
	for(uint32_t y = 0; y < paddedLayout.mlSourceBlockHeight; ++y)
	{
		for(uint32_t x = 0; x < paddedLayout.mlSourceBlockWidth; ++x)
		{
			uint32_t block = 0;
			Check(VitaGxmTryCompressedBlockIndex(x, y,
				paddedLayout.mlStorageBlockWidth,
				paddedLayout.mlStorageBlockHeight, block),
				"source BC3 coordinate has a Morton destination");
			const uint32_t sourceBlock =
				y * paddedLayout.mlSourceBlockWidth + x;
			Check(std::memcmp(&bc3Destination[block * 16],
				&bc3Source[sourceBlock * 16], 16) == 0,
				"BC3 swizzle never changes bytes inside a block");
		}
	}

	if(gFailures != 0)
	{
		std::cerr << gFailures <<
			" Vita GXM compressed texture policy test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita GXM compressed texture policy tests passed\n";
	return EXIT_SUCCESS;
}
