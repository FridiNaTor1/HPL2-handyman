if(NOT DEFINED HPL2_LEGACY_SOURCE_DIR)
    message(FATAL_ERROR "HPL2_LEGACY_SOURCE_DIR was not provided")
endif()

set(_newton_types
    "${HPL2_LEGACY_SOURCE_DIR}/external/Newton/core/dgTypes.cpp")
if(NOT EXISTS "${_newton_types}")
    message(FATAL_ERROR "Newton source was not found: ${_newton_types}")
endif()

file(READ "${_newton_types}" _newton_contents)
set(_old_guard "#if (defined (WIN32) || defined(_WIN32))")
set(_new_guard
    "#if (defined (WIN32) || defined(_WIN32)) && !defined(__MINGW32__)")

string(FIND "${_newton_contents}" "${_old_guard}" _old_guard_position)
if(NOT _old_guard_position EQUAL -1)
    string(REPLACE "${_old_guard}" "${_new_guard}"
        _newton_contents "${_newton_contents}")
    file(WRITE "${_newton_types}" "${_newton_contents}")
else()
    string(FIND "${_newton_contents}" "${_new_guard}" _new_guard_position)
    if(_new_guard_position EQUAL -1)
        message(FATAL_ERROR
            "Newton's MinGW CPU-detection guard no longer matches the pinned source")
    endif()
endif()
