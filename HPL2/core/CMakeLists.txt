cmake_minimum_required(VERSION 3.16)
project(HPL2)

#set(TARGET HPL2 PROPERTY CXX_STANDARD 98)

# HPL2 is not compliant with strict ISO C++ mode.  GCC (including MinGW-w64)
# needs -fpermissive; MSVC has no equivalent flag with that spelling.
if(NOT MSVC)
    add_compile_options(-fpermissive)
endif()
set(CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(BoilerPlate)

set(HPL2_VERSION_MAJOR 2)
set(HPL2_VERSION_MINOR 0)
if(WIN32 OR ANDROID OR VITA)
    # BoilerPlate already carries the complete Windows/Android ABI suffix.
    set(BIN_LIBROOT "${PLATFORM_PREFIX}")
else()
    set(BIN_LIBROOT "${PLATFORM_PREFIX}64")
endif()

set(DEP_LIB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../dependencies/lib/${BIN_LIBROOT}")
set(DEP_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../dependencies/include")
find_path(PREBUILT_PLATFORM_ROOT .
    PATHS "${DEP_LIB_DIR}"
    NO_DEFAULT_PATH
)
set(DEP_LIB_DIR ${DEP_LIB_DIR} PARENT_SCOPE)
set(DEP_INCLUDE_DIR ${DEP_INCLUDE_DIR} PARENT_SCOPE)
mark_as_advanced(
    PREBUILT_PLATFORM_ROOT
)

include(UtilityFunctions)

IF(ANDROID)
    # The game entry point is an SDLActivity-loaded shared object, so every
    # static dependency linked into it must be position independent.
    SET(CMAKE_POSITION_INDEPENDENT_CODE ON)
ENDIF()

OPTION(HPL2_USE_SYSTEM_LIBRARIES
    "Use target-system libraries instead of bundled desktop binaries"
    OFF)

IF(APPLE)
    SET(PRIVATE_LIB_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../dependencies CACHE PATH "")
    if(IS_APPLE_64)
        SET(PRIVATE_LIB_SUFFIX "lib/macosx64")
    else()
        SET(PRIVATE_LIB_SUFFIX "lib/macosx")
    endif()
ELSEIF(LINUX AND NOT HPL2_USE_SYSTEM_LIBRARIES)
    SET(PRIVATE_LIB_SUFFIX "lib/linux64")
    SET(PRIVATE_LIB_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../dependencies CACHE PATH "")
ENDIF()

if(PRIVATE_LIB_DIR AND PRIVATE_LIB_SUFFIX)
    add_link_options(-L${PRIVATE_LIB_DIR}/${PRIVATE_LIB_SUFFIX})
endif()

OPTION(USE_SDL2 "Use SDL2 instead of SDL1.2" ON)
OPTION(HPL2_BUILD_TOOLS "Configure the HPL2 editor and viewer targets" ON)
OPTION(HPL2_ENABLE_UPDATE_TIMING
    "Keep the detailed per-update timing instrumentation in optimized builds"
    OFF)
OPTION(HPL2_ENABLE_PARALLEL_SKINNING
    "Use persistent worker threads for CPU software skinning"
    ON)
OPTION(HPL2_VITA_DEBUG_DIAGNOSTICS
    "Enable Vita debug log capture and diagnostic input shortcuts"
    OFF)
OPTION(HPL2_VITA_FORWARD_SCENE_CDRAM_EXPERIMENT
    "Allocate only the Vita forward scene color/depth targets in dedicated CDRAM"
    OFF)
OPTION(HPL2_VITA_FORWARD_SCENE_COLOR_CDRAM_EXPERIMENT
    "Allocate only the Vita forward scene-color target in dedicated CDRAM"
    OFF)
OPTION(HPL2_VITA_FORWARD_SCENE_DEPTH_CDRAM_EXPERIMENT
    "Allocate only the Vita forward scene-depth target in dedicated CDRAM"
    OFF)
IF((HPL2_VITA_FORWARD_SCENE_CDRAM_EXPERIMENT OR
    HPL2_VITA_FORWARD_SCENE_COLOR_CDRAM_EXPERIMENT OR
    HPL2_VITA_FORWARD_SCENE_DEPTH_CDRAM_EXPERIMENT) AND
   NOT HPL2_VITA_DEBUG_DIAGNOSTICS)
    MESSAGE(FATAL_ERROR
        "Vita forward scene CDRAM experiments are restricted to diagnostics builds")
ENDIF()
IF(HPL2_VITA_FORWARD_SCENE_CDRAM_EXPERIMENT AND
   (HPL2_VITA_FORWARD_SCENE_COLOR_CDRAM_EXPERIMENT OR
    HPL2_VITA_FORWARD_SCENE_DEPTH_CDRAM_EXPERIMENT))
    MESSAGE(FATAL_ERROR
        "The combined Vita scene CDRAM experiment cannot be mixed with a selective experiment")
ENDIF()
IF(HPL2_VITA_FORWARD_SCENE_COLOR_CDRAM_EXPERIMENT AND
   HPL2_VITA_FORWARD_SCENE_DEPTH_CDRAM_EXPERIMENT)
    MESSAGE(FATAL_ERROR
        "The selective Vita scene CDRAM experiments are mutually exclusive; "
        "use HPL2_VITA_FORWARD_SCENE_CDRAM_EXPERIMENT to select both scene targets")
ENDIF()
OPTION(HPL2_VITA_RUNTIME_SHADER_COMPILER
    "Build the optional Vita runtime Cg compiler recovery path"
    OFF)
IF(VITA)
    SET(_HPL2_VITA_FORWARD_SCENE_WIDTH_DEFINED OFF)
    SET(_HPL2_VITA_FORWARD_SCENE_HEIGHT_DEFINED OFF)
    IF(DEFINED HPL2_VITA_FORWARD_SCENE_WIDTH)
        SET(_HPL2_VITA_FORWARD_SCENE_WIDTH_DEFINED ON)
    ENDIF()
    IF(DEFINED HPL2_VITA_FORWARD_SCENE_HEIGHT)
        SET(_HPL2_VITA_FORWARD_SCENE_HEIGHT_DEFINED ON)
    ENDIF()
    IF(NOT _HPL2_VITA_FORWARD_SCENE_WIDTH_DEFINED STREQUAL
           _HPL2_VITA_FORWARD_SCENE_HEIGHT_DEFINED)
        MESSAGE(FATAL_ERROR
            "HPL2_VITA_FORWARD_SCENE_WIDTH and HPL2_VITA_FORWARD_SCENE_HEIGHT must be set together")
    ENDIF()

    IF(_HPL2_VITA_FORWARD_SCENE_WIDTH_DEFINED)
        SET(_HPL2_VITA_FORWARD_SCENE_WIDTH
            "${HPL2_VITA_FORWARD_SCENE_WIDTH}")
        SET(_HPL2_VITA_FORWARD_SCENE_HEIGHT
            "${HPL2_VITA_FORWARD_SCENE_HEIGHT}")
    ELSE()
        SET(_HPL2_VITA_FORWARD_SCENE_WIDTH 480)
        SET(_HPL2_VITA_FORWARD_SCENE_HEIGHT 272)
    ENDIF()

    IF(NOT _HPL2_VITA_FORWARD_SCENE_WIDTH MATCHES "^[1-9][0-9]*$")
        MESSAGE(FATAL_ERROR
            "HPL2_VITA_FORWARD_SCENE_WIDTH must be a positive decimal integer")
    ENDIF()
    IF(NOT _HPL2_VITA_FORWARD_SCENE_HEIGHT MATCHES "^[1-9][0-9]*$")
        MESSAGE(FATAL_ERROR
            "HPL2_VITA_FORWARD_SCENE_HEIGHT must be a positive decimal integer")
    ENDIF()
    IF(_HPL2_VITA_FORWARD_SCENE_WIDTH GREATER 960 OR
       _HPL2_VITA_FORWARD_SCENE_HEIGHT GREATER 544)
        MESSAGE(FATAL_ERROR
            "The Vita forward scene extent must not exceed the 960x544 display")
    ENDIF()
    MATH(EXPR _HPL2_VITA_FORWARD_SCENE_ASPECT_ERROR
        "${_HPL2_VITA_FORWARD_SCENE_WIDTH} * 17 - ${_HPL2_VITA_FORWARD_SCENE_HEIGHT} * 30")
    IF(_HPL2_VITA_FORWARD_SCENE_ASPECT_ERROR LESS 0)
        MATH(EXPR _HPL2_VITA_FORWARD_SCENE_ASPECT_ERROR
            "-${_HPL2_VITA_FORWARD_SCENE_ASPECT_ERROR}")
    ENDIF()
    IF(_HPL2_VITA_FORWARD_SCENE_ASPECT_ERROR GREATER 15)
        MESSAGE(FATAL_ERROR
            "The Vita forward scene extent must preserve the 30:17 display aspect within half a pixel")
    ENDIF()

    SET(HPL2_VITA_FORWARD_SCENE_WIDTH
        "${_HPL2_VITA_FORWARD_SCENE_WIDTH}" CACHE STRING
        "Fixed Vita internal 3D scene width" FORCE)
    SET(HPL2_VITA_FORWARD_SCENE_HEIGHT
        "${_HPL2_VITA_FORWARD_SCENE_HEIGHT}" CACHE STRING
        "Fixed Vita internal 3D scene height" FORCE)
    UNSET(_HPL2_VITA_FORWARD_SCENE_WIDTH)
    UNSET(_HPL2_VITA_FORWARD_SCENE_HEIGHT)
    UNSET(_HPL2_VITA_FORWARD_SCENE_WIDTH_DEFINED)
    UNSET(_HPL2_VITA_FORWARD_SCENE_HEIGHT_DEFINED)
    UNSET(_HPL2_VITA_FORWARD_SCENE_ASPECT_ERROR)
ENDIF()
SET(HPL2_VITA_FORWARD_SPOT_SHADOWS_DEFAULT OFF)
OPTION(HPL2_VITA_FORWARD_SPOT_SHADOWS
    "Enable the bounded single-spotlight shadow path in the Vita forward renderer"
    ${HPL2_VITA_FORWARD_SPOT_SHADOWS_DEFAULT})
SET(HPL2_VITA_FORWARD_SPOT_SHADOWS_ENABLED OFF)
IF(VITA AND HPL2_VITA_FORWARD_SPOT_SHADOWS)
    SET(HPL2_VITA_FORWARD_SPOT_SHADOWS_ENABLED ON)
ENDIF()
SET(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS_DEFAULT OFF)
OPTION(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS
    "Enable authored solid-material cubemap reflections in the Vita forward renderer"
    ${HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS_DEFAULT})
SET(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS_ENABLED OFF)
IF(VITA AND HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
    SET(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS_ENABLED ON)
ENDIF()
if(WIN32 OR ANDROID OR VITA)
    set(HPL2_BUILD_LEGACY_DEPENDENCIES_DEFAULT ON)
else()
    set(HPL2_BUILD_LEGACY_DEPENDENCIES_DEFAULT OFF)
endif()
OPTION(HPL2_BUILD_LEGACY_DEPENDENCIES
    "Build pinned Newton and AngelScript sources for the target architecture"
    ${HPL2_BUILD_LEGACY_DEPENDENCIES_DEFAULT})
set(HPL2_LEGACY_DEPENDENCIES_URL
    "https://github.com/OSS-Cosmic/AmnesiaTheDarkDescent/archive/bf41f7e0ad10ae9b6273edd57a65cc0a4bf04d3f.tar.gz"
    CACHE STRING "Pinned source archive containing legacy Newton and AngelScript")
set(HPL2_LEGACY_DEPENDENCIES_SHA256
    "4ff6b57ddd81cad5223f32a378ae898b714ebf64e32023c3dca22de523eb7c3e"
    CACHE STRING "SHA-256 for HPL2_LEGACY_DEPENDENCIES_URL")
set(HPL2_MODERN_ANGELSCRIPT_URL
    "https://github.com/codecat/angelscript-mirror/archive/5ac1ca8f6168bd18967c49e1036a76ecf200addc.tar.gz"
    CACHE STRING "Pinned modern AngelScript source archive")
set(HPL2_MODERN_ANGELSCRIPT_SHA256
    "b859e8de728d9a6a6968ece7f9b57ec26446841925f9df6ab001ac1259927468"
    CACHE STRING "SHA-256 for HPL2_MODERN_ANGELSCRIPT_URL")

SET(HPL2_TARGET_AARCH64 OFF)
IF(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$" OR
   (ANDROID AND ANDROID_ABI STREQUAL "arm64-v8a"))
    SET(HPL2_TARGET_AARCH64 ON)
ENDIF()
SET(HPL2_USE_MODERN_ANGELSCRIPT_DEFAULT ${HPL2_TARGET_AARCH64})
IF(ANDROID)
    SET(HPL2_USE_MODERN_ANGELSCRIPT_DEFAULT ON)
ELSEIF(VITA)
    SET(HPL2_USE_MODERN_ANGELSCRIPT_DEFAULT ON)
ENDIF()
OPTION(HPL2_USE_MODERN_ANGELSCRIPT
    "Use the pinned modern AngelScript runtime and compatibility addons"
    ${HPL2_USE_MODERN_ANGELSCRIPT_DEFAULT})

IF(LINUX OR WIN32 OR ANDROID)
    OPTION(HPL2_ENABLE_VULKAN "Build the native Vulkan graphics backend" ON)
ELSE()
    SET(HPL2_ENABLE_VULKAN OFF)
ENDIF()

IF(LINUX OR WIN32 OR ANDROID OR VITA)
    OPTION(HPL2_USE_SYSTEM_SDL2 "Use the system SDL2 instead of the bundled Linux SDL2" ON)
ELSE()
    SET(HPL2_USE_SYSTEM_SDL2 OFF)
ENDIF()

IF(HPL2_USE_SYSTEM_SDL2 AND NOT USE_SDL2)
    MESSAGE(FATAL_ERROR "HPL2_USE_SYSTEM_SDL2 requires USE_SDL2")
ENDIF()

IF(HPL2_ENABLE_VULKAN AND (NOT USE_SDL2 OR NOT HPL2_USE_SYSTEM_SDL2))
    MESSAGE(FATAL_ERROR "HPL2_ENABLE_VULKAN requires USE_SDL2=ON and HPL2_USE_SYSTEM_SDL2=ON (the bundled SDL predates Vulkan/Wayland support)")
ENDIF()

IF(VITA AND USE_SDL2 AND HPL2_USE_SYSTEM_SDL2)
    FIND_PACKAGE(SDL2 2.0 CONFIG REQUIRED)
    SET(HPL2_SDL2_LINK_TARGET SDL2::SDL2)
    SET(HPL2_SDL2_INCLUDE_DIRS ${SDL2_INCLUDE_DIRS})
    MESSAGE(STATUS "HPL2 SDL2: using VitaSDK SDL2 (${HPL2_SDL2_LINK_TARGET})")
ELSEIF(ANDROID AND USE_SDL2 AND HPL2_USE_SYSTEM_SDL2)
    # SDL owns the Android Activity/JNI lifecycle. The Android application may
    # add SDL as a subdirectory or provide an installed SDL2 CMake package.
    IF(TARGET SDL2::SDL2)
        SET(HPL2_SDL2_LINK_TARGET SDL2::SDL2)
        GET_TARGET_PROPERTY(HPL2_SDL2_INCLUDE_DIRS SDL2::SDL2
            INTERFACE_INCLUDE_DIRECTORIES)
    ELSEIF(TARGET SDL2)
        SET(HPL2_SDL2_LINK_TARGET SDL2)
        GET_TARGET_PROPERTY(HPL2_SDL2_INCLUDE_DIRS SDL2
            INTERFACE_INCLUDE_DIRECTORIES)
    ELSE()
        FIND_PACKAGE(SDL2 2.0.16 CONFIG REQUIRED)
        SET(HPL2_SDL2_LINK_TARGET SDL2::SDL2)
        SET(HPL2_SDL2_INCLUDE_DIRS ${SDL2_INCLUDE_DIRS})
    ENDIF()
    MESSAGE(STATUS "HPL2 SDL2: using Android SDL2 target (${HPL2_SDL2_LINK_TARGET})")
ELSEIF((LINUX OR WIN32) AND USE_SDL2 AND HPL2_USE_SYSTEM_SDL2)
    # The bundled SDL 2.0.4 only contains the X11 video backend. Prefer a
    # current distribution SDL for native Wayland support, while keeping the
    # old library available through HPL2_USE_SYSTEM_SDL2=OFF.
    FIND_PACKAGE(SDL2 2.0.16 CONFIG QUIET)
    IF(TARGET SDL2::SDL2)
        SET(HPL2_SDL2_LINK_TARGET SDL2::SDL2)
        SET(HPL2_SDL2_INCLUDE_DIRS ${SDL2_INCLUDE_DIRS})
    ELSE()
        FIND_PACKAGE(PkgConfig REQUIRED)
        PKG_CHECK_MODULES(HPL2_SDL2_PC REQUIRED sdl2>=2.0.16)
        FIND_LIBRARY(HPL2_SDL2_LIBRARY
            NAMES SDL2 SDL2-2.0
            PATHS ${HPL2_SDL2_PC_LIBRARY_DIRS}
            NO_DEFAULT_PATH
        )
        IF(NOT HPL2_SDL2_LIBRARY)
            MESSAGE(FATAL_ERROR "pkg-config found SDL2, but its shared library was not found")
        ENDIF()
        SET(HPL2_SDL2_LINK_TARGET ${HPL2_SDL2_LIBRARY})
        SET(HPL2_SDL2_INCLUDE_DIRS ${HPL2_SDL2_PC_INCLUDE_DIRS})
    ENDIF()
    MESSAGE(STATUS "HPL2 SDL2: using system SDL2 (${HPL2_SDL2_LINK_TARGET})")
ELSEIF(USE_SDL2)
    SET(HPL2_SDL2_INCLUDE_DIRS ${DEP_INCLUDE_DIR}/SDL2)
    MESSAGE(STATUS "HPL2 SDL2: using bundled SDL2")
ENDIF()

# OALWrapper normally resolves SDL from the bundled dependency directory. Its
# public build variables predate imported CMake targets, so seed those names
# here to make the system-SDL choice apply consistently to the wrapper too.
IF((LINUX OR WIN32 OR ANDROID OR VITA) AND USE_SDL2 AND HPL2_USE_SYSTEM_SDL2)
    SET(SDL_LIBRARY ${HPL2_SDL2_LINK_TARGET})
    SET(SDL_INCLUDE_DIR ${HPL2_SDL2_INCLUDE_DIRS})
ENDIF()
include(cmake/PatchOALWrapper.cmake)
hpl2_patch_oalwrapper("${CMAKE_CURRENT_LIST_DIR}/../dependencies/OALWrapper")
add_subdirectory(../dependencies/OALWrapper OALWrapper)
IF(VITA)
	# OALWrapper is configured before the HPL2 target and therefore does not
	# inherit HPL2_DEFINES. Its Vita-safe filesystem conversion must be active
	# even during static logger initialization before hplMain.
	TARGET_COMPILE_DEFINITIONS(OALWrapper PRIVATE HPL2_VITA=1)
ENDIF()

SET(HPL2_DEFINES
    PUBLIC $<$<BOOL:${USE_SDL2}>:USE_SDL2>
    PUBLIC $<$<BOOL:${HPL2_USE_SYSTEM_SDL2}>:HPL2_USE_SYSTEM_SDL2>
    PUBLIC $<$<BOOL:${HPL2_ENABLE_VULKAN}>:HPL2_ENABLE_VULKAN>
    PUBLIC $<$<BOOL:${HPL2_ENABLE_UPDATE_TIMING}>:HPL2_ENABLE_UPDATE_TIMING>
    PUBLIC $<$<BOOL:${VITA}>:HPL2_VITA=1>
    PUBLIC $<$<BOOL:${HPL2_VITA_DEBUG_DIAGNOSTICS}>:HPL2_VITA_DEBUG_DIAGNOSTICS=1>
    PUBLIC $<$<BOOL:${HPL2_VITA_FORWARD_SCENE_CDRAM_EXPERIMENT}>:HPL2_VITA_FORWARD_SCENE_CDRAM_EXPERIMENT=1>
    PUBLIC $<$<BOOL:${HPL2_VITA_FORWARD_SCENE_COLOR_CDRAM_EXPERIMENT}>:HPL2_VITA_FORWARD_SCENE_COLOR_CDRAM_EXPERIMENT=1>
    PUBLIC $<$<BOOL:${HPL2_VITA_FORWARD_SCENE_DEPTH_CDRAM_EXPERIMENT}>:HPL2_VITA_FORWARD_SCENE_DEPTH_CDRAM_EXPERIMENT=1>
    PUBLIC $<$<BOOL:${HPL2_VITA_RUNTIME_SHADER_COMPILER}>:HPL2_VITA_RUNTIME_SHADER_COMPILER=1>
    PUBLIC $<$<BOOL:${HPL2_VITA_FORWARD_SPOT_SHADOWS_ENABLED}>:HPL2_VITA_FORWARD_SPOT_SHADOWS=1>
    PUBLIC $<$<BOOL:${HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS_ENABLED}>:HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS=1>
    PUBLIC $<$<BOOL:${ANDROID}>:HPL2_VULKAN_ONLY>
    PRIVATE $<$<BOOL:${HPL2_ENABLE_PARALLEL_SKINNING}>:HPL2_ENABLE_PARALLEL_SKINNING>
)

add_definitions(
    -DUSE_OALWRAPPER
)

set(HPL2_INCLUDES
    PUBLIC include
    #Important that this is before dependencies so the correct OpenAL headers are used
    PRIVATE ${OALWRAPPER_INCLUDE_DIR}
    PUBLIC ${HPL2_SDL2_INCLUDE_DIRS}
    PUBLIC ../dependencies/include
)
IF(LINUX)
    add_library(binreloc STATIC ../dependencies/sources/binreloc/binreloc.c)
    set_target_properties(binreloc PROPERTIES COMPILE_DEFINITIONS "ENABLE_BINRELOC")

    list(APPEND HPL2_INCLUDES
        ../dependencies/sources/binreloc/
    )
ENDIF()


# common shared source
file(GLOB common_sources RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}
    sources/ai/*
    sources/engine/*
    sources/generate/*
    sources/graphics/*
    sources/gui/*
    sources/haptic/*
    sources/input/*
    sources/math/*
    sources/physics/*
    sources/resources/*
    sources/scene/*
    sources/sound/*
    sources/system/*

    include/ai/*
    include/engine/*
    include/generate/*
    include/graphics/*
    include/gui/*
    include/haptic/*
    include/input/*
    include/math/*
    include/physics/*
    include/resources/*
    include/scene/*
    include/sound/*
    include/system/*
    include/*.*
)
list(APPEND common_sources include/BuildID_HPL2_0.h)
list(REMOVE_DUPLICATES common_sources)

#setup various IMPL sources
file(GLOB impl_sources RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}
    include/impl/tinyXML/*
    include/impl/*.*

    # tinyXML
    sources/impl/tinyXml/*
    sources/impl/XmlDocumentTiny.cpp
    sources/impl/TinyXmlFileLoader.cpp
    # scripting
    sources/impl/SqScript.cpp
    sources/impl/scriptarray.cpp
    sources/impl/scripthelper.cpp
    sources/impl/scriptstring.cpp
    sources/impl/scriptstring_utils.cpp
    # Image loading
    sources/impl/BitmapLoader*
    # theora video
    sources/impl/VideoStreamTheora.cpp
    # Newton
    sources/impl/*Newton.cpp
    # GL
    sources/impl/FrameBufferGL.cpp
    sources/impl/GLSL*
    sources/impl/OcclusionQueryOGL.cpp
    sources/impl/VertexBufferOGL_Array.cpp
    sources/impl/VertexBufferOGL_VBO.cpp
    sources/impl/VertexBufferOpenGL.cpp
    # SDL
    sources/impl/GamepadSDL.cpp
    sources/impl/GamepadSDL2.cpp
    sources/impl/KeyboardSDL.cpp
    sources/impl/MouseSDL.cpp
    sources/impl/MutexSDL.cpp
    sources/impl/ThreadSDL.cpp
    sources/impl/TimerSDL.cpp
    sources/impl/LowLevelGraphicsSDL.cpp
    sources/impl/LowLevelInputSDL.cpp
    sources/impl/LowLevelResourcesSDL.cpp
    sources/impl/LowLevelSystemSDL.cpp
    sources/impl/SDLEngineSetup.cpp
    sources/impl/SDLFontData.cpp
    sources/impl/SDLTexture.cpp
    # OpenAL
    sources/impl/LowLevelSoundOpenAL.cpp
    sources/impl/OpenAL*
    # mesh loader
    sources/impl/MeshLoaderCollada.cpp
    sources/impl/MeshLoaderColladaHelpers.cpp
    sources/impl/MeshLoaderColladaLoader.cpp
    sources/impl/MeshLoaderMSH.cpp
    sources/impl/MeshLoaderFBX.cpp
)

IF(ANDROID)
    # Android has no desktop OpenGL/GLU/GLEW ABI. The mobile build is Vulkan
    # only, while retaining the common SDL input, audio and resource layers.
    LIST(REMOVE_ITEM impl_sources
        sources/impl/FrameBufferGL.cpp
        sources/impl/GLSLFragmentProgram.cpp
        sources/impl/GLSLProgram.cpp
        sources/impl/GLSLShader.cpp
        sources/impl/GLSLVertexProgram.cpp
        sources/impl/LowLevelGraphicsSDL.cpp
        sources/impl/OcclusionQueryOGL.cpp
        sources/impl/SDLFragmentProgram.cpp
        sources/impl/SDLTexture.cpp
        sources/impl/SDLVertexProgram.cpp
        sources/impl/VertexBufferOGL_Array.cpp
        sources/impl/VertexBufferOGL_VBO.cpp
        sources/impl/VertexBufferOpenGL.cpp
    )
ENDIF()

IF(VITA)
    # Vita uses GXM directly. Keep SDL for platform lifecycle, input and
    # resources, but exclude the desktop OpenGL renderer graph.
    LIST(REMOVE_ITEM impl_sources
        sources/impl/FrameBufferGL.cpp
        sources/impl/GLSLFragmentProgram.cpp
        sources/impl/GLSLProgram.cpp
        sources/impl/GLSLShader.cpp
        sources/impl/GLSLVertexProgram.cpp
        sources/impl/LowLevelGraphicsSDL.cpp
        sources/impl/OcclusionQueryOGL.cpp
        sources/impl/SDLFragmentProgram.cpp
        sources/impl/SDLTexture.cpp
        sources/impl/SDLVertexProgram.cpp
        sources/impl/VertexBufferOGL_Array.cpp
        sources/impl/VertexBufferOGL_VBO.cpp
        sources/impl/VertexBufferOpenGL.cpp
    )
ENDIF()

IF(HPL2_ENABLE_VULKAN)
    IF(ANDROID)
        # Android's renderer uses core Vulkan 1.1 plus
        # VK_KHR_dynamic_rendering on pre-1.3 drivers.
        FIND_PACKAGE(Vulkan 1.1 REQUIRED)
    ELSE()
        FIND_PACKAGE(Vulkan 1.3 REQUIRED)
    ENDIF()
    IF(WIN32 OR ANDROID OR HPL2_TARGET_AARCH64)
        IF(ANDROID AND DEFINED HPL2_ANDROID_SHADERC_TARGET AND
           TARGET ${HPL2_ANDROID_SHADERC_TARGET})
            SET(HPL2_SHADERC_LINK_TARGET ${HPL2_ANDROID_SHADERC_TARGET})
            LIST(APPEND HPL2_INCLUDES PUBLIC ${HPL2_SHADERC_INCLUDE_DIR})
        ELSE()
            FIND_PATH(HPL2_SHADERC_INCLUDE_DIR shaderc/shaderc.hpp REQUIRED)
            FIND_LIBRARY(HPL2_SHADERC_LIBRARY
                NAMES shaderc_combined shaderc_shared shaderc REQUIRED)
            ADD_LIBRARY(HPL2Shaderc UNKNOWN IMPORTED)
            SET_TARGET_PROPERTIES(HPL2Shaderc PROPERTIES
                IMPORTED_LOCATION "${HPL2_SHADERC_LIBRARY}"
                INTERFACE_INCLUDE_DIRECTORIES "${HPL2_SHADERC_INCLUDE_DIR}")
            SET(HPL2_SHADERC_LINK_TARGET HPL2Shaderc)
        ENDIF()
    ELSE()
        FIND_PACKAGE(PkgConfig REQUIRED)
        PKG_CHECK_MODULES(HPL2_SHADERC REQUIRED IMPORTED_TARGET shaderc)
        PKG_CHECK_MODULES(HPL2_SPIRV QUIET IMPORTED_TARGET spirv)
        SET(HPL2_SHADERC_LINK_TARGET PkgConfig::HPL2_SHADERC)
        IF(TARGET PkgConfig::HPL2_SPIRV)
            LIST(APPEND HPL2_SHADERC_LINK_TARGET PkgConfig::HPL2_SPIRV)
        ENDIF()
    ENDIF()

    LIST(APPEND impl_sources
        sources/impl/VulkanContext.cpp
        sources/impl/VulkanDeviceFeaturePolicy.cpp
        sources/impl/VulkanShader.cpp
        sources/impl/VulkanShaderTranslator.cpp
        sources/impl/VulkanProgram.cpp
        sources/impl/LowLevelGraphicsVulkan.cpp
        sources/impl/VertexBufferVulkan.cpp
        sources/impl/VulkanTexture.cpp
        sources/impl/VulkanTextureCompression.cpp
        sources/impl/DepthStencilBufferVulkan.cpp
        sources/impl/FrameBufferVulkan.cpp
        sources/impl/OcclusionQueryVulkan.cpp
    )
ENDIF()

IF(APPLE)
    LIST(APPEND impl_sources
        sources/impl/PlatformMacOSX.mm
        sources/impl/PlatformUnix.cpp
        sources/impl/PlatformSDL.cpp
    )
    IF(NOT USE_SDL2)
        LIST(APPEND impl_sources
            SDLMain.m
            SDLMain.h
        )
    ENDIF()
ELSEIF(LINUX)
    LIST(APPEND impl_sources
        sources/impl/PlatformUnix.cpp
        sources/impl/PlatformSDL.cpp
    )
ELSEIF(ANDROID)
    LIST(APPEND impl_sources
        sources/impl/AndroidSensorInput.cpp
        sources/impl/PlatformUnix.cpp
        sources/impl/PlatformSDL.cpp
    )
ELSEIF(VITA)
    LIST(APPEND impl_sources
		sources/impl/DepthStencilBufferVitaGxm.cpp
		sources/impl/FrameBufferVitaGxm.cpp
		sources/impl/GpuProgramVitaGxm.cpp
		sources/impl/GpuShaderVitaGxm.cpp
        sources/impl/LowLevelGraphicsVitaGxm.cpp
        sources/impl/PlatformUnix.cpp
        sources/impl/PlatformSDL.cpp
		sources/impl/TextureVitaGxm.cpp
        sources/impl/VertexBufferVitaGxm.cpp
		sources/impl/VitaDdsMipReader.cpp
        sources/impl/VitaGxmContext.cpp
		sources/impl/VitaGxmForwardShaderSources.cpp
    )
    IF(HPL2_VITA_RUNTIME_SHADER_COMPILER)
        LIST(APPEND impl_sources
            sources/impl/VitaShaderCompilerModule.cpp
        )
    ENDIF()
ELSEIF(WIN32)
    LIST(APPEND impl_sources
        sources/impl/PlatformWin32.cpp
        sources/impl/MutexWin32.cpp
        sources/impl/ThreadWin32.cpp
    )
ENDIF()

# Setup buildID source

IF(APPLE)
    SET(BUILDID_SUFFIX MacOSX)
ELSEIF(LINUX)
    SET(BUILDID_SUFFIX Linux)
ELSEIF(WIN32)
    SET(BUILDID_SUFFIX Win32)
ELSEIF(ANDROID)
    SET(BUILDID_SUFFIX Android)
ELSEIF(VITA)
    SET(BUILDID_SUFFIX Vita)
ELSE()
    message(FATAL_ERROR "Unknown platform")
ENDIF()
SET(BUILDID_SUFFIX ${BUILDID_SUFFIX} CACHE STRING "Build ID Suffix")
SET(BUILDID_SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GenerateBuildID.cmake")
mark_as_advanced(BUILDID_SUFFIX)

function(GenerateBuildID outvar idname includedir sourcedir)
    SET(generated_dir "${CMAKE_CURRENT_BINARY_DIR}/generated-build-id/${idname}")
    SET(generated_header "${generated_dir}/BuildID_${idname}.h")
    SET(generated_source
        "${generated_dir}/BuildID_${idname}_${BUILDID_SUFFIX}.cpp")
    add_custom_command(
        OUTPUT
            "${generated_source}"
            "${generated_header}"
        COMMAND ${CMAKE_COMMAND}
            "-DHPL2_BUILD_ID_NAME=${idname}"
            "-DHPL2_BUILD_ID_HEADER=${generated_header}"
            "-DHPL2_BUILD_ID_SOURCE=${generated_source}"
            -P "${BUILDID_SCRIPT}"
        DEPENDS "${BUILDID_SCRIPT}"
        VERBATIM
    )
    set(${outvar} "${generated_source}" "${generated_header}" PARENT_SCOPE)
endfunction()

GenerateBuildID(version_source
    HPL2_0
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/sources
)

# setup source groups
source_group("AI" REGULAR_EXPRESSION "\\/ai\\/.+")
source_group("Engine" REGULAR_EXPRESSION "\\/engine\\/.+")
source_group("Generate" REGULAR_EXPRESSION "\\/generate\\/.+")
source_group("Graphics" REGULAR_EXPRESSION "\\/graphics\\/.+")
source_group("GUI" REGULAR_EXPRESSION "\\/gui\\/.+")
source_group("Input" REGULAR_EXPRESSION "\\/input\\/.+")
source_group("Math" REGULAR_EXPRESSION "\\/math\\/.+")
source_group("Physics" REGULAR_EXPRESSION "\\/physics\\/.+")
source_group("Resources" REGULAR_EXPRESSION "\\/resources\\/.+")
source_group("Scene" REGULAR_EXPRESSION "\\/scene\\/.+")
source_group("Sound" REGULAR_EXPRESSION "\\/sound\\/.+")
source_group("System" REGULAR_EXPRESSION "\\/system\\/.+")

source_group("Implementation Specific" REGULAR_EXPRESSION "\\/impl\\/.+")
source_group("TinyXML" REGULAR_EXPRESSION "\\/impl\\/tiny.+")
source_group("SDL Specific" REGULAR_EXPRESSION "\\/impl\\/.*SDL.+")
source_group("OpenGL Specific" REGULAR_EXPRESSION "\\/impl\\/.*GL.+")
source_group("HaptX Specific" REGULAR_EXPRESSION "\\/impl\\/.+HaptX.+")
source_group("Newton Specific" REGULAR_EXPRESSION "\\/impl\\/.+Newton.+")
source_group("Mesh Loaders" REGULAR_EXPRESSION "\\/impl\\/Mesh.+")
source_group("OpenAL Specific" REGULAR_EXPRESSION "\\/impl\\/.*OpenAL.+")
source_group("Win32" REGULAR_EXPRESSION "\\/impl\\/.+Win32.+")
source_group("Platform" REGULAR_EXPRESSION "\\/impl\\/Platform.+")


# setup libs

IF(HPL2_BUILD_LEGACY_DEPENDENCIES)
    include(FetchContent)
    SET(HPL2_LEGACY_PATCH_ARGS)
    IF(VITA)
        SET(HPL2_LEGACY_PATCH_ARGS
            PATCH_COMMAND
                ${CMAKE_COMMAND}
                -DHPL2_LEGACY_SOURCE_DIR=<SOURCE_DIR>
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/PatchLegacyDependenciesVita.cmake")
    ELSEIF(MINGW)
        # Newton 2.31 predates MinGW-w64: it selects both its MSVC SEH and GNU
        # CPU-detection implementations when cross-compiling for Windows.
        SET(HPL2_LEGACY_PATCH_ARGS
            PATCH_COMMAND
                ${CMAKE_COMMAND}
                -DHPL2_LEGACY_SOURCE_DIR=<SOURCE_DIR>
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/PatchLegacyDependenciesMinGW.cmake")
    ELSEIF(HPL2_TARGET_AARCH64)
        SET(HPL2_LEGACY_PATCH_ARGS
            PATCH_COMMAND
                ${CMAKE_COMMAND}
                -DHPL2_LEGACY_SOURCE_DIR=<SOURCE_DIR>
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/PatchLegacyDependenciesAArch64.cmake")
    ENDIF()
    FetchContent_Declare(hpl2_legacy_dependencies
        URL "${HPL2_LEGACY_DEPENDENCIES_URL}"
        URL_HASH "SHA256=${HPL2_LEGACY_DEPENDENCIES_SHA256}"
        # Populate the pinned archive without adding its unrelated top-level
        # engine. The two matching legacy libraries are added explicitly.
        SOURCE_SUBDIR hpl2-dependency-sources-only
        ${HPL2_LEGACY_PATCH_ARGS}
    )
    FetchContent_MakeAvailable(hpl2_legacy_dependencies)
    add_subdirectory(
        "${hpl2_legacy_dependencies_SOURCE_DIR}/external/Newton"
        "${CMAKE_CURRENT_BINARY_DIR}/legacy/Newton" EXCLUDE_FROM_ALL)
    IF(HPL2_USE_MODERN_ANGELSCRIPT)
        SET(HPL2_MODERN_ANGELSCRIPT_PATCH_TARGET GENERIC)
        IF(ANDROID)
            SET(HPL2_MODERN_ANGELSCRIPT_PATCH_TARGET ANDROID)
        ELSEIF(VITA)
            SET(HPL2_MODERN_ANGELSCRIPT_PATCH_TARGET VITA)
        ENDIF()
        SET(HPL2_MODERN_ANGELSCRIPT_PATCH_ARGS
            PATCH_COMMAND
                ${CMAKE_COMMAND}
                -DHPL2_MODERN_ANGELSCRIPT_SOURCE_DIR=<SOURCE_DIR>
                -DHPL2_MODERN_ANGELSCRIPT_TARGET=${HPL2_MODERN_ANGELSCRIPT_PATCH_TARGET}
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/PatchModernAngelScript.cmake")
        FetchContent_Declare(hpl2_modern_angelscript
            URL "${HPL2_MODERN_ANGELSCRIPT_URL}"
            URL_HASH "SHA256=${HPL2_MODERN_ANGELSCRIPT_SHA256}"
            SOURCE_SUBDIR hpl2-dependency-sources-only
            ${HPL2_MODERN_ANGELSCRIPT_PATCH_ARGS})
        FetchContent_MakeAvailable(hpl2_modern_angelscript)
        # FetchContent does not run PATCH_COMMAND when callers provide a
        # FETCHCONTENT_SOURCE_DIR_* override. Run the idempotent patch once
        # more after population so shared/offline dependency trees receive
        # the same compatibility fixes as freshly downloaded ones.
        execute_process(
            COMMAND ${CMAKE_COMMAND}
                -DHPL2_MODERN_ANGELSCRIPT_SOURCE_DIR=${hpl2_modern_angelscript_SOURCE_DIR}
                -DHPL2_MODERN_ANGELSCRIPT_TARGET=${HPL2_MODERN_ANGELSCRIPT_PATCH_TARGET}
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/PatchModernAngelScript.cmake"
            RESULT_VARIABLE HPL2_MODERN_ANGELSCRIPT_PATCH_RESULT)
        IF(NOT HPL2_MODERN_ANGELSCRIPT_PATCH_RESULT EQUAL 0)
            message(FATAL_ERROR "Failed to patch modern AngelScript")
        ENDIF()
        add_subdirectory(
            "${hpl2_modern_angelscript_SOURCE_DIR}/sdk/angelscript/projects/cmake"
            "${CMAKE_CURRENT_BINARY_DIR}/legacy/AngelScript" EXCLUDE_FROM_ALL)
        SET(ANGELSCRIPT_LIBRARY angelscript)
        SET(HPL2_ANGELSCRIPT_INCLUDE_DIR
            "${hpl2_modern_angelscript_SOURCE_DIR}/sdk/angelscript/include")
        SET(HPL2_ANGELSCRIPT_ADDON_DIR
            "${hpl2_modern_angelscript_SOURCE_DIR}/sdk/add_on")
        IF(VITA)
            # AngelScript uses __psp2__ for its target detection, but VitaSDK's
            # compiler does not define it automatically. Apply it to every
            # language so C++ and the preprocessed ARM assembly agree.
            TARGET_COMPILE_DEFINITIONS(angelscript PRIVATE __psp2__)
        ENDIF()
    ELSE()
        add_subdirectory(
            "${hpl2_legacy_dependencies_SOURCE_DIR}/external/AngelScript"
            "${CMAKE_CURRENT_BINARY_DIR}/legacy/AngelScript" EXCLUDE_FROM_ALL)
        SET(ANGELSCRIPT_LIBRARY AngelScript)
        SET(HPL2_ANGELSCRIPT_INCLUDE_DIR
            "${hpl2_legacy_dependencies_SOURCE_DIR}/external/AngelScript/include")
    ENDIF()
    IF(MINGW)
        # These pinned 2009-era sources produce tens of thousands of warnings
        # with current MinGW GCC. Keep project warnings readable.
        TARGET_COMPILE_OPTIONS(Newton PRIVATE -w)
        IF(TARGET AngelScript)
            TARGET_COMPILE_OPTIONS(AngelScript PRIVATE -w)
        ENDIF()
    ENDIF()
    IF(VITA)
        # The ARM EABI only guarantees eight-byte stack alignment. VitaSDK's
        # GCC can otherwise combine Newton's scalar matrix-result stores into
        # a NEON VST1 carrying a sixteen-byte alignment promise, even when the
        # hidden return slot is only eight-byte aligned. Real hardware faults
        # on that promise; keep scalar stores while retaining the rest of -O3.
        TARGET_COMPILE_OPTIONS(Newton PRIVATE -fno-tree-slp-vectorize)
    ENDIF()
    SET(NEWTON_LIBRARY Newton)
    SET(HPL2_LEGACY_INCLUDE_DIRS
        "${hpl2_legacy_dependencies_SOURCE_DIR}/external/Newton/include"
        "${HPL2_ANGELSCRIPT_INCLUDE_DIR}")
    LIST(PREPEND HPL2_INCLUDES PUBLIC ${HPL2_LEGACY_INCLUDE_DIRS})
ELSE()
    FindPrebuiltLibrary(NEWTON_LIBRARY Newton)
    FindPrebuiltLibrary(ANGELSCRIPT_LIBRARY angelscript)
ENDIF()
# I was unable to source this one...
#FindPrebuiltLibrary(FBX_LIBRARY fbxsdk-2012.2-static)
#FindPrebuiltLibrary(FBX_LIBRARY fbxsdk-2013.3-static)
IF(VITA)
    SET(GLEW_LIBRARY "")
    FIND_LIBRARY(THEORA_LIBRARY NAMES theoradec theora REQUIRED)
    IF(NOT TARGET IL)
        FIND_PATH(HPL2_DEVIL_INCLUDE_DIR IL/il.h REQUIRED)
        FIND_LIBRARY(DEVIL_LIBRARY NAMES IL DevIL REQUIRED)
    ELSE()
        SET(DEVIL_LIBRARY IL)
    ENDIF()
    LIST(APPEND HPL2_INCLUDES PUBLIC ${HPL2_DEVIL_INCLUDE_DIR})
ELSEIF(ANDROID)
    SET(GLEW_LIBRARY "")
    FIND_LIBRARY(THEORA_LIBRARY NAMES theora REQUIRED)
    FIND_PATH(HPL2_DEVIL_INCLUDE_DIR IL/il.h REQUIRED)
    FIND_LIBRARY(DEVIL_LIBRARY NAMES IL DevIL REQUIRED)
    LIST(APPEND HPL2_INCLUDES PUBLIC ${HPL2_DEVIL_INCLUDE_DIR})
ELSEIF((WIN32 AND HPL2_USE_SYSTEM_SDL2) OR
       (LINUX AND HPL2_USE_SYSTEM_LIBRARIES))
    FIND_PACKAGE(GLEW REQUIRED)
    IF(TARGET GLEW::GLEW)
        SET(GLEW_LIBRARY GLEW::GLEW)
    ELSE()
        SET(GLEW_LIBRARY ${GLEW_LIBRARIES})
    ENDIF()
    FIND_LIBRARY(THEORA_LIBRARY NAMES theora libtheora REQUIRED)
    FIND_PATH(HPL2_DEVIL_INCLUDE_DIR IL/il.h REQUIRED)
    FIND_LIBRARY(DEVIL_LIBRARY NAMES DevIL IL libDevIL REQUIRED)
    LIST(APPEND HPL2_INCLUDES PUBLIC ${HPL2_DEVIL_INCLUDE_DIR})
ELSE()
    FindPrebuiltLibrary(GLEW_LIBRARY GLEW)
    FindPrebuiltLibrary(THEORA_LIBRARY theora)
    FindPrebuiltLibrary(DEVIL_LIBRARY IL)
ENDIF()

IF(NOT ANDROID AND NOT VITA)
    find_package(OpenGL REQUIRED)
    # With modern CMake's GLVND preference, OPENGL_gl_LIBRARY is intentionally
    # empty even though OpenGL was found. Use the imported compatibility target
    # so the OpenGL fallback keeps its GL entry points in the final link.
    IF(TARGET OpenGL::GL)
        SET(HPL2_OPENGL_LINK_TARGET OpenGL::GL)
    ELSE()
        SET(HPL2_OPENGL_LINK_TARGET ${OPENGL_gl_LIBRARY})
    ENDIF()
ENDIF()
IF(LINUX)
    FIND_PATH(HPL2_GLU_INCLUDE_DIR
        NAMES GL/glu.h
        HINTS ${OPENGL_GLU_INCLUDE_DIR} ${OPENGL_INCLUDE_DIR}
    )
    IF(NOT HPL2_GLU_INCLUDE_DIR)
        MESSAGE(FATAL_ERROR
            "GLU headers were not found. Install the GLU development package or "
            "configure with -DHPL2_GLU_INCLUDE_DIR=/path/to/include")
    ENDIF()
    LIST(APPEND HPL2_INCLUDES PUBLIC ${HPL2_GLU_INCLUDE_DIR})
ENDIF()
mark_as_advanced(NEWTON_LIBRARY ANGELSCRIPT_LIBRARY FBX_LIBRARY GLEW_LIBRARY THEORA_LIBRARY DEVIL_LIBRARY)

# setup HPL2 compile target

add_library(HPL2 STATIC
    ${common_sources}
    ${version_source}
    ${impl_sources}
)

# HPL2 is not compliant with strict ISO C++ mode.
if(NOT MSVC)
    add_compile_options(-fpermissive)
endif()

target_include_directories(HPL2
    ${HPL2_INCLUDES}
)

target_compile_definitions(HPL2
    ${HPL2_DEFINES}
)
IF(VITA)
    # Consumers such as Amnesia include the same renderer policy headers as
    # the engine. Export one validated pair so no translation unit can retain
    # the header defaults while HPL2 uses a diagnostic override.
    TARGET_COMPILE_DEFINITIONS(HPL2 PUBLIC
        HPL2_VITA_FORWARD_SCENE_WIDTH=${HPL2_VITA_FORWARD_SCENE_WIDTH}
        HPL2_VITA_FORWARD_SCENE_HEIGHT=${HPL2_VITA_FORWARD_SCENE_HEIGHT})
ENDIF()

IF(HPL2_BUILD_LEGACY_DEPENDENCIES)
    # Newton collision serialization is not compatible between the retail
    # Newton 2.00 runtime and the pinned 2.31 sources. Keep source-built map
    # caches in a separate namespace so neither runtime consumes the other's
    # raw collision blobs.
    TARGET_COMPILE_DEFINITIONS(HPL2 PRIVATE
        HPL2_NEWTON_SERIALIZATION_CACHE_ABI=231)
ENDIF()

IF(HPL2_USE_MODERN_ANGELSCRIPT)
    TARGET_SOURCES(HPL2 PRIVATE
        "${HPL2_ANGELSCRIPT_ADDON_DIR}/scriptarray/scriptarray.cpp")
    TARGET_INCLUDE_DIRECTORIES(HPL2 PRIVATE
        "${HPL2_ANGELSCRIPT_ADDON_DIR}/scriptarray")
ENDIF()

if(HPL2_ENABLE_PARALLEL_SKINNING)
    target_compile_features(HPL2 PRIVATE cxx_std_11)
endif()

if(LINUX)
    set(PLATFORM_LIBS
        binreloc
        pthread
        dl
    )
elseif(WIN32)
    set(PLATFORM_LIBS
        winmm
        shell32
        shlwapi
        ole32
        uuid
    )
elseif(ANDROID)
    set(PLATFORM_LIBS
        android
        log
        dl
    )
elseif(VITA)
    set(PLATFORM_LIBS
        pthread
        m
    )
elseif(APPLE)
    FIND_LIBRARY(SC_LIBRARY SystemConfiguration)
    FIND_LIBRARY(COCOA_LIBRARY Cocoa)
    mark_as_advanced(COCOA_LIBRARY THEORA_LIBRARY SC_LIBRARY)

    set(PLATFORM_LIBS
        iconv ${SC_LIBRARY}
        ${COCOA_LIBRARY}
    )
endif()

target_link_libraries(HPL2
    OALWrapper # also pulls in ogg,vorbis,SDL
    ${HPL2_SDL2_LINK_TARGET}
    ${NEWTON_LIBRARY}
    ${ANGELSCRIPT_LIBRARY}
    ${HPL2_OPENGL_LINK_TARGET} ${OPENGL_glu_LIBRARY}
    ${GLEW_LIBRARY}
    ${THEORA_LIBRARY}
    ${DEVIL_LIBRARY}
    z
    ${FBX_LIBRARY}
    ${PLATFORM_LIBS}
)

IF(VITA)
    TARGET_LINK_LIBRARIES(HPL2
        SceKernelDmacMgr_stub
        SceGxm_stub
        SceDisplay_stub
        SceSysmodule_stub
        SceAppMgr_stub
        SceAppUtil_stub
        SceCommonDialog_stub
        SceIme_stub
    )
    IF(HPL2_VITA_RUNTIME_SHADER_COMPILER)
        IF(NOT HPL2_VITASHARK_LINK_TARGET)
            MESSAGE(FATAL_ERROR
                "The Vita runtime shader compiler requires the pinned extension-free hpl2_vitashark target")
        ENDIF()
        TARGET_LINK_LIBRARIES(HPL2
            ${HPL2_VITASHARK_LINK_TARGET}
            SceShaccCg_stub
        )
    ENDIF()
ENDIF()

IF(HPL2_ENABLE_VULKAN)
    target_link_libraries(HPL2 Vulkan::Vulkan ${HPL2_SHADERC_LINK_TARGET})
ENDIF()

add_executable(MobileLeanInputTest EXCLUDE_FROM_ALL
    tests/MobileLeanInputTest.cpp)
target_include_directories(MobileLeanInputTest PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include)
add_test(NAME MobileLeanInputTest COMMAND MobileLeanInputTest)

if(APPLE)   
    # helper function to copy the needed frameworks in at build time
    SET(HPL2_FRAMEWORKS ${HPL2_FRAMEWORKS} CACHE STRING "HPL2 copy frameworks")
    SET(HPL2_LIBRARIES libSDL2.dylib libIL.1.dylib) 
    SET(HPL2_LIBRARIES ${HPL2_LIBRARIES}  CACHE STRING "HPL2 copy libs")
    mark_as_advanced(HPL2_FRAMEWORKS HPL2_LIBRARIES)

    FUNCTION(PostBuildMacBundle APP_TARGET framework_list lib_list)
        INCLUDE(BundleUtilities)
        GET_TARGET_PROPERTY(_BIN_NAME ${APP_TARGET} LOCATION)
        GET_DOTAPP_DIR(${_BIN_NAME} _BUNDLE_DIR)

        set(_SCRIPT_FILE ${CMAKE_CURRENT_BINARY_DIR}/${APP_TARGET}_prep.cmake)
        file(WRITE ${_SCRIPT_FILE}
            "# Generated Script file\n"
            "include(BundleUtilities)\n"
            "get_bundle_and_executable(\"\${BUNDLE_APP}\" bundle executable valid)\n"
            "if(valid)\n"
            "  set(framework_path \"\${bundle}/Contents/Frameworks\")\n"
            "  foreach(framework ${framework_list})\n"
            "    file(MAKE_DIRECTORY \"\${framework_path}/\${framework}.framework/Versions/A/\")\n"
            "    copy_resolved_framework_into_bundle(\${DEP_LIB_DIR}/\${framework}.framework/Versions/A/\${framework} \${framework_path}/\${framework}.framework/Versions/A/\${framework})\n"
            "  endforeach()\n"
            "  foreach(lib ${lib_list})\n"
            "    copy_resolved_item_into_bundle(\${DEP_LIB_DIR}/\${lib} \${framework_path}/\${lib})\n"
            "  endforeach()\n"
            "else()\n"
            "  message(ERROR \"App Not found? \${BUNDLE_APP}\")\n"
            "endif()\n"
            "#fixup_bundle(\"\${BUNDLE_APP}\" \"\" \"\${DEP_LIB_DIR}\")\n"
        )

        ADD_CUSTOM_COMMAND(TARGET ${APP_TARGET}
            POST_BUILD
            COMMAND ${CMAKE_COMMAND} -DBUNDLE_APP="${_BUNDLE_DIR}" -DDEP_LIB_DIR="${DEP_LIB_DIR}" -P "${_SCRIPT_FILE}"
        )
    ENDFUNCTION()
ENDIF()

FUNCTION(AddTestTarget target_name)
    add_executable(${target_name} EXCLUDE_FROM_ALL
        ${ARGN}
    )
    target_link_libraries(${target_name} HPL2)
    set_target_properties(${target_name} PROPERTIES
        XCODE_ATTRIBUTE_LD_RUNPATH_SEARCH_PATHS "${DEP_LIB_DIR}"
        INSTALL_RPATH "${BIN_RPATH}"
    )
ENDFUNCTION()

FUNCTION(AddStandaloneTestTarget target_name)
    add_executable(${target_name} EXCLUDE_FROM_ALL ${ARGN})
    target_include_directories(${target_name} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include)
    set_target_properties(${target_name} PROPERTIES
        INSTALL_RPATH "${BIN_RPATH}")
ENDFUNCTION()

AddTestTarget(AngelScriptNativeCallTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/AngelScriptNativeCallTest.cpp
)
AddTestTarget(SerializeClassStreamingTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/SerializeClassStreamingTest.cpp
)
set_target_properties(SerializeClassStreamingTest PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(SerializeClassStreamingTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(SerializeClassStreamingTest PRIVATE
        -Wall -Wextra -Werror -Wno-unknown-pragmas)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(SerializeClassStreamingTest PRIVATE
        -Wall -Wextra -Werror -Wno-unknown-pragmas)
endif()
add_test(NAME SerializeClassStreamingTest COMMAND SerializeClassStreamingTest)
AddStandaloneTestTarget(SerializeClassInputPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/SerializeClassInputPolicyTest.cpp
)
set_target_properties(SerializeClassInputPolicyTest PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(SerializeClassInputPolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(SerializeClassInputPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(SerializeClassInputPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME SerializeClassInputPolicyTest
    COMMAND SerializeClassInputPolicyTest)
AddStandaloneTestTarget(StringUTF8Test
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/StringUTF8Test.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sources/system/StringUTF8.cpp
)
AddStandaloneTestTarget(FileSearcherPathPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/FileSearcherPathPolicyTest.cpp
)
set_target_properties(FileSearcherPathPolicyTest PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(FileSearcherPathPolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(FileSearcherPathPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(FileSearcherPathPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME FileSearcherPathPolicyTest COMMAND FileSearcherPathPolicyTest)
AddStandaloneTestTarget(DeferredRenderScalePolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/DeferredRenderScalePolicyTest.cpp
)
AddStandaloneTestTarget(DeferredDynamicResolutionPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/DeferredDynamicResolutionPolicyTest.cpp
)
AddStandaloneTestTarget(PostEffectLogicalExtentPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/PostEffectLogicalExtentPolicyTest.cpp
)
AddStandaloneTestTarget(AndroidLeanInputTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/AndroidLeanInputTest.cpp
)
AddStandaloneTestTarget(MapCacheCompressionTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/MapCacheCompressionTest.cpp
)
AddStandaloneTestTarget(EngineRenderFramePolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/EngineRenderFramePolicyTest.cpp
)
set_target_properties(EngineRenderFramePolicyTest PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(EngineRenderFramePolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(EngineRenderFramePolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(EngineRenderFramePolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME EngineRenderFramePolicyTest COMMAND EngineRenderFramePolicyTest)
AddStandaloneTestTarget(VitaParticleEmitterSleepPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaParticleEmitterSleepPolicyTest.cpp
)
target_compile_definitions(VitaParticleEmitterSleepPolicyTest PRIVATE
    HPL2_PARTICLE_EMITTER_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/scene/ParticleEmitter.cpp"
    HPL2_PARTICLE_EMITTER_HEADER_PATH="${CMAKE_CURRENT_SOURCE_DIR}/include/scene/ParticleEmitter.h")
set_target_properties(VitaParticleEmitterSleepPolicyTest PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaParticleEmitterSleepPolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaParticleEmitterSleepPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaParticleEmitterSleepPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME VitaParticleEmitterSleepPolicyTest
    COMMAND VitaParticleEmitterSleepPolicyTest)
AddStandaloneTestTarget(VitaSelectiveLodPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaSelectiveLodPolicyTest.cpp
)
set_target_properties(VitaSelectiveLodPolicyTest PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaSelectiveLodPolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaSelectiveLodPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaSelectiveLodPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME VitaSelectiveLodPolicyTest COMMAND VitaSelectiveLodPolicyTest)
AddStandaloneTestTarget(VitaGxmMemoryDomainPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaGxmMemoryDomainPolicyTest.cpp
)
set_target_properties(VitaGxmMemoryDomainPolicyTest PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaGxmMemoryDomainPolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaGxmMemoryDomainPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaGxmMemoryDomainPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME VitaGxmMemoryDomainPolicyTest
    COMMAND VitaGxmMemoryDomainPolicyTest)
AddStandaloneTestTarget(VitaGxmCdramSourcePolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaGxmCdramSourcePolicyTest.cpp
)
target_compile_definitions(VitaGxmCdramSourcePolicyTest PRIVATE
    HPL2_VITA_GXM_CONTEXT_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/impl/VitaGxmContext.cpp"
    HPL2_VITA_GXM_CONTEXT_HEADER_PATH="${CMAKE_CURRENT_SOURCE_DIR}/include/impl/VitaGxmContext.h"
	HPL2_VITA_GXM_DEPTH_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/impl/DepthStencilBufferVitaGxm.cpp"
	HPL2_VITA_GXM_TEXTURE_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/impl/TextureVitaGxm.cpp"
	HPL2_GRAPHICS_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/graphics/Graphics.cpp"
	HPL2_VITA_FORWARD_RENDERER_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/graphics/RendererVitaForward.cpp")
set_target_properties(VitaGxmCdramSourcePolicyTest PROPERTIES
    CXX_STANDARD 11
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaGxmCdramSourcePolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaGxmCdramSourcePolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaGxmCdramSourcePolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME VitaGxmCdramSourcePolicyTest
    COMMAND VitaGxmCdramSourcePolicyTest)
AddStandaloneTestTarget(VitaPhysicsDiagnosticsPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaPhysicsDiagnosticsPolicyTest.cpp
)
target_compile_definitions(VitaPhysicsDiagnosticsPolicyTest PRIVATE
    HPL2_PHYSICS_WORLD_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/physics/PhysicsWorld.cpp"
    HPL2_PHYSICS_NEWTON_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/impl/PhysicsWorldNewton.cpp"
    HPL2_WORLD_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/scene/World.cpp"
    HPL2_DEVLINK_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../amnesia/src/game/LuxVitaDevLink.cpp")
set_target_properties(VitaPhysicsDiagnosticsPolicyTest PROPERTIES
    CXX_STANDARD 11
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaPhysicsDiagnosticsPolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaPhysicsDiagnosticsPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaPhysicsDiagnosticsPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME VitaPhysicsDiagnosticsPolicyTest
    COMMAND VitaPhysicsDiagnosticsPolicyTest)
AddStandaloneTestTarget(VitaNewton30HzPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaNewton30HzPolicyTest.cpp
)
set_target_properties(VitaNewton30HzPolicyTest PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaNewton30HzPolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaNewton30HzPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaNewton30HzPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME VitaNewton30HzPolicyTest COMMAND VitaNewton30HzPolicyTest)
AddStandaloneTestTarget(VitaMainMenuPhysicsPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaMainMenuPhysicsPolicyTest.cpp
)
target_compile_definitions(VitaMainMenuPhysicsPolicyTest PRIVATE
    HPL2_WORLD_HEADER_PATH="${CMAKE_CURRENT_SOURCE_DIR}/include/scene/World.h"
    HPL2_WORLD_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/scene/World.cpp"
    HPL2_MAIN_MENU_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../amnesia/src/game/LuxMainMenu.cpp")
set_target_properties(VitaMainMenuPhysicsPolicyTest PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaMainMenuPhysicsPolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaMainMenuPhysicsPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaMainMenuPhysicsPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME VitaMainMenuPhysicsPolicyTest
    COMMAND VitaMainMenuPhysicsPolicyTest)
AddStandaloneTestTarget(VitaPhysicsRayClipPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaPhysicsRayClipPolicyTest.cpp
)
target_compile_definitions(VitaPhysicsRayClipPolicyTest PRIVATE
    HPL2_VITA=1
    HPL2_PHYSICS_TYPES_HEADER_PATH="${CMAKE_CURRENT_SOURCE_DIR}/include/physics/PhysicsTypes.h"
    HPL2_PHYSICS_NEWTON_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/impl/PhysicsWorldNewton.cpp"
    HPL2_CHARACTER_BODY_HEADER_PATH="${CMAKE_CURRENT_SOURCE_DIR}/include/physics/CharacterBody.h"
    HPL2_CHARACTER_BODY_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/physics/CharacterBody.cpp"
    HPL2_LUX_MAP_HELPER_HEADER_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../amnesia/src/game/LuxMapHelper.h"
    HPL2_LUX_MAP_HELPER_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../amnesia/src/game/LuxMapHelper.cpp")
set_target_properties(VitaPhysicsRayClipPolicyTest PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaPhysicsRayClipPolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaPhysicsRayClipPolicyTest PRIVATE
        -Wall -Wextra -Werror -Wno-unknown-pragmas
        -Wno-unused-parameter -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaPhysicsRayClipPolicyTest PRIVATE
        -Wall -Wextra -Werror -Wno-unknown-pragmas
        -Wno-unused-parameter)
endif()
add_test(NAME VitaPhysicsRayClipPolicyTest
    COMMAND VitaPhysicsRayClipPolicyTest)
AddStandaloneTestTarget(VitaForwardShadowPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaForwardShadowPolicyTest.cpp
)
add_test(NAME VitaForwardShadowPolicyTest COMMAND VitaForwardShadowPolicyTest)
AddStandaloneTestTarget(VitaForwardResolutionPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaForwardResolutionPolicyTest.cpp
)
target_compile_definitions(VitaForwardResolutionPolicyTest PRIVATE
    HPL2_VITA_FORWARD_EXPECTED_SCENE_WIDTH=480
    HPL2_VITA_FORWARD_EXPECTED_SCENE_HEIGHT=272)
AddStandaloneTestTarget(VitaForwardResolution768PolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaForwardResolutionPolicyTest.cpp
)
target_compile_definitions(VitaForwardResolution768PolicyTest PRIVATE
    HPL2_VITA_FORWARD_SCENE_WIDTH=768
    HPL2_VITA_FORWARD_SCENE_HEIGHT=435
    HPL2_VITA_FORWARD_EXPECTED_SCENE_WIDTH=768
    HPL2_VITA_FORWARD_EXPECTED_SCENE_HEIGHT=435)
AddStandaloneTestTarget(VitaForwardResolutionNativePolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaForwardResolutionPolicyTest.cpp
)
target_compile_definitions(VitaForwardResolutionNativePolicyTest PRIVATE
    HPL2_VITA_FORWARD_SCENE_WIDTH=960
    HPL2_VITA_FORWARD_SCENE_HEIGHT=544
    HPL2_VITA_FORWARD_EXPECTED_SCENE_WIDTH=960
    HPL2_VITA_FORWARD_EXPECTED_SCENE_HEIGHT=544)
set(_vita_forward_resolution_policy_tests
    VitaForwardResolutionPolicyTest
    VitaForwardResolution768PolicyTest
    VitaForwardResolutionNativePolicyTest)
foreach(_vita_forward_resolution_policy_test
        IN LISTS _vita_forward_resolution_policy_tests)
    set_target_properties(${_vita_forward_resolution_policy_test} PROPERTIES
        CXX_STANDARD 98
        CXX_STANDARD_REQUIRED YES
        CXX_EXTENSIONS NO)
    if(MSVC)
        target_compile_options(${_vita_forward_resolution_policy_test}
            PRIVATE /W4 /WX)
    elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(${_vita_forward_resolution_policy_test}
            PRIVATE -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${_vita_forward_resolution_policy_test}
            PRIVATE -Wall -Wextra -Werror -pedantic-errors)
    endif()
    add_test(NAME ${_vita_forward_resolution_policy_test}
        COMMAND ${_vita_forward_resolution_policy_test})
endforeach()
unset(_vita_forward_resolution_policy_test)
unset(_vita_forward_resolution_policy_tests)
AddStandaloneTestTarget(VitaMaterialTexturePolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaMaterialTexturePolicyTest.cpp
)
target_compile_definitions(VitaMaterialTexturePolicyTest PRIVATE
    HPL2_MATERIAL_MANAGER_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/resources/MaterialManager.cpp")
set_target_properties(VitaMaterialTexturePolicyTest PROPERTIES
    CXX_STANDARD 11
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaMaterialTexturePolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaMaterialTexturePolicyTest PRIVATE
        -Wall -Wextra -Werror -Wno-unknown-pragmas -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaMaterialTexturePolicyTest PRIVATE
        -Wall -Wextra -Werror -Wno-unknown-pragmas)
endif()
add_test(NAME VitaMaterialTexturePolicyTest
    COMMAND VitaMaterialTexturePolicyTest)
AddStandaloneTestTarget(VitaMaterialTextureFeaturePolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaMaterialTexturePolicyTest.cpp
)
target_compile_definitions(VitaMaterialTextureFeaturePolicyTest PRIVATE
    HPL2_MATERIAL_MANAGER_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/resources/MaterialManager.cpp"
    HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS=1)
set_target_properties(VitaMaterialTextureFeaturePolicyTest PROPERTIES
    CXX_STANDARD 11
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaMaterialTextureFeaturePolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaMaterialTextureFeaturePolicyTest PRIVATE
        -Wall -Wextra -Werror -Wno-unknown-pragmas -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaMaterialTextureFeaturePolicyTest PRIVATE
        -Wall -Wextra -Werror -Wno-unknown-pragmas)
endif()
add_test(NAME VitaMaterialTextureFeaturePolicyTest
    COMMAND VitaMaterialTextureFeaturePolicyTest)
AddStandaloneTestTarget(VitaMapCachePolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaMapCachePolicyTest.cpp
)
target_compile_definitions(VitaMapCachePolicyTest PRIVATE
    HPL2_WORLD_LOADER_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/resources/WorldLoaderHplMap.cpp")
set_target_properties(VitaMapCachePolicyTest PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaMapCachePolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaMapCachePolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaMapCachePolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME VitaMapCachePolicyTest COMMAND VitaMapCachePolicyTest)
AddStandaloneTestTarget(VitaForwardGoboPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaForwardGoboPolicyTest.cpp
)
target_compile_definitions(VitaForwardGoboPolicyTest PRIVATE
    HPL2_LIGHT_SPOT_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/scene/LightSpot.cpp")
set_target_properties(VitaForwardGoboPolicyTest PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaForwardGoboPolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaForwardGoboPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaForwardGoboPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME VitaForwardGoboPolicyTest COMMAND VitaForwardGoboPolicyTest)
AddStandaloneTestTarget(VitaForwardLightSlotPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaForwardLightSlotPolicyTest.cpp
)
set_target_properties(VitaForwardLightSlotPolicyTest PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaForwardLightSlotPolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaForwardLightSlotPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaForwardLightSlotPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME VitaForwardLightSlotPolicyTest
    COMMAND VitaForwardLightSlotPolicyTest)
AddStandaloneTestTarget(VitaForwardLightBroadPhasePolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaForwardLightBroadPhasePolicyTest.cpp
)
target_compile_definitions(VitaForwardLightBroadPhasePolicyTest PRIVATE
    HPL2_VITA_FORWARD_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/graphics/RendererVitaForward.cpp")
set_target_properties(VitaForwardLightBroadPhasePolicyTest PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaForwardLightBroadPhasePolicyTest PRIVATE
        /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaForwardLightBroadPhasePolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaForwardLightBroadPhasePolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME VitaForwardLightBroadPhasePolicyTest
    COMMAND VitaForwardLightBroadPhasePolicyTest)
AddStandaloneTestTarget(VitaRenderListSortPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaRenderListSortPolicyTest.cpp
)
target_compile_definitions(VitaRenderListSortPolicyTest PRIVATE
    HPL2_RENDER_LIST_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/graphics/RenderList.cpp")
set_target_properties(VitaRenderListSortPolicyTest PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaRenderListSortPolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaRenderListSortPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaRenderListSortPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME VitaRenderListSortPolicyTest
    COMMAND VitaRenderListSortPolicyTest)
AddStandaloneTestTarget(VitaForwardFalloffPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaForwardFalloffPolicyTest.cpp
)
target_compile_definitions(VitaForwardFalloffPolicyTest PRIVATE
    HPL2_LIGHT_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/scene/Light.cpp"
    HPL2_LIGHT_SPOT_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/scene/LightSpot.cpp"
    HPL2_ENGINE_FILE_LOADING_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/resources/EngineFileLoading.cpp"
    HPL2_VITA_FORWARD_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/graphics/RendererVitaForward.cpp")
set_target_properties(VitaForwardFalloffPolicyTest PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaForwardFalloffPolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaForwardFalloffPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaForwardFalloffPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME VitaForwardFalloffPolicyTest
    COMMAND VitaForwardFalloffPolicyTest)
AddStandaloneTestTarget(VitaForwardPostPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaForwardPostPolicyTest.cpp
)
target_compile_definitions(VitaForwardPostPolicyTest PRIVATE
    HPL2_VITA_FORWARD_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/graphics/RendererVitaForward.cpp")
set_target_properties(VitaForwardPostPolicyTest PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaForwardPostPolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaForwardPostPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaForwardPostPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME VitaForwardPostPolicyTest COMMAND VitaForwardPostPolicyTest)
AddStandaloneTestTarget(VitaForwardDecalPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaForwardDecalPolicyTest.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sources/impl/VitaGxmForwardShaderSources.cpp
)
target_compile_definitions(VitaForwardDecalPolicyTest PRIVATE
    HPL2_VITA_FORWARD_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/graphics/RendererVitaForward.cpp"
    HPL2_VITA_WORLD_LOADER_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/resources/WorldLoaderHplMap.cpp")
set_target_properties(VitaForwardDecalPolicyTest PROPERTIES
    CXX_STANDARD 11
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaForwardDecalPolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaForwardDecalPolicyTest PRIVATE
        -Wall -Wextra -Werror -Wno-unknown-pragmas -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaForwardDecalPolicyTest PRIVATE
        -Wall -Wextra -Werror -Wno-unknown-pragmas)
endif()
add_test(NAME VitaForwardDecalPolicyTest COMMAND VitaForwardDecalPolicyTest)
AddStandaloneTestTarget(VitaGxmPipelineKeyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaGxmPipelineKeyTest.cpp
)
add_test(NAME VitaGxmPipelineKeyTest COMMAND VitaGxmPipelineKeyTest)
AddStandaloneTestTarget(VitaGxmNormalMatrixPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaGxmNormalMatrixPolicyTest.cpp
)
add_test(NAME VitaGxmNormalMatrixPolicyTest
    COMMAND VitaGxmNormalMatrixPolicyTest)
AddStandaloneTestTarget(VitaGxmVisibilityPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaGxmVisibilityPolicyTest.cpp
)
set_target_properties(VitaGxmVisibilityPolicyTest PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaGxmVisibilityPolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaGxmVisibilityPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaGxmVisibilityPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME VitaGxmVisibilityPolicyTest
    COMMAND VitaGxmVisibilityPolicyTest)
AddStandaloneTestTarget(VitaGxmUniformBufferPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaGxmUniformBufferPolicyTest.cpp
)
target_compile_definitions(VitaGxmUniformBufferPolicyTest PRIVATE
    HPL2_VITA_GPU_PROGRAM_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/impl/GpuProgramVitaGxm.cpp")
set_target_properties(VitaGxmUniformBufferPolicyTest PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaGxmUniformBufferPolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaGxmUniformBufferPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaGxmUniformBufferPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME VitaGxmUniformBufferPolicyTest
    COMMAND VitaGxmUniformBufferPolicyTest)
AddStandaloneTestTarget(VitaGxmResourcePolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaGxmResourcePolicyTest.cpp
)
add_test(NAME VitaGxmResourcePolicyTest COMMAND VitaGxmResourcePolicyTest)
AddStandaloneTestTarget(VitaGxmRetirementBatchPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaGxmRetirementBatchPolicyTest.cpp
)
target_compile_definitions(VitaGxmRetirementBatchPolicyTest PRIVATE
    HPL2_VITA_GXM_CONTEXT_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/impl/VitaGxmContext.cpp"
    HPL2_VITA_GXM_LOW_LEVEL_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/impl/LowLevelGraphicsVitaGxm.cpp"
    HPL2_LOW_LEVEL_GRAPHICS_HEADER_PATH="${CMAKE_CURRENT_SOURCE_DIR}/include/graphics/LowLevelGraphics.h"
    HPL2_LUX_MAP_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../amnesia/src/game/LuxMap.cpp"
    HPL2_LUX_MAP_HANDLER_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../amnesia/src/game/LuxMapHandler.cpp")
set_target_properties(VitaGxmRetirementBatchPolicyTest PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaGxmRetirementBatchPolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaGxmRetirementBatchPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaGxmRetirementBatchPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME VitaGxmRetirementBatchPolicyTest
    COMMAND VitaGxmRetirementBatchPolicyTest)
AddStandaloneTestTarget(VitaGxmTexturePolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaGxmTexturePolicyTest.cpp
)
add_test(NAME VitaGxmTexturePolicyTest COMMAND VitaGxmTexturePolicyTest)
AddStandaloneTestTarget(VitaGxmTextureAnimationPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaGxmTextureAnimationPolicyTest.cpp
)
target_compile_definitions(VitaGxmTextureAnimationPolicyTest PRIVATE
    HPL2_VITA_GXM_TEXTURE_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/impl/TextureVitaGxm.cpp")
set_target_properties(VitaGxmTextureAnimationPolicyTest PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaGxmTextureAnimationPolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaGxmTextureAnimationPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaGxmTextureAnimationPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME VitaGxmTextureAnimationPolicyTest
    COMMAND VitaGxmTextureAnimationPolicyTest)

AddStandaloneTestTarget(VitaGxmCompressedTexturePolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaGxmCompressedTexturePolicyTest.cpp
)
add_test(NAME VitaGxmCompressedTexturePolicyTest
    COMMAND VitaGxmCompressedTexturePolicyTest)
AddStandaloneTestTarget(VitaGxmMipSelectionPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaGxmMipSelectionPolicyTest.cpp
)
add_test(NAME VitaGxmMipSelectionPolicyTest
    COMMAND VitaGxmMipSelectionPolicyTest)
AddStandaloneTestTarget(VitaDdsMipPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaDdsMipPolicyTest.cpp
)
target_compile_definitions(VitaDdsMipPolicyTest PRIVATE
    HPL2_VITA_DDS_READER_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/impl/VitaDdsMipReader.cpp"
    HPL2_TEXTURE_MANAGER_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/resources/TextureManager.cpp")
set_target_properties(VitaDdsMipPolicyTest PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaDdsMipPolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaDdsMipPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaDdsMipPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME VitaDdsMipPolicyTest COMMAND VitaDdsMipPolicyTest)
AddTestTarget(VitaDdsMipFileTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaDdsMipFileTest.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sources/impl/VitaDdsMipReader.cpp
)
target_compile_definitions(VitaDdsMipFileTest PRIVATE
    HPL2_TEST_TEMP_DIR="${CMAKE_CURRENT_BINARY_DIR}"
    HPL2_VITA_DDS_TEST_OPEN_PROBE=1)
set_target_properties(VitaDdsMipFileTest PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaDdsMipFileTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaDdsMipFileTest PRIVATE
        -Wall -Wextra -Werror -Wno-unknown-pragmas)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaDdsMipFileTest PRIVATE
        -Wall -Wextra -Werror -Wno-unknown-pragmas)
endif()
add_test(NAME VitaDdsMipFileTest COMMAND VitaDdsMipFileTest)
AddStandaloneTestTarget(VitaGxmClipPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaGxmClipPolicyTest.cpp
)
add_test(NAME VitaGxmClipPolicyTest COMMAND VitaGxmClipPolicyTest)
AddStandaloneTestTarget(VitaGxmVertexLayoutPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaGxmVertexLayoutPolicyTest.cpp
)
target_compile_definitions(VitaGxmVertexLayoutPolicyTest PRIVATE
    HPL2_VITA_VERTEX_BUFFER_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/impl/VertexBufferVitaGxm.cpp")
add_test(NAME VitaGxmVertexLayoutPolicyTest
    COMMAND VitaGxmVertexLayoutPolicyTest)
AddStandaloneTestTarget(VitaGxmPrimitivePolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaGxmPrimitivePolicyTest.cpp
)
add_test(NAME VitaGxmPrimitivePolicyTest
    COMMAND VitaGxmPrimitivePolicyTest)
AddStandaloneTestTarget(VitaGxmForwardProgramPolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaGxmForwardProgramPolicyTest.cpp
)
target_compile_definitions(VitaGxmForwardProgramPolicyTest PRIVATE
    HPL2_VITA_FORWARD_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/graphics/RendererVitaForward.cpp")
set_target_properties(VitaGxmForwardProgramPolicyTest PROPERTIES
    CXX_STANDARD 98
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaGxmForwardProgramPolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaGxmForwardProgramPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaGxmForwardProgramPolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME VitaGxmForwardProgramPolicyTest
    COMMAND VitaGxmForwardProgramPolicyTest)
AddStandaloneTestTarget(VitaGxmForwardShaderSourcesTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaGxmForwardShaderSourcesTest.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sources/impl/VitaGxmForwardShaderSources.cpp
)
set_target_properties(VitaGxmForwardShaderSourcesTest PROPERTIES
    CXX_STANDARD 11
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaGxmForwardShaderSourcesTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaGxmForwardShaderSourcesTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaGxmForwardShaderSourcesTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME VitaGxmForwardShaderSourcesTest
    COMMAND VitaGxmForwardShaderSourcesTest)
AddStandaloneTestTarget(VitaGxmShaderCompilePolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaGxmShaderCompilePolicyTest.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sources/impl/VitaGxmForwardShaderSources.cpp
)
set_target_properties(VitaGxmShaderCompilePolicyTest PROPERTIES
    CXX_STANDARD 11
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaGxmShaderCompilePolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaGxmShaderCompilePolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaGxmShaderCompilePolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME VitaGxmShaderCompilePolicyTest
    COMMAND VitaGxmShaderCompilePolicyTest)
AddStandaloneTestTarget(VitaGxmShaderCachePolicyTest
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaGxmShaderCachePolicyTest.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/sources/impl/VitaGxmForwardShaderSources.cpp
)
set_target_properties(VitaGxmShaderCachePolicyTest PROPERTIES
    CXX_STANDARD 11
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO)
if(MSVC)
    target_compile_options(VitaGxmShaderCachePolicyTest PRIVATE /W4 /WX)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(VitaGxmShaderCachePolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors -fno-permissive)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VitaGxmShaderCachePolicyTest PRIVATE
        -Wall -Wextra -Werror -pedantic-errors)
endif()
add_test(NAME VitaGxmShaderCachePolicyTest
    COMMAND VitaGxmShaderCachePolicyTest)
IF(UNIX AND NOT VITA AND NOT ANDROID)
    AddStandaloneTestTarget(VitaStartupPolicyTest
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaStartupPolicyTest.cpp
    )
    add_test(NAME VitaStartupPolicyTest COMMAND VitaStartupPolicyTest)
ENDIF()
IF(NOT VITA AND NOT ANDROID)
	AddStandaloneTestTarget(VitaOALNonBlockingPolicyTest
		${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaOALNonBlockingPolicyTest.cpp
	)
		target_compile_definitions(VitaOALNonBlockingPolicyTest PRIVATE
			HPL2_OAL_SOURCE_MANAGER_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../dependencies/OALWrapper/sources/OAL_SourceManager.cpp"
			HPL2_OAL_DEVICE_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../dependencies/OALWrapper/sources/OAL_Device.cpp"
			HPL2_OAL_PLAYBACK_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../dependencies/OALWrapper/sources/OAL_Playback.cpp"
			HPL2_OPENAL_CHANNEL_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/impl/OpenALSoundChannel.cpp"
			HPL2_SOUND_ENTITY_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/scene/SoundEntity.cpp")
		set_target_properties(VitaOALNonBlockingPolicyTest PROPERTIES
			CXX_STANDARD 98
			CXX_STANDARD_REQUIRED YES
			CXX_EXTENSIONS NO)
		if(MSVC)
			target_compile_options(VitaOALNonBlockingPolicyTest PRIVATE /W4 /WX)
		elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
			target_compile_options(VitaOALNonBlockingPolicyTest PRIVATE
				-Wall -Wextra -Werror -pedantic-errors -fno-permissive)
		elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
			target_compile_options(VitaOALNonBlockingPolicyTest PRIVATE
				-Wall -Wextra -Werror -pedantic-errors)
		endif()
		add_test(NAME VitaOALNonBlockingPolicyTest
			COMMAND VitaOALNonBlockingPolicyTest)
	AddStandaloneTestTarget(VitaSoundStreamingPolicyTest
		${CMAKE_CURRENT_SOURCE_DIR}/tests/VitaSoundStreamingPolicyTest.cpp
	)
	target_compile_definitions(VitaSoundStreamingPolicyTest PRIVATE
		HPL2_LUX_HELP_FUNCS_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../amnesia/src/game/LuxHelpFuncs.cpp"
		HPL2_SOUND_ENTITY_DATA_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/sound/SoundEntityData.cpp"
		HPL2_SOUND_MANAGER_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/sources/resources/SoundManager.cpp")
	set_target_properties(VitaSoundStreamingPolicyTest PROPERTIES
		CXX_STANDARD 98
		CXX_STANDARD_REQUIRED YES
		CXX_EXTENSIONS NO)
	if(MSVC)
		target_compile_options(VitaSoundStreamingPolicyTest PRIVATE /W4 /WX)
	elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
		target_compile_options(VitaSoundStreamingPolicyTest PRIVATE
			-Wall -Wextra -Werror -pedantic-errors -fno-permissive)
	elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
		target_compile_options(VitaSoundStreamingPolicyTest PRIVATE
			-Wall -Wextra -Werror -pedantic-errors)
	endif()
	add_test(NAME VitaSoundStreamingPolicyTest
		COMMAND VitaSoundStreamingPolicyTest)
ENDIF()

IF(HPL2_ENABLE_VULKAN)
    AddStandaloneTestTarget(VulkanDeviceFeaturePolicyTest
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/VulkanDeviceFeaturePolicyTest.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/sources/impl/VulkanDeviceFeaturePolicy.cpp)
    AddStandaloneTestTarget(VulkanTextureCompressionTest
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/VulkanTextureCompressionTest.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/sources/impl/VulkanTextureCompression.cpp)
    AddTestTarget(VulkanShaderTranslatorTest
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/VulkanShaderTranslatorTest.cpp
    )
ENDIF()

add_subdirectory(../tests tests)
IF(HPL2_BUILD_TOOLS)
    add_subdirectory(../tools tools)
ENDIF()
