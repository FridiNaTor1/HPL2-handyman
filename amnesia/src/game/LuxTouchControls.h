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

#ifndef LUX_TOUCH_CONTROLS_H
#define LUX_TOUCH_CONTROLS_H

#include "LuxTypes.h"
#include "LuxPointerModality.h"
#include "LuxTouchUiQueue.h"
#include "LuxTouchUseLatch.h"

class cLuxTouchControls
{
public:
	cLuxTouchControls();
	~cLuxTouchControls();

	void AddActionBindings(cInput* apInput, bool abIncludeSystemBindings);
	void ChangeState(eLuxInputState aState);
	void ArmNextInputPoll();
	void UpdateTextInput(eLuxInputState aState);
	void Draw();
	void Reset();

	const cVector2f& GetMove() const { return mvMove; }
	cVector2f ConsumeLook();
	bool IsButtonDown(int alButton);
	bool IsHeldObjectRotateGestureActive();
	void ResolveInteractLatch(bool abHoldAcquired);
	bool CancelInteractLatch();
	bool IsInteractLatched() const { return mUseLatch.IsLatched(); }
	const std::vector<cLuxTouchUiEvent>& GetUiEvents();
	void ClearUiEvents();
	bool HasActiveUiFinger() const { return mUiQueue.HasActiveFinger(); }
	bool KeepsUiPointerHeld() const
	{
		return mUiQueue.HasActiveFinger() || mUiQueue.HasPendingRelease();
	}
	bool ConsumeJournalNotificationTap();
	bool HadUiTouch() const { return mbHadUiTouch; }
	bool HadPointerActivity() const { return mPointerModality.HadActivity(); }
	bool UsesPhysicalMouse() const { return mPointerModality.UsesPhysicalMouse(); }

private:
	enum eTouchButton
	{
		eTouchButton_Interact,
		eTouchButton_Attack,
		eTouchButton_Rotate,
		eTouchButton_Jump,
		eTouchButton_Crouch,
		eTouchButton_Lantern,
		eTouchButton_Inventory,
		eTouchButton_Exit,
		eTouchButton_Run,
		eTouchButton_LastEnum
	};

	enum eFingerRole
	{
		eFingerRole_None,
		eFingerRole_Move,
		eFingerRole_Look,
		eFingerRole_Button
	};

	struct cFinger
	{
		cFinger();

		long long mlId;
		eFingerRole mRole;
		int mlButton;
		cVector2f mvStart;
		cVector2f mvPos;
	};

	void SetState(eLuxInputState aState);
	void PollInputIfNeeded();
	bool IsButtonDownCurrent(int alButton) const;
	void ProcessFingerDown(long long alId, const cVector2f& avPos);
	void ProcessFingerMotion(long long alId, const cVector2f& avPos);
	void ProcessFingerUp(long long alId);
	cFinger* FindFinger(long long alId);
	const cFinger* FindFingerByRole(eFingerRole aRole) const;
	int HitButton(const cVector2f& avPos) const;
	void UpdateMove();
	void StopTextInput();

	void DrawButton(int alButton, const cVector2f& avCenter,
		float afRadius, const tWString& asLabel);
	void DrawControlBackground(int alButton, const cVector2f& avCenter,
		float afRadius, bool abEnabled);
	void DrawUseButton(const cVector2f& avCenter, float afRadius);
	void DrawLanternButton(const cVector2f& avCenter, float afRadius);
	bool HitJournalNotification(const cVector2f& avPos) const;
	cVector2f ScreenToHud(const cVector2f& avPos) const;
	cVector2f GetLayoutPosition(const cVector2f& avPos) const;
	void GetSafeArea(float& afLeft, float& afTop,
		float& afRight, float& afBottom) const;

	eLuxInputState mState;
	cVector2f mvMove;
	cVector2f mvLook;
	std::vector<cFinger> mvFingers;
	bool mbBackPulse;
	bool mbMoveRunActive;
	bool mbPressedThisPoll[eTouchButton_LastEnum];
	bool mbHadUiTouch;
	bool mbJournalNotificationTap;
	cLuxPointerModality mPointerModality;
	cLuxTouchUseLatch mUseLatch;
	cLuxTouchUiQueue mUiQueue;
	bool mbTextInputActive;
	bool mbInputPollArmed;
	bool mbLegacyControlMask;
	iFontData* mpControlFont;
	cGuiGfxElement* mpControlGfx;
	cGuiGfxElement* mpUseGfx;
	cGuiGfxElement* mpLanternGfx;
};

#endif // LUX_TOUCH_CONTROLS_H
