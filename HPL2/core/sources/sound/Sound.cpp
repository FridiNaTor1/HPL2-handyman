/*
 * Copyright © 2009-2020 Frictional Games
 * 
 * This file is part of Amnesia: The Dark Descent.
 * 
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version. 

 * Amnesia: The Dark Descent is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 * 
 * You should have received a copy of the GNU General Public License
 * along with Amnesia: The Dark Descent.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "sound/Sound.h"
#include "system/LowLevelSystem.h"
#include "sound/LowLevelSound.h"
#include "resources/Resources.h"
#include "sound/SoundHandler.h"
#include "sound/MusicHandler.h"

#if defined(HPL2_VITA) && defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
#include <psp2/kernel/threadmgr/thread.h>
#endif

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cSound::cSound(iLowLevelSound *apLowLevelSound) : iUpdateable("HPL_Sound")
	{
		mpLowLevelSound = apLowLevelSound;
#if defined(HPL2_VITA) && defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		mlVitaUpdateCallsSinceRender = 0;
		mlVitaSoundHandlerMicrosecondsSinceRender = 0;
		mlVitaMusicHandlerMicrosecondsSinceRender = 0;
		mlVitaLowLevelMicrosecondsSinceRender = 0;
		mlVitaMaximumSoundHandlerMicrosecondsSinceRender = 0;
		mlVitaMaximumMusicHandlerMicrosecondsSinceRender = 0;
		mlVitaMaximumLowLevelMicrosecondsSinceRender = 0;
		mlVitaMaximumUpdateMicrosecondsSinceRender = 0;
		mlVitaMaximumUpdateSoundHandlerMicrosecondsSinceRender = 0;
		mlVitaMaximumUpdateMusicHandlerMicrosecondsSinceRender = 0;
		mlVitaMaximumUpdateLowLevelMicrosecondsSinceRender = 0;
#endif
	}

	//-----------------------------------------------------------------------

	cSound::~cSound()
	{
		Log("Exiting Sound Module\n");
		Log("--------------------------------------------------------\n");

		hplDelete(mpSoundHandler);
		hplDelete(mpMusicHandler);
		
		Log("--------------------------------------------------------\n\n");
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////
	
	//-----------------------------------------------------------------------

	void cSound::Update(float afTimeStep)
	{
#if defined(HPL2_VITA) && defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		const SceUInt64 lUpdateStart = sceKernelGetSystemTimeWide();
#endif
		mpSoundHandler->Update(afTimeStep);
#if defined(HPL2_VITA) && defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		const SceUInt64 lSoundHandlerEnd = sceKernelGetSystemTimeWide();
#endif
		mpMusicHandler->Update(afTimeStep);
#if defined(HPL2_VITA) && defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		const SceUInt64 lMusicHandlerEnd = sceKernelGetSystemTimeWide();
#endif

		mpLowLevelSound->UpdateSound(afTimeStep);
#if defined(HPL2_VITA) && defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		const SceUInt64 lUpdateEnd = sceKernelGetSystemTimeWide();
		const unsigned long long lSoundHandlerMicroseconds =
			lSoundHandlerEnd - lUpdateStart;
		const unsigned long long lMusicHandlerMicroseconds =
			lMusicHandlerEnd - lSoundHandlerEnd;
		const unsigned long long lLowLevelMicroseconds =
			lUpdateEnd - lMusicHandlerEnd;
		const unsigned long long lUpdateMicroseconds =
			lUpdateEnd - lUpdateStart;
		if(mlVitaUpdateCallsSinceRender != 0xFFFFFFFFu)
			++mlVitaUpdateCallsSinceRender;
		mlVitaSoundHandlerMicrosecondsSinceRender += lSoundHandlerMicroseconds;
		mlVitaMusicHandlerMicrosecondsSinceRender += lMusicHandlerMicroseconds;
		mlVitaLowLevelMicrosecondsSinceRender += lLowLevelMicroseconds;
		if(lSoundHandlerMicroseconds >
			mlVitaMaximumSoundHandlerMicrosecondsSinceRender)
		{
			mlVitaMaximumSoundHandlerMicrosecondsSinceRender =
				lSoundHandlerMicroseconds;
		}
		if(lMusicHandlerMicroseconds >
			mlVitaMaximumMusicHandlerMicrosecondsSinceRender)
		{
			mlVitaMaximumMusicHandlerMicrosecondsSinceRender =
				lMusicHandlerMicroseconds;
		}
		if(lLowLevelMicroseconds > mlVitaMaximumLowLevelMicrosecondsSinceRender)
			mlVitaMaximumLowLevelMicrosecondsSinceRender = lLowLevelMicroseconds;
		if(lUpdateMicroseconds > mlVitaMaximumUpdateMicrosecondsSinceRender)
		{
			mlVitaMaximumUpdateMicrosecondsSinceRender = lUpdateMicroseconds;
			mlVitaMaximumUpdateSoundHandlerMicrosecondsSinceRender =
				lSoundHandlerMicroseconds;
			mlVitaMaximumUpdateMusicHandlerMicrosecondsSinceRender =
				lMusicHandlerMicroseconds;
			mlVitaMaximumUpdateLowLevelMicrosecondsSinceRender =
				lLowLevelMicroseconds;
		}
#endif
	}

	//-----------------------------------------------------------------------

#if defined(HPL2_VITA) && defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
	void cSound::ConsumeVitaUpdateDiagnostics(unsigned int& alCalls,
		unsigned long long& alSoundHandlerMicroseconds,
		unsigned long long& alMusicHandlerMicroseconds,
		unsigned long long& alLowLevelMicroseconds,
		unsigned long long& alMaximumSoundHandlerMicroseconds,
		unsigned long long& alMaximumMusicHandlerMicroseconds,
		unsigned long long& alMaximumLowLevelMicroseconds,
		unsigned long long& alMaximumUpdateMicroseconds,
		unsigned long long& alMaximumUpdateSoundHandlerMicroseconds,
		unsigned long long& alMaximumUpdateMusicHandlerMicroseconds,
		unsigned long long& alMaximumUpdateLowLevelMicroseconds)
	{
		alCalls = mlVitaUpdateCallsSinceRender;
		alSoundHandlerMicroseconds =
			mlVitaSoundHandlerMicrosecondsSinceRender;
		alMusicHandlerMicroseconds = mlVitaMusicHandlerMicrosecondsSinceRender;
		alLowLevelMicroseconds = mlVitaLowLevelMicrosecondsSinceRender;
		alMaximumSoundHandlerMicroseconds =
			mlVitaMaximumSoundHandlerMicrosecondsSinceRender;
		alMaximumMusicHandlerMicroseconds =
			mlVitaMaximumMusicHandlerMicrosecondsSinceRender;
		alMaximumLowLevelMicroseconds =
			mlVitaMaximumLowLevelMicrosecondsSinceRender;
		alMaximumUpdateMicroseconds =
			mlVitaMaximumUpdateMicrosecondsSinceRender;
		alMaximumUpdateSoundHandlerMicroseconds =
			mlVitaMaximumUpdateSoundHandlerMicrosecondsSinceRender;
		alMaximumUpdateMusicHandlerMicroseconds =
			mlVitaMaximumUpdateMusicHandlerMicrosecondsSinceRender;
		alMaximumUpdateLowLevelMicroseconds =
			mlVitaMaximumUpdateLowLevelMicrosecondsSinceRender;
		mlVitaUpdateCallsSinceRender = 0;
		mlVitaSoundHandlerMicrosecondsSinceRender = 0;
		mlVitaMusicHandlerMicrosecondsSinceRender = 0;
		mlVitaLowLevelMicrosecondsSinceRender = 0;
		mlVitaMaximumSoundHandlerMicrosecondsSinceRender = 0;
		mlVitaMaximumMusicHandlerMicrosecondsSinceRender = 0;
		mlVitaMaximumLowLevelMicrosecondsSinceRender = 0;
		mlVitaMaximumUpdateMicrosecondsSinceRender = 0;
		mlVitaMaximumUpdateSoundHandlerMicrosecondsSinceRender = 0;
		mlVitaMaximumUpdateMusicHandlerMicrosecondsSinceRender = 0;
		mlVitaMaximumUpdateLowLevelMicrosecondsSinceRender = 0;
	}

	//-----------------------------------------------------------------------
#endif

	void cSound::Init(	cResources *apResources, int alSoundDeviceID, bool abUseEnvAudio, int alMaxChannels, 
						int alStreamUpdateFreq, bool abUseThreading, bool abUseVoiceManagement,
						int alMaxMonoSourceHint, int alMaxStereoSourceHint,
						int alStreamingBufferSize, int alStreamingBufferCount, bool abEnableLowLevelLog)
	{
		mpResources = apResources;
		
		Log("Initializing Sound Module\n");
		Log("--------------------------------------------------------\n");

		mpLowLevelSound->Init(	alSoundDeviceID, abUseEnvAudio, alMaxChannels, alStreamUpdateFreq, abUseThreading,
								abUseVoiceManagement, alMaxMonoSourceHint, alMaxStereoSourceHint,
								alStreamingBufferSize, alStreamingBufferCount, abEnableLowLevelLog);
		
		mpSoundHandler = hplNew( cSoundHandler, (mpLowLevelSound, mpResources) );
		mpMusicHandler = hplNew( cMusicHandler, (mpLowLevelSound, mpResources) );

		Log("--------------------------------------------------------\n\n");
	}
	
	//-----------------------------------------------------------------------

}
