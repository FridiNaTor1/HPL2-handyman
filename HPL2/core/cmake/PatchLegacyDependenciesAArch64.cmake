if(NOT DEFINED HPL2_LEGACY_SOURCE_DIR)
    message(FATAL_ERROR "HPL2_LEGACY_SOURCE_DIR was not provided")
endif()

set(_newton_types_header
    "${HPL2_LEGACY_SOURCE_DIR}/external/Newton/core/dgTypes.h")
set(_newton_types_source
    "${HPL2_LEGACY_SOURCE_DIR}/external/Newton/core/dgTypes.cpp")

foreach(_newton_file IN ITEMS "${_newton_types_header}" "${_newton_types_source}")
    if(NOT EXISTS "${_newton_file}")
        message(FATAL_ERROR "Newton source was not found: ${_newton_file}")
    endif()
endforeach()

# Newton 2.31 enables its x86 SSE implementation for every architecture except
# PowerPC. ARM64 uses the scalar implementation until Newton's SIMD layer is
# taught about NEON.
file(READ "${_newton_types_header}" _newton_header_contents)
set(_old_simd_guard
    "#if !(defined (__ppc__) || defined (__USE_DOUBLE_PRECISION__) || defined (_SCALAR_ARITHMETIC_ONLY))")
set(_new_simd_guard
    "#if !(defined (__ppc__) || defined (__aarch64__) || defined (__USE_DOUBLE_PRECISION__) || defined (_SCALAR_ARITHMETIC_ONLY))")

string(FIND "${_newton_header_contents}" "${_old_simd_guard}"
    _old_simd_guard_position)
if(NOT _old_simd_guard_position EQUAL -1)
    string(REPLACE "${_old_simd_guard}" "${_new_simd_guard}"
        _newton_header_contents "${_newton_header_contents}")
    file(WRITE "${_newton_types_header}" "${_newton_header_contents}")
else()
    string(FIND "${_newton_header_contents}" "${_new_simd_guard}"
        _new_simd_guard_position)
    if(_new_simd_guard_position EQUAL -1)
        message(FATAL_ERROR
            "Newton's SIMD guard no longer matches the pinned source")
    endif()
endif()

# The Linux CPU probe has only i386 and x86_64 implementations. Its two
# non-x86_64 branches contain 32-bit CPUID assembly and must not be selected on
# ARM64.
file(READ "${_newton_types_source}" _newton_source_contents)
set(_old_cpuid_guard "#ifndef __x86_64__")
set(_new_cpuid_guard "#if !defined(__x86_64__) && !defined(__aarch64__)")

string(REGEX MATCHALL "#ifndef __x86_64__" _old_cpuid_matches
    "${_newton_source_contents}")
list(LENGTH _old_cpuid_matches _old_cpuid_match_count)
string(REGEX MATCHALL
    "#if !defined\\(__x86_64__\\) && !defined\\(__aarch64__\\)"
    _new_cpuid_matches "${_newton_source_contents}")
list(LENGTH _new_cpuid_matches _new_cpuid_match_count)

if(_old_cpuid_match_count EQUAL 2 AND _new_cpuid_match_count EQUAL 0)
    string(REPLACE "${_old_cpuid_guard}" "${_new_cpuid_guard}"
        _newton_source_contents "${_newton_source_contents}")
    file(WRITE "${_newton_types_source}" "${_newton_source_contents}")
elseif(NOT (_old_cpuid_match_count EQUAL 0 AND
            _new_cpuid_match_count EQUAL 2))
    message(FATAL_ERROR
        "Newton's Linux CPUID guards no longer match the pinned source")
endif()
