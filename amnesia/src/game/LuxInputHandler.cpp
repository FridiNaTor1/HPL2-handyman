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

#include "LuxInputHandler.h"

#include "LuxPlayer.h"
#include "LuxPlayerState.h"
#include "LuxPlayerHelpers.h"

#include "LuxPreMenu.h"
#include "LuxMainMenu.h"
#include "LuxCredits.h"
#include "LuxDemoEnd.h"

#include "LuxInventory.h"
#include "LuxJournal.h"
#include "LuxMessageHandler.h"
#include "LuxMapHandler.h"
#include "LuxSaveHandler.h"
#include "LuxEffectHandler.h"
#include "LuxConfigHandler.h"
#include "LuxLoadScreenHandler.h"

#include "LuxDebugHandler.h"

#if defined(LUX_HAS_TOUCH_JOURNAL)
#include "LuxJournalTouchPolicy.h"
#endif
#if defined(__ANDROID__)
#include "LuxTouchControls.h"
#include "LuxTouchGameplayPolicy.h"

static bool LuxTouchStateHoldsInteraction(eLuxPlayerState aState)
{
	switch(aState)
	{
	case eLuxPlayerState_InteractGrab:
	case eLuxPlayerState_InteractPush:
	case eLuxPlayerState_InteractSwingDoor:
	case eLuxPlayerState_InteractLever:
	case eLuxPlayerState_InteractWheel:
	case eLuxPlayerState_InteractSlide:
		return true;
	default:
		return false;
	}
}
#endif

#if defined(HPL2_VITA)
#include "LuxVitaInput.h"

#include <cstdio>

static eLuxVitaInteractionClass LuxVitaGetInteractionClass(
	eLuxPlayerState aState)
{
	switch(aState)
	{
	case eLuxPlayerState_InteractGrab:
		return eLuxVitaInteractionClass_Grab;
	case eLuxPlayerState_InteractPush:
		return eLuxVitaInteractionClass_Push;
	case eLuxPlayerState_InteractSwingDoor:
		return eLuxVitaInteractionClass_SwingDoor;
	case eLuxPlayerState_InteractLever:
		return eLuxVitaInteractionClass_Lever;
	case eLuxPlayerState_InteractWheel:
		return eLuxVitaInteractionClass_Wheel;
	case eLuxPlayerState_InteractSlide:
		return eLuxVitaInteractionClass_Slide;
	default:
		return eLuxVitaInteractionClass_None;
	}
}

static bool LuxVitaStateHoldsInteraction(eLuxPlayerState aState)
{
	return LuxVitaInteractionIsContinuous(
		LuxVitaGetInteractionClass(aState));
}

static bool LuxVitaStateCanRotate(eLuxPlayerState aState)
{
	return LuxVitaInteractionCanRotate(LuxVitaGetInteractionClass(aState));
}
#endif

//////////////////////////////////////////////////////////////////////////
// ACTION LISTS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

static cLuxAction gvLuxActions[] =
{
	cLuxAction("Exit",eLuxAction_Exit,				false, eLuxActionCategory_System),
	cLuxAction("ExitDirect",eLuxAction_ExitDirect,	false, eLuxActionCategory_System),
	cLuxAction("ScreenShot",eLuxAction_ScreenShot,	false, eLuxActionCategory_System),
	cLuxAction("PrintInfo",eLuxAction_PrintInfo,	false, eLuxActionCategory_System),

	cLuxAction("LeftClick",eLuxAction_LeftClick,	false, eLuxActionCategory_System),
	cLuxAction("MiddleClick",eLuxAction_MiddleClick,false, eLuxActionCategory_System),
	cLuxAction("RightClick",eLuxAction_RightClick,	false, eLuxActionCategory_System),
	cLuxAction("ScrollUp",eLuxAction_ScrollUp,	false, eLuxActionCategory_System),
	cLuxAction("ScrollDown",eLuxAction_ScrollDown,	false, eLuxActionCategory_System),
	cLuxAction("MouseButton6",eLuxAction_MouseButton6Click,	false, eLuxActionCategory_System),
	cLuxAction("MouseButton7",eLuxAction_MouseButton7Click,	false, eLuxActionCategory_System),
	cLuxAction("MouseButton8",eLuxAction_MouseButton8Click,	false, eLuxActionCategory_System),
	cLuxAction("MouseButton9",eLuxAction_MouseButton9Click,	false, eLuxActionCategory_System),

	cLuxAction("UIArrowUp", eLuxAction_UIArrowUp,		false, eLuxActionCategory_System),
	cLuxAction("UIArrowLeft", eLuxAction_UIArrowLeft,		false, eLuxActionCategory_System),
	cLuxAction("UIArrowDown", eLuxAction_UIArrowDown,	false, eLuxActionCategory_System),
	cLuxAction("UIArrowRight", eLuxAction_UIArrowRight,		false, eLuxActionCategory_System),

	cLuxAction("UIPrimary", eLuxAction_UIPrimary,		false, eLuxActionCategory_System),
	cLuxAction("UISecondary", eLuxAction_UISecondary,		false, eLuxActionCategory_System),
	cLuxAction("UIPrevPage", eLuxAction_UIPrevPage,		false, eLuxActionCategory_System),
	cLuxAction("UINextPage", eLuxAction_UINextPage,		false, eLuxActionCategory_System),
	cLuxAction("UIDelete", eLuxAction_UIDelete,		false, eLuxActionCategory_System),
	cLuxAction("UIClear", eLuxAction_UIClear,		false, eLuxActionCategory_System),

	cLuxAction("OpenDebug",eLuxAction_OpenDebug,	false, eLuxActionCategory_System),
	cLuxAction("ReloadMap",eLuxAction_ReloadMap,	false, eLuxActionCategory_System),
	cLuxAction("QuickSave",eLuxAction_QuickSave,	false, eLuxActionCategory_System),
	cLuxAction("QuickLoad",eLuxAction_QuickLoad,	false, eLuxActionCategory_System),
	cLuxAction("FastForward",eLuxAction_FastForward,	false, eLuxActionCategory_System),

	cLuxAction("Inventory",eLuxAction_Inventory,	true, eLuxActionCategory_Misc),
	cLuxAction("Journal",eLuxAction_Journal,		true, eLuxActionCategory_Misc),
	cLuxAction("QuestLog",eLuxAction_QuestLog,		true, eLuxActionCategory_Misc),
	cLuxAction("RecentText", eLuxAction_RecentText, true, eLuxActionCategory_Misc),
	cLuxAction("CrosshairToggle", eLuxAction_CrosshairToggle, true, eLuxActionCategory_Misc),
	
	cLuxAction("Forward",eLuxAction_Forward,	true, eLuxActionCategory_Movement),
	cLuxAction("Backward",eLuxAction_Backward,	true, eLuxActionCategory_Movement),
	cLuxAction("Right",eLuxAction_Right,		true, eLuxActionCategory_Movement),
	cLuxAction("Left",eLuxAction_Left,			true, eLuxActionCategory_Movement),

	cLuxAction("LeanRight",eLuxAction_LeanRight,true, eLuxActionCategory_Movement),
	cLuxAction("LeanLeft",eLuxAction_LeanLeft,	true, eLuxActionCategory_Movement),

#ifdef USE_GAMEPAD
	cLuxAction("Lean",eLuxAction_Lean,	true, eLuxActionCategory_Movement),
	cLuxAction("ZoomOut", eLuxAction_ZoomOut, false, eLuxActionCategory_Action),
	cLuxAction("ZoomIn", eLuxAction_ZoomIn, false, eLuxActionCategory_Action),
#endif

	cLuxAction("Attack",eLuxAction_Attack,		true, eLuxActionCategory_Action),
	cLuxAction("Interact",eLuxAction_Interact,	true, eLuxActionCategory_Action),
	cLuxAction("Ignite",eLuxAction_Ignite,		false, eLuxActionCategory_Action),
	cLuxAction("Rotate",eLuxAction_Rotate,		true, eLuxActionCategory_Action),
	cLuxAction("Holster",eLuxAction_Holster,	false, eLuxActionCategory_Action),
	cLuxAction("Lantern",eLuxAction_Lantern,	true, eLuxActionCategory_Action),

	cLuxAction("Run",eLuxAction_Run,			true, eLuxActionCategory_Movement),
	cLuxAction("Crouch",eLuxAction_Crouch,		true, eLuxActionCategory_Movement),
	cLuxAction("Jump",eLuxAction_Jump,			true, eLuxActionCategory_Movement),


	cLuxAction()
};

#if defined(HPL2_VITA) && defined(USE_GAMEPAD) && USE_SDL2
// Runtime-selected production defaults. The static cross-platform table below
// cannot express a model-dependent Vita/PSTV profile.
static cLuxInput gvLuxVitaHandheldInputs[] =
{
	cLuxInput("GamepadButton", eGamepadButton_Back, eLuxAction_Inventory),
	cLuxInput("GamepadButton", eGamepadButton_DpadRight, eLuxAction_QuestLog),
	cLuxInput("GamepadButton", eGamepadButton_DpadLeft, eLuxAction_RecentText),
	cLuxInput("GamepadAxis.Axis LeftY", eGamepadAxisRange_Negative, eLuxAction_Forward),
	cLuxInput("GamepadAxis.Axis LeftY", eGamepadAxisRange_Positive, eLuxAction_Backward),
	cLuxInput("GamepadAxis.Axis LeftX", eGamepadAxisRange_Positive, eLuxAction_Right),
	cLuxInput("GamepadAxis.Axis LeftX", eGamepadAxisRange_Negative, eLuxAction_Left),
	cLuxInput("GamepadButton", eGamepadButton_X, eLuxAction_Attack),
	cLuxInput("GamepadButton", eGamepadButton_Y, eLuxAction_Lantern),
	cLuxInput("GamepadButton", eGamepadButton_LeftShoulder, eLuxAction_Run),
	cLuxInput("GamepadButton", eGamepadButton_B, eLuxAction_Crouch),
	cLuxInput("GamepadButton", eGamepadButton_A, eLuxAction_Jump),
	cLuxInput()
};

static cLuxInput gvLuxVitaTVInputs[] =
{
	cLuxInput("GamepadButton", eGamepadButton_Back, eLuxAction_Inventory),
	cLuxInput("GamepadButton", eGamepadButton_Y, eLuxAction_Journal),
	cLuxInput("GamepadButton", eGamepadButton_DpadRight, eLuxAction_QuestLog),
	cLuxInput("GamepadButton", eGamepadButton_DpadLeft, eLuxAction_RecentText),
	cLuxInput("GamepadButton", eGamepadButton_LeftStick, eLuxAction_CrosshairToggle),
	cLuxInput("GamepadAxis.Axis LeftY", eGamepadAxisRange_Negative, eLuxAction_Forward),
	cLuxInput("GamepadAxis.Axis LeftY", eGamepadAxisRange_Positive, eLuxAction_Backward),
	cLuxInput("GamepadAxis.Axis LeftX", eGamepadAxisRange_Positive, eLuxAction_Right),
	cLuxInput("GamepadAxis.Axis LeftX", eGamepadAxisRange_Negative, eLuxAction_Left),
	cLuxInput("GamepadAxis.Axis RightTrigger", eGamepadAxisRange_Positive, eLuxAction_Lean),
	cLuxInput("GamepadButton", eGamepadButton_LeftShoulder, eLuxAction_Attack),
	cLuxInput("GamepadButton", eGamepadButton_RightShoulder, eLuxAction_Interact),
	cLuxInput("GamepadButton", eGamepadButton_RightStick, eLuxAction_Rotate),
	cLuxInput("GamepadButton", eGamepadButton_X, eLuxAction_Lantern),
	cLuxInput("GamepadAxis.Axis LeftTrigger", eGamepadAxisRange_Positive, eLuxAction_Run),
	cLuxInput("GamepadButton", eGamepadButton_B, eLuxAction_Crouch),
	cLuxInput("GamepadButton", eGamepadButton_A, eLuxAction_Jump),
	cLuxInput()
};

static cLuxInput* LuxVitaRuntimeDefaultInputs(
	eLuxVitaModelClass aModelClass)
{
	return aModelClass == eLuxVitaModelClass_TV ?
		gvLuxVitaTVInputs : gvLuxVitaHandheldInputs;
}
#endif

//-----------------------------------------------------------------------

