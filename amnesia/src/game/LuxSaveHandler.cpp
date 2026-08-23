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

#include "LuxSaveHandler.h"

#include "LuxMapHandler.h"
#include "LuxMap.h"
#include "LuxEntity.h"
#include "LuxProp.h"
#include "LuxPlayer.h"
#include "LuxInventory.h"
#include "LuxJournal.h"
#include "LuxMusicHandler.h"
#include "LuxMessageHandler.h"
#include "LuxSavedGameTypes.h"
#include "LuxEffectHandler.h"
#include "LuxGlobalDataHandler.h"
#include "LuxHintHandler.h"
#include "LuxHelpFuncs.h"
#include "LuxInsanityHandler.h"
#include "LuxProgressLogHandler.h"
#include "LuxLoadScreenHandler.h"
#include "LuxSavedGame.h"
#include "LuxSaveHeaderPolicy.h"

#include <new>
#include <stdio.h>

namespace
{
	void LuxDestroyLoadedSaveData(cLuxSaveGame_SaveData *&apSaveGame)
	{
		if(apSaveGame == NULL) return;
		// The saved-map collection is transferred to cLuxMapHandler during a
		// successful apply. Until then the legacy save-data destructor does not own
		// it, so every early return must release it explicitly.
		hplDelete(apSaveGame->mpSavedMaps);
		apSaveGame->mpSavedMaps = NULL;
		hplDelete(apSaveGame);
		apSaveGame = NULL;
	}

#if defined(HPL2_VITA)
	bool LuxReadVitaSaveMapHeader(const tWString& asFile,
		tWString& asResolvedFile, cLuxSaveMapHeader& aHeader)
	{
		if(!cSerializeClass::ResolveLoadFile(asFile, asResolvedFile, false))
			return false;

		FILE *pFile = cPlatform::OpenFile(asResolvedFile, _W("rb"));
		if(pFile == NULL) return false;
		char vPrefix[LuxSaveHeaderPolicy::kMaxPrefixBytes];
		const size_t lBytesRead = fread(vPrefix, 1, sizeof(vPrefix), pFile);
		const bool bReadSucceeded = ferror(pFile) == 0;
		fclose(pFile);
		if(!bReadSucceeded || lBytesRead == 0) return false;

		return LuxSaveHeaderPolicy::ParseMapHeaderPrefix(
			std::string(vPrefix, lBytesRead), aHeader);
	}

