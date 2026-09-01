cmake_minimum_required(VERSION 3.16)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
	if(DEFINED ENV{VITASDK})
		set(CMAKE_TOOLCHAIN_FILE
			"$ENV{VITASDK}/share/vita.toolchain.cmake"
			CACHE PATH "VitaSDK toolchain file")
	else()
		message(FATAL_ERROR "Set VITASDK to an installed VitaSDK root")
	endif()
endif()

project(AmnesiaVitaDevUpdater LANGUAGES C CXX)
include("${VITASDK}/share/vita.cmake" REQUIRED)

set(VITA_APP_NAME "Amnesia Vita Dev Updater")
set(VITA_TITLEID "AMNEDV001")
set(VITA_VERSION "01.05")

# VitaSDK ships this framebuffer console as sample/support source rather than
# as a library. Keeping it outside this directory avoids maintaining a fork of
# the SDK implementation and its bitmap font.
set(VITASDK_DEBUG_SCREEN_DIR
	"${VITASDK}/share/gcc-arm-vita-eabi/samples/common")
if(NOT EXISTS "${VITASDK_DEBUG_SCREEN_DIR}/debugScreen.c")
	message(FATAL_ERROR "The VitaSDK debug-screen support source is missing")
endif()

add_executable(AmnesiaVitaDevUpdater
	main.cpp
	"${VITASDK_DEBUG_SCREEN_DIR}/debugScreen.c")
target_include_directories(AmnesiaVitaDevUpdater PRIVATE
	"${VITASDK_DEBUG_SCREEN_DIR}")
target_compile_features(AmnesiaVitaDevUpdater PRIVATE cxx_std_11)
target_compile_options(AmnesiaVitaDevUpdater PRIVATE
	$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wpedantic;-fno-rtti>)

target_link_libraries(AmnesiaVitaDevUpdater PRIVATE
	SceAppMgr_stub
	SceCtrl_stub
	SceDisplay_stub
	SceIofilemgr_stub
	SceProcessmgr_stub
	ScePromoterUtil_stub
	SceSysmodule_stub)

# PromoterUtil and the internal PAF sysmodule are private/system APIs. This is
# intentionally a developer-only helper and must never be folded into a public
# release package silently.
vita_create_self(eboot.bin AmnesiaVitaDevUpdater UNSAFE)
vita_create_vpk(Amnesia-Vita-Dev-Updater.vpk ${VITA_TITLEID} eboot.bin
	VERSION ${VITA_VERSION}
	NAME ${VITA_APP_NAME})