// This is a list of all inputs, note that there can be several inputs per action!! (and this is the reason for having two arrays!!)
// Also note though that the current save/load of actions assume that there are no duplicates, and hence DO NOT add duplicates here
//until the key config load is updated!! (Remove this message then).
static cLuxInput gvLuxInputs[] =
{
	cLuxInput("Keyboard", eKey_Escape, eLuxAction_Exit),
	cLuxInput("Keyboard", eKey_F12, eLuxAction_ExitDirect),
	cLuxInput("Keyboard", eKey_F8, eLuxAction_ScreenShot),
	cLuxInput("Keyboard", eKey_P, eLuxAction_PrintInfo),

	cLuxInput("MouseButton", eMouseButton_Left, eLuxAction_LeftClick),
	cLuxInput("MouseButton", eMouseButton_Middle, eLuxAction_MiddleClick),
	cLuxInput("MouseButton", eMouseButton_Right, eLuxAction_RightClick),
	cLuxInput("MouseButton", eMouseButton_WheelUp, eLuxAction_ScrollUp),
	cLuxInput("MouseButton", eMouseButton_WheelDown, eLuxAction_ScrollDown),
	cLuxInput("MouseButton", eMouseButton_Button6, eLuxAction_MouseButton6Click),
	cLuxInput("MouseButton", eMouseButton_Button7, eLuxAction_MouseButton7Click),
	cLuxInput("MouseButton", eMouseButton_Button8, eLuxAction_MouseButton8Click),
	cLuxInput("MouseButton", eMouseButton_Button9, eLuxAction_MouseButton9Click),

#ifdef USE_GAMEPAD
#if USE_SDL2
	cLuxInput("GamepadButton", eGamepadButton_DpadUp, eLuxAction_UIArrowUp),
	cLuxInput("GamepadButton", eGamepadButton_DpadDown, eLuxAction_UIArrowDown),
	cLuxInput("GamepadButton", eGamepadButton_DpadLeft, eLuxAction_UIArrowLeft),
	cLuxInput("GamepadButton", eGamepadButton_DpadRight, eLuxAction_UIArrowRight),

	cLuxInput("GamepadAxis.Axis LeftY", eGamepadAxisRange_Negative, eLuxAction_UIArrowUp),
	cLuxInput("GamepadAxis.Axis LeftX", eGamepadAxisRange_Positive, eLuxAction_UIArrowRight),
	cLuxInput("GamepadAxis.Axis LeftY", eGamepadAxisRange_Positive, eLuxAction_UIArrowDown),
	cLuxInput("GamepadAxis.Axis LeftX", eGamepadAxisRange_Negative, eLuxAction_UIArrowLeft),

	cLuxInput("GamepadButton", eGamepadButton_A, eLuxAction_UIPrimary),
	cLuxInput("GamepadButton", eGamepadButton_B, eLuxAction_UISecondary),
	cLuxInput("GamepadButton", eGamepadButton_LeftShoulder, eLuxAction_UIPrevPage),
	cLuxInput("GamepadButton", eGamepadButton_RightShoulder, eLuxAction_UINextPage),
#if !defined(HPL2_VITA)
	cLuxInput("GamepadAxis.Axis LeftTrigger", eGamepadAxisRange_Positive, eLuxAction_UIPrevPage),
	cLuxInput("GamepadAxis.Axis RightTrigger", eGamepadAxisRange_Positive, eLuxAction_UINextPage),

	cLuxInput("GamepadButton", eGamepadButton_X, eLuxAction_UIDelete),
	cLuxInput("GamepadButton", eGamepadButton_Y, eLuxAction_UIClear),
#endif
#else
	cLuxInput("GamepadHat.Hat 0", eGamepadHatState_Up, eLuxAction_UIArrowUp),
	cLuxInput("GamepadHat.Hat 0", eGamepadHatState_Down, eLuxAction_UIArrowDown),
	cLuxInput("GamepadHat.Hat 0", eGamepadHatState_Left, eLuxAction_UIArrowLeft),
	cLuxInput("GamepadHat.Hat 0", eGamepadHatState_Right, eLuxAction_UIArrowRight),

	cLuxInput("GamepadAxis.Axis 1", eGamepadAxisRange_Negative, eLuxAction_UIArrowUp),
	cLuxInput("GamepadAxis.Axis 0", eGamepadAxisRange_Positive, eLuxAction_UIArrowRight),
	cLuxInput("GamepadAxis.Axis 1", eGamepadAxisRange_Positive, eLuxAction_UIArrowDown),
	cLuxInput("GamepadAxis.Axis 0", eGamepadAxisRange_Negative, eLuxAction_UIArrowLeft),

	cLuxInput("GamepadButton", eGamepadButton_0, eLuxAction_UIPrimary),
	cLuxInput("GamepadButton", eGamepadButton_1, eLuxAction_UISecondary),
	cLuxInput("GamepadButton", eGamepadButton_4, eLuxAction_UIPrevPage),
	cLuxInput("GamepadButton", eGamepadButton_5, eLuxAction_UINextPage),
	cLuxInput("GamepadAxis.Axis 2", eGamepadAxisRange_Positive, eLuxAction_UIPrevPage),
	cLuxInput("GamepadAxis.Axis 2", eGamepadAxisRange_Negative, eLuxAction_UINextPage),

	cLuxInput("GamepadButton", eGamepadButton_2, eLuxAction_UIDelete),
	cLuxInput("GamepadButton", eGamepadButton_3, eLuxAction_UIClear),
#endif
#endif
	
	cLuxInput("Keyboard", eKey_Return, eLuxAction_UIPrimary),

	cLuxInput("Keyboard", eKey_F1, eLuxAction_OpenDebug),
	cLuxInput("Keyboard", eKey_F2, eLuxAction_ReloadMap),
	cLuxInput("Keyboard", eKey_F4, eLuxAction_QuickSave),
	cLuxInput("Keyboard", eKey_F5, eLuxAction_QuickLoad),
	cLuxInput("Keyboard", eKey_F3, eLuxAction_FastForward),
	
	cLuxInput("Keyboard", eKey_Tab, eLuxAction_Inventory),
	cLuxInput("Keyboard", eKey_J, eLuxAction_Journal),
	cLuxInput("Keyboard", eKey_M, eLuxAction_QuestLog),
	cLuxInput("Keyboard", eKey_N, eLuxAction_RecentText),
	cLuxInput("Keyboard", eKey_X, eLuxAction_CrosshairToggle),

	cLuxInput("Keyboard", eKey_W, eLuxAction_Forward),
	cLuxInput("Keyboard", eKey_S, eLuxAction_Backward),
	cLuxInput("Keyboard", eKey_D, eLuxAction_Right),
	cLuxInput("Keyboard", eKey_A, eLuxAction_Left),

	cLuxInput("Keyboard", eKey_E, eLuxAction_LeanRight),
	cLuxInput("Keyboard", eKey_Q, eLuxAction_LeanLeft),

	cLuxInput("Keyboard", eKey_LeftAlt, eLuxAction_Lean),

	cLuxInput("MouseButton", eMouseButton_Right, eLuxAction_Attack),
	cLuxInput("MouseButton", eMouseButton_Left, eLuxAction_Interact),
	cLuxInput("Keyboard", eKey_C, eLuxAction_Ignite),
	cLuxInput("Keyboard", eKey_R, eLuxAction_Rotate),
	cLuxInput("Keyboard", eKey_H, eLuxAction_Holster),
	cLuxInput("Keyboard", eKey_F, eLuxAction_Lantern),
	
	cLuxInput("Keyboard", eKey_LeftShift, eLuxAction_Run),
	cLuxInput("Keyboard", eKey_LeftCtrl, eLuxAction_Crouch),
	cLuxInput("Keyboard", eKey_Space, eLuxAction_Jump),

	///////////////////////////////////////////////////////////////////////
	// Gamepad layout
	// ----------Buttons---------
	// 0 --> A
	// 1 --> B
	// 2 --> X
	// 3 --> Y
	// 4 --> LB
	// 5 --> RB
	// 6 --> Back
	// 7 --> Start
	// 8 --> LA
	// 9 --> RA
	// ------------Hat-------------
	// Up --> DPAD-Up
	// Down --> DPAD-Down
	// Left --> DPAD-Left
	// Right --> DPAD-Right
	// ------------Axis-------------
	// 0 --> (-) Left, (+) Right
	// 1 --> (-) Forward, (+) Back
	// 2 --> (-) Look-Down, (+) Look-Up
	// 3 --> (-) Look-Left, (+) Look-Right
	// 4 --> (-) LTrigger, (+) RTrigger

#ifdef USE_GAMEPAD
#if USE_SDL2
	cLuxInput("GamepadAxis.Axis LeftY", eGamepadAxisRange_Negative, eLuxAction_Forward),
	cLuxInput("GamepadAxis.Axis LeftX", eGamepadAxisRange_Positive, eLuxAction_Right),
	cLuxInput("GamepadAxis.Axis LeftY", eGamepadAxisRange_Positive, eLuxAction_Backward),
	cLuxInput("GamepadAxis.Axis LeftX", eGamepadAxisRange_Negative, eLuxAction_Left),

	cLuxInput("GamepadButton", eGamepadButton_A, eLuxAction_Jump),
#if defined(HPL2_VITA)
	// VitaSDK SDL semantics: Cross=A, Circle=B, Square=X, Triangle=Y.
	cLuxInput("GamepadButton", eGamepadButton_B, eLuxAction_Crouch),
	cLuxInput("GamepadButton", eGamepadButton_X, eLuxAction_Attack),
	cLuxInput("GamepadButton", eGamepadButton_Y, eLuxAction_Lantern),
	cLuxInput("GamepadButton", eGamepadButton_Back, eLuxAction_Inventory),
	cLuxInput("GamepadButton", eGamepadButton_DpadRight, eLuxAction_QuestLog),
	cLuxInput("GamepadButton", eGamepadButton_DpadLeft, eLuxAction_RecentText),
	cLuxInput("GamepadButton", eGamepadButton_LeftShoulder, eLuxAction_Run),
	cLuxInput("GamepadButton", eGamepadButton_Start, eLuxAction_Exit),

	cLuxInput("GamepadButton", eGamepadButton_DpadUp, eLuxAction_ZoomOut),
	cLuxInput("GamepadButton", eGamepadButton_DpadDown, eLuxAction_ZoomIn),
#else
	cLuxInput("GamepadButton", eGamepadButton_B, eLuxAction_Crouch),
	cLuxInput("GamepadButton", eGamepadButton_X, eLuxAction_Lantern),
	cLuxInput("GamepadButton", eGamepadButton_Y, eLuxAction_Journal),
	cLuxInput("GamepadButton", eGamepadButton_DpadRight, eLuxAction_QuestLog),
	cLuxInput("GamepadButton", eGamepadButton_DpadLeft, eLuxAction_RecentText),
	cLuxInput("GamepadButton", eGamepadButton_Back, eLuxAction_Inventory),
	cLuxInput("GamepadButton", eGamepadButton_LeftShoulder, eLuxAction_Attack),
	cLuxInput("GamepadButton", eGamepadButton_RightShoulder, eLuxAction_Interact),
	cLuxInput("GamepadButton", eGamepadButton_Start, eLuxAction_Exit),
	cLuxInput("GamepadButton", eGamepadButton_LeftStick, eLuxAction_CrosshairToggle),
	cLuxInput("GamepadButton", eGamepadButton_RightStick, eLuxAction_Rotate),
	cLuxInput("GamepadAxis.Axis LeftTrigger", eGamepadAxisRange_Positive, eLuxAction_Run),
	cLuxInput("GamepadAxis.Axis RightTrigger", eGamepadAxisRange_Positive, eLuxAction_Lean),

	cLuxInput("GamepadButton", eGamepadButton_DpadUp, eLuxAction_ZoomOut),
	cLuxInput("GamepadButton", eGamepadButton_DpadDown, eLuxAction_ZoomIn),
#endif
#else
	cLuxInput("GamepadAxis.Axis 1", eGamepadAxisRange_Negative, eLuxAction_Forward),
	cLuxInput("GamepadAxis.Axis 0", eGamepadAxisRange_Positive, eLuxAction_Right),
	cLuxInput("GamepadAxis.Axis 1", eGamepadAxisRange_Positive, eLuxAction_Backward),
	cLuxInput("GamepadAxis.Axis 0", eGamepadAxisRange_Negative, eLuxAction_Left),

	cLuxInput("GamepadButton", eGamepadButton_0, eLuxAction_Jump),
	cLuxInput("GamepadButton", eGamepadButton_1, eLuxAction_Crouch),
	cLuxInput("GamepadButton", eGamepadButton_2, eLuxAction_Lantern),
	cLuxInput("GamepadButton", eGamepadButton_3, eLuxAction_Journal),
	cLuxInput("GamepadHat.Hat 0", eGamepadHatState_Right, eLuxAction_QuestLog),
	cLuxInput("GamepadHat.Hat 0", eGamepadHatState_Left, eLuxAction_RecentText),
	cLuxInput("GamepadButton", eGamepadButton_6, eLuxAction_Inventory),
	cLuxInput("GamepadButton", eGamepadButton_4, eLuxAction_Attack),
	cLuxInput("GamepadButton", eGamepadButton_5, eLuxAction_Interact),
	cLuxInput("GamepadButton", eGamepadButton_7, eLuxAction_Exit),
	cLuxInput("GamepadButton", eGamepadButton_8, eLuxAction_CrosshairToggle),
	cLuxInput("GamepadButton", eGamepadButton_9, eLuxAction_Rotate),
	cLuxInput("GamepadAxis.Axis 2", eGamepadAxisRange_Positive, eLuxAction_Run),
	cLuxInput("GamepadAxis.Axis 2", eGamepadAxisRange_Negative, eLuxAction_Lean),
	
	cLuxInput("GamepadHat.Hat 0", eGamepadHatState_Up, eLuxAction_ZoomOut),
	cLuxInput("GamepadHat.Hat 0", eGamepadHatState_Down, eLuxAction_ZoomIn),
#endif
#endif

	cLuxInput()
};

//-----------------------------------------------------------------------

// These are used for the Load/SaveUserConfig, to keep them in one place

static tString gvLuxInputPos[] =
{
	"Primary",
	"Secondary",

	""
};

