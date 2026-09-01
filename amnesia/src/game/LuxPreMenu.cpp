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

#include "LuxPreMenu.h"

#include "LuxMapHandler.h"
#include "LuxInputHandler.h"
#include "LuxHelpFuncs.h"
#include "LuxConfigHandler.h"
#include "LuxDebugHandler.h"
#include "LuxLoadScreenHandler.h"
#if defined(HPL2_VITA)
#include "LuxVitaGraphicsPolicy.h"
#include "LuxVitaDataOptimizer.h"
#include "LuxVitaDataOptimizationUiPolicy.h"
#endif

//-----------------------------------------------------------------------

static eFontAlign ToFontAlign(const tString& asX)
{
	tString sLowerCase = cString::ToLowerCase(asX);
	if(sLowerCase == "center")
		return eFontAlign_Center;
	else if(sLowerCase == "right")
		return eFontAlign_Right;
	else if(sLowerCase == "left")
		return eFontAlign_Left;

	Error("The font alignment '%s' does not exist!\n", asX.c_str());
	return eFontAlign_Left;
}

//-----------------------------------------------------------------------

cLuxPreMenuSection::cLuxPreMenuSection()
{
}

cLuxPreMenuSection::~cLuxPreMenuSection()
{
	STLDeleteAll(mlstTextElements);
}

//-----------------------------------------------------------------------

void cLuxPreMenuSection::AddTextElement(cLuxPreMenuTextElement* apText)
{
	if(apText) mlstTextElements.push_back(apText);
}

//-----------------------------------------------------------------------

bool cLuxPreMenuSection::HasTextElements()
{
	return mlstTextElements.empty()==false;
}

//-----------------------------------------------------------------------

cGuiGfxElement* cLuxPreMenuSection::CreateBackground(cGui* apGui, cTextureManager* apTexMgr)
{
	cGuiGfxElement* pBG = NULL;
	// Load background, or create black rect if no file is loaded
	if(msBackgroundFile=="")
	{
		pBG  = apGui->CreateGfxFilledRect(mBackgroundColor, eGuiMaterial_Alpha);
	}
	else
	{
#ifdef HPL2_VITA
		// The native Vita backend uses 2D textures and normalized coordinates for
		// GUI backgrounds instead of desktop rectangle textures.
		iTexture* pTex = apTexMgr->Create2D(msBackgroundFile, false, eTextureType_2D);
#else
		iTexture* pTex = apTexMgr->Create2D(msBackgroundFile, false, eTextureType_Rect);
#endif
		if(pTex) pBG = apGui->CreateGfxTexture(pTex, true, eGuiMaterial_Alpha);
	}

	return pBG;
}

//-----------------------------------------------------------------------

bool cLuxPreMenuSection::Load(cXmlElement* apElement, const cVector2f& avGuiSetSize)
{
	if(apElement==NULL)
		return false;

	mBackgroundColor = apElement->GetAttributeColor("Color", cColor(0,1));
	msBackgroundFile = apElement->GetAttributeString("Image", ""); 
	mfTime = apElement->GetAttributeFloat("Time", 2);
	mbShowFirstStartOnly = apElement->GetAttributeBool("ShowFirstStartOnly", false);
	mbHasGammaSettings = apElement->GetAttributeBool("HasGammaSettings", false);
	
	msMusic = apElement->GetAttributeString("Music", "");
	mfMusicVolume = apElement->GetAttributeFloat("MusicVolume", 0);
	mfMusicFadeTime = apElement->GetAttributeFloat("MusicFadeTime", 0);

	mbAllowSkipping = apElement->GetAttributeBool("AllowSkipping", true);
				
	//////////////////////////////
	// Retrieve text elements
	cXmlNodeListIterator itText = apElement->GetChildIterator();
	while(itText.HasNext())
	{
		cXmlElement* pTextElement = itText.Next()->ToElement();

		// Create and set up text element
		cLuxPreMenuTextElement* pText = hplNew(cLuxPreMenuTextElement,());
		if(pText->Load(pTextElement, avGuiSetSize))
			AddTextElement(pText);
		else
			hplDelete(pText);
	}

	return true;
}

//-----------------------------------------------------------------------

bool cLuxPreMenuTextElement::Load(cXmlElement* apElement, const cVector2f& avGuiSetSize)
{
	if(apElement==NULL)
		return false;

	// Load text data
	tString sCat = apElement->GetAttributeString("TextCat");
	tString sEntry = apElement->GetAttributeString("TextEntry");
	
	msText = kTranslate(sCat, sEntry);
	mvPos = apElement->GetAttributeVector3f("Pos") + cVector3f(0,0,1);
	mvFrameSize = apElement->GetAttributeVector2f("FrameSize");
	mvFontSize = apElement->GetAttributeVector2f("FontSize", cVector2f(0));
	mColor = apElement->GetAttributeColor("Color");
	mAlign = ToFontAlign(apElement->GetAttributeString("Align", "Left"));

	mfTime = apElement->GetAttributeFloat("time", 2);

	return true;
}

//-----------------------------------------------------------------------

