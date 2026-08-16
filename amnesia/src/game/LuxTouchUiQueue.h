/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_TOUCH_UI_QUEUE_H
#define LUX_TOUCH_UI_QUEUE_H

#include <vector>

enum eLuxTouchUiEventType
{
	eLuxTouchUiEvent_Down,
	eLuxTouchUiEvent_Motion,
	eLuxTouchUiEvent_Up
};

struct cLuxTouchUiEvent
{
	cLuxTouchUiEvent(eLuxTouchUiEventType aType, float afX, float afY)
		: mType(aType), mfX(afX), mfY(afY)
	{
	}

	eLuxTouchUiEventType mType;
	float mfX;
	float mfY;
};

// SDL's mouse compatibility path stores only the final button state. This
// queue preserves a complete quick tap even when Down and Up share one poll.
class cLuxTouchUiQueue
{
public:
	cLuxTouchUiQueue()
		: mbFingerActive(false), mbReleasePending(false), mlFingerId(-1),
		  mfLastX(0), mfLastY(0)
	{
	}

	void BeginPoll()
	{
		mvEvents.clear();
		mbReleasePending = false;
	}

	void FingerDown(long long alId, float afX, float afY)
	{
		if(mbFingerActive) return;

		mbFingerActive = true;
		mbReleasePending = false;
		mlFingerId = alId;
		mfLastX = afX;
		mfLastY = afY;
		mvEvents.push_back(cLuxTouchUiEvent(eLuxTouchUiEvent_Down, afX, afY));
	}

	void FingerMotion(long long alId, float afX, float afY)
	{
		if(!mbFingerActive || mlFingerId != alId) return;

		mfLastX = afX;
		mfLastY = afY;
		mvEvents.push_back(cLuxTouchUiEvent(eLuxTouchUiEvent_Motion, afX, afY));
	}

	void FingerUp(long long alId, float afX, float afY)
	{
		if(!mbFingerActive || mlFingerId != alId) return;

		mfLastX = afX;
		mfLastY = afY;
		mvEvents.push_back(cLuxTouchUiEvent(eLuxTouchUiEvent_Up, afX, afY));
		mbFingerActive = false;
		mbReleasePending = true;
		mlFingerId = -1;
	}

	void Reset()
	{
		mvEvents.clear();
		mbFingerActive = false;
		mbReleasePending = false;
		mlFingerId = -1;
		mfLastX = 0;
		mfLastY = 0;
	}

	const std::vector<cLuxTouchUiEvent>& GetEvents() const { return mvEvents; }
	void ClearEvents()
	{
		mvEvents.clear();
	}
	bool HasActiveFinger() const { return mbFingerActive; }
	bool HasPendingRelease() const { return mbReleasePending; }

private:
	std::vector<cLuxTouchUiEvent> mvEvents;
	bool mbFingerActive;
	bool mbReleasePending;
	long long mlFingerId;
	float mfLastX;
	float mfLastY;
};

#endif // LUX_TOUCH_UI_QUEUE_H
