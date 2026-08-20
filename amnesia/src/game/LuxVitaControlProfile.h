/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_VITA_CONTROL_PROFILE_H
#define LUX_VITA_CONTROL_PROFILE_H

#include <cstring>

enum
{
	kLuxVitaControlProfileVersion = 3
};

enum eLuxVitaModelClass
{
	eLuxVitaModelClass_Invalid = -1,
	eLuxVitaModelClass_Handheld = 0,
	eLuxVitaModelClass_TV = 1
};

inline eLuxVitaModelClass LuxVitaModelClassFromKernelResult(int alResult)
{
	// sceKernelIsPSVitaTV is authoritative only for the documented value 1.
	// Errors and every other value retain the safe handheld feature set.
	return alResult == 1 ? eLuxVitaModelClass_TV :
		eLuxVitaModelClass_Handheld;
}

inline eLuxVitaModelClass LuxVitaModelClassFromStoredInt(int alValue)
{
	if(alValue == eLuxVitaModelClass_Handheld)
		return eLuxVitaModelClass_Handheld;
	if(alValue == eLuxVitaModelClass_TV)
		return eLuxVitaModelClass_TV;
	return eLuxVitaModelClass_Invalid;
}

inline int LuxVitaModelClassToInt(eLuxVitaModelClass aModelClass)
{
	return static_cast<int>(aModelClass);
}

inline const char* LuxVitaModelClassName(eLuxVitaModelClass aModelClass)
{
	return aModelClass == eLuxVitaModelClass_TV ? "PS TV" : "handheld";
}

inline bool LuxVitaModelHasTouchAndMotion(
	eLuxVitaModelClass aModelClass)
{
	return aModelClass == eLuxVitaModelClass_Handheld;
}

inline bool LuxVitaModelUsesSyntheticUseRotate(
	eLuxVitaModelClass aModelClass)
{
	return aModelClass == eLuxVitaModelClass_Handheld;
}

inline bool LuxVitaShouldMigrateControlProfile(int alVersion,
	eLuxVitaModelClass aStoredModelClass,
	eLuxVitaModelClass aRuntimeModelClass)
{
	return alVersion < kLuxVitaControlProfileVersion ||
		aStoredModelClass != aRuntimeModelClass;
}

// Serialized user_keys.cfg values for every configurable action. Empty fields
// in the handheld profile are intentional: Journal uses front touch, leaning
// uses rear touch/motion, and Use/Rotate use the intrinsic Vita R state machine
// which must never be serialized as a remappable binding.
struct cLuxVitaProductionActionBinding
{
	const char* mpAction;
	const char* mpPrimary;
	const char* mpSecondary;
};

inline const cLuxVitaProductionActionBinding* LuxVitaProductionActionBindings(
	eLuxVitaModelClass aModelClass, int& alCount)
{
	static const cLuxVitaProductionActionBinding handheldBindings[] =
	{
		{"Inventory", "GamepadButton.Button Back", ""},
		{"Journal", "", ""},
		{"QuestLog", "GamepadButton.Button DpadRight", ""},
		{"RecentText", "GamepadButton.Button DpadLeft", ""},
		{"CrosshairToggle", "", ""},
		{"Forward", "GamepadAxis.Axis LeftY.Negative", ""},
		{"Backward", "GamepadAxis.Axis LeftY.Positive", ""},
		{"Right", "GamepadAxis.Axis LeftX.Positive", ""},
		{"Left", "GamepadAxis.Axis LeftX.Negative", ""},
		{"LeanRight", "", ""},
		{"LeanLeft", "", ""},
		{"Lean", "", ""},
		{"Attack", "GamepadButton.Button X", ""},
		{"Interact", "", ""},
		{"Rotate", "", ""},
		{"Lantern", "GamepadButton.Button Y", ""},
		{"Run", "GamepadButton.Button LeftShoulder", ""},
		{"Crouch", "GamepadButton.Button B", ""},
		{"Jump", "GamepadButton.Button A", ""}
	};
	static const cLuxVitaProductionActionBinding tvBindings[] =
	{
		{"Inventory", "GamepadButton.Button Back", ""},
		{"Journal", "GamepadButton.Button Y", ""},
		{"QuestLog", "GamepadButton.Button DpadRight", ""},
		{"RecentText", "GamepadButton.Button DpadLeft", ""},
		{"CrosshairToggle", "GamepadButton.Button LeftStick", ""},
		{"Forward", "GamepadAxis.Axis LeftY.Negative", ""},
		{"Backward", "GamepadAxis.Axis LeftY.Positive", ""},
		{"Right", "GamepadAxis.Axis LeftX.Positive", ""},
		{"Left", "GamepadAxis.Axis LeftX.Negative", ""},
		{"LeanRight", "", ""},
		{"LeanLeft", "", ""},
		{"Lean", "GamepadAxis.Axis RightTrigger.Positive", ""},
		{"Attack", "GamepadButton.Button LeftShoulder", ""},
		{"Interact", "GamepadButton.Button RightShoulder", ""},
		{"Rotate", "GamepadButton.Button RightStick", ""},
		{"Lantern", "GamepadButton.Button X", ""},
		{"Run", "GamepadAxis.Axis LeftTrigger.Positive", ""},
		{"Crouch", "GamepadButton.Button B", ""},
		{"Jump", "GamepadButton.Button A", ""}
	};
	if(aModelClass == eLuxVitaModelClass_TV)
	{
		alCount = static_cast<int>(sizeof(tvBindings) / sizeof(tvBindings[0]));
		return tvBindings;
	}
	alCount = static_cast<int>(sizeof(handheldBindings) /
		sizeof(handheldBindings[0]));
	return handheldBindings;
}

