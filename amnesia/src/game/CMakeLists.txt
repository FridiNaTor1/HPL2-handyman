cmake_minimum_required(VERSION 3.16)
project(Amnesia)

file(GLOB all_sources RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}
    *.cpp
    *.h
)
file(GLOB serial_source RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}
    LuxCopyProtection.cpp
    LuxKeyEntry.cpp
    ../serial_gen/SerialGenAlgo.cpp
)
list(REMOVE_ITEM all_sources ${serial_source})

if (APPLE)
    set(mac_assets
        Lux.icns
    )
    list(APPEND all_sources
        ${mac_assets}
    )
    set_source_files_properties(${mac_assets}
        PROPERTIES
            MACOSX_PACKAGE_LOCATION Resources
    )
endif()

set(compile_defs "")
set(demo_compile_defs "LUX_DEMO_VERSION")

option(USE_GAMEPAD "Enable gamepad support" ON)
if(USE_GAMEPAD)
	list(APPEND compile_defs USE_GAMEPAD)
	list(APPEND demo_compile_defs USE_GAMEPAD)
endif()
option(AMNESIA_WITH_SERIAL "Enable Serial Key Checking" OFF)
if(AMNESIA_WITH_SERIAL)
	list(APPEND compile_defs COPY_PROTECTION_ENABLED)
	set(full_sources ${all_sources} ${serial_source})
else()
	set(full_sources ${all_sources})
endif()


if(ANDROID)
    add_library(Amnesia SHARED ${full_sources})
    set_target_properties(Amnesia PROPERTIES OUTPUT_NAME main)
else()
    add_executable(Amnesia MACOSX_BUNDLE ${full_sources})
endif()
target_link_libraries(Amnesia HPL2)
set_target_properties(Amnesia PROPERTIES
	COMPILE_DEFINITIONS "${compile_defs}"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Game-Info.plist"
	MACOSX_BUNDLE_ICON_FILE "Lux.icns"
	MACOSX_BUNDLE_BUNDLE_VERSION ${VERSION}
	MACOSX_BUNDLE_SHORT_VERSION_STRING ${VERSION}
	MACOSX_BUNDLE_GUI_IDENTIFIER "com.frictionalgames.Amnesia"
	MACOSX_BUNDLE_DISPLAY_NAME "Amnesia"
    MACOSX_BUNDLE_BUNDLE_NAME "Amnesia: The Dark Descent"
)
if(WIN32)
    set_target_properties(Amnesia PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

IF(APPLE)
add_definitions(
    -DMAC_OS
)
ELSEIF(LINUX)
add_definitions(
    -DLINUX
)
ELSEIF(WIN32)
add_definitions(
    -DWIN32
    -D_WINDOWS
    -DNOMINMAX
)
ENDIF()
if(ANDROID)
    add_library(AmnesiaDemo SHARED EXCLUDE_FROM_ALL ${all_sources})
    set_target_properties(AmnesiaDemo PROPERTIES OUTPUT_NAME main-demo)
else()
    add_executable(AmnesiaDemo MACOSX_BUNDLE EXCLUDE_FROM_ALL ${all_sources})
endif()
target_link_libraries(AmnesiaDemo HPL2)
set_target_properties(AmnesiaDemo PROPERTIES
	COMPILE_DEFINITIONS "${demo_compile_defs}"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Game-Info.plist"
	MACOSX_BUNDLE_ICON_FILE "Lux.icns"
	MACOSX_BUNDLE_BUNDLE_VERSION ${VERSION}
	MACOSX_BUNDLE_SHORT_VERSION_STRING "${VERSION}-demo"
	MACOSX_BUNDLE_GUI_IDENTIFIER "com.frictionalgames.AmnesiaDemo"
    MACOSX_BUNDLE_BUNDLE_NAME "Amnesia: The Dark Descent"
)

add_executable(LuxPointerModalityTest EXCLUDE_FROM_ALL
	tests/LuxPointerModalityTest.cpp)
target_include_directories(LuxPointerModalityTest PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR})

add_executable(LuxTouchUseLatchTest EXCLUDE_FROM_ALL
	tests/LuxTouchUseLatchTest.cpp)
target_include_directories(LuxTouchUseLatchTest PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR})

add_executable(LuxTouchUiQueueTest EXCLUDE_FROM_ALL
	tests/LuxTouchUiQueueTest.cpp)
target_include_directories(LuxTouchUiQueueTest PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR})

add_executable(LuxImageTrailPolicyTest EXCLUDE_FROM_ALL
	tests/LuxImageTrailPolicyTest.cpp)
target_include_directories(LuxImageTrailPolicyTest PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}
	${CMAKE_CURRENT_SOURCE_DIR}/../../../HPL2/core/include)

add_executable(LuxJournalTouchPolicyTest EXCLUDE_FROM_ALL
	tests/LuxJournalTouchPolicyTest.cpp)
target_include_directories(LuxJournalTouchPolicyTest PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR})

add_executable(LuxTouchFocusIconPolicyTest EXCLUDE_FROM_ALL
	tests/LuxTouchFocusIconPolicyTest.cpp)
target_include_directories(LuxTouchFocusIconPolicyTest PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR})

add_executable(LuxTouchGameplayPolicyTest EXCLUDE_FROM_ALL
	tests/LuxTouchGameplayPolicyTest.cpp)
target_include_directories(LuxTouchGameplayPolicyTest PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME LuxTouchGameplayPolicyTest COMMAND LuxTouchGameplayPolicyTest)

add_executable(LuxMainMenuMobilePolicyTest EXCLUDE_FROM_ALL
	tests/LuxMainMenuMobilePolicyTest.cpp)
target_include_directories(LuxMainMenuMobilePolicyTest PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME LuxMainMenuMobilePolicyTest COMMAND LuxMainMenuMobilePolicyTest)

IF(APPLE)
	PostBuildMacBundle(Amnesia "${HPL2_FRAMEWORKS}" "${HPL2_LIBRARIES}")
	PostBuildMacBundle(AmnesiaDemo "${HPL2_FRAMEWORKS}" "${HPL2_LIBRARIES}")
	install(TARGETS Amnesia
		RUNTIME DESTINATION "${CMAKE_CURRENT_SOURCE_DIR}/../../redist"
		BUNDLE DESTINATION "${CMAKE_CURRENT_SOURCE_DIR}/../../redist"
	)
ENDIF()

# vim: noet ts=4:
