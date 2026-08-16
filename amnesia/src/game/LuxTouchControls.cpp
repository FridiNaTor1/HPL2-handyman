/*
 * Copyright © 2009-2020 Frictional Games
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "LuxTouchControls.h"

#include "LuxBase.h"
#include "LuxTouchFocusIconPolicy.h"
#include "LuxTouchGameplayPolicy.h"
#include "LuxTouchHudGfx.h"
#include "LuxTouchHudVisualPolicy.h"

#if defined(__ANDROID__)
#include "LuxMessageHandler.h"
#include "LuxPlayer.h"
#include "LuxPlayerHelpers.h"
#endif

#include "input/Action.h"
#include "input/Input.h"

#if defined(__ANDROID__)
#include "impl/LowLevelInputSDL.h"
#include "impl/SDLCompat.h"

#include "gui/Gui.h"
#include "gui/GuiSet.h"
#include "gui/Widget.h"
#include "resources/FontManager.h"
#include "resources/Resources.h"
#endif

namespace
{
	const int gvTouchActionIds[] =
	{
		eLuxAction_Interact,
		eLuxAction_Attack,
		eLuxAction_Rotate,
		eLuxAction_Jump,
		eLuxAction_Crouch,
		eLuxAction_Lantern,
		eLuxAction_Inventory,
		eLuxAction_Exit,
		eLuxAction_Run
	};

#if defined(__ANDROID__)
	class cLuxTouchSubAction : public iSubAction
	{
	public:
		cLuxTouchSubAction(cLuxTouchControls* apControls, int alButton)
			: mpControls(apControls), mlButton(alButton)
		{
		}

		bool IsTriggerd() { return mpControls->IsButtonDown(mlButton); }
		float GetValue() { return IsTriggerd() ? 1.0f : 0.0f; }
		tString GetInputName() { return "Touch"; }
		tString GetInputType() { return "Touch"; }

	private:
		cLuxTouchControls* mpControls;
		int mlButton;
	};
#endif
}

cLuxTouchControls::cFinger::cFinger()
	: mlId(-1), mRole(eFingerRole_None), mlButton(-1), mvStart(0), mvPos(0)
{
}

cLuxTouchControls::cLuxTouchControls()
	: mState(eLuxInputState_Null), mvMove(0), mvLook(0),
	  mbBackPulse(false), mbMoveRunActive(false), mbHadUiTouch(false),
	  mbJournalNotificationTap(false),
	  mbTextInputActive(false), mbInputPollArmed(true),
	  mbLegacyControlMask(false), mpControlFont(NULL), mpControlGfx(NULL),
	  mpUseGfx(NULL), mpLanternGfx(NULL)
{
	for(int i = 0; i < eTouchButton_LastEnum; ++i)
		mbPressedThisPoll[i] = false;

#if defined(__ANDROID__)
	// SDL normally lets Android consume Back and turns a finger into a single
	// mouse pointer. The game needs Back as an action and raw multi-touch while
	// playing, so both policies are selected explicitly.
	SDL_SetHint("SDL_ANDROID_TRAP_BACK_BUTTON", "1");
	SDL_SetHint("SDL_MOUSE_TOUCH_EVENTS", "0");
	// Raw UI finger events are forwarded in order by the game. SDL's mouse
	// compatibility layer collapses a same-poll tap to its final Up state.
	SDL_SetHint("SDL_TOUCH_MOUSE_EVENTS", "0");

	if(gpBase && gpBase->mpEngine)
	{
		cGui* pGui = gpBase->mpEngine->GetGui();
		// This managed 24px BMFont is already part of the game data. At the
		// touch label's display size it is downsampled instead of enlarged.
		mpControlFont = gpBase->mpEngine->GetResources()->GetFontManager()->
			CreateFontData("menu_gui_default.fnt");
		// A generated high-resolution mask keeps the native-screen HUD crisp
		// without adding a retail-derived asset or changing touch geometry.
		mpControlGfx = LuxCreateTouchControlBacking(pGui);
		if(mpControlGfx == NULL)
		{
			Warning("Could not create the touch-control backing; using the "
				"legacy mask.\n");
			mbLegacyControlMask = true;
			mpControlGfx = pGui->CreateGfxImage(
				"hud_crosshair_active.tga", eGuiMaterial_Alpha);
		}
		mpUseGfx = pGui->CreateGfxImage(
			"hud_crosshair_over_grab.tga", eGuiMaterial_Alpha);
		mpLanternGfx = pGui->CreateGfxImage("lantern.tga", eGuiMaterial_Alpha);
	}
#endif
}

cLuxTouchControls::~cLuxTouchControls()
{
#if defined(__ANDROID__)
	StopTextInput();
	if(gpBase && gpBase->mpEngine)
	{
		cGui* pGui = gpBase->mpEngine->GetGui();
		if(mpControlFont)
			gpBase->mpEngine->GetResources()->GetFontManager()->Destroy(
				mpControlFont);
		if(mpControlGfx) pGui->DestroyGfx(mpControlGfx);
		if(mpUseGfx) pGui->DestroyGfx(mpUseGfx);
		if(mpLanternGfx) pGui->DestroyGfx(mpLanternGfx);
	}
	mpControlFont = NULL;
	mpControlGfx = NULL;
	mpUseGfx = NULL;
	mpLanternGfx = NULL;
#endif
}

void cLuxTouchControls::AddActionBindings(cInput* apInput,
	bool abIncludeSystemBindings)
{
#if defined(__ANDROID__)
	if(apInput == NULL) return;

	for(int i = 0; i < eTouchButton_LastEnum; ++i)
	{
		if(!abIncludeSystemBindings && i == eTouchButton_Exit)
			continue;

		cAction* pAction = apInput->GetAction(gvTouchActionIds[i]);
		if(pAction == NULL) continue;

		bool bAlreadyBound = false;
		for(int j = 0; j < pAction->GetSubActionNum(); ++j)
		{
			if(pAction->GetSubAction(j)->GetInputType() == "Touch")
			{
				bAlreadyBound = true;
				break;
			}
		}
		if(!bAlreadyBound)
			pAction->AddSubAction(hplNew(cLuxTouchSubAction, (this, i)));
	}
#else
	(void)apInput;
	(void)abIncludeSystemBindings;
#endif
}

void cLuxTouchControls::SetState(eLuxInputState aState)
{
#if defined(__ANDROID__)
	if(mState == aState) return;

	Reset();
	mState = aState;
	// ChangeState is followed by ResetActionsToCurrentState. Do not replay the
	// current SDL batch while the actions are being reset.
	mbInputPollArmed = false;
	if(mState == eLuxInputState_Game) StopTextInput();
#else
	mState = aState;
#endif
}

void cLuxTouchControls::ChangeState(eLuxInputState aState)
{
	SetState(aState);
}

void cLuxTouchControls::ArmNextInputPoll()
{
	mbInputPollArmed = true;
}

void cLuxTouchControls::PollInputIfNeeded()
{
#if defined(__ANDROID__)
	if(!mbInputPollArmed) return;
	mbInputPollArmed = false;

	mvLook = 0;
	mbBackPulse = false;
	mbHadUiTouch = false;
	mbJournalNotificationTap = false;
	mPointerModality.BeginPoll();
	mUiQueue.BeginPoll();
	for(int i = 0; i < eTouchButton_LastEnum; ++i)
		mbPressedThisPoll[i] = false;

	cLowLevelInputSDL* pLowLevelInput = dynamic_cast<cLowLevelInputSDL*>(
		gpBase->mpEngine->GetInput()->GetLowLevel());
	if(pLowLevelInput == NULL) return;

	for(std::list<SDL_Event>::const_iterator it = pLowLevelInput->mlstEvents.begin();
		it != pLowLevelInput->mlstEvents.end(); ++it)
	{
		const SDL_Event& event = *it;
		switch(event.type)
		{
		case SDL_FINGERDOWN:
			mPointerModality.RecordTouch();
			if(mState == eLuxInputState_Game)
				ProcessFingerDown((long long)event.tfinger.fingerId,
					cVector2f(event.tfinger.x, event.tfinger.y));
			else
			{
				mbHadUiTouch = true;
				mUiQueue.FingerDown((long long)event.tfinger.fingerId,
					event.tfinger.x, event.tfinger.y);
			}
			break;

		case SDL_FINGERMOTION:
			mPointerModality.RecordTouch();
			if(mState == eLuxInputState_Game)
				ProcessFingerMotion((long long)event.tfinger.fingerId,
					cVector2f(event.tfinger.x, event.tfinger.y));
			else
			{
				mbHadUiTouch = true;
				mUiQueue.FingerMotion((long long)event.tfinger.fingerId,
					event.tfinger.x, event.tfinger.y);
			}
			break;

		case SDL_FINGERUP:
			mPointerModality.RecordTouch();
			if(mState == eLuxInputState_Game)
				ProcessFingerUp((long long)event.tfinger.fingerId);
			else
			{
				mbHadUiTouch = true;
				mUiQueue.FingerUp((long long)event.tfinger.fingerId,
					event.tfinger.x, event.tfinger.y);
			}
			break;

		case SDL_MOUSEMOTION:
			mPointerModality.RecordMouse(event.motion.which, SDL_TOUCH_MOUSEID);
			break;

		case SDL_MOUSEBUTTONDOWN:
		case SDL_MOUSEBUTTONUP:
			mPointerModality.RecordMouse(event.button.which, SDL_TOUCH_MOUSEID);
			break;

		case SDL_MOUSEWHEEL:
			mPointerModality.RecordMouse(event.wheel.which, SDL_TOUCH_MOUSEID);
			break;

		case SDL_KEYDOWN:
			if(event.key.repeat == 0 &&
				(event.key.keysym.sym == SDLK_AC_BACK ||
				 event.key.keysym.scancode == SDL_SCANCODE_AC_BACK))
			{
				if(mbTextInputActive)
					StopTextInput();
				else
					mbBackPulse = true;
			}
			break;

		case SDL_APP_WILLENTERBACKGROUND:
		case SDL_APP_DIDENTERBACKGROUND:
			Reset();
			StopTextInput();
			break;

		case SDL_WINDOWEVENT:
			if(event.window.event == SDL_WINDOWEVENT_FOCUS_LOST)
			{
				Reset();
				StopTextInput();
			}
			break;
		}
	}

	UpdateMove();
#endif
}

void cLuxTouchControls::UpdateTextInput(eLuxInputState aState)
{
#if defined(__ANDROID__)
	if(aState == eLuxInputState_Game)
	{
		StopTextInput();
		return;
	}

	cGui* pGui = gpBase->mpEngine->GetGui();
	cGuiSet* pSet = pGui ? pGui->GetFocusedSet() : NULL;
	iWidget* pWidget = pSet ? pSet->GetFocusedWidget() : NULL;
	if(pWidget == NULL || pWidget->GetType() != eWidgetType_TextBox)
	{
		StopTextInput();
		return;
	}

	if(!mbHadUiTouch && !mbTextInputActive) return;

	const cVector2f vScreen = gpBase->mpEngine->GetGraphics()->GetLowLevel()->GetScreenSizeFloat();
	const cVector2f vVirtual = pSet->GetVirtualSize();
	const cVector2f vOffset = pSet->GetVirtualSizeOffset();
	const cVector3f vWidgetPos = pWidget->GetGlobalPosition();
	const cVector2f vWidgetSize = pWidget->GetSize();
	if(vVirtual.x > 0 && vVirtual.y > 0 && vScreen.x > 0 && vScreen.y > 0)
	{
		SDL_Rect rect;
		rect.x = cMath::RoundToInt((vWidgetPos.x + vOffset.x) * vScreen.x / vVirtual.x);
		rect.y = cMath::RoundToInt((vWidgetPos.y + vOffset.y) * vScreen.y / vVirtual.y);
		rect.w = cMath::RoundToInt(vWidgetSize.x * vScreen.x / vVirtual.x);
		rect.h = cMath::RoundToInt(vWidgetSize.y * vScreen.y / vVirtual.y);
		SDL_SetTextInputRect(&rect);
	}

	if(!mbTextInputActive)
	{
		SDL_StartTextInput();
		mbTextInputActive = true;
	}
#else
	(void)aState;
#endif
}

void cLuxTouchControls::StopTextInput()
{
#if defined(__ANDROID__)
	if(mbTextInputActive)
	{
		SDL_StopTextInput();
		mbTextInputActive = false;
	}
#endif
}

void cLuxTouchControls::Reset()
{
	mvFingers.clear();
	mvMove = 0;
	mvLook = 0;
	mbBackPulse = false;
	mbMoveRunActive = false;
	mbHadUiTouch = false;
	mbJournalNotificationTap = false;
	mPointerModality.Reset();
	mUseLatch.Reset();
	mUiQueue.Reset();
	for(int i = 0; i < eTouchButton_LastEnum; ++i)
		mbPressedThisPoll[i] = false;
}

void cLuxTouchControls::ResolveInteractLatch(bool abHoldAcquired)
{
	mUseLatch.ResolveAcquire(abHoldAcquired);
}

bool cLuxTouchControls::CancelInteractLatch()
{
	return mUseLatch.Cancel();
}

const std::vector<cLuxTouchUiEvent>& cLuxTouchControls::GetUiEvents()
{
	PollInputIfNeeded();
	return mUiQueue.GetEvents();
}

void cLuxTouchControls::ClearUiEvents()
{
	mUiQueue.ClearEvents();
}

bool cLuxTouchControls::ConsumeJournalNotificationTap()
{
	PollInputIfNeeded();
	const bool bTapped = mbJournalNotificationTap;
	mbJournalNotificationTap = false;
	return bTapped;
}

cVector2f cLuxTouchControls::ConsumeLook()
{
	cVector2f vLook = mvLook;
	mvLook = 0;
	return vLook;
}

bool cLuxTouchControls::IsButtonDown(int alButton)
{
	PollInputIfNeeded();
	return IsButtonDownCurrent(alButton);
}

bool cLuxTouchControls::IsHeldObjectRotateGestureActive()
{
	PollInputIfNeeded();
	return IsButtonDownCurrent(eTouchButton_Rotate);
}

bool cLuxTouchControls::IsButtonDownCurrent(int alButton) const
{
#if defined(__ANDROID__)
	if(alButton < 0 || alButton >= eTouchButton_LastEnum) return false;
	if(alButton == eTouchButton_Exit && mbBackPulse) return true;
	if(mbPressedThisPoll[alButton]) return true;
	if(alButton == eTouchButton_Interact && mUseLatch.IsLatched()) return true;
	if(alButton == eTouchButton_Run) return mbMoveRunActive;

	for(size_t i = 0; i < mvFingers.size(); ++i)
	{
		if(mvFingers[i].mRole == eFingerRole_Button &&
			mvFingers[i].mlButton == alButton &&
			alButton != eTouchButton_Interact)
			return true;
	}
#else
	(void)alButton;
#endif
	return false;
}

cLuxTouchControls::cFinger* cLuxTouchControls::FindFinger(long long alId)
{
	for(size_t i = 0; i < mvFingers.size(); ++i)
		if(mvFingers[i].mlId == alId) return &mvFingers[i];
	return NULL;
}

const cLuxTouchControls::cFinger* cLuxTouchControls::FindFingerByRole(
	eFingerRole aRole) const
{
	for(size_t i = 0; i < mvFingers.size(); ++i)
		if(mvFingers[i].mRole == aRole) return &mvFingers[i];
	return NULL;
}

void cLuxTouchControls::ProcessFingerDown(long long alId,
	const cVector2f& avPos)
{
	if(FindFinger(alId)) return;

	cFinger finger;
	finger.mlId = alId;
	finger.mvStart = avPos;
	finger.mvPos = avPos;
	if(HitJournalNotification(avPos))
	{
		finger.mRole = eFingerRole_Button;
		finger.mlButton = -1;
		mbJournalNotificationTap = true;
		mvFingers.push_back(finger);
		return;
	}
	finger.mlButton = HitButton(avPos);
	if(finger.mlButton >= 0)
	{
		finger.mRole = eFingerRole_Button;
		mbPressedThisPoll[finger.mlButton] = true;
		if(finger.mlButton == eTouchButton_Interact)
			mUseLatch.Press();
	}
	else if(avPos.x < 0.43f && FindFingerByRole(eFingerRole_Move) == NULL)
		finger.mRole = eFingerRole_Move;
	else if(FindFingerByRole(eFingerRole_Look) == NULL)
		finger.mRole = eFingerRole_Look;

	mvFingers.push_back(finger);
}

void cLuxTouchControls::ProcessFingerMotion(long long alId,
	const cVector2f& avPos)
{
	cFinger* pFinger = FindFinger(alId);
	if(pFinger == NULL) return;

	const bool bDragControlsLook =
		pFinger->mRole == eFingerRole_Look ||
		(pFinger->mRole == eFingerRole_Button &&
		 (pFinger->mlButton == eTouchButton_Interact ||
		  pFinger->mlButton == eTouchButton_Rotate));
	if(bDragControlsLook)
	{
		const cVector2f vDelta = avPos - pFinger->mvPos;
		const cVector2f vScreen = gpBase->mpEngine->GetGraphics()->GetLowLevel()->GetScreenSizeFloat();
		if(vScreen.y > 0)
		{
			const float fAspect = vScreen.x / vScreen.y;
			const float fTouchSensitivity = 1.25f;
			mvLook += cVector2f(vDelta.x * fAspect, vDelta.y) *
				(fTouchSensitivity / 1.7f);
		}
	}

	pFinger->mvPos = avPos;
}

void cLuxTouchControls::ProcessFingerUp(long long alId)
{
	for(std::vector<cFinger>::iterator it = mvFingers.begin();
		it != mvFingers.end(); ++it)
	{
		if(it->mlId == alId)
		{
			mvFingers.erase(it);
			break;
		}
	}
}

void cLuxTouchControls::UpdateMove()
{
	mvMove = 0;
	const cFinger* pFinger = FindFingerByRole(eFingerRole_Move);
	if(pFinger == NULL)
	{
		mbMoveRunActive = LuxTouchUpdateRunState(
			mbMoveRunActive, false, 0.0f);
		return;
	}

	const cVector2f vScreen = gpBase->mpEngine->GetGraphics()->GetLowLevel()->GetScreenSizeFloat();
	if(vScreen.y <= 0)
	{
		mbMoveRunActive = LuxTouchUpdateRunState(
			mbMoveRunActive, false, 0.0f);
		return;
	}

	const float fAspect = vScreen.x / vScreen.y;
	const float fRadius = 0.14f;
	cVector2f vMove((pFinger->mvPos.x - pFinger->mvStart.x) * fAspect,
		pFinger->mvPos.y - pFinger->mvStart.y);
	vMove /= fRadius;
	const float fLength = vMove.Length();
	if(fLength > 1.0f) vMove /= fLength;
	if(vMove.Length() < 0.12f) vMove = 0;
	mvMove = vMove;
	mbMoveRunActive = LuxTouchUpdateRunState(
		mbMoveRunActive, true, mvMove.y);
}

int cLuxTouchControls::HitButton(const cVector2f& avPos) const
{
#if defined(__ANDROID__)
	const cVector2f vScreen = gpBase->mpEngine->GetGraphics()->GetLowLevel()->GetScreenSizeFloat();
	if(vScreen.y <= 0) return -1;
	const float fAspect = vScreen.x / vScreen.y;

	for(int i = 0; i < eTouchButton_Run; ++i)
	{
		const cLuxTouchHudLayout layout = LuxTouchGetHudLayout(
			static_cast<eLuxTouchHudControl>(i));
		const cVector2f vCenter = GetLayoutPosition(
			cVector2f(layout.mfX, layout.mfY));
		const cVector2f vDelta((avPos.x - vCenter.x) * fAspect,
			avPos.y - vCenter.y);
		if(vDelta.Length() <= layout.mfHitRadius) return i;
	}
#else
	(void)avPos;
#endif
	return -1;
}

bool cLuxTouchControls::HitJournalNotification(const cVector2f& avPos) const
{
#if defined(__ANDROID__)
	return gpBase->mpMessageHandler &&
		gpBase->mpMessageHandler->PointOverJournalNotification(
			ScreenToHud(avPos));
#else
	(void)avPos;
	return false;
#endif
}

cVector2f cLuxTouchControls::ScreenToHud(const cVector2f& avPos) const
{
	return cVector2f(gpBase->mvHudVirtualStartPos.x,
		gpBase->mvHudVirtualStartPos.y) + avPos * gpBase->mvHudVirtualSize;
}

cVector2f cLuxTouchControls::GetLayoutPosition(const cVector2f& avPos) const
{
#if defined(__ANDROID__)
	float fLeft, fTop, fRight, fBottom;
	GetSafeArea(fLeft, fTop, fRight, fBottom);
	return cVector2f(fLeft + avPos.x * (fRight - fLeft),
		fTop + avPos.y * (fBottom - fTop));
#else
	return avPos;
#endif
}

void cLuxTouchControls::GetSafeArea(float& afLeft, float& afTop,
	float& afRight, float& afBottom) const
{
	afLeft = 0;
	afTop = 0;
	afRight = 1;
	afBottom = 1;

#if defined(__ANDROID__)
	const cVector2f vScreen = gpBase->mpEngine->GetGraphics()->GetLowLevel()->GetScreenSizeFloat();
	if(vScreen.x <= 0 || vScreen.y <= 0) return;

	const float fAspect = vScreen.x / vScreen.y;
	const float fPaddingY = 0.018f;
	const float fPaddingX = fPaddingY / fAspect;
	afLeft = fPaddingX;
	afTop = fPaddingY;
	afRight = 1.0f - fPaddingX;
	afBottom = 1.0f - fPaddingY;

#if SDL_VERSION_ATLEAST(2, 0, 5)
	SDL_Rect usable;
	if(SDL_GetDisplayUsableBounds(0, &usable) == 0 && usable.w > 0 && usable.h > 0)
	{
		afLeft = cMath::Max(afLeft,
			cMath::Clamp((float)usable.x / vScreen.x, 0.0f, 1.0f) + fPaddingX);
		afTop = cMath::Max(afTop,
			cMath::Clamp((float)usable.y / vScreen.y, 0.0f, 1.0f) + fPaddingY);
		afRight = cMath::Min(afRight,
			cMath::Clamp((float)(usable.x + usable.w) / vScreen.x, 0.0f, 1.0f) - fPaddingX);
		afBottom = cMath::Min(afBottom,
			cMath::Clamp((float)(usable.y + usable.h) / vScreen.y, 0.0f, 1.0f) - fPaddingY);

		// Some window managers report a usable rectangle in unrelated desktop
		// coordinates. Ignore it if it cannot describe a useful touch region.
		if(afRight - afLeft < 0.5f || afBottom - afTop < 0.5f)
		{
			afLeft = fPaddingX;
			afTop = fPaddingY;
			afRight = 1.0f - fPaddingX;
			afBottom = 1.0f - fPaddingY;
		}
	}
#endif
#endif
}

void cLuxTouchControls::DrawButton(int alButton,
	const cVector2f& avCenter, float afRadius, const tWString& asLabel)
{
#if defined(__ANDROID__)
	const float fSize = afRadius * 2.0f * gpBase->mvHudVirtualSize.y;
	const cVector2f vCenter = ScreenToHud(avCenter);
	DrawControlBackground(alButton, avCenter, afRadius, true);

	iFontData* pFont = mpControlFont ? mpControlFont : gpBase->mpDefaultFont;
	if(pFont && !asLabel.empty())
	{
		const float fFontSize = cMath::Max(10.0f, fSize * 0.20f);
		const float fAlpha = IsButtonDownCurrent(alButton) ? 0.95f : 0.76f;
		gpBase->mpGameHudSet->DrawFont(asLabel, pFont,
			cVector3f(vCenter.x, vCenter.y - fFontSize * 0.5f, 901.0f),
			cVector2f(fFontSize), cColor(1, fAlpha), eFontAlign_Center,
			eGuiMaterial_FontNormal);
	}
#else
	(void)alButton;
	(void)avCenter;
	(void)afRadius;
	(void)asLabel;
#endif
}

void cLuxTouchControls::DrawControlBackground(int alButton,
	const cVector2f& avCenter, float afRadius, bool abEnabled)
{
#if defined(__ANDROID__)
	if(mpControlGfx == NULL) return;

	const bool bDown = alButton >= 0 && IsButtonDownCurrent(alButton);
	const float fAlpha = bDown ? 0.46f : (abEnabled ? 0.27f : 0.13f);
	const float fVisualDiameter = afRadius * 2.0f * gpBase->mvHudVirtualSize.y;
	const float fMaskSize = fVisualDiameter *
		(mbLegacyControlMask ? 4.0f : 1.0f);
	const cVector2f vCenter = ScreenToHud(avCenter);
	const cVector3f vPos(vCenter.x - fMaskSize * 0.5f,
		vCenter.y - fMaskSize * 0.5f, 900.0f);
	const cColor color = bDown ? cColor(0.62f, 0.78f, 0.90f, fAlpha) :
		cColor(0.38f, 0.48f, 0.56f, fAlpha);
	gpBase->mpGameHudSet->DrawGfx(mpControlGfx, vPos,
		cVector2f(fMaskSize), color);
#else
	(void)alButton;
	(void)avCenter;
	(void)afRadius;
	(void)abEnabled;
#endif
}

void cLuxTouchControls::DrawUseButton(const cVector2f& avCenter,
	float afRadius)
{
#if defined(__ANDROID__)
	if(mpUseGfx == NULL) return;

	cGuiGfxElement* pGfx = mpUseGfx;
	cGuiGfxElement* pInteractionGfx = gpBase->mpPlayer ?
		gpBase->mpPlayer->GetCurrentInteractionCrosshair() : NULL;
	const bool bRoutesFocusIcon = LuxTouchRoutesFocusIcon(
		!UsesPhysicalMouse(), pInteractionGfx != NULL);
	if(bRoutesFocusIcon) pGfx = pInteractionGfx;

	const bool bLatched = mUseLatch.IsLatched();
	const bool bPressed = mbPressedThisPoll[eTouchButton_Interact];
	const bool bUsable = gpBase->mpPlayer &&
		(gpBase->mpPlayer->HasInteractableFocus() || bRoutesFocusIcon);
	DrawControlBackground(eTouchButton_Interact, avCenter, afRadius,
		bUsable || bLatched);
	const float fAlpha = bLatched ? 1.0f :
		(bPressed ? 0.9f : (bUsable ? 0.78f : 0.28f));
	const float fSize = afRadius * 2.0f * gpBase->mvHudVirtualSize.y;
	const float fIconSize = LuxTouchIconVisualDiameter(fSize);
	cVector2f vDrawSize(fIconSize);
	const cVector2f vImageSize = pGfx->GetImageSize();
	if(vImageSize.x > 0 && vImageSize.y > 0)
	{
		const float fScale = fIconSize /
			cMath::Max(vImageSize.x, vImageSize.y);
		vDrawSize = vImageSize * fScale;
	}
	const cVector2f vCenter = ScreenToHud(avCenter);
	const cVector3f vPos(vCenter.x - vDrawSize.x * 0.5f,
		vCenter.y - vDrawSize.y * 0.5f, 901.0f);

	if(!bRoutesFocusIcon ||
		gpBase->mpPlayer->OnDrawCurrentInteractionCrosshair(
			pGfx, vPos, vDrawSize))
	{
		gpBase->mpGameHudSet->DrawGfx(pGfx, vPos, vDrawSize,
			cColor(1, fAlpha));
	}
	if(bLatched)
	{
		gpBase->mpGameHudSet->DrawGfx(pGfx,
			vPos + cVector3f(0, 0, 0.5f), vDrawSize,
			cColor(0.65f, 0.8f, 1.0f, 0.45f), eGuiMaterial_Additive);
	}
#else
	(void)avCenter;
	(void)afRadius;
#endif
}

void cLuxTouchControls::DrawLanternButton(const cVector2f& avCenter,
	float afRadius)
{
#if defined(__ANDROID__)
	if(mpLanternGfx == NULL) return;

	cLuxPlayerLantern* pLantern = gpBase->mpPlayer ?
		gpBase->mpPlayer->GetHelperLantern() : NULL;
	const bool bActive = pLantern && pLantern->IsActive();
	const bool bPressed = mbPressedThisPoll[eTouchButton_Lantern];
	const bool bUsable = pLantern && pLantern->CanUse();
	DrawControlBackground(eTouchButton_Lantern, avCenter, afRadius,
		bUsable || bActive);
	const float fAlpha = bActive ? 1.0f :
		(bPressed ? 0.9f : (bUsable ? 0.78f : 0.28f));
	const float fSize = afRadius * 2.0f * gpBase->mvHudVirtualSize.y;
	const float fIconSize = LuxTouchIconVisualDiameter(fSize);
	const cVector2f vCenter = ScreenToHud(avCenter);
	const cVector3f vPos(vCenter.x - fIconSize * 0.5f,
		vCenter.y - fIconSize * 0.5f, 901.0f);

	gpBase->mpGameHudSet->DrawGfx(mpLanternGfx, vPos, cVector2f(fIconSize),
		cColor(1, fAlpha));
	if(bActive)
	{
		gpBase->mpGameHudSet->DrawGfx(mpLanternGfx,
			vPos + cVector3f(0, 0, 0.5f), cVector2f(fIconSize),
			cColor(1.0f, 0.75f, 0.35f, 0.5f), eGuiMaterial_Additive);
	}
#else
	(void)avCenter;
	(void)afRadius;
#endif
}

void cLuxTouchControls::Draw()
{
#if defined(__ANDROID__)
	if(mState != eLuxInputState_Game || mpControlGfx == NULL) return;

	const cLuxTouchHudLayout use = LuxTouchGetHudLayout(eLuxTouchHudControl_Interact);
	const cLuxTouchHudLayout attack = LuxTouchGetHudLayout(eLuxTouchHudControl_Attack);
	const cLuxTouchHudLayout rotate = LuxTouchGetHudLayout(eLuxTouchHudControl_Rotate);
	const cLuxTouchHudLayout jump = LuxTouchGetHudLayout(eLuxTouchHudControl_Jump);
	const cLuxTouchHudLayout crouch = LuxTouchGetHudLayout(eLuxTouchHudControl_Crouch);
	const cLuxTouchHudLayout lantern = LuxTouchGetHudLayout(eLuxTouchHudControl_Lantern);
	const cLuxTouchHudLayout inventory = LuxTouchGetHudLayout(eLuxTouchHudControl_Inventory);
	const cLuxTouchHudLayout exit = LuxTouchGetHudLayout(eLuxTouchHudControl_Exit);
	const cLuxTouchHudLayout move = LuxTouchGetHudLayout(eLuxTouchHudControl_Move);

	DrawUseButton(GetLayoutPosition(cVector2f(use.mfX, use.mfY)),
		use.mfVisualRadius);
	DrawButton(eTouchButton_Attack,
		GetLayoutPosition(cVector2f(attack.mfX, attack.mfY)),
		attack.mfVisualRadius, _W("THROW"));
	DrawButton(eTouchButton_Rotate,
		GetLayoutPosition(cVector2f(rotate.mfX, rotate.mfY)),
		rotate.mfVisualRadius, _W("TURN"));
	DrawButton(eTouchButton_Jump,
		GetLayoutPosition(cVector2f(jump.mfX, jump.mfY)),
		jump.mfVisualRadius, _W("JUMP"));
	DrawButton(eTouchButton_Crouch,
		GetLayoutPosition(cVector2f(crouch.mfX, crouch.mfY)),
		crouch.mfVisualRadius, _W("CROUCH"));
	DrawLanternButton(GetLayoutPosition(cVector2f(lantern.mfX, lantern.mfY)),
		lantern.mfVisualRadius);
	DrawButton(eTouchButton_Inventory,
		GetLayoutPosition(cVector2f(inventory.mfX, inventory.mfY)),
		inventory.mfVisualRadius, _W("BAG"));
	DrawButton(eTouchButton_Exit,
		GetLayoutPosition(cVector2f(exit.mfX, exit.mfY)),
		exit.mfVisualRadius, _W("II"));

	const cFinger* pMoveFinger = FindFingerByRole(eFingerRole_Move);
	const cVector2f vBase = pMoveFinger ? pMoveFinger->mvStart :
		GetLayoutPosition(cVector2f(move.mfX, move.mfY));
	const cVector2f vKnob = vBase + cVector2f(
		mvMove.x * 0.055f * gpBase->mvHudVirtualSize.y / gpBase->mvHudVirtualSize.x,
		mvMove.y * 0.055f);
	DrawButton(eTouchButton_Run, vBase, move.mfVisualRadius, _W(""));
	DrawControlBackground(eTouchButton_Run, vKnob, 0.025f,
		pMoveFinger != NULL);
#endif
}
