/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxVitaRearTouchLeanPolicy.h"

#include <limits>
#include <iostream>

namespace
{
	bool Expect(bool abCondition, const char* apMessage)
	{
		if(abCondition) return true;
		std::cerr << apMessage << '\n';
		return false;
	}
}

int main()
{
	const long long kFrontTouchId = 1;
	const long long kRearTouchId = 2;
	cLuxVitaRearTouchLeanPolicy lean(kRearTouchId);

	if(!Expect(!lean.FingerDown(kFrontTouchId, 7, 0.1f) &&
		lean.GetActiveContactCount() == 0 && lean.GetLean() == 0.0f,
		"front touch must never enter the rear lean policy")) return 1;
	if(!Expect(lean.FingerDown(kRearTouchId, 7, 0.1f) &&
		lean.GetLean() == -1.0f,
		"a rear-left contact must lean left")) return 1;
	if(!Expect(!lean.FingerMotion(kFrontTouchId, 7, 0.9f) &&
		lean.GetLean() == -1.0f,
		"an overlapping front finger ID must not alter a rear contact")) return 1;
	if(!Expect(lean.FingerDown(kRearTouchId, 8, 0.9f) &&
		lean.GetLean() == 0.0f,
		"simultaneous rear-left and rear-right contacts must resolve neutral"))
		return 1;
	if(!Expect(lean.FingerUp(kRearTouchId, 7) && lean.GetLean() == 1.0f,
		"releasing the left contact must reveal the remaining right lean")) return 1;
	if(!Expect(lean.FingerUp(kRearTouchId, 8) && lean.GetLean() == 0.0f,
		"releasing all rear contacts must return neutral")) return 1;

	if(!Expect(lean.FingerDown(kRearTouchId, 10, 0.50f) &&
		lean.GetLean() == 0.0f,
		"a new contact in the center dead strip must remain neutral")) return 1;
	if(!Expect(lean.FingerMotion(kRearTouchId, 10, 0.45f) &&
		lean.GetLean() == -1.0f,
		"leaving the center beyond the entry threshold must engage left lean"))
		return 1;
	if(!Expect(lean.FingerMotion(kRearTouchId, 10, 0.475f) &&
		lean.GetLean() == -1.0f,
		"release hysteresis must retain a stable left lean near center")) return 1;
	if(!Expect(lean.FingerMotion(kRearTouchId, 10, 0.49f) &&
		lean.GetLean() == 0.0f,
		"crossing the release threshold must neutralize left lean")) return 1;
	if(!Expect(lean.FingerMotion(kRearTouchId, 10, 0.53f) &&
		lean.GetLean() == 0.0f,
		"center hysteresis must not immediately flip direction")) return 1;
	if(!Expect(lean.FingerMotion(kRearTouchId, 10, 0.55f) &&
		lean.GetLean() == 1.0f,
		"crossing the opposite entry threshold must engage right lean")) return 1;
	lean.FingerUp(kRearTouchId, 10);

	if(!Expect(lean.FingerDown(kRearTouchId, 20, -5.0f) &&
		lean.GetLean() == -1.0f,
		"finite out-of-range coordinates must clamp safely")) return 1;
	if(!Expect(lean.FingerDown(kRearTouchId, 20, 5.0f) &&
		lean.GetActiveContactCount() == 1 && lean.GetLean() == 1.0f,
		"duplicate finger-down must update rather than duplicate a contact"))
		return 1;
	if(!Expect(!lean.FingerMotion(kRearTouchId, 999, 0.1f),
		"motion for an unknown rear finger must be ignored")) return 1;
	if(!Expect(!lean.FingerDown(kRearTouchId, 21,
		std::numeric_limits<float>::quiet_NaN()),
		"non-finite touch coordinates must be rejected")) return 1;

	lean.Reset();
	if(!Expect(lean.GetActiveContactCount() == 0 && lean.GetLean() == 0.0f,
		"focus/suspend reset must clear every rear contact")) return 1;
	lean.FingerDown(kRearTouchId, 30, 0.1f);
	lean.SetRearTouchId(42);
	if(!Expect(lean.GetRearTouchId() == 42 && lean.GetLean() == 0.0f &&
		!lean.FingerDown(kRearTouchId, 31, 0.1f) &&
		lean.FingerDown(42, 31, 0.9f) && lean.GetLean() == 1.0f,
		"touch-device rediscovery must reset state and use the new rear ID"))
		return 1;

	lean.Reset();
	for(int i = 0; i < cLuxVitaRearTouchLeanPolicy::kMaxContacts; ++i)
		if(!Expect(lean.FingerDown(42, 100 + i,
			i % 2 == 0 ? 0.1f : 0.9f),
			"the fixed rear-contact capacity must accept normal multitouch")) return 1;
	if(!Expect(!lean.FingerDown(42, 999, 0.1f) &&
		lean.GetActiveContactCount() ==
			cLuxVitaRearTouchLeanPolicy::kMaxContacts,
		"excess contacts must be ignored without corrupting tracked fingers"))
		return 1;

	std::cout << "Vita rear-touch lean policy tests passed\n";
	return 0;
}
