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

#include "LuxMessageHandler.h"

#include "LuxMapHandler.h"
#include "LuxInputHandler.h"
#include "LuxHelpFuncs.h"
#include "LuxJournal.h"

#if defined(LUX_HAS_TOUCH_JOURNAL)
#include "LuxJournalTouchPolicy.h"
#endif
#if defined(__ANDROID__)
#include "LuxTouchHudGfx.h"
#endif

#if defined(LUX_HAS_TOUCH_JOURNAL)
static bool LuxUsesTouchJournalButton()
{
#if defined(HPL2_VITA)
	// PS TV has no touch surface and uses Triangle for Journal. Keep the
	// ordinary short-lived journal notification there instead of exposing a
	// permanently visible, non-interactive touch affordance.
	return gpBase && gpBase->mpInputHandler &&
		!gpBase->mpInputHandler->IsVitaTV();
#else
	return true;
#endif
}
#endif

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxMessageHandler::cLuxMessageHandler() : iLuxUpdateable("LuxMusicHandler")
{
	cGui *pGui = gpBase->mpEngine->GetGui();

	mpBlackGfx 	= pGui->CreateGfxFilledRect(cColor(0,1),eGuiMaterial_Alpha);

	mpFont = NULL;

	msQuestAddedSound = gpBase->mpMenuCfg->GetString("Messages", "QuestAddedSound","");
	tString sQuestAddedImage = gpBase->mpMenuCfg->GetString("Messages", "QuestAddedIcon","");
	if(sQuestAddedImage != "")	mpQuestAddedIcon = pGui->CreateGfxImage(sQuestAddedImage, eGuiMaterial_Alpha);
	else					mpQuestAddedIcon = NULL;
#if defined(LUX_HAS_TOUCH_JOURNAL)
	mbJournalTouchLegacyMask = false;
#if defined(__ANDROID__)
	mpJournalTouchBackgroundGfx = LuxCreateTouchControlBacking(pGui);
	if(mpJournalTouchBackgroundGfx == NULL)
	{
		mbJournalTouchLegacyMask = true;
		mpJournalTouchBackgroundGfx = pGui->CreateGfxImage(
			"hud_crosshair_active.tga", eGuiMaterial_Alpha);
	}
#else
	// Vita keeps only the journal icon from the Android gameplay overlay.
	mpJournalTouchBackgroundGfx = NULL;
#endif
#endif

	mvFontSize = gpBase->mpMenuCfg->GetVector2f("Messages", "GameMessageFontSize",0);
}

//-----------------------------------------------------------------------

