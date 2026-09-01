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

#ifndef HPL_SOUND_H
#define HPL_SOUND_H

#include "engine/Updateable.h"

namespace hpl {
	
	class iLowLevelSound;
	class cResources;
	class cSoundHandler;
	class cMusicHandler;

	class cSound : public iUpdateable
	{
	public:
		cSound(iLowLevelSound *apLowLevelSound);
		~cSound();

		void Init(	cResources *apResources, int alSoundDeviceID, bool abUseEnvAudio, int alMaxChannels, 
						int alStreamUpdateFreq, bool abUseThreading, bool abUseVoiceManagement,
						int alMaxMonoSourceHint, int alMaxStereoSourceHint,
						int alStreamingBufferSize, int alStreamingBufferCount, bool abEnableLowLevelLog);

		void Update(float afTimeStep);

#if defined(HPL2_VITA) && defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		/** Returns and clears high-level sound-update work accumulated since the
		 * previous rendered-frame sample.  The max-sample phase values all belong
		 * to the same cSound::Update call as alMaximumUpdateMicroseconds. */
		void ConsumeVitaUpdateDiagnostics(unsigned int& alCalls,
			unsigned long long& alSoundHandlerMicroseconds,
			unsigned long long& alMusicHandlerMicroseconds,
			unsigned long long& alLowLevelMicroseconds,
			unsigned long long& alMaximumSoundHandlerMicroseconds,
			unsigned long long& alMaximumMusicHandlerMicroseconds,
			unsigned long long& alMaximumLowLevelMicroseconds,
			unsigned long long& alMaximumUpdateMicroseconds,
			unsigned long long& alMaximumUpdateSoundHandlerMicroseconds,
			unsigned long long& alMaximumUpdateMusicHandlerMicroseconds,
			unsigned long long& alMaximumUpdateLowLevelMicroseconds);
#endif

		iLowLevelSound* GetLowLevel(){ return mpLowLevelSound;}
		cSoundHandler* GetSoundHandler(){ return mpSoundHandler; }
		cMusicHandler* GetMusicHandler(){ return mpMusicHandler; }
		
	private:
		iLowLevelSound *mpLowLevelSound;
		cResources* mpResources;
		cSoundHandler* mpSoundHandler;
		cMusicHandler* mpMusicHandler;
#if defined(HPL2_VITA) && defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		unsigned int mlVitaUpdateCallsSinceRender;
		unsigned long long mlVitaSoundHandlerMicrosecondsSinceRender;
		unsigned long long mlVitaMusicHandlerMicrosecondsSinceRender;
		unsigned long long mlVitaLowLevelMicrosecondsSinceRender;
		unsigned long long mlVitaMaximumSoundHandlerMicrosecondsSinceRender;
		unsigned long long mlVitaMaximumMusicHandlerMicrosecondsSinceRender;
		unsigned long long mlVitaMaximumLowLevelMicrosecondsSinceRender;
		unsigned long long mlVitaMaximumUpdateMicrosecondsSinceRender;
		unsigned long long mlVitaMaximumUpdateSoundHandlerMicrosecondsSinceRender;
		unsigned long long mlVitaMaximumUpdateMusicHandlerMicrosecondsSinceRender;
		unsigned long long mlVitaMaximumUpdateLowLevelMicrosecondsSinceRender;
#endif
	};

};
#endif // HPL_SOUND_H
