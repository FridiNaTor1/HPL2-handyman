/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxVitaPhysicsWakePolicy.h"

#include <iostream>
#include <limits>

namespace
{
	bool Expect(bool abCondition, const char* asMessage)
	{
		if(abCondition) return true;
		std::cerr << asMessage << '\n';
		return false;
	}
}

int main()
{
	const float fAngleEpsilon = LuxVitaSettledAngularErrorEpsilon();
	const float fSpeedEpsilon = LuxVitaSettledAngularSpeedEpsilon();
	if(!Expect(LuxVitaAngularControlIsSettled(
			fAngleEpsilon, fSpeedEpsilon,
			fSpeedEpsilon * fSpeedEpsilon),
		"the exact settled boundary must suppress redundant control writes"))
	{
		return 1;
	}
	if(!Expect(!LuxVitaAngularControlIsSettled(
			fAngleEpsilon * 1.01f, 0.0f, 0.0f) &&
		!LuxVitaAngularControlIsSettled(
			0.0f, fSpeedEpsilon * 1.01f, 0.0f) &&
		!LuxVitaAngularControlIsSettled(
			0.0f, 0.0f, fSpeedEpsilon * fSpeedEpsilon * 1.01f),
		"visible target error, target speed or motion must keep the controller active"))
	{
		return 1;
	}
	if(!Expect(!LuxVitaAngularControlIsSettled(
			std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f) &&
		!LuxVitaAngularControlIsSettled(
			0.0f, std::numeric_limits<float>::infinity(), 0.0f) &&
		!LuxVitaZeroVelocityControlIsSettled(
			std::numeric_limits<float>::infinity()),
		"invalid controller state must not be mistaken for a settled body"))
	{
		return 1;
	}
	if(!Expect(LuxVitaShouldSkipBuoyancyWaveWake(0.0f) &&
		LuxVitaShouldSkipBuoyancyWaveWake(-0.5f) &&
		!LuxVitaShouldSkipBuoyancyWaveWake(0.000001f) &&
		!LuxVitaShouldSkipBuoyancyWaveWake(
			std::numeric_limits<float>::quiet_NaN()),
		"only finite non-positive buoyancy multipliers may skip wave wakes"))
	{
		return 1;
	}

	const float fWaveRadius = LuxVitaBuoyancyWavePresentationRadius();
	const float fWaveRadiusSquared = fWaveRadius * fWaveRadius;
	if(!Expect(fWaveRadius == 6.0f &&
		LuxVitaClampBuoyancyWavePresentationDistanceSquared(16.0f) ==
			16.0f &&
		LuxVitaClampBuoyancyWavePresentationDistanceSquared(625.0f) ==
			fWaveRadiusSquared,
		"Vita wave presentation must preserve shorter authored ranges and cap long ones at six metres"))
	{
		return 1;
	}
	if(!Expect(LuxVitaShouldApplyBuoyancyWavePresentation(
			fWaveRadiusSquared - 0.001f, 625.0f) &&
		!LuxVitaShouldApplyBuoyancyWavePresentation(
			fWaveRadiusSquared, 625.0f) &&
		LuxVitaShouldApplyBuoyancyWavePresentation(15.999f, 16.0f) &&
		!LuxVitaShouldApplyBuoyancyWavePresentation(16.0f, 16.0f),
		"wave presentation must use the original strict boundary inside the smaller of the authored and Vita ranges"))
	{
		return 1;
	}
	if(!Expect(!LuxVitaShouldApplyBuoyancyWavePresentation(
			-1.0f, 625.0f) &&
		!LuxVitaShouldApplyBuoyancyWavePresentation(
			std::numeric_limits<float>::quiet_NaN(), 625.0f) &&
		LuxVitaClampBuoyancyWavePresentationDistanceSquared(
			std::numeric_limits<float>::infinity()) == 0.0f,
		"invalid wave distances must never wake a body"))
	{
		return 1;
	}

	return 0;
}
