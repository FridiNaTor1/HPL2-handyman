/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_VITA_USE_ROTATE_POLICY_H
#define LUX_VITA_USE_ROTATE_POLICY_H

// Player interaction states that can keep the Vita's toggle-to-hold Use
// active. Rotation is deliberately a narrower capability than continuous Use:
// Push, doors, levers, wheels and slides all need a matching Use-up edge, but
// only a grabbed object may consume the right stick as Rotate.
enum eLuxVitaInteractionClass
{
	eLuxVitaInteractionClass_None,
	eLuxVitaInteractionClass_Grab,
	eLuxVitaInteractionClass_Push,
	eLuxVitaInteractionClass_SwingDoor,
	eLuxVitaInteractionClass_Lever,
	eLuxVitaInteractionClass_Wheel,
	eLuxVitaInteractionClass_Slide,
	eLuxVitaInteractionClass_LastEnum
};

inline bool LuxVitaInteractionIsContinuous(eLuxVitaInteractionClass aClass)
{
	switch(aClass)
	{
	case eLuxVitaInteractionClass_Grab:
	case eLuxVitaInteractionClass_Push:
	case eLuxVitaInteractionClass_SwingDoor:
	case eLuxVitaInteractionClass_Lever:
	case eLuxVitaInteractionClass_Wheel:
	case eLuxVitaInteractionClass_Slide:
		return true;
	default:
		return false;
	}
}

inline bool LuxVitaInteractionCanRotate(eLuxVitaInteractionClass aClass)
{
	return aClass == eLuxVitaInteractionClass_Grab;
}

// Resolves the Vita's single R button into toggle-to-hold Use and hold-to-
// rotate. The second tap cannot release immediately on button-down because it
// may become a rotate hold; release is committed on button-up instead.
class cLuxVitaUseRotatePolicy
{
public:
	explicit cLuxVitaUseRotatePolicy(float afRotateHoldSeconds = 0.23f)
		: mfRotateHoldSeconds(afRotateHoldSeconds > 0.0f ?
			afRotateHoldSeconds : 0.23f)
	{
		Reset();
	}

	void ButtonDown()
	{
		if(mbButtonDown) return;

		mbButtonDown = true;
		mfButtonHeldSeconds = 0.0f;
		mbRotating = false;
		if(mbInteractLatched)
		{
			mbReleaseCandidate = true;
		}
		else
		{
			mbAcquirePending = true;
			mbReleaseCandidate = false;
			mbInteractActive = true;
		}
	}

	void ResolveAcquire(bool abHoldAcquired)
	{
		if(!mbAcquirePending) return;

		mbAcquirePending = false;
		mbInteractLatched = abHoldAcquired;
		mbInteractActive = abHoldAcquired;
	}

	void Update(float afDeltaSeconds, bool abCanRotateGrabbedObject)
	{
		if(!mbButtonDown || !mbInteractLatched)
		{
			mbRotating = false;
			return;
		}

		if(afDeltaSeconds > 0.0f)
			mfButtonHeldSeconds += afDeltaSeconds;
		if(abCanRotateGrabbedObject &&
			mfButtonHeldSeconds >= mfRotateHoldSeconds)
		{
			mbRotating = true;
			mbReleaseCandidate = false;
		}
		else if(!abCanRotateGrabbedObject)
		{
			mbRotating = false;
		}
	}

	// Eligibility can change after the synthetic action was polled in this
	// frame. Clear Rotate synchronously so a Grab -> other-interaction state
	// transition cannot leak one stale rotation frame.
	void SetRotateEligibility(bool abCanRotateGrabbedObject)
	{
		if(!abCanRotateGrabbedObject)
			mbRotating = false;
	}

	void ButtonUp()
	{
		if(!mbButtonDown) return;

		mbButtonDown = false;
		mbRotating = false;
		mfButtonHeldSeconds = 0.0f;

		if(mbReleaseCandidate)
		{
			mbInteractLatched = false;
			mbInteractActive = false;
		}
		else if(!mbInteractLatched && !mbAcquirePending)
		{
			mbInteractActive = false;
		}

		mbReleaseCandidate = false;
	}

	// Returns whether cancellation released a live interaction. This lets the
	// integration emit the matching Interact-up edge exactly once.
	bool Cancel()
	{
		const bool bReleasedInteraction = mbInteractActive;
		Reset();
		return bReleasedInteraction;
	}

	void Reset()
	{
		mbButtonDown = false;
		mbAcquirePending = false;
		mbReleaseCandidate = false;
		mbInteractLatched = false;
		mbInteractActive = false;
		mbRotating = false;
		mfButtonHeldSeconds = 0.0f;
	}

	bool IsButtonDown() const { return mbButtonDown; }
	bool IsAcquirePending() const { return mbAcquirePending; }
	bool IsInteractLatched() const { return mbInteractLatched; }
	bool IsInteractActive() const { return mbInteractActive; }
	bool IsReleaseCandidate() const { return mbReleaseCandidate; }
	bool IsRotating() const { return mbRotating; }
	float GetButtonHeldSeconds() const { return mfButtonHeldSeconds; }
	float GetRotateHoldSeconds() const { return mfRotateHoldSeconds; }

private:
	float mfRotateHoldSeconds;
	float mfButtonHeldSeconds;
	bool mbButtonDown;
	bool mbAcquirePending;
	bool mbReleaseCandidate;
	bool mbInteractLatched;
	bool mbInteractActive;
	bool mbRotating;
};

#endif // LUX_VITA_USE_ROTATE_POLICY_H