inline const cLuxVitaProductionActionBinding* LuxVitaFindProductionActionBinding(
	eLuxVitaModelClass aModelClass, const char* apAction)
{
	if(!apAction) return 0;
	int count = 0;
	const cLuxVitaProductionActionBinding* bindings =
		LuxVitaProductionActionBindings(aModelClass, count);
	for(int i = 0; i < count; ++i)
		if(std::strcmp(bindings[i].mpAction, apAction) == 0)
			return &bindings[i];
	return 0;
}

inline bool LuxVitaCanSerializeInputType(const char* apInputType)
{
	return apInputType && std::strcmp(apInputType, "Vita") != 0 &&
		std::strcmp(apInputType, "Touch") != 0;
}

// Directional debug chord policy. It intentionally has no input latency:
// Select alone remains an immediate Inventory shortcut, while only an
// already-held Up followed by a new Select press starts the debug chord.
class cLuxVitaDebugChordPolicy
{
public:
	cLuxVitaDebugChordPolicy() { Reset(); }

	void Reset()
	{
		mbPreviousUpDown = false;
		mbPreviousSelectDown = false;
		mbSelectCaptured = false;
		mbConsumeSelectThisFrame = false;
		mbSuppressUpThisFrame = false;
		mbDumpRequested = false;
	}

	void Update(bool abUpDown, bool abSelectDown)
	{
		const bool bSelectPressed =
			abSelectDown && !mbPreviousSelectDown;
		const bool bCapturedAtFrameStart = mbSelectCaptured;
		if(bSelectPressed && mbPreviousUpDown && abUpDown)
		{
			mbSelectCaptured = true;
			mbDumpRequested = true;
		}

		// Include the physical release frame so the captured Select-up edge is
		// drained rather than replayed as a delayed Select action next frame.
		mbConsumeSelectThisFrame =
			bCapturedAtFrameStart || mbSelectCaptured;
		mbSuppressUpThisFrame = mbSelectCaptured && abUpDown;

		if(!abSelectDown)
			mbSelectCaptured = false;
		mbPreviousUpDown = abUpDown;
		mbPreviousSelectDown = abSelectDown;
	}

	bool ConsumeDumpRequest()
	{
		const bool bRequested = mbDumpRequested;
		mbDumpRequested = false;
		return bRequested;
	}

	bool ConsumesSelectThisFrame() const
	{
		return mbConsumeSelectThisFrame;
	}

	bool SuppressesUpThisFrame() const
	{
		return mbSuppressUpThisFrame;
	}

	bool HasCapturedSelect() const { return mbSelectCaptured; }

private:
	bool mbPreviousUpDown;
	bool mbPreviousSelectDown;
	bool mbSelectCaptured;
	bool mbConsumeSelectThisFrame;
	bool mbSuppressUpThisFrame;
	bool mbDumpRequested;
};

// The Vita SDL backend exposes the face buttons using SDL's semantic names:
// Cross=A, Circle=B, Square=X and Triangle=Y. Keeping the platform policy in
// physical-button terms makes that translation explicit at the SDL boundary
// and keeps Vita-only choices out of the desktop controller defaults.
enum eLuxVitaButton
{
	eLuxVitaButton_Cross,
	eLuxVitaButton_Circle,
	eLuxVitaButton_Square,
	eLuxVitaButton_Triangle,
	eLuxVitaButton_LeftShoulder,
	eLuxVitaButton_RightShoulder,
	eLuxVitaButton_Start,
	eLuxVitaButton_Select,
	eLuxVitaButton_DpadUp,
	eLuxVitaButton_DpadDown,
	eLuxVitaButton_DpadLeft,
	eLuxVitaButton_DpadRight,

