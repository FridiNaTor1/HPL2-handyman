/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_TOUCH_GAMEPLAY_POLICY_H
#define LUX_TOUCH_GAMEPLAY_POLICY_H

enum eLuxTouchHudControl
{
	eLuxTouchHudControl_Interact,
	eLuxTouchHudControl_Attack,
	eLuxTouchHudControl_Rotate,
	eLuxTouchHudControl_Jump,
	eLuxTouchHudControl_Crouch,
	eLuxTouchHudControl_Lantern,
	eLuxTouchHudControl_Inventory,
	eLuxTouchHudControl_Exit,
	eLuxTouchHudControl_Move
};

struct cLuxTouchHudLayout
{
	cLuxTouchHudLayout(float afX, float afY, float afVisualRadius,
		float afHitRadius)
		: mfX(afX), mfY(afY), mfVisualRadius(afVisualRadius),
		  mfHitRadius(afHitRadius)
	{
	}

	float mfX;
	float mfY;
	float mfVisualRadius;
	float mfHitRadius;
};

inline cLuxTouchHudLayout LuxTouchGetHudLayout(eLuxTouchHudControl aControl)
{
	switch(aControl)
	{
	case eLuxTouchHudControl_Interact:
		return cLuxTouchHudLayout(0.885f, 0.640f, 0.060f, 0.072f);
	case eLuxTouchHudControl_Attack:
		return cLuxTouchHudLayout(0.945f, 0.465f, 0.054f, 0.072f);
	case eLuxTouchHudControl_Rotate:
		return cLuxTouchHudLayout(0.790f, 0.565f, 0.052f, 0.072f);
	case eLuxTouchHudControl_Jump:
		return cLuxTouchHudLayout(0.920f, 0.825f, 0.052f, 0.072f);
	case eLuxTouchHudControl_Crouch:
		return cLuxTouchHudLayout(0.800f, 0.825f, 0.052f, 0.072f);
	case eLuxTouchHudControl_Lantern:
		return cLuxTouchHudLayout(0.945f, 0.250f, 0.048f, 0.072f);
	case eLuxTouchHudControl_Inventory:
		return cLuxTouchHudLayout(0.055f, 0.075f, 0.043f, 0.055f);
	case eLuxTouchHudControl_Exit:
		return cLuxTouchHudLayout(0.945f, 0.075f, 0.043f, 0.055f);
	case eLuxTouchHudControl_Move:
	default:
		return cLuxTouchHudLayout(0.145f, 0.790f, 0.070f, 0.140f);
	}
}

inline float LuxTouchRunEnterForwardPull()
{
	// Movement is normalized over the larger acquisition radius, while the
	// player sees the smaller ring. Reaching the visible ring must therefore be
	// enough to start running; requiring more made Run feel absent even though
	// the hidden input range continued beyond the artwork.
	const cLuxTouchHudLayout move =
		LuxTouchGetHudLayout(eLuxTouchHudControl_Move);
	return move.mfHitRadius > 0.0f
		? move.mfVisualRadius / move.mfHitRadius : 1.0f;
}

inline float LuxTouchRunExitForwardPull()
{
	// A generous release band avoids toggling Run while a thumb rests around
	// the ring boundary.
	const float fExit = LuxTouchRunEnterForwardPull() - 0.12f;
	return fExit > 0.0f ? fExit : 0.0f;
}

inline bool LuxTouchUpdateRunState(bool abWasRunning, bool abHasMoveFinger,
	float afMoveY)
{
	if(!abHasMoveFinger) return false;

	// SDL touch Y grows downward; only an upward/forward pull can run.
	const float fForwardPull = afMoveY < 0.0f ? -afMoveY : 0.0f;
	return abWasRunning ? fForwardPull > LuxTouchRunExitForwardPull() :
		fForwardPull >= LuxTouchRunEnterForwardPull();
}

inline float LuxTouchHeldRotationSensitivityMultiplier(
	bool abRotateGestureActive, bool abHoldingRotatableObject)
{
	return abRotateGestureActive && abHoldingRotatableObject ? 1.18f : 1.0f;
}

#endif // LUX_TOUCH_GAMEPLAY_POLICY_H
