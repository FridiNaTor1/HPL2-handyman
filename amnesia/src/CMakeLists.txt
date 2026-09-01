cmake_minimum_required(VERSION 3.16)
project(Lux)

# Register the standalone engine/game policy tests from this top-level build.
# Platform wrappers set BUILD_TESTING=OFF before including this project, so
# Vita and Android release packages do not gain host-only test targets.
include(CTest)

if(WIN32)
    add_compile_definitions(WIN32 _WINDOWS NOMINMAX)
    set(HPL2_BUILD_LAUNCHER_DEFAULT OFF)
elseif(ANDROID OR VITA)
    set(HPL2_BUILD_LAUNCHER_DEFAULT OFF)
else()
    set(HPL2_BUILD_LAUNCHER_DEFAULT ON)
endif()
option(HPL2_BUILD_LAUNCHER "Build the legacy graphical launcher" ${HPL2_BUILD_LAUNCHER_DEFAULT})

# The bundled OALWrapper still declares a pre-3.5 policy baseline. CMake 4
# accepts that legacy dependency when this compatibility floor is explicit.
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)

set(EXECUTABLE_OUTPUT_PATH ${CMAKE_CURRENT_BINARY_DIR})

OPTION(USERDIR_RESOURCES "Allow using local userdirectory resources" ON)

set(MACOSX_BUNDLE_COPYRIGHT "Copyright © 2010-2013 Frictional Games")

OPTION(IS_APPLE_64 "Apple build in 64 bits" OFF)

if(APPLE)
    if(NOT IS_APPLE_64)
        set(CMAKE_OSX_ARCHITECTURES "i386")
    endif()
endif()

# silence some annoying warnings
add_definitions(
    -Wno-switch
    -Wno-reorder
    -Wno-unused-variable
    -Wno-unused-function
)

add_subdirectory(../../HPL2/core core2)

if(USERDIR_RESOURCES)
    add_definitions(
        -DUSERDIR_RESOURCES
    )
endif()

set(VERSION "1.5.0")

add_subdirectory(game game)

if(HPL2_BUILD_LAUNCHER)
    if(APPLE)
        add_subdirectory(launcher-macosx launcher)
    else()
        add_subdirectory(launcher launcher)
    endif()
endif()

if(HPL2_BUILD_LAUNCHER)
    add_custom_target(GameRelease DEPENDS Amnesia Launcher)
else()
    add_custom_target(GameRelease DEPENDS Amnesia)
endif()
