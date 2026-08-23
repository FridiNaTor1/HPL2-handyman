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
endfunction()
