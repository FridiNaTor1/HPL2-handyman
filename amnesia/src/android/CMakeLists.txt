cmake_minimum_required(VERSION 3.22.1)
project(AmnesiaAndroid LANGUAGES C CXX ASM)

if(NOT ANDROID)
    message(FATAL_ERROR "This entry point must be configured with the Android NDK toolchain")
endif()
if(ANDROID_PLATFORM_LEVEL LESS 33)
    message(FATAL_ERROR "The first Android port requires API 33 or newer")
endif()

message(STATUS "HPL2 Android native configuration: ${CMAKE_BUILD_TYPE}")

if(NOT DEFINED HPL2_ANDROID_SDL2_SOURCE OR
   NOT EXISTS "${HPL2_ANDROID_SDL2_SOURCE}/CMakeLists.txt")
    message(FATAL_ERROR
        "HPL2_ANDROID_SDL2_SOURCE must name the prepared SDL 2.32.10 source tree")
endif()

include(FetchContent)
include(ExternalProject)
find_package(Python3 COMPONENTS Interpreter REQUIRED)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)

function(hpl2_replace_dependency_text source_file old_text new_text)
    file(READ "${source_file}" source_contents)
    string(FIND "${source_contents}" "${old_text}" old_offset)
    if(old_offset EQUAL -1)
        string(FIND "${source_contents}" "${new_text}" new_offset)
        if(new_offset EQUAL -1)
            message(FATAL_ERROR
                "Pinned dependency changed unexpectedly: ${source_file}")
        endif()
        return()
    endif()
    string(REPLACE "${old_text}" "${new_text}" source_contents
        "${source_contents}")
    file(WRITE "${source_file}" "${source_contents}")
endfunction()

