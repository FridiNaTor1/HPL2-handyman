/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxVitaInput.h"

#if defined(HPL2_VITA)

#include "LuxBase.h"
#include "LuxMessageHandler.h"

#include "impl/LowLevelInputSDL.h"
#include "impl/SDLCompat.h"
#include "input/Action.h"
#include "input/Gamepad.h"
#include "input/Input.h"

#include <psp2/ctrl.h>
#include <psp2/kernel/sysmem.h>

namespace
{
	static_assert(static_cast<unsigned int>(
		eLuxVitaExt2ButtonMask_LeftStickClick) ==
		static_cast<unsigned int>(SCE_CTRL_L3),
		"PS TV Ext2 L3 mask must match VitaSDK");
	static_assert(static_cast<unsigned int>(
		eLuxVitaExt2ButtonMask_RightStickClick) ==
		static_cast<unsigned int>(SCE_CTRL_R3),
		"PS TV Ext2 R3 mask must match VitaSDK");
	static_assert(static_cast<unsigned int>(
		eLuxVitaExt2ButtonMask_LeftTrigger) ==
		static_cast<unsigned int>(SCE_CTRL_L2),
		"PS TV Ext2 L2 mask must match VitaSDK");
	static_assert(static_cast<unsigned int>(
		eLuxVitaExt2ButtonMask_RightTrigger) ==
		static_cast<unsigned int>(SCE_CTRL_R2),
		"PS TV Ext2 R2 mask must match VitaSDK");
	static_assert(static_cast<unsigned int>(
		eLuxVitaExt2ButtonMask_LeftShoulder) ==
		static_cast<unsigned int>(SCE_CTRL_L1),
		"PS TV Ext2 L1 mask must match VitaSDK");
	static_assert(static_cast<unsigned int>(
		eLuxVitaExt2ButtonMask_RightShoulder) ==
		static_cast<unsigned int>(SCE_CTRL_R1),
		"PS TV Ext2 R1 mask must match VitaSDK");

	eLuxVitaButton SyntheticActionToTVButton(
		cLuxVitaInput::eSyntheticAction aAction)
	{
		switch(aAction)
		{
		case cLuxVitaInput::eSyntheticAction_Attack:
			return eLuxVitaButton_LeftShoulder;
		case cLuxVitaInput::eSyntheticAction_Interact:
			return eLuxVitaButton_RightShoulder;
		case cLuxVitaInput::eSyntheticAction_Run:
			return eLuxVitaButton_LeftTrigger;
		case cLuxVitaInput::eSyntheticAction_Lean:
			return eLuxVitaButton_RightTrigger;
		case cLuxVitaInput::eSyntheticAction_CrosshairToggle:
			return eLuxVitaButton_LeftStickClick;
		case cLuxVitaInput::eSyntheticAction_Rotate:
			return eLuxVitaButton_RightStickClick;
		default:
			return eLuxVitaButton_LastEnum;
		}
	}

	class cLuxVitaSubAction : public iSubAction
	{
	public:
		cLuxVitaSubAction(cLuxVitaInput* apInput,
			cLuxVitaInput::eSyntheticAction aAction)
			: mpInput(apInput), mAction(aAction)
		{
		}

		bool IsTriggerd()
		{
			return mpInput && mpInput->IsSyntheticActionDown(mAction);
		}
		float GetValue() { return IsTriggerd() ? 1.0f : 0.0f; }
		tString GetInputName()
		{
			if(!mpInput || !mpInput->IsTV()) return "R";
			switch(mAction)
			{
			case cLuxVitaInput::eSyntheticAction_Attack: return "PS TV L1";
			case cLuxVitaInput::eSyntheticAction_Interact: return "PS TV R1";
			case cLuxVitaInput::eSyntheticAction_Run: return "PS TV L2";
			case cLuxVitaInput::eSyntheticAction_Lean: return "PS TV R2";
			case cLuxVitaInput::eSyntheticAction_CrosshairToggle:
				return "PS TV L3";
			case cLuxVitaInput::eSyntheticAction_Rotate: return "PS TV R3";
			default: return "PS TV controller";
			}
		}
		tString GetInputType() { return "Vita"; }

	private:
		cLuxVitaInput* mpInput;
		cLuxVitaInput::eSyntheticAction mAction;
	};

	bool HasVitaBinding(cAction* apAction)
	{
		if(!apAction) return false;
		for(int i = 0; i < apAction->GetSubActionNum(); ++i)
			if(apAction->GetSubAction(i)->GetInputType() == "Vita")
				return true;
		return false;
	}