static tString gsLuxInputStringSeparator = ".";

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxInputHandler::cLuxInputHandler() : iLuxUpdateable("LuxInputHandler")
{
	////////////////////////////////////
	// Get needed engine modules
	mpInput = gpBase->mpEngine->GetInput();
	mpGraphics = gpBase->mpEngine->GetGraphics();
	mpPlayer = NULL;

	////////////////////////////////////
	// Game settings init
	mlMaxSmoothMousePos = gpBase->mpGameCfg->GetInt("Input","MaxSmoothMousePos",0);
	mfPrevSmoothMousePosMul = gpBase->mpGameCfg->GetFloat("Input","PrevSmoothMousePosMul",0);

#if defined(HPL2_VITA)
	mpVitaInput = NULL;
	mVitaModelClass = LuxVitaDetectModelClass();
#endif

#ifdef USE_GAMEPAD
	////////////////////////////////////
	// Set up gamepad
	SetUpGamepad();
#endif

	////////////////////////////////////
	// Create the actions
	CreateActions();

#if defined(__ANDROID__)
	mpTouchControls = hplNew(cLuxTouchControls, ());
	mpTouchControls->AddActionBindings(mpInput, true);
#endif
#if defined(HPL2_VITA)
#ifdef USE_GAMEPAD
	mpVitaInput = hplNew(cLuxVitaInput, (mpPad, mVitaModelClass));
#else
	mpVitaInput = hplNew(cLuxVitaInput, (NULL, mVitaModelClass));
#endif
	mpVitaInput->AddActionBindings(mpInput);
#endif
#if defined(LUX_HAS_TOUCH_UI)
	mvLastTouchUiPos = 0;
	mbHasTouchUiPos = false;
#endif

	////////////////////////////////////
	// Variable init
	mState = eLuxInputState_Game;
	mfMouseActiveAt = -1;

#if defined(__ANDROID__)
	mpTouchControls->ChangeState(mState);
	mpTouchControls->ArmNextInputPoll();
#endif
#if defined(HPL2_VITA)
	mpVitaInput->ChangeState(mState);
	mpVitaInput->ArmNextInputPoll();
#endif
}

//-----------------------------------------------------------------------