# SDL owns the Android Activity/JNI lifecycle and must remain a shared library.
set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)
set(SDL_TEST OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${HPL2_ANDROID_SDL2_SOURCE}" sdl EXCLUDE_FROM_ALL)

# Ogg 1.3.6
set(INSTALL_DOCS OFF CACHE BOOL "" FORCE)
set(INSTALL_PKG_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
set(INSTALL_CMAKE_PACKAGE_MODULE ON CACHE BOOL "" FORCE)
FetchContent_Declare(hpl2_ogg
    URL "https://downloads.xiph.org/releases/ogg/libogg-1.3.6.tar.xz"
    URL_HASH "SHA256=5c8253428e181840cd20d41f3ca16557a9cc04bad4a3d04cce84808677fa1061")
FetchContent_MakeAvailable(hpl2_ogg)

# Vorbis 1.3.7 ships a FindOgg module which deliberately takes precedence over
# Ogg's generated config package. Point that module at the in-tree target and
# headers so cross configuration never searches the host filesystem.
set(Ogg_DIR "${hpl2_ogg_BINARY_DIR}" CACHE PATH "" FORCE)
set(OGG_LIBRARY "Ogg::ogg" CACHE STRING "In-tree Ogg target" FORCE)
set(OGG_INCLUDE_DIR "${hpl2_ogg_SOURCE_DIR}/include"
    CACHE PATH "In-tree Ogg headers" FORCE)
FetchContent_Declare(hpl2_vorbis
    URL "https://downloads.xiph.org/releases/vorbis/libvorbis-1.3.7.tar.xz"
    URL_HASH "SHA256=b33cc4934322bcbf6efcbacf49e3ca01aadbea4114ec9589d1b1e9d20f72954b")
FetchContent_MakeAvailable(hpl2_vorbis)

# HPL only decodes Theora. Build the portable decoder sources directly so the
# Android build does not depend on Autotools or obsolete ARMv7 assembly.
FetchContent_Declare(hpl2_theora_source
    URL "https://downloads.xiph.org/releases/theora/libtheora-1.2.0.tar.xz"
    URL_HASH "SHA256=ebdf77a8f5c0a8f7a9e42323844fa09502b34eb1d1fece7b5f54da41fe2122ec"
    SOURCE_SUBDIR hpl2-source-only)
FetchContent_MakeAvailable(hpl2_theora_source)
add_library(hpl2_theora STATIC
    "${hpl2_theora_source_SOURCE_DIR}/lib/apiwrapper.c"
    "${hpl2_theora_source_SOURCE_DIR}/lib/bitpack.c"
    "${hpl2_theora_source_SOURCE_DIR}/lib/decapiwrapper.c"
    "${hpl2_theora_source_SOURCE_DIR}/lib/decinfo.c"
    "${hpl2_theora_source_SOURCE_DIR}/lib/decode.c"
    "${hpl2_theora_source_SOURCE_DIR}/lib/dequant.c"
    "${hpl2_theora_source_SOURCE_DIR}/lib/fragment.c"
    "${hpl2_theora_source_SOURCE_DIR}/lib/huffdec.c"
    "${hpl2_theora_source_SOURCE_DIR}/lib/idct.c"
    "${hpl2_theora_source_SOURCE_DIR}/lib/info.c"
    "${hpl2_theora_source_SOURCE_DIR}/lib/internal.c"
    "${hpl2_theora_source_SOURCE_DIR}/lib/quant.c"
    "${hpl2_theora_source_SOURCE_DIR}/lib/state.c")
target_include_directories(hpl2_theora PUBLIC
    "${hpl2_theora_source_SOURCE_DIR}/include")
target_link_libraries(hpl2_theora PUBLIC Ogg::ogg)

# OpenAL Soft 1.24.3 uses Android's OpenSL ES backend.
set(LIBTYPE STATIC CACHE STRING "" FORCE)
set(ALSOFT_UTILS OFF CACHE BOOL "" FORCE)
set(ALSOFT_EXAMPLES OFF CACHE BOOL "" FORCE)
set(ALSOFT_TESTS OFF CACHE BOOL "" FORCE)
set(ALSOFT_INSTALL OFF CACHE BOOL "" FORCE)
set(ALSOFT_UPDATE_BUILD_VERSION OFF CACHE BOOL "" FORCE)
set(ALSOFT_BACKEND_OBOE OFF CACHE BOOL "" FORCE)
set(ALSOFT_BACKEND_OPENSL ON CACHE BOOL "" FORCE)
set(ALSOFT_EMBED_HRTF_DATA OFF CACHE BOOL "" FORCE)
FetchContent_Declare(hpl2_openal
    URL "https://github.com/kcat/openal-soft/archive/refs/tags/1.24.3.tar.gz"
    URL_HASH "SHA256=7e1fecdeb45e7f78722b776c5cf30bd33934b961d7fd2a11e0494e064cc631ce"
    SOURCE_SUBDIR hpl2-source-only)
FetchContent_MakeAvailable(hpl2_openal)
hpl2_replace_dependency_text(
    "${hpl2_openal_SOURCE_DIR}/CMakeLists.txt"
    "$<BUILD_LOCAL_INTERFACE:alsoft::fmt>"
    "$<BUILD_INTERFACE:alsoft::fmt>")
add_subdirectory("${hpl2_openal_SOURCE_DIR}" "${hpl2_openal_BINARY_DIR}"
    EXCLUDE_FROM_ALL)

# DevIL needs PNG and JPEG for the retail image set. Other optional codecs are
# intentionally absent from the mobile package.
set(PNG_SHARED OFF CACHE BOOL "" FORCE)
set(PNG_STATIC ON CACHE BOOL "" FORCE)
set(PNG_TESTS OFF CACHE BOOL "" FORCE)
set(PNG_TOOLS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(hpl2_png
    URL "https://download.sourceforge.net/libpng/libpng-1.6.50.tar.xz"
    URL_HASH "SHA256=4df396518620a7aa3651443e87d1b2862e4e88cad135a8b93423e01706232307")
FetchContent_MakeAvailable(hpl2_png)

set(ENABLE_SHARED OFF CACHE BOOL "" FORCE)
set(ENABLE_STATIC ON CACHE BOOL "" FORCE)
set(WITH_TURBOJPEG OFF CACHE BOOL "" FORCE)
set(WITH_TOOLS OFF CACHE BOOL "" FORCE)
set(WITH_TESTS OFF CACHE BOOL "" FORCE)
set(WITH_JAVA OFF CACHE BOOL "" FORCE)
FetchContent_Declare(hpl2_jpeg
    URL "https://github.com/libjpeg-turbo/libjpeg-turbo/archive/refs/tags/3.1.2.tar.gz"
    URL_HASH "SHA256=560f6338b547544c4f9721b18d8b87685d433ec78b3c644c70d77adad22c55e6"
    SOURCE_SUBDIR hpl2-source-only)
FetchContent_MakeAvailable(hpl2_jpeg)

# libjpeg-turbo intentionally rejects add_subdirectory integration. Keep its
# verified sources in FetchContent while configuring the library in an
# isolated build with the exact same NDK toolchain and ABI as the game.
set(HPL2_JPEG_BUILD_DIR "${CMAKE_CURRENT_BINARY_DIR}/hpl2-jpeg-build")
file(MAKE_DIRECTORY "${HPL2_JPEG_BUILD_DIR}")
ExternalProject_Add(hpl2_jpeg_project
    SOURCE_DIR "${hpl2_jpeg_SOURCE_DIR}"
    BINARY_DIR "${HPL2_JPEG_BUILD_DIR}"
    DOWNLOAD_COMMAND ""
    UPDATE_COMMAND ""
    CMAKE_ARGS
        "-DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}"
        "-DANDROID_ABI=${ANDROID_ABI}"
        "-DANDROID_PLATFORM=${ANDROID_PLATFORM}"
        "-DANDROID_STL=${ANDROID_STL}"
        "-DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
        "-DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}"
        "-DENABLE_SHARED=OFF"
        "-DENABLE_STATIC=ON"
        "-DWITH_TURBOJPEG=OFF"
        "-DWITH_TOOLS=OFF"
        "-DWITH_TESTS=OFF"
        "-DWITH_JAVA=OFF"
    BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --target jpeg-static
    INSTALL_COMMAND ""
    BUILD_BYPRODUCTS "${HPL2_JPEG_BUILD_DIR}/libjpeg.a")
add_library(jpeg-static STATIC IMPORTED GLOBAL)
set_target_properties(jpeg-static PROPERTIES
    IMPORTED_LOCATION "${HPL2_JPEG_BUILD_DIR}/libjpeg.a"
    INTERFACE_INCLUDE_DIRECTORIES
        "${hpl2_jpeg_SOURCE_DIR}/src;${HPL2_JPEG_BUILD_DIR}")
add_dependencies(jpeg-static hpl2_jpeg_project)

FetchContent_Declare(hpl2_devil_source
    URL "https://github.com/DentonW/DevIL/archive/refs/tags/v1.8.0.tar.gz"
    URL_HASH "SHA256=52129f247b26fcb5554643c9e6bbee75c4b9717735fdbf3c6ebff08cee38ad37"
    SOURCE_SUBDIR hpl2-source-only)
FetchContent_MakeAvailable(hpl2_devil_source)
file(GLOB HPL2_DEVIL_SOURCES CONFIGURE_DEPENDS
    "${hpl2_devil_source_SOURCE_DIR}/DevIL/src-IL/src/*.cpp")

# DevIL's source files include a configured private config.h. Generate it in
# the build tree so the immutable, hash-verified source tree is never edited.
set(WORDS_BIGENDIAN 0)
set(IL_NO_EXR 1)
set(IL_NO_JP2 1)
set(IL_NO_JPG 0)
set(IL_NO_LCMS 1)
set(IL_NO_MNG 1)
set(IL_NO_PNG 0)
set(IL_NO_TIF 1)
set(IL_NO_UTX 1)
set(IL_NO_WDP 1)
set(IL_USE_DXTC_NVIDIA 0)
set(IL_USE_DXTC_SQUISH 0)
set(HPL2_DEVIL_CONFIG_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/devil")
file(MAKE_DIRECTORY "${HPL2_DEVIL_CONFIG_DIR}")
configure_file(
    "${hpl2_devil_source_SOURCE_DIR}/DevIL/src-IL/include/config.h.cmake.in"
    "${HPL2_DEVIL_CONFIG_DIR}/config.h")
file(READ "${HPL2_DEVIL_CONFIG_DIR}/config.h" HPL2_DEVIL_CONFIG)
string(REPLACE "%IL_NO_WDP%" "1" HPL2_DEVIL_CONFIG "${HPL2_DEVIL_CONFIG}")
string(REPLACE "%IL_USE_DXTC_NVIDIA%" "0" HPL2_DEVIL_CONFIG "${HPL2_DEVIL_CONFIG}")
string(REPLACE "%IL_USE_DXTC_SQUISH%" "0" HPL2_DEVIL_CONFIG "${HPL2_DEVIL_CONFIG}")
file(WRITE "${HPL2_DEVIL_CONFIG_DIR}/config.h" "${HPL2_DEVIL_CONFIG}")

add_library(IL STATIC ${HPL2_DEVIL_SOURCES})
target_compile_definitions(IL PRIVATE IL_STATIC_LIB)
target_compile_options(IL PRIVATE -Wno-register)
target_include_directories(IL BEFORE
    PRIVATE "${HPL2_DEVIL_CONFIG_DIR}")
target_include_directories(IL
    PUBLIC "${hpl2_devil_source_SOURCE_DIR}/DevIL/include"
    PRIVATE "${hpl2_devil_source_SOURCE_DIR}/DevIL/src-IL/include")
target_link_libraries(IL PUBLIC png_static jpeg-static)

# Shaderc 2025.4 pins each Khronos dependency in its DEPS file. Populate those
# exact revisions once when FetchContent extracts the verified release archive.
set(SHADERC_SKIP_INSTALL ON CACHE BOOL "" FORCE)
set(SHADERC_SKIP_TESTS ON CACHE BOOL "" FORCE)
set(SHADERC_SKIP_EXAMPLES ON CACHE BOOL "" FORCE)
set(SHADERC_SKIP_EXECUTABLES ON CACHE BOOL "" FORCE)
set(SHADERC_SKIP_COPYRIGHT_CHECK ON CACHE BOOL "" FORCE)
set(SHADERC_ENABLE_WERROR_COMPILE OFF CACHE BOOL "" FORCE)
FetchContent_Declare(hpl2_shaderc
    URL "https://github.com/google/shaderc/archive/refs/tags/v2025.4.tar.gz"
    URL_HASH "SHA256=8a89fb6612ace8954470aae004623374a8fc8b7a34a4277bee5527173b064faf"
    SOURCE_SUBDIR hpl2-source-only
    PATCH_COMMAND
        "${Python3_EXECUTABLE}" <SOURCE_DIR>/utils/git-sync-deps)
FetchContent_MakeAvailable(hpl2_shaderc)
hpl2_replace_dependency_text(
    "${hpl2_shaderc_SOURCE_DIR}/third_party/CMakeLists.txt"
    [=[set(GLSLANG_ENABLE_INSTALL $<NOT:${SKIP_GLSLANG_INSTALL}>)]=]
    [=[if(SKIP_GLSLANG_INSTALL)
      set(GLSLANG_ENABLE_INSTALL OFF)
    else()
      set(GLSLANG_ENABLE_INSTALL ON)
    endif()]=])
add_subdirectory("${hpl2_shaderc_SOURCE_DIR}" "${hpl2_shaderc_BINARY_DIR}"
    EXCLUDE_FROM_ALL)

# Seed the legacy dependency find modules with targets built above.
set(OGG_LIBRARY Ogg::ogg)
set(OGG_INCLUDE_DIR "${hpl2_ogg_SOURCE_DIR}/include")
set(VORBIS_LIBRARY vorbis)
set(VORBIS_INCLUDE_DIR "${hpl2_vorbis_SOURCE_DIR}/include")
set(VORBISFILE_LIBRARY vorbisfile)
set(VORBISFILE_INCLUDE_DIR "${hpl2_vorbis_SOURCE_DIR}/include")
set(OPENAL_LIBRARY OpenAL)
set(OPENAL_INCLUDE_DIR "${hpl2_openal_SOURCE_DIR}/include")
set(THEORA_LIBRARY hpl2_theora)
set(HPL2_DEVIL_INCLUDE_DIR "${hpl2_devil_source_SOURCE_DIR}/DevIL/include")
set(DEVIL_LIBRARY IL)

set(HPL2_SHADERC_INCLUDE_DIR "${hpl2_shaderc_SOURCE_DIR}/libshaderc/include")
set(HPL2_ANDROID_SHADERC_TARGET shaderc_combined)

get_filename_component(HPL2_REPOSITORY_ROOT
    "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
add_subdirectory("${HPL2_REPOSITORY_ROOT}/amnesia/src" amnesia)

# SDLActivity loads these two shared objects in order.
add_dependencies(Amnesia SDL2)