	// These can be reported by an external controller on PSTV, but are not
	// present on a handheld Vita and must never be required by its profile.
	eLuxVitaButton_LeftTrigger,
	eLuxVitaButton_RightTrigger,
	eLuxVitaButton_LeftStickClick,
	eLuxVitaButton_RightStickClick,
	eLuxVitaButton_LastEnum
};

// Native SceCtrl button bits used by the PS TV gameplay-only Ext2 fallback.
// Keep these values independent of VitaSDK headers so this policy stays host
// testable; LuxVitaInput.cpp verifies every value against SCE_CTRL_* at compile
// time in the Vita build.
enum eLuxVitaExt2ButtonMask
{
	eLuxVitaExt2ButtonMask_LeftStickClick = 0x00000002,
	eLuxVitaExt2ButtonMask_RightStickClick = 0x00000004,
	eLuxVitaExt2ButtonMask_LeftTrigger = 0x00000100,
	eLuxVitaExt2ButtonMask_RightTrigger = 0x00000200,
	eLuxVitaExt2ButtonMask_LeftShoulder = 0x00000400,
	eLuxVitaExt2ButtonMask_RightShoulder = 0x00000800,
	eLuxVitaExt2ButtonMask_All =
		eLuxVitaExt2ButtonMask_LeftStickClick |
		eLuxVitaExt2ButtonMask_RightStickClick |
		eLuxVitaExt2ButtonMask_LeftTrigger |
		eLuxVitaExt2ButtonMask_RightTrigger |
		eLuxVitaExt2ButtonMask_LeftShoulder |
		eLuxVitaExt2ButtonMask_RightShoulder
};

inline bool LuxVitaModelUsesExt2GameplayFallback(
	eLuxVitaModelClass aModelClass)
{
	return aModelClass == eLuxVitaModelClass_TV;
}

inline unsigned int LuxVitaGetExt2ButtonMask(eLuxVitaButton aButton)
{
	switch(aButton)
	{
	case eLuxVitaButton_LeftShoulder:
		return eLuxVitaExt2ButtonMask_LeftShoulder;
	case eLuxVitaButton_RightShoulder:
		return eLuxVitaExt2ButtonMask_RightShoulder;
	case eLuxVitaButton_LeftTrigger:
		return eLuxVitaExt2ButtonMask_LeftTrigger;
	case eLuxVitaButton_RightTrigger:
		return eLuxVitaExt2ButtonMask_RightTrigger;
	case eLuxVitaButton_LeftStickClick:
		return eLuxVitaExt2ButtonMask_LeftStickClick;
	case eLuxVitaButton_RightStickClick:
		return eLuxVitaExt2ButtonMask_RightStickClick;
	default:
		return 0;
	}
}

class cLuxVitaTVExt2InputPolicy
{
public:
	cLuxVitaTVExt2InputPolicy() : mlButtons(0) {}

	void Reset() { mlButtons = 0; }

	void UpdateFromRead(int alReadResult, unsigned int alButtons)
	{
		mlButtons = alReadResult > 0 ?
			(alButtons & eLuxVitaExt2ButtonMask_All) : 0;
	}

	bool IsDown(eLuxVitaButton aButton) const
	{
		const unsigned int mask = LuxVitaGetExt2ButtonMask(aButton);
		return mask != 0 && (mlButtons & mask) != 0;
	}

	unsigned int GetButtons() const { return mlButtons; }

private:
	unsigned int mlButtons;
};

enum eLuxVitaGameplayBinding
{
	eLuxVitaGameplayBinding_None,
	eLuxVitaGameplayBinding_Jump,
	eLuxVitaGameplayBinding_AttackOrThrow,
	eLuxVitaGameplayBinding_Inventory,
	eLuxVitaGameplayBinding_Lantern,
	eLuxVitaGameplayBinding_Run,
	eLuxVitaGameplayBinding_UseOrRotate,
	eLuxVitaGameplayBinding_Pause,
	eLuxVitaGameplayBinding_Crouch,
	eLuxVitaGameplayBinding_HeldObjectFarther,
	eLuxVitaGameplayBinding_HeldObjectCloser,
	eLuxVitaGameplayBinding_RecentText,
	eLuxVitaGameplayBinding_QuestLog,
	eLuxVitaGameplayBinding_Journal,
	eLuxVitaGameplayBinding_CrosshairToggle,
	eLuxVitaGameplayBinding_Interact,
	eLuxVitaGameplayBinding_Rotate,
	eLuxVitaGameplayBinding_LeanModifier
};

