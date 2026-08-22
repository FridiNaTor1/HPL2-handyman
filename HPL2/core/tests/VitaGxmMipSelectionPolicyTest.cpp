/* Focused host tests for native Vita GXM authored-mip selection. */

#include "impl/VitaGxmMipSelectionPolicy.h"

#include <cstdlib>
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
}

int main()
{
	using namespace hpl;
	Check(VitaGxmTextureFullMipLevelCount(256, 128) == 9 &&
		VitaGxmTextureFullMipLevelCount(1, 1) == 1 &&
		VitaGxmTextureFullMipLevelCount(0, 1) == 0,
		"full mip counts include the base level");
	Check(VitaGxmTextureMipDimension(256, 2) == 64 &&
		VitaGxmTextureMipDimension(3, 8) == 1 &&
		VitaGxmTextureMipDimension(1, UINT32_MAX) == 1,
		"mip dimensions halve and clamp to one without unsafe shifts");

	cVitaGxmMipSelection selection;
	Check(VitaGxmTrySelectAuthoredMipLevels(256, 128, 9, 2, true,
		selection) && selection.mlSourceStartLevel == 2 &&
		selection.mlResidentLevelCount == 7 && selection.mlWidth == 64 &&
		selection.mlHeight == 32,
		"downscale selects an authored level and keeps its remaining chain");
	Check(VitaGxmTrySelectAuthoredMipLevels(256, 128, 9, 2, false,
		selection) && selection.mlSourceStartLevel == 2 &&
		selection.mlResidentLevelCount == 1,
		"mipmapping disabled keeps only the selected authored level");
	Check(VitaGxmTrySelectAuthoredMipLevels(100, 60, 3, UINT32_MAX, true,
		selection) && selection.mlSourceStartLevel == 2 &&
		selection.mlResidentLevelCount == 1 && selection.mlWidth == 25 &&
		selection.mlHeight == 15,
		"downscale is capped at the last authored source level");

	// This is the compressed DDS base-only case: the policy must not request a
	// synthetic resize merely because a texture-quality downscale was requested.
	Check(VitaGxmTrySelectAuthoredMipLevels(7, 3, 1, 5, true,
		selection) && selection.mlSourceStartLevel == 0 &&
		selection.mlResidentLevelCount == 1 && selection.mlWidth == 7 &&
		selection.mlHeight == 3,
		"a compressed base-only source remains full size");
	Check(VitaGxmTrySelectAuthoredMipLevels(1, 64, 7, 5, true,
		selection) && selection.mlWidth == 1 && selection.mlHeight == 2 &&
		selection.mlResidentLevelCount == 2,
		"thin texture dimensions clamp while authored levels remain resident");

	Check(VitaGxmTrySelectAuthoredMipLevels(4096, 1, 13, 12, true,
		selection) && selection.mlSourceStartLevel == 12 &&
		selection.mlResidentLevelCount == 1 && selection.mlWidth == 1 &&
		selection.mlHeight == 1,
		"the maximum GXM dimension accepts its complete thirteen-level chain");
	cVitaGxmMipSelection sentinel = { 17, 19, 23, 29 };
	Check(!VitaGxmTrySelectAuthoredMipLevels(4097, 1, 1, 0, true,
		sentinel) && sentinel.mlSourceStartLevel == 17 &&
		sentinel.mlResidentLevelCount == 19 && sentinel.mlWidth == 23 &&
		sentinel.mlHeight == 29,
		"dimensions beyond GXM's limit are rejected atomically");
	Check(!VitaGxmTrySelectAuthoredMipLevels(4096, 1, 14, 0, true,
		selection), "chains longer than the full GXM mip chain are rejected");
	Check(!VitaGxmTrySelectAuthoredMipLevels(1, 1, 2, 0, true,
		selection), "a one-pixel image cannot claim a second authored level");
	Check(!VitaGxmTrySelectAuthoredMipLevels(0, 4, 1, 0, true,
		selection) && !VitaGxmTrySelectAuthoredMipLevels(4, 0, 1, 0,
		true, selection), "zero source dimensions are rejected");
	Check(!VitaGxmTrySelectAuthoredMipLevels(4, 4, 0, 0, true,
		selection), "a zero source-level count is rejected");

	if(gFailures != 0)
	{
		std::cerr << gFailures <<
			" Vita GXM mip-selection policy test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita GXM mip-selection policy tests passed\n";
	return EXIT_SUCCESS;
}
