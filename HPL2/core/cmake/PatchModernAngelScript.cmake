if(NOT DEFINED HPL2_MODERN_ANGELSCRIPT_SOURCE_DIR)
    message(FATAL_ERROR
        "HPL2_MODERN_ANGELSCRIPT_SOURCE_DIR was not provided")
endif()

set(_angelscript_config
    "${HPL2_MODERN_ANGELSCRIPT_SOURCE_DIR}/sdk/angelscript/source/as_config.h")
if(NOT EXISTS "${_angelscript_config}")
    message(FATAL_ERROR
        "AngelScript configuration header was not found: ${_angelscript_config}")
endif()

# AngelScript 2.35.1 recognizes Android ARM, x86, and MIPS, but omits the
# Android x86_64 ABI. The generic fallback consequently enables
# AS_MAX_PORTABILITY and rejects every native HPL2 function registration.
# This configuration is the x86_64 Android branch shipped by newer
# AngelScript releases.
string(CONCAT _old_android_x86_tail
    "\t\t#elif (defined(i386) || defined(__i386) || defined(__i386__)) && !defined(__LP64__)\n"
    "\t\t\t// Android Intel x86 (same config as Linux x86). Tested with Intel x86 Atom System Image.\n"
    "\n"
    "\t\t\t// Support native calling conventions on Intel 32bit CPU\n"
    "\t\t\t#define THISCALL_PASS_OBJECT_POINTER_ON_THE_STACK\n"
    "\t\t\t#define AS_X86\n"
    "\t\t\t#undef AS_NO_THISCALL_FUNCTOR_METHOD\n"
    "\t\t#elif defined(__mips__)")

string(CONCAT _new_android_x86_tail
    "\t\t#elif (defined(i386) || defined(__i386) || defined(__i386__)) && !defined(__LP64__)\n"
    "\t\t\t// Android Intel x86 (same config as Linux x86). Tested with Intel x86 Atom System Image.\n"
    "\n"
    "\t\t\t// Support native calling conventions on Intel 32bit CPU\n"
    "\t\t\t#define THISCALL_PASS_OBJECT_POINTER_ON_THE_STACK\n"
    "\t\t\t#define AS_X86\n"
    "\t\t\t#undef AS_NO_THISCALL_FUNCTOR_METHOD\n"
    "\t\t#elif defined(__LP64__) && !defined(__aarch64__)\n"
    "\t\t\t// Android Intel x86_64 uses the Linux x86_64 calling convention.\n"
    "\t\t\t#define AS_X64_GCC\n"
    "\t\t\t#undef AS_NO_THISCALL_FUNCTOR_METHOD\n"
    "\t\t\t#define HAS_128_BIT_PRIMITIVES\n"
    "\t\t\t#define SPLIT_OBJS_BY_MEMBER_TYPES\n"
    "\t\t\t#define AS_LARGE_OBJS_PASSED_BY_REF\n"
    "\t\t\t#define AS_LARGE_OBJ_MIN_SIZE 5\n"
    "\t\t\t#undef STDCALL\n"
    "\t\t\t#define STDCALL\n"
    "\t\t#elif defined(__mips__)")

file(READ "${_angelscript_config}" _angelscript_config_contents)
string(FIND "${_angelscript_config_contents}" "${_new_android_x86_tail}"
    _new_android_x86_tail_position)
if(_new_android_x86_tail_position EQUAL -1)
    string(FIND "${_angelscript_config_contents}" "${_old_android_x86_tail}"
        _old_android_x86_tail_position)
    if(_old_android_x86_tail_position EQUAL -1)
        message(FATAL_ERROR
            "AngelScript's Android ABI block no longer matches the pinned source")
    endif()

    string(REPLACE "${_old_android_x86_tail}" "${_new_android_x86_tail}"
        _angelscript_config_contents "${_angelscript_config_contents}")
    file(WRITE "${_angelscript_config}" "${_angelscript_config_contents}")
endif()

# Fail during dependency population if the patch did not take effect. This is
# deliberately checked here instead of relying on a later runtime failure.
file(READ "${_angelscript_config}" _patched_angelscript_config_contents)
string(FIND "${_patched_angelscript_config_contents}"
    "#define AS_X64_GCC" _android_x64_define_position)
string(FIND "${_patched_angelscript_config_contents}"
    "Android Intel x86_64 uses the Linux x86_64 calling convention"
    _android_x64_comment_position)
if(_android_x64_define_position EQUAL -1 OR
   _android_x64_comment_position EQUAL -1)
    message(FATAL_ERROR "AngelScript's Android x86_64 patch was not applied")
endif()
