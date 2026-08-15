# OALWrapper predates 64-bit size_t checks and modern OpenAL Soft builds. Keep
# the extracted dependency untouched in version control while applying the two
# narrow portability fixes deterministically at configure time.

function(hpl2_patch_oalwrapper source_dir)
    set(ogg_sample "${source_dir}/sources/OAL_OggSample.cpp")
    if(NOT EXISTS "${ogg_sample}")
        message(FATAL_ERROR "OALWrapper source is missing: ${ogg_sample}")
    endif()

    file(READ "${ogg_sample}" ogg_contents)
    string(SHA256 ogg_original_hash "${ogg_contents}")
    set(ogg_old_includes [=[#include <cstdlib>
#include <string>
#include <cstring>]=])
    set(ogg_new_includes [=[#include <cstdlib>
#include <string>
#include <cstring>
#include <limits>]=])
    string(FIND "${ogg_contents}" "${ogg_new_includes}" ogg_include_patched)
    if(ogg_include_patched EQUAL -1)
        string(FIND "${ogg_contents}" "${ogg_old_includes}" ogg_include_old)
        if(ogg_include_old EQUAL -1)
            message(FATAL_ERROR "Unexpected OAL_OggSample.cpp include block")
        endif()
        string(REPLACE "${ogg_old_includes}" "${ogg_new_includes}"
            ogg_contents "${ogg_contents}")
    endif()

    set(ogg_old_memory_file
        "OAL_OggMemoryFile fakeFile = { (unsigned char*)apBuffer, aSize, 0 };")
    set(ogg_new_memory_file [=[if(aSize > static_cast<size_t>(std::numeric_limits<ogg_int64_t>::max()))
	{
		mbStatus = false;
		return false;
	}

	OAL_OggMemoryFile fakeFile = {
		(unsigned char*)apBuffer, static_cast<ogg_int64_t>(aSize), 0 };]=])
    string(FIND "${ogg_contents}" "${ogg_new_memory_file}" ogg_memory_patched)
    if(ogg_memory_patched EQUAL -1)
        string(FIND "${ogg_contents}" "${ogg_old_memory_file}" ogg_memory_old)
        if(ogg_memory_old EQUAL -1)
            message(FATAL_ERROR "Unexpected OAL_OggSample.cpp memory-file initializer")
        endif()
        string(REPLACE "${ogg_old_memory_file}" "${ogg_new_memory_file}"
            ogg_contents "${ogg_contents}")
    endif()
	string(SHA256 ogg_patched_hash "${ogg_contents}")
	if(NOT ogg_original_hash STREQUAL ogg_patched_hash)
		file(WRITE "${ogg_sample}" "${ogg_contents}")
	endif()

	set(logger_source "${source_dir}/sources/OAL_LoggerObject.cpp")
	file(READ "${logger_source}" logger_contents)
	set(logger_old_home [=[string home = string(getenv("HOME"));
		wsTemp = String2WString(home);
		wsTemp.append(L"/").append(wsName);]=])
	set(logger_new_home [=[const char* pHome = getenv("HOME");
		if(pHome != NULL && pHome[0] != '\0')
		{
			wsTemp = String2WString(string(pHome));
			wsTemp.append(L"/");
		}
		wsTemp.append(wsName);]=])
	string(FIND "${logger_contents}" "${logger_new_home}" logger_home_patched)
	if(logger_home_patched EQUAL -1)
		string(FIND "${logger_contents}" "${logger_old_home}" logger_home_old)
		if(logger_home_old EQUAL -1)
			message(FATAL_ERROR "Unexpected OAL_LoggerObject.cpp HOME handling")
		endif()
		string(REPLACE "${logger_old_home}" "${logger_new_home}"
			logger_contents "${logger_contents}")
		file(WRITE "${logger_source}" "${logger_contents}")
	endif()

    # The legacy wrapper stores EFX entry points in global function-pointer
    # objects named exactly like the OpenAL API. Static OpenAL Soft exports the
    # real functions, so those object names collide at link time. Rename only
    # the wrapper's objects and uses; keep alGetProcAddress string names intact.
    file(GLOB efx_files LIST_DIRECTORIES false
        "${source_dir}/include/OALWrapper/*.h"
        "${source_dir}/sources/*.cpp")
    set(efx_symbols
        alGetAuxiliaryEffectSlotiv gpOALGetAuxiliaryEffectSlotiv
        alGetAuxiliaryEffectSlotfv gpOALGetAuxiliaryEffectSlotfv
        alGetAuxiliaryEffectSloti gpOALGetAuxiliaryEffectSloti
        alGetAuxiliaryEffectSlotf gpOALGetAuxiliaryEffectSlotf
        alDeleteAuxiliaryEffectSlots gpOALDeleteAuxiliaryEffectSlots
        alGenAuxiliaryEffectSlots gpOALGenAuxiliaryEffectSlots
        alIsAuxiliaryEffectSlot gpOALIsAuxiliaryEffectSlot
        alAuxiliaryEffectSlotiv gpOALAuxiliaryEffectSlotiv
        alAuxiliaryEffectSlotfv gpOALAuxiliaryEffectSlotfv
        alAuxiliaryEffectSloti gpOALAuxiliaryEffectSloti
        alAuxiliaryEffectSlotf gpOALAuxiliaryEffectSlotf
        alGetEffectiv gpOALGetEffectiv
        alGetEffectfv gpOALGetEffectfv
        alGetEffecti gpOALGetEffecti
        alGetEffectf gpOALGetEffectf
        alDeleteEffects gpOALDeleteEffects
        alGenEffects gpOALGenEffects
        alIsEffect gpOALIsEffect
        alEffectiv gpOALEffectiv
        alEffectfv gpOALEffectfv
        alEffecti gpOALEffecti
        alEffectf gpOALEffectf
        alGetFilteriv gpOALGetFilteriv
        alGetFilterfv gpOALGetFilterfv
        alGetFilteri gpOALGetFilteri
        alGetFilterf gpOALGetFilterf
        alDeleteFilters gpOALDeleteFilters
        alGenFilters gpOALGenFilters
        alIsFilter gpOALIsFilter
        alFilteriv gpOALFilteriv
        alFilterfv gpOALFilterfv
        alFilteri gpOALFilteri
        alFilterf gpOALFilterf)

    foreach(efx_file IN LISTS efx_files)
        if(NOT EXISTS "${efx_file}")
            message(FATAL_ERROR "OALWrapper EFX source is missing: ${efx_file}")
        endif()
        file(READ "${efx_file}" efx_contents)
		string(SHA256 efx_original_hash "${efx_contents}")

        set(symbol_index 0)
        list(LENGTH efx_symbols symbol_count)
		while(symbol_index LESS symbol_count)
			list(GET efx_symbols ${symbol_index} old_symbol)
			math(EXPR new_index "${symbol_index} + 1")
			list(GET efx_symbols ${new_index} new_symbol)
			# Repair a tree produced by an older overlapping replacement pass,
			# then protect every runtime lookup before changing any C++ tokens.
			string(REPLACE "\"${new_symbol}\"" "\"${old_symbol}\""
				efx_contents "${efx_contents}")
			string(REPLACE "\"${old_symbol}\""
				"\"@HPL2_EFX_STRING_${symbol_index}@\""
				efx_contents "${efx_contents}")
            math(EXPR symbol_index "${symbol_index} + 2")
        endwhile()

        set(symbol_index 0)
        while(symbol_index LESS symbol_count)
            list(GET efx_symbols ${symbol_index} old_symbol)
            math(EXPR new_index "${symbol_index} + 1")
			list(GET efx_symbols ${new_index} new_symbol)
			string(REPLACE "${old_symbol}" "${new_symbol}"
				efx_contents "${efx_contents}")
			math(EXPR symbol_index "${symbol_index} + 2")
		endwhile()

		set(symbol_index 0)
		while(symbol_index LESS symbol_count)
			list(GET efx_symbols ${symbol_index} old_symbol)
			string(REPLACE "\"@HPL2_EFX_STRING_${symbol_index}@\""
				"\"${old_symbol}\"" efx_contents "${efx_contents}")
			math(EXPR symbol_index "${symbol_index} + 2")
		endwhile()
		string(SHA256 efx_patched_hash "${efx_contents}")
		if(NOT efx_original_hash STREQUAL efx_patched_hash)
			file(WRITE "${efx_file}" "${efx_contents}")
		endif()
	endforeach()

	file(READ "${source_dir}/include/OALWrapper/OAL_Types.h" efx_header)
	file(READ "${source_dir}/sources/OAL_EFXManager.cpp" efx_manager)
	if(NOT efx_header MATCHES "gpOALGenEffects" OR
	   NOT efx_manager MATCHES "LPALGENEFFECTS gpOALGenEffects")
		message(FATAL_ERROR "OALWrapper EFX symbol patch validation failed")
	endif()
	set(symbol_index 0)
	while(symbol_index LESS symbol_count)
		list(GET efx_symbols ${symbol_index} old_symbol)
		math(EXPR new_index "${symbol_index} + 1")
		list(GET efx_symbols ${new_index} new_symbol)
		string(FIND "${efx_manager}" "\"${old_symbol}\"" old_lookup)
		string(FIND "${efx_manager}" "\"${new_symbol}\"" renamed_lookup)
		if(old_lookup EQUAL -1 OR NOT renamed_lookup EQUAL -1)
			message(FATAL_ERROR
				"OALWrapper EFX lookup validation failed for ${old_symbol}")
		endif()
		math(EXPR symbol_index "${symbol_index} + 2")
	endwhile()
endfunction()
