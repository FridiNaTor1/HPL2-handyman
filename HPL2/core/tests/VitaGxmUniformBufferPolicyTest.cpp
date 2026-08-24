/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "impl/VitaGxmUniformBufferPolicy.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#ifndef HPL2_VITA_GPU_PROGRAM_SOURCE_PATH
#error HPL2_VITA_GPU_PROGRAM_SOURCE_PATH must identify GpuProgramVitaGxm.cpp
#endif

namespace
{
	int gFailures = 0;

	void Check(bool abCondition, const std::string& asMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << asMessage << "\n";
		++gFailures;
	}

	std::string ReadGpuProgramSource()
	{
		std::ifstream input(HPL2_VITA_GPU_PROGRAM_SOURCE_PATH,
			std::ios::in | std::ios::binary);
		std::ostringstream source;
		source << input.rdbuf();
		Check(input.good() || input.eof(),
			"GpuProgramVitaGxm.cpp can be read");
		return source.str();
	}

	unsigned int CountText(const std::string& asText,
		const std::string& asNeedle)
	{
		unsigned int count = 0;
		std::string::size_type position = 0;
		while((position = asText.find(asNeedle, position)) !=
			std::string::npos)
		{
			++count;
			position += asNeedle.size();
		}
		return count;
	}

	void TestTightlyPackedShapes()
	{
		using namespace hpl;
		cVitaGxmPackedUniformLayout layout;
		Check(VitaGxmBuildPackedF32UniformLayout(3, 1, 1, 8, layout) &&
			layout.mlValueCount == 1 && layout.mlElementStrideFloats == 1 &&
			layout.mlStorageExtentFloats == 1,
			"a scalar occupies one float at its reflected resource index");

		float scalarBuffer[8];
		for(unsigned int i = 0; i < 8; ++i) scalarBuffer[i] = -1.0f;
		const float scalar = 7.25f;
		Check(VitaGxmWritePackedF32Uniform(scalarBuffer, 8, layout,
			&scalar, 1) && scalarBuffer[3] == scalar &&
			scalarBuffer[2] == -1.0f && scalarBuffer[4] == -1.0f,
			"a scalar write changes only its reflected float");

		Check(VitaGxmBuildPackedF32UniformLayout(1, 4, 4, 17, layout) &&
			layout.mlValueCount == 16 && layout.mlElementStrideFloats == 4 &&
			layout.mlStorageExtentFloats == 16,
			"a float4x4 remains sixteen contiguous column-major floats");
		float matrix4Values[16];
		float matrix4Buffer[17];
		for(unsigned int i = 0; i < 16; ++i)
			matrix4Values[i] = static_cast<float>(i + 1);
		for(unsigned int i = 0; i < 17; ++i) matrix4Buffer[i] = -2.0f;
		Check(VitaGxmWritePackedF32Uniform(matrix4Buffer, 17, layout,
			matrix4Values, 16), "a float4x4 write is accepted");
		for(unsigned int i = 0; i < 16; ++i)
			Check(matrix4Buffer[i + 1] == matrix4Values[i],
				"float4x4 values retain their linear order");

		Check(VitaGxmBuildPackedF32UniformLayout(2, 1, 4, 6, layout) &&
			layout.mlElementStrideFloats == 1 &&
			layout.mlStorageExtentFloats == 4,
			"a scalar array remains tightly packed at 32-bit alignment");
		Check(VitaGxmBuildPackedF32UniformLayout(2, 2, 3, 8, layout) &&
			layout.mlElementStrideFloats == 2 &&
			layout.mlStorageExtentFloats == 6,
			"a float2 array is already eight-byte aligned");
	}

	void TestFloat3ArrayPadding()
	{
		using namespace hpl;
		cVitaGxmPackedUniformLayout layout;
		Check(VitaGxmBuildPackedF32UniformLayout(2, 3, 3, 16, layout) &&
			layout.mlValueCount == 9 && layout.mlElementStrideFloats == 4 &&
			layout.mlStorageExtentFloats == 11,
			"a float3x3 uses a four-float GXM array stride");

		float values[9];
		float buffer[16];
		for(unsigned int i = 0; i < 9; ++i)
			values[i] = static_cast<float>(10 + i);
		for(unsigned int i = 0; i < 16; ++i) buffer[i] = -3.0f;
		Check(VitaGxmWritePackedF32Uniform(buffer, 16, layout, values, 9),
			"a float3x3 write fits its validated packed range");
		const unsigned int expectedOffsets[9] =
			{ 2, 3, 4, 6, 7, 8, 10, 11, 12 };
		for(unsigned int i = 0; i < 9; ++i)
			Check(buffer[expectedOffsets[i]] == values[i],
				"float3x3 columns retain HPL's transposed value order");
		Check(buffer[5] == -3.0f && buffer[9] == -3.0f &&
			buffer[13] == -3.0f,
			"float3x3 writes leave every alignment lane untouched");
	}

