/*
 * Copyright © 2009-2020 Frictional Games
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef HPL_VITA_PHYSICS_DIAGNOSTICS_POLICY_H
#define HPL_VITA_PHYSICS_DIAGNOSTICS_POLICY_H

#include <stdint.h>

namespace hpl {
	static const uint32_t kVitaPhysicsRaycastTimingSampleStride = 8u;

	// The first four timings are disjoint portions of iPhysicsWorld::Update.
	// The raycast estimate is deliberately an overlapping metric: character,
	// entity, particle, and sound updates can all issue rays. Timing one in eight
	// outermost calls bounds timer reads while retaining exact call counts.
	struct cVitaPhysicsUpdateDiagnostics
	{
		cVitaPhysicsUpdateDiagnostics()
		{
			Reset();
		}

		void Reset()
		{
			mlUpdateMicroseconds = 0;
			mlNewtonMicroseconds = 0;
			mlCharacterMicroseconds = 0;
			mlBodyMicroseconds = 0;
			mlRaycastSampleMicroseconds = 0;
			mlNewtonSteps = 0;
			mlCharacterUpdates = 0;
			mlBodyUpdates = 0;
			mlRaycastCalls = 0;
			mlRaycastOutermostCalls = 0;
			mlRaycastSampledCalls = 0;
		}

		void Accumulate(const cVitaPhysicsUpdateDiagnostics& aOther)
		{
			mlUpdateMicroseconds = SaturatingAdd64(mlUpdateMicroseconds,
				aOther.mlUpdateMicroseconds);
			mlNewtonMicroseconds = SaturatingAdd64(mlNewtonMicroseconds,
				aOther.mlNewtonMicroseconds);
			mlCharacterMicroseconds = SaturatingAdd64(mlCharacterMicroseconds,
				aOther.mlCharacterMicroseconds);
			mlBodyMicroseconds = SaturatingAdd64(mlBodyMicroseconds,
				aOther.mlBodyMicroseconds);
			mlRaycastSampleMicroseconds = SaturatingAdd64(
				mlRaycastSampleMicroseconds,
				aOther.mlRaycastSampleMicroseconds);
			mlNewtonSteps = SaturatingAdd32(mlNewtonSteps,
				aOther.mlNewtonSteps);
			mlCharacterUpdates = SaturatingAdd32(mlCharacterUpdates,
				aOther.mlCharacterUpdates);
			mlBodyUpdates = SaturatingAdd32(mlBodyUpdates,
				aOther.mlBodyUpdates);
			mlRaycastCalls = SaturatingAdd32(mlRaycastCalls,
				aOther.mlRaycastCalls);
			mlRaycastOutermostCalls = SaturatingAdd32(
				mlRaycastOutermostCalls,
				aOther.mlRaycastOutermostCalls);
			mlRaycastSampledCalls = SaturatingAdd32(mlRaycastSampledCalls,
				aOther.mlRaycastSampledCalls);
		}

		uint64_t GetEngineOtherMicroseconds() const
		{
			uint64_t accounted = SaturatingAdd64(mlNewtonMicroseconds,
				mlCharacterMicroseconds);
			accounted = SaturatingAdd64(accounted, mlBodyMicroseconds);
			return mlUpdateMicroseconds > accounted ?
				mlUpdateMicroseconds - accounted : 0;
		}

		uint64_t GetEstimatedRaycastMicroseconds() const
		{
			if(mlRaycastSampledCalls == 0) return 0;
			const uint64_t quotient = mlRaycastSampleMicroseconds /
				mlRaycastSampledCalls;
			const uint64_t remainder = mlRaycastSampleMicroseconds %
				mlRaycastSampledCalls;
			const uint64_t maximum = ~static_cast<uint64_t>(0);
			const uint64_t whole = quotient != 0 &&
				mlRaycastOutermostCalls > maximum / quotient ? maximum :
				quotient * mlRaycastOutermostCalls;
			// Both factors are bounded by UINT32_MAX, so this product is at
			// most (2^32 - 1)^2 and cannot overflow uint64_t.
			const uint64_t fraction =
				(remainder * mlRaycastOutermostCalls) /
				mlRaycastSampledCalls;
			return SaturatingAdd64(whole, fraction);
		}

		static uint64_t SaturatingAdd64(uint64_t alA, uint64_t alB)
		{
			const uint64_t maximum = ~static_cast<uint64_t>(0);
			return alA > maximum - alB ? maximum : alA + alB;
		}

		static uint32_t SaturatingAdd32(uint32_t alA, uint32_t alB)
		{
			const uint32_t maximum = ~static_cast<uint32_t>(0);
			return alA > maximum - alB ? maximum : alA + alB;
		}

		uint64_t mlUpdateMicroseconds;
		uint64_t mlNewtonMicroseconds;
		uint64_t mlCharacterMicroseconds;
		uint64_t mlBodyMicroseconds;
		uint64_t mlRaycastSampleMicroseconds;
		uint32_t mlNewtonSteps;
		uint32_t mlCharacterUpdates;
		uint32_t mlBodyUpdates;
		uint32_t mlRaycastCalls;
		uint32_t mlRaycastOutermostCalls;
		uint32_t mlRaycastSampledCalls;
	};

}

#endif // HPL_VITA_PHYSICS_DIAGNOSTICS_POLICY_H
