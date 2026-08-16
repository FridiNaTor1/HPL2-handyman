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

#include "LuxMainMenu_CustomStory.h"

#include "LuxInputHandler.h"
#include "LuxSaveHandler.h"
#include "LuxProgressLogHandler.h"
#include "LuxCustomStoryAndroidBridge.h"

#include <cstdio>
#include <system_error>


//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxMainMenu_CustomStory::cLuxMainMenu_CustomStory(cGuiSet* apGuiSet, cGuiSkin* apGuiSkin) : iLuxMainMenuWindow(apGuiSet, apGuiSkin)
{
	mvWindowSize = cVector2f(600,440);

	mpStory = NULL;
}

//-----------------------------------------------------------------------

cLuxMainMenu_CustomStory::~cLuxMainMenu_CustomStory()
{
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxMainMenu_CustomStory::CreateGui()
{
	//////////////////////////
	//Window
	mpWindow = mpGuiSet->CreateWidgetWindow(eWidgetWindowButtonFlag_None,cVector3f(0,0,5),mvWindowSize, _W(""));
	//mpWindow->AddCallback(eGuiMessage_OnUpdate, this, kGuiCallback(WindowOnUpdate));

	float fBorderSize = 15;
	cVector3f vPos = cVector3f(fBorderSize, 60+fBorderSize, 0.1f);

	mpIPicture = mpGuiSet->CreateWidgetImage("", cVector3f(6,75,0.05f), cVector2f(588,360), eGuiMaterial_Alpha, false, mpWindow);
	mpIPicture->SetColorMul(cColor(1,0.65f));
	
	mpLAuthor = mpGuiSet->CreateWidgetLabel(vPos+cVector3f(50,-50,0), 0, _W(" "), mpWindow);
	cWidgetFrame* pFDescription = mpGuiSet->CreateWidgetFrame(vPos + cVector3f(0,10,0), cVector2f(420,345), false, mpWindow, false, true);
	mpLDesc = mpGuiSet->CreateWidgetLabel(0, pFDescription->GetSize()-cVector2f(20,10), _W(""), pFDescription);
	mpLDesc->SetWordWrap(true);

	mvButtons.clear();

	tWStringVec vLabels;
	vLabels.push_back(kTranslate("MainMenu","Continue"));
	vLabels.push_back(kTranslate("CustomStory","Start"));
	vLabels.push_back(kTranslate("MainMenu","Load Game"));
	vLabels.push_back(kTranslate("Global","Cancel"));

	float fButtonWidth = 0;
	cWidgetButton* pButton = mpGuiSet->CreateWidgetButton(0,cVector2f(fButtonWidth,30),_W(""), mpWindow);

	//////////////////////////////////////////////////////////////
	// Get longest label string and set button width accordingly
	for(int i=0;i<(int)vLabels.size();++i)
	{
		const tWString& sLabel = vLabels[i];
		float fLabelLength = pButton->GetDefaultFontType()->GetLength(pButton->GetDefaultFontSize(), 
																		sLabel.c_str());

		if(fButtonWidth < fLabelLength)
			fButtonWidth = fLabelLength;
	}
	
	//////////////////////////
	//Buttons
	fButtonWidth += 20.0f;
	float fButtonHeight = 30.0f;
	float fButtonSepp = 3;

	bool bSaveGameExists = gpBase->mpSaveHandler->SaveFileExists();

	vPos.x = mpWindow->GetSize().x - fButtonWidth-fButtonSepp-5;
	vPos.y = mpWindow->GetSize().y*0.5f - 25 - 10;

	//Continue
	pButton->SetPosition(vPos);
	pButton->SetSize(cVector2f(fButtonWidth, fButtonHeight));
	pButton->SetText(vLabels[0]);
	pButton->AddCallback(eGuiMessage_ButtonPressed,this, kGuiCallback(PressContinue));

	mvButtons.push_back(pButton);
	
	vPos.y += fButtonHeight + fButtonSepp*2;

	//Start
	pButton  = mpGuiSet->CreateWidgetButton(vPos,cVector2f(fButtonWidth,fButtonHeight),vLabels[1],mpWindow);
	pButton->AddCallback(eGuiMessage_ButtonPressed,this, kGuiCallback(PressStart));

	mvButtons.push_back(pButton);

	vPos.y += fButtonHeight + fButtonSepp*2;

	//Load game
	pButton  = mpGuiSet->CreateWidgetButton(vPos,cVector2f(fButtonWidth,fButtonHeight),vLabels[2],mpWindow);
	pButton->AddCallback(eGuiMessage_ButtonPressed,this, kGuiCallback(PressLoadGame));

	mvButtons.push_back(pButton);

	vPos.y += fButtonHeight + fButtonSepp*2;

	//Back
	pButton  = mpGuiSet->CreateWidgetButton(vPos,cVector2f(fButtonWidth,fButtonHeight),vLabels[3],mpWindow);
	pButton->AddCallback(eGuiMessage_ButtonPressed,this, kGuiCallback(PressBack));

	mvButtons.push_back(pButton);
}

//-----------------------------------------------------------------------

void cLuxMainMenu_CustomStory::SetCurrentStory(cLuxCustomStorySettings* apStory)
{
	if(mpStory==apStory)
		return;

	if(apStory==NULL)
	{
		gpBase->SetCustomStory(NULL);
		return;
	}

	mpStory = apStory;
	mpStory->SetActive();

	tWString sBy = kTranslate("CustomStory", "By");
	tWString sName, sAuthor, sDescription;
		
	// Retrieve story name
	sName = mpStory->msName;
	if(sName==_W(""))
		sName = kTranslate("CustomStory", "NoName");

	// Retrieve author name
	sAuthor = mpStory->msAuthor;
	if(sAuthor==_W(""))
        sAuthor = kTranslate("CustomStory", "NoAuthor");

	// Retrieve description
	sDescription = kTranslate("CustomStoryMain", "Description");
	if(sDescription==_W(""))
		sDescription = kTranslate("CustomStory", "NoDescription");

	// Create picture
	if(mpStory->msImgFile!="")
	{
		cGuiGfxElement* pGfx = mpIPicture->GetImage();
		if(pGfx)
		{
			mpGui->DestroyGfx(pGfx);
			pGfx = NULL;
		}

		iTexture* pTex = gpBase->mpEngine->GetResources()->GetTextureManager()->Create2D(mpStory->msImgFile, false, eTextureType_Rect);
		if(pTex)
			pGfx = mpGui->CreateGfxTexture(pTex, true, eGuiMaterial_Alpha);

		mpIPicture->SetImage(pGfx);
	}
		

	mpWindow->SetText(sName);
	mpLAuthor->SetText(sBy + _W(" ") + sAuthor);
	mpLDesc->SetText(sDescription);

	////////////////////////////////////////////////////
	// Set up buttons (positioning and visibility)
	if(mvButtons.empty())
		return;

	float fButtonSep = 3.0f;
	bool bSaveFileExists = gpBase->mpSaveHandler->SaveFileExists();
	tBoolVec vButtonAffectedBySave;
	// Continue button
	vButtonAffectedBySave.push_back(true);
	// Start button
	vButtonAffectedBySave.push_back(false);
	// Load game button
	vButtonAffectedBySave.push_back(true);
	// Cancel button
	vButtonAffectedBySave.push_back(false);


	cVector3f vButtonPos = mvButtons[0]->GetLocalPosition();
	for(int i=0;i<(int)mvButtons.size();++i)
	{
        cWidgetButton* pButton = mvButtons[i];

		// If button is not affected by the presence of save files or there are save files, the button will be active
		bool bButtonActive = (vButtonAffectedBySave[i]==false || bSaveFileExists);

		pButton->SetEnabled(bButtonActive);
		pButton->SetVisible(bButtonActive);

		if(bButtonActive==false)
			continue;

		pButton->SetPosition(vButtonPos);

		vButtonPos.y += pButton->GetSize().y + fButtonSep*2;
	}
}


//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxMainMenu_CustomStory::OnSetActive(bool abX)
{
}

//-----------------------------------------------------------------------

bool cLuxMainMenu_CustomStory::PressContinue(iWidget* apWidget, const cGuiMessageData& aData)
{
	gpBase->mpInputHandler->ChangeState(eLuxInputState_Game);

	if(gpBase->mpUserConfig==NULL)
	{
		gpBase->CreateProfile(gpBase->msDefaultProfileName);
		gpBase->SetProfile(gpBase->msDefaultProfileName);
		gpBase->InitUserConfig();
	}

	gpBase->mpEngine->GetUpdater()->SetContainer("Default");
	gpBase->mpEngine->GetUpdater()->BroadcastMessageToAll(eUpdateableMessage_Reset);

	gpBase->mpSaveHandler->AutoLoad(true);

	return true; 
}
kGuiCallbackDeclaredFuncEnd(cLuxMainMenu_CustomStory, PressContinue);

//-----------------------------------------------------------------------

bool cLuxMainMenu_CustomStory::PressStart(iWidget* apWidget, const cGuiMessageData& aData)
{
	//////////////////////////////////////////////////////
	// Create save folder if not already present
	tWString sProfileCustomSaveFolder = gpBase->msMainProfileSavePath + _W("custom");
	if(cPlatform::FolderExists(sProfileCustomSaveFolder)==false)
		cPlatform::CreateFolder(sProfileCustomSaveFolder);
	else
	{
		if(cPlatform::FolderExists(gpBase->msProfileSavePath)==false)
			cPlatform::CreateFolder(gpBase->msProfileSavePath);
	}

	gpBase->StartCustomStory();

	return true;
}
kGuiCallbackDeclaredFuncEnd(cLuxMainMenu_CustomStory, PressStart);

//-----------------------------------------------------------------------

bool cLuxMainMenu_CustomStory::PressLoadGame(iWidget* apWidget, const cGuiMessageData& aData)
{
	gpBase->mpMainMenu->SetWindowActive(eLuxMainMenuWindow_LoadGame);
	return true; 
}
kGuiCallbackDeclaredFuncEnd(cLuxMainMenu_CustomStory, PressLoadGame);

//-----------------------------------------------------------------------

bool cLuxMainMenu_CustomStory::PressBack(iWidget* apWidget, const cGuiMessageData& aData)
{
	SetCurrentStory(NULL);
	gpBase->mpMainMenu->SetWindowActive(eLuxMainMenuWindow_CustomStoryList);

	return true; 
}
kGuiCallbackDeclaredFuncEnd(cLuxMainMenu_CustomStory, PressBack);

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxMainMenu_CustomStoryList::cLuxMainMenu_CustomStoryList(cGuiSet *apGuiSet, cGuiSkin *apGuiSkin, cLuxMainMenu_CustomStory* apWindow) : iLuxMainMenuWindow(apGuiSet, apGuiSkin)
{
	mvWindowSize = cVector2f(600,440);

	mpStoryWindow = apWindow;
	mpImportButton = NULL;
	mbImportRunning.store(false);
	mbImportCancelRequested.store(false);
	mbImportFinished = false;
	mbAndroidPickerOutstanding = false;
	cLuxCustomStoryAndroidPickerSnapshot pickerSnapshot;
	LuxCustomStoryAndroid_GetPickerSnapshot(pickerSnapshot);
	mlAndroidPickerSequence = pickerSnapshot.mlSequence;
}

//-----------------------------------------------------------------------

cLuxMainMenu_CustomStoryList::~cLuxMainMenu_CustomStoryList()
{
	mbImportCancelRequested.store(true, std::memory_order_relaxed);
	if(mImportThread.joinable()) mImportThread.join();
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxMainMenu_CustomStoryList::CreateGui()
{
	//////////////////////////
	//Window
	mpWindow = mpGuiSet->CreateWidgetWindow(eWidgetWindowButtonFlag_None,cVector3f(0,0,5),mvWindowSize,kTranslate("MainMenu","Custom Map"));
	mpWindow->AddCallback(eGuiMessage_OnUpdate, this, kGuiCallback(WindowOnUpdate));

	float fBorderSize = 15;
	cVector3f vPos = cVector3f(fBorderSize, 60+fBorderSize, 0.1f);

	//////////////////////////
	//Custom story list
	mpLBStories = mpGuiSet->CreateWidgetListBox(vPos+cVector3f(0,0,1), cVector2f((mvWindowSize.x-fBorderSize*2),300), mpWindow);
	mpLBStories->AddCallback(eGuiMessage_SelectionChange, this, kGuiCallback(SelectStory));
	mpLBStories->AddCallback(eGuiMessage_SelectionDoubleClick, this, kGuiCallback(PressOK));

	//////////////////////////
	//Buttons
	float fButtonWidth = 80;
	float fButtonSepp = 3;

	vPos.x = mpWindow->GetSize().x - fButtonWidth*2-fButtonSepp-5;
	vPos.y = mpWindow->GetSize().y - 25 - 10;

	//Import archive (the secure atomic installer is currently supported on
	//Linux and Android).
#if defined(LINUX) || defined(__ANDROID__)
	mpImportButton = mpGuiSet->CreateWidgetButton(
		cVector3f(fBorderSize, vPos.y, vPos.z), cVector2f(205,30),
		_W("Import Custom Story"), mpWindow);
	mpImportButton->AddCallback(eGuiMessage_ButtonPressed, this,
		kGuiCallback(PressImport));
#endif

	//Start
	cWidgetButton* pButton  = mpGuiSet->CreateWidgetButton(vPos,cVector2f(fButtonWidth,30),kTranslate("Global","OK"),mpWindow);
	pButton->AddCallback(eGuiMessage_ButtonPressed,this, kGuiCallback(PressOK));

	//Cancel
	vPos.x += fButtonWidth + fButtonSepp;
	pButton = mpGuiSet->CreateWidgetButton(vPos,cVector2f(fButtonWidth,30),kTranslate("Global","Cancel"),mpWindow);
	pButton->AddCallback(eGuiMessage_ButtonPressed,this, kGuiCallback(PressCancel));
}

//-----------------------------------------------------------------------


void cLuxMainMenu_CustomStoryList::ExitPressed()
{
	if(mpGuiSet->PopUpIsActive()) return;

	gpBase->mpMainMenu->SetWindowActive(eLuxMainMenuWindow_LastEnum);
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxMainMenu_CustomStoryList::OnSetActive(bool abX)
{
	if(abX)
	{
		PopulateStoryList();
		PollAndroidPicker();
		PollArchiveImport();
	}
	else
		ClearStoryList();
}

//-----------------------------------------------------------------------

void cLuxMainMenu_CustomStoryList::PopulateStoryList()
{
	/////////////////////////////////////////////////
	// Clear list
	ClearStoryList();

#ifdef USERDIR_RESOURCES
	PopulateUserDirStoryList();
#endif

	tWString sPath = cString::AddSlashAtEndW(cString::To16Char(gpBase->msCustomStoryPath));

	tWStringList lstStoryDirs;
	cPlatform::FindFoldersInDir(lstStoryDirs, sPath, false);

	//////////////////////////////////////////////////////////////////////
	// Try to create a story using every dir under the custom story dir
	// the CreateFromPath method will take care of checking it is a valid entry
	tWStringListIt it = lstStoryDirs.begin();
	for(;it!=lstStoryDirs.end();++it)
	{
		const tWString& sStoryPath = sPath + *it;
		cLuxCustomStorySettings* pStory = hplNew(cLuxCustomStorySettings,());

		if(pStory->CreateFromPath(sStoryPath))
		{
			cWidgetItem* pItem = mpLBStories->AddItem(pStory->msName);
			pItem->SetUserData(pStory);
		}
		else
			hplDelete(pStory);
	}
}

//-----------------------------------------------------------------------

#ifdef USERDIR_RESOURCES
void cLuxMainMenu_CustomStoryList::PopulateUserDirStoryList()
{
	tWString sPath = cString::AddSlashAtEndW(gpBase->msUserResourceDir + cString::To16Char(gpBase->msCustomStoryPath));

	tWStringList lstStoryDirs;
	cPlatform::FindFoldersInDir(lstStoryDirs, sPath, false);

	//////////////////////////////////////////////////////////////////////
	// Try to create a story using every dir under the custom story dir
	// the CreateFromPath method will take care of checking it is a valid entry
	tWStringListIt it = lstStoryDirs.begin();
	for(;it!=lstStoryDirs.end();++it)
	{
		const tWString& sStoryPath = sPath + *it;
		cLuxCustomStorySettings* pStory = hplNew(cLuxCustomStorySettings,());

		if(pStory->CreateFromPath(sStoryPath))
		{
			cWidgetItem* pItem = mpLBStories->AddItem(pStory->msName);
			pItem->SetUserData(pStory);
		}
		else
			hplDelete(pStory);

	}
}
#endif


//-----------------------------------------------------------------------

void cLuxMainMenu_CustomStoryList::ClearStoryList()
{
	for(int i=0;i<mpLBStories->GetItemNum();++i)
	{
		cWidgetItem* pItem = mpLBStories->GetItem(i);

		cLuxCustomStorySettings* pStory = (cLuxCustomStorySettings*)pItem->GetUserData();
		hplDelete(pStory);
	}

	mpLBStories->ClearItems();
}

//-----------------------------------------------------------------------

void cLuxMainMenu_CustomStoryList::LoadStory(int alIdx)
{
	/*cWidgetItem* pItem = mpLBStories->GetItem(alIdx);
	if(pItem==NULL)
		return;

	gpBase->mpInputHandler->ChangeState(eLuxInputState_Game);

	gpBase->mpEngine->GetUpdater()->SetContainer("Default");
	gpBase->mpEngine->GetUpdater()->BroadcastMessageToAll(eUpdateableMessage_Reset);

	gpBase->mpProgressLogHandler->CreateAndResetLogFile();

	ExitCallback(NULL, cGuiMessageData(0));

	gpBase->StartGame("", "", "");
	*/
}

//-----------------------------------------------------------------------

bool cLuxMainMenu_CustomStoryList::WindowOnUpdate(iWidget* apWidget, const cGuiMessageData& aData)
{
	PollAndroidPicker();
	PollArchiveImport();
	return true; 
}
kGuiCallbackDeclaredFuncEnd(cLuxMainMenu_CustomStoryList, WindowOnUpdate);

//-----------------------------------------------------------------------

bool cLuxMainMenu_CustomStoryList::SelectStory(iWidget* apWidget, const cGuiMessageData& aData)
{
	return true; 
}
kGuiCallbackDeclaredFuncEnd(cLuxMainMenu_CustomStoryList, SelectStory);

//-----------------------------------------------------------------------

bool cLuxMainMenu_CustomStoryList::PressOK(iWidget* apWidget, const cGuiMessageData& aData)
{
	/////////////////////////////////////////////////////////////
	// Check if the list has a valid selection, and warn if not
	if(mpLBStories->GetSelectedItem()<0)
		mpGuiSet->CreatePopUpMessageBox(kTranslate("Global", "Warning"), 
										kTranslate("CustomStory", "NoValidStory"), 
										kTranslate("Global","OK"), _W(""), 
										NULL, NULL);
	else
		/*mpGuiSet->CreatePopUpMessageBox(kTranslate("Global", "Warning"), 
										kTranslate("CustomStory", "StartCustomQuestion"), 
										kTranslate("Global","OK"), kTranslate("Global","Cancel"), 
										this, kGuiCallback(LoadStoryCallback));
										*/

	{
		cWidgetItem* pItem = mpLBStories->GetItem(mpLBStories->GetSelectedItem());
		cLuxCustomStorySettings* pStory = (cLuxCustomStorySettings*)pItem->GetUserData();
		mpStoryWindow->SetCurrentStory(pStory);

		gpBase->mpMainMenu->SetWindowActive(eLuxMainMenuWindow_CustomStory);
	}

	return true; 
}
kGuiCallbackDeclaredFuncEnd(cLuxMainMenu_CustomStoryList, PressOK);

//-----------------------------------------------------------------------

bool cLuxMainMenu_CustomStoryList::PressCancel(iWidget* apWidget, const cGuiMessageData& aData)
{
	ExitCallback(NULL, cGuiMessageData(0));
	return true; 
}
kGuiCallbackDeclaredFuncEnd(cLuxMainMenu_CustomStoryList, PressCancel);

//-----------------------------------------------------------------------

bool cLuxMainMenu_CustomStoryList::PressImport(iWidget* apWidget,
	const cGuiMessageData& aData)
{
	if(mbImportRunning.load() || mbAndroidPickerOutstanding ||
		mpGuiSet->PopUpIsActive()) return true;

#ifdef __ANDROID__
	std::string error;
	if(!LuxCustomStoryAndroid_RequestArchivePicker(error))
	{
		mpGuiSet->CreatePopUpMessageBox(_W("Custom Story Import"),
			cString::To16Char(error), kTranslate("Global", "OK"), _W(""),
			NULL, NULL);
		return true;
	}
	mbAndroidPickerOutstanding = true;
	SetImportButtonBusy(true, _W("Choose an archive..."));
#elif defined(LINUX)
	mvPickedArchives.clear();
	cGuiPopUpFilePicker* picker = mpGuiSet->CreatePopUpLoadFilePicker(
		mvPickedArchives, false,
		cPlatform::GetSystemSpecialPath(eSystemPath_Personal), false,
		this, kGuiCallback(ImportPickerCallback));
	picker->SetAddPickedPathToResources(false);
	const int category = picker->AddCategory(
		_W("Custom Story archives"), _W("*.zip"));
	picker->AddFilter(category, _W("*.tar"));
	picker->AddFilter(category, _W("*.tar.gz"));
	picker->AddFilter(category, _W("*.tgz"));
#else
	return true;
#endif
	return true;
}
kGuiCallbackDeclaredFuncEnd(cLuxMainMenu_CustomStoryList, PressImport);

//-----------------------------------------------------------------------

bool cLuxMainMenu_CustomStoryList::ImportPickerCallback(iWidget* apWidget,
	const cGuiMessageData& aData)
{
	if(aData.mlVal != 0 && !mvPickedArchives.empty())
	{
		const tWString& archive = mvPickedArchives[0];
		StartArchiveImport(cString::To8Char(archive),
			cString::To8Char(cString::GetFileNameW(archive)), false);
	}
	return true;
}
kGuiCallbackDeclaredFuncEnd(cLuxMainMenu_CustomStoryList,
	ImportPickerCallback);

//-----------------------------------------------------------------------

std::string cLuxMainMenu_CustomStoryList::GetImportDestination() const
{
#ifdef USERDIR_RESOURCES
	const tWString root = gpBase->msUserResourceDir +
		cString::To16Char(gpBase->msCustomStoryPath);
#else
	const tWString root = cString::To16Char(gpBase->msCustomStoryPath);
#endif
	return cString::To8Char(root);
}

//-----------------------------------------------------------------------

void cLuxMainMenu_CustomStoryList::StartArchiveImport(
	const std::string& asArchivePath, const std::string& asDisplayName,
	bool abDeleteSource)
{
	if(asArchivePath.empty() || mbImportRunning.load()) return;
	if(mImportThread.joinable()) mImportThread.join();
	{
		std::lock_guard<std::mutex> lock(mImportMutex);
		mbImportRunning.store(true);
		mbImportCancelRequested.store(false, std::memory_order_relaxed);
		mbImportFinished = false;
	}
	SetImportButtonBusy(true, _W("Importing..."));
	try
	{
		mImportThread = std::thread(
			&cLuxMainMenu_CustomStoryList::ImportArchiveWorker, this,
			asArchivePath, asDisplayName, GetImportDestination(), abDeleteSource);
	}
	catch(const std::system_error&)
	{
		mbImportRunning.store(false);
		SetImportButtonBusy(false, _W("Import Custom Story"));
		mpGuiSet->CreatePopUpMessageBox(_W("Custom Story Import Failed"),
			_W("The background import task could not be started."),
			kTranslate("Global", "OK"), _W(""), NULL, NULL);
	}
}

//-----------------------------------------------------------------------

void cLuxMainMenu_CustomStoryList::ImportArchiveWorker(
	std::string asArchivePath, std::string asDisplayName,
	std::string asInstallRoot, bool abDeleteSource)
{
	cLuxCustomStoryArchiveImportResult result = LuxImportCustomStoryArchive(
		asArchivePath, asDisplayName, asInstallRoot,
		&mbImportCancelRequested);
	if(abDeleteSource) std::remove(asArchivePath.c_str());
	std::lock_guard<std::mutex> lock(mImportMutex);
	mImportResult = result;
	mbImportRunning.store(false);
	mbImportFinished = true;
}

//-----------------------------------------------------------------------

void cLuxMainMenu_CustomStoryList::PollArchiveImport()
{
	cLuxCustomStoryArchiveImportResult result;
	{
		std::lock_guard<std::mutex> lock(mImportMutex);
		if(!mbImportFinished) return;
		result = mImportResult;
		mbImportFinished = false;
	}
	if(mImportThread.joinable()) mImportThread.join();
	SetImportButtonBusy(false, _W("Import Custom Story"));
	if(result.mResult == eLuxCustomStoryArchiveResult_Success)
		PopulateStoryList();

	const tWString title = result.mResult ==
		eLuxCustomStoryArchiveResult_Success ?
		_W("Custom Story Imported") : _W("Custom Story Import Failed");
	mpGuiSet->CreatePopUpMessageBox(title,
		cString::To16Char(result.msMessage), kTranslate("Global", "OK"),
		_W(""), NULL, NULL);
}

//-----------------------------------------------------------------------

void cLuxMainMenu_CustomStoryList::PollAndroidPicker()
{
#ifdef __ANDROID__
	cLuxCustomStoryAndroidPickerSnapshot snapshot;
	LuxCustomStoryAndroid_GetPickerSnapshot(snapshot);
	if(snapshot.mlSequence == mlAndroidPickerSequence) return;
	mlAndroidPickerSequence = snapshot.mlSequence;
	mbAndroidPickerOutstanding = false;
	if(snapshot.mStatus == eLuxCustomStoryAndroidPickerStatus_Selected)
	{
		StartArchiveImport(snapshot.msArchivePath, snapshot.msDisplayName, true);
		return;
	}
	SetImportButtonBusy(false, _W("Import Custom Story"));
	if(snapshot.mStatus == eLuxCustomStoryAndroidPickerStatus_Error)
	{
		const std::string message = snapshot.msMessage.empty() ?
			"Android could not read the selected archive." : snapshot.msMessage;
		mpGuiSet->CreatePopUpMessageBox(_W("Custom Story Import Failed"),
			cString::To16Char(message), kTranslate("Global", "OK"), _W(""),
			NULL, NULL);
	}
#endif
}

//-----------------------------------------------------------------------

void cLuxMainMenu_CustomStoryList::SetImportButtonBusy(bool abBusy,
	const tWString& asText)
{
	if(mpImportButton == NULL) return;
	mpImportButton->SetEnabled(!abBusy);
	mpImportButton->SetText(asText);
}

//-----------------------------------------------------------------------

bool cLuxMainMenu_CustomStoryList::LoadStoryCallback(iWidget* apWidget, const cGuiMessageData& aData)
{
	bool bOkPressed = aData.mlVal==0? true : false;
	if(bOkPressed==false)
		return true;

	LoadStory(mpLBStories->GetSelectedItem());

	return true; 
}
kGuiCallbackDeclaredFuncEnd(cLuxMainMenu_CustomStoryList, LoadStoryCallback);

//-----------------------------------------------------------------------

bool cLuxMainMenu_CustomStoryList::ExitCallback(iWidget* apWidget, const cGuiMessageData& aData)
{
	bool bOkPressed = aData.mlVal==0? true : false;
	if(bOkPressed==false)
	{
		gpBase->SetCustomStory(NULL);
		return true;
	}

	gpBase->mpMainMenu->SetWindowActive(eLuxMainMenuWindow_LastEnum);

	return true; 
}
kGuiCallbackDeclaredFuncEnd(cLuxMainMenu_CustomStoryList, ExitCallback);

//-----------------------------------------------------------------------
