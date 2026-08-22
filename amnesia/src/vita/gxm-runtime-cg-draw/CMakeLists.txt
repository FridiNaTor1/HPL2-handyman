cmake_minimum_required(VERSION 3.16)
project(AmnesiaVitaGxmRuntimeCgDraw LANGUAGES C CXX)

option(HPL2_RUNTIME_CG_ENABLE_SHADER_CACHE
	"Exercise production persistent GXP cache instead of forcing compilation"
	OFF)
option(HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF
	"Render an isolated production-forward RGBA8/BC1 diagnostic grid"
	OFF)
option(HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_REPEAT_UV
	"Use repeat addressing and large signed UVs in the isolated texture proof"
	OFF)
option(HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_HIGH_VERTEX_INDEX
	"Fetch the isolated proof quad from vertex indices near 60000" OFF)
option(HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_LINEAR_FILTER
	"Use production-default bilinear filtering in the isolated texture proof"
	OFF)
option(HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_FALLBACK_MATERIAL_MAPS
	"Bind the production one-pixel fallback to material sampler units 1..3"
	OFF)
set(HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_FALLBACK_MAP_MASK "7" CACHE STRING
	"Fallback-map unit mask: bit 0=normal, bit 1=specular, bit 2=auxiliary")
if(NOT HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_FALLBACK_MAP_MASK MATCHES
	"^[0-7]$")
	message(FATAL_ERROR
		"HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_FALLBACK_MAP_MASK must be 0..7")
endif()
set(HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_FRAME_COUNT 3600 CACHE STRING
	"Frames rendered by the opt-in production-forward texture diagnostic")
if(HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_REPEAT_UV AND
	NOT HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF)
	message(FATAL_ERROR
		"The repeat-UV diagnostic requires HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF")
endif()
if(HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_HIGH_VERTEX_INDEX AND
	NOT HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF)
	message(FATAL_ERROR
		"The high-index diagnostic requires HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF")
endif()
if(HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_LINEAR_FILTER AND
	NOT HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF)
	message(FATAL_ERROR
		"The linear-filter diagnostic requires HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF")
endif()
if(HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_FALLBACK_MATERIAL_MAPS AND
	NOT HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF)
	message(FATAL_ERROR
		"The fallback-map diagnostic requires HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF")
endif()

if(NOT VITA)
	message(FATAL_ERROR "This entry point requires the VitaSDK toolchain")
endif()

include(FetchContent)
include("${VITASDK}/share/vita.cmake")

get_filename_component(HPL2_REPOSITORY_ROOT
	"${CMAKE_CURRENT_LIST_DIR}/../../../.." ABSOLUTE)
set(HPL2_CORE_ROOT "${HPL2_REPOSITORY_ROOT}/HPL2/core")
set(HPL2_VITA_PLATFORM_ROOT
	"${HPL2_REPOSITORY_ROOT}/amnesia/src/game/platform/vita")

# Build the exact extension-free VitaShaRK source used by the production
# native renderer. In particular, never fall back to the packaged archive,
# whose default configuration pulls in SceShaccCgExt compiler data.
set(HPL2_RUNTIME_CG_VITASHARK_TAG "v.1.5")
FetchContent_Declare(hpl2_runtime_cg_vitashark_source
	URL
		"https://github.com/Rinnegatamante/vitaShaRK/archive/refs/tags/${HPL2_RUNTIME_CG_VITASHARK_TAG}.tar.gz"
	URL_HASH
		"SHA256=07fd6b72c3cd9a7ce85b73474d85a3b10d6ca5e0d5e0eccb1715b68de895376c"
	DOWNLOAD_EXTRACT_TIMESTAMP TRUE
	SOURCE_SUBDIR hpl2-source-only)
FetchContent_MakeAvailable(hpl2_runtime_cg_vitashark_source)

add_library(hpl2_runtime_cg_vitashark STATIC
	"${hpl2_runtime_cg_vitashark_source_SOURCE_DIR}/source/vitashark.c")