// SDL_GameController semantic button names used by VitaSDK's bundled mapping.
// This is deliberately independent of SDL headers so the policy remains host
// testable and cannot acquire an accidental VitaSDK dependency.
enum eLuxVitaSdlButton
{
	eLuxVitaSdlButton_Invalid,
	eLuxVitaSdlButton_A,
	eLuxVitaSdlButton_B,
	eLuxVitaSdlButton_X,
	eLuxVitaSdlButton_Y,
	eLuxVitaSdlButton_LeftShoulder,
	eLuxVitaSdlButton_RightShoulder,
	eLuxVitaSdlButton_Start,
	eLuxVitaSdlButton_Back,
	eLuxVitaSdlButton_DpadUp,
	eLuxVitaSdlButton_DpadDown,
	eLuxVitaSdlButton_DpadLeft,
	eLuxVitaSdlButton_DpadRight,
	eLuxVitaSdlButton_LeftStick,
	eLuxVitaSdlButton_RightStick
};

enum eLuxVitaUiBinding
{
	eLuxVitaUiBinding_None,
	eLuxVitaUiBinding_Accept,
	eLuxVitaUiBinding_Cancel,
	eLuxVitaUiBinding_PreviousPage,
	eLuxVitaUiBinding_NextPage,
	eLuxVitaUiBinding_Up,
	eLuxVitaUiBinding_Down,
	eLuxVitaUiBinding_Left,
	eLuxVitaUiBinding_Right
};

enum eLuxVitaStick
{
	eLuxVitaStick_Left,
	eLuxVitaStick_Right
};

enum eLuxVitaStickBinding
{
	eLuxVitaStickBinding_None,
	eLuxVitaStickBinding_Move,
	eLuxVitaStickBinding_Look,
	eLuxVitaStickBinding_RotateGrabbedObject
};

inline bool LuxVitaButtonExists(eLuxVitaModelClass aModelClass,
	eLuxVitaButton aButton)
{
	if(aModelClass == eLuxVitaModelClass_TV)
		return aButton >= eLuxVitaButton_Cross &&
			aButton < eLuxVitaButton_LastEnum;
	return aButton >= eLuxVitaButton_Cross &&
		aButton <= eLuxVitaButton_DpadRight;
}

inline eLuxVitaSdlButton LuxVitaGetSdlButton(eLuxVitaButton aButton)
{
	switch(aButton)
	{
	case eLuxVitaButton_Cross: return eLuxVitaSdlButton_A;
	case eLuxVitaButton_Circle: return eLuxVitaSdlButton_B;
	case eLuxVitaButton_Square: return eLuxVitaSdlButton_X;
	case eLuxVitaButton_Triangle: return eLuxVitaSdlButton_Y;
	case eLuxVitaButton_LeftShoulder:
		return eLuxVitaSdlButton_LeftShoulder;
	case eLuxVitaButton_RightShoulder:
		return eLuxVitaSdlButton_RightShoulder;
	case eLuxVitaButton_Start: return eLuxVitaSdlButton_Start;
	case eLuxVitaButton_Select: return eLuxVitaSdlButton_Back;
	case eLuxVitaButton_DpadUp: return eLuxVitaSdlButton_DpadUp;
	case eLuxVitaButton_DpadDown: return eLuxVitaSdlButton_DpadDown;
	case eLuxVitaButton_DpadLeft: return eLuxVitaSdlButton_DpadLeft;
	case eLuxVitaButton_DpadRight: return eLuxVitaSdlButton_DpadRight;
	case eLuxVitaButton_LeftStickClick: return eLuxVitaSdlButton_LeftStick;
	case eLuxVitaButton_RightStickClick: return eLuxVitaSdlButton_RightStick;
	default: return eLuxVitaSdlButton_Invalid;
	}
}