	void AddVitaBinding(cInput* apInput, eLuxAction aAction,
		cLuxVitaInput* apVitaInput,
		cLuxVitaInput::eSyntheticAction aSyntheticAction)
	{
		cAction* pAction = apInput ? apInput->GetAction(aAction) : NULL;
		if(pAction && !HasVitaBinding(pAction))
			pAction->AddSubAction(hplNew(cLuxVitaSubAction,
				(apVitaInput, aSyntheticAction)));
	}

	bool HasLifecycleResetEvent(cLowLevelInputSDL* apLowLevelInput)
	{
		if(!apLowLevelInput) return false;
		for(std::list<SDL_Event>::const_iterator it =
			apLowLevelInput->mlstEvents.begin();
			it != apLowLevelInput->mlstEvents.end(); ++it)
		{
			if(it->type == SDL_APP_WILLENTERBACKGROUND ||
				it->type == SDL_APP_DIDENTERBACKGROUND ||
				(it->type == SDL_WINDOWEVENT &&
					it->window.event == SDL_WINDOWEVENT_FOCUS_LOST))
				return true;
		}
		return false;
	}
}

eLuxVitaModelClass LuxVitaDetectModelClass()
{
	return LuxVitaModelClassFromKernelResult(sceKernelIsPSVitaTV());
}

cLuxVitaInput::cLuxVitaInput(hpl::iGamepad* apGamepad,
	eLuxVitaModelClass aModelClass)
	: mpGamepad(apGamepad), mModelClass(aModelClass),
	  mState(eLuxInputState_Null),
	  mRearLean(2), mUseRotate(), mTVExt2Input(), mMotionLeanFilter(),
	  mpAccelerometer(NULL), mlFrontTouchId(1), mlRearTouchId(2),
	  mlAccelerometerInstanceId(-1),
	  mLeanMode(eLuxVitaLeanMode_RearTouch), mfMotionLean(0.0f),
	  mbInputPollArmed(true), mbHadPointerActivity(false),
	  mbJournalNotificationTap(false), mbLastRightShoulderDown(false),
	  mbSuppressRightShoulderUntilRelease(false),
	  mbCanRotateGrabbedObject(false), mbOwnSensorSubsystem(false),
	  mbMotionLeanValid(false), mbMotionErrorLogged(false),
	  mbMotionCalibrationLogged(false),
	  mbTVExt2ReadSuccessLogged(false), mbTVExt2ReadFailureLogged(false),
	  mbTVExt2TextInputLogged(false)
{
	if(IsTV())
	{
		Log("Vita input model: PS TV (sceKernelIsPSVitaTV=1); enabling "
			"the full external-controller profile and disabling touch/motion.\n");
		Log("PS TV Ext2 fallback: port 1 is polled only during gameplay with "
			"text input inactive; SDL remains responsible for sticks and UI.\n");
	}
	else
	{
		// The platform bootstrap also sets this before video initialization.
		// Keep the runtime hint explicit so a custom launcher cannot make rear
		// touches leak into SDL's synthetic mouse path.
		SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
		SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
		DiscoverTouchDevices();
		Log("Vita input model: handheld; touch, rear-touch lean, and optional "
			"motion lean are enabled.\n");
	}
}

cLuxVitaInput::~cLuxVitaInput()
{
	CloseMotionSensor();
}

void cLuxVitaInput::AddActionBindings(hpl::cInput* apInput)
{
	if(!apInput) return;
	if(IsTV())
	{
		// These fixed, non-serialized bindings supplement the remappable SDL
		// profile. Ext2 preserves distinct L1/R1, L2/R2, and L3/R3 states that
		// Positive2 cannot expose, without replacing SDL sticks, face buttons, or
		// the menu input path.
		AddVitaBinding(apInput, eLuxAction_Attack, this,
			eSyntheticAction_Attack);
		AddVitaBinding(apInput, eLuxAction_Interact, this,
			eSyntheticAction_Interact);
		AddVitaBinding(apInput, eLuxAction_Run, this,
			eSyntheticAction_Run);
		AddVitaBinding(apInput, eLuxAction_Lean, this,
			eSyntheticAction_Lean);
		AddVitaBinding(apInput, eLuxAction_CrosshairToggle, this,
			eSyntheticAction_CrosshairToggle);
		AddVitaBinding(apInput, eLuxAction_Rotate, this,
			eSyntheticAction_Rotate);
		return;
	}
	if(!LuxVitaModelUsesSyntheticUseRotate(mModelClass)) return;
	AddVitaBinding(apInput, eLuxAction_Interact, this,
		eSyntheticAction_Interact);
	AddVitaBinding(apInput, eLuxAction_Rotate, this,
		eSyntheticAction_Rotate);
}