set_target_properties(hpl2_runtime_cg_vitashark PROPERTIES
	OUTPUT_NAME vitaShaRK-hpl2-runtime-cg-noext
	C_STANDARD 11
	C_STANDARD_REQUIRED YES
	C_EXTENSIONS YES)
target_compile_definitions(hpl2_runtime_cg_vitashark PRIVATE
	DISABLE_SHACCCG_EXTENSIONS=1)
target_compile_options(hpl2_runtime_cg_vitashark PRIVATE
	-O2 -ffast-math -mtune=cortex-a9 -mfpu=neon
	-Wall -Wextra -Werror
	-Wno-unused-parameter -Wno-enum-conversion -Wno-sign-compare)
target_include_directories(hpl2_runtime_cg_vitashark PUBLIC
	"${hpl2_runtime_cg_vitashark_source_SOURCE_DIR}/source")

add_executable(VitaGxmRuntimeCgDraw
	"${CMAKE_CURRENT_LIST_DIR}/VitaNativeRuntimeCgDraw.cpp"
	"${HPL2_CORE_ROOT}/sources/graphics/Bitmap.cpp"
	"${HPL2_CORE_ROOT}/sources/graphics/Color.cpp"
	"${HPL2_CORE_ROOT}/sources/graphics/GraphicsTypes.cpp"
	"${HPL2_CORE_ROOT}/sources/impl/DepthStencilBufferVitaGxm.cpp"
	"${HPL2_CORE_ROOT}/sources/impl/FrameBufferVitaGxm.cpp"
	"${HPL2_CORE_ROOT}/sources/impl/GpuProgramVitaGxm.cpp"
	"${HPL2_CORE_ROOT}/sources/impl/GpuShaderVitaGxm.cpp"
	"${HPL2_CORE_ROOT}/sources/impl/LowLevelGraphicsVitaGxm.cpp"
	"${HPL2_CORE_ROOT}/sources/impl/TextureVitaGxm.cpp"
	"${HPL2_CORE_ROOT}/sources/impl/VertexBufferVitaGxm.cpp"
	"${HPL2_CORE_ROOT}/sources/impl/VitaGxmContext.cpp"
	"${HPL2_CORE_ROOT}/sources/impl/VitaGxmForwardShaderSources.cpp"
	"${HPL2_CORE_ROOT}/sources/impl/VitaShaderCompilerModule.cpp"
	"${HPL2_CORE_ROOT}/sources/math/BoundingVolume.cpp"
	"${HPL2_CORE_ROOT}/sources/math/Math.cpp"
	"${HPL2_CORE_ROOT}/sources/math/MathTypes.cpp"
	"${HPL2_CORE_ROOT}/sources/resources/ResourceBase.cpp"
	"${HPL2_CORE_ROOT}/sources/system/SerializeClass.cpp")
target_compile_definitions(VitaGxmRuntimeCgDraw PRIVATE
	HPL2_VITA=1
	HPL2_VITA_RUNTIME_SHADER_COMPILER=1
	HPL2_VITA_GXM_MINIMAL_TEST_RUNTIME=1)
if(HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF)
	target_compile_definitions(VitaGxmRuntimeCgDraw PRIVATE
		HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF=1
		"HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_FRAME_COUNT=${HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_FRAME_COUNT}")
	if(HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_REPEAT_UV)
		target_compile_definitions(VitaGxmRuntimeCgDraw PRIVATE
			HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_REPEAT_UV=1)
	endif()
	if(HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_HIGH_VERTEX_INDEX)
		target_compile_definitions(VitaGxmRuntimeCgDraw PRIVATE
			HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_HIGH_VERTEX_INDEX=1)
	endif()
	if(HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_LINEAR_FILTER)
		target_compile_definitions(VitaGxmRuntimeCgDraw PRIVATE
			HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_LINEAR_FILTER=1)
	endif()
	if(HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_FALLBACK_MATERIAL_MAPS)
		target_compile_definitions(VitaGxmRuntimeCgDraw PRIVATE
			HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_FALLBACK_MATERIAL_MAPS=1
			"HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_FALLBACK_MAP_MASK=${HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_FALLBACK_MAP_MASK}")
	endif()
