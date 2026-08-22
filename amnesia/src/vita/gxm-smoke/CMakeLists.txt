cmake_minimum_required(VERSION 3.16)
project(AmnesiaVitaGxmSmoke LANGUAGES C CXX)

if(NOT VITA)
	message(FATAL_ERROR "This entry point requires the VitaSDK toolchain")
endif()

include("${VITASDK}/share/vita.cmake")

set(HPL2_VITA_GXM_SMOKE_FRAME_LIMIT "0" CACHE STRING
	"Automatically exit after this many frames; zero waits for START")
if(NOT HPL2_VITA_GXM_SMOKE_FRAME_LIMIT MATCHES "^[0-9]+$")
	message(FATAL_ERROR "HPL2_VITA_GXM_SMOKE_FRAME_LIMIT must be an integer")
endif()
set(HPL2_VITA_GXM_SMOKE_TEARDOWN_LEVEL "3" CACHE STRING
	"Teardown diagnostic: 0=exit, 1=wait, 2=destroy resources, 3=shutdown")
if(NOT HPL2_VITA_GXM_SMOKE_TEARDOWN_LEVEL MATCHES "^[0-3]$")
	message(FATAL_ERROR
		"HPL2_VITA_GXM_SMOKE_TEARDOWN_LEVEL must be between 0 and 3")
endif()
option(HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF
	"Display deterministic, pixel-identical RGBA8 and BC1 texture pairs" OFF)
set(HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_SCALE "1" CACHE STRING
	"Texture-format proof source-size scale: 1=256/256x512, 2=512/512x1024")
if(NOT HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_SCALE MATCHES "^[12]$")
	message(FATAL_ERROR
		"HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_SCALE must be 1 or 2")
endif()
set(HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_FILLER_PAIRS "0" CACHE STRING
	"Allocate/draw this many hidden 256x256 RGBA8/BC1 pairs before the proof")
if(NOT HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_FILLER_PAIRS MATCHES
	"^(0|[1-9]|[1-5][0-9]|6[0-4])$")
	message(FATAL_ERROR
		"HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_FILLER_PAIRS must be 0..64")
endif()

get_filename_component(HPL2_REPOSITORY_ROOT
	"${CMAKE_CURRENT_LIST_DIR}/../../../.." ABSOLUTE)
set(HPL2_CORE_ROOT "${HPL2_REPOSITORY_ROOT}/HPL2/core")
set(HPL2_VITA_PLATFORM_ROOT
	"${HPL2_REPOSITORY_ROOT}/amnesia/src/game/platform/vita")

set(HPL2_VITA_GXM_SMOKE_SOURCES
	"${HPL2_CORE_ROOT}/tests/VitaGxmSmoke.cpp"
	"${HPL2_CORE_ROOT}/sources/impl/VitaGxmContext.cpp")
if(NOT HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF)
	list(APPEND HPL2_VITA_GXM_SMOKE_SOURCES
		"${HPL2_CORE_ROOT}/sources/graphics/Color.cpp"
		"${HPL2_CORE_ROOT}/sources/impl/LowLevelGraphicsVitaGxm.cpp")
endif()
add_executable(VitaGxmSmoke ${HPL2_VITA_GXM_SMOKE_SOURCES})
target_compile_definitions(VitaGxmSmoke PRIVATE
	HPL2_VITA=1
	HPL2_VITA_GXM_MINIMAL_TEST_RUNTIME=1
	HPL2_VITA_GXM_SMOKE_FRAME_LIMIT=${HPL2_VITA_GXM_SMOKE_FRAME_LIMIT}
	HPL2_VITA_GXM_SMOKE_TEARDOWN_LEVEL=${HPL2_VITA_GXM_SMOKE_TEARDOWN_LEVEL}
	HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF=$<BOOL:${HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF}>
	HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_SCALE=${HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_SCALE}
	HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_FILLER_PAIRS=${HPL2_VITA_GXM_SMOKE_TEXTURE_FORMAT_PROOF_FILLER_PAIRS})
target_include_directories(VitaGxmSmoke PRIVATE "${HPL2_CORE_ROOT}/include")
target_compile_options(VitaGxmSmoke PRIVATE
	-O3 -ffast-math -mtune=cortex-a9 -mfpu=neon)
set_target_properties(VitaGxmSmoke PROPERTIES
	CXX_STANDARD 11
	CXX_STANDARD_REQUIRED YES
	CXX_EXTENSIONS YES)
target_link_libraries(VitaGxmSmoke PRIVATE
	SceGxm_stub
	SceDisplay_stub
	SceCtrl_stub
	SceProcessmgr_stub
	m)

vita_create_self(vita-gxm-smoke-eboot.bin VitaGxmSmoke UNSAFE)
vita_create_vpk(Amnesia-Vita-GXM-Smoke.vpk AMGX00001
	vita-gxm-smoke-eboot.bin
	VERSION 00.01
	NAME "Amnesia GXM Bring-up"
	FILE "${HPL2_VITA_PLATFORM_ROOT}/sce_sys/icon0.png" sce_sys/icon0.png
	FILE "${CMAKE_CURRENT_LIST_DIR}/SOURCE.txt" SOURCE.txt
	FILE "${HPL2_REPOSITORY_ROOT}/docs/VITA.md" docs/VITA.md
	FILE "${HPL2_REPOSITORY_ROOT}/LICENSE" licenses/GPL-3.0.txt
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
