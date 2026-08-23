if(NOT DEFINED HPL2_MODERN_ANGELSCRIPT_SOURCE_DIR)
    message(FATAL_ERROR
        "HPL2_MODERN_ANGELSCRIPT_SOURCE_DIR was not provided")
endif()
if(NOT DEFINED HPL2_MODERN_ANGELSCRIPT_TARGET)
    message(FATAL_ERROR
        "HPL2_MODERN_ANGELSCRIPT_TARGET was not provided")
endif()

set(_angelscript_compiler
    "${HPL2_MODERN_ANGELSCRIPT_SOURCE_DIR}/sdk/angelscript/source/as_compiler.cpp")
if(NOT EXISTS "${_angelscript_compiler}")
    message(FATAL_ERROR
        "AngelScript compiler source was not found: ${_angelscript_compiler}")
endif()

# AngelScript 2.19 chose the true expression's type when the two arms of a
# conditional expression had equally ranked conversions. AngelScript 2.35.1
# deliberately reports that case as ambiguous. Old HPL scripts rely on the
# former behaviour for int/uint expressions, so restore only that exact case:
# equal-cost, opposite-signed, 32-bit integer arms are resolved left-to-right.
file(READ "${_angelscript_compiler}" _angelscript_compiler_contents)
string(CONCAT _old_conditional_ambiguity_tail
    "\t\t\t\t// If the cost for conversion is the same in both directions we have an ambigious situation, \n"
    "\t\t\t\t// which we do not resolve. In that case the script need to perform an explicit conversion")
string(CONCAT _new_conditional_ambiguity_tail
    "\t\t\t\t// HPL2 compatibility: AngelScript 2.19 resolved equally ranked\n"
    "\t\t\t\t// int/uint conditional arms to the true arm's type.\n"
    "\t\t\t\telse if (costAtoB == costBtoA && costAtoB == asCC_SIGNED_CONV &&\n"
    "\t\t\t\t\t((le.type.dataType.GetTokenType() == ttInt &&\n"
    "\t\t\t\t\t  re.type.dataType.GetTokenType() == ttUInt) ||\n"
    "\t\t\t\t\t (le.type.dataType.GetTokenType() == ttUInt &&\n"
    "\t\t\t\t\t  re.type.dataType.GetTokenType() == ttInt)))\n"
    "\t\t\t\t{\n"
    "\t\t\t\t\tDereference(&re, true);\n"
    "\t\t\t\t\tImplicitConversion(&re, le.type.dataType, cexpr->next->next, asIC_IMPLICIT_CONV, true);\n"
    "\t\t\t\t}\n"
    "\n"
    "\t\t\t\t// Other equally ranked conversions remain ambiguous and require\n"
    "\t\t\t\t// an explicit conversion, as in unmodified AngelScript 2.35.1.")

string(FIND "${_angelscript_compiler_contents}"
    "${_new_conditional_ambiguity_tail}" _new_conditional_compat_position)
if(_new_conditional_compat_position EQUAL -1)
    string(FIND "${_angelscript_compiler_contents}"
        "${_old_conditional_ambiguity_tail}" _old_conditional_compat_position)
    if(_old_conditional_compat_position EQUAL -1)
        message(FATAL_ERROR
            "AngelScript's conditional conversion block no longer matches the pinned source")
    endif()
    string(REPLACE
        "${_old_conditional_ambiguity_tail}"
        "${_new_conditional_ambiguity_tail}"
        _angelscript_compiler_contents "${_angelscript_compiler_contents}")
    file(WRITE "${_angelscript_compiler}" "${_angelscript_compiler_contents}")
endif()

file(READ "${_angelscript_compiler}" _patched_angelscript_compiler_contents)
string(FIND "${_patched_angelscript_compiler_contents}"
    "HPL2 compatibility: AngelScript 2.19 resolved equally ranked"
    _conditional_compat_marker_position)
if(_conditional_compat_marker_position EQUAL -1)
    message(FATAL_ERROR
        "AngelScript's HPL2 conditional conversion patch was not applied")
endif()

set(_angelscript_config
    "${HPL2_MODERN_ANGELSCRIPT_SOURCE_DIR}/sdk/angelscript/source/as_config.h")
if(NOT EXISTS "${_angelscript_config}")
    message(FATAL_ERROR
        "AngelScript configuration header was not found: ${_angelscript_config}")
