/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_VITA_PHYSICS_WAKE_POLICY_H
#define LUX_VITA_PHYSICS_WAKE_POLICY_H

#include <cmath>

// Newton can put an idle mechanism to sleep only when gameplay stops writing
// velocity or torque to it.  Keep these thresholds deliberately below visible
// motion: 0.0057 degrees and 0.0057 degrees/second respectively.
inline float LuxVitaSettledAngularErrorEpsilon()
{
	return 0.0001f;
}

inline float LuxVitaSettledAngularSpeedEpsilon()
{
	return 0.0001f;
}

inline bool LuxVitaAngularControlIsSettled(float afAngleError,
	float afTargetAngularSpeed, float afAngularSpeedSquared)
{
	const float fSpeedEpsilon = LuxVitaSettledAngularSpeedEpsilon();
	return std::isfinite(afAngleError) &&
		std::isfinite(afTargetAngularSpeed) &&
		std::isfinite(afAngularSpeedSquared) &&
		std::fabs(afAngleError) <= LuxVitaSettledAngularErrorEpsilon() &&
		std::fabs(afTargetAngularSpeed) <= fSpeedEpsilon &&
		afAngularSpeedSquared <= fSpeedEpsilon * fSpeedEpsilon;
}

inline bool LuxVitaZeroVelocityControlIsSettled(float afAngularSpeedSquared)
{
	return LuxVitaAngularControlIsSettled(
		0.0f, 0.0f, afAngularSpeedSquared);
}

// A non-positive multiplier makes Newton skip its buoyancy-force callback.
// Updating the wave plane and waking such a body therefore cannot affect its
// motion, but still prevents it from sleeping.
inline bool LuxVitaShouldSkipBuoyancyWaveWake(float afDensityMultiplier)
{
	return std::isfinite(afDensityMultiplier) && afDensityMultiplier <= 0.0f;
}

// The authored water-wave plane moves by at most a few centimetres. At the
// Vita presentation resolution that motion is sub-pixel beyond this radius,
// while waking every submerged prop keeps its whole Newton contact island
// active. This is only a presentation cutoff: water entry, base buoyancy,
// splash effects and interaction-driven wakes still use their original path.
inline float LuxVitaBuoyancyWavePresentationRadius()
{
	return 6.0f;
}

inline float LuxVitaClampBuoyancyWavePresentationDistanceSquared(
	float afAuthoredDistanceSquared)
{
	if(!std::isfinite(afAuthoredDistanceSquared) ||
		afAuthoredDistanceSquared <= 0.0f)
	{
		return 0.0f;
	}

	const float fRadius = LuxVitaBuoyancyWavePresentationRadius();
	const float fMaximumDistanceSquared = fRadius * fRadius;
	return afAuthoredDistanceSquared < fMaximumDistanceSquared
		? afAuthoredDistanceSquared : fMaximumDistanceSquared;
}

inline bool LuxVitaShouldApplyBuoyancyWavePresentation(
	float afDistanceSquared, float afAuthoredDistanceSquared)
{
	if(!std::isfinite(afDistanceSquared) || afDistanceSquared < 0.0f)
		return false;

	return afDistanceSquared <
		LuxVitaClampBuoyancyWavePresentationDistanceSquared(
			afAuthoredDistanceSquared);
}

#endif // LUX_VITA_PHYSICS_WAKE_POLICY_H
