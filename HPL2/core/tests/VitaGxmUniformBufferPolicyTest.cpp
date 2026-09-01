/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "impl/VitaGxmUniformBufferPolicy.h"

#include <cstdlib>
#include <cstring>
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

	float FloatFromBits(uint32_t alBits)
	{
		float value = 0.0f;
		std::memcpy(&value, &alBits, sizeof(value));
		return value;
	}

	uint32_t FloatBits(float afValue)
	{
		uint32_t bits = 0;
		std::memcpy(&bits, &afValue, sizeof(bits));
		return bits;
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

	void TestEveryValidShapeAndArraySizeBitwise()
	{
		using namespace hpl;
		const uint32_t sentinelBits = 0x7FC0A55Au;
		const uint32_t valueBits[] = {
			0x00000000u, 0x80000000u, 0x3F800000u, 0xBF800000u,
			0x7F800000u, 0xFF800000u, 0x00000001u, 0x007FFFFFu,
			0x7FC01234u, 0xFFC05678u, 0x41200000u, 0xC2480000u,
			0x3EAAAAABu, 0x00800000u, 0x7F7FFFFFu, 0xFF7FFFFFu
		};
		const unsigned int valuePatternCount =
			static_cast<unsigned int>(sizeof(valueBits) / sizeof(valueBits[0]));

		for(uint32_t components = 1; components <= 4; ++components)
		{
			for(uint32_t arraySize = 1; arraySize <= 8; ++arraySize)
			{
				const uint32_t stride = arraySize > 1 && components > 1
					? (components + 1u) & ~1u : components;
				const uint32_t extent =
					(arraySize - 1u) * stride + components;
				const uint32_t resourceIndex = 3;
				const uint32_t bufferCount = resourceIndex + extent + 2;
				const uint32_t valueCount = components * arraySize;
				std::vector<float> buffer(bufferCount,
					FloatFromBits(sentinelBits));
				std::vector<float> values(valueCount, 0.0f);
				for(uint32_t i = 0; i < valueCount; ++i)
					values[i] = FloatFromBits(valueBits[
						(i + components + arraySize) % valuePatternCount]);

				cVitaGxmPackedUniformLayout layout;
				Check(VitaGxmBuildPackedF32UniformLayout(resourceIndex,
					components, arraySize, bufferCount, layout),
					"every supported F32 shape and array size builds");
				Check(VitaGxmWritePackedF32Uniform(&buffer[0], bufferCount,
					layout, &values[0], valueCount),
					"every supported F32 shape and array size writes");

				for(uint32_t offset = 0; offset < bufferCount; ++offset)
				{
					bool written = false;
					uint32_t expectedBits = sentinelBits;
					for(uint32_t element = 0; element < arraySize; ++element)
					{
						const uint32_t elementOffset =
							resourceIndex + element * stride;
						if(offset < elementOffset ||
							offset >= elementOffset + components)
							continue;
						written = true;
						expectedBits = FloatBits(values[
							element * components + offset - elementOffset]);
						break;
					}
					Check(FloatBits(buffer[offset]) == expectedBits,
						written ? "packed values retain their exact bits" :
							"padding and surrounding lanes retain sentinel bits");
				}
			}
		}
	}

	void CheckMalformedWriteRejected(
		const hpl::cVitaGxmPackedUniformLayout& aLayout,
		const std::string& asMessage)
	{
		const uint32_t sentinelBits = 0x7FC0A55Au;
		float buffer[32];
		float before[32];
		float values[16];
		for(unsigned int i = 0; i < 32; ++i)
			buffer[i] = FloatFromBits(sentinelBits + i);
		for(unsigned int i = 0; i < 16; ++i)
			values[i] = FloatFromBits(0x3F000000u + i);
		std::memcpy(before, buffer, sizeof(buffer));
		Check(!hpl::VitaGxmWritePackedF32Uniform(buffer, 32, aLayout,
			values, aLayout.mlValueCount) &&
			std::memcmp(buffer, before, sizeof(buffer)) == 0, asMessage);
	}

	void TestMalformedWriteLayoutsFailAtomically()
	{
		using namespace hpl;
		cVitaGxmPackedUniformLayout valid;
		Check(VitaGxmBuildPackedF32UniformLayout(2, 3, 3, 32, valid),
			"malformed write fixtures start from a valid padded layout");

		cVitaGxmPackedUniformLayout malformed = valid;
		malformed.mlComponentCount = 0;
		CheckMalformedWriteRejected(malformed,
			"zero-component writes fail without mutating the buffer");
		malformed = valid;
		malformed.mlComponentCount = 5;
		CheckMalformedWriteRejected(malformed,
			"oversized-component writes fail without mutating the buffer");
		malformed = valid;
		malformed.mlArraySize = 0;
		CheckMalformedWriteRejected(malformed,
			"zero-sized array writes fail without mutating the buffer");
		malformed = valid;
		malformed.mlElementStrideFloats = 2;
		CheckMalformedWriteRejected(malformed,
			"undersized array strides fail without mutating the buffer");
		malformed = valid;
		malformed.mlValueCount = 8;
		CheckMalformedWriteRejected(malformed,
			"inconsistent value counts fail without mutating the buffer");
		malformed = valid;
		malformed.mlStorageExtentFloats = valid.mlStorageExtentFloats - 1u;
		CheckMalformedWriteRejected(malformed,
			"undersized storage extents fail without mutating the buffer");
		malformed = valid;
		malformed.mlStorageExtentFloats = valid.mlStorageExtentFloats + 1u;
		CheckMalformedWriteRejected(malformed,
			"oversized storage extents fail without mutating the buffer");
		malformed = valid;
		malformed.mlResourceIndex = 32;
		CheckMalformedWriteRejected(malformed,
			"out-of-buffer resource indices fail without mutating the buffer");
		malformed = valid;
		malformed.mlArraySize = UINT32_MAX;
		malformed.mlValueCount = UINT32_MAX;
		CheckMalformedWriteRejected(malformed,
			"overflowing array layouts fail without mutating the buffer");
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
	TestEveryValidShapeAndArraySizeBitwise();
	TestMalformedWriteLayoutsFailAtomically();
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