void cLuxVitaInput::SetGamepad(hpl::iGamepad* apGamepad)
{
	if(mpGamepad == apGamepad) return;
	mpGamepad = apGamepad;
	ResetTransientState(true);
}

void cLuxVitaInput::ChangeState(eLuxInputState aState)
{
	if(mState == aState) return;
	ResetTransientState(true);
	mState = aState;
	// ChangeState is followed by ResetActionsToCurrentState. Do not replay the
	// current SDL event batch while actions are being reset.
	mbInputPollArmed = false;
}

void cLuxVitaInput::ArmNextInputPoll()
{
	mbInputPollArmed = true;
}

void cLuxVitaInput::Reset()
{
	ResetTransientState(true);
}

bool cLuxVitaInput::IsSyntheticActionDown(eSyntheticAction aAction)
{
	PollInputIfNeeded();
	if(mState != eLuxInputState_Game) return false;
	if(IsTV())
		return mTVExt2Input.IsDown(SyntheticActionToTVButton(aAction));
	return aAction == eSyntheticAction_Interact ?
		mUseRotate.IsInteractActive() :
		aAction == eSyntheticAction_Rotate && mUseRotate.IsRotating();
}

void cLuxVitaInput::ResolveInteractLatch(bool abContinuousInteractionAcquired,
	bool abCanRotateGrabbedObject)
{
	if(IsTV()) return;
	mbCanRotateGrabbedObject = abContinuousInteractionAcquired &&
		abCanRotateGrabbedObject;
	mUseRotate.ResolveAcquire(abContinuousInteractionAcquired);
	mUseRotate.SetRotateEligibility(mbCanRotateGrabbedObject);
}

bool cLuxVitaInput::CancelInteractLatch()
{
	mbCanRotateGrabbedObject = false;
	if(IsTV())
	{
		mUseRotate.Reset();
		return false;
	}
	return mUseRotate.Cancel();
}

bool cLuxVitaInput::IsInteractLatched() const
{
	return !IsTV() && mUseRotate.IsInteractLatched();
}

bool cLuxVitaInput::IsRotating() const
{
	return !IsTV() && mUseRotate.IsRotating();
}

void cLuxVitaInput::SetCanRotateGrabbedObject(bool abCanRotate)
{
	if(IsTV()) return;
	mbCanRotateGrabbedObject = abCanRotate;
	mUseRotate.SetRotateEligibility(abCanRotate);
}

const std::vector<cLuxTouchUiEvent>& cLuxVitaInput::GetUiEvents()
{
	PollInputIfNeeded();
	return mUiQueue.GetEvents();
}

void cLuxVitaInput::ClearUiEvents()
{
	mUiQueue.ClearEvents();
}

bool cLuxVitaInput::HasActiveUiFinger() const
{
	return mUiQueue.HasActiveFinger();
}

bool cLuxVitaInput::KeepsUiPointerHeld() const
{
	return mUiQueue.HasActiveFinger() || mUiQueue.HasPendingRelease();
}

bool cLuxVitaInput::ConsumeJournalNotificationTap()
{
	PollInputIfNeeded();
	const bool bTapped = mbJournalNotificationTap;
	mbJournalNotificationTap = false;
	return bTapped;
}

bool cLuxVitaInput::HadPointerActivity()
{
	PollInputIfNeeded();
	return mbHadPointerActivity;
}

void cLuxVitaInput::SetLeanMode(eLuxVitaLeanMode aMode)
{
	if(IsTV())
	{
		CloseMotionSensor();
		mLeanMode = eLuxVitaLeanMode_RearTouch;
		mRearLean.Reset();
		mfMotionLean = 0.0f;
		mbMotionLeanValid = false;
		return;
	}
	const eLuxVitaLeanMode mode = LuxVitaLeanModeFromInt(
		LuxVitaLeanModeToInt(aMode));
	if(mLeanMode == mode)
	{
		if(mode == eLuxVitaLeanMode_Motion && !mpAccelerometer)
			OpenMotionSensor();
		return;
	}

	if(mLeanMode == eLuxVitaLeanMode_Motion)
		CloseMotionSensor();
	mLeanMode = mode;
	mRearLean.Reset();
	mMotionLeanFilter.Reset();
	mfMotionLean = 0.0f;
	mbMotionLeanValid = false;
	mbMotionCalibrationLogged = false;
	if(mLeanMode == eLuxVitaLeanMode_Motion)
		OpenMotionSensor();
}