endif()

file(READ "${_angelscript_config}" _angelscript_config_contents)

if(HPL2_MODERN_ANGELSCRIPT_TARGET STREQUAL "ANDROID")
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

    # Fail during dependency population if the patch did not take effect. This
    # is deliberately checked here instead of relying on a runtime failure.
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
elseif(HPL2_MODERN_ANGELSCRIPT_TARGET STREQUAL "VITA")
    # The upstream Vita branch is restricted to Sony's SNC compiler. VitaSDK
    # uses GCC with the hard-float AAPCS ABI, so upstream's GNU target detector
    # otherwise falls through to AS_MAX_PORTABILITY. HPL2 registers its game
    # callbacks with native calling conventions, which portability mode rejects.
    string(CONCAT _old_vita_gnu_target
        "\t// WII U\n"
        "\t#if defined(__ghs__)")
    string(CONCAT _new_vita_gnu_target
        "\t// PlayStation Vita with VitaSDK's GCC hard-float AAPCS toolchain\n"
        "\t#if defined(__psp2__)\n"
        "\t\t#define AS_PSVITA\n"
        "\t\t#define AS_ARM\n"
        "\t\t#define AS_NO_EXCEPTIONS\n"
        "\t\t#undef GNU_STYLE_VIRTUAL_METHOD\n"
        "\t\t#undef AS_NO_THISCALL_FUNCTOR_METHOD\n"
        "\t\t#undef STDCALL\n"
        "\t\t#define STDCALL\n"
        "\n"
        "\t\t#define CDECL_RETURN_SIMPLE_IN_MEMORY\n"
        "\t\t#define STDCALL_RETURN_SIMPLE_IN_MEMORY\n"
        "\t\t#define THISCALL_RETURN_SIMPLE_IN_MEMORY\n"
        "\t\t#undef THISCALL_RETURN_SIMPLE_IN_MEMORY_MIN_SIZE\n"
        "\t\t#undef CDECL_RETURN_SIMPLE_IN_MEMORY_MIN_SIZE\n"
        "\t\t#undef STDCALL_RETURN_SIMPLE_IN_MEMORY_MIN_SIZE\n"
        "\t\t#define THISCALL_RETURN_SIMPLE_IN_MEMORY_MIN_SIZE 2\n"
        "\t\t#define CDECL_RETURN_SIMPLE_IN_MEMORY_MIN_SIZE 2\n"
        "\t\t#define STDCALL_RETURN_SIMPLE_IN_MEMORY_MIN_SIZE 2\n"
        "\n"
        "\t\t#undef COMPLEX_MASK\n"
        "\t\t#define COMPLEX_MASK (asOBJ_APP_CLASS_DESTRUCTOR | asOBJ_APP_CLASS_COPY_CONSTRUCTOR | asOBJ_APP_ARRAY)\n"
        "\t\t#undef COMPLEX_RETURN_MASK\n"
        "\t\t#define COMPLEX_RETURN_MASK (asOBJ_APP_CLASS_DESTRUCTOR | asOBJ_APP_CLASS_COPY_CONSTRUCTOR | asOBJ_APP_ARRAY)\n"
        "\t// WII U\n"
        "\t#elif defined(__ghs__)")

    # Earlier Vita-port build trees may already contain the same target block
    # without the Thumb member-function correction. Accept that exact form as
    # an upgrade source so rerunning CMake remains deterministic and does not
    # require deleting the populated dependency tree.
    string(REPLACE "\t\t#undef GNU_STYLE_VIRTUAL_METHOD\n" ""
        _vita_gnu_target_without_thumb_method_fix
        "${_new_vita_gnu_target}")

    string(FIND "${_angelscript_config_contents}" "${_new_vita_gnu_target}"
        _new_vita_gnu_target_position)
    if(_new_vita_gnu_target_position EQUAL -1)
        string(FIND "${_angelscript_config_contents}"
            "${_vita_gnu_target_without_thumb_method_fix}"
            _vita_gnu_target_without_thumb_method_fix_position)
        if(NOT _vita_gnu_target_without_thumb_method_fix_position EQUAL -1)
            string(REPLACE "${_vita_gnu_target_without_thumb_method_fix}"
                "${_new_vita_gnu_target}"
                _angelscript_config_contents "${_angelscript_config_contents}")
        else()
            string(FIND "${_angelscript_config_contents}" "${_old_vita_gnu_target}"
                _old_vita_gnu_target_position)
            if(_old_vita_gnu_target_position EQUAL -1)
                message(FATAL_ERROR
                    "AngelScript's GNU target block no longer matches the pinned source")
            endif()
            string(REPLACE "${_old_vita_gnu_target}" "${_new_vita_gnu_target}"
                _angelscript_config_contents "${_angelscript_config_contents}")
        endif()
        file(WRITE "${_angelscript_config}" "${_angelscript_config_contents}")
    endif()

    set(_angelscript_arm_assembly
        "${HPL2_MODERN_ANGELSCRIPT_SOURCE_DIR}/sdk/angelscript/source/as_callfunc_arm_gcc.S")
    if(NOT EXISTS "${_angelscript_arm_assembly}")
        message(FATAL_ERROR
            "AngelScript ARM assembly was not found: ${_angelscript_arm_assembly}")
    endif()
    file(READ "${_angelscript_arm_assembly}" _angelscript_arm_contents)
    set(_old_arm_softfp_condition
        "#if !defined(__linux__) || defined(__ANDROID__) || defined(ANDROID) || defined(__SOFTFP__) || defined(__ARM_PCS)")
    set(_new_arm_softfp_condition
        "#if (!defined(__linux__) && !defined(__psp2__)) || defined(__ANDROID__) || defined(ANDROID) || defined(__SOFTFP__) || defined(__ARM_PCS)")
    set(_old_arm_hardfp_condition
        "#elif defined(__linux__) && !defined(__SOFTFP__) && !defined(__ARM_PCS)")
    set(_new_arm_hardfp_condition
        "#elif (defined(__linux__) || defined(__psp2__)) && !defined(__SOFTFP__) && !defined(__ARM_PCS)")
    string(FIND "${_angelscript_arm_contents}" "${_new_arm_softfp_condition}"
        _new_arm_softfp_position)
    if(_new_arm_softfp_position EQUAL -1)
        string(FIND "${_angelscript_arm_contents}" "${_old_arm_softfp_condition}"
            _old_arm_softfp_position)
        string(FIND "${_angelscript_arm_contents}" "${_old_arm_hardfp_condition}"
            _old_arm_hardfp_position)
        if(_old_arm_softfp_position EQUAL -1 OR _old_arm_hardfp_position EQUAL -1)
            message(FATAL_ERROR
                "AngelScript's ARM ABI dispatch no longer matches the pinned source")
        endif()
        string(REPLACE "${_old_arm_softfp_condition}" "${_new_arm_softfp_condition}"
            _angelscript_arm_contents "${_angelscript_arm_contents}")
        string(REPLACE "${_old_arm_hardfp_condition}" "${_new_arm_hardfp_condition}"
            _angelscript_arm_contents "${_angelscript_arm_contents}")
        file(WRITE "${_angelscript_arm_assembly}" "${_angelscript_arm_contents}")
    endif()

    file(READ "${_angelscript_config}" _patched_angelscript_config_contents)
    file(READ "${_angelscript_arm_assembly}" _patched_angelscript_arm_contents)
    string(FIND "${_patched_angelscript_config_contents}"
        "PlayStation Vita with VitaSDK's GCC hard-float AAPCS toolchain"
        _vita_gnu_comment_position)
    string(FIND "${_patched_angelscript_config_contents}"
        "#define AS_PSVITA" _vita_platform_define_position)
    string(FIND "${_patched_angelscript_config_contents}"
        "${_new_vita_gnu_target}" _vita_gnu_target_position)
    string(FIND "${_patched_angelscript_arm_contents}"
        "${_new_arm_hardfp_condition}" _vita_hardfp_position)
    if(_vita_gnu_comment_position EQUAL -1 OR
       _vita_platform_define_position EQUAL -1 OR
       _vita_gnu_target_position EQUAL -1 OR
       _vita_hardfp_position EQUAL -1)
        message(FATAL_ERROR "AngelScript's VitaSDK hard-float patch was not applied")
    endif()
elseif(NOT HPL2_MODERN_ANGELSCRIPT_TARGET STREQUAL "GENERIC")
    message(FATAL_ERROR
        "Unsupported HPL2_MODERN_ANGELSCRIPT_TARGET: ${HPL2_MODERN_ANGELSCRIPT_TARGET}")
endif()
