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
	# Normalize legacy line-end padding before matching so the deterministic
	# patch does not depend on whitespace left by a particular archive tool.
	string(REGEX REPLACE "[ \t]+\n" "\n" ogg_contents "${ogg_contents}")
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

	set(ogg_old_load [=[bool cOAL_OggSample::LoadOgg(OggVorbis_File& ovFileHandle)
{
	char *pPCMBuffer;
	bool bEOF = false;
	int lCurrent_section;
	long lDataSize = 0;

	// Get file info
	vorbis_info *viFileInfo = ov_info ( &ovFileHandle, -1 );
	mlChannels = viFileInfo->channels;
	mFormat = (mlChannels == 2)?AL_FORMAT_STEREO16:AL_FORMAT_MONO16;
	mlFrequency = viFileInfo->rate;
	mlSamples = (long) ov_pcm_total ( &ovFileHandle, -1 );
	mfTotalTime = ov_time_total( &ovFileHandle, -1 );

	// Reserve memory for 'mlChannels' channels of 'mlSamples' * 2 bytes of data each
	int lSizeInBytes = mlSamples * mlChannels * GetBytesPerSample();
	pPCMBuffer = (char *) malloc (lSizeInBytes);
	memset (pPCMBuffer, 0, lSizeInBytes);

	// Loop which loads chunks of decoded data into a buffer
	while(!bEOF)
	{
		long lChunkSize = ov_read ( &ovFileHandle			,
									pPCMBuffer + lDataSize	,
									STREAMING_BLOCK_SIZE	,
									SYS_ENDIANNESS			,
									2, 1, &lCurrent_section );

		if(lChunkSize == 0)
			bEOF = true;
		// If we get a negative value, then something went wrong. Clean up and set error status.
		else if(lChunkSize < 0)
		{
			free(pPCMBuffer);
			ov_clear(&ovFileHandle);
			// ov_clear closes the file handle for us
			mbStatus = false;
			return false;
		}
		else
			lDataSize += lChunkSize;
	}

	cOAL_Buffer* pBuffer = mvBuffers[0];
	if(lDataSize)
	{
		// If something went wrong, set error status. Clean up afterwards.
		mbStatus = pBuffer->Feed((ALvoid*)pPCMBuffer, lDataSize);
	}
	free(pPCMBuffer);
	ov_clear(&ovFileHandle);
	// ov_clear closes the file handle for us
	return true;
}]=])
	set(ogg_new_load [=[bool cOAL_OggSample::LoadOgg(OggVorbis_File& ovFileHandle)
{
	char *pPCMBuffer = NULL;
	bool bEOF = false;
	int lCurrent_section;
	long lDataSize = 0;

	// Get file info
	vorbis_info *viFileInfo = ov_info ( &ovFileHandle, -1 );
	const ogg_int64_t lSampleCount = ov_pcm_total ( &ovFileHandle, -1 );
	if(viFileInfo == NULL || viFileInfo->channels <= 0 || lSampleCount <= 0 ||
		lSampleCount > static_cast<ogg_int64_t>(
			std::numeric_limits<long>::max()))
	{
		ov_clear(&ovFileHandle);
		mbStatus = false;
		return false;
	}

	mlChannels = viFileInfo->channels;
	mFormat = (mlChannels == 2)?AL_FORMAT_STEREO16:AL_FORMAT_MONO16;
	mlFrequency = viFileInfo->rate;
	mlSamples = static_cast<long>(lSampleCount);
	mfTotalTime = ov_time_total( &ovFileHandle, -1 );

	// Reserve memory for 'mlChannels' channels of 'mlSamples' * 2 bytes of data each
	const size_t lSamples = static_cast<size_t>(lSampleCount);
	const size_t lChannels = static_cast<size_t>(mlChannels);
	const size_t lBytesPerSample = static_cast<size_t>(GetBytesPerSample());
	if(lSamples > std::numeric_limits<size_t>::max() / lChannels ||
		lSamples * lChannels >
			std::numeric_limits<size_t>::max() / lBytesPerSample)
	{
		ov_clear(&ovFileHandle);
		mbStatus = false;
		return false;
	}
	const size_t lSizeInBytes = lSamples * lChannels * lBytesPerSample;
	if(lSizeInBytes > static_cast<size_t>(std::numeric_limits<int>::max()))
	{
		ov_clear(&ovFileHandle);
		mbStatus = false;
		return false;
	}
	pPCMBuffer = (char *) malloc (lSizeInBytes);
	if(pPCMBuffer == NULL)
	{
		ov_clear(&ovFileHandle);
		mbStatus = false;
		return false;
	}

	// Loop which loads chunks of decoded data into a buffer
	while(!bEOF && lDataSize < static_cast<long>(lSizeInBytes))
	{
		const long lRemaining = static_cast<long>(lSizeInBytes) - lDataSize;
		const int lReadSize = lRemaining > STREAMING_BLOCK_SIZE ?
			STREAMING_BLOCK_SIZE : static_cast<int>(lRemaining);
		long lChunkSize = ov_read ( &ovFileHandle			,
									pPCMBuffer + lDataSize	,
									lReadSize				,
									SYS_ENDIANNESS			,
									2, 1, &lCurrent_section );

		if(lChunkSize == 0)
			bEOF = true;
		// If we get a negative value, then something went wrong. Clean up and set error status.
		else if(lChunkSize < 0)
		{
			free(pPCMBuffer);
			ov_clear(&ovFileHandle);
			// ov_clear closes the file handle for us
			mbStatus = false;
			return false;
		}
		else
			lDataSize += lChunkSize;
	}

	cOAL_Buffer* pBuffer = mvBuffers[0];
	if(lDataSize)
	{
		// If something went wrong, set error status. Clean up afterwards.
		mbStatus = pBuffer->Feed((ALvoid*)pPCMBuffer,
			static_cast<int>(lDataSize));
	}
	else
		mbStatus = false;
	free(pPCMBuffer);
	ov_clear(&ovFileHandle);
	// ov_clear closes the file handle for us
	return mbStatus;
}]=])
	string(FIND "${ogg_contents}" "${ogg_new_load}" ogg_load_patched)
	if(ogg_load_patched EQUAL -1)
		string(FIND "${ogg_contents}" "${ogg_old_load}" ogg_load_old)
		if(ogg_load_old EQUAL -1)
			message(FATAL_ERROR "Unexpected OAL_OggSample.cpp decode path")
		endif()
		string(REPLACE "${ogg_old_load}" "${ogg_new_load}"
			ogg_contents "${ogg_contents}")
	endif()
	string(SHA256 ogg_patched_hash "${ogg_contents}")
	if(NOT ogg_original_hash STREQUAL ogg_patched_hash)
		file(WRITE "${ogg_sample}" "${ogg_contents}")
	endif()
	string(FIND "${ogg_contents}" "if(pPCMBuffer == NULL)"
		ogg_allocation_guard)
	string(FIND "${ogg_contents}" "std::numeric_limits<size_t>::max()"
		ogg_size_guard)
	if(ogg_allocation_guard EQUAL -1 OR ogg_size_guard EQUAL -1)
		message(FATAL_ERROR "OALWrapper Ogg allocation patch validation failed")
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

	# Vita newlib does not implement the usual NULL-destination sizing form of
	# mbstowcs/wcstombs: with a non-zero count it writes through the NULL pointer.
	# OALWrapper invokes these helpers from a static logger initializer, before
	# hplMain. Use a locale-free UTF-8 codec on Vita so both engine-created wide
	# paths and SDL/narrow paths remain valid without consulting libc.
	set(helper_source "${source_dir}/sources/OAL_Helper.cpp")
	if(NOT EXISTS "${helper_source}")
		message(FATAL_ERROR "OALWrapper source is missing: ${helper_source}")
	endif()
	file(READ "${helper_source}" helper_contents)
	string(SHA256 helper_original_hash "${helper_contents}")
	set(helper_old_conversions [=[string WString2String(const wstring& asWString)
{
		string sTemp;
		size_t needed = wcstombs(NULL,&asWString[0],asWString.length());
		sTemp.resize(needed);
		wcstombs(&sTemp[0],&asWString[0],asWString.length());
		return sTemp;
}

wstring String2WString(const string& asString)
{
		wstring wsTemp;
		size_t needed = mbstowcs(NULL,&asString[0],asString.length());
		wsTemp.resize(needed);
		mbstowcs(&wsTemp[0],&asString[0],asString.length());
		return wsTemp;
}]=])
	# This was emitted by the first Vita preview patch. Accept it as an input so
	# reconfiguring that build tree upgrades it deterministically to the proper
	# UTF-8 codec below.
	set(helper_interim_conversions [=[string WString2String(const wstring& asWString)
{
#if defined(HPL2_VITA)
	string sTemp;
	sTemp.reserve(asWString.size());
	for(size_t i = 0; i < asWString.size(); ++i)
		sTemp.push_back(static_cast<char>(static_cast<unsigned char>(asWString[i])));
	return sTemp;
#else
	string sTemp;
	size_t needed = wcstombs(NULL,&asWString[0],asWString.length());
	sTemp.resize(needed);
	wcstombs(&sTemp[0],&asWString[0],asWString.length());
	return sTemp;
#endif
}

wstring String2WString(const string& asString)
{
#if defined(HPL2_VITA)
	wstring wsTemp;
	wsTemp.reserve(asString.size());
	for(size_t i = 0; i < asString.size(); ++i)
		wsTemp.push_back(static_cast<unsigned char>(asString[i]));
	return wsTemp;
#else
	wstring wsTemp;
	size_t needed = mbstowcs(NULL,&asString[0],asString.length());
	wsTemp.resize(needed);
	mbstowcs(&wsTemp[0],&asString[0],asString.length());
	return wsTemp;
#endif
}]=])
	set(helper_new_conversions [=[string WString2String(const wstring& asWString)
{
#if defined(HPL2_VITA) || defined(__vita__)
	string sTemp;
	sTemp.reserve(asWString.size());
	for(size_t i = 0; i < asWString.size(); ++i)
	{
		unsigned int lCodePoint = static_cast<unsigned int>(asWString[i]);
		if(lCodePoint > 0x10ffff ||
		   (lCodePoint >= 0xd800 && lCodePoint <= 0xdfff))
			lCodePoint = 0xfffd;

		if(lCodePoint <= 0x7f)
		{
			sTemp.push_back(static_cast<char>(lCodePoint));
		}
		else if(lCodePoint <= 0x7ff)
		{
			sTemp.push_back(static_cast<char>(0xc0 | (lCodePoint >> 6)));
			sTemp.push_back(static_cast<char>(0x80 | (lCodePoint & 0x3f)));
		}
		else if(lCodePoint <= 0xffff)
		{
			sTemp.push_back(static_cast<char>(0xe0 | (lCodePoint >> 12)));
			sTemp.push_back(static_cast<char>(0x80 | ((lCodePoint >> 6) & 0x3f)));
			sTemp.push_back(static_cast<char>(0x80 | (lCodePoint & 0x3f)));
		}
		else
		{
			sTemp.push_back(static_cast<char>(0xf0 | (lCodePoint >> 18)));
			sTemp.push_back(static_cast<char>(0x80 | ((lCodePoint >> 12) & 0x3f)));
			sTemp.push_back(static_cast<char>(0x80 | ((lCodePoint >> 6) & 0x3f)));
			sTemp.push_back(static_cast<char>(0x80 | (lCodePoint & 0x3f)));
		}
	}
	return sTemp;
#else
	string sTemp;
	size_t needed = wcstombs(NULL,&asWString[0],asWString.length());
	sTemp.resize(needed);
	wcstombs(&sTemp[0],&asWString[0],asWString.length());
	return sTemp;
#endif
}

wstring String2WString(const string& asString)
{
#if defined(HPL2_VITA) || defined(__vita__)
	wstring wsTemp;
	wsTemp.reserve(asString.size());
	const unsigned char* pBytes =
		reinterpret_cast<const unsigned char*>(asString.data());
	const size_t lSize = asString.size();
	size_t lPos = 0;
	while(lPos < lSize)
	{
		const unsigned char lLead = pBytes[lPos];
		unsigned int lCodePoint = 0;
		size_t lLength = 0;
		unsigned int lMinimum = 0;

		if(lLead <= 0x7f)
		{
			lCodePoint = lLead;
			lLength = 1;
		}
		else if(lLead >= 0xc0 && lLead <= 0xdf)
		{
			lCodePoint = lLead & 0x1f;
			lLength = 2;
			lMinimum = 0x80;
		}
		else if(lLead >= 0xe0 && lLead <= 0xef)
		{
			lCodePoint = lLead & 0x0f;
			lLength = 3;
			lMinimum = 0x800;
		}
		else if(lLead >= 0xf0 && lLead <= 0xf7)
		{
			lCodePoint = lLead & 0x07;
			lLength = 4;
			lMinimum = 0x10000;
		}
		else
		{
			wsTemp.push_back(static_cast<wchar_t>(0xfffd));
			++lPos;
			continue;
		}

		if(lPos + lLength > lSize)
		{
			wsTemp.push_back(static_cast<wchar_t>(0xfffd));
			++lPos;
			continue;
		}

		bool bValid = true;
		for(size_t i = 1; i < lLength; ++i)
		{
			if((pBytes[lPos + i] & 0xc0) != 0x80)
			{
				bValid = false;
				break;
			}
			lCodePoint = (lCodePoint << 6) | (pBytes[lPos + i] & 0x3f);
		}

		if(!bValid)
		{
			wsTemp.push_back(static_cast<wchar_t>(0xfffd));
			++lPos;
			continue;
		}

		if(lCodePoint < lMinimum || lCodePoint > 0x10ffff ||
		   (lCodePoint >= 0xd800 && lCodePoint <= 0xdfff))
			lCodePoint = 0xfffd;
		wsTemp.push_back(static_cast<wchar_t>(lCodePoint));
		lPos += lLength;
	}
	return wsTemp;
#else
	wstring wsTemp;
	size_t needed = mbstowcs(NULL,&asString[0],asString.length());
	wsTemp.resize(needed);
	mbstowcs(&wsTemp[0],&asString[0],asString.length());
	return wsTemp;
#endif
}]=])
	string(FIND "${helper_contents}" "${helper_new_conversions}"
		helper_conversions_patched)
	if(helper_conversions_patched EQUAL -1)
		set(helper_conversions_old -1)
		set(helper_conversions_interim -1)
		string(FIND "${helper_contents}" "${helper_interim_conversions}"
			helper_conversions_interim)
		if(NOT helper_conversions_interim EQUAL -1)
			set(helper_replaced_conversions "${helper_interim_conversions}")
		else()
			string(FIND "${helper_contents}" "${helper_old_conversions}"
				helper_conversions_old)
			set(helper_replaced_conversions "${helper_old_conversions}")
		endif()
		if(helper_conversions_interim EQUAL -1 AND
		   helper_conversions_old EQUAL -1)
			message(FATAL_ERROR "Unexpected OAL_Helper.cpp string conversions")
		endif()
		string(REPLACE "${helper_replaced_conversions}" "${helper_new_conversions}"
			helper_contents "${helper_contents}")
	endif()
	string(SHA256 helper_patched_hash "${helper_contents}")
	if(NOT helper_original_hash STREQUAL helper_patched_hash)
		file(WRITE "${helper_source}" "${helper_contents}")
	endif()
	string(FIND "${helper_contents}"
		"lCodePoint > 0x10ffff"
		helper_wide_conversion)
	string(FIND "${helper_contents}"
		"reinterpret_cast<const unsigned char*>(asString.data())"
		helper_narrow_conversion)
	if(helper_wide_conversion EQUAL -1 OR helper_narrow_conversion EQUAL -1)
		message(FATAL_ERROR "OALWrapper Vita conversion patch validation failed")
	endif()

	# A stream owns a decoded PCM block and a parallel list of OpenAL buffer IDs.
	# The legacy constructor dereferences both allocations unconditionally. On a
	# memory-constrained target that turns an ordinary allocation failure into a
	# NULL output pointer passed to the Vorbis decoder. Fail stream creation
	# cleanly instead; LoadStream already deletes a stream whose status is false.
	set(stream_source "${source_dir}/sources/OAL_Stream.cpp")
	if(NOT EXISTS "${stream_source}")
		message(FATAL_ERROR "OALWrapper source is missing: ${stream_source}")
	endif()
	file(READ "${stream_source}" stream_contents)
	string(SHA256 stream_original_hash "${stream_contents}")
	set(stream_old_constructor [=[cOAL_Stream::cOAL_Stream() : iOAL_AudioData(eOAL_AudioDataType_Stream, mlBufferCount), mpBoundSource(NULL)
{
	mpPCMBuffer = (char*)malloc(mlBufferSize*sizeof(char));
	mvOALBufferIDs = (ALuint*)malloc(mlBufferCount*sizeof(ALuint));
	for(int i=0;i<(int)mlBufferCount;++i)
		mvOALBufferIDs[i] = mvBuffers[i]->GetObjectID();

	mfProcessedBuffersTime = 0;
}]=])
	set(stream_new_constructor [=[cOAL_Stream::cOAL_Stream()
	: iOAL_AudioData(eOAL_AudioDataType_Stream, mlBufferCount),
	  mpBoundSource(NULL), mfProcessedBuffersTime(0), mpPCMBuffer(NULL),
	  mvOALBufferIDs(NULL)
{
	mpPCMBuffer = (char*)malloc(mlBufferSize*sizeof(char));
	mvOALBufferIDs = (ALuint*)malloc(mlBufferCount*sizeof(ALuint));
	if(mpPCMBuffer == NULL || mvOALBufferIDs == NULL)
	{
		free(mpPCMBuffer);
		free(mvOALBufferIDs);
		mpPCMBuffer = NULL;
		mvOALBufferIDs = NULL;
		mbStatus = false;
		return;
	}

	for(int i=0;i<(int)mlBufferCount;++i)
		mvOALBufferIDs[i] = mvBuffers[i]->GetObjectID();
}]=])
	string(FIND "${stream_contents}" "${stream_new_constructor}"
		stream_constructor_patched)
	if(stream_constructor_patched EQUAL -1)
		string(FIND "${stream_contents}" "${stream_old_constructor}"
			stream_constructor_old)
		if(stream_constructor_old EQUAL -1)
			message(FATAL_ERROR "Unexpected OAL_Stream.cpp constructor")
		endif()
		string(REPLACE "${stream_old_constructor}" "${stream_new_constructor}"
			stream_contents "${stream_contents}")
	endif()
	string(SHA256 stream_patched_hash "${stream_contents}")
	if(NOT stream_original_hash STREQUAL stream_patched_hash)
		file(WRITE "${stream_source}" "${stream_contents}")
	endif()
	string(FIND "${stream_contents}" "mpPCMBuffer == NULL || mvOALBufferIDs == NULL"
		stream_allocation_guard)
	string(FIND "${stream_contents}" "mbStatus = false;"
		stream_failure_status)
	if(stream_allocation_guard EQUAL -1 OR stream_failure_status EQUAL -1)
		message(FATAL_ERROR "OALWrapper stream allocation patch validation failed")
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

	# On Vita the streaming worker holds a source mutex while reading and
	# decoding the next Ogg block. The legacy IsPlaying path first takes that
	# mutex in GetSource to validate the packed handle, releases it, and then
	# takes it again for the status query. A storage or decode delay therefore
	# stalls the game thread. Keep desktop behavior unchanged, but let Vita
	# validate the handle and query status under one nonblocking lock. Apply the
	# same rule to eventual gain, pitch, position/velocity, priority, pause, and
	# loop changes;
	# the HPL channel retains failed updates and retries them on a later tick.
	# Contention is an unknown state and conservatively keeps the channel alive;
	# invalid and stale handles remain known stopped states. Binding and lifetime
	# teardown deliberately stay blocking; pause and loop state are eventual so
	# post-bind setup cannot race the newly activated streaming worker.
	set(source_header "${source_dir}/include/OALWrapper/OAL_Source.h")
	set(manager_header "${source_dir}/include/OALWrapper/OAL_SourceManager.h")
	set(playback_header "${source_dir}/include/OALWrapper/OAL_Playback.h")
	set(source_source "${source_dir}/sources/OAL_Source.cpp")
	set(manager_source "${source_dir}/sources/OAL_SourceManager.cpp")
	set(device_source "${source_dir}/sources/OAL_Device.cpp")
	set(playback_source "${source_dir}/sources/OAL_Playback.cpp")
	foreach(nonblocking_file IN ITEMS
		"${source_header}" "${manager_header}" "${playback_header}"
		"${source_source}"
		"${manager_source}" "${device_source}" "${playback_source}")
		if(NOT EXISTS "${nonblocking_file}")
			message(FATAL_ERROR
				"OALWrapper nonblocking source file is missing: ${nonblocking_file}")
		endif()
	endforeach()

	file(READ "${source_header}" source_header_contents)
	string(SHA256 source_header_original_hash "${source_header_contents}")
	set(source_header_old [=[	void Lock();
	void Unlock();]=])
	set(source_header_new [=[	void Lock();
	void Unlock();
#if defined(HPL2_VITA)
	bool TryLock();
#endif]=])
	string(FIND "${source_header_contents}" "${source_header_new}"
		source_header_patched)
	if(source_header_patched EQUAL -1)
		string(FIND "${source_header_contents}" "${source_header_old}"
			source_header_unpatched)
		if(source_header_unpatched EQUAL -1)
			message(FATAL_ERROR "Unexpected OAL_Source.h threading API")
		endif()
		string(REPLACE "${source_header_old}" "${source_header_new}"
			source_header_contents "${source_header_contents}")
	endif()
	string(SHA256 source_header_patched_hash "${source_header_contents}")
	if(NOT source_header_original_hash STREQUAL source_header_patched_hash)
		file(WRITE "${source_header}" "${source_header_contents}")
	endif()

	file(READ "${manager_header}" manager_header_contents)
	string(SHA256 manager_header_original_hash "${manager_header_contents}")
	set(manager_header_old [=[	cOAL_Source* GetAvailableSource ( unsigned int alPriority, int alNumOfVoices );]=])
	set(manager_header_interim [=[	cOAL_Source* GetAvailableSource ( unsigned int alPriority, int alNumOfVoices );
#if defined(HPL2_VITA)
	// Returns false when the state cannot be obtained without waiting. Invalid
	// and stale handles are known states and report not playing.
	bool TryGetSourcePlayingState(int alSourceHandle, bool& abPlaying);
#endif]=])
	set(manager_header_previous [=[	cOAL_Source* GetAvailableSource ( unsigned int alPriority, int alNumOfVoices );
#if defined(HPL2_VITA)
	// Returns a locked source only when its packed handle is current and the
	// streaming worker does not own it. The caller must Unlock() a non-null
	// result. Eventual state updates may be retried on a later engine tick.
	cOAL_Source* TryLockSourceForUpdate(int alSourceHandle);

	// Returns false when the state cannot be obtained without waiting. Invalid
	// and stale handles are known states and report not playing.
	bool TryGetSourcePlayingState(int alSourceHandle, bool& abPlaying);
#endif]=])
	set(manager_header_new [=[	cOAL_Source* GetAvailableSource ( unsigned int alPriority, int alNumOfVoices );
#if defined(HPL2_VITA)
	// Returns an available source with its mutex held, skipping sources that the
	// streaming worker currently owns. The caller must Unlock() a non-null result.
	cOAL_Source* TryLockAvailableSource(unsigned int alPriority,
		int alNumOfVoices);

	// Returns a locked source only when its packed handle is current and the
	// streaming worker does not own it. The caller must Unlock() a non-null
	// result. Eventual state updates may be retried on a later engine tick.
	cOAL_Source* TryLockSourceForUpdate(int alSourceHandle);

	// Returns false when the state cannot be obtained without waiting. Invalid
	// and stale handles are known states and report not playing.
	bool TryGetSourcePlayingState(int alSourceHandle, bool& abPlaying);
#endif]=])
	string(FIND "${manager_header_contents}" "${manager_header_new}"
		manager_header_patched)
	if(manager_header_patched EQUAL -1)
		string(FIND "${manager_header_contents}" "${manager_header_previous}"
			manager_header_previous_patched)
		if(NOT manager_header_previous_patched EQUAL -1)
			string(REPLACE "${manager_header_previous}" "${manager_header_new}"
				manager_header_contents "${manager_header_contents}")
		else()
			string(FIND "${manager_header_contents}" "${manager_header_interim}"
				manager_header_interim_patched)
			if(NOT manager_header_interim_patched EQUAL -1)
				string(REPLACE "${manager_header_interim}" "${manager_header_new}"
					manager_header_contents "${manager_header_contents}")
			else()
				string(FIND "${manager_header_contents}" "${manager_header_old}"
					manager_header_unpatched)
				if(manager_header_unpatched EQUAL -1)
					message(FATAL_ERROR "Unexpected OAL_SourceManager.h source API")
				endif()
				string(REPLACE "${manager_header_old}" "${manager_header_new}"
					manager_header_contents "${manager_header_contents}")
			endif()
		endif()
	endif()
	foreach(manager_header_api IN ITEMS
		"TryLockAvailableSource"
		"TryLockSourceForUpdate"
		"TryGetSourcePlayingState")
		string(REGEX MATCHALL
			"[A-Za-z_][A-Za-z0-9_:<>* ]*${manager_header_api}\\("
			manager_header_api_matches "${manager_header_contents}")
		list(LENGTH manager_header_api_matches manager_header_api_count)
		if(NOT manager_header_api_count EQUAL 1)
			message(FATAL_ERROR
				"OAL_SourceManager.h must contain exactly one ${manager_header_api} declaration")
		endif()
	endforeach()
	string(SHA256 manager_header_patched_hash "${manager_header_contents}")
	if(NOT manager_header_original_hash STREQUAL manager_header_patched_hash)
		file(WRITE "${manager_header}" "${manager_header_contents}")
	endif()

	file(READ "${source_source}" source_source_contents)
	string(SHA256 source_source_original_hash "${source_source_contents}")
	set(source_lock_old [=[void cOAL_Source::Lock()
{
	if(mpSourceManager->IsThreadAlive())
		SDL_LockMutex(mpSourceMutex);
}

void cOAL_Source::Unlock()
{
	if ( mpSourceManager->IsThreadAlive() )
		SDL_UnlockMutex(mpSourceMutex);
}]=])
	set(source_lock_interim [=[void cOAL_Source::Lock()
{
	if(mpSourceMutex)
		SDL_LockMutex(mpSourceMutex);
}

void cOAL_Source::Unlock()
{
	if(mpSourceMutex)
		SDL_UnlockMutex(mpSourceMutex);
}

#if defined(HPL2_VITA)
bool cOAL_Source::TryLock()
{
	if(mpSourceMutex == NULL)
		return true;

	return SDL_TryLockMutex(mpSourceMutex) == 0;
}
#endif]=])
	set(source_lock_new [=[void cOAL_Source::Lock()
{
#if defined(HPL2_VITA)
	if(mpSourceMutex)
#else
	if(mpSourceManager->IsThreadAlive())
#endif
		SDL_LockMutex(mpSourceMutex);
}

void cOAL_Source::Unlock()
{
#if defined(HPL2_VITA)
	if(mpSourceMutex)
#else
	if(mpSourceManager->IsThreadAlive())
#endif
		SDL_UnlockMutex(mpSourceMutex);
}

#if defined(HPL2_VITA)
bool cOAL_Source::TryLock()
{
	if(mpSourceMutex == NULL)
		return true;

	return SDL_TryLockMutex(mpSourceMutex) == 0;
}
#endif]=])
	string(FIND "${source_source_contents}" "${source_lock_new}"
		source_lock_patched)
	if(source_lock_patched EQUAL -1)
		string(FIND "${source_source_contents}" "${source_lock_interim}"
			source_lock_interim_patched)
		if(NOT source_lock_interim_patched EQUAL -1)
			string(REPLACE "${source_lock_interim}" "${source_lock_new}"
				source_source_contents "${source_source_contents}")
		else()
			string(FIND "${source_source_contents}" "${source_lock_old}"
				source_lock_unpatched)
			if(source_lock_unpatched EQUAL -1)
				message(FATAL_ERROR "Unexpected OAL_Source.cpp mutex implementation")
			endif()
			string(REPLACE "${source_lock_old}" "${source_lock_new}"
				source_source_contents "${source_source_contents}")
		endif()
	endif()
	string(SHA256 source_source_patched_hash "${source_source_contents}")
	if(NOT source_source_original_hash STREQUAL source_source_patched_hash)
		file(WRITE "${source_source}" "${source_source_contents}")
	endif()

	file(READ "${manager_source}" manager_source_contents)
	string(SHA256 manager_source_original_hash "${manager_source_contents}")
	set(manager_query_anchor [=[	return pSource;
}

//-----------------------------------------------------------------------------------]=])
	set(manager_query_interim [=[	return pSource;
}

#if defined(HPL2_VITA)
bool cOAL_SourceManager::TryGetSourcePlayingState(int alSourceHandle,
	bool& abPlaying)
{
	abPlaying = false;

	const int lHandleId = GetUnpackedSourceId(alSourceHandle);
	const int lHandleRefCount = GetUnpackedRefCount(alSourceHandle);
	if(lHandleId < 0 || lHandleId >= (int)mvSources.size())
		return true;

	cOAL_Source* pSource = mvSources[lHandleId];
	if(pSource->TryLock() == false)
		return false;

	if(lHandleRefCount == (int)pSource->GetRefCount())
	{
		const eOAL_SourceStatus eStatus = pSource->GetSourceStatus();
		abPlaying = eStatus != eOAL_SourceStatus_Free;
	}
	pSource->Unlock();
	return true;
}
#endif

//-----------------------------------------------------------------------------------]=])
	set(manager_query_previous [=[	return pSource;
}

#if defined(HPL2_VITA)
cOAL_Source* cOAL_SourceManager::TryLockSourceForUpdate(int alSourceHandle)
{
	const int lHandleId = GetUnpackedSourceId(alSourceHandle);
	const int lHandleRefCount = GetUnpackedRefCount(alSourceHandle);
	if(lHandleId < 0 || lHandleId >= (int)mvSources.size())
		return NULL;

	cOAL_Source* pSource = mvSources[lHandleId];
	if(pSource->TryLock() == false)
		return NULL;

	if(lHandleRefCount != (int)pSource->GetRefCount())
	{
		pSource->Unlock();
		return NULL;
	}
	return pSource;
}

bool cOAL_SourceManager::TryGetSourcePlayingState(int alSourceHandle,
	bool& abPlaying)
{
	abPlaying = false;

	const int lHandleId = GetUnpackedSourceId(alSourceHandle);
	const int lHandleRefCount = GetUnpackedRefCount(alSourceHandle);
	if(lHandleId < 0 || lHandleId >= (int)mvSources.size())
		return true;

	cOAL_Source* pSource = mvSources[lHandleId];
	if(pSource->TryLock() == false)
		return false;

	if(lHandleRefCount == (int)pSource->GetRefCount())
	{
		const eOAL_SourceStatus eStatus = pSource->GetSourceStatus();
		abPlaying = eStatus != eOAL_SourceStatus_Free;
	}
	pSource->Unlock();
	return true;
}
#endif

//-----------------------------------------------------------------------------------]=])
	set(manager_query_new [=[	return pSource;
}

#if defined(HPL2_VITA)
cOAL_Source* cOAL_SourceManager::TryLockAvailableSource(
	unsigned int alPriority, int alNumOfVoices)
{
	if(!mbManageVoices)
		alNumOfVoices = 1;

	// Voice reclamation is still priority based, but never wait behind a source
	// which the streaming worker owns while reading or decoding its next block.
	while(mlAvailableVoices < alNumOfVoices)
	{
		int lLowestPrioSource = -1;
		unsigned int lLowestPrio = alPriority;
		for(int i = 0; i < (int)mvSources.size(); ++i)
		{
			cOAL_Source* pCandidate = mvSources[i];
			if(pCandidate->TryLock() == false)
				continue;

			const unsigned int lPriority = pCandidate->GetPriority();
			if(lPriority < lLowestPrio)
			{
				lLowestPrio = lPriority;
				lLowestPrioSource = i;
			}
			pCandidate->Unlock();
		}

		if(lLowestPrioSource == -1)
			return NULL;

		cOAL_Source* pVictim = mvSources[lLowestPrioSource];
		if(pVictim->TryLock() == false)
			return NULL;

		// Revalidate after reacquiring the candidate. A natural stop or another
		// allocator may have changed the shared voice count and source priority.
		if(mlAvailableVoices >= alNumOfVoices)
		{
			pVictim->Unlock();
			break;
		}
		if(pVictim->GetPriority() >= alPriority)
		{
			pVictim->Unlock();
			return NULL;
		}

		pVictim->Stop();
		pVictim->IncRefCount();
		pVictim->Unlock();
	}

	if(mlAvailableVoices < alNumOfVoices)
		return NULL;

	// Keep the winning source locked so the streaming worker cannot claim it
	// between the availability check and BindData in cOAL_Device.
	for(int i = 0; i < (int)mvSources.size(); ++i)
	{
		cOAL_Source* pCandidate = mvSources[i];
		if(pCandidate->TryLock() == false)
			continue;
		if(pCandidate->GetSourceStatus() == eOAL_SourceStatus_Free)
			return pCandidate;
		pCandidate->Unlock();
	}

	return NULL;
}

cOAL_Source* cOAL_SourceManager::TryLockSourceForUpdate(int alSourceHandle)
{
	const int lHandleId = GetUnpackedSourceId(alSourceHandle);
	const int lHandleRefCount = GetUnpackedRefCount(alSourceHandle);
	if(lHandleId < 0 || lHandleId >= (int)mvSources.size())
		return NULL;

	cOAL_Source* pSource = mvSources[lHandleId];
	if(pSource->TryLock() == false)
		return NULL;

	if(lHandleRefCount != (int)pSource->GetRefCount())
	{
		pSource->Unlock();
		return NULL;
	}
	return pSource;
}

bool cOAL_SourceManager::TryGetSourcePlayingState(int alSourceHandle,
	bool& abPlaying)
{
	abPlaying = false;

	const int lHandleId = GetUnpackedSourceId(alSourceHandle);
	const int lHandleRefCount = GetUnpackedRefCount(alSourceHandle);
	if(lHandleId < 0 || lHandleId >= (int)mvSources.size())
		return true;

	cOAL_Source* pSource = mvSources[lHandleId];
	if(pSource->TryLock() == false)
		return false;

	if(lHandleRefCount == (int)pSource->GetRefCount())
	{
		const eOAL_SourceStatus eStatus = pSource->GetSourceStatus();
		abPlaying = eStatus != eOAL_SourceStatus_Free;
	}
	pSource->Unlock();
	return true;
}
#endif

//-----------------------------------------------------------------------------------]=])
	string(FIND "${manager_source_contents}" "TryGetSourcePlayingState"
		manager_query_patched)
	string(FIND "${manager_source_contents}" "TryLockSourceForUpdate"
		manager_update_patched)
	string(FIND "${manager_source_contents}" "TryLockAvailableSource"
		manager_allocation_patched)
	if(manager_allocation_patched EQUAL -1)
		if(NOT manager_update_patched EQUAL -1)
			string(FIND "${manager_source_contents}" "${manager_query_previous}"
				manager_query_previous_patched)
			if(manager_query_previous_patched EQUAL -1)
				message(FATAL_ERROR
					"Unexpected patched OAL_SourceManager.cpp update API")
			endif()
			string(REPLACE "${manager_query_previous}" "${manager_query_new}"
				manager_source_contents "${manager_source_contents}")
		elseif(NOT manager_query_patched EQUAL -1)
			string(FIND "${manager_source_contents}" "${manager_query_interim}"
				manager_query_interim_patched)
			if(manager_query_interim_patched EQUAL -1)
				message(FATAL_ERROR
					"Unexpected patched OAL_SourceManager.cpp query API")
			endif()
			string(REPLACE "${manager_query_interim}" "${manager_query_new}"
				manager_source_contents "${manager_source_contents}")
		else()
			string(FIND "${manager_source_contents}" "${manager_query_anchor}"
				manager_query_unpatched)
			if(manager_query_unpatched EQUAL -1)
				message(FATAL_ERROR "Unexpected OAL_SourceManager.cpp GetSource tail")
			endif()
			string(REPLACE "${manager_query_anchor}" "${manager_query_new}"
				manager_source_contents "${manager_source_contents}")
		endif()
	endif()
	string(SHA256 manager_source_patched_hash "${manager_source_contents}")
	if(NOT manager_source_original_hash STREQUAL manager_source_patched_hash)
		file(WRITE "${manager_source}" "${manager_source_contents}")
	endif()

	file(READ "${device_source}" device_source_contents)
	string(SHA256 device_source_original_hash "${device_source_contents}")
	string(REGEX REPLACE "[ \t]+\n" "\n" device_source_contents
		"${device_source_contents}")
	set(device_play_sample_old [=[int cOAL_Device::PlaySample( int alSource, cOAL_Sample *apSample, int alPriority, float afVolume, bool abStartPaused )
{
	if (apSample == NULL)
		return -1;

	cOAL_Source *pSource = NULL;
	if (alSource == OAL_FREE)
		pSource = mpSourceManager->GetAvailableSource( alPriority, apSample->GetChannels() );
	else
		pSource = mpSourceManager->GetSource(alSource,true);

	if (pSource == NULL)
		return -1;

	int lSourceHandle;

	pSource->Lock();
	{
		lSourceHandle = pSource->BindData(apSample);
		pSource->SetPriority(alPriority);
		pSource->SetGain(afVolume);
		pSource->Pause(abStartPaused);
		pSource->Play();
	}
	pSource->Unlock();

	return lSourceHandle;
}]=])
	set(device_play_sample_new [=[int cOAL_Device::PlaySample( int alSource, cOAL_Sample *apSample, int alPriority, float afVolume, bool abStartPaused )
{
	if (apSample == NULL)
		return -1;

	cOAL_Source *pSource = NULL;
#if defined(HPL2_VITA)
	bool bSourceLocked = false;
#endif
	if (alSource == OAL_FREE)
	{
#if defined(HPL2_VITA)
		pSource = mpSourceManager->TryLockAvailableSource(
			alPriority, apSample->GetChannels());
		bSourceLocked = pSource != NULL;
#else
		pSource = mpSourceManager->GetAvailableSource(
			alPriority, apSample->GetChannels());
#endif
	}
	else
		pSource = mpSourceManager->GetSource(alSource,true);

	if (pSource == NULL)
		return -1;

	int lSourceHandle;

#if defined(HPL2_VITA)
	if(!bSourceLocked)
#endif
		pSource->Lock();
	{
		lSourceHandle = pSource->BindData(apSample);
		pSource->SetPriority(alPriority);
		pSource->SetGain(afVolume);
		pSource->Pause(abStartPaused);
		pSource->Play();
	}
	pSource->Unlock();

	return lSourceHandle;
}]=])
	string(FIND "${device_source_contents}" "${device_play_sample_new}"
		device_play_sample_patched)
	if(device_play_sample_patched EQUAL -1)
		string(FIND "${device_source_contents}" "${device_play_sample_old}"
			device_play_sample_unpatched)
		if(device_play_sample_unpatched EQUAL -1)
			message(FATAL_ERROR "Unexpected OAL_Device.cpp PlaySample implementation")
		endif()
		string(REPLACE "${device_play_sample_old}" "${device_play_sample_new}"
			device_source_contents "${device_source_contents}")
	endif()

	set(device_play_stream_old [=[int cOAL_Device::PlayStream( int alSource, cOAL_Stream *apStream, float afVolume, bool abStartPaused )
{
	if (apStream == NULL)
		return -1;

	cOAL_Source *pSource = NULL;
	if (alSource == OAL_FREE)
		pSource = mpSourceManager->GetAvailableSource( 256, apStream->GetChannels() );
	else
		pSource = mpSourceManager->GetSource(alSource,true);

	if (pSource == NULL)
		return -1;

	int lSourceHandle;

	pSource->Lock();
	{
		lSourceHandle = pSource->BindData(apStream);
		pSource->SetGain(afVolume);
		pSource->Pause(abStartPaused);
		pSource->Play();
	}
	pSource->Unlock();

	if (lSourceHandle != -1) mpSourceManager->AddActiveStream(pSource);

	return lSourceHandle;
}]=])
	set(device_play_stream_new [=[int cOAL_Device::PlayStream( int alSource, cOAL_Stream *apStream, float afVolume, bool abStartPaused )
{
	if (apStream == NULL)
		return -1;

	cOAL_Source *pSource = NULL;
#if defined(HPL2_VITA)
	bool bSourceLocked = false;
#endif
	if (alSource == OAL_FREE)
	{
#if defined(HPL2_VITA)
		pSource = mpSourceManager->TryLockAvailableSource(
			256, apStream->GetChannels());
		bSourceLocked = pSource != NULL;
#else
		pSource = mpSourceManager->GetAvailableSource(
			256, apStream->GetChannels());
#endif
	}
	else
		pSource = mpSourceManager->GetSource(alSource,true);

	if (pSource == NULL)
		return -1;

	int lSourceHandle;

#if defined(HPL2_VITA)
	if(!bSourceLocked)
#endif
		pSource->Lock();
	{
		lSourceHandle = pSource->BindData(apStream);
		pSource->SetGain(afVolume);
		pSource->Pause(abStartPaused);
		pSource->Play();
	}
	pSource->Unlock();

	if (lSourceHandle != -1) mpSourceManager->AddActiveStream(pSource);

	return lSourceHandle;
}]=])
	string(FIND "${device_source_contents}" "${device_play_stream_new}"
		device_play_stream_patched)
	if(device_play_stream_patched EQUAL -1)
		string(FIND "${device_source_contents}" "${device_play_stream_old}"
			device_play_stream_unpatched)
		if(device_play_stream_unpatched EQUAL -1)
			message(FATAL_ERROR "Unexpected OAL_Device.cpp PlayStream implementation")
		endif()
		string(REPLACE "${device_play_stream_old}" "${device_play_stream_new}"
			device_source_contents "${device_source_contents}")
	endif()
	string(SHA256 device_source_patched_hash "${device_source_contents}")
	if(NOT device_source_original_hash STREQUAL device_source_patched_hash)
		file(WRITE "${device_source}" "${device_source_contents}")
	endif()

	file(READ "${playback_header}" playback_header_contents)
	string(SHA256 playback_header_original_hash "${playback_header_contents}")
	set(playback_header_anchor [=[void		OAL_Source_SetPriority ( const int alSource, const unsigned int alPriority );]=])
	set(playback_header_eventual_anchor [=[bool OAL_Source_TrySetPriority(int alSource, unsigned int alPriority);]=])
	set(playback_header_eventual_update [=[bool OAL_Source_TrySetPriority(int alSource, unsigned int alPriority);
bool OAL_Source_TrySetPaused(int alSource, bool abPaused);
bool OAL_Source_TrySetLoop(int alSource, bool abLoop);]=])
	set(playback_header_update [=[void		OAL_Source_SetPriority ( const int alSource, const unsigned int alPriority );

#if defined(HPL2_VITA)
// Eventual source state must never wait behind Ogg I/O/decode. A false return
// leaves the requested value pending in the HPL channel for a later retry.
bool OAL_Source_TrySetGain(int alSource, float afVolume);
bool OAL_Source_TrySetPitch(int alSource, float afPitch);
bool OAL_Source_TrySetAttributes(int alSource, const float* apPos,
	const float* apVel);
bool OAL_Source_TrySetPriority(int alSource, unsigned int alPriority);
bool OAL_Source_TrySetPaused(int alSource, bool abPaused);
bool OAL_Source_TrySetLoop(int alSource, bool abLoop);
#endif]=])
	string(FIND "${playback_header_contents}" "OAL_Source_TrySetPaused"
		playback_header_patched)
	if(playback_header_patched EQUAL -1)
		string(FIND "${playback_header_contents}"
			"${playback_header_eventual_anchor}"
			playback_header_previous_patched)
		if(NOT playback_header_previous_patched EQUAL -1)
			string(REPLACE "${playback_header_eventual_anchor}"
				"${playback_header_eventual_update}"
				playback_header_contents "${playback_header_contents}")
		else()
			string(FIND "${playback_header_contents}" "${playback_header_anchor}"
				playback_header_unpatched)
			if(playback_header_unpatched EQUAL -1)
				message(FATAL_ERROR "Unexpected OAL_Playback.h source API")
			endif()
			string(REPLACE "${playback_header_anchor}" "${playback_header_update}"
				playback_header_contents "${playback_header_contents}")
		endif()
	endif()
	string(SHA256 playback_header_patched_hash "${playback_header_contents}")
	if(NOT playback_header_original_hash STREQUAL playback_header_patched_hash)
		file(WRITE "${playback_header}" "${playback_header_contents}")
	endif()

	set(nonblocking_policy_header
		"${source_dir}/include/OALWrapper/OAL_NonBlockingSourcePolicy.h")
	set(nonblocking_policy_contents [=[/*
 * Copyright 2007-2010 (C) - Frictional Games
 *
 * This file is part of OALWrapper
 *
 * For conditions of distribution and use, see copyright notice in LICENSE
 */
#ifndef _OAL_NONBLOCKINGSOURCEPOLICY_H
#define _OAL_NONBLOCKINGSOURCEPOLICY_H

// A contended status query must defer channel teardown. Treating an unknown
// source as stopped can destroy its stream while the updater is servicing it.
inline bool OAL_ResolveNonBlockingIsPlaying(bool abStateKnown, bool abIsPlaying)
{
	return abStateKnown ? abIsPlaying : true;
}

#endif
]=])
	set(nonblocking_policy_existing "")
	if(EXISTS "${nonblocking_policy_header}")
		file(READ "${nonblocking_policy_header}" nonblocking_policy_existing)
	endif()
	if(NOT nonblocking_policy_existing STREQUAL nonblocking_policy_contents)
		file(WRITE "${nonblocking_policy_header}"
			"${nonblocking_policy_contents}")
	endif()

	file(READ "${playback_source}" playback_contents)
	string(SHA256 playback_original_hash "${playback_contents}")
	set(playback_include_old [=[#include "OALWrapper/OAL_Device.h"]=])
	set(playback_include_new [=[#include "OALWrapper/OAL_Device.h"
#if defined(HPL2_VITA)
#include "OALWrapper/OAL_NonBlockingSourcePolicy.h"
#endif]=])
	string(FIND "${playback_contents}" "${playback_include_new}"
		playback_include_patched)
	if(playback_include_patched EQUAL -1)
		string(FIND "${playback_contents}" "${playback_include_old}"
			playback_include_unpatched)
		if(playback_include_unpatched EQUAL -1)
			message(FATAL_ERROR "Unexpected OAL_Playback.cpp include block")
		endif()
		string(REPLACE "${playback_include_old}" "${playback_include_new}"
			playback_contents "${playback_contents}")
	endif()
	set(playback_update_anchor [=[using namespace std;]=])
	set(playback_update_new [=[using namespace std;

#if defined(HPL2_VITA)
static cOAL_Source* OAL_TryLockSourceForUpdate(int alSource)
{
	if(gpDevice == NULL)
		return NULL;
	cOAL_SourceManager* pSourceManager = gpDevice->GetSourceManager();
	return pSourceManager != NULL
		? pSourceManager->TryLockSourceForUpdate(alSource) : NULL;
}

bool OAL_Source_TrySetGain(int alSource, float afVolume)
{
	cOAL_Source* pSource = OAL_TryLockSourceForUpdate(alSource);
	if(pSource == NULL) return false;
	pSource->SetGain(afVolume);
	pSource->Unlock();
	return true;
}

bool OAL_Source_TrySetPitch(int alSource, float afPitch)
{
	cOAL_Source* pSource = OAL_TryLockSourceForUpdate(alSource);
	if(pSource == NULL) return false;
	pSource->SetPitch(afPitch);
	pSource->Unlock();
	return true;
}

bool OAL_Source_TrySetAttributes(int alSource, const float* apPos,
	const float* apVel)
{
	cOAL_Source* pSource = OAL_TryLockSourceForUpdate(alSource);
	if(pSource == NULL) return false;
	pSource->SetPosition(apPos);
	pSource->SetVelocity(apVel);
	pSource->Unlock();
	return true;
}

bool OAL_Source_TrySetPriority(int alSource, unsigned int alPriority)
{
	cOAL_Source* pSource = OAL_TryLockSourceForUpdate(alSource);
	if(pSource == NULL) return false;
	pSource->SetPriority(alPriority);
	pSource->Unlock();
	return true;
}

bool OAL_Source_TrySetPaused(int alSource, bool abPaused)
{
	cOAL_Source* pSource = OAL_TryLockSourceForUpdate(alSource);
	if(pSource == NULL) return false;
	pSource->Pause(abPaused);
	pSource->Unlock();
	return true;
}

bool OAL_Source_TrySetLoop(int alSource, bool abLoop)
{
	cOAL_Source* pSource = OAL_TryLockSourceForUpdate(alSource);
	if(pSource == NULL) return false;
	pSource->SetLoop(abLoop);
	pSource->Unlock();
	return true;
}

#endif]=])
	string(FIND "${playback_contents}" "bool OAL_Source_TrySetAttributes"
		playback_update_patched)
	if(playback_update_patched EQUAL -1)
		string(FIND "${playback_contents}" "${playback_update_anchor}"
			playback_update_unpatched)
		if(playback_update_unpatched EQUAL -1)
			message(FATAL_ERROR "Unexpected OAL_Playback.cpp namespace block")
		endif()
		string(REPLACE "${playback_update_anchor}" "${playback_update_new}"
			playback_contents "${playback_contents}")
	endif()
	set(playback_eventual_anchor [=[bool OAL_Source_TrySetPriority(int alSource, unsigned int alPriority)
{
	cOAL_Source* pSource = OAL_TryLockSourceForUpdate(alSource);
	if(pSource == NULL) return false;
	pSource->SetPriority(alPriority);
	pSource->Unlock();
	return true;
}]=])
	set(playback_eventual_update [=[bool OAL_Source_TrySetPriority(int alSource, unsigned int alPriority)
{
	cOAL_Source* pSource = OAL_TryLockSourceForUpdate(alSource);
	if(pSource == NULL) return false;
	pSource->SetPriority(alPriority);
	pSource->Unlock();
	return true;
}

bool OAL_Source_TrySetPaused(int alSource, bool abPaused)
{
	cOAL_Source* pSource = OAL_TryLockSourceForUpdate(alSource);
	if(pSource == NULL) return false;
	pSource->Pause(abPaused);
	pSource->Unlock();
	return true;
}

bool OAL_Source_TrySetLoop(int alSource, bool abLoop)
{
	cOAL_Source* pSource = OAL_TryLockSourceForUpdate(alSource);
	if(pSource == NULL) return false;
	pSource->SetLoop(abLoop);
	pSource->Unlock();
	return true;
}]=])
	string(FIND "${playback_contents}" "bool OAL_Source_TrySetPaused"
		playback_eventual_patched)
	if(playback_eventual_patched EQUAL -1)
		string(FIND "${playback_contents}" "${playback_eventual_anchor}"
			playback_eventual_previous_patched)
		if(playback_eventual_previous_patched EQUAL -1)
			message(FATAL_ERROR
				"Unexpected patched OAL_Playback.cpp eventual update API")
		endif()
		string(REPLACE "${playback_eventual_anchor}"
			"${playback_eventual_update}"
			playback_contents "${playback_contents}")
	endif()
	set(playback_query_old [=[const bool	OAL_Source_IsPlaying ( const int alSource )
{
	if (gpDevice == NULL) return false;
	bool bIsPlaying = false;

	cOAL_Source* pSource = gpDevice->GetSource(alSource);
	if (pSource)
	{
		pSource->Lock();
		eOAL_SourceStatus eStatus = pSource->GetSourceStatus();
		pSource->Unlock();

		bIsPlaying = (eStatus != eOAL_SourceStatus_Free);
	}
	return bIsPlaying;
}]=])
	set(playback_query_new [=[const bool	OAL_Source_IsPlaying ( const int alSource )
{
	if (gpDevice == NULL) return false;

#if defined(HPL2_VITA)
	bool bIsPlaying = false;
	cOAL_SourceManager* pSourceManager = gpDevice->GetSourceManager();
	if(pSourceManager == NULL)
		return false;

	const bool bStateKnown =
		pSourceManager->TryGetSourcePlayingState(alSource, bIsPlaying);
	return OAL_ResolveNonBlockingIsPlaying(bStateKnown, bIsPlaying);
#else
	bool bIsPlaying = false;

	cOAL_Source* pSource = gpDevice->GetSource(alSource);
	if (pSource)
	{
		pSource->Lock();
		eOAL_SourceStatus eStatus = pSource->GetSourceStatus();
		pSource->Unlock();

		bIsPlaying = (eStatus != eOAL_SourceStatus_Free);
	}
	return bIsPlaying;
#endif
}]=])
	string(FIND "${playback_contents}" "${playback_query_new}"
		playback_query_patched)
	if(playback_query_patched EQUAL -1)
		string(FIND "${playback_contents}" "${playback_query_old}"
			playback_query_unpatched)
		if(playback_query_unpatched EQUAL -1)
			message(FATAL_ERROR "Unexpected OAL_Source_IsPlaying implementation")
		endif()
		string(REPLACE "${playback_query_old}" "${playback_query_new}"
			playback_contents "${playback_contents}")
	endif()
	string(SHA256 playback_patched_hash "${playback_contents}")
	if(NOT playback_original_hash STREQUAL playback_patched_hash)
		file(WRITE "${playback_source}" "${playback_contents}")
	endif()

	foreach(nonblocking_validation IN ITEMS
		"${source_header}" "${manager_header}" "${playback_header}"
		"${source_source}"
		"${manager_source}" "${device_source}" "${playback_source}"
		"${nonblocking_policy_header}")
		file(READ "${nonblocking_validation}" nonblocking_validation_contents)
		if(nonblocking_validation MATCHES "OAL_Source\\.h$" AND
		   NOT nonblocking_validation_contents MATCHES "bool TryLock\\(\\)")
			message(FATAL_ERROR "OALWrapper Vita TryLock validation failed")
		elseif(nonblocking_validation MATCHES "OAL_SourceManager\\.(h|cpp)$" AND
		   (NOT nonblocking_validation_contents MATCHES
			"TryLockSourceForUpdate" OR
		    NOT nonblocking_validation_contents MATCHES
			"TryLockAvailableSource"))
			message(FATAL_ERROR "OALWrapper Vita source allocation validation failed")
		elseif(nonblocking_validation MATCHES "OAL_Device\\.cpp$" AND
		   (NOT nonblocking_validation_contents MATCHES
			"TryLockAvailableSource" OR
		    NOT nonblocking_validation_contents MATCHES
			"bSourceLocked"))
			message(FATAL_ERROR "OALWrapper Vita playback allocation validation failed")
		elseif(nonblocking_validation MATCHES "OAL_Playback\\.h$" AND
		   (NOT nonblocking_validation_contents MATCHES
			"OAL_Source_TrySetAttributes" OR
		    NOT nonblocking_validation_contents MATCHES
			"OAL_Source_TrySetPaused" OR
		    NOT nonblocking_validation_contents MATCHES
			"OAL_Source_TrySetLoop"))
			message(FATAL_ERROR "OALWrapper Vita update API validation failed")
		elseif(nonblocking_validation MATCHES "OAL_Playback\\.cpp$" AND
		   (NOT nonblocking_validation_contents MATCHES
			"OAL_ResolveNonBlockingIsPlaying" OR
		    NOT nonblocking_validation_contents MATCHES
			"OAL_Source_TrySetAttributes" OR
		    NOT nonblocking_validation_contents MATCHES
			"OAL_Source_TrySetPaused" OR
		    NOT nonblocking_validation_contents MATCHES
			"OAL_Source_TrySetLoop"))
			message(FATAL_ERROR "OALWrapper Vita playback validation failed")
		elseif(nonblocking_validation MATCHES
			"OAL_NonBlockingSourcePolicy\\.h$" AND
		   NOT nonblocking_validation_contents MATCHES
			"abStateKnown \\? abIsPlaying : true")
			message(FATAL_ERROR "OALWrapper Vita contention policy validation failed")
		endif()
	endforeach()
endfunction()