	void LuxResetPreparedSaveGameplaySystems()
	{
		gpBase->mpPlayer->Reset();
		gpBase->mpInventory->Reset();
		gpBase->mpJournal->Reset();
		gpBase->mpMusicHandler->Reset();
		gpBase->mpMessageHandler->Reset();
		gpBase->mpEffectHandler->Reset();
		gpBase->mpGlobalDataHandler->Reset();
		gpBase->mpHintHandler->Reset();
		gpBase->mpInsanityHandler->Reset();
		gpBase->mpLoadScreenHandler->Reset();
		gpBase->mpMapHandler->GetSavedMapCollection()->Reset();
	}
#endif
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxSaveHandlerThreadClass::cLuxSaveHandlerThreadClass()
{
	mpThread = NULL;
	mpSaveMutex = cPlatform::CreateMutEx();
}

cLuxSaveHandlerThreadClass::~cLuxSaveHandlerThreadClass()
{
	if(IsRunning())
	{
		mpThread->Stop();
		hplDelete(mpThread);
	}
	hplDelete(mpSaveMutex);
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

bool cLuxSaveHandlerThreadClass::IsRunning()
{
	return mpThread!=NULL;
}

//-----------------------------------------------------------------------

void cLuxSaveHandlerThreadClass::SetUpThread()
{
	mpThread = cPlatform::CreateThread(this);
	mpThread->SetPriority(eThreadPrio_Low);
	mpThread->SetUpdateRate(1.0f);
	mpThread->Start();
}

//-----------------------------------------------------------------------

void cLuxSaveHandlerThreadClass::Save(cLuxSaveGame_SaveData* apSaveData, const tWString& asFile)
{
	if(apSaveData==NULL)
		return;

	mpSaveMutex->Lock();

	mvSaveData.push_back(apSaveData);
	mvSaveFileNames.push_back(asFile);

	mpSaveMutex->Unlock();
}

//-----------------------------------------------------------------------

void cLuxSaveHandlerThreadClass::ProcessPendingSaves()
{
	std::vector<cLuxSaveGame_SaveData*> vSaveDataCopy;
	std::vector<tWString> vSaveFileNamesCopy;

	mpSaveMutex->Lock();
	if(mvSaveData.empty()==false)
	{
		vSaveDataCopy = mvSaveData;
		vSaveFileNamesCopy = mvSaveFileNames;

		mvSaveData.clear();
		mvSaveFileNames.clear();
	}
	mpSaveMutex->Unlock();

	// Force a wait until all saves are processed
	iMutex* pMutex = gpBase->mpMapHandler->mpSavedGameMutex;
	pMutex->Lock();
	{
		for(int i=0;i<(int)vSaveDataCopy.size();++i)
		{
			cLuxSaveGame_SaveData* pData = vSaveDataCopy[i];
			const tWString& sFile = vSaveFileNamesCopy[i];

			//Need to set saved maps before saving!
			pData->mpSavedMaps = gpBase->mpMapHandler->GetSavedMapCollection();

			cSerializeClass::SaveToFile(pData,sFile,"SaveGame");
			hplDelete(pData);
		}
	}
	pMutex->Unlock();
}

//-----------------------------------------------------------------------

void cLuxSaveHandlerThreadClass::UpdateThread()
{
	ProcessPendingSaves();
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxSaveHandler::cLuxSaveHandler() : iLuxUpdateable("LuxSaveHandler")
{
	mbInitialized = false;
	mbStartThread = false;

	mlMaxAutoSaves =  gpBase->mpGameCfg->GetInt("Saving","MaxAutoSaves",20);
	mlSaveNameCount =0;
}

//-----------------------------------------------------------------------

cLuxSaveHandler::~cLuxSaveHandler()
{
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxSaveHandler::OnStart()
{

}

//-----------------------------------------------------------------------

void cLuxSaveHandler::Update(float afTimeStep)
{
}

//-----------------------------------------------------------------------

void cLuxSaveHandler::Reset()
{
	if(mbInitialized==false)
	{
		mbInitialized = true;
		if(mbStartThread) mSaveHandlerThreadClass.SetUpThread();
	}
}

//-----------------------------------------------------------------------

void cLuxSaveHandler::SaveGameToFile(const tWString& asFile, bool abSaveSnapshot)
{
	Log("-------- BEGIN SAVE TO: %s ---------\n", cString::To8Char(asFile).c_str());

	cLuxSaveGame_SaveData* pData = CreateSaveGameData();

	if(mSaveHandlerThreadClass.IsRunning())
		mSaveHandlerThreadClass.Save(pData, asFile);
	else
	{
		pData->mpSavedMaps = gpBase->mpMapHandler->GetSavedMapCollection();
		cSerializeClass::SaveToFile(pData,asFile,"SaveGame");
		hplDelete(pData);
	}


	// Save snapshot?
	if(abSaveSnapshot)
	{
		tWString sFileExt = cString::GetFileExtW(asFile);
		tWString sFileName = cString::SubW(asFile,0, asFile.size()-(sFileExt.size()+1)) +  _W(".jpg");

		cEngine *pEngine = gpBase->mpEngine;
		
		cBitmap *pBmp = pEngine->GetGraphics()->GetLowLevel()->CopyFrameBufferToBitmap();
		pEngine->GetResources()->GetBitmapLoaderHandler()->SaveBitmap(pBmp,sFileName,0);
		hplDelete(pBmp);
	}

	Log("-------- END SAVE ---------\n");

}

//-----------------------------------------------------------------------

void cLuxSaveHandler::FlushPendingSaves()
{
	if(mSaveHandlerThreadClass.IsRunning())
		mSaveHandlerThreadClass.ProcessPendingSaves();
}

//-----------------------------------------------------------------------

bool cLuxSaveHandler::LoadGameFromFile(const tWString& asFile)
{
	// Loading can destroy the live saved-map collection on Vita. Ensure no
	// queued/background save still points at it, and release the queued snapshot
	// memory before starting deserialization. This also protects direct loads
	// from the load-game menu, which do not pass through AutoLoad().
	FlushPendingSaves();

	tString sLogFile;
	tWString sResolvedFile;
	try
	{
		sLogFile = cString::To8Char(asFile);
		sResolvedFile = asFile;
	}
	catch(const std::bad_alloc&)
	{
		Error("Out of memory while preparing a save-game load.\n");
		return false;
	}

	Log("-------- BEGIN LOAD FROM %s ---------\n", sLogFile.c_str());

	bool bWorldPreparedForLoad = false;
	cLuxMap *pPreparedMap = NULL;
#if defined(HPL2_VITA)
	cLuxSaveMapHeader saveHeader;
	cLuxMap *pResidentMap = gpBase->mpMapHandler->GetCurrentMap();
	bool bReuseResidentMap = false;
	cLuxModelCache residentRestoreCache;
	try
	{
		if(!LuxReadVitaSaveMapHeader(asFile, sResolvedFile, saveHeader))
		{
			Error("Save '%s' has no valid bounded map header.\n",
				sLogFile.c_str());
			return false;
		}
		bReuseResidentMap = pResidentMap != NULL &&
			LuxSaveHeaderPolicy::MatchesResidentMap(saveHeader,
				gpBase->mpMapHandler->GetMapFolder(),
				pResidentMap->GetFileName());
	}
	catch(const std::bad_alloc&)
	{
		Error("Out of memory while reading save header '%s'.\n",
			sLogFile.c_str());
		return false;
	}
	catch(...)
	{
		Error("Unexpected failure while reading save header '%s'.\n",
			sLogFile.c_str());
		return false;
	}

	gpBase->mpLoadScreenHandler->DrawMenuScreen();
	gpBase->mpMapHandler->DestroyDataCache();

	try
	{
		// Every operation below destroys live state. Any failure must terminate
		// through the normal fatal-error path rather than return to a partial world.
		// A cross-map load still releases the complete resident map so its allocations
		// can coalesce before the destination's map XML is read. A same-map load keeps
		// only the resident static shell and avoids parsing that map XML a second time.
		bWorldPreparedForLoad = true;
		if(pResidentMap != NULL)
		{
			if(bReuseResidentMap)
			{
				// Prepared loading will recreate every module-owned world object.
				// Drop those references before deleting the save-owned entities.
				gpBase->RunModuleMessage(
					eLuxUpdateableMessage_DestroyWorldEntities,
					pResidentMap);
			}
			else
			{
				gpBase->mpMapHandler->DestroyMap(pResidentMap, false);
				pResidentMap = NULL;
			}
			LuxResetPreparedSaveGameplaySystems();

			if(bReuseResidentMap)
			{
				// Keep dynamic entity meshes, textures, and animations resident until
				// the saved entities have been recreated. The static world retains its
				// own resources independently.
				residentRestoreCache.Create(pResidentMap);
				pResidentMap->DestroyAllEntities();
				pResidentMap->GetWorld()->DestroyAllSoundEntities();
				pResidentMap->GetWorld()->DestroyAllParticleSystems();
				// cLuxMapHandler retains sole ownership. This is only a non-owning
				// handoff to the prepared-load apply path.
				pPreparedMap = pResidentMap;
			}
		}

		// Stop-and-fade APIs defer deletion until a later update. No dynamic world
		// state may remain while the large save DOM is materialized.
		gpBase->mpEngine->GetSound()->GetSoundHandler()->ClearAll();
		gpBase->mpEngine->GetSound()->GetMusicHandler()->ClearAll();
		gpBase->mpEngine->GetResources()->GetSoundManager()->DestroyUnused(0);
		gpBase->mpEngine->GetResources()->GetSoundEntityManager()->DestroyUnused(0);
		gpBase->mpEngine->GetResources()->GetParticleManager()->DestroyUnused(0);
		gpBase->mpHelpFuncs->CleanupData();

		gpBase->mpMapHandler->SetMapFolder(saveHeader.msMapFolder);
		if(pPreparedMap == NULL)
		{
			pPreparedMap = gpBase->mpMapHandler->LoadMap(
				saveHeader.msMapFile, false);
			if(pPreparedMap == NULL)
				FatalError("Could not prepare quicksave map '%s'\n",
					saveHeader.msMapFile.c_str());
			// Static lights and geometry belong to the shell. Authored sound and
			// particle instances are reconstructed from the save and must not overlap.
			pPreparedMap->GetWorld()->DestroyAllSoundEntities();
			pPreparedMap->GetWorld()->DestroyAllParticleSystems();
		}
	}
	catch(const std::bad_alloc&)
	{
		FatalError("Not enough memory to load save '%s'.\n",
			sLogFile.c_str());
		return false;
	}
	catch(...)
	{
		FatalError("Could not load save '%s'.\n",
			sLogFile.c_str());
		return false;
	}
#endif

	cLuxSaveGame_SaveData *pSaveGame = NULL;
	bool bLoaded = false;
	bool bLoadOutOfMemory = false;
	bool bLoadUnexpectedFailure = false;
	try
	{
		pSaveGame = hplNew(cLuxSaveGame_SaveData, ());
		//cSerializeClass::SetLog(true);
		bLoaded = cSerializeClass::LoadFromFile(pSaveGame, sResolvedFile);
		//cSerializeClass::SetLog(false);
	}
	catch(const std::bad_alloc&)
	{
		bLoadOutOfMemory = true;
	}
	catch(...)
	{
		bLoadUnexpectedFailure = true;
	}

	if(bLoaded == false)
	{
		LuxDestroyLoadedSaveData(pSaveGame);
#if defined(HPL2_VITA)
		// The low-memory Vita path deliberately replaces the current world with an
		// unapplied static shell before parsing. Continuing after a corrupt/truncated
		// save would leave no playable world, so terminate through FatalError.
		if(bWorldPreparedForLoad)
		{
			FatalError("Could not load save '%s'.\n",
				sLogFile.c_str());
		}
#endif
		if(bLoadOutOfMemory)
			Error("Out of memory while loading save '%s'.\n", sLogFile.c_str());
		else if(bLoadUnexpectedFailure)
			Error("Unexpected failure while loading save '%s'.\n", sLogFile.c_str());
		else
			Error("Save '%s' could not be deserialized.\n", sLogFile.c_str());
		return false;
	}

	// The legacy serializer accepts a well-formed document even when a required
	// member is absent. Never transfer a null saved-map collection into the live
	// map handler: later map access assumes this object exists and would turn a
	// malformed save into a null dereference.
	if(pSaveGame->mpSavedMaps == NULL)
	{
		LuxDestroyLoadedSaveData(pSaveGame);
#if defined(HPL2_VITA)
		if(bWorldPreparedForLoad)
		{
			FatalError("Save '%s' is incomplete.\n",
				sLogFile.c_str());
		}
#endif
		Error("Save '%s' is missing its saved-map collection.\n",
			sLogFile.c_str());
		return false;
	}

#if defined(HPL2_VITA)
	if(pSaveGame->msMapFolder != saveHeader.msMapFolder ||
		pSaveGame->mMap.msFileName != saveHeader.msMapFile)
	{
		LuxDestroyLoadedSaveData(pSaveGame);
		FatalError("Save map header mismatch in '%s'.\n",
			sLogFile.c_str());
		return false;
	}
#endif

	bool bApplied = false;
	bool bApplyOutOfMemory = false;
	bool bApplyUnexpectedFailure = false;
	try
	{
		LoadSaveGameData(pSaveGame, bWorldPreparedForLoad, pPreparedMap);
		bApplied = true;
	}
	catch(const std::bad_alloc&)
	{
		bApplyOutOfMemory = true;
	}
	catch(...)
	{
		bApplyUnexpectedFailure = true;
	}
	if(!bApplied)
	{
		LuxDestroyLoadedSaveData(pSaveGame);
#if defined(HPL2_VITA)
		if(bWorldPreparedForLoad)
		{
			FatalError("Could not apply save '%s'.\n",
				sLogFile.c_str());
		}
#endif
		if(bApplyOutOfMemory)
			Error("Out of memory while applying save '%s'.\n", sLogFile.c_str());
		else if(bApplyUnexpectedFailure)
			Error("Unexpected failure while applying save '%s'.\n", sLogFile.c_str());
		return false;
	}
	LuxDestroyLoadedSaveData(pSaveGame);

	Log("-------- END LOAD ---------\n");
	return true;
}

//-----------------------------------------------------------------------

bool cLuxSaveHandler::AutoSave()
{
	//////////////////////
	// HARDMODE
	if (gpBase->mbHardMode)
		return true;


	DeleteOldestSaveFiles(gpBase->msProfileSavePath, mlMaxAutoSaves);
	
	SaveGameToFile(gpBase->msProfileSavePath+GetSaveName(_W("AutoSave")));

	return true;
}


//-----------------------------------------------------------------------

bool cLuxSaveHandler::AutoLoad(bool abResetProgressLogger)
{
	// Wait until any pending save is done.
	FlushPendingSaves();
	
	//Get newest file (if any!)
	tWString sFile = GetNewestSaveFile(gpBase->msProfileSavePath);
	if(sFile == _W(""))
	{
		Error("Could not find a save file in '%s'!\n", cString::To8Char(gpBase->msProfileSavePath).c_str());
		return false;
	}
	
	////////////////////////////////
	// HARDMODE
	if (gpBase->mbHardMode)
	{
		if (sFile.find(_W("HardMode")) == tWString::npos)
		{
			Error("Could not find a hard mode save file in '%s'!\n", cString::To8Char(gpBase->msProfileSavePath).c_str());
			return false;
		}
	}


	//Reset the progress logger.
	if(abResetProgressLogger)
	{
		gpBase->mpProgressLogHandler->CreateAndResetLogFile();
	}


	return LoadGameFromFile(gpBase->msProfileSavePath+sFile);
}

//-----------------------------------------------------------------------

bool cLuxSaveHandler::SaveFileExists()
{
	if(gpBase->msProfileSavePath==_W("")) return false;

	return GetNewestSaveFile(gpBase->msProfileSavePath)!=_W("");
}

//-----------------------------------------------------------------------

//////////////////////
// HARDMODE
bool cLuxSaveHandler::HardModeSave()
{
	SaveGameToFile(gpBase->msProfileSavePath + GetSaveName(_W("HardMode")));
	return true;
}

//-----------------------------------------------------------------------

cLuxSaveGame_SaveData *cLuxSaveHandler::CreateSaveGameData()
{
	cLuxSaveGame_SaveData *pSave = hplNew(cLuxSaveGame_SaveData, ());

	/////////////////////
	// HARDMODE

	pSave->mbHardmode = gpBase->mbHardMode;

	////////////////////

	pSave->msMapFolder = gpBase->mpMapHandler->GetMapFolder();

	pSave->mInventory.FromInventory(gpBase->mpInventory);
	pSave->mJournal.FromJournal(gpBase->mpJournal);
    pSave->mPlayer.FromPlayer(gpBase->mpPlayer);
	pSave->mMap.FromMap(gpBase->mpMapHandler->GetCurrentMap());
	pSave->mMusicHandler.FromMusicHandler(gpBase->mpMusicHandler);
	pSave->mEffectHandler.FromEffectHandler(gpBase->mpEffectHandler);
	pSave->mGlobalDataHandler.FromGlobalDataHandler(gpBase->mpGlobalDataHandler);
	pSave->mHintHandler.FromHintHandler(gpBase->mpHintHandler);
	pSave->mInsanityHandler.FromInsanityHandler(gpBase->mpInsanityHandler);
	pSave->mLoadScreenHandler.FromLoadScreenHandler(gpBase->mpLoadScreenHandler);

	return pSave;
}

//-----------------------------------------------------------------------

void cLuxSaveHandler::LoadSaveGameData(cLuxSaveGame_SaveData *apSave,
	bool abWorldPreparedForLoad, cLuxMap *apPreparedMap)
{
	Log("LOADING SAVE GAME!\n");

	cLuxMap *pOldMap = NULL;
	cLuxMap *pCurrentMap = gpBase->mpMapHandler->GetCurrentMap();

	//////////////////////////////////////
	// Draw loading screen
	if(abWorldPreparedForLoad == false)
		gpBase->mpLoadScreenHandler->DrawMenuScreen();

	//////////////////////////////////////
	// Destroy cache data
	if(abWorldPreparedForLoad == false)
		gpBase->mpMapHandler->DestroyDataCache();

	///////////////////
	// Reset stuff (A better way to do this? Some weak reset that can be broadcasted?)
	if(pCurrentMap && abWorldPreparedForLoad == false)
	{
		gpBase->RunModuleMessage(eLuxUpdateableMessage_DestroyWorldEntities, pCurrentMap);

		gpBase->mpPlayer->Reset();
		gpBase->mpInventory->Reset();
		gpBase->mpJournal->Reset();
		gpBase->mpMusicHandler->Reset();
		gpBase->mpMessageHandler->Reset();
		gpBase->mpEffectHandler->Reset();
		gpBase->mpGlobalDataHandler->Reset();
		gpBase->mpHintHandler->Reset();
		gpBase->mpInsanityHandler->Reset();
		gpBase->mpLoadScreenHandler->Reset();
		gpBase->mpMapHandler->GetSavedMapCollection()->Reset();

		gpBase->mpEngine->GetSound()->GetSoundHandler()->StopAll(eSoundEntryType_World | eSoundEntryType_Gui);
		gpBase->mpEngine->GetSound()->GetMusicHandler()->Stop(100.0f);
	}
	///////////////////
	// Save cache
	cLuxModelCache cache;
#if !defined(HPL2_VITA)
	cache.Create();
#endif
#if defined(HPL2_VITA)
	// A full Vita save contains enough per-entity state that cold, one-by-one
	// resource creation can fragment the remaining heap before a demanding map
	// has been reconstructed. Preload the authored entities once, pin their
	// meshes/textures/animations, then discard only those temporary instances.
	// The final entities are still freshly created from the save below, preserving
	// the original restore semantics while avoiding late resource-allocation peaks.
	cLuxModelCache vitaRestoreCache;
#endif

	///////////////////
	// Setup variables
	tString msOldMapFolder = gpBase->mpMapHandler->GetMapFolder();
    gpBase->mpMapHandler->SetMapFolder(apSave->msMapFolder);

	///////////////////
	// Load script files

	gpBase->mpInventory->LoadScript();
	gpBase->mpGlobalDataHandler->LoadScript();
	
	///////////////////
	// Load new map
	const bool bPreparedCurrentMap = apPreparedMap != NULL &&
		apPreparedMap == pCurrentMap;
	if(	bPreparedCurrentMap == false &&
		(pCurrentMap==NULL ||
		msOldMapFolder != gpBase->mpMapHandler->GetMapFolder() || 
		pCurrentMap->GetFileName() != apSave->mMap.msFileName))
	{
#if defined(HPL2_VITA)
		// Do not keep an unrelated world or its cache resident while the save
		// snapshot and destination map are both in memory.
		cache.Destroy();
		if(pCurrentMap)
		{
			gpBase->mpMapHandler->DestroyMap(pCurrentMap, false);
			pCurrentMap = NULL;
		}
#endif
		cLuxMap *pNewMap = apPreparedMap;
		if(pNewMap == NULL)
		{
			pNewMap = gpBase->mpMapHandler->LoadMap(apSave->mMap.msFileName,
#if defined(HPL2_VITA)
				true
#else
				false
#endif
			);
		}
		if(pNewMap==NULL) FatalError("Could not load quicksave map '%s'\n", apSave->mMap.msFileName.c_str());

#if defined(HPL2_VITA)
		if(apPreparedMap == NULL)
		{
			// Legacy Vita entry path: pin only resource data, then discard the
			// temporary authored instances. Normal loads now arrive with a static-only
			// preflight shell and skip this high-water allocation path entirely.
			vitaRestoreCache.Create(pNewMap);
			pNewMap->DestroyAllEntities();
		}
		pNewMap->GetWorld()->DestroyAllSoundEntities();
		pNewMap->GetWorld()->DestroyAllParticleSystems();
#endif
	
		// Destroy old and set new
#if !defined(HPL2_VITA)
		if(pCurrentMap) gpBase->mpMapHandler->DestroyMap(pCurrentMap, false);
#endif
		gpBase->mpMapHandler->SetCurrentMap(pNewMap, false, false,"");

		pCurrentMap = pNewMap;

#if !defined(HPL2_VITA)
		pCurrentMap->GetWorld()->DestroyAllSoundEntities();
		pCurrentMap->GetWorld()->DestroyAllParticleSystems();
#endif
	}
	/////////////////////
	//Clear current
	else
	{
		if(bPreparedCurrentMap == false)
		{
#if defined(HPL2_VITA)
			// The prepared same-map path was stripped and its dynamic resources were
			// pinned before parsing. The legacy entry path still needs this local cache.
			if(abWorldPreparedForLoad == false)
				cache.Create(pCurrentMap);
#endif
			pCurrentMap->DestroyAllEntities();

			pCurrentMap->GetWorld()->DestroyAllSoundEntities();
			pCurrentMap->GetWorld()->DestroyAllParticleSystems();

			//Destroy all to be destroyed particle systems
			cParticleSystemIterator partIt =
				pCurrentMap->GetWorld()->GetParticleSystemIterator();
			while(partIt.HasNext())
			{
				cParticleSystem *pPS = partIt.Next();
				if(pPS->IsDying()) pPS->KillInstantly();
			}
		}

		//TODO: Destroy all special in player (???)
		
		// Create map data
		gpBase->RunModuleMessage(eLuxUpdateableMessage_CreateWorldEntities, pCurrentMap);
	}
	
	///////////////////
	// Load save data
	apSave->mMap.ToMap(pCurrentMap);
	apSave->mHintHandler.ToHintHandler(pCurrentMap, gpBase->mpHintHandler);
	apSave->mPlayer.ToPlayer(pCurrentMap, gpBase->mpPlayer);
	apSave->mInventory.ToInventory(pCurrentMap, gpBase->mpInventory);
	apSave->mJournal.ToJournal(pCurrentMap, gpBase->mpJournal);
	apSave->mMusicHandler.ToMusicHandler(pCurrentMap, gpBase->mpMusicHandler);
	apSave->mEffectHandler.ToEffectHandler(pCurrentMap, gpBase->mpEffectHandler);
	apSave->mGlobalDataHandler.ToGlobalDataHandler(pCurrentMap, gpBase->mpGlobalDataHandler);
	apSave->mInsanityHandler.ToInsanityHandler(pCurrentMap, gpBase->mpInsanityHandler);
	apSave->mLoadScreenHandler.ToLoadScreenHandler(pCurrentMap, gpBase->mpLoadScreenHandler);
							 
	///////////////////
	// Load saved maps
	cLuxSavedGameMapCollection *pSavedMaps = apSave->mpSavedMaps;
	apSave->mpSavedMaps = NULL;
	gpBase->mpMapHandler->SetSavedMapCollection(pSavedMaps);
	
	///////////////////
	//Hardmode
	gpBase->mbHardMode = apSave->mbHardmode;

	//////////////////////////////////
	//Clean up
	gpBase->mpHelpFuncs->CleanupData();
	
	///////////////////
	// Destroy cache
	cache.Destroy();

}

//-----------------------------------------------------------------------

tWString cLuxSaveHandler::GetProperSaveName(const tWString &asFile)
{
	tWString sProperName;

	tWStringVec vSaveNameStrings;
	tWString sSeparator = _W("_");
	cString::GetStringVecW(asFile, vSaveNameStrings, &sSeparator);

	if(vSaveNameStrings.size() != 9) return _W("INVALID SAVE FILE SYNTAX");

	// Store prefix
	sProperName = vSaveNameStrings[0];
	sProperName += _W(" ");

	// Store map name
	sProperName += _W("- ") + kTranslate("Levels", cString::To8Char(vSaveNameStrings[1])) + _W(" -") ;
	sProperName += _W(" ");

	// Store date
	sProperName += vSaveNameStrings[4] + _W("/") + vSaveNameStrings[3] + _W("-") + vSaveNameStrings[2];
	sProperName += _W(" ");

	// Store time, adding a padding '0' if only one char
	for(int i=5; i<=7; ++i)
		if(vSaveNameStrings[i].size()==1) vSaveNameStrings[i] = _W("0")+vSaveNameStrings[i];
	sProperName += vSaveNameStrings[5] + _W(":") + vSaveNameStrings[6] + _W(":")+ vSaveNameStrings[7];

	return sProperName;
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

tWString cLuxSaveHandler::GetSaveName(const tWString &asPrefix)
{
	cLuxMap *pCurrentMap = gpBase->mpMapHandler->GetCurrentMap();

	tString sMapName = pCurrentMap->GetDisplayNameEntry();
	if(sMapName == "") sMapName = "NULL";

	cDate currentDate = cPlatform::GetDate();
	tWString sFileName =	asPrefix+ _W("_") +
							cString::To16Char(sMapName) + _W("_") +
							cString::ToStringW(currentDate.year)+_W("_") +
							cString::ToStringW(currentDate.month+1)+_W("_") +
							cString::ToStringW(currentDate.month_day)+_W("_") +
							cString::ToStringW(currentDate.hours)+_W("_") +
							cString::ToStringW(currentDate.minutes)+_W("_") +
							cString::ToStringW(currentDate.seconds)+_W("_") +
							cString::ToStringW(mlSaveNameCount)+
							_W(".sav");
	mlSaveNameCount++;
	if(mlSaveNameCount >= 100 || currentDate!=mLatestSaveDate) mlSaveNameCount =0;

	mLatestSaveDate = currentDate;

	return sFileName;
}

void cLuxSaveHandler::DeleteOldestSaveFiles(const tWString &asFolder, int alMax)
{
	//////////////////////////
	// Get save files
	tWStringList lstFiles;
	cPlatform::FindFilesInDir(lstFiles, asFolder, _W("*.sav"));

	//////////////////////////
	// If more than max, delete the oldest. Continue until delete failed or size is below max.
	size_t lLastSize = 0;
	while( (int)lstFiles.size() >= alMax && lLastSize != lstFiles.size())
	{
		cDate oldestDate;
		tWStringListIt oldestIt = lstFiles.end();
		tWString sOldestPath;

		bool bFirst = true;

		//////////////////////////////////////////
		//Iterate the files and look for oldest
		for(tWStringListIt it = lstFiles.begin(); it != lstFiles.end(); ++it)
		{
			tWString sFile = *it;
			tWString sPath = asFolder + sFile;
			cDate fileDate = cPlatform::FileCreationDate(sPath);

			//Log(" '%s' date: %s\n", cString::To8Char(sFile).c_str(), fileDate.ToString().c_str());

			if(bFirst || fileDate < oldestDate)
			{
				bFirst = false;
				oldestDate = fileDate;
				sOldestPath = sPath;
				oldestIt = it;
			}
		}

		//////////////////////////////////////////
		//Delete the oldest file and remove from list.
		//Log("Oldest: '%s'\n", cString::To8Char(sOldestPath).c_str());
		lLastSize = lstFiles.size();
		if(oldestIt != lstFiles.end())
		{
			cPlatform::RemoveFile(sOldestPath);
			lstFiles.erase(oldestIt);
		}
	}

}

tWString cLuxSaveHandler::GetNewestSaveFile(const tWString &asFolder)
{
	//////////////////////////
	// Get save files
	tWStringList lstFiles;
	cPlatform::FindFilesInDir(lstFiles, asFolder, _W("*.sav"));

	if(lstFiles.empty()) return _W("");

	cDate newestDate;
	tWString sNewestFile;
	bool bFirst = true;

	//////////////////////////////////////////
	//Iterate the files and look for newest
	for(tWStringListIt it = lstFiles.begin(); it != lstFiles.end(); ++it)
	{
		tWString sFile = *it;
		tWString sPath = asFolder + sFile;
		cDate fileDate = cPlatform::FileModifiedDate(sPath);

		if(bFirst || fileDate > newestDate)
		{
			bFirst = false;
			newestDate = fileDate;
			sNewestFile = sFile;
		}
	}

	return sNewestFile;
}