cWidgetLabel* cLuxPreMenuTextElement::CreateLabel(cGuiSet* apSet)
{
	if(apSet==NULL)	return NULL;

	cWidgetLabel* pLabel = apSet->CreateWidgetLabel(mvPos, mvFrameSize, msText);
	pLabel->SetDefaultFontColor(mColor);
	pLabel->SetDefaultFontSize(mvFontSize);
	pLabel->SetTextAlign(mAlign);
	pLabel->SetWordWrap(true);

	return pLabel;
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxPreMenu::cLuxPreMenu() : iLuxUpdateable("LuxPreMenu")
{
	///////////////////////////////
	//Get Engine
	mpGraphics = gpBase->mpEngine->GetGraphics();
	mpGui = gpBase->mpEngine->GetGui();
	mpGuiSet = mpGui->CreateSet("PreMenu", NULL);
	mpGuiSet->SetDrawMouse(false);//Init

	///////////////////////
	// Load settings
	mvScreenSize = gpBase->mpEngine->GetGraphics()->GetLowLevel()->GetScreenSizeFloat();

	mvGuiSetCenterSize = cVector2f(800, 600);

	LuxCalcGuiSetScreenOffset(mvGuiSetCenterSize, mvGuiSetSize, mvGuiSetOffset);
	mvGuiSetStartPos = cVector3f(-mvGuiSetOffset.x,-mvGuiSetOffset.y,0);

	mpGuiSet->SetVirtualSize(mvGuiSetSize, -1000,1000, mvGuiSetOffset);

	///////////////////////////////
	//Create Viewport
	mpViewport = gpBase->mpEngine->GetScene()->CreateViewport();
	mpViewport->SetActive(false);
	mpViewport->SetVisible(false);
	mpGuiSet->SetActive(false);
	mpGuiSet->SetDrawMouse(false);//Init

	mpViewport->AddGuiSet(mpGuiSet);

	///////////////////////////////
	//Setup variables
	Reset();

	mpBlackFade = mpGui->CreateGfxFilledRect(cColor(0,1), eGuiMaterial_Alpha, true);
	mbExitPreMenu = false;
#if defined(HPL2_VITA)
	mpIVitaGammaPreviewLeft = NULL;
	mpIVitaGammaPreviewRight = NULL;
	mpVitaDataOptimizer = hplNew(cLuxVitaDataOptimizer,
		(cPlatform::GetDataDir()));
	mpFVitaDataOptimizer = NULL;
	mpLVitaDataOptimizerStatus = NULL;
	mpLVitaDataOptimizerProgress = NULL;
	mpBVitaDataOptimizerPrimary = NULL;
	mpBVitaDataOptimizerSecondary = NULL;
	mbVitaDataOptimizerOverlayActive = false;
#endif

	///////////////////////////////////////
	// Load skin and sections
	LoadPreMenuSections();

	///////////////////////////////////////
	// Create continue button
	tWString sButtonLabel = kTranslate("PreMenu", "Continue");

	mpBContinue = mpGuiSet->CreateWidgetButton(0,0, sButtonLabel, NULL);
	iFontData* pFont = mpBContinue->GetDefaultFontType();

	float fLength = pFont->GetLength(cVector2f(pFont->GetHeight()), sButtonLabel.c_str()) + 20;

	cVector2f vSize = cVector2f(fLength, pFont->GetHeight()) + 10;
	cVector3f vPos = (cVector3f(mvGuiSetCenterSize-vSize) + cVector3f(0,-10,0.1f)) * cVector3f(0.5f, 1, 1);

	mpBContinue->SetPosition(vPos);
	mpBContinue->SetSize(vSize);

	mpBContinue->AddCallback(eGuiMessage_ButtonPressed, this, kGuiCallback(Continue_Pressed));
	mpBContinue->AddCallback(eGuiMessage_UIButtonPress, this, kGuiCallback(Continue_UIPressed));
	mpBContinue->AddCallback(eGuiMessage_UIArrowPress, this, kGuiCallback(Gamma_UIArrowPressed));
	mpBContinue->SetGlobalUIInputListener(true);
	mpBContinue->SetVisible(false);

	///////////////////////////////////////
	// Create gamma widgets
	{
		cVector2f vCenter = mvGuiSetCenterSize*0.5f;
		mpGGamma = mpGuiSet->CreateWidgetDummy(0);

		// Preview image
		mpIGammaPreview = mpGuiSet->CreateWidgetImage("menu_gamma.tga", 0, -1, eGuiMaterial_Alpha, false, mpGGamma);

		vSize = mpIGammaPreview->GetSize() * 1.25f;
		//vPos = (cVector3f(mvGuiSetCenterSize-vSize) + cVector3f(0,40,0.1f)) * cVector3f(0.5f, 0.5f, 1);

		mpIGammaPreview->SetPosition(cVector3f(0,0,0.1f));
		mpIGammaPreview->SetSize(vSize);

#if defined(HPL2_VITA)
		const cVector2f vPreviewScale(mpIGammaPreview->GetSize().x / 220.0f,
			mpIGammaPreview->GetSize().y / 139.0f);
		cGuiGfxElement *pWhitePreview = mpGui->CreateGfxFilledRect(
			cColor(1.0f, 1.0f), eGuiMaterial_Alpha);
		mpIVitaGammaPreviewLeft = mpGuiSet->CreateWidgetImage("",
			cVector3f(22.0f * vPreviewScale.x, 29.0f * vPreviewScale.y, 0.01f),
			cVector2f(73.0f * vPreviewScale.x, 73.0f * vPreviewScale.y),
			eGuiMaterial_Alpha, false, mpIGammaPreview);
		mpIVitaGammaPreviewLeft->SetImage(pWhitePreview);
		mpIVitaGammaPreviewLeft->SetEnabled(false);
		mpIVitaGammaPreviewRight = mpGuiSet->CreateWidgetImage("",
			cVector3f(125.0f * vPreviewScale.x, 29.0f * vPreviewScale.y, 0.01f),
			cVector2f(73.0f * vPreviewScale.x, 73.0f * vPreviewScale.y),
			eGuiMaterial_Alpha, false, mpIGammaPreview);
		mpIVitaGammaPreviewRight->SetImage(pWhitePreview);
		mpIVitaGammaPreviewRight->SetEnabled(false);
#endif

		mpIGammaPreview->SetVisible(false);
		mpIGammaPreview->SetEnabled(false);

		// Value label
		mpLGamma = mpGuiSet->CreateWidgetLabel(0, 0, _W(""), mpGGamma);

		mpLGamma->SetVisible(false);
		mpLGamma->SetEnabled(false);

		// Slider
		mfGammaMinValue = 0.3f;
		mfGammaMaxValue = 2.0f;
		mfGammaStep = 0.05f;

		vSize.y = 25;

		mpSGamma = mpGuiSet->CreateWidgetSlider(eWidgetSliderOrientation_Horizontal, vPos, vSize, 10, mpGGamma);
		mpSGamma->AddCallback(eGuiMessage_SliderMove, this, kGuiCallback(Gamma_ChangeValue));

		int lMaxValue = cMath::RoundToInt((mfGammaMaxValue-mfGammaMinValue)/mfGammaStep);
		mpSGamma->SetMaxValue(lMaxValue);
		mpSGamma->SetBarValueSize(cMath::RoundToInt(0.25f*(float)lMaxValue));

		// Set initial value
		SetGammaValueToInput(gpBase->mpEngine->GetGraphics()->GetLowLevel()->GetGammaCorrection(), true);
#if defined(HPL2_VITA)
		UpdateVitaGammaPreview(
			gpBase->mpEngine->GetGraphics()->GetLowLevel()->GetGammaCorrection());
#endif

		mpSGamma->SetVisible(false);
		mpSGamma->SetEnabled(false);

		vPos = cVector3f(0,0,0.1f);
		mpIGammaPreview->SetPosition(vPos);

		vPos.y += mpIGammaPreview->GetSize().y + 10;
		mpLGamma->SetPosition(vPos);

		vPos.y += 25.0f;
		mpSGamma->SetPosition(vPos);

		vPos = cVector3f(vCenter-(mpGGamma->GetSize()*0.5f)) + cVector3f(0,20,0.1f);
		mpGGamma->SetPosition(vPos);
	}

#if defined(HPL2_VITA)
	CreateVitaDataOptimizerOverlay();
#endif

	mpGuiSet->SetDefaultFocusNavWidget(mpBContinue);
	mpGuiSet->SetFocusedWidget(mpBContinue);
}

//-----------------------------------------------------------------------

cLuxPreMenu::~cLuxPreMenu()
{
#if defined(HPL2_VITA)
	hplDelete(mpVitaDataOptimizer);
#endif
	//Destroy data
	STLDeleteAll(mvSections);
}

void cLuxPreMenu::OnScreenSizeChanged()
{
	mvScreenSize = mpGraphics->GetLowLevel()->GetScreenSizeFloat();
	LuxCalcGuiSetScreenOffset(mvGuiSetCenterSize, mvGuiSetSize, mvGuiSetOffset);
	mvGuiSetStartPos = cVector3f(-mvGuiSetOffset.x, -mvGuiSetOffset.y, 0);
	mpGuiSet->SetVirtualSize(mvGuiSetSize, -1000, 1000, mvGuiSetOffset);
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxPreMenu::OnEnterContainer(const tString& asOldContainer)
{
	//Unlock input if not in window
	if(gpBase->mpConfigHandler->mbFullscreen==false) {
		gpBase->mpEngine->GetInput()->GetLowLevel()->LockInput(false);
	}
	gpBase->mpEngine->GetInput()->GetLowLevel()->RelativeMouse(false);

	////////////////////////////
	//Set up states and viewport
	gpBase->mpInputHandler->ChangeState(eLuxInputState_PreMenu);

	mpViewport->SetActive(true);
	mpViewport->SetVisible(true);

	mpGuiSet->SetActive(true);
	mpGui->SetFocus(mpGuiSet);

	///////////////////////////////
	//Load data
	mlCurrentSectionIdx = -1;
	mpCurrentBackground = NULL;
	mpCurrentSection = NULL;

	mCurrentState = eLuxPreMenuState_Initial;
#if defined(HPL2_VITA)
	bool bAutoResumeOptimizer = false;
#if defined(HPL2_VITA_DEVLINK)
	// Diagnostics builds are used for unattended physical-hardware sessions.
	// Ignore a persistent "Play now" deferral while the cache is incomplete,
	// and resume from the individually validated entries already on disk. Keep
	// this on the pre-menu/main thread; only the bounded scan/write work runs in
	// cLuxVitaDataOptimizer's worker.
	if(mpVitaDataOptimizer != NULL)
	{
		bAutoResumeOptimizer = LuxVitaOptimizationShouldAutoResume(
			mpVitaDataOptimizer->HasCompleted(),
			mpVitaDataOptimizer->IsRunning(), true);
	}
#endif
	const bool bShowOptimizer = mpVitaDataOptimizer != NULL &&
		(bAutoResumeOptimizer || mpVitaDataOptimizer->ShouldPrompt());
	SetVitaDataOptimizerOverlayVisible(bShowOptimizer);
	if(bShowOptimizer)
	{
		mCurrentState = eLuxPreMenuState_VitaOptimization;
		mfAlphaFade = 0;
		if(bAutoResumeOptimizer)
			(void)mpVitaDataOptimizer->Start();
		UpdateVitaDataOptimizerOverlay();
	}
#endif
}

//-----------------------------------------------------------------------

void cLuxPreMenu::OnLeaveContainer(const tString& asNewContainer)
{
	//Unlock input if not in window
	if (gpBase->mpDebugHandler->GetDebugWindowActive()==false)
	{
		if(	gpBase->mpConfigHandler->mbFullscreen==false)
		{
			gpBase->mpEngine->GetInput()->GetLowLevel()->LockInput(true);
		}
		gpBase->mpEngine->GetInput()->GetLowLevel()->RelativeMouse(true);
	}
	
	//Turn off viewport and sets
    mpViewport->SetActive(false);
	mpViewport->SetVisible(false);

	mpGuiSet->SetActive(false);

	gpBase->mpLoadScreenHandler->DrawMenuScreen();
}

//-----------------------------------------------------------------------

void cLuxPreMenu::Update(float afTimeStep)
{
	UpdateActions(afTimeStep);
	UpdateState();

	////////////////////////////////////////////////////////
	// Exit premenu
	if(mbExitPreMenu)
	{
		if(gpBase->mbShowMenu)
		{
			gpBase->mpEngine->GetUpdater()->SetContainer("MainMenu");
		}
		else
		{
			gpBase->mpInputHandler->ChangeState(eLuxInputState_Game);

			//Create (if not existing) and set profile.
			gpBase->CreateProfile(gpBase->msDefaultProfileName);
			gpBase->SetProfile(gpBase->msDefaultProfileName);

			//Load user config
			if(gpBase->InitUserConfig()==false)
			{
				gpBase->Exit();
				return;
			}

			gpBase->mpEngine->GetUpdater()->SetContainer("Default");

			//Load map and start game.
			//By using "" user config values are used.
			gpBase->StartGame("", "", "");
		}
	}
}

//-----------------------------------------------------------------------

void cLuxPreMenu::SetGammaValueToInput(float afGamma, bool abGenCallback)
{
	afGamma = cMath::Clamp(afGamma, mfGammaMinValue, mfGammaMaxValue);

	float fMaxSliderValue = (float) mpSGamma->GetMaxValue();
	float fRange = mfGammaMaxValue-mfGammaMinValue;

	int lValue = cMath::RoundToInt((afGamma-mfGammaMinValue)*fMaxSliderValue/fRange);
	
	mpSGamma->SetValue(lValue, abGenCallback);
}

//-----------------------------------------------------------------------

#if defined(HPL2_VITA)
void cLuxPreMenu::UpdateVitaGammaPreview(float afGamma)
{
	if(mpIVitaGammaPreviewLeft)
	{
		const float fLeft = LuxVitaGammaPreviewLuminance(6, afGamma);
		mpIVitaGammaPreviewLeft->SetColorMul(
			cColor(fLeft, fLeft, fLeft, 1.0f));
	}
	if(mpIVitaGammaPreviewRight)
	{
		const float fRight = LuxVitaGammaPreviewLuminance(2, afGamma);
		mpIVitaGammaPreviewRight->SetColorMul(
			cColor(fRight, fRight, fRight, 1.0f));
	}
}

//-----------------------------------------------------------------------

void cLuxPreMenu::CreateVitaDataOptimizerOverlay()
{
	mpFVitaDataOptimizer = mpGuiSet->CreateWidgetFrame(
		cVector3f(100, 115, 5), cVector2f(600, 370), true);
	mpFVitaDataOptimizer->SetDrawBackground(true);
	mpFVitaDataOptimizer->SetBackGroundColor(cColor(0.025f, 0.96f));

	cWidgetLabel* pTitle = mpGuiSet->CreateWidgetLabel(
		cVector3f(25, 24, 0.2f), cVector2f(550, 34),
		_W("Optimize Vita game data?"), mpFVitaDataOptimizer);
	pTitle->SetTextAlign(eFontAlign_Center);
	pTitle->SetDefaultFontSize(cVector2f(24));

	cWidgetLabel* pDescription = mpGuiSet->CreateWidgetLabel(
		cVector3f(30, 72, 0.2f), cVector2f(540, 64),
		_W("Create a smaller derived cache for supported material textures. "
			"It may improve loading depending on your storage. This is optional "
			"and resumable; your original Steam files are kept."),
		mpFVitaDataOptimizer);
	pDescription->SetTextAlign(eFontAlign_Center);
	pDescription->SetWordWrap(true);
	pDescription->SetDefaultFontSize(cVector2f(16));

	mpLVitaDataOptimizerStatus = mpGuiSet->CreateWidgetLabel(
		cVector3f(30, 151, 0.2f), cVector2f(540, 62), _W(""),
		mpFVitaDataOptimizer);
	mpLVitaDataOptimizerStatus->SetTextAlign(eFontAlign_Center);
	mpLVitaDataOptimizerStatus->SetWordWrap(true);
	mpLVitaDataOptimizerStatus->SetDefaultFontSize(cVector2f(17));

	mpLVitaDataOptimizerProgress = mpGuiSet->CreateWidgetLabel(
		cVector3f(30, 220, 0.2f), cVector2f(540, 55), _W(""),
		mpFVitaDataOptimizer);
	mpLVitaDataOptimizerProgress->SetTextAlign(eFontAlign_Center);
	mpLVitaDataOptimizerProgress->SetWordWrap(true);
	mpLVitaDataOptimizerProgress->SetDefaultFontSize(cVector2f(15));
	mpLVitaDataOptimizerProgress->SetDefaultFontColor(cColor(0.8f, 1));

	mpBVitaDataOptimizerPrimary = mpGuiSet->CreateWidgetButton(
		cVector3f(55, 298, 0.2f), cVector2f(225, 38),
		_W("Optimize now"), mpFVitaDataOptimizer);
	mpBVitaDataOptimizerPrimary->AddCallback(eGuiMessage_ButtonPressed, this,
		kGuiCallback(VitaDataOptimizer_PrimaryPressed));

	mpBVitaDataOptimizerSecondary = mpGuiSet->CreateWidgetButton(
		cVector3f(320, 298, 0.2f), cVector2f(225, 38),
		_W("Play now"), mpFVitaDataOptimizer);
	mpBVitaDataOptimizerSecondary->AddCallback(eGuiMessage_ButtonPressed, this,
		kGuiCallback(VitaDataOptimizer_SecondaryPressed));

	mpBVitaDataOptimizerPrimary->SetFocusNavigation(eUIArrow_Right,
		mpBVitaDataOptimizerSecondary);
	mpBVitaDataOptimizerSecondary->SetFocusNavigation(eUIArrow_Left,
		mpBVitaDataOptimizerPrimary);
	mpBVitaDataOptimizerPrimary->SetFocusNavigation(eUIArrow_Down,
		mpBVitaDataOptimizerSecondary);
	mpBVitaDataOptimizerSecondary->SetFocusNavigation(eUIArrow_Up,
		mpBVitaDataOptimizerPrimary);

	SetVitaDataOptimizerOverlayVisible(false);
}

//-----------------------------------------------------------------------

void cLuxPreMenu::SetVitaDataOptimizerOverlayVisible(bool abVisible)
{
	mbVitaDataOptimizerOverlayActive = abVisible;
	if(mpFVitaDataOptimizer == NULL) return;
	mpFVitaDataOptimizer->SetVisible(abVisible);
	mpFVitaDataOptimizer->SetEnabled(abVisible);

	if(abVisible)
	{
		mpBContinue->SetVisible(false);
		mpBContinue->SetEnabled(false);
		mpGGamma->SetVisible(false);
		mpGGamma->SetEnabled(false);
		mpGuiSet->SetDrawMouse(true);
		mpGuiSet->SetDrawFocus(
			gpBase->mpInputHandler->IsGamepadPresent());
		mpGuiSet->SetDefaultFocusNavWidget(mpBVitaDataOptimizerPrimary);
		mpGuiSet->SetFocusedWidget(mpBVitaDataOptimizerPrimary);
	}
	else
	{
		// Section setup controls the individual gamma children. Restore the
		// parent now so a later first-start Gamma section can make them visible.
		mpGGamma->SetVisible(true);
		mpGGamma->SetEnabled(true);
		mpGuiSet->SetDrawMouse(false);
		mpGuiSet->SetDrawFocus(false);
		mpGuiSet->SetDefaultFocusNavWidget(mpBContinue);
		mpGuiSet->SetFocusedWidget(mpBContinue);
	}
}

//-----------------------------------------------------------------------

void cLuxPreMenu::UpdateVitaDataOptimizerOverlay()
{
	if(!mbVitaDataOptimizerOverlayActive || mpVitaDataOptimizer == NULL)
		return;

	const cLuxVitaDataOptimizationSnapshot snapshot =
		mpVitaDataOptimizer->GetSnapshot();
	const bool bRunning = mpVitaDataOptimizer->IsRunning();
	const cLuxVitaOptimizationUiActions actions =
		LuxVitaOptimizationUiActions(snapshot.mPhase, bRunning);

	tWString status = snapshot.msMessage.empty() ?
		_W("Optimization is ready to begin.") :
		cString::To16Char(snapshot.msMessage);
	mpLVitaDataOptimizerStatus->SetText(status);
	if(snapshot.mPhase == eLuxVitaOptimizationPhase_Failed)
		mpLVitaDataOptimizerStatus->SetDefaultFontColor(
			cColor(1.0f, 0.45f, 0.35f, 1.0f));
	else if(snapshot.mPhase == eLuxVitaOptimizationPhase_Complete)
		mpLVitaDataOptimizerStatus->SetDefaultFontColor(
			cColor(0.45f, 1.0f, 0.5f, 1.0f));
	else
		mpLVitaDataOptimizerStatus->SetDefaultFontColor(cColor(1));

	tWString progress;
	if(snapshot.mlFilesTotal > 0)
	{
		const unsigned int percent = LuxVitaOptimizationProgressPercent(
			snapshot.mlFilesDone, snapshot.mlFilesTotal);
		progress = _W("Textures: ") +
			cString::ToStringW(static_cast<unsigned long>(
				snapshot.mlFilesDone)) + _W(" / ") +
			cString::ToStringW(static_cast<unsigned long>(
				snapshot.mlFilesTotal)) + _W("  (") +
			cString::ToStringW(static_cast<unsigned long>(percent)) +
			_W("%)");
	}
	else if(snapshot.mPhase == eLuxVitaOptimizationPhase_Scanning)
	{
		progress = _W("Finding supported textures...");
	}
	if(!snapshot.msCurrentFile.empty())
	{
		if(!progress.empty()) progress += _W("\n");
		progress += _W("Current: ") +
			cString::To16Char(snapshot.msCurrentFile);
	}
	mpLVitaDataOptimizerProgress->SetText(progress);

	if(actions.mPrimary == eLuxVitaOptimizationUiAction_Start)
	{
		mpBVitaDataOptimizerPrimary->SetText(
			snapshot.mPhase == eLuxVitaOptimizationPhase_Failed ?
			_W("Retry optimization") :
			(snapshot.msMessage.find("cancelled") != std::string::npos ?
				_W("Resume optimization") : _W("Optimize now")));
		mpBVitaDataOptimizerPrimary->SetVisible(true);
		mpBVitaDataOptimizerPrimary->SetEnabled(true);
	}
	else if(actions.mPrimary == eLuxVitaOptimizationUiAction_Continue)
	{
		mpBVitaDataOptimizerPrimary->SetText(_W("Continue"));
		mpBVitaDataOptimizerPrimary->SetVisible(true);
		mpBVitaDataOptimizerPrimary->SetEnabled(true);
	}
	else
	{
		mpBVitaDataOptimizerPrimary->SetText(
			snapshot.mPhase == eLuxVitaOptimizationPhase_Scanning ?
			_W("Scanning...") : _W("Optimizing..."));
		mpBVitaDataOptimizerPrimary->SetVisible(bRunning);
		mpBVitaDataOptimizerPrimary->SetEnabled(false);
	}

	if(actions.mSecondary == eLuxVitaOptimizationUiAction_Cancel)
	{
		mpBVitaDataOptimizerSecondary->SetText(_W("Cancel"));
		mpBVitaDataOptimizerSecondary->SetVisible(true);
		mpBVitaDataOptimizerSecondary->SetEnabled(true);
	}
	else if(actions.mSecondary == eLuxVitaOptimizationUiAction_Continue)
	{
		mpBVitaDataOptimizerSecondary->SetText(_W("Play now"));
		mpBVitaDataOptimizerSecondary->SetVisible(true);
		mpBVitaDataOptimizerSecondary->SetEnabled(true);
	}
	else if(bRunning &&
		snapshot.mPhase == eLuxVitaOptimizationPhase_Cancelling)
	{
		mpBVitaDataOptimizerSecondary->SetText(_W("Stopping safely..."));
		mpBVitaDataOptimizerSecondary->SetVisible(true);
		mpBVitaDataOptimizerSecondary->SetEnabled(false);
	}
	else
	{
		mpBVitaDataOptimizerSecondary->SetVisible(false);
		mpBVitaDataOptimizerSecondary->SetEnabled(false);
	}
	if(mpBVitaDataOptimizerPrimary->IsEnabled() &&
		mpGuiSet->GetFocusedWidget() == mpBVitaDataOptimizerSecondary &&
		(!mpBVitaDataOptimizerSecondary->IsVisible() ||
		 !mpBVitaDataOptimizerSecondary->IsEnabled()))
	{
		mpGuiSet->SetFocusedWidget(mpBVitaDataOptimizerPrimary);
	}
}

//-----------------------------------------------------------------------

void cLuxPreMenu::ContinueFromVitaDataOptimizerOverlay()
{
	if(mpVitaDataOptimizer == NULL || mpVitaDataOptimizer->IsRunning())
		return;
	if(!mpVitaDataOptimizer->HasCompleted())
		mpVitaDataOptimizer->DismissPrompt();
	SetVitaDataOptimizerOverlayVisible(false);
	mfAlphaFade = 0;
	mCurrentState = eLuxPreMenuState_Initial;
}
#endif

//-----------------------------------------------------------------------

bool cLuxPreMenu::Gamma_ChangeValue(iWidget* apWidget, const cGuiMessageData& aData)
{
	float fSliderRelValue = ((float)mpSGamma->GetValue())/(float)mpSGamma->GetMaxValue();
	float fRange = mfGammaMaxValue-mfGammaMinValue;

	float fGamma = mfGammaMinValue + fRange*fSliderRelValue;

	mpLGamma->SetText(kTranslate("OptionsMenu","Gamma") + _W(": ") + cString::ToStringW(fGamma, 2, true));
	gpBase->mpEngine->GetGraphics()->GetLowLevel()->SetGammaCorrection(fGamma);
#if defined(HPL2_VITA)
	UpdateVitaGammaPreview(fGamma);
#endif

	return true;
}
kGuiCallbackDeclaredFuncEnd(cLuxPreMenu, Gamma_ChangeValue);

//-----------------------------------------------------------------------

bool cLuxPreMenu::Continue_Pressed(iWidget* apWidget, const cGuiMessageData& aData)
{
	mCurrentState = eLuxPreMenuState_FadeOut;

	return true;
}
kGuiCallbackDeclaredFuncEnd(cLuxPreMenu, Continue_Pressed);

//-----------------------------------------------------------------------------

bool cLuxPreMenu::Continue_UIPressed(iWidget* apWidget, const cGuiMessageData& aData)
{
	if(aData.mlVal == eUIButton_Primary)
	{
		mCurrentState = eLuxPreMenuState_FadeOut;

		return true;
	}
	return false;
}
kGuiCallbackDeclaredFuncEnd(cLuxPreMenu, Continue_UIPressed);

//-----------------------------------------------------------------------------

bool cLuxPreMenu::Gamma_UIArrowPressed(iWidget* apWidget, const cGuiMessageData& aData)
{
	if(aData.mlVal == eUIArrow_Left)
	{
		mpSGamma->SetValue(mpSGamma->GetValue() - 1, true);
	}
	else if(aData.mlVal == eUIArrow_Right)
	{
		mpSGamma->SetValue(mpSGamma->GetValue() + 1, true);
	}
	return true;
}
kGuiCallbackDeclaredFuncEnd(cLuxPreMenu, Gamma_UIArrowPressed);

//-----------------------------------------------------------------------------

#if defined(HPL2_VITA)
bool cLuxPreMenu::VitaDataOptimizer_PrimaryPressed(iWidget* apWidget,
	const cGuiMessageData& aData)
{
	if(mpVitaDataOptimizer == NULL) return true;
	const cLuxVitaDataOptimizationSnapshot snapshot =
		mpVitaDataOptimizer->GetSnapshot();
	const cLuxVitaOptimizationUiActions actions =
		LuxVitaOptimizationUiActions(snapshot.mPhase,
			mpVitaDataOptimizer->IsRunning());
	if(actions.mPrimary == eLuxVitaOptimizationUiAction_Start)
		(void)mpVitaDataOptimizer->Start();
	else if(actions.mPrimary == eLuxVitaOptimizationUiAction_Continue)
		ContinueFromVitaDataOptimizerOverlay();
	UpdateVitaDataOptimizerOverlay();
	return true;
}
kGuiCallbackDeclaredFuncEnd(cLuxPreMenu,
	VitaDataOptimizer_PrimaryPressed);

//-----------------------------------------------------------------------------

bool cLuxPreMenu::VitaDataOptimizer_SecondaryPressed(iWidget* apWidget,
	const cGuiMessageData& aData)
{
	if(mpVitaDataOptimizer == NULL) return true;
	const cLuxVitaDataOptimizationSnapshot snapshot =
		mpVitaDataOptimizer->GetSnapshot();
	const cLuxVitaOptimizationUiActions actions =
		LuxVitaOptimizationUiActions(snapshot.mPhase,
			mpVitaDataOptimizer->IsRunning());
	if(actions.mSecondary == eLuxVitaOptimizationUiAction_Cancel)
		mpVitaDataOptimizer->RequestCancel();
	else if(actions.mSecondary == eLuxVitaOptimizationUiAction_Continue)
		ContinueFromVitaDataOptimizerOverlay();
	UpdateVitaDataOptimizerOverlay();
	return true;
}
kGuiCallbackDeclaredFuncEnd(cLuxPreMenu,
	VitaDataOptimizer_SecondaryPressed);
#endif

//-----------------------------------------------------------------------

void cLuxPreMenu::ButtonPressed()
{
#if defined(HPL2_VITA)
	// Primary/secondary UI events are handled by the focused overlay buttons.
	// Do not let the pre-menu's global skip shortcut bypass the explicit choice.
	if(mbVitaDataOptimizerOverlayActive) return;
#endif
	if(mpCurrentSection && mpCurrentSection->mbAllowSkipping==false) return;
	
	mCurrentState = eLuxPreMenuState_FastFadeOut;
}

//-----------------------------------------------------------------------

void cLuxPreMenu::OnDraw(float afFrameTime)
{
	///////////////////////////////////////
	// Draw fade rect and background
	mpGuiSet->DrawGfx(mpBlackFade, mvGuiSetStartPos + cVector3f(0,0,2), mvGuiSetSize, cColor(1, mfAlphaFade));
	mpGuiSet->DrawGfx(mpBlackFade, mvGuiSetStartPos - cVector3f(0,0,2), mvGuiSetSize, cColor(1, 1));

	if(mpCurrentBackground)
	{
		const float fScreenAspect = mvScreenSize.y > 0 ?
			mvScreenSize.x / mvScreenSize.y : 1.0f;
		const bool bImageOnlySection = mpCurrentSection != NULL &&
			mpCurrentSection->HasTextElements() == false &&
			mpCurrentSection->HasGammaSettings() == false;
		if(fScreenAspect > (16.0f / 9.0f) + 0.001f && bImageOnlySection)
		{
			// Startup logos are authored as 4:3 images. Fit them inside the
			// physical output without cropping or stretching, leaving the full
			// screen black rectangle above to provide natural letterboxing.
			const cVector2f vImageSize = mpCurrentBackground->GetImageSize();
			const float fImageAspect = vImageSize.y > 0 ?
				vImageSize.x / vImageSize.y : fScreenAspect;
			cVector2f vSize = mvGuiSetSize;
			if(fScreenAspect > fImageAspect)
				vSize.x = mvGuiSetSize.x * fImageAspect / fScreenAspect;
			else
				vSize.y = mvGuiSetSize.y * fScreenAspect / fImageAspect;
			const cVector2f vPos = cVector2f(mvGuiSetStartPos.x, mvGuiSetStartPos.y) +
				(mvGuiSetSize - vSize) * 0.5f;
			mpGuiSet->DrawGfx(mpCurrentBackground,
				cVector3f(vPos.x, vPos.y, 0), vSize, cColor(1,1));
		}
		else if(fScreenAspect > (16.0f / 9.0f) + 0.001f)
		{
			cVector2f vPos;
			cVector2f vSize;
			LuxCalcGuiCoverRect(mpCurrentBackground->GetImageSize(), cVector2f(mvGuiSetStartPos.x,mvGuiSetStartPos.y), mvGuiSetSize, vPos, vSize);
			mpGuiSet->DrawGfx(mpCurrentBackground, cVector3f(vPos.x,vPos.y,0), vSize,cColor(1,1));
		}
		else
		{
			// Preserve the authored 4:3/16:9 placement at common aspect ratios.
			cVector2f vSize = mpCurrentBackground->GetImageSize();
			float fRatioMul = (vSize.x / vSize.y) / (4.0f/3.0f);
			mpGuiSet->DrawGfx(mpCurrentBackground, cVector3f(400*(1-fRatioMul),0,0), cVector2f(800*fRatioMul, 600),cColor(1,1));
		}
	}
}

//-----------------------------------------------------------------------

void cLuxPreMenu::AppLostInputFocus()
{
	if(gpBase->mpMapHandler->MapIsLoaded()==false)
	{
		cMusicHandler* pMusHdlr = gpBase->mpEngine->GetSound()->GetMusicHandler();
		pMusHdlr->Pause();
	}
}

//-----------------------------------------------------------------------

void cLuxPreMenu::AppGotInputFocus()
{
	if(gpBase->mpMapHandler->MapIsLoaded()==false)
	{
		cMusicHandler* pMusHdlr = gpBase->mpEngine->GetSound()->GetMusicHandler();
		pMusHdlr->Resume();
	}
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxPreMenu::UpdateActions(float afTimeStep)
{
	//////////////////////////////////////////
	// Update stuff according to state
	switch(mCurrentState)
	{
#if defined(HPL2_VITA)
	case eLuxPreMenuState_VitaOptimization:
		UpdateVitaDataOptimizerOverlay();
		break;
#endif
	case eLuxPreMenuState_Initial:
		// Set initial fade value
		mfAlphaFade = 0;
		break;
	case eLuxPreMenuState_Final:
		{
			mbExitPreMenu = true;
		}
		break;

	case eLuxPreMenuState_FadeIn:
		{
			// Update alpha for fading in
			if(mfAlphaFade>0)
				mfAlphaFade -= afTimeStep;
			else
				mfAlphaFade = 0;
		}
		break;
	case eLuxPreMenuState_FadeOut:
		{
			// Update alpha for fading out
			if(mfAlphaFade<1)
				mfAlphaFade += afTimeStep;
			else
			{
				mfAlphaFade = 1;
			}
		}
		break;
	case eLuxPreMenuState_FastFadeOut:
		{
			// Fast fade out (2x)
			if(mfAlphaFade<1)
				mfAlphaFade += afTimeStep*2;
			else
			{
				mfAlphaFade = 1;
			}
		}
		break;
	case eLuxPreMenuState_ShowPremenuSection:
		{
			// Update pic show timer
			mfTimer -= afTimeStep;
		}
		break;
	}
}

//-----------------------------------------------------------------------

void cLuxPreMenu::UpdateState()
{
	cTextureManager* pTexMgr = gpBase->mpEngine->GetResources()->GetTextureManager();
	//////////////////////////////////////////////////////////////
	// Set next state according to conditions and current state
	switch(mCurrentState)
	{
#if defined(HPL2_VITA)
	case eLuxPreMenuState_VitaOptimization:
		// This state advances only through an explicit overlay action.
		break;
#endif
	// Initial state, just change to next
	case eLuxPreMenuState_Initial:
		{
			mCurrentState = eLuxPreMenuState_FadeOut;
		}
		break;
	// Final state, no checks
	case eLuxPreMenuState_Final:
		{
		}
		break;
	// FadeIn state, check if fade is done
	case eLuxPreMenuState_FadeIn:
		{
			if(mfAlphaFade==0)
			{
				mfTimer = mpCurrentSection->GetTime();
				mCurrentState = eLuxPreMenuState_ShowPremenuSection;
			}
		}
		break;
	// (Fast)FadeOut state, check if fade is done, also sets up next section
	case eLuxPreMenuState_FadeOut:
	case eLuxPreMenuState_FastFadeOut:
		{
			if(mfAlphaFade==1)
			{
				if(mpCurrentBackground)
				{
					mpGui->DestroyGfx(mpCurrentBackground);
					mpCurrentBackground = NULL;
				}

				for(int i=0;i<(int)mvCurrentLabels.size();++i)
				{
					mpGuiSet->DestroyWidget(mvCurrentLabels[i]);
				}
				mvCurrentLabels.clear();

				// Fade is done, get next section, if no sections left, move to final state
				++mlCurrentSectionIdx;

				//If not first start, skip any sections that are only shown on firs start.
				if(gpBase->mpConfigHandler->mbFirstStart==false)
				{
					while(	mlCurrentSectionIdx<(int)mvSections.size() &&
							mvSections[mlCurrentSectionIdx]->ShowFirstStartOnly() )
					{
						++mlCurrentSectionIdx;
					}
				}

				////////////////////////////
				// All Sections Shown
				if(mlCurrentSectionIdx==(int)mvSections.size())
				{
					// Vita titles are commonly closed from LiveArea, which does not
					// guarantee that the normal Exit path runs. Commit the selected
					// gamma and first-start marker at the actual completion point so
					// this one-time setup cannot return on every boot.
					if(gpBase->mpConfigHandler->mbFirstStart &&
						gpBase->SaveConfig() == false)
					{
						Warning("Could not persist completed first-start settings; "
							"the setup may be shown again next boot.\n");
					}
					mCurrentState = eLuxPreMenuState_Final;
					mpCurrentSection = NULL;
				}
				////////////////////////////
				// New Sections
				else
				{
					mCurrentState = eLuxPreMenuState_FadeIn;

					mpCurrentSection = mvSections[mlCurrentSectionIdx];

					/////////////////////////////////
					// Set up current section
					if(mpCurrentSection)
					{
						bool bHasTextElements = mpCurrentSection->HasTextElements();
						bool bGuiSetActive = (bHasTextElements || mpCurrentSection->HasGammaSettings());

						////////////////////////////////////////////
						// Set up Background
						mpCurrentBackground = mpCurrentSection->CreateBackground(mpGui, pTexMgr);

						////////////////////////////////////////////
						// Set up Gui elements
						mpLGamma->SetVisible(mpCurrentSection->HasGammaSettings());
						mpLGamma->SetEnabled(mpCurrentSection->HasGammaSettings());
						mpSGamma->SetVisible(mpCurrentSection->HasGammaSettings());
						mpSGamma->SetEnabled(mpCurrentSection->HasGammaSettings());

						mpIGammaPreview->SetVisible(mpCurrentSection->HasGammaSettings());
						mpIGammaPreview->SetEnabled(mpCurrentSection->HasGammaSettings());

						mpBContinue->SetVisible(bGuiSetActive);
						mpBContinue->SetEnabled(bGuiSetActive);
						mpGuiSet->SetDrawMouse(bGuiSetActive);

						////////////////////////////////////////////
						// Set up text
						const tPreMenuTextList& lstText = mpCurrentSection->GetTextElements();
						tPreMenuTextList::const_iterator itText = lstText.begin();
						for(;itText!=lstText.end();++itText)
						{
							cLuxPreMenuTextElement* pText = *itText;

							// One label per element, word wrap enabled
							cWidgetLabel* pLabel = pText->CreateLabel(mpGuiSet);
							mvCurrentLabels.push_back(pLabel);
						}

						////////////////////////////////////////////
						// Play music
						if(mpCurrentSection->msMusic != "")
						{
							cMusicHandler* pMusHandler = gpBase->mpEngine->GetSound()->GetMusicHandler();

							float fFadeSpeed = mpCurrentSection->mfMusicFadeTime ==0 ? 100.0f : 1.0f / mpCurrentSection->mfMusicFadeTime;
							pMusHandler->Play(mpCurrentSection->msMusic, mpCurrentSection->mfMusicVolume, fFadeSpeed, true, false);
						}
					}
				}
			}
		}
		break;
		// ShowPremenuSection state, if no text, check if timer is done or some key was pressed
	case eLuxPreMenuState_ShowPremenuSection:
		{
			if(mpCurrentSection->HasTextElements()==false && 
				mpCurrentSection->HasGammaSettings()==false &&
				mfTimer <= 0)
			{
				mCurrentState = eLuxPreMenuState_FadeOut;
			}
		}
		break;
	}
}

//-----------------------------------------------------------------------

void cLuxPreMenu::LoadPreMenuSections()
{
	///////////////////////////////////////////////
	// First clear any previously loaded stuff
	cResources* pRes = gpBase->mpEngine->GetResources();

	//////////////////////////////////////////////////////////////////////////////
	// Check file pointed by config file and retrieve image files from there
	iXmlDocument* pDoc = pRes->GetLowLevel()->CreateXmlDocument();
	tWString sConfigPath = gpBase->msPreMenuConfigPath;
#ifdef USERDIR_RESOURCES
	if (gpBase->msUserResourceDir.length()
		&& cPlatform::FileExists(gpBase->msUserResourceDir + sConfigPath)) {
		sConfigPath = gpBase->msUserResourceDir + sConfigPath;
	}
#endif
	if(pDoc->CreateFromFile(sConfigPath))
	{
		/////////////////////////////////////////////////////
		// Set up skin
		tString sSkinFile = pDoc->GetAttributeString("skin", "gui_default.skin");
		mpGuiSet->SetSkin(mpGui->CreateSkin(sSkinFile));

		cXmlNodeListIterator it = pDoc->GetChildIterator();
		while(it.HasNext())
		{
			cXmlElement* pSectionElement = it.Next()->ToElement();

			cLuxPreMenuSection* pSection = hplNew(cLuxPreMenuSection, ());
			if(pSection->Load(pSectionElement, mvGuiSetCenterSize))
				mvSections.push_back(pSection);
			else
				hplDelete(pSection);
		}
	}

	pRes->DestroyXmlDocument(pDoc);
}

//-----------------------------------------------------------------------