float cLuxVitaInput::GetLean()
{
	if(IsTV()) return 0.0f;
	PollInputIfNeeded();
	if(mLeanMode == eLuxVitaLeanMode_RearTouch)
		return mRearLean.GetLean();
	return mbMotionLeanValid ? mfMotionLean : 0.0f;
}

void cLuxVitaInput::PollInputIfNeeded()
{
	if(!mbInputPollArmed) return;
	mbInputPollArmed = false;
	mbHadPointerActivity = false;
	mbJournalNotificationTap = false;
	mUiQueue.BeginPoll();
	cLowLevelInputSDL* pLowLevelInput = dynamic_cast<cLowLevelInputSDL*>(
		gpBase->mpEngine->GetInput()->GetLowLevel());
	if(HasLifecycleResetEvent(pLowLevelInput))
	{
		ResetTransientState(true);
		return;
	}
	if(IsTV())
	{
		// Vita TV has no physical touch surfaces or motion sensor. Some SDL
		// configurations can still expose phantom devices/events, so gate the
		// entire handheld input path rather than relying on device enumeration.
		mRearLean.Reset();
		mUseRotate.Reset();
		mfMotionLean = 0.0f;
		mbMotionLeanValid = false;
		PollTVExt2Input();
		return;
	}
	if(pLowLevelInput)
	{
		for(std::list<SDL_Event>::const_iterator it =
			pLowLevelInput->mlstEvents.begin();
			it != pLowLevelInput->mlstEvents.end(); ++it)
		{
			const SDL_Event& event = *it;
			switch(event.type)
			{
			case SDL_FINGERDOWN:
				if(mLeanMode == eLuxVitaLeanMode_RearTouch &&
					(long long)event.tfinger.touchId == mlRearTouchId)
					mRearLean.FingerDown(mlRearTouchId,
						(long long)event.tfinger.fingerId, event.tfinger.x);
				else if((long long)event.tfinger.touchId == mlFrontTouchId)
				{
					mbHadPointerActivity = true;
					ProcessFrontFingerDown((long long)event.tfinger.fingerId,
						event.tfinger.x, event.tfinger.y);
				}
				break;

			case SDL_FINGERMOTION:
				if(mLeanMode == eLuxVitaLeanMode_RearTouch &&
					(long long)event.tfinger.touchId == mlRearTouchId)
					mRearLean.FingerMotion(mlRearTouchId,
						(long long)event.tfinger.fingerId, event.tfinger.x);
				else if((long long)event.tfinger.touchId == mlFrontTouchId)
				{
					mbHadPointerActivity = true;
					if(mState != eLuxInputState_Game)
						mUiQueue.FingerMotion(
							(long long)event.tfinger.fingerId,
							event.tfinger.x, event.tfinger.y);
				}
				break;

			case SDL_FINGERUP:
				if(mLeanMode == eLuxVitaLeanMode_RearTouch &&
					(long long)event.tfinger.touchId == mlRearTouchId)
					mRearLean.FingerUp(mlRearTouchId,
						(long long)event.tfinger.fingerId);
				else if((long long)event.tfinger.touchId == mlFrontTouchId)
				{
					mbHadPointerActivity = true;
					if(mState != eLuxInputState_Game)
						mUiQueue.FingerUp((long long)event.tfinger.fingerId,
							event.tfinger.x, event.tfinger.y);
				}
				break;

			case SDL_SENSORUPDATE:
				if(mLeanMode == eLuxVitaLeanMode_Motion &&
					event.sensor.which == mlAccelerometerInstanceId)
				{
					const double fTimestampSeconds =
						event.sensor.timestamp_us != 0 ?
						static_cast<double>(event.sensor.timestamp_us) /
							1000000.0 :
						static_cast<double>(event.sensor.timestamp) / 1000.0;
					ProcessMotionSample(event.sensor.data[0],
						event.sensor.data[1], event.sensor.data[2],
						fTimestampSeconds);
				}
				break;

			}
		}
	}

	const bool bRightShoulderDown = mpGamepad &&
		mpGamepad->ButtonIsDown(eGamepadButton_RightShoulder);
	if(mbSuppressRightShoulderUntilRelease)
	{
		if(!bRightShoulderDown)
			mbSuppressRightShoulderUntilRelease = false;
		mbLastRightShoulderDown = bRightShoulderDown;
		return;
	}

	if(mState != eLuxInputState_Game)
	{
		mUseRotate.Reset();
		mbLastRightShoulderDown = bRightShoulderDown;
		return;
	}

	if(bRightShoulderDown && !mbLastRightShoulderDown)
		mUseRotate.ButtonDown();
	else if(!bRightShoulderDown && mbLastRightShoulderDown)
		mUseRotate.ButtonUp();
	mbLastRightShoulderDown = bRightShoulderDown;

	const float fStep = gpBase && gpBase->mpEngine ?
		gpBase->mpEngine->GetStepSize() : (1.0f / 60.0f);
	mUseRotate.Update(fStep, mbCanRotateGrabbedObject);
}