endif()
if(HPL2_RUNTIME_CG_ENABLE_SHADER_CACHE)
	target_compile_definitions(VitaGxmRuntimeCgDraw PRIVATE
		HPL2_RUNTIME_CG_ENABLE_SHADER_CACHE=1)
	if(HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_FALLBACK_MATERIAL_MAPS)
		set(HPL2_RUNTIME_CG_TITLE_ID AMGC00007)
		set(HPL2_RUNTIME_CG_APP_NAME
			"Amnesia GXM Forward Fallback-Map Proof")
	elseif(HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_LINEAR_FILTER)
		set(HPL2_RUNTIME_CG_TITLE_ID AMGC00006)
		set(HPL2_RUNTIME_CG_APP_NAME
			"Amnesia GXM Forward Linear-Filter Proof")
	elseif(HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_HIGH_VERTEX_INDEX)
		set(HPL2_RUNTIME_CG_TITLE_ID AMGC00005)
		set(HPL2_RUNTIME_CG_APP_NAME
			"Amnesia GXM Forward High-Index Proof")
	elseif(HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF_REPEAT_UV)
		set(HPL2_RUNTIME_CG_TITLE_ID AMGC00004)
		set(HPL2_RUNTIME_CG_APP_NAME
			"Amnesia GXM Forward Repeat-UV Proof")
	elseif(HPL2_RUNTIME_CG_FORWARD_TEXTURE_PROOF)
		set(HPL2_RUNTIME_CG_TITLE_ID AMGC00003)
		set(HPL2_RUNTIME_CG_APP_NAME "Amnesia GXM Forward Texture Proof")
	else()
		set(HPL2_RUNTIME_CG_TITLE_ID AMGC00002)
		set(HPL2_RUNTIME_CG_APP_NAME "Amnesia GXM Cache")
	endif()
else()
	set(HPL2_RUNTIME_CG_TITLE_ID AMGC00001)
	set(HPL2_RUNTIME_CG_APP_NAME "Amnesia GXM Runtime Cg")
endif()
target_include_directories(VitaGxmRuntimeCgDraw PRIVATE
	"${HPL2_CORE_ROOT}/include")
target_compile_options(VitaGxmRuntimeCgDraw PRIVATE
	-O3 -ffast-math -fno-strict-aliasing
	-ffunction-sections -fdata-sections
	-mtune=cortex-a9 -mfpu=neon
	-Wall -Wextra -Werror -Wno-unknown-pragmas)

# These support translation units predate warning-clean standalone targets.
# Keep narrowly identified historical diagnostics local to their source while
# retaining -Wall/-Wextra/-Werror for every harness and renderer translation
# unit.
set_source_files_properties(
	"${HPL2_CORE_ROOT}/sources/graphics/Bitmap.cpp" PROPERTIES
	COMPILE_OPTIONS "-Wno-unused-variable;-Wno-unused-parameter;-Wno-switch")
set_source_files_properties(
	"${HPL2_CORE_ROOT}/sources/graphics/GraphicsTypes.cpp" PROPERTIES
	COMPILE_OPTIONS "-Wno-reorder;-Wno-unused-parameter;-Wno-switch")
set_source_files_properties(
	"${HPL2_CORE_ROOT}/sources/math/BoundingVolume.cpp" PROPERTIES
	COMPILE_OPTIONS "-Wno-unused-but-set-variable;-Wno-unused-variable")
set_source_files_properties(
	"${HPL2_CORE_ROOT}/sources/math/Math.cpp" PROPERTIES
	COMPILE_OPTIONS
	"-Wno-unused-parameter;-Wno-switch;-Wno-tautological-compare;-Wno-unused-but-set-variable;-Wno-unused-function;-Wno-maybe-uninitialized")