	void TestValidationAndOverlapRejection()
	{
		using namespace hpl;
		cVitaGxmPackedUniformLayout layout;
		Check(!VitaGxmBuildPackedF32UniformLayout(0, 0, 1, 4, layout) &&
			!VitaGxmBuildPackedF32UniformLayout(0, 5, 1, 8, layout) &&
			!VitaGxmBuildPackedF32UniformLayout(0, 1, 0, 4, layout) &&
			!VitaGxmBuildPackedF32UniformLayout(4, 1, 1, 4, layout) &&
			!VitaGxmBuildPackedF32UniformLayout(2, 3, 3, 12, layout),
			"zero, oversized, and out-of-buffer layouts fail closed");

		Check(VitaGxmBuildPackedF32UniformLayout(2, 3, 3, 16, layout),
			"valid overlap fixture layout is created");
		uint8_t occupied[16] = { 0 };
		Check(VitaGxmReservePackedF32Uniform(occupied, 16, layout),
			"the first reflected range reserves its written lanes");
		cVitaGxmPackedUniformLayout paddingScalar;
		Check(VitaGxmBuildPackedF32UniformLayout(5, 1, 1, 16,
			paddingScalar) && VitaGxmReservePackedF32Uniform(occupied, 16,
			paddingScalar),
			"a scalar may use an untouched float3 alignment lane");
		cVitaGxmPackedUniformLayout overlappingScalar;
		Check(VitaGxmBuildPackedF32UniformLayout(4, 1, 1, 16,
			overlappingScalar) && !VitaGxmReservePackedF32Uniform(occupied,
			16, overlappingScalar),
			"overlapping reflected uniform writes are rejected");

		uint8_t atomicOccupied[8] = { 0 };
		atomicOccupied[3] = 1;
		cVitaGxmPackedUniformLayout partlyOverlapping;
		Check(VitaGxmBuildPackedF32UniformLayout(1, 3, 1, 8,
			partlyOverlapping) && !VitaGxmReservePackedF32Uniform(
			atomicOccupied, 8, partlyOverlapping) &&
			atomicOccupied[1] == 0 && atomicOccupied[2] == 0,
			"a failed reservation does not partially mutate occupancy state");

		float buffer[4] = { 0, 0, 0, 0 };
		const float value = 1.0f;
		Check(!VitaGxmWritePackedF32Uniform(NULL, 4, overlappingScalar,
			&value, 1) && !VitaGxmWritePackedF32Uniform(buffer, 4,
			overlappingScalar, NULL, 1) &&
			!VitaGxmWritePackedF32Uniform(buffer, 4,
			overlappingScalar, &value, 2),
			"null pointers and mismatched value counts fail closed");
	}

	void TestNativeAdapterBatchingContract()
	{
		const std::string source = ReadGpuProgramSource();
		Check(CountText(source, "sceGxmSetUniformDataF(") == 1,
			"the native adapter uses the SDK per-uniform helper only for link-time packing validation");
		const std::string::size_type prepare = source.find(
			"cGpuProgramVitaGxm::PrepareUniformBuffers");
		const std::string::size_type nextMethod = source.find(
			"cGpuProgramVitaGxm::MakeFragmentKey", prepare);
		Check(prepare != std::string::npos && nextMethod != std::string::npos,
			"the draw-time uniform preparation method has stable boundaries");
		if(prepare != std::string::npos && nextMethod != std::string::npos)
		{
			const std::string body = source.substr(prepare,
				nextMethod - prepare);
			Check(body.find("sceGxmSetUniformDataF(") == std::string::npos,
				"draw-time uniform preparation makes no per-uniform SDK calls");
			Check(body.find("memcpy(pUniformBuffer, &packedBuffer[0]") !=
				std::string::npos,
				"draw-time preparation copies each retained stage image directly");
		}
	}
}

int main()
{
	TestTightlyPackedShapes();
	TestFloat3ArrayPadding();
	TestValidationAndOverlapRejection();
	TestNativeAdapterBatchingContract();
	if(gFailures != 0)
	{
		std::cerr << gFailures << " test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita GXM uniform-buffer policy tests passed\n";
	return EXIT_SUCCESS;
}
