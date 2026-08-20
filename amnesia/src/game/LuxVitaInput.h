/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_VITA_INPUT_H
#define LUX_VITA_INPUT_H

#if defined(HPL2_VITA)

#include "LuxTypes.h"
#include "LuxTouchUiQueue.h"
#include "LuxVitaControlProfile.h"
#include "LuxVitaLeanMode.h"
#include "LuxVitaRearTouchLeanPolicy.h"
#include "LuxVitaUseRotatePolicy.h"
#include "input/MobileLeanInput.h"

namespace hpl
{
	class cInput;
	class iGamepad;
}

eLuxVitaModelClass LuxVitaDetectModelClass();

class cLuxVitaInput
{
public:
	enum eSyntheticAction
	{
		eSyntheticAction_Interact,
		eSyntheticAction_Rotate,
		eSyntheticAction_Attack,
		eSyntheticAction_Run,
		eSyntheticAction_Lean,
		eSyntheticAction_CrosshairToggle
	};

	cLuxVitaInput(hpl::iGamepad* apGamepad,
		eLuxVitaModelClass aModelClass);
	~cLuxVitaInput();

	void AddActionBindings(hpl::cInput* apInput);
	void SetGamepad(hpl::iGamepad* apGamepad);
	void ChangeState(eLuxInputState aState);
	void ArmNextInputPoll();
	void Reset();

	bool IsSyntheticActionDown(eSyntheticAction aAction);
	void ResolveInteractLatch(bool abContinuousInteractionAcquired,
		bool abCanRotateGrabbedObject);
	bool CancelInteractLatch();
	bool IsInteractLatched() const;
	bool IsRotating() const;
	void SetCanRotateGrabbedObject(bool abCanRotate);

	const std::vector<cLuxTouchUiEvent>& GetUiEvents();
	void ClearUiEvents();
	bool HasActiveUiFinger() const;
	bool KeepsUiPointerHeld() const;
	bool ConsumeJournalNotificationTap();
	bool HadPointerActivity();
	bool IsTV() const { return mModelClass == eLuxVitaModelClass_TV; }
	bool HasHandheldSensors() const
	{
		return LuxVitaModelHasTouchAndMotion(mModelClass);
	}
	eLuxVitaModelClass GetModelClass() const { return mModelClass; }
	void SetLeanMode(eLuxVitaLeanMode aMode);
	eLuxVitaLeanMode GetLeanMode() const { return mLeanMode; }
	float GetLean();
	bool HasMotionSensor() const { return mpAccelerometer != NULL; }
	bool IsMotionLeanCalibrated() const
	{
		return mMotionLeanFilter.IsCalibrated();
	}

private:
	void PollInputIfNeeded();
	void DiscoverTouchDevices();
	void ProcessFrontFingerDown(long long alFingerId, float afX, float afY);
	bool HitJournalNotification(float afX, float afY) const;
	bool OpenMotionSensor();
	void CloseMotionSensor();
	void ProcessMotionSample(float afX, float afY, float afZ,
		double afTimestampSeconds);
	void PollTVExt2Input();
	void ResetTransientState(bool abSuppressHeldRightShoulder);

	hpl::iGamepad* mpGamepad;
	eLuxVitaModelClass mModelClass;
	eLuxInputState mState;
	cLuxTouchUiQueue mUiQueue;
	cLuxVitaRearTouchLeanPolicy mRearLean;
	cLuxVitaUseRotatePolicy mUseRotate;
	cLuxVitaTVExt2InputPolicy mTVExt2Input;
	hpl::cMobileLeanFilter mMotionLeanFilter;
	void* mpAccelerometer;
	long long mlFrontTouchId;
	long long mlRearTouchId;
	int mlAccelerometerInstanceId;
	eLuxVitaLeanMode mLeanMode;
	float mfMotionLean;
	bool mbInputPollArmed;
	bool mbHadPointerActivity;
	bool mbJournalNotificationTap;
	bool mbLastRightShoulderDown;
	bool mbSuppressRightShoulderUntilRelease;
	bool mbCanRotateGrabbedObject;
	bool mbOwnSensorSubsystem;
	bool mbMotionLeanValid;
	bool mbMotionErrorLogged;
	bool mbMotionCalibrationLogged;
	bool mbTVExt2ReadSuccessLogged;
	bool mbTVExt2ReadFailureLogged;
	bool mbTVExt2TextInputLogged;
};

#endif // HPL2_VITA

#endif // LUX_VITA_INPUT_H
