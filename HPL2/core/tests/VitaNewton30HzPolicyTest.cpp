#include "physics/VitaNewton30HzPolicy.h"

#include <cmath>
#include <iostream>

namespace {
int gFailures = 0;

void Check(bool condition, const char* message)
{
	if(condition) return;
	std::cerr << "FAIL: " << message << '\n';
	++gFailures;
}

bool Near(float a, float b)
{
	return std::fabs(a - b) < 0.000001f;
}
}

int main()
{
	hpl::cVitaNewton30HzCadence cadence;
	const float tick = 1.0f / 60.0f;

	hpl::cVitaNewton30HzStepDecision normal = cadence.BeginTick(tick);
	Check(normal.mbSolveDue && normal.mlForceSampleCount == 1u &&
		Near(normal.mfTimeStep, tick),
		"disabled diagnostics must preserve the ordinary 60 Hz solve");
	Check(Near(hpl::cVitaNewton30HzCadence::ExternalForceScale(1u), 1.0f),
		"a 60 Hz solve must not scale external force");

	cadence.SetEnabled(true);
	hpl::cVitaNewton30HzStepDecision first = cadence.BeginTick(tick);
	Check(!first.mbSolveDue && first.mlForceSampleCount == 1u &&
		Near(first.mfTimeStep, 1.0f / 30.0f),
		"the first diagnostics tick must retain its force sample without solving");
	cadence.CompleteTick(first, false, true);
	hpl::cVitaNewton30HzStepDecision second = cadence.BeginTick(tick);
	Check(second.mbSolveDue && second.mlForceSampleCount == 2u &&
		Near(second.mfTimeStep, 1.0f / 30.0f),
		"the second diagnostics tick must request one 30 Hz solve");
	Check(Near(hpl::cVitaNewton30HzCadence::ExternalForceScale(
		second.mlForceSampleCount), 0.5f),
		"two 60 Hz force samples must be averaged for the 30 Hz solve");
	// (F0 + F1) / 2 * (2 dt) == (F0 + F1) * dt.
	const float f0 = 3.0f;
	const float f1 = 9.0f;
	const float combinedImpulse = (f0 + f1) *
		hpl::cVitaNewton30HzCadence::ExternalForceScale(
			second.mlForceSampleCount) * second.mfTimeStep;
	Check(Near(combinedImpulse, (f0 + f1) * tick),
		"force averaging must preserve the two original 60 Hz impulses");
	cadence.CompleteTick(second, true, true);

	hpl::cVitaNewton30HzStepDecision idleFirst = cadence.BeginTick(tick);
	cadence.CompleteTick(idleFirst, false, false);
	hpl::cVitaNewton30HzStepDecision idleDue = cadence.BeginTick(tick);
	Check(idleDue.mbSolveDue && idleDue.mlForceSampleCount == 2u,
		"idle cadence must remain deterministic");
	cadence.CompleteTick(idleDue, false, false);
	hpl::cVitaNewton30HzStepDecision wakeFirst = cadence.BeginTick(tick);
	Check(!wakeFirst.mbSolveDue && wakeFirst.mlForceSampleCount == 1u,
		"an idle no-work slot must not leak its divisor into later work");

	cadence.SetEnabled(false);
	normal = cadence.BeginTick(tick);
	Check(normal.mbSolveDue && normal.mlForceSampleCount == 1u &&
		Near(normal.mfTimeStep, tick),
		"disabling the A/B mode must reset cadence and force scaling");

	if(gFailures != 0) return 1;
	std::cout << "Vita Newton 30 Hz diagnostics policy tests passed.\n";
	return 0;
}