cLuxMessageHandler::~cLuxMessageHandler()
{
#if defined(LUX_HAS_TOUCH_JOURNAL)
	if(mpJournalTouchBackgroundGfx && gpBase && gpBase->mpEngine)
		gpBase->mpEngine->GetGui()->DestroyGfx(mpJournalTouchBackgroundGfx);
	mpJournalTouchBackgroundGfx = NULL;
#endif
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxMessageHandler::LoadFonts()
{
	tString sFontFile = "game_default.fnt";
	mpFont = LoadFont(sFontFile);
}

void cLuxMessageHandler::OnStart()
{
	
}

//-----------------------------------------------------------------------

void cLuxMessageHandler::Reset()
{
	mbPauseMessageActive = false;
	mfPauseMessageAlpha =0;

	mbQuestMessageActive = false;
#if defined(LUX_HAS_TOUCH_JOURNAL)
	mfQuestMessageAlpha = LuxUsesTouchJournalButton() ?
		LuxJournalTouchIdleAlpha() : 0.0f;
	mbJournalNotificationSoundPending = false;
#else
	mfQuestMessageAlpha = 0;
#endif
	mfQuestMessageTime = 0;

	mQuestOscill.SetUp(0,1,0, 1,1);

	mvLines.clear();
	mpCallback = NULL;
	mbMessageYesNo = false;

	mfMessageAlpha =0;
	mfMessageTime = 0;
}

//-----------------------------------------------------------------------

void cLuxMessageHandler::LoadUserConfig()
{
	mbShowSubtitles = gpBase->mpUserConfig->GetBool("Game", "ShowSubtitles", true);
	mbShowEffectSubtitles = gpBase->mpUserConfig->GetBool("Game", "ShowEffectSubtitles", false);
}

//-----------------------------------------------------------------------

void cLuxMessageHandler::SaveUserConfig()
{
	gpBase->mpUserConfig->SetBool("Game", "ShowSubtitles", mbShowSubtitles);
	gpBase->mpUserConfig->SetBool("Game", "ShowEffectSubtitles", mbShowEffectSubtitles);
}

//-----------------------------------------------------------------------

void cLuxMessageHandler::OnMapEnter(cLuxMap *apMap)
{
	Reset();
}

void cLuxMessageHandler::OnMapLeave(cLuxMap *apMap)
{

}

//-----------------------------------------------------------------------

void cLuxMessageHandler::StarQuestAddedMessage()
{
	StartJournalAddedMessage();
}

void cLuxMessageHandler::StartJournalAddedMessage()
{
#if defined(LUX_HAS_TOUCH_JOURNAL)
	const bool bTouchJournalButton = LuxUsesTouchJournalButton();
	if(bTouchJournalButton &&
		!LuxJournalTouchShouldNotify(gpBase->mpJournal &&
			gpBase->mpJournal->HasUnreadEntry())) return;
#endif
	if(mbQuestMessageActive) return;

	mbQuestMessageActive = true;
#if defined(LUX_HAS_TOUCH_JOURNAL)
	if(bTouchJournalButton)
	{
		mfQuestMessageAlpha = LuxJournalTouchNotificationStartAlpha(
			mfQuestMessageAlpha);
		mbJournalNotificationSoundPending = true;
	}
	else
	{
		mfQuestMessageAlpha = 0.0f;
		mbJournalNotificationSoundPending = false;
	}
#else
	mfQuestMessageAlpha =0;
#endif
	mfQuestMessageTime =0;
}

void cLuxMessageHandler::AcknowledgeJournalEntry()
{
	mbQuestMessageActive = false;
	mfQuestMessageTime = 0;
#if defined(LUX_HAS_TOUCH_JOURNAL)
	mbJournalNotificationSoundPending = false;
#endif
}


//-----------------------------------------------------------------------

void cLuxMessageHandler::StartPauseMessage(const tWString& asText, bool abYesNo, iLuxMessageCallback *apCallback)
{
	mvLines.clear();
	
    mpFont->GetWordWrapRows(500,mvFontSize.y+2,mvFontSize, gpBase->mpHelpFuncs->ParseString(asText),&mvLines);
	mbMessageYesNo = abYesNo;
	mpCallback = apCallback;

	SetPauseMessageActive(true);
}

//-----------------------------------------------------------------------

void cLuxMessageHandler::SetMessage(const tWString& asText, float afTime)
{
	tWString sParsedText = gpBase->mpHelpFuncs->ParseString(asText);
	mfMessageAlpha =0.0f;
	mfMessageTime = afTime <=0 ? gpBase->mpHelpFuncs->GetStringDuration(sParsedText) : afTime;
	
	mvMessageRows.clear();

	mpFont->GetWordWrapRows(700,mvFontSize.y+2,mvFontSize, sParsedText, &mvMessageRows);
}

//-----------------------------------------------------------------------

void cLuxMessageHandler::Update(float afTimeStep)
{
#if defined(LUX_HAS_TOUCH_JOURNAL)
	const bool bTouchJournalButton = LuxUsesTouchJournalButton();
#endif

	////////////////////////////////
	// Message
	if(mfMessageTime > 0)
	{
		mfMessageTime -= afTimeStep;
		
		mfMessageAlpha += afTimeStep*1;
		if(mfMessageAlpha > 1) mfMessageAlpha =1;
	}
	else if(mfMessageAlpha > 0)
	{
		mfMessageAlpha -= afTimeStep * 1.5f;
		if(mfMessageAlpha < 0) mfMessageAlpha =0;
	}

	////////////////////////////////
	// Quest message
	if(mbQuestMessageActive)
	{
#if defined(LUX_HAS_TOUCH_JOURNAL)
		if(bTouchJournalButton)
		{
			if(mbJournalNotificationSoundPending)
			{
				gpBase->mpHelpFuncs->PlayGuiSoundData(msQuestAddedSound,
					eSoundEntryType_Gui);
				mbJournalNotificationSoundPending = false;
			}

			if(mfQuestMessageAlpha < 1)
			{
				mfQuestMessageAlpha += afTimeStep;
				if(mfQuestMessageAlpha > 1)
					mfQuestMessageAlpha = 1;
			}
			else
			{
				mfQuestMessageTime += afTimeStep;
				if(mfQuestMessageTime > 3)
					mbQuestMessageActive = false;
			}
		}
		else
#endif
		{
			if(mfQuestMessageAlpha < 0.1)
			{
				mfQuestMessageAlpha += afTimeStep;
				if(mfQuestMessageAlpha >= 0.1)
					gpBase->mpHelpFuncs->PlayGuiSoundData(msQuestAddedSound, eSoundEntryType_Gui); //Have it here so that is not played directly!
			}
			else if(mfQuestMessageAlpha < 1)
			{
				mfQuestMessageAlpha += afTimeStep;
				if(mfQuestMessageAlpha > 1)
				{
					mfQuestMessageAlpha =1;
				}
			}
			else
			{
				mfQuestMessageTime += afTimeStep;
				if(mfQuestMessageTime > 3)
				{
					mbQuestMessageActive = false;
				}
			}
		}
	}
	else
	{
#if defined(LUX_HAS_TOUCH_JOURNAL)
		const float fTargetAlpha = bTouchJournalButton ?
			LuxJournalTouchIdleAlpha() : 0.0f;
#else
		const float fTargetAlpha = 0;
#endif
		if(mfQuestMessageAlpha < fTargetAlpha)
		{
			mfQuestMessageAlpha += afTimeStep;
			if(mfQuestMessageAlpha > fTargetAlpha)
				mfQuestMessageAlpha = fTargetAlpha;
		}
		else if(mfQuestMessageAlpha > fTargetAlpha)
		{
			mfQuestMessageAlpha -= afTimeStep;
			if(mfQuestMessageAlpha < fTargetAlpha)
				mfQuestMessageAlpha = fTargetAlpha;
		}
	}

#if defined(LUX_HAS_TOUCH_JOURNAL)
	if(bTouchJournalButton ?
		LuxJournalTouchShouldGlow(gpBase->mpJournal &&
			gpBase->mpJournal->HasUnreadEntry()) :
		mfQuestMessageAlpha > 0)
	{
		mQuestOscill.Update(afTimeStep);
	}
#else
	if(mfQuestMessageAlpha >0) mQuestOscill.Update(afTimeStep);
#endif


	////////////////////////////////
	// Pause message
	if(mbPauseMessageActive)
	{
		mfPauseMessageAlpha += afTimeStep * 2.0f;
		if(mfPauseMessageAlpha > 1)mfPauseMessageAlpha = 1;
	}
	else
	{
		mfPauseMessageAlpha -= afTimeStep * 2.0f;
		if(mfPauseMessageAlpha < 0) mfPauseMessageAlpha =0;
	}
}

//-----------------------------------------------------------------------

void cLuxMessageHandler::OnDraw(float afFrameTime)
{
	DrawMessage();
	DrawPauseMessage();
	DrawQuestAdded();
}
//-----------------------------------------------------------------------

void cLuxMessageHandler::DoAction(eLuxPlayerAction aAction, bool abPressed)
{
    if(abPressed)
	{
		SetPauseMessageActive(false);

		if(mbMessageYesNo)
		{
			if(aAction == eLuxPlayerAction_Interact)
			{
				if(mpCallback) mpCallback->OnPress(true);
			}
			else if(aAction == eLuxPlayerAction_Attack)
			{
				if(mpCallback) mpCallback->OnPress(false);
			}
		}
	}
}

//-----------------------------------------------------------------------

void cLuxMessageHandler::SetPauseMessageActive(bool abX)
{
	if(mbPauseMessageActive == abX) return;

	mbPauseMessageActive = abX;

	gpBase->mpMapHandler->SetUpdateActive(mbPauseMessageActive? false : true);
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxMessageHandler::DrawQuestAdded()
{
	if(mfQuestMessageAlpha <= 0 || mpQuestAddedIcon==NULL) return;

	const cVector3f vPos = GetJournalNotificationPosition();

#if defined(LUX_HAS_TOUCH_JOURNAL)
	if(mpJournalTouchBackgroundGfx)
	{
		const cVector2f vIconSize = mpQuestAddedIcon->GetActiveSize();
		const cVector2f vCenter(vPos.x + vIconSize.x * 0.5f,
			vPos.y + vIconSize.y * 0.5f);
		const float fVisualDiameter = cMath::Max(vIconSize.x, vIconSize.y) * 1.15f;
		const float fMaskSize = fVisualDiameter *
			(mbJournalTouchLegacyMask ? 4.0f : 1.0f);
		gpBase->mpGameHudSet->DrawGfx(mpJournalTouchBackgroundGfx,
			cVector3f(vCenter.x - fMaskSize * 0.5f,
				vCenter.y - fMaskSize * 0.5f, vPos.z - 0.1f),
			cVector2f(fMaskSize),
			cColor(0.38f, 0.48f, 0.56f, 0.27f * mfQuestMessageAlpha));
	}
#endif
	gpBase->mpGameHudSet->DrawGfx(mpQuestAddedIcon, vPos, -1, cColor(1, mfQuestMessageAlpha));

#if defined(LUX_HAS_TOUCH_JOURNAL)
	const bool bGlow = LuxUsesTouchJournalButton() ?
		LuxJournalTouchShouldGlow(gpBase->mpJournal &&
			gpBase->mpJournal->HasUnreadEntry()) : true;
#else
	const bool bGlow = true;
#endif
	if(!bGlow) return;

	for(int i=0; i<2; ++i)
		gpBase->mpGameHudSet->DrawGfx(mpQuestAddedIcon, vPos+cVector3f(0,0,1), -1, cColor(mfQuestMessageAlpha*mQuestOscill.val, 1), eGuiMaterial_Additive);
}

//-----------------------------------------------------------------------

cVector3f cLuxMessageHandler::GetJournalNotificationPosition() const
{
	const cVector2f vSafeOffset = LuxCalcGuiSafeOffset(
		gpBase->mvHudVirtualCenterSize, gpBase->mvHudVirtualOffset);
#if defined(HPL2_VITA)
	if(LuxUsesTouchJournalButton())
	{
		// Handheld Vita has no other gameplay touch HUD to avoid; keep Journal
		// at the natural top-left corner requested for front-touch access.
		return cVector3f(20.0f - vSafeOffset.x,
			20.0f - vSafeOffset.y, 10.0f);
	}
	const cVector2f vPos2D = gpBase->mvHudVirtualCenterSize -
		mpQuestAddedIcon->GetActiveSize() - cVector2f(20,20);
	return cVector3f(vPos2D.x + vSafeOffset.x,
		vPos2D.y + vSafeOffset.y, 10.0f);
#elif defined(__ANDROID__)
	// Leave the top-left BAG control unobstructed while keeping the book within
	// the same centered 16:9 safe area on ultra-wide displays.
	return cVector3f(20.0f - vSafeOffset.x, 112.0f, 10.0f);
#else
	const cVector2f vPos2D = gpBase->mvHudVirtualCenterSize -
		mpQuestAddedIcon->GetActiveSize() - cVector2f(20,20);
	return cVector3f(vPos2D.x + vSafeOffset.x,
		vPos2D.y + vSafeOffset.y, 10.0f);
#endif
}

#if defined(LUX_HAS_TOUCH_JOURNAL)
bool cLuxMessageHandler::PointOverJournalNotification(
	const cVector2f& avHudPos) const
{
	if(!LuxUsesTouchJournalButton()) return false;
	if(!LuxJournalTouchButtonIsInteractive(mpQuestAddedIcon != NULL,
		gpBase->mpJournal != NULL))
	{
		return false;
	}

	const cVector3f vPos = GetJournalNotificationPosition();
	const cVector2f vIconSize = mpQuestAddedIcon->GetActiveSize();
	const cVector2f vCenter(vPos.x + vIconSize.x * 0.5f,
		vPos.y + vIconSize.y * 0.5f);
	const cVector2f vHalfSize(cMath::Max(40.0f, vIconSize.x * 0.5f),
		cMath::Max(40.0f, vIconSize.y * 0.5f));
	return cMath::Abs(avHudPos.x - vCenter.x) <= vHalfSize.x &&
		cMath::Abs(avHudPos.y - vCenter.y) <= vHalfSize.y;
}
#endif

//-----------------------------------------------------------------------

void cLuxMessageHandler::DrawMessage()
{
	if(mfMessageAlpha <= 0) return;

	float fAlpha = mfMessageAlpha;
	if(mfPauseMessageAlpha > 0)
	{
		fAlpha = mfMessageAlpha * (1-mfPauseMessageAlpha);
	}
	
	cVector3f vTextPos = cVector3f(400, 345, 4);
	for(size_t i=0; i<mvMessageRows.size(); ++i)
	{
		gpBase->mpGameHudSet->DrawFont(mvMessageRows[i], mpFont,vTextPos,mvFontSize, cColor(1, fAlpha),eFontAlign_Center);
		vTextPos.y += mvFontSize.y+2;
	}
	
}

//-----------------------------------------------------------------------

void cLuxMessageHandler::DrawPauseMessage()
{
	if(mfPauseMessageAlpha <= 0) return;

	////////////////////////
	// Black background
	const cVector2f vScreenSize = gpBase->mpEngine->GetGraphics()->GetLowLevel()->GetScreenSizeFloat();
	if(vScreenSize.y > 0 && vScreenSize.x / vScreenSize.y > (16.0f / 9.0f) + 0.001f)
	{
		gpBase->mpGameHudSet->DrawGfx(mpBlackGfx, gpBase->mvHudVirtualStartPos + cVector3f(0,0,3),
									gpBase->mvHudVirtualSize, cColor(1, mfPauseMessageAlpha*0.5f));
	}
	else
	{
		gpBase->mpGameHudSet->DrawGfx(mpBlackGfx,cVector3f(0,0,3),cVector2f(800,600),cColor(1, mfPauseMessageAlpha*0.5f));
	}

	////////////////////////
	// Text
	cVector3f vTextPos = cVector3f(150, 200, 4);
	for(size_t i=0; i< mvLines.size(); ++i)
	{
		gpBase->mpGameHudSet->DrawFont(mvLines[i], mpFont,vTextPos,mvFontSize, cColor(1, mfPauseMessageAlpha));

		vTextPos.y += mvFontSize.y+2;
	}

	////////////////////////
	// Yes / No
	if(mbMessageYesNo)
	{
		vTextPos.y += 10.0f;
		vTextPos.x = 170;

		gpBase->mpGameHudSet->DrawFont(mpFont,vTextPos,mvFontSize, cColor(1, mfPauseMessageAlpha),_W("Yes"));

		vTextPos.x += 80;
		gpBase->mpGameHudSet->DrawFont(mpFont,vTextPos,mvFontSize-cVector2f(1), cColor(1, mfPauseMessageAlpha),_W("(%ls)"), gpBase->mpInputHandler->GetInputName("Interact").c_str());


		vTextPos.x = 170;
		vTextPos.y += mvFontSize.y+4;
		gpBase->mpGameHudSet->DrawFont(mpFont,vTextPos,mvFontSize, cColor(1, mfPauseMessageAlpha),_W("No"));

		vTextPos.x += 80;
		gpBase->mpGameHudSet->DrawFont(mpFont,vTextPos,mvFontSize-cVector2f(1), cColor(1, mfPauseMessageAlpha),_W("(%ls)"), gpBase->mpInputHandler->GetInputName("Attack").c_str());

	}
}
