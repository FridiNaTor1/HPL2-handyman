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

#include "impl/OpenALSoundChannel.h"
#include "impl/OpenALSoundData.h"
#include "resources/SoundManager.h"

#include "math/Math.h"

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------
	
	cOpenALSoundChannel::cOpenALSoundChannel(iSoundData* apData, int alChannel,cSoundManager* apSoundManger)
	: iSoundChannel(apData, apSoundManger)
	{
		mlChannel = alChannel;

#ifdef HPL2_VITA
		mbVitaSpeedApplied = false;
		mbVitaVolumeApplied = false;
		mbVitaPositionApplied = true;
		mbVitaVelocityApplied = true;
		// PlaySample/PlayStream already installed the creation priority while the
		// source was locked. Keep that state authoritative until HPL explicitly
		// requests a different priority; music streams otherwise get downgraded
		// from OALWrapper's protected priority 256 to zero on their first flush.
		mbVitaPriorityApplied = true;
		// BindData establishes these defaults while the source is locked. Avoid
		// racing the streaming worker merely to submit the same state again.
		mbVitaPausedApplied = true;
		mbVitaLoopingApplied = true;
		mlVitaPriorityValue = 0;
#endif

        for(int i=0;i<3;i++)
		{
			mfPosition[i] = 0;
			mfVelocity[i] = 0;
		}

#ifdef HPL2_VITA
		mbVitaPositionApplied = OAL_Source_TrySetAttributes(
			mlChannel, mfPosition, mfVelocity);
		mbVitaVelocityApplied = mbVitaPositionApplied;
#else
		OAL_Source_SetAttributes ( mlChannel, mfPosition, mfVelocity );
#endif
		OAL_Source_SetFilterType(mlChannel, eOALFilterType_LowPass);
//		SetAffectedByEnv(true);
//		SetFilterGainHF(0.01f);
		
//		SetFiltering(true,0x3);
//		OAL_Source_SetMinMaxDistance ( mlChannel, 100000.0f, 200000.f );
	}
	
	//-----------------------------------------------------------------------

	cOpenALSoundChannel::~cOpenALSoundChannel()
	{
		if(mlChannel>=0)
			OAL_Source_Stop ( mlChannel );

		DestroyData();
	}

#ifdef HPL2_VITA
	void cOpenALSoundChannel::FlushVitaPendingState()
	{
		if(mlChannel < 0) return;

		// Ogg streaming owns the source mutex while it reads and decodes a
		// block. These values are eventual state, so defer the rest of the
		// batch as soon as that mutex is busy and retry on the next status
		// update instead of stalling the game thread.
		//
		// A requested pause is urgent and goes first. Initial unpause goes last,
		// after loop and spatial state, so a newly bound stream cannot become
		// audible with stale source settings.
		if(!mbVitaPausedApplied && mbPaused)
		{
			mbVitaPausedApplied =
				OAL_Source_TrySetPaused(mlChannel, mbPaused);
			if(!mbVitaPausedApplied) return;
		}
		if(!mbVitaLoopingApplied)
		{
			mbVitaLoopingApplied =
				OAL_Source_TrySetLoop(mlChannel, mbLooping);
			if(!mbVitaLoopingApplied) return;
		}
		if(!mbVitaVolumeApplied)
		{
			mbVitaVolumeApplied =
				OAL_Source_TrySetGain(mlChannel, mfVolume);
			if(!mbVitaVolumeApplied) return;
		}
		if(!mbVitaSpeedApplied)
		{
			mbVitaSpeedApplied =
				OAL_Source_TrySetPitch(mlChannel, mfSpeed);
			if(!mbVitaSpeedApplied) return;
		}
		if(!mbVitaPositionApplied || !mbVitaVelocityApplied)
		{
			const bool bApplied = OAL_Source_TrySetAttributes(
				mlChannel, mvPosition.v, mvVelocity.v);
			mbVitaPositionApplied = bApplied;
			mbVitaVelocityApplied = bApplied;
			if(!bApplied) return;
		}
		if(!mbVitaPriorityApplied)
		{
			mbVitaPriorityApplied = OAL_Source_TrySetPriority(
				mlChannel, mlVitaPriorityValue);
			if(!mbVitaPriorityApplied) return;
		}
		if(!mbVitaPausedApplied)
		{
			mbVitaPausedApplied =
				OAL_Source_TrySetPaused(mlChannel, mbPaused);
		}
	}
