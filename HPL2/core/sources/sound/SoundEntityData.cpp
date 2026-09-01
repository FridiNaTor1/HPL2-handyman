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

#include "sound/SoundEntityData.h"

#include "system/LowLevelSystem.h"
#include "resources/Resources.h"
#include "system/String.h"
#include "system/Platform.h"
#include "math/Math.h"

#if defined(HPL2_VITA)
#include "sound/VitaSoundStreamingPolicy.h"
#endif

#include "sound/Sound.h"
#include "sound/SoundHandler.h"
#include "sound/SoundChannel.h"

#include "resources/Resources.h"
#include "resources/SoundManager.h"
#include "resources/LowLevelResources.h"
#include "resources/XmlDocument.h"

#include "impl/tinyXML/tinyxml.h"

#include <climits>


namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cSoundEntityData::cSoundEntityData(const tString& asName, cResources *apResources, cSound *apSound) : iResourceBase(asName, _W(""),0)
	{
		mpResources = apResources;
		mpSound = apSound;
		
		mbFadeStart = false;
		mbFadeStop = false;

		mfVolume = 1;
		mfMaxDistance =0;
		mfMinDistance=0;

		mbStream  = false;
		mbLoop = false;
		mbUse3D = true;

		mfRandom = 1;
		mfInterval =0;

		for(int i=0; i<3; i++)
		{
			mlPrevious[i] = -1;
#if defined(HPL2_VITA)
			mlVitaCompressedGroupBytes[i] = 0;
			mbVitaCompressedGroupMeasured[i] = false;
#endif
		}
	}

	//-----------------------------------------------------------------------

	cSoundEntityData::~cSoundEntityData()
	{

	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------
	
	static tString gsEmptyString = "";

	const tString& cSoundEntityData::GetSoundName(eSoundEntityType aType, int alIdx)
	{
		if((int)mvSoundNameVecs[aType].size() <= alIdx) return gsEmptyString;

		return mvSoundNameVecs[aType][alIdx];
	}

	const tString& cSoundEntityData::GetRandomSoundName(eSoundEntityType aType, bool abSkipPrevious)
	{
		if(mvSoundNameVecs[aType].empty()) return gsEmptyString;
		int lSize = (int)mvSoundNameVecs[aType].size();
		if(lSize==1) return mvSoundNameVecs[aType][0];
		
		int lStart = -1;
		int lSizeAdd = -1;
		if(abSkipPrevious && lSize > 2 && mlPrevious[aType] < lSize && mlPrevious[aType] > 0)
		{
			lStart = mlPrevious[aType];
			lSizeAdd = lStart-1;
		}
		
		int lRand = cMath::RandRectl(lStart+1, lSize + lSizeAdd);
		if(lRand >= lSize) lRand = lRand - lSize;
		
		mlPrevious[aType] = lRand;

		return mvSoundNameVecs[aType][lRand];
	}

	//-----------------------------------------------------------------------

	int cSoundEntityData::GetSoundNum(eSoundEntityType aType)
	{
		return (int) mvSoundNameVecs[aType].size();
	}
	
	//-----------------------------------------------------------------------

	void cSoundEntityData::SetSoundName(const tString& asName, eSoundEntityType aType, int alIdx)
	{
		if((int)mvSoundNameVecs[aType].size() <= alIdx) return;

		mvSoundNameVecs[aType][alIdx] = asName;			
#if defined(HPL2_VITA)
		mbVitaCompressedGroupMeasured[aType] = false;
#endif
	}

	void cSoundEntityData::AddSoundName(const tString& asName, eSoundEntityType aType)
	{
		mvSoundNameVecs[aType].push_back(asName);			
#if defined(HPL2_VITA)
		mbVitaCompressedGroupMeasured[aType] = false;
#endif
	}


	//-----------------------------------------------------------------------

	void cSoundEntityData::PreloadSoundsOfType(eSoundEntityType aType)
	{
		for(size_t i=0; i<mvSoundNameVecs[aType].size(); ++i)
		{
			tString& sName = mvSoundNameVecs[aType][i];
			// Interval entities schedule discrete one-shots even when their .snt
			// carries Loop=true. Match the actual PlaySound loop argument so preload
			// and playback cannot choose contradictory residency policies.
			const bool bLoop = aType == eSoundEntityType_Main && mbLoop &&
				mfInterval == 0.0f;
			if(ShouldStreamSound(aType, sName, bLoop)) continue;

			//No need to remove pointer as this is done when creating a channel!
			mpResources->GetSoundManager()->CreateSoundData(sName, false);
		}
	}

#if defined(HPL2_VITA)
	unsigned long cSoundEntityData::GetVitaCompressedGroupBytes(
		eSoundEntityType aType)
	{
		if(mbVitaCompressedGroupMeasured[aType])
			return mlVitaCompressedGroupBytes[aType];

		unsigned long lTotal = 0;
		for(size_t i = 0; i < mvSoundNameVecs[aType].size(); ++i)
		{
			const tString& sName = mvSoundNameVecs[aType][i];
			tWString sPath;
			tString sResolvedName;
			if(!mpResources->GetSoundManager()->ResolveSoundPath(
				sName, sPath, &sResolvedName) ||
				cString::ToLowerCase(cString::GetFileExt(sResolvedName)) != "ogg")
				continue;
			const unsigned long lBytes = cPlatform::GetFileSize(sPath);
			if(ULONG_MAX - lTotal < lBytes)
			{
				lTotal = ULONG_MAX;
				break;
			}
			lTotal += lBytes;
		}

		mlVitaCompressedGroupBytes[aType] = lTotal;
		mbVitaCompressedGroupMeasured[aType] = true;
		return lTotal;
	}
#endif

	bool cSoundEntityData::ShouldStreamSound(eSoundEntityType aType,
		const tString& asSoundName, bool abLoop)
	{
		if(mbStream) return true;

#if defined(HPL2_VITA)
		tWString sPath;
		tString sResolvedName;
		const bool bResolved =
			mpResources->GetSoundManager()->ResolveSoundPath(
				asSoundName, sPath, &sResolvedName);
		const bool bOggFile = bResolved &&
			cString::ToLowerCase(cString::GetFileExt(sResolvedName)) == "ogg";
		const unsigned long lCompressedBytes = bOggFile
			? cPlatform::GetFileSize(sPath) : 0;
		unsigned long lCompressedGroupBytes = lCompressedBytes;
		if(bOggFile && !abLoop &&
			lCompressedBytes < kVitaSoundStreamCompressedByteThreshold &&
			lCompressedBytes >= kVitaSoundStreamVariantFileByteFloor &&
			mvSoundNameVecs[aType].size() >=
				kVitaSoundStreamOneShotVariantThreshold)
		{
			lCompressedGroupBytes = GetVitaCompressedGroupBytes(aType);
		}

		return VitaShouldStreamSound(false, bOggFile, abLoop,
			mvSoundNameVecs[aType].size(), lCompressedBytes,
			lCompressedGroupBytes);
#else
		(void)aType;
		(void)asSoundName;
		(void)abLoop;
		return false;
#endif
	}

	void cSoundEntityData::PreloadSounds()
	{
		if(mbStream) return;
		
		for(int i=0; i<3; ++i) PreloadSoundsOfType( (eSoundEntityType)i );
	}

	//-----------------------------------------------------------------------

	void cSoundEntityData::LoadSoundsInElement(cXmlElement *apElement, tStringVec *apStringVec)
	{
		if(apElement == NULL) return;	

		cXmlNodeListIterator it = apElement->GetChildIterator();
		while(it.HasNext())
		{
			cXmlElement *pChild = it.Next()->ToElement();

            apStringVec->push_back(pChild->GetAttributeString("File"));
		}
	}

	bool cSoundEntityData::CreateFromFile(const tWString &asFile)
	{
		SetFullPath(asFile);

		iXmlDocument *pDoc = mpResources->GetLowLevel()->CreateXmlDocument();
		if(pDoc->CreateFromFile(asFile.c_str())==false)
		{
			Error("Couldn't load sound entity data '%s'!\n",cString::To8Char(asFile).c_str());
			hplDelete( pDoc );
			return false;
		}
		
		////////////////////////////////////////////////
		// SOUNDS
		cXmlElement *pSoundsElem = pDoc->GetFirstElement("SOUNDS");
		if(pSoundsElem==NULL){
			Error("Couldn't find SOUNDS element in '%s'!\n",asFile.c_str());
			hplDelete( pDoc );
			return false;
		}
		
		LoadSoundsInElement(pSoundsElem->GetFirstElement("Main"), &mvSoundNameVecs[eSoundEntityType_Main]);
		LoadSoundsInElement(pSoundsElem->GetFirstElement("Start"), &mvSoundNameVecs[eSoundEntityType_Start]);
		LoadSoundsInElement(pSoundsElem->GetFirstElement("Stop"), &mvSoundNameVecs[eSoundEntityType_Stop]);


		////////////////////////////////////////////////
		// PROPERTIES
		cXmlElement *pPropElem = pDoc->GetFirstElement("PROPERTIES");
		if(pPropElem==NULL){
			Error("Couldn't find PROPERTIES element in '%s'!\n",asFile.c_str());
			hplDelete( pDoc );
			return false;
		}

		mbUse3D = pPropElem->GetAttributeBool("Use3D",true);
		mbLoop = pPropElem->GetAttributeBool("Loop",true);
		mbStream = pPropElem->GetAttributeBool("Stream",true);
		
		mbBlockable = pPropElem->GetAttributeBool("Blockable",false);
		mfBlockVolumeMul = pPropElem->GetAttributeFloat("BlockVolumeMul",0.6f);

		mfVolume = pPropElem->GetAttributeFloat("Volume",1);
		mfMaxDistance = pPropElem->GetAttributeFloat("MaxDistance",1);
		mfMinDistance = pPropElem->GetAttributeFloat("MinDistance",1);

		mbFadeStart = pPropElem->GetAttributeBool("FadeStart",true);
		mbFadeStop = pPropElem->GetAttributeBool("FadeStop",true);
		
		mfRandom = pPropElem->GetAttributeFloat("Random",1);
		mfInterval = pPropElem->GetAttributeFloat("Interval",0);

		mlPriority = pPropElem->GetAttributeInt("Priority",0);

		hplDelete( pDoc );

        return true;
	}

	
	//-----------------------------------------------------------------------

}