cLuxInputHandler::~cLuxInputHandler()
{
#if defined(__ANDROID__)
	hplDelete(mpTouchControls);
#endif
#if defined(HPL2_VITA)
	hplDelete(mpVitaInput);
#endif
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxInputHandler::LoadUserConfig()
{
	mbInvertMouse = gpBase->mpUserConfig->GetBool("Input", "InvertMouse", false);
	mbSmoothMouse = gpBase->mpUserConfig->GetBool("Input", "SmoothMouse", true);

	mfMouseSensitivity = gpBase->mpUserConfig->GetFloat("Input", "MouseSensitivity", 1.0f);

#ifdef USE_GAMEPAD
	mfGamepadWalkSensitivity = gpBase->mpUserConfig->GetFloat("Input", "GamepadWalkSensitivity", 1.0f);
	mfGamepadLookSensitivity = gpBase->mpUserConfig->GetFloat("Input", "GamepadLookSensitivity", 1.5f);

	mbGamepadLookInvert = gpBase->mpUserConfig->GetBool("Input", "InvertGamepadLook", false);
#endif
#if defined(HPL2_VITA)
	SetVitaLeanMode(LuxVitaLeanModeFromInt(
		gpBase->mpUserConfig->GetInt("Input", "VitaLeanMode",
			eLuxVitaLeanMode_RearTouch)));
	const int lVitaControlProfileVersion =
		gpBase->mpUserKeyConfig->GetInt("Vita", "ControlProfileVersion", 0);
	const eLuxVitaModelClass storedVitaModelClass =
		LuxVitaModelClassFromStoredInt(gpBase->mpUserKeyConfig->GetInt(
			"Vita", "ModelClass", eLuxVitaModelClass_Invalid));
	const bool bMigrateVitaControlProfile =
		LuxVitaShouldMigrateControlProfile(lVitaControlProfileVersion,
			storedVitaModelClass, mVitaModelClass);
	bool bVitaMigrationBindingsValid = true;
#endif


#if !defined(HPL2_VITA)
	tString sSep = ".";
#endif
	///////////////////////////////////////////////////////////
	// Load user key config, clear configurable keys first
	for(int i=0;gvLuxActions[i].msName!="";++i)
	{
		cLuxAction* pLuxAction = &gvLuxActions[i];
		if(pLuxAction->mbConfigurable==false)
			continue;

		cAction* pAction = mpInput->GetAction(pLuxAction->mlId);
		pAction->ClearSubActions();

#if defined(HPL2_VITA)
		if(bMigrateVitaControlProfile)
		{
			const cLuxVitaProductionActionBinding* pBinding =
				LuxVitaFindProductionActionBinding(mVitaModelClass,
					pAction->GetName().c_str());
			if(pBinding == NULL)
			{
				bVitaMigrationBindingsValid = false;
				continue;
			}

			if(pBinding->mpPrimary[0] != '\0' &&
				!CreateSubActionFromInputString(pAction,
					pBinding->mpPrimary))
				bVitaMigrationBindingsValid = false;
			if(pBinding->mpSecondary[0] != '\0' &&
				!CreateSubActionFromInputString(pAction,
					pBinding->mpSecondary))
				bVitaMigrationBindingsValid = false;
			continue;
		}
#endif
		
		////////////////////////////////////////////////////////////////
		// Get user key for primary and secondary
		bool bHasUserDefinedInputs = false;

		for(size_t j=0; gvLuxInputPos[j]!=""; ++j)
		{
			tString sInput = gpBase->mpUserKeyConfig->GetString(pAction->GetName(), gvLuxInputPos[j], "");
			if(sInput.empty())
				continue;

			bHasUserDefinedInputs = CreateSubActionFromInputString(pAction, sInput) || 
									bHasUserDefinedInputs;
		}

		// An empty Vita field is a deliberate remap. Once the Vita profile has
		// migrated, never silently restore desktop defaults into it.
#if !defined(HPL2_VITA)
		// If no valid inputs were loaded, load default
		if(bHasUserDefinedInputs==false)
		{
			tLuxInputVec vDefaultInputs = GetDefaultInputsByActionId(pLuxAction->mlId);

			for(size_t i=0; i<vDefaultInputs.size(); ++i)
			{
				cLuxInput* pDefaultInput = vDefaultInputs[i];
				tStringVec vInputParts;
				cString::GetStringVec(pDefaultInput->msInputType, vInputParts, &sSep);
				CreateSubAction(pAction, vInputParts, pDefaultInput->mlValue);

#if 0 && defined(__APPLE__)
				// Heinous Kludge to get a default Mac keyboard shortcut without relying on different config files.
				if (pDefaultInput->mlActionId == eLuxAction_Attack) {
					CreateSubAction(pAction, "Keyboard", eKey_LeftMeta);
				}
#endif
			}
		}
#else
		(void)bHasUserDefinedInputs;
#endif
	}

#if defined(__ANDROID__)
	// Configurable actions are rebuilt above, so restore their touch bindings.
	mpTouchControls->AddActionBindings(mpInput, false);
#endif
#if defined(HPL2_VITA)
	// R Use/rotate is intrinsic to the handheld profile and is not a saved key.
	mpVitaInput->AddActionBindings(mpInput);
	if(bMigrateVitaControlProfile)
	{
		// Set the marker only after the rebuilt actions have been serialized.
		// SetProfile may save mpUserKeyConfig directly, so this ordering keeps
		// the marker and its mappings coherent even without SaveUserConfig.
		SerializeUserKeyConfigBindings();
		if(bVitaMigrationBindingsValid)
		{
			gpBase->mpUserKeyConfig->SetInt("Vita", "ModelClass",
				LuxVitaModelClassToInt(mVitaModelClass));
			gpBase->mpUserKeyConfig->SetInt("Vita", "ControlProfileVersion",
				kLuxVitaControlProfileVersion);
			Log("Vita controls: installed profile v%d for %s.\n",
				kLuxVitaControlProfileVersion,
				LuxVitaModelClassName(mVitaModelClass));
		}
		else
		{
			Warning("Vita control profile migration was incomplete; "
				"it will be retried on the next load.\n");
		}
	}
#endif
}

//-----------------------------------------------------------------------

void cLuxInputHandler::SaveUserConfig()
{
	gpBase->mpUserConfig->SetBool("Input", "InvertMouse", mbInvertMouse);
	gpBase->mpUserConfig->SetBool("Input", "SmoothMouse", mbSmoothMouse);

	gpBase->mpUserConfig->SetFloat("Input", "MouseSensitivity", mfMouseSensitivity);

#ifdef USE_GAMEPAD
	gpBase->mpUserConfig->SetBool("Input", "InvertGamepadLook", mbGamepadLookInvert);
	
	gpBase->mpUserConfig->SetFloat("Input", "GamepadWalkSensitivity", mfGamepadWalkSensitivity);
	gpBase->mpUserConfig->SetFloat("Input", "GamepadLookSensitivity", mfGamepadLookSensitivity);
#endif
#if defined(HPL2_VITA)
	gpBase->mpUserConfig->SetInt("Input", "VitaLeanMode",
		LuxVitaLeanModeToInt(GetVitaLeanMode()));
#endif

	SerializeUserKeyConfigBindings();
}

//-----------------------------------------------------------------------

void cLuxInputHandler::SerializeUserKeyConfigBindings()
{
	//////////////////////////////////////////////////
	// Save key config
	tStringVec vInputStringFields;
	for(int i=0;gvLuxInputPos[i]!="";++i)
		vInputStringFields.push_back(gvLuxInputPos[i]);

	// Go through all actions and save configurable ones
	for(int i=0;gvLuxActions[i].msName!="";++i)
	{
		cLuxAction* pLuxAction = &gvLuxActions[i];
		if(pLuxAction->mbConfigurable==false)
			continue;

		cAction* pAction = mpInput->GetAction(pLuxAction->mlId);
		size_t j=0;
		////////////////////////////////////////////
		// Save sub actions in action
		for(int lSubAction = 0;
			lSubAction < pAction->GetSubActionNum() && j < vInputStringFields.size();
			++lSubAction)
		{
			iSubAction* pSubAction = pAction->GetSubAction(lSubAction);
#if defined(__ANDROID__) || defined(HPL2_VITA)
			// Touch controls are intrinsic to the mobile layout rather than a
			// user binding and must not consume a primary/secondary config slot.
#if defined(HPL2_VITA)
			if(!LuxVitaCanSerializeInputType(
				pSubAction->GetInputType().c_str())) continue;
#else
			if(pSubAction->GetInputType() == "Touch" ||
				pSubAction->GetInputType() == "Vita") continue;
#endif
#endif
			const tString& sInputPos = vInputStringFields[j];
			
			tString sInputValue = pSubAction->GetInputType() + gsLuxInputStringSeparator + pSubAction->GetInputName();
			
			gpBase->mpUserKeyConfig->SetString(pAction->GetName(), sInputPos, sInputValue);
			++j;
		}
		///////////////////////////////////////////////////////////////////
		// Fill up with empty sub actions to fill up
		for(;j<vInputStringFields.size();++j)
			gpBase->mpUserKeyConfig->SetString(pAction->GetName(), vInputStringFields[j], "");
	}
}

//-----------------------------------------------------------------------

void cLuxInputHandler::OnStart()
{
	mpPlayer = gpBase->mpPlayer;
}

//-----------------------------------------------------------------------

void cLuxInputHandler::Update(float afTimeStep)
{
#if defined(__ANDROID__)
	mpInput->GetLowLevel()->SetMobileLeanActive(
		mState == eLuxInputState_Game);
	if(mpTouchControls->HadPointerActivity())
	{
		cGuiSet* pSet = gpBase->mpEngine->GetGui()->GetFocusedSet();
		if(pSet)
		{
			pSet->SetMouseMovementEnabled(true);
			pSet->SetDrawMouse(mpTouchControls->UsesPhysicalMouse());
		}
	}
#endif
#if defined(HPL2_VITA)
	if(mpVitaInput->HadPointerActivity())
	{
		cGuiSet* pSet = gpBase->mpEngine->GetGui()->GetFocusedSet();
		if(pSet)
		{
			pSet->SetMouseMovementEnabled(true);
			pSet->SetDrawMouse(false);
		}
	}
#endif

	///////////////////////////////////
	// Update input for current state
	UpdateGlobalInput();

	switch(mState)
	{
	//Game
	case eLuxInputState_Game: UpdateGameInput(); break;
	//Main Menu
	case eLuxInputState_MainMenu: UpdateMainMenuInput(); break;
	//Pre Menu
	case eLuxInputState_PreMenu: UpdatePreMenuInput(); break;
	//Inventory
	case eLuxInputState_Inventory: UpdateInventoryInput(); break;
	//Journal
	case eLuxInputState_Journal: UpdateJournalInput(); break;
	//Debug
	case eLuxInputState_Debug: UpdateDebugInput(); break;
	//Credits
	case eLuxInputState_Credits: UpdateCreditsInput(); break;
	//Demo End
	case eLuxInputState_DemoEnd: UpdateDemoEndInput(); break;
	//Load Screen
	case eLuxInputState_LoadScreen: UpdateLoadScreenInput(); break;
	}

#if defined(__ANDROID__)
	mpTouchControls->UpdateTextInput(mState);
	mpTouchControls->ArmNextInputPoll();
#endif
#if defined(HPL2_VITA)
	mpVitaInput->ArmNextInputPoll();
#endif
}

//-----------------------------------------------------------------------

void cLuxInputHandler::Reset()
{
#if defined(__ANDROID__)
	mpInput->GetLowLevel()->SetMobileLeanActive(false);
	ReleaseTouchInteractLatch();
	mpTouchControls->Reset();
	mbHasTouchUiPos = false;
#endif
#if defined(HPL2_VITA)
	ReleaseVitaInteractLatch();
	mpVitaInput->Reset();
	mbHasTouchUiPos = false;
	mVitaDebugChord.Reset();
#endif
}

//-----------------------------------------------------------------------

void cLuxInputHandler::OnDraw(float afFrameTime)
{
#if defined(__ANDROID__)
	(void)afFrameTime;
	mpTouchControls->Draw();
#else
	(void)afFrameTime;
#endif
}

//-----------------------------------------------------------------------

void cLuxInputHandler::OnPostRender(float afFrameTime)
{
	//Turn of logging so it only happens one frame!
	gpBase->mpMapHandler->GetViewport()->GetRenderSettings()->mbLog = false;
}

//-----------------------------------------------------------------------

tWString gsInvalidActionString = _W("InvalidAction");

tWString cLuxInputHandler::GetInputName(const tString& asActionName)
{
	cAction *pAction = mpInput->GetAction(asActionName);
	if(pAction == NULL) return gsInvalidActionString;

    iSubAction *pSubAction = pAction->GetSubAction(0);

	return cString::To16Char(pSubAction->GetInputName());
}

//-----------------------------------------------------------------------

void cLuxInputHandler::ChangeState(eLuxInputState aState)
{
#if defined(__ANDROID__)
	if(mState == eLuxInputState_Game && aState != eLuxInputState_Game)
		ReleaseTouchInteractLatch();
#endif
#if defined(HPL2_VITA)
	if(mState == eLuxInputState_Game && aState != eLuxInputState_Game)
		ReleaseVitaInteractLatch();
	mVitaDebugChord.Reset();
#endif

	mState = aState;

#if defined(__ANDROID__)
	mpTouchControls->ChangeState(aState);
	// The key configuration screen rebuilds action subactions. Restore the
	// intrinsic mobile bindings before resetting the new state.
	mpTouchControls->AddActionBindings(mpInput, true);
	cGuiSet* pFocusedSet = gpBase->mpEngine->GetGui()->GetFocusedSet();
	if(pFocusedSet)
	{
		pFocusedSet->SetMouseMovementEnabled(true);
		pFocusedSet->SetDrawMouse(false);
	}
#endif
#if defined(HPL2_VITA)
	mpVitaInput->ChangeState(aState);
	mpVitaInput->AddActionBindings(mpInput);
	cGuiSet* pFocusedSet = gpBase->mpEngine->GetGui()->GetFocusedSet();
	if(pFocusedSet)
	{
		pFocusedSet->SetMouseMovementEnabled(true);
		pFocusedSet->SetDrawMouse(false);
	}
#endif
#if defined(LUX_HAS_TOUCH_UI)
	mbHasTouchUiPos = false;
#endif
	

	//This rests all actions so changing states does not give unwanted clicks!
	mpInput->ResetActionsToCurrentState();

#if defined(__ANDROID__)
	mpTouchControls->ArmNextInputPoll();
#endif
#if defined(HPL2_VITA)
	mpVitaInput->ArmNextInputPoll();
#endif

	//Reset some stuff
	mlstSmoothMousePos.clear();	//Every state needs new smoothing!

	mvLastAbsMousePos = mpInput->GetMouse()->GetAbsPosition();
}

bool cLuxInputHandler::UsesTouchGameplayControls() const
{
#if defined(__ANDROID__)
	return mpTouchControls && !mpTouchControls->UsesPhysicalMouse();
#else
	return false;
#endif
}

bool cLuxInputHandler::IsPrimaryUiPointerDown()
{
#if defined(__ANDROID__)
	// Raw GUI touches do not feed the desktop LeftClick action. Keep their
	// ownership independently so press-hold-drag survives across input polls.
	// Gameplay HUD fingers never enter this UI queue.
	if(mpTouchControls && mpTouchControls->KeepsUiPointerHeld()) return true;
#endif
#if defined(HPL2_VITA)
	if(mpVitaInput && mpVitaInput->KeepsUiPointerHeld()) return true;
#endif
	return mpInput->IsTriggerd(eLuxAction_LeftClick) ||
		mpInput->IsTriggerd(eLuxAction_UIPrimary);
}

bool cLuxInputHandler::ShouldDrawPickedItemAtPointer()
{
#if defined(__ANDROID__)
	if(mpTouchControls && mpTouchControls->HasActiveUiFinger()) return true;
#endif
#if defined(HPL2_VITA)
	if(mpVitaInput && mpVitaInput->HasActiveUiFinger()) return true;
#endif
	// UIPrimary can keep a picked item alive for keyboard/gamepad operation,
	// but only a physical pointer or active touch should make it follow the
	// GUI mouse position.
	return mpInput->IsTriggerd(eLuxAction_LeftClick);
}

#if defined(__ANDROID__)
bool cLuxInputHandler::IsNonTouchInteractDown() const
{
	cAction* pAction = mpInput->GetAction(eLuxAction_Interact);
	if(pAction == NULL) return false;

	for(int i = 0; i < pAction->GetSubActionNum(); ++i)
	{
		iSubAction* pSubAction = pAction->GetSubAction(i);
		if(pSubAction->GetInputType() != "Touch" && pSubAction->IsTriggerd())
			return true;
	}
	return false;
}

void cLuxInputHandler::ReleaseTouchInteractLatch()
{
	const bool bWasLatched = mpTouchControls->CancelInteractLatch();
	if(bWasLatched == false) return;

	if(mpPlayer && LuxTouchStateHoldsInteraction(mpPlayer->GetCurrentState()) &&
		IsNonTouchInteractDown() == false)
	{
		// A container switch intentionally eats input edges. Deliver the
		// touch-only release first so a held prop cannot survive that switch.
		mpPlayer->DoAction(eLuxPlayerAction_Interact, false);
	}

	// Consume the aggregate release edge after the touch-only release. If a
	// physical Interact source is still down, ResetToCurrentState preserves it.
	cAction* pAction = mpInput->GetAction(eLuxAction_Interact);
	if(pAction) pAction->ResetToCurrentState();
}

void cLuxInputHandler::ValidateTouchInteractLatch()
{
	if(mpPlayer == NULL)
	{
		mpTouchControls->CancelInteractLatch();
		return;
	}

	const bool bInputPaused =
		gpBase->mpMessageHandler->IsPauseMessageActive() ||
		gpBase->mpEffectHandler->GetPlayerIsPaused() ||
		mpPlayer->IsDead() || mpPlayer->IsActive() == false;
	if(bInputPaused)
	{
		ReleaseTouchInteractLatch();
		return;
	}

	if(mpTouchControls->IsInteractLatched() &&
		LuxTouchStateHoldsInteraction(mpPlayer->GetCurrentState()) == false)
	{
		ReleaseTouchInteractLatch();
	}
}
#endif

#if defined(HPL2_VITA)
bool cLuxInputHandler::IsNonVitaInteractDown() const
{
	cAction* pAction = mpInput->GetAction(eLuxAction_Interact);
	if(pAction == NULL) return false;

	for(int i = 0; i < pAction->GetSubActionNum(); ++i)
	{
		iSubAction* pSubAction = pAction->GetSubAction(i);
		if(pSubAction->GetInputType() != "Vita" && pSubAction->IsTriggerd())
			return true;
	}
	return false;
}

void cLuxInputHandler::ReleaseVitaInteractLatch()
{
	if(mpVitaInput == NULL) return;
	const bool bWasActive = mpVitaInput->CancelInteractLatch();
	if(!bWasActive) return;

	if(mpPlayer && LuxVitaStateHoldsInteraction(mpPlayer->GetCurrentState()) &&
		IsNonVitaInteractDown() == false)
	{
		mpPlayer->DoAction(eLuxPlayerAction_Interact, false);
	}

	cAction* pAction = mpInput->GetAction(eLuxAction_Interact);
	if(pAction) pAction->ResetToCurrentState();
	#ifdef USE_GAMEPAD
	cAction* pRotateAction = mpInput->GetAction(eLuxAction_Rotate);
	if(pRotateAction) pRotateAction->ResetToCurrentState();
	#endif
}

void cLuxInputHandler::ValidateVitaInteractLatch()
{
	if(mpVitaInput == NULL) return;
	if(mpPlayer == NULL)
	{
		mpVitaInput->CancelInteractLatch();
		return;
	}

	const bool bInputPaused =
		gpBase->mpMessageHandler->IsPauseMessageActive() ||
		gpBase->mpEffectHandler->GetPlayerIsPaused() ||
		mpPlayer->IsDead() || mpPlayer->IsActive() == false;
	if(bInputPaused)
	{
		ReleaseVitaInteractLatch();
		return;
	}

	const bool bContinuousInteraction =
		LuxVitaStateHoldsInteraction(mpPlayer->GetCurrentState());
	const bool bCanRotate =
		LuxVitaStateCanRotate(mpPlayer->GetCurrentState());
	mpVitaInput->SetCanRotateGrabbedObject(bCanRotate);
	if(!bCanRotate)
	{
		// cAction caches its aggregate state during the engine input update.
		// Refresh it after clearing the synthetic policy so Rotate cannot stay
		// true for the remainder of a Grab -> other-state transition frame.
		cAction* pRotateAction = mpInput->GetAction(eLuxAction_Rotate);
		if(pRotateAction) pRotateAction->ResetToCurrentState();
	}
	if(mpVitaInput->IsInteractLatched() && !bContinuousInteraction)
		ReleaseVitaInteractLatch();
}

void cLuxInputHandler::UpdateVitaDebugInputDump()
{
#if defined(USE_GAMEPAD) && defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
	const bool bSelectDown = mpPad &&
		mpPad->ButtonIsDown(eGamepadButton_Back);
	const bool bUpDown = mpPad &&
		mpPad->ButtonIsDown(eGamepadButton_DpadUp);
	mVitaDebugChord.Update(bUpDown, bSelectDown);
	if(mVitaDebugChord.ConsumeDumpRequest())
	{
		const int lPlayerState = mpPlayer ? (int)mpPlayer->GetCurrentState() : -1;
		const float fLean = mpVitaInput ? mpVitaInput->GetLean() : 0.0f;
		const int lLeanMode = mpVitaInput ?
			LuxVitaLeanModeToInt(mpVitaInput->GetLeanMode()) : 0;
		const int lMotionSensor = mpVitaInput &&
			mpVitaInput->HasMotionSensor() ? 1 : 0;
		const int lMotionCalibrated = mpVitaInput &&
			mpVitaInput->IsMotionLeanCalibrated() ? 1 : 0;
		const int lRightDown =
			mpPad->ButtonIsDown(eGamepadButton_RightShoulder) ? 1 : 0;
		const int lLatched =
			mpVitaInput && mpVitaInput->IsInteractLatched() ? 1 : 0;
		const int lRotating =
			mpVitaInput && mpVitaInput->IsRotating() ? 1 : 0;
		const float fLeftX = mpPad->GetAxisValue(eGamepadAxis_LeftX);
		const float fLeftY = mpPad->GetAxisValue(eGamepadAxis_LeftY);
		const float fRightX = mpPad->GetAxisValue(eGamepadAxis_RightX);
		const float fRightY = mpPad->GetAxisValue(eGamepadAxis_RightY);
		const float fFrameTime = gpBase->mpEngine->GetFrameTime();

		const tWString sDebugDir = _W("ux0:data/Amnesia/debug");
		if(!cPlatform::FolderExists(sDebugDir))
			cPlatform::CreateFolder(sDebugDir);
		FILE* pSnapshot = cPlatform::OpenFile(
			_W("ux0:data/Amnesia/debug/input_snapshot.txt"), _W("w"));
		if(pSnapshot)
		{
			fprintf(pSnapshot,
				"time_ms=%lu\ninput_state=%d\nplayer_state=%d\n"
				"frame_ms=%.3f\nright_shoulder=%d\ninteract_latched=%d\n"
				"rotating=%d\nlean_mode=%d\nlean=%.3f\n"
				"motion_sensor=%d\nmotion_calibrated=%d\n"
				"left_stick=%.4f,%.4f\nright_stick=%.4f,%.4f\n",
				cPlatform::GetApplicationTime(), (int)mState, lPlayerState,
				fFrameTime * 1000.0f, lRightDown, lLatched, lRotating,
				lLeanMode, fLean, lMotionSensor, lMotionCalibrated,
				fLeftX, fLeftY, fRightX, fRightY);
			fflush(pSnapshot);
			fclose(pSnapshot);
			Log("Vita debug input snapshot written to "
				"ux0:data/Amnesia/debug/input_snapshot.txt\n");
		}
		else
		{
			Warning("Could not write Vita debug input snapshot to "
				"ux0:data/Amnesia/debug/input_snapshot.txt\n");
		}
	}
#else
	mVitaDebugChord.Reset();
#endif
}
#endif

//-----------------------------------------------------------------------

void cLuxInputHandler::SetMouseSensitivity(float afX)
{
	if(mfMouseSensitivity==afX)
		return;

	mfMouseSensitivity = afX;
}

#if defined(HPL2_VITA)
eLuxVitaLeanMode cLuxInputHandler::GetVitaLeanMode() const
{
	return mpVitaInput ? mpVitaInput->GetLeanMode() :
		eLuxVitaLeanMode_RearTouch;
}

void cLuxInputHandler::SetVitaLeanMode(eLuxVitaLeanMode aMode)
{
	if(mpVitaInput) mpVitaInput->SetLeanMode(aMode);
}
#endif

//-----------------------------------------------------------------------

#ifdef USE_GAMEPAD
void cLuxInputHandler::SetGamepadLookSensitivity(float afX)
{
	if(mfGamepadLookSensitivity==afX)
		return;

	mfGamepadLookSensitivity = afX;
}
#endif

//-----------------------------------------------------------------------

cLuxAction* cLuxInputHandler::GetActionByName(const tString& asName)
{
	for(int i=0; gvLuxActions[i].msName!=""; ++i)
	{
		cLuxAction* pAction = &gvLuxActions[i];

		if(pAction->msName == asName) return pAction;
	}

	return NULL;
}

//-----------------------------------------------------------------------

cLuxAction* cLuxInputHandler::GetActionById(int alId)
{
	for(int i=0; gvLuxActions[i].msName!=""; ++i)
	{
		cLuxAction* pAction = &gvLuxActions[i];

		if(pAction->mlId==alId)
			return pAction;
	}

	return NULL;
}

//-----------------------------------------------------------------------

tLuxActionVec cLuxInputHandler::GetActionsByCategory(eLuxActionCategory aCat)
{
	bool bAddAll = (aCat==eLuxActionCategory_LastEnum);

	tLuxActionVec vActions;
	for(int i=0; gvLuxActions[i].msName!=""; ++i)
	{
		cLuxAction* pAction = &gvLuxActions[i];

		if(bAddAll || pAction->mCat==aCat)
			vActions.push_back(pAction);
	}

	return vActions;
}

//-----------------------------------------------------------------------

tLuxInputVec cLuxInputHandler::GetDefaultInputsByActionId(int alId)
{
	tLuxInputVec vInputs;
#if defined(HPL2_VITA) && defined(USE_GAMEPAD) && USE_SDL2
	cLuxInput* pVitaInput = LuxVitaRuntimeDefaultInputs(mVitaModelClass);
	for(int i = 0; pVitaInput[i].msInputType != ""; ++i)
		if(pVitaInput[i].mlActionId == alId)
			vInputs.push_back(&pVitaInput[i]);
	return vInputs;
#else
	for(int i=0; gvLuxInputs[i].msInputType!=""; ++i)
	{
		cLuxInput* pInput = &gvLuxInputs[i];

		if(pInput->mlActionId==alId
#if defined(HPL2_VITA)
			// The key-config Restore Defaults path must use the same handheld
			// profile as migration, never the co-located desktop bindings.
			&& cString::GetFirstStringPos(pInput->msInputType,
				"Gamepad") == 0
#endif
			)
			vInputs.push_back(pInput);
	}

	return vInputs;
#endif
}

//-----------------------------------------------------------------------

void cLuxInputHandler::ResetSmoothMousePos()
{
	mlstSmoothMousePos.clear();
}

//-----------------------------------------------------------------------

cVector2f cLuxInputHandler::GetSmoothMousePos(const cVector2f& avRelPosMouse)
{
	mlstSmoothMousePos.push_front(avRelPosMouse);
	if((int)mlstSmoothMousePos.size() > mlMaxSmoothMousePos) mlstSmoothMousePos.pop_back();

	float fWeight = 1.0f;
	float fWeightSum =0;
	cVector2f vPosSum=0;
	for(tVector2fListIt it = mlstSmoothMousePos.begin(); it != mlstSmoothMousePos.end(); ++it)
	{
		vPosSum += *it * fWeight;
		fWeightSum += fWeight;
		fWeight *= mfPrevSmoothMousePosMul;	//decrease influence of next pos.
	}

	return vPosSum / fWeightSum;
}

//-----------------------------------------------------------------------

#ifdef USE_GAMEPAD
bool cLuxInputHandler::IsGamepadPresent()
{
	return mpPad!=NULL;
}
#endif

//-----------------------------------------------------------------------

#ifdef USE_GAMEPAD
void cLuxInputHandler::AppDeviceWasPlugged()
{
	SetUpGamepad();
}
#endif

#ifdef USE_GAMEPAD
void cLuxInputHandler::AppDeviceWasRemoved()
{
#if defined(HPL2_VITA)
	ReleaseVitaInteractLatch();
#endif
	SetUpGamepad();
}
#endif

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxInputHandler::UpdateGlobalInput()
{
	/////////////////
	// ScreenShot
	if(mpInput->BecameTriggerd(eLuxAction_ScreenShot))
	{
		tWString sFileName = _W("");
		tWString sBaseName = _W("Screen_");
#ifndef WIN32
		tWString sScreenShotDir = cPlatform::GetSystemSpecialPath(eSystemPath_Personal);
		if (cPlatform::FolderExists(cString::AddSlashAtEndW(sScreenShotDir) + _W("Desktop"))) {
			sScreenShotDir = cString::AddSlashAtEndW(sScreenShotDir) + _W("Desktop");
		}
		sBaseName = cString::AddSlashAtEndW(sScreenShotDir) + _W("Amnesia_");
#endif
		int lCount = 0;

		do{
			sFileName = sBaseName+cString::To16Char("Screenshot")+_W("_");
			sFileName += cString::ToStringW(lCount,3);
			/*
			if(lCount >= 100)		sFileName += _W("")+cString::ToStringW(lCount);
			else if(lCount >= 10)	sFileName += _W("0")+cString::ToStringW(lCount);
			else					sFileName += _W("00")+cString::ToStringW(lCount);
			*/

			sFileName += _W(".")+cString::To16Char(gpBase->mpConfigHandler->msScreenShotExt);
			++lCount;

		}
		while(cPlatform::FileExists(sFileName));
		
		cEngine *pEngine = gpBase->mpEngine;
		
		cBitmap *pBmp = pEngine->GetGraphics()->GetLowLevel()->CopyFrameBufferToBitmap();
		pEngine->GetResources()->GetBitmapLoaderHandler()->SaveBitmap(pBmp,sFileName,0);
		hplDelete(pBmp);
	}

	/////////////////
	// Debug output
	if(mpInput->BecameTriggerd(eLuxAction_PrintInfo))
	{
		gpBase->mpMapHandler->GetViewport()->GetRenderSettings()->mbLog = true;
	}

	/////////////////
	// Send to GUI
	if(CurrentStateSendsInputToGui())
	{
		cGui *pGui = gpBase->mpEngine->GetGui();

		//Key presses
		while(mpInput->GetKeyboard()->KeyIsPressed())
		{
			pGui->SendKeyPress(mpInput->GetKeyboard()->GetKey());
		}

#if defined(LUX_HAS_TOUCH_UI)
		DispatchTouchUiInput(pGui);
#if defined(__ANDROID__)
		if(mpTouchControls->UsesPhysicalMouse())
#else
		if(false)
#endif
		{
#endif
		//Mouse movement
		pGui->SendMousePos(mpInput->GetMouse()->GetAbsPosition(), mpInput->GetMouse()->GetRelPosition());

		
		//Mouse click
		if(mpInput->BecameTriggerd(eLuxAction_LeftClick))		pGui->SendMouseClickDown(eGuiMouseButton_Left);
		if(mpInput->WasTriggerd(eLuxAction_LeftClick))			pGui->SendMouseClickUp(eGuiMouseButton_Left);
		if(mpInput->DoubleTriggerd(eLuxAction_LeftClick, 0.3f))	pGui->SendMouseDoubleClick(eGuiMouseButton_Left);

		if(mpInput->BecameTriggerd(eLuxAction_MiddleClick))		
			pGui->SendMouseClickDown(eGuiMouseButton_Middle);
		if(mpInput->WasTriggerd(eLuxAction_MiddleClick))			pGui->SendMouseClickUp(eGuiMouseButton_Middle);
		if(mpInput->DoubleTriggerd(eLuxAction_MiddleClick, 0.3f))	pGui->SendMouseDoubleClick(eGuiMouseButton_Middle);

		if(mpInput->BecameTriggerd(eLuxAction_RightClick))		pGui->SendMouseClickDown(eGuiMouseButton_Right);
		if(mpInput->WasTriggerd(eLuxAction_RightClick))			pGui->SendMouseClickUp(eGuiMouseButton_Right);
		if(mpInput->DoubleTriggerd(eLuxAction_RightClick, 0.3f))	pGui->SendMouseDoubleClick(eGuiMouseButton_Right);

		if(mpInput->BecameTriggerd(eLuxAction_ScrollUp))		pGui->SendMouseClickDown(eGuiMouseButton_WheelUp);
		if(mpInput->WasTriggerd(eLuxAction_ScrollUp))		pGui->SendMouseClickUp(eGuiMouseButton_WheelUp);

		if(mpInput->BecameTriggerd(eLuxAction_ScrollDown))		pGui->SendMouseClickDown(eGuiMouseButton_WheelDown);
		if(mpInput->WasTriggerd(eLuxAction_ScrollDown))		pGui->SendMouseClickUp(eGuiMouseButton_WheelDown);

		if(mpInput->BecameTriggerd(eLuxAction_MouseButton6Click))		pGui->SendMouseClickDown(eGuiMouseButton_Button6);
		if(mpInput->WasTriggerd(eLuxAction_MouseButton6Click))		pGui->SendMouseClickUp(eGuiMouseButton_Button6);
		if(mpInput->DoubleTriggerd(eLuxAction_MouseButton6Click, 0.3f))	pGui->SendMouseDoubleClick(eGuiMouseButton_Button6);

		if(mpInput->BecameTriggerd(eLuxAction_MouseButton7Click))		pGui->SendMouseClickDown(eGuiMouseButton_Button7);
		if(mpInput->WasTriggerd(eLuxAction_MouseButton7Click))		pGui->SendMouseClickUp(eGuiMouseButton_Button7);
		if(mpInput->DoubleTriggerd(eLuxAction_MouseButton7Click, 0.3f))	pGui->SendMouseDoubleClick(eGuiMouseButton_Button7);
		
		if(mpInput->BecameTriggerd(eLuxAction_MouseButton8Click))		pGui->SendMouseClickDown(eGuiMouseButton_Button8);
		if(mpInput->WasTriggerd(eLuxAction_MouseButton8Click))		pGui->SendMouseClickUp(eGuiMouseButton_Button8);
		if(mpInput->DoubleTriggerd(eLuxAction_MouseButton8Click, 0.3f))	pGui->SendMouseDoubleClick(eGuiMouseButton_Button8);

		if(mpInput->BecameTriggerd(eLuxAction_MouseButton9Click))		pGui->SendMouseClickDown(eGuiMouseButton_Button9);
		if(mpInput->WasTriggerd(eLuxAction_MouseButton9Click))		pGui->SendMouseClickUp(eGuiMouseButton_Button9);
		if(mpInput->DoubleTriggerd(eLuxAction_MouseButton9Click, 0.3f))	pGui->SendMouseDoubleClick(eGuiMouseButton_Button9);
#if defined(LUX_HAS_TOUCH_UI)
		}
#endif

#ifdef USE_GAMEPAD
		mbGamepadUIInput = false;
		mbGamepadUIInput = UpdateGamepadUIInput();
#endif
	}
}

#if defined(LUX_HAS_TOUCH_UI)
bool cLuxInputHandler::DispatchTouchUiInput(cGui* apGui)
{
#if defined(__ANDROID__)
	const std::vector<cLuxTouchUiEvent>& vEvents = mpTouchControls->GetUiEvents();
#else
	const std::vector<cLuxTouchUiEvent>& vEvents = mpVitaInput->GetUiEvents();
#endif
	if(vEvents.empty()) return false;

	const cVector2l vScreen = mpGraphics->GetLowLevel()->GetScreenSizeInt();
	if(vScreen.x <= 0 || vScreen.y <= 0)
	{
#if defined(__ANDROID__)
		mpTouchControls->ClearUiEvents();
#else
		mpVitaInput->ClearUiEvents();
#endif
		mbHasTouchUiPos = false;
		return false;
	}

	for(size_t i = 0; i < vEvents.size(); ++i)
	{
		// A GUI callback can change input state and reset the queue. Keep this
		// event independent of the vector so that transition cannot invalidate
		// fields still needed below.
		const cLuxTouchUiEvent event = vEvents[i];
		cVector2l vPos(
			cMath::RoundToInt(event.mfX * (vScreen.x - 1)),
			cMath::RoundToInt(event.mfY * (vScreen.y - 1)));
		vPos.x = cMath::Clamp(vPos.x, 0, vScreen.x - 1);
		vPos.y = cMath::Clamp(vPos.y, 0, vScreen.y - 1);

		cVector2l vRel(0);
		if(mbHasTouchUiPos && event.mType != eLuxTouchUiEvent_Down)
			vRel = vPos - mvLastTouchUiPos;
		apGui->SendMousePos(vPos, vRel);

		if(event.mType == eLuxTouchUiEvent_Down)
			apGui->SendMouseClickDown(eGuiMouseButton_Left);
		else if(event.mType == eLuxTouchUiEvent_Up)
			apGui->SendMouseClickUp(eGuiMouseButton_Left);

		mvLastTouchUiPos = vPos;
		mbHasTouchUiPos = event.mType != eLuxTouchUiEvent_Up;
	}

#if defined(__ANDROID__)
	mpTouchControls->ClearUiEvents();
#else
	mpVitaInput->ClearUiEvents();
#endif
	return true;
}
#endif

#ifdef USE_GAMEPAD
bool cLuxInputHandler::UpdateGamepadUIInput()
{
	bool bRet = false;
	cGui* pGui = gpBase->mpEngine->GetGui();

	//Key presses
	if(IsGamepadPresent())
	{
		while(mpPad->HasInputUpdates())
		{
			pGui->SendGamepadInput(mpPad->GetInputUpdate());
		}
	}

	int vActionIDs[] = 
	{
		eLuxAction_UIArrowUp,
		eLuxAction_UIArrowRight,
		eLuxAction_UIArrowDown,
		eLuxAction_UIArrowLeft,

		-1,

		eLuxAction_UIPrimary,
		eLuxAction_UISecondary,
		eLuxAction_UIPrevPage,
		eLuxAction_UINextPage,
		eLuxAction_Interact,
		eLuxAction_UIDelete,
		eLuxAction_UIClear,

		-1
	};

	int vInputIDs[] = 
	{
		eUIArrow_Up,
		eUIArrow_Right,
		eUIArrow_Down,
		eUIArrow_Left,

		-1,

		eUIButton_Primary,
		eUIButton_Secondary,
		eUIButton_PrevPage,
		eUIButton_NextPage,
		eUIButton_Interact,
		eUIButton_Delete,
		eUIButton_Clear,

		-1
	};

	int i=0;
	for(; vActionIDs[i]!=-1; ++i)
	{
		int lAction = vActionIDs[i];
		int lInput = vInputIDs[i];

		if(mpInput->BecameTriggerd(lAction))
		{
			pGui->SendUIArrowPress((eUIArrow)lInput);
			bRet = true;
		}
		if(mpInput->WasTriggerd(lAction))
		{
			pGui->SendUIArrowRelease((eUIArrow)lInput);
			bRet = true;
		}
	}

	++i;

	for(; vActionIDs[i]!=-1; ++i)
	{
		int lAction = vActionIDs[i];
		int lInput = vInputIDs[i];

		if(mpInput->BecameTriggerd(lAction))
		{
			pGui->SendUIButtonPress((eUIButton)lInput);
			bRet = true;
		}
		if(mpInput->WasTriggerd(lAction))
		{
			pGui->SendUIButtonRelease((eUIButton)lInput);
			bRet = true;
		}
		if(mpInput->DoubleTriggerd(lAction, 0.3f))
		{
			pGui->SendUIButtonDoublePress((eUIButton)lInput);
			bRet = true;
		}
	}

	return bRet;
}
#endif

//-----------------------------------------------------------------------

void cLuxInputHandler::UpdateGameInput()
{
#if defined(__ANDROID__)
	ValidateTouchInteractLatch();
#endif
#if defined(HPL2_VITA)
	ValidateVitaInteractLatch();
	UpdateVitaDebugInputDump();
#endif

	/////////////////
	// Debug
	if(mpInput->BecameTriggerd(eLuxAction_OpenDebug))
	{
		gpBase->mpDebugHandler->SetDebugWindowActive(true);
	}
	if(mpInput->BecameTriggerd(eLuxAction_ReloadMap) && gpBase->mpConfigHandler->mbLoadDebugMenu)
	{
		gpBase->mpDebugHandler->QuickReloadMap();
	}
	if(mpInput->BecameTriggerd(eLuxAction_FastForward) && gpBase->mpConfigHandler->mbLoadDebugMenu)
	{
		bool bActivate = !gpBase->mpDebugHandler->GetFastForward();

		gpBase->mpDebugHandler->SetFastForward(bActivate);
	}

	if(mpPlayer->IsDead()==false && gpBase->mpDebugHandler->GetAllowQuickSave() && gpBase->mbPTestActivated==false)
	{
		if(mpInput->BecameTriggerd(eLuxAction_QuickSave))
		{
			gpBase->mpSaveHandler->AutoSave();
		}
		if(mpInput->BecameTriggerd(eLuxAction_QuickLoad))
		{
			gpBase->mpSaveHandler->AutoLoad(false);
		}
	}

	////////////////////
	//Exit
	if(mpInput->BecameTriggerd(eLuxAction_Exit))
	{
		gpBase->mpEngine->GetUpdater()->SetContainer("MainMenu");
	}

	////////////////////
	//Toggle Crosshair
	if(mpInput->BecameTriggerd(eLuxAction_CrosshairToggle))
	{
		gpBase->mpPlayer->SetShowCrosshair(!gpBase->mpPlayer->GetShowCrosshair());
	}

	////////////////////
	// Player or other
	if(gpBase->mpMessageHandler->IsPauseMessageActive())
	{
		UpdateGameMessageInput();
	}
	else if(gpBase->mpEffectHandler->GetPlayerIsPaused())
	{
		UpdateGameEffectInput();
	}
	else
	{
		UpdateGamePlayerInput();
	}

}
//-----------------------------------------------------------------------

void cLuxInputHandler::UpdateGamePlayerInput()
{
#if defined(HPL2_VITA)
	const bool bConsumeVitaDebugSelect =
		mVitaDebugChord.ConsumesSelectThisFrame();
	if(bConsumeVitaDebugSelect)
	{
		// Drain both captured edges before any early return (death, inactive
		// player, or menu transition) can reinterpret Select as Inventory.
		mpInput->BecameTriggerd(eLuxAction_Inventory);
		mpInput->WasTriggerd(eLuxAction_Inventory);
	}
#endif

	/////////////////
	// Check if player is dead
	if(mpPlayer->IsDead())
	{
		if(	mpInput->BecameTriggerd(eLuxAction_Attack) ||
			mpInput->BecameTriggerd(eLuxAction_Interact) ||
			mpInput->BecameTriggerd(eLuxAction_Ignite) ||
			mpInput->BecameTriggerd(eLuxAction_Jump) ||
			mpInput->BecameTriggerd(eLuxAction_Crouch) )
		{
			mpPlayer->GetHelperDeath()->OnPressButton();
		}
		return;
	}
	if(mpPlayer->IsActive()==false) return;

	////////////////////
	// High level
	if(mpPlayer->GetCurrentStateData()->AllowPlayerMenus())
	{
#if defined(LUX_HAS_TOUCH_JOURNAL)
#if defined(__ANDROID__)
		const bool bJournalTouchTapped =
			mpTouchControls->ConsumeJournalNotificationTap();
#else
		const bool bJournalTouchTapped =
			mpVitaInput->ConsumeJournalNotificationTap();
#endif
		if(bJournalTouchTapped &&
			gpBase->mpInventory->GetDisabled() == false)
		{
#if defined(__ANDROID__)
			ReleaseTouchInteractLatch();
#else
			ReleaseVitaInteractLatch();
#endif
			if(LuxJournalTouchOpenTarget(
				gpBase->mpJournal->HasUnreadEntry()) ==
				eLuxJournalTouchOpenTarget_LatestUnread &&
				gpBase->mpJournal->OpenLatestUnreadEntry())
			{
				return;
			}

			gpBase->mpEngine->GetUpdater()->SetContainer("Journal");
			return;
		}
#endif
		if(mpInput->BecameTriggerd(eLuxAction_Inventory))
		{
			if(gpBase->mpInventory->GetDisabled()==false)
				gpBase->mpEngine->GetUpdater()->SetContainer("Inventory");
		}
		if(mpInput->BecameTriggerd(eLuxAction_Journal))
		{
			if(gpBase->mpInventory->GetDisabled()==false)
				gpBase->mpEngine->GetUpdater()->SetContainer("Journal");
		}
		if(mpInput->BecameTriggerd(eLuxAction_QuestLog))
		{
			if(gpBase->mpInventory->GetDisabled()==false)
			{
				gpBase->mpJournal->SetForceInstantExit(true);
				gpBase->mpEngine->GetUpdater()->SetContainer("Journal");
				gpBase->mpJournal->ChangeState(eLuxJournalState_QuestLog);
			}
		}
		if(mpInput->BecameTriggerd(eLuxAction_RecentText))
		{
			if(gpBase->mpInventory->GetDisabled()==false)
			{
				gpBase->mpJournal->OpenLastReadText();
			}
		}
	}

	/////////////////
	// Movement Direction
	if(mpInput->IsTriggerd(eLuxAction_Forward))
	{
		mpPlayer->Move(eCharDir_Forward, 1);
	}
	if(mpInput->IsTriggerd(eLuxAction_Backward))
	{
		mpPlayer->Move(eCharDir_Forward, -1);
	}
	if(mpInput->IsTriggerd(eLuxAction_Right))
	{
		mpPlayer->Move(eCharDir_Right, 1);
	}
	if(mpInput->IsTriggerd(eLuxAction_Left))
	{
		mpPlayer->Move(eCharDir_Right, -1);
	}

#if defined(__ANDROID__)
	const cVector2f& vTouchMove = mpTouchControls->GetMove();
	if(vTouchMove.y < 0) mpPlayer->Move(eCharDir_Forward, -vTouchMove.y);
	if(vTouchMove.y > 0) mpPlayer->Move(eCharDir_Forward, -vTouchMove.y);
	if(vTouchMove.x > 0) mpPlayer->Move(eCharDir_Right, vTouchMove.x);
	if(vTouchMove.x < 0) mpPlayer->Move(eCharDir_Right, vTouchMove.x);
#endif

	/////////////////
	// Lean
	const bool bManualLeanRight = mpInput->IsTriggerd(eLuxAction_LeanRight);
	const bool bManualLeanLeft = mpInput->IsTriggerd(eLuxAction_LeanLeft);
	if(bManualLeanRight)
	{
		mpPlayer->SetLean(1);
	}
	if(bManualLeanLeft)
	{
		mpPlayer->SetLean(-1);
	}

#if defined(__ANDROID__)
	// A held manual lean command always wins. The later mouse/gamepad Lean
	// modifier path also retains its existing priority over sensor input.
	if(!bManualLeanRight && !bManualLeanLeft &&
		!mpInput->IsTriggerd(eLuxAction_Lean))
	{
		float fMobileLean = 0.0f;
		if(mpInput->GetLowLevel()->GetMobileLean(fMobileLean))
			mpPlayer->SetLean(fMobileLean);
	}
#endif
#if defined(HPL2_VITA)
	if(!bManualLeanRight && !bManualLeanLeft &&
		!mpInput->IsTriggerd(eLuxAction_Lean))
	{
		mpPlayer->SetLean(mpVitaInput->GetLean());
	}
#endif

	/////////////////
	// Actions

	//Attack
	if(mpInput->BecameTriggerd(eLuxAction_Attack))	mpPlayer->DoAction(eLuxPlayerAction_Attack, true);
	if(mpInput->WasTriggerd(eLuxAction_Attack))		mpPlayer->DoAction(eLuxPlayerAction_Attack, false);

	//Interact
	if(mpInput->BecameTriggerd(eLuxAction_Interact))
	{
		mpInput->BecameTriggerd(eLuxAction_LeftClick); 
		mpPlayer->DoAction(eLuxPlayerAction_Interact ,true);
	}
	if(mpInput->WasTriggerd(eLuxAction_Interact))
	{
		mpInput->WasTriggerd(eLuxAction_LeftClick); 
		mpPlayer->DoAction(eLuxPlayerAction_Interact, false);
	}

#if defined(__ANDROID__)
	const bool bCanLatchInteract =
		LuxTouchStateHoldsInteraction(mpPlayer->GetCurrentState()) &&
		gpBase->mpMessageHandler->IsPauseMessageActive() == false &&
		gpBase->mpEffectHandler->GetPlayerIsPaused() == false &&
		mpPlayer->IsDead() == false && mpPlayer->IsActive();
	mpTouchControls->ResolveInteractLatch(bCanLatchInteract);
#endif
#if defined(HPL2_VITA)
	const bool bCanLatchVitaInteract =
		LuxVitaStateHoldsInteraction(mpPlayer->GetCurrentState()) &&
		gpBase->mpMessageHandler->IsPauseMessageActive() == false &&
		gpBase->mpEffectHandler->GetPlayerIsPaused() == false &&
		mpPlayer->IsDead() == false && mpPlayer->IsActive();
	const bool bCanRotateVitaInteract = bCanLatchVitaInteract &&
		LuxVitaStateCanRotate(mpPlayer->GetCurrentState());
	mpVitaInput->ResolveInteractLatch(bCanLatchVitaInteract,
		bCanRotateVitaInteract);
	if(!bCanRotateVitaInteract)
	{
		cAction* pRotateAction = mpInput->GetAction(eLuxAction_Rotate);
		if(pRotateAction) pRotateAction->ResetToCurrentState();
	}
#endif

	//Ignite
	if(mpInput->BecameTriggerd(eLuxAction_Ignite))	mpPlayer->DoAction(eLuxPlayerAction_Ignite ,true);
	if(mpInput->WasTriggerd(eLuxAction_Ignite))		mpPlayer->DoAction(eLuxPlayerAction_Ignite, false);

	//Holster
	if(mpInput->BecameTriggerd(eLuxAction_Holster))	
	{
		if(gpBase->mpConfigHandler->mbLoadDebugMenu)
		{
			mpPlayer->GiveSanityDamage(10);
			mpPlayer->LowerSanity(3, true);//1.0f / 60.0f);
			mpPlayer->GiveDamage(10, 10, eLuxDamageType_BloodSplat, true, true);
		}	
	}
		//mpPlayer->DoAction(eLuxPlayerAction_Holster ,true);
	//if(mpInput->WasTriggerd(eLuxAction_Holster))	mpPlayer->DoAction(eLuxPlayerAction_Holster, false);
	
	//Lantern
	if(mpInput->BecameTriggerd(eLuxAction_Lantern))	mpPlayer->DoAction(eLuxPlayerAction_Lantern ,true);
	if(mpInput->WasTriggerd(eLuxAction_Lantern))	mpPlayer->DoAction(eLuxPlayerAction_Lantern, false);


	//Scroll
	if(mpInput->BecameTriggerd(eLuxAction_ScrollUp))	mpPlayer->Scroll(1.0f);
	if(mpInput->BecameTriggerd(eLuxAction_ScrollDown))	mpPlayer->Scroll(-1.0f);


	/////////////////
	// Movements

	//Run
	if(mpInput->BecameTriggerd(eLuxAction_Run))	mpPlayer->Run(true);
	if(mpInput->WasTriggerd(eLuxAction_Run))	mpPlayer->Run(false);

	//Jump
	if(mpInput->BecameTriggerd(eLuxAction_Jump))mpPlayer->Jump(true);
	if(mpInput->WasTriggerd(eLuxAction_Jump))	mpPlayer->Jump(false);

	//Crouch
#if defined(HPL2_VITA)
	if(!bConsumeVitaDebugSelect)
	{
#endif
		if(mpInput->BecameTriggerd(eLuxAction_Crouch))
			mpPlayer->Crouch(true);
		if(mpInput->WasTriggerd(eLuxAction_Crouch))
			mpPlayer->Crouch(false);
#if defined(HPL2_VITA)
	}
#endif

	/////////////////
	// Head

	// Mouse
	cVector2l vMouseRelPos = mpInput->GetMouse()->GetRelPosition();
	cVector2f vMouseRelPosFloat = cVector2f(vMouseRelPos.x, vMouseRelPos.y)*mfMouseSensitivity;
	cVector2l vAbsRel = cMath::RoundToInt(vMouseRelPosFloat);
	cVector2f vRelPos = cVector2f((float)vAbsRel.x,(float)vAbsRel.y) / (1.7 * mpGraphics->GetLowLevel()->GetScreenSizeFloat().y);
	cVector2f vFinalPos;

	//Check if position should be smoothed.
	if(mbSmoothMouse)	vFinalPos = GetSmoothMousePos(vRelPos);
	else				vFinalPos = vRelPos;

	//Invert the Y-axis
	if(mbInvertMouse)
	{
		vFinalPos.y = -vFinalPos.y;
	}

#if defined(__ANDROID__)
	cVector2f vTouchLook = mpTouchControls->ConsumeLook() * mfMouseSensitivity;
	vTouchLook *= LuxTouchHeldRotationSensitivityMultiplier(
		mpTouchControls->IsHeldObjectRotateGestureActive(),
		mpPlayer->GetCurrentState() == eLuxPlayerState_InteractGrab);
	if(mbInvertMouse) vTouchLook.y = -vTouchLook.y;
	vFinalPos += vTouchLook;
#endif

	if(mpInput->IsTriggerd(eLuxAction_Lean))
	{
		mpPlayer->AddLean(vRelPos.x);
	}

#ifdef USE_GAMEPAD
	//////////////////////////////////////////
	// Gamepad movement and look
	if(IsGamepadPresent())
	{
#if USE_SDL2
		if(
#if defined(HPL2_VITA)
			!mVitaDebugChord.SuppressesUpThisFrame() &&
#endif
			(mpPad->ButtonIsDown(eGamepadButton_DpadUp) ||
			 mpPad->ButtonIsDown(eGamepadButton_DpadDown)))
#else
		if(mpPad->HatIsInState(eGamepadHat_0, eGamepadHatState_Up) || mpPad->HatIsInState(eGamepadHat_0, eGamepadHatState_Down))
#endif
		{
			if(mpInput->IsTriggerd(eLuxAction_ZoomOut))	mpPlayer->Scroll( gpBase->mpEngine->GetFrameTime() * 8.0f);
			if(mpInput->IsTriggerd(eLuxAction_ZoomIn))	mpPlayer->Scroll(-gpBase->mpEngine->GetFrameTime() * 8.0f);
		}

		//////////////////////////////////////////
		// Walk
		//cVector2f vAnalogWalkAxis = cVector2f(mpPad->GetAxisValue(eGamepadAxis_0), mpPad->GetAxisValue(eGamepadAxis_1));
		
		//if(cMath::Abs(vAnalogWalkAxis.x) > 0.05f)
		//	mpPlayer->Move(eCharDir_Right, vAnalogWalkAxis.x);
		//if(cMath::Abs(vAnalogWalkAxis.y) > 0.05f)
		//	mpPlayer->Move(eCharDir_Forward, -vAnalogWalkAxis.y);
		

		//////////////////////////////////////////
		// Look / Lean
#if USE_SDL2
		cVector2f vAnalogLookAxis = cVector2f(mpPad->GetAxisValue(eGamepadAxis_RightX), mpPad->GetAxisValue(eGamepadAxis_RightY));
#else
		cVector2f vAnalogLookAxis = cVector2f(mpPad->GetAxisValue(eGamepadAxis_4), mpPad->GetAxisValue(eGamepadAxis_3));
#endif

		
		{
			if(mpInput->IsTriggerd(eLuxAction_Rotate))
			{
#if defined(HPL2_VITA)
				// R + right stick rotates the grabbed object. Movement stays on
				// the left stick; D-pad Up/Down handles object distance.
#else
				mpPlayer->Scroll(-gpBase->mpEngine->GetFrameTime() * 6.0f * vAnalogLookAxis.y);

#if USE_SDL2
				vAnalogLookAxis = cVector2f(mpPad->GetAxisValue(eGamepadAxis_LeftX), mpPad->GetAxisValue(eGamepadAxis_LeftY));
#else
				vAnalogLookAxis = cVector2f(mpPad->GetAxisValue(eGamepadAxis_0), mpPad->GetAxisValue(eGamepadAxis_1));
#endif
				cVector2f vE = cMath::Vector2Abs(vAnalogLookAxis);	vE.x = sqrtf(vE.x); vE.y = sqrtf(vE.y);
				vAnalogLookAxis = vE * vAnalogLookAxis * mfGamepadLookSensitivity / 1.25f;

				if(vAnalogLookAxis.Length() > 0)
				{
					mpPlayer->GetCharacterBody()->StopMovement();
				}
#endif
			}

			///////////////
			// Make up for the dead zone
			vAnalogLookAxis -= cVector2f(cMath::Sign(vAnalogLookAxis.x), cMath::Sign(vAnalogLookAxis.y)) * mpPad->GetAxisDeadZoneRadiusValue();
			vAnalogLookAxis *= 1.0 / (1.0f - mpPad->GetAxisDeadZoneRadiusValue());

			cVector2f vExponent = cMath::Vector2Abs(vAnalogLookAxis);	vExponent.x = sqrtf(vExponent.x); vExponent.y = sqrtf(vExponent.y);
			cVector2f vGamepadPos = (vAnalogLookAxis * vExponent) * mfGamepadLookSensitivity*gpBase->mpEngine->GetStepSize();

			//Invert the Y-axis
			if(mbGamepadLookInvert)
			{
				vGamepadPos.y = -vGamepadPos.y;
			}

			vFinalPos += vGamepadPos;
		}		

		if(mpInput->IsTriggerd(eLuxAction_Lean))
		{
			if(cMath::Abs(vAnalogLookAxis.x) > 0.05f) mpPlayer->SetLean(vAnalogLookAxis.x);
			else									  mpPlayer->SetLean(0);
		}
	}
#endif
	if(mpInput->IsTriggerd(eLuxAction_Lean))
	{
		vFinalPos = 0;
	}

	mpPlayer->AddYaw(-vFinalPos.x);
	mpPlayer->AddPitch(-vFinalPos.y);
}

//-----------------------------------------------------------------------

void cLuxInputHandler::UpdateGameMessageInput()
{
	//Attack
	if(mpInput->BecameTriggerd(eLuxAction_Attack))	gpBase->mpMessageHandler->DoAction(eLuxPlayerAction_Attack, true);
	if(mpInput->WasTriggerd(eLuxAction_Attack))		gpBase->mpMessageHandler->DoAction(eLuxPlayerAction_Attack, false);

	//Interact
	if(mpInput->BecameTriggerd(eLuxAction_Interact))gpBase->mpMessageHandler->DoAction(eLuxPlayerAction_Interact ,true);
	if(mpInput->WasTriggerd(eLuxAction_Interact))	gpBase->mpMessageHandler->DoAction(eLuxPlayerAction_Interact, false);

#ifdef USE_GAMEPAD
	////////////
	// Use the UI input from the gamepad to do the same thing
	if(mpInput->BecameTriggerd(eLuxAction_UIPrimary))	gpBase->mpMessageHandler->DoAction(eLuxPlayerAction_Interact, true);
	if(mpInput->WasTriggerd(eLuxAction_UIPrimary))		gpBase->mpMessageHandler->DoAction(eLuxPlayerAction_Interact, false);

	if(mpInput->BecameTriggerd(eLuxAction_UISecondary))	gpBase->mpMessageHandler->DoAction(eLuxPlayerAction_Attack, true);
	if(mpInput->WasTriggerd(eLuxAction_UISecondary))	gpBase->mpMessageHandler->DoAction(eLuxPlayerAction_Attack, false);
#endif
	
}

//-----------------------------------------------------------------------

void cLuxInputHandler:: UpdateGameEffectInput()
{
	//Attack
	if(mpInput->BecameTriggerd(eLuxAction_Attack))	gpBase->mpEffectHandler->DoAction(eLuxPlayerAction_Attack, true);
	if(mpInput->WasTriggerd(eLuxAction_Attack))		gpBase->mpEffectHandler->DoAction(eLuxPlayerAction_Attack, false);

	//Interact
	if(mpInput->BecameTriggerd(eLuxAction_Interact))gpBase->mpEffectHandler->DoAction(eLuxPlayerAction_Interact ,true);
	if(mpInput->WasTriggerd(eLuxAction_Interact))	gpBase->mpEffectHandler->DoAction(eLuxPlayerAction_Interact, false);

#ifdef USE_GAMEPAD
	////////////
	// Use the UI input from the gamepad to do the same thing
	if(mpInput->BecameTriggerd(eLuxAction_UIPrimary))	gpBase->mpEffectHandler->DoAction(eLuxPlayerAction_Interact, true);
	if(mpInput->WasTriggerd(eLuxAction_UIPrimary))		gpBase->mpEffectHandler->DoAction(eLuxPlayerAction_Interact, false);

	if(mpInput->BecameTriggerd(eLuxAction_UISecondary))	gpBase->mpMessageHandler->DoAction(eLuxPlayerAction_Attack, true);
	if(mpInput->WasTriggerd(eLuxAction_UISecondary))	gpBase->mpEffectHandler->DoAction(eLuxPlayerAction_Attack, false);
#endif
}

//-----------------------------------------------------------------------

void cLuxInputHandler::UpdateInventoryInput()
{
	if(ShowMouseOnMouseInput())
	{
		gpBase->mpInventory->GetSet()->SetMouseMovementEnabled(true);
		gpBase->mpInventory->GetSet()->SetDrawMouse(true);
		gpBase->mpInventory->GetSet()->SetDrawFocus(false);
	}

	////////////////////
	//Exit
	if(	mpInput->BecameTriggerd(eLuxAction_Exit) ||
		mpInput->BecameTriggerd(eLuxAction_Inventory))
	{
		gpBase->mpInventory->ExitPressed();
	}

	////////////////////
	//Journal
	if(mpInput->BecameTriggerd(eLuxAction_Journal))
	{
		gpBase->mpInventory->OpenJournal();
	}

	////////////////////
	//If a message is active, we use special input
	if(gpBase->mpInventory->GetMessageActive())
	{
	#if defined(LUX_HAS_TOUCH_UI)
		bool bTouchPressed = false;
	#if defined(__ANDROID__)
		const std::vector<cLuxTouchUiEvent>& vTouchEvents =
			mpTouchControls->GetUiEvents();
	#else
		const std::vector<cLuxTouchUiEvent>& vTouchEvents =
			mpVitaInput->GetUiEvents();
	#endif
		for(size_t i = 0; i < vTouchEvents.size(); ++i)
		{
			if(vTouchEvents[i].mType == eLuxTouchUiEvent_Down)
			{
				bTouchPressed = true;
				break;
			}
		}
	#if defined(__ANDROID__)
		mpTouchControls->ClearUiEvents();
	#else
		mpVitaInput->ClearUiEvents();
	#endif
		if(bTouchPressed)
		{
			gpBase->mpInventory->ExitPressed();
			return;
		}
	#if defined(__ANDROID__)
		if(mpTouchControls->UsesPhysicalMouse())
	#else
		if(false)
	#endif
	#endif
		gpBase->mpEngine->GetGui()->SendMousePos(mpInput->GetMouse()->GetAbsPosition(), mpInput->GetMouse()->GetRelPosition());

		if(	mpInput->BecameTriggerd(eLuxAction_LeftClick) || mpInput->BecameTriggerd(eLuxAction_MiddleClick) ||
			mpInput->BecameTriggerd(eLuxAction_RightClick) ||
			mpInput->BecameTriggerd(eLuxAction_UIPrimary) ||
			mpInput->BecameTriggerd(eLuxAction_UISecondary))
		{
			gpBase->mpInventory->ExitPressed(); //This just exits message!		
		}
	}

}

//-----------------------------------------------------------------------

void cLuxInputHandler::UpdatePreMenuInput()
{
	if(ShowMouseOnMouseInput())
	{
		gpBase->mpPreMenu->GetSet()->SetMouseMovementEnabled(true);
		gpBase->mpPreMenu->GetSet()->SetDrawMouse(true);
	}
	
	////////////////////
	//Key press
	if(mpInput->BecameTriggerd(eLuxAction_Exit) || mpInput->BecameTriggerd(eLuxAction_UIPrimary))
	{
		gpBase->mpPreMenu->ButtonPressed();
	}
}

//-----------------------------------------------------------------------

void cLuxInputHandler::UpdateMainMenuInput()
{
	if(ShowMouseOnMouseInput())
	{
		gpBase->mpMainMenu->GetSet()->SetMouseMovementEnabled(true);
		gpBase->mpMainMenu->GetSet()->SetDrawMouse(true);
	}

	////////////////////
	//Exit
	if(mpInput->BecameTriggerd(eLuxAction_Exit))
	{
		gpBase->mpMainMenu->ExitPressed();
	}
}

//-----------------------------------------------------------------------

void cLuxInputHandler::UpdateJournalInput()
{
	if(ShowMouseOnMouseInput())
	{
		gpBase->mpJournal->GetSet()->SetMouseMovementEnabled(true);
		gpBase->mpJournal->GetSet()->SetDrawMouse(true);
	}

	////////////////////
	//Exit
	if(	mpInput->BecameTriggerd(eLuxAction_Exit))
	{
		gpBase->mpJournal->ExitPressed(false);
	}
	else if(mpInput->BecameTriggerd(eLuxAction_Journal) || 
			mpInput->BecameTriggerd(eLuxAction_QuestLog) || 
			mpInput->BecameTriggerd(eLuxAction_Inventory) ||
			mpInput->BecameTriggerd(eLuxAction_RecentText))
	{
#ifdef USE_GAMEPAD
		if(mbGamepadUIInput==false) gpBase->mpJournal->ExitPressed(true);
#else
		gpBase->mpJournal->ExitPressed(true);
#endif
	}
}

//-----------------------------------------------------------------------

void cLuxInputHandler::UpdateDebugInput()
{
	if(mpInput->BecameTriggerd(eLuxAction_OpenDebug))
	{
		gpBase->mpDebugHandler->SetDebugWindowActive(false);
	}
}

//-----------------------------------------------------------------------

void cLuxInputHandler::UpdateCreditsInput()
{
	if(	mpInput->BecameTriggerd(eLuxAction_Exit) ||
		mpInput->BecameTriggerd(eLuxAction_Jump) ||
		mpInput->BecameTriggerd(eLuxAction_Attack) ||
		mpInput->BecameTriggerd(eLuxAction_Interact) ||
		mpInput->BecameTriggerd(eLuxAction_Inventory))
	{
		gpBase->mpCredits->ExitPressed();
	}
}

//-----------------------------------------------------------------------

void cLuxInputHandler::UpdateDemoEndInput()
{
	if(gpBase->mpDemoEnd)
	{
		if(mpInput->BecameTriggerd(eLuxAction_Exit))
		{
			gpBase->mpDemoEnd->Exit(false);
		}
	}
}

//-----------------------------------------------------------------------


void cLuxInputHandler::UpdateLoadScreenInput()
{
	if(	mpInput->BecameTriggerd(eLuxAction_Exit) ||
		mpInput->BecameTriggerd(eLuxAction_Jump) ||
		mpInput->BecameTriggerd(eLuxAction_Attack) ||
		mpInput->BecameTriggerd(eLuxAction_Interact) ||
		mpInput->BecameTriggerd(eLuxAction_Inventory))
	{
		gpBase->mpLoadScreenHandler->ExitPressed();
	}
}

//-----------------------------------------------------------------------

bool cLuxInputHandler::CurrentStateSendsInputToGui()
{
	switch(mState)
	{
	case eLuxInputState_Inventory:
		{
			//When message is active, do not send anything to GUI.
			if(gpBase->mpInventory->GetMessageActive()) return false;
		}
	case eLuxInputState_Debug: 
	case eLuxInputState_Journal:
	case eLuxInputState_MainMenu: 
	case eLuxInputState_PreMenu:
	case eLuxInputState_DemoEnd:
		return true;	
	}

	return false;
}

//-----------------------------------------------------------------------

void cLuxInputHandler::CreateActions()
{
	//////////////////////////////////
	// Loop through all defined actions and create them
	for(int i=0; gvLuxActions[i].msName != ""; ++i)
	{
		cLuxAction *pLuxAction = &gvLuxActions[i];

        mpInput->CreateAction(pLuxAction->msName, pLuxAction->mlId);
	}

	tString sSep = ".";
	//////////////////////////////////
	// Loop through all defined inputs and bind them to actions
	for(int i=0; gvLuxInputs[i].msInputType != ""; ++i)
	{
		cLuxInput *pLuxInput = &gvLuxInputs[i];

#if defined(HPL2_VITA)
		cLuxAction* pDefaultAction = GetActionById(pLuxInput->mlActionId);
		if(pDefaultAction && pDefaultAction->mbConfigurable)
			continue;
#endif

        cAction *pAction = mpInput->GetAction(pLuxInput->mlActionId);

		int lPara = 0;
		if(pLuxInput->mlActionId==eLuxAction_Forward)
			lPara=1;

		tStringVec vInputParts;
		cString::GetStringVec(pLuxInput->msInputType, vInputParts, &sSep);

		CreateSubAction(pAction, 
						vInputParts,
						pLuxInput->mlValue);
	}

#if defined(HPL2_VITA) && defined(USE_GAMEPAD) && USE_SDL2
	cLuxInput* pVitaInput = LuxVitaRuntimeDefaultInputs(mVitaModelClass);
	for(int i = 0; pVitaInput[i].msInputType != ""; ++i)
	{
		cAction* pAction = mpInput->GetAction(pVitaInput[i].mlActionId);
		tStringVec vInputParts;
		cString::GetStringVec(pVitaInput[i].msInputType, vInputParts, &sSep);
		CreateSubAction(pAction, vInputParts, pVitaInput[i].mlValue);
	}
#endif

}

//-----------------------------------------------------------------------

void cLuxInputHandler::CreateSubAction(cAction *apAction, const tStringVec& avType, int alValue)
{
	tString sType = cString::ToLowerCase(avType[0]);
	
    //Keyboard
	if(sType == "keyboard")
	{
		apAction->AddKey((eKey)alValue);
	}
	//Mouse
	else if(sType == "mousebutton")
	{
		apAction->AddMouseButton((eMouseButton)alValue);
	}
#ifdef USE_GAMEPAD
	//Gamepad
	else if(cString::GetFirstStringPos(sType, "gamepad")==0)
	{
		if(avType[0]=="GamepadButton")
			apAction->AddGamepadButton(0, (eGamepadButton)alValue);
		else
		{
			eGamepadHat hat = iGamepad::StringToHat(avType[1]);
			eGamepadAxis axis = iGamepad::StringToAxis(avType[1]);

			//////////////////////////////////////////////////
			// Gamepad elements
			if(hat!=eGamepadHat_LastEnum)
			{
				apAction->AddGamepadHat(0, hat, (eGamepadHatState)alValue);
			}
			else if(axis!=eGamepadAxis_LastEnum)
			{
				apAction->AddGamepadAxis(0, axis, (eGamepadAxisRange)alValue, 0.25f);
			}
		}
	}
#endif
}

//-----------------------------------------------------------------------

tStringVec cLuxInputHandler::GetInputValueStrings(const tString& asX)
{
	tStringVec vInputStrings;
	cString::GetStringVec(asX, vInputStrings);

	return vInputStrings;
}

//-----------------------------------------------------------------------

bool cLuxInputHandler::CreateSubActionFromInputString(cAction* apAction, const tString& asInputString)
{
	tString sSep = ".";
	tStringVec vInputParts;
	cString::GetStringVec(asInputString, vInputParts, &sSep);

	if(vInputParts.empty()==false)
	{
		int lInputValue = -1;
		tString sInputType = cString::ToLowerCase(vInputParts[0]);
				
		///////////////////////////////////////////////////
		// Now check if the input type - value combo is valid
		if(sInputType=="keyboard")
		{
			lInputValue = mpInput->GetKeyboard()->StringToKey(vInputParts[1]);
			if(lInputValue==eKey_LastEnum) lInputValue=-1;
		}
		else if(sInputType=="mousebutton")
		{
			lInputValue = mpInput->GetMouse()->StringToButton(vInputParts[1]);
			if(lInputValue==eMouseButton_LastEnum) lInputValue=-1;
		}
#ifdef USE_GAMEPAD
		else if(cString::GetFirstStringPos(sInputType,"gamepad")!=-1)
		{

			if(vInputParts[0]=="GamepadButton")
			{
				lInputValue = iGamepad::StringToButton(vInputParts[1]);
				if(lInputValue==eGamepadButton_LastEnum) lInputValue=-1;
			}
			else
			{
				eGamepadHat hat = iGamepad::StringToHat(vInputParts[1]);
				eGamepadAxis axis = iGamepad::StringToAxis(vInputParts[1]);
								
				if(hat!=eGamepadHat_LastEnum)
				{
					lInputValue = iGamepad::StringToHatState(vInputParts[2]);
					if(lInputValue==eGamepadHat_LastEnum) lInputValue=-1;
				}
				else if(axis!=eGamepadAxis_LastEnum)
				{
					lInputValue = iGamepad::StringToAxisRange(vInputParts[2]);
					if(lInputValue==eGamepadAxisRange_LastEnum) lInputValue=-1;
				}
			}
		}
#else
		else
			vInputParts.clear();
#endif
		
		////////////////////////////////////////
		// If input is valid, create sub action
		if(vInputParts.empty()==false && lInputValue!=-1)
		{
			CreateSubAction(apAction, vInputParts, lInputValue);

			return true;
		}
	}

	return false;
}

//-----------------------------------------------------------------------

bool cLuxInputHandler::ShowMouseOnMouseInput()
{
#if defined(LUX_HAS_TOUCH_UI)
	// Raw touch events position and click GUI widgets directly, but only a real
	// mouse should make the software cursor visible.
#if defined(__ANDROID__)
	if(!mpTouchControls->UsesPhysicalMouse())
#else
	if(true)
#endif
	{
		cGuiSet* pSet = gpBase->mpEngine->GetGui()->GetFocusedSet();
		if(pSet)
		{
			pSet->SetMouseMovementEnabled(true);
			pSet->SetDrawMouse(false);
		}
		return false;
	}
#endif

	////////////////
	// Checks if there are have been any mouse input since last frame
	bool bMouseActive = false;

	for(int i = 0; i < eMouseButton_LastEnum; ++i)
	{
		bMouseActive = bMouseActive || mpInput->GetMouse()->ButtonIsDown(eMouseButton(i));
	}

	/////////////////
	// Get the relative mouse position, cant use GetRelPosition() when mouse cursor is hidden
	cVector2l vAbsPos = mpInput->GetMouse()->GetAbsPosition();

	bMouseActive = bMouseActive || (mvLastAbsMousePos - vAbsPos).SqrLength() > 0;

	mvLastAbsMousePos = vAbsPos;

	////////////////
	// Show the cursor
	if(bMouseActive)
	{
		if(mfMouseActiveAt != -1)
		{
		//	gpBase->SetDrawOnLiveCursor(true);
		}
		else
		{
			bMouseActive = false;
		}
		mfMouseActiveAt = gpBase->mpEngine->GetGameTime();
	}
#ifdef USE_GAMEPAD
	else if(IsGamepadPresent())
	{
		bool bDirPressed = mpInput->IsTriggerd(eLuxAction_UIArrowUp) || 
						   mpInput->IsTriggerd(eLuxAction_UIArrowDown) ||
						   mpInput->IsTriggerd(eLuxAction_UIArrowLeft) ||
						   mpInput->IsTriggerd(eLuxAction_UIArrowRight);

		if(bDirPressed || (mfMouseActiveAt + 5 < gpBase->mpEngine->GetGameTime() && mfMouseActiveAt > 0))
		{
			gpBase->mpInventory->GetSet()->SetDrawMouse(false);
			gpBase->mpInventory->GetSet()->SetMouseMovementEnabled(false);
			gpBase->mpInventory->GetSet()->SetDrawFocus(true);
			gpBase->mpMainMenu->GetSet()->SetMouseMovementEnabled(false);
			gpBase->mpMainMenu->GetSet()->SetDrawMouse(false);
			gpBase->mpJournal->GetSet()->SetMouseMovementEnabled(false);
			gpBase->mpJournal->GetSet()->SetDrawMouse(false);
			gpBase->mpPreMenu->GetSet()->SetMouseMovementEnabled(false);
			gpBase->mpPreMenu->GetSet()->SetDrawMouse(false);

			mvLastAbsMousePos = mpGraphics->GetLowLevel()->GetScreenSizeInt() / 2;
			mfMouseActiveAt = -1;
		}
	}
#endif

	return bMouseActive;
}

//-----------------------------------------------------------------------

#ifdef USE_GAMEPAD
void cLuxInputHandler::SetUpGamepad()
{
	mpPad = mpInput->GetGamepad(0);
	if(IsGamepadPresent())
	{
		mpPad->SetAxisDeadZoneRadiusValue(0.15f);
	}
#if defined(HPL2_VITA)
	if(mpVitaInput) mpVitaInput->SetGamepad(mpPad);
#endif
}
#endif

//-----------------------------------------------------------------------