void cLuxVitaInput::PollTVExt2Input()
{
	if(!IsTV() || mState != eLuxInputState_Game)
	{
		mTVExt2Input.Reset();
		return;
	}
	if(SDL_IsTextInputActive())
	{
		mTVExt2Input.Reset();
		if(!mbTVExt2TextInputLogged)
		{
			Log("PS TV Ext2 fallback suspended while SDL text input is active; "
				"SDL controller input remains enabled.\n");
			mbTVExt2TextInputLogged = true;
		}
		return;
	}

	SceCtrlData pad = {};
	const int lReadResult = sceCtrlPeekBufferPositiveExt2(1, &pad, 1);
	mTVExt2Input.UpdateFromRead(lReadResult, pad.buttons);
	if(lReadResult > 0)
	{
		if(!mbTVExt2ReadSuccessLogged)
		{
			Log("PS TV Ext2 fallback active on controller port 1 "
				"(L1/R1/L2/R2/L3/R3).\n");
			mbTVExt2ReadSuccessLogged = true;
		}
	}
	else if(!mbTVExt2ReadFailureLogged)
	{
		Log("PS TV Ext2 fallback could not read controller port 1 "
			"(result=%d); native state was cleared and SDL remains active.\n",
			lReadResult);
		mbTVExt2ReadFailureLogged = true;
	}
}

bool cLuxVitaInput::OpenMotionSensor()
{
	if(IsTV()) return false;
	if(mpAccelerometer) return true;

	const bool bSensorSubsystemWasActive =
		(SDL_WasInit(SDL_INIT_SENSOR) & SDL_INIT_SENSOR) != 0;
	if(!bSensorSubsystemWasActive)
	{
		if(SDL_InitSubSystem(SDL_INIT_SENSOR) != 0)
		{
			if(!mbMotionErrorLogged)
			{
				Warning("Vita motion lean unavailable: could not initialize "
					"SDL sensors (%s).\n", SDL_GetError());
				mbMotionErrorLogged = true;
			}
			return false;
		}
		mbOwnSensorSubsystem = true;
	}

	SDL_Sensor* pAccelerometer = NULL;
	for(int i = 0; i < SDL_NumSensors(); ++i)
	{
		if(SDL_SensorGetDeviceType(i) != SDL_SENSOR_ACCEL) continue;
		pAccelerometer = SDL_SensorOpen(i);
		if(pAccelerometer) break;
	}

	if(!pAccelerometer)
	{
		if(!mbMotionErrorLogged)
		{
			Warning("Vita motion lean unavailable: no SDL accelerometer "
				"could be opened (%s).\n", SDL_GetError());
			mbMotionErrorLogged = true;
		}
		if(mbOwnSensorSubsystem)
		{
			SDL_QuitSubSystem(SDL_INIT_SENSOR);
			mbOwnSensorSubsystem = false;
		}
		return false;
	}

	const SDL_SensorID instanceId = SDL_SensorGetInstanceID(pAccelerometer);
	if(instanceId < 0)
	{
		SDL_SensorClose(pAccelerometer);
		if(mbOwnSensorSubsystem)
		{
			SDL_QuitSubSystem(SDL_INIT_SENSOR);
			mbOwnSensorSubsystem = false;
		}
		if(!mbMotionErrorLogged)
		{
			Warning("Vita motion lean unavailable: SDL accelerometer has "
				"no valid instance ID (%s).\n", SDL_GetError());
			mbMotionErrorLogged = true;
		}
		return false;
	}

	mpAccelerometer = pAccelerometer;
	mlAccelerometerInstanceId = static_cast<int>(instanceId);
	mMotionLeanFilter.Reset();
	mfMotionLean = 0.0f;
	mbMotionLeanValid = false;
	mbMotionErrorLogged = false;
	mbMotionCalibrationLogged = false;
	SDL_EventState(SDL_SENSORUPDATE, SDL_ENABLE);
	Log("Vita motion lean: accelerometer '%s' opened; calibrating neutral.\n",
		SDL_SensorGetName(pAccelerometer) ?
		SDL_SensorGetName(pAccelerometer) : "unknown");
	return true;
}