#endif

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------
	
	void cOpenALSoundChannel::Play()
	{
		//Log("Playing %s - Source %d Ref %d\n",mpData->GetName().c_str(), mlChannel & 0xFFF, (mlChannel & 0x7ffff000) >> 12);

		SetPaused(false);

		mbStopUsed = false;
	}
	
	//-----------------------------------------------------------------------
	
	void cOpenALSoundChannel::Stop()
	{
		//Log("Stopping %s - Source %d Ref %d\n",mpData->GetName().c_str(), mlChannel & 0xFFF, (mlChannel & 0x7ffff000) >> 12);
		OAL_Source_Stop ( mlChannel );
		mlChannel = -1;

		mbStopUsed = true;
	}

	//-----------------------------------------------------------------------
	
	void cOpenALSoundChannel::SetPaused(bool abX)
	{
//		Log("Setting %s %spaused! - Source %d\n",mpData->GetName().c_str(),abX?"":"un", mlChannel);

#ifdef HPL2_VITA
		if(mbVitaPausedApplied && mbPaused == abX)
			return;
#endif
		mbPaused = abX;

#ifdef HPL2_VITA
		if(mbPaused)
		{
			// A pause request is urgent and may be submitted immediately.
			mbVitaPausedApplied =
				OAL_Source_TrySetPaused(mlChannel, true);
		}
		else
		{
			// Do not make a newly bound stream audible until every other pending
			// property has been submitted. Flush applies unpause last.
			mbVitaPausedApplied = false;
			FlushVitaPendingState();
		}
#else
		OAL_Source_SetPaused ( mlChannel, abX );
#endif

//		if(mbPaused)
//		{
			//Log("Setting %s paused!\n",mpData->GetName().c_str());
//		}
	}
	
	//-----------------------------------------------------------------------
	
	void cOpenALSoundChannel::SetSpeed(float afSpeed)
	{
#ifdef HPL2_VITA
		if(mbVitaSpeedApplied && mfSpeed == afSpeed)
			return;
		mfSpeed = afSpeed;
		mbVitaSpeedApplied =
			OAL_Source_TrySetPitch(mlChannel, afSpeed);
#else
		mfSpeed = afSpeed;
		OAL_Source_SetPitch ( mlChannel, afSpeed );
#endif
	}
	
	//-----------------------------------------------------------------------
	
	void cOpenALSoundChannel::SetVolume(float afVolume)
	{
#ifdef HPL2_VITA
		if(mbVitaVolumeApplied && mfVolume == afVolume)
			return;
		mfVolume = afVolume;
		mbVitaVolumeApplied =
			OAL_Source_TrySetGain(mlChannel, mfVolume);
#else
		mfVolume = afVolume;
		OAL_Source_SetVolume(mlChannel, mfVolume);
#endif
	}
	
	//-----------------------------------------------------------------------
	
	void cOpenALSoundChannel::SetLooping (bool abLoop)
	{
#ifdef HPL2_VITA
		if(mbVitaLoopingApplied && mbLooping == abLoop)
			return;
#endif
		mbLooping = abLoop;

#ifdef HPL2_VITA
		mbVitaLoopingApplied =
			OAL_Source_TrySetLoop(mlChannel, mbLooping);
#else
		OAL_Source_SetLoop ( mlChannel, abLoop );
#endif
	}

	//-----------------------------------------------------------------------

	void cOpenALSoundChannel::SetPan (float afPan)
	{
		//Log("Pan: %d\n", lPan);
//		cVector3f vPosition = mvPosition;
//		vPosition.x = 
//		OAL_Source_SetAttributes ( mlChannel, mvPosition.
//		FSOUND_SetPan(mlChannel, lPan);
	}
	
	//-----------------------------------------------------------------------

	void cOpenALSoundChannel::Set3D(bool ab3D)
	{
		mb3D = ab3D;		
	}
	
	//-----------------------------------------------------------------------
	
	void cOpenALSoundChannel::SetPositionIsRelative(bool abRelative)
	{
		mbPositionRelative = abRelative;
//		OAL_Source_SetPositionRelative ( mlChannel, abRelative );
	}

	//-----------------------------------------------------------------------
	
	void cOpenALSoundChannel::SetPosition(const cVector3f &avPos)
	{
#ifdef HPL2_VITA
		if(mbVitaPositionApplied &&
			mvPosition.x == avPos.x && mvPosition.y == avPos.y &&
			mvPosition.z == avPos.z)
		{
			return;
		}
		mvPosition = avPos;
		const bool bApplied = OAL_Source_TrySetAttributes(
			mlChannel, mvPosition.v, mvVelocity.v);
		mbVitaPositionApplied = bApplied;
		if(bApplied) mbVitaVelocityApplied = true;
#else
		mvPosition = avPos;
		OAL_Source_SetAttributes ( mlChannel, mvPosition.v, mvVelocity.v );
#endif
	}
	
	//-----------------------------------------------------------------------

	void cOpenALSoundChannel::SetVelocity(const cVector3f &avVel)
	{
#ifdef HPL2_VITA
		if(mbVitaVelocityApplied &&
			mvVelocity.x == avVel.x && mvVelocity.y == avVel.y &&
			mvVelocity.z == avVel.z)
		{
			return;
		}
		mvVelocity = avVel;
		const bool bApplied = OAL_Source_TrySetAttributes(
			mlChannel, mvPosition.v, mvVelocity.v);
		mbVitaVelocityApplied = bApplied;
		if(bApplied) mbVitaPositionApplied = true;
#else
		mvVelocity = avVel;
		OAL_Source_SetAttributes ( mlChannel, mvPosition.v, mvVelocity.v );
#endif
	}
	
	//-----------------------------------------------------------------------
	
	void cOpenALSoundChannel::SetMinDistance(float afMin)
	{
		mfMinDistance = afMin;
	}

	//-----------------------------------------------------------------------
	
	void cOpenALSoundChannel::SetMaxDistance(float afMax)
	{
		mfMaxDistance = afMax;
	}
	//-----------------------------------------------------------------------
	
	bool cOpenALSoundChannel::IsPlaying()
	{
#ifdef HPL2_VITA
		FlushVitaPendingState();
#endif
		return OAL_Source_IsPlaying( mlChannel );
	}
	

	//-----------------------------------------------------------------------

	bool cOpenALSoundChannel::IsBufferUnderrun()
	{ 
		return OAL_Source_IsBufferUnderrun(mlChannel);
	}
	double cOpenALSoundChannel::GetElapsedTime()
	{ 
		return OAL_Source_GetElapsedTime(mlChannel);
	}
	double cOpenALSoundChannel::GetTotalTime()
	{ 
		return OAL_Source_GetTotalTime(mlChannel);
	}
	void cOpenALSoundChannel::SetElapsedTime(double afTime)
	{
		if(afTime < 0) afTime =0;
		if(afTime > GetTotalTime()) afTime = GetTotalTime() - 0.0001;

		OAL_Source_SetElapsedTime(mlChannel, afTime);
	}

	//-----------------------------------------------------------------------
	
	void cOpenALSoundChannel::SetPriority(int alX)
	{
		int lPrio = alX+mlPriorityModifier;
		if(lPrio>255)lPrio = 255;

#ifdef HPL2_VITA
		if(mbVitaPriorityApplied && mlVitaPriorityValue == lPrio)
			return;
#endif

#ifdef HPL2_VITA
		mlVitaPriorityValue = lPrio;
		mbVitaPriorityApplied =
			OAL_Source_TrySetPriority(mlChannel, lPrio);
#else
		OAL_Source_SetPriority ( mlChannel, lPrio );
#endif
	}
	
	//-----------------------------------------------------------------------
	
	int cOpenALSoundChannel::GetPriority()
	{
#ifdef HPL2_VITA
		// This desired value is authoritative for eventual updates. Querying the
		// source here can otherwise block immediately after binding a stream.
		return mlVitaPriorityValue;
#else
		return OAL_Source_GetPriority ( mlChannel );
#endif
	}
	
	//-----------------------------------------------------------------------

	void cOpenALSoundChannel::SetAffectedByEnv(bool abAffected)
	{
//		if (!(gpGame->GetSound()->GetLowLevel()->IsEnvAudioAvailable()))
//			return;
        
		iSoundChannel::SetAffectedByEnv(abAffected);

		if (mbAffectedByEnv)
			OAL_Source_SetAuxSendSlot(mlChannel,0,0);
		else
			OAL_Source_SetAuxSendSlot(mlChannel,0,-1);
	}

	void cOpenALSoundChannel::SetFiltering(bool abEnabled, int alFlags)
	{
//		if (!(gpGame->GetSound()->GetLowLevel()->IsEnvAudioAvailable()))
//			return;
        
		OAL_Source_SetFiltering(mlChannel,abEnabled, alFlags);
	}

	void cOpenALSoundChannel::SetFilterGain(float afGain)
	{
//		if (!(gpGame->GetSound()->GetLowLevel()->IsEnvAudioAvailable()))
//			return;
        
		OAL_Source_SetFilterGain(mlChannel, afGain);
	}
	
	void cOpenALSoundChannel::SetFilterGainHF( float afGainHF)
	{
//		if (!(gpGame->GetSound()->GetLowLevel()->IsEnvAudioAvailable()))
//			return;
        
		OAL_Source_SetFilterGainHF(mlChannel, afGainHF);
	}

}