set_source_files_properties(
	"${HPL2_CORE_ROOT}/sources/system/SerializeClass.cpp" PROPERTIES
	COMPILE_OPTIONS
	"-Wno-unused-parameter;-Wno-unused-variable;-Wno-delete-non-virtual-dtor")
set_source_files_properties(
	"${HPL2_CORE_ROOT}/sources/impl/LowLevelGraphicsVitaGxm.cpp" PROPERTIES
	COMPILE_OPTIONS "-Wno-reorder")
set_source_files_properties(
	"${HPL2_CORE_ROOT}/sources/impl/DepthStencilBufferVitaGxm.cpp"
	"${HPL2_CORE_ROOT}/sources/impl/FrameBufferVitaGxm.cpp" PROPERTIES
	COMPILE_OPTIONS "-Wno-reorder")

set_target_properties(VitaGxmRuntimeCgDraw PROPERTIES
	CXX_STANDARD 11
	CXX_STANDARD_REQUIRED YES
	CXX_EXTENSIONS YES)
target_link_options(VitaGxmRuntimeCgDraw PRIVATE
	-Wl,--gc-sections)
target_link_libraries(VitaGxmRuntimeCgDraw PRIVATE
	hpl2_runtime_cg_vitashark
	SceShaccCg_stub
	SceKernelDmacMgr_stub
	SceGxm_stub
	SceDisplay_stub
	SceProcessmgr_stub
	SceSysmodule_stub
	SceAppMgr_stub
	SceAppUtil_stub
	SceCommonDialog_stub
	SceIofilemgr_stub
	m)

vita_create_self(vita-gxm-runtime-cg-draw-eboot.bin
	VitaGxmRuntimeCgDraw UNSAFE)
vita_create_vpk(Amnesia-Vita-GXM-Runtime-Cg-Draw.vpk
	${HPL2_RUNTIME_CG_TITLE_ID}
	vita-gxm-runtime-cg-draw-eboot.bin
	VERSION 00.01
	NAME "${HPL2_RUNTIME_CG_APP_NAME}"
	FILE "${HPL2_VITA_PLATFORM_ROOT}/sce_sys/icon0.png" sce_sys/icon0.png
	FILE "${CMAKE_CURRENT_LIST_DIR}/SOURCE.txt" SOURCE.txt
	FILE "${HPL2_REPOSITORY_ROOT}/LICENSE" licenses/GPL-3.0.txt
	FILE "${hpl2_runtime_cg_vitashark_source_SOURCE_DIR}/LICENSE"
		licenses/vitaShaRK-LGPL-3.0.txt
	FILE "${HPL2_VITA_PLATFORM_ROOT}/licenses/GCC-15.2.0-Runtime-Library-Exception.txt"
		licenses/GCC-15.2.0-Runtime-Library-Exception.txt
	FILE "${HPL2_VITA_PLATFORM_ROOT}/licenses/newlib-COPYING.NEWLIB.txt"
		licenses/newlib-COPYING.NEWLIB.txt
	FILE "${HPL2_VITA_PLATFORM_ROOT}/licenses/PSPSDK-BSD-3-Clause.txt"
		licenses/PSPSDK-BSD-3-Clause.txt
	FILE "${HPL2_VITA_PLATFORM_ROOT}/licenses/VitaSDK-vita-headers-MIT.txt"
		licenses/VitaSDK-vita-headers-MIT.txt
	FILE "${HPL2_VITA_PLATFORM_ROOT}/licenses/RetroArch-Vita-Shaders-MIT.txt"
		licenses/RetroArch-Vita-Shaders-MIT.txt
	FILE "${VITASDK}/arm-vita-eabi/share/licenses/SDL2/LICENSE.txt"
		licenses/SDL2-zlib.txt)