void cLuxVitaInput::CloseMotionSensor()
{
	if(mpAccelerometer)
	{
		SDL_SensorClose(static_cast<SDL_Sensor*>(mpAccelerometer));
		mpAccelerometer = NULL;
	}
	mlAccelerometerInstanceId = -1;
	if(mbOwnSensorSubsystem)
	{
		SDL_QuitSubSystem(SDL_INIT_SENSOR);
		mbOwnSensorSubsystem = false;
	}
	mMotionLeanFilter.Reset();
	mfMotionLean = 0.0f;
	mbMotionLeanValid = false;
	mbMotionCalibrationLogged = false;
}

void cLuxVitaInput::ProcessMotionSample(float afX, float afY, float afZ,
	double afTimestampSeconds)
{
	const bool bWasCalibrated = mMotionLeanFilter.IsCalibrated();
	float fLean = 0.0f;
	mbMotionLeanValid = mMotionLeanFilter.Update(afX, afY, afZ,
		afTimestampSeconds, true, fLean);
	if(mbMotionLeanValid)
		mfMotionLean = fLean;
	else
		mfMotionLean = 0.0f;

	if(!bWasCalibrated && mMotionLeanFilter.IsCalibrated() &&
		!mbMotionCalibrationLogged)
	{
		Log("Vita motion lean: neutral calibrated (4 degree dead zone, "
			"18 degree full lean).\n");
		mbMotionCalibrationLogged = true;
	}
}

void cLuxVitaInput::DiscoverTouchDevices()
{
	const int lDeviceCount = SDL_GetNumTouchDevices();
	for(int i = 0; i < lDeviceCount; ++i)
	{
		const SDL_TouchID touchId = SDL_GetTouchDevice(i);
		const SDL_TouchDeviceType type = SDL_GetTouchDeviceType(touchId);
		if(type == SDL_TOUCH_DEVICE_DIRECT)
			mlFrontTouchId = (long long)touchId;
		else if(type == SDL_TOUCH_DEVICE_INDIRECT_ABSOLUTE)
			mlRearTouchId = (long long)touchId;
	}
	mRearLean.SetRearTouchId(mlRearTouchId);
	Log("Vita touch devices: front=%lld rear=%lld\n",
		mlFrontTouchId, mlRearTouchId);
}

void cLuxVitaInput::ProcessFrontFingerDown(long long alFingerId,
	float afX, float afY)
{
	if(mState == eLuxInputState_Game)
	{
		if(HitJournalNotification(afX, afY))
			mbJournalNotificationTap = true;
		return;
	}
	mUiQueue.FingerDown(alFingerId, afX, afY);
}

bool cLuxVitaInput::HitJournalNotification(float afX, float afY) const
{
	if(!gpBase || !gpBase->mpMessageHandler) return false;
	const cVector2f vHudPos = cVector2f(gpBase->mvHudVirtualStartPos.x,
		gpBase->mvHudVirtualStartPos.y) +
		cVector2f(afX, afY) * gpBase->mvHudVirtualSize;
	return gpBase->mpMessageHandler->PointOverJournalNotification(vHudPos);
}

void cLuxVitaInput::ResetTransientState(bool abSuppressHeldRightShoulder)
{
	mUiQueue.Reset();
	mRearLean.Reset();
	mUseRotate.Reset();
	mTVExt2Input.Reset();
	mMotionLeanFilter.Reset();
	mfMotionLean = 0.0f;
	mbMotionLeanValid = false;
	mbMotionCalibrationLogged = false;
	mbHadPointerActivity = false;
	mbJournalNotificationTap = false;
	mbCanRotateGrabbedObject = false;
	mbLastRightShoulderDown = mpGamepad &&
		mpGamepad->ButtonIsDown(eGamepadButton_RightShoulder);
	mbSuppressRightShoulderUntilRelease =
		abSuppressHeldRightShoulder && mbLastRightShoulderDown;
}

#endif // HPL2_VITA