inline eLuxVitaGameplayBinding LuxVitaGetGameplayBinding(
	eLuxVitaModelClass aModelClass, eLuxVitaButton aButton)
{
	if(aModelClass == eLuxVitaModelClass_TV)
	{
		switch(aButton)
		{
		case eLuxVitaButton_Cross:
			return eLuxVitaGameplayBinding_Jump;
		case eLuxVitaButton_Circle:
			return eLuxVitaGameplayBinding_Crouch;
		case eLuxVitaButton_Square:
			return eLuxVitaGameplayBinding_Lantern;
		case eLuxVitaButton_Triangle:
			return eLuxVitaGameplayBinding_Journal;
		case eLuxVitaButton_LeftShoulder:
			return eLuxVitaGameplayBinding_AttackOrThrow;
		case eLuxVitaButton_RightShoulder:
			return eLuxVitaGameplayBinding_Interact;
		case eLuxVitaButton_LeftTrigger:
			return eLuxVitaGameplayBinding_Run;
		case eLuxVitaButton_RightTrigger:
			return eLuxVitaGameplayBinding_LeanModifier;
		case eLuxVitaButton_LeftStickClick:
			return eLuxVitaGameplayBinding_CrosshairToggle;
		case eLuxVitaButton_RightStickClick:
			return eLuxVitaGameplayBinding_Rotate;
		case eLuxVitaButton_Start:
			return eLuxVitaGameplayBinding_Pause;
		case eLuxVitaButton_Select:
			return eLuxVitaGameplayBinding_Inventory;
		case eLuxVitaButton_DpadUp:
			return eLuxVitaGameplayBinding_HeldObjectFarther;
		case eLuxVitaButton_DpadDown:
			return eLuxVitaGameplayBinding_HeldObjectCloser;
		case eLuxVitaButton_DpadLeft:
			return eLuxVitaGameplayBinding_RecentText;
		case eLuxVitaButton_DpadRight:
			return eLuxVitaGameplayBinding_QuestLog;
		default:
			return eLuxVitaGameplayBinding_None;
		}
	}
	switch(aButton)
	{
	case eLuxVitaButton_Cross:
		return eLuxVitaGameplayBinding_Jump;
	case eLuxVitaButton_Circle:
		return eLuxVitaGameplayBinding_Crouch;
	case eLuxVitaButton_Square:
		return eLuxVitaGameplayBinding_AttackOrThrow;
	case eLuxVitaButton_Triangle:
		return eLuxVitaGameplayBinding_Lantern;
	case eLuxVitaButton_LeftShoulder:
		return eLuxVitaGameplayBinding_Run;
	case eLuxVitaButton_RightShoulder:
		return eLuxVitaGameplayBinding_UseOrRotate;
	case eLuxVitaButton_Start:
		return eLuxVitaGameplayBinding_Pause;
	case eLuxVitaButton_Select:
		return eLuxVitaGameplayBinding_Inventory;
	case eLuxVitaButton_DpadUp:
		return eLuxVitaGameplayBinding_HeldObjectFarther;
	case eLuxVitaButton_DpadDown:
		return eLuxVitaGameplayBinding_HeldObjectCloser;
	case eLuxVitaButton_DpadLeft:
		return eLuxVitaGameplayBinding_RecentText;
	case eLuxVitaButton_DpadRight:
		return eLuxVitaGameplayBinding_QuestLog;
	default:
		return eLuxVitaGameplayBinding_None;
	}
}

inline eLuxVitaUiBinding LuxVitaGetUiBinding(eLuxVitaButton aButton)
{
	switch(aButton)
	{
	case eLuxVitaButton_Cross:
		return eLuxVitaUiBinding_Accept;
	case eLuxVitaButton_Circle:
	case eLuxVitaButton_Start:
		return eLuxVitaUiBinding_Cancel;
	case eLuxVitaButton_LeftShoulder:
		return eLuxVitaUiBinding_PreviousPage;
	case eLuxVitaButton_RightShoulder:
		return eLuxVitaUiBinding_NextPage;
	case eLuxVitaButton_DpadUp:
		return eLuxVitaUiBinding_Up;
	case eLuxVitaButton_DpadDown:
		return eLuxVitaUiBinding_Down;
	case eLuxVitaButton_DpadLeft:
		return eLuxVitaUiBinding_Left;
	case eLuxVitaButton_DpadRight:
		return eLuxVitaUiBinding_Right;
	default:
		// In particular, Square and Triangle must not inherit the desktop
		// UIDelete/UIClear shortcuts while serving as Attack/Lantern.
		return eLuxVitaUiBinding_None;
	}
}

inline eLuxVitaStickBinding LuxVitaGetStickBinding(eLuxVitaStick aStick,
	bool abUseHeldForGrabRotation)
{
	if(aStick == eLuxVitaStick_Left)
		return eLuxVitaStickBinding_Move;
	if(aStick == eLuxVitaStick_Right)
		return abUseHeldForGrabRotation ?
			eLuxVitaStickBinding_RotateGrabbedObject :
			eLuxVitaStickBinding_Look;
	return eLuxVitaStickBinding_None;
}

#endif // LUX_VITA_CONTROL_PROFILE_H
