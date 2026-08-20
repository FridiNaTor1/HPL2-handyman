/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef HPL_MOBILE_LEAN_INPUT_H
#define HPL_MOBILE_LEAN_INPUT_H

#include <cmath>

namespace hpl
{
	struct cMobileLeanSettings
	{
		cMobileLeanSettings()
			: mfDeadZoneRadians(4.0f * 3.14159265358979323846f / 180.0f),
			mfFullLeanRadians(18.0f * 3.14159265358979323846f / 180.0f),
			mfSmoothingSeconds(0.10f),
			mfAccelerometerSmoothingSeconds(0.20f),
			mfRecenterOvershootRadians(
				3.0f * 3.14159265358979323846f / 180.0f),
			mfCalibrationToleranceRadians(
				3.0f * 3.14159265358979323846f / 180.0f),
			mfMinimumGravity(6.5f),
			mfMaximumGravity(13.0f),
			mfMinimumNonLateralGravity(2.5f),
			mlCalibrationSamples(10)
		{
		}

		float mfDeadZoneRadians;
		float mfFullLeanRadians;
		float mfSmoothingSeconds;
		float mfAccelerometerSmoothingSeconds;
		float mfRecenterOvershootRadians;
		float mfCalibrationToleranceRadians;
		float mfMinimumGravity;
		float mfMaximumGravity;
		float mfMinimumNonLateralGravity;
		int mlCalibrationSamples;
	};

	inline float MobileLeanWrapAngle(float afAngle)
	{
		return std::atan2(std::sin(afAngle), std::cos(afAngle));
	}

	// Normalizes platform sensor units before they enter the common filter.
	// Android acceleration is already in m/s², while Vita motion backends may
	// expose acceleration in multiples of g. Passing 9.80665 or 1.0 as
	// afInputUnitsPerGravity respectively gives identical filter input.
	inline bool MobileLeanConvertGravityToMetersPerSecondSquared(
		float afInputX, float afInputY, float afInputZ,
		float afInputUnitsPerGravity,
		float& afOutputX, float& afOutputY, float& afOutputZ)
	{
		if(!std::isfinite(static_cast<double>(afInputX)) ||
			!std::isfinite(static_cast<double>(afInputY)) ||
			!std::isfinite(static_cast<double>(afInputZ)) ||
			!std::isfinite(static_cast<double>(afInputUnitsPerGravity)) ||
			afInputUnitsPerGravity <= 0.0f)
		{
			afOutputX = 0.0f;
			afOutputY = 0.0f;
			afOutputZ = 0.0f;
			return false;
		}

		const float fScale = 9.80665f / afInputUnitsPerGravity;
		afOutputX = afInputX * fScale;
		afOutputY = afInputY * fScale;
		afOutputZ = afInputZ * fScale;
		return std::isfinite(static_cast<double>(afOutputX)) &&
			std::isfinite(static_cast<double>(afOutputY)) &&
			std::isfinite(static_cast<double>(afOutputZ));
	}

	class cMobileLeanFilter
	{
	public:
		explicit cMobileLeanFilter(
			const cMobileLeanSettings& aSettings = cMobileLeanSettings())
			: mSettings(aSettings)
		{
			Reset();
		}

		void Reset()
		{
			mbCalibrated = false;
			mbRecentering = false;
			mbHasAccelerometerGravity = false;
			mbHasTimestamp = false;
			mlCalibrationSampleCount = 0;
			mfCalibrationSin = 0.0f;
			mfCalibrationCos = 0.0f;
			mfNeutralAngle = 0.0f;
			mfRecenteringDirection = 0.0f;
			mfFilteredLean = 0.0f;
			mfAccelerometerRollAngle = 0.0f;
			mfLastTimestampSeconds = 0.0;
		}

		bool Update(float afScreenX, float afScreenY, float afScreenZ,
			double afTimestampSeconds, bool abAccelerometerFallback,
			float& afLean)
		{
			afLean = 0.0f;
			if(!IsFinite(afScreenX) || !IsFinite(afScreenY) ||
				!IsFinite(afScreenZ) || !std::isfinite(afTimestampSeconds))
				return false;

			const float fGravityMagnitude = std::sqrt(
				afScreenX * afScreenX + afScreenY * afScreenY +
				afScreenZ * afScreenZ);
			if(fGravityMagnitude < mSettings.mfMinimumGravity ||
				fGravityMagnitude > mSettings.mfMaximumGravity)
				return false;

			float fDeltaSeconds = 0.0f;
			if(mbHasTimestamp)
			{
				const double fDelta = afTimestampSeconds - mfLastTimestampSeconds;
				if(fDelta <= 0.0)
				{
					afLean = mfFilteredLean;
					return mbCalibrated;
				}
				fDeltaSeconds = static_cast<float>(fDelta);
			}

			const float fNonLateralGravity = std::sqrt(
				afScreenY * afScreenY + afScreenZ * afScreenZ);
			if(fNonLateralGravity < mSettings.mfMinimumNonLateralGravity)
				return false;

			float fAngle = GetLateralRollAngle(
				afScreenX, afScreenY, afScreenZ);
			if(abAccelerometerFallback)
			{
				if(!mbHasAccelerometerGravity)
				{
					mfAccelerometerRollAngle = fAngle;
					mbHasAccelerometerGravity = true;
				}
				else
				{
					const float fCurrentAngle = mfAccelerometerRollAngle;
					const float fIncomingAngle = fAngle;
					const float fAllowedAngle = DegreesToRadians(8.0f) +
						DegreesToRadians(180.0f) * Minimum(fDeltaSeconds, 0.20f);
					const float fAngleDelta = MobileLeanWrapAngle(
						fIncomingAngle - fCurrentAngle);
					if(std::fabs(fAngleDelta) > fAllowedAngle)
						return false;

					const float fAlpha = ExponentialAlpha(fDeltaSeconds,
						mSettings.mfAccelerometerSmoothingSeconds);
					mfAccelerometerRollAngle = MobileLeanWrapAngle(
						fCurrentAngle + fAngleDelta * fAlpha);
				}

				fAngle = mfAccelerometerRollAngle;
			}

			// Roll uses the gravity component across the screen. Combining the
			// other two axes makes pitch changes invariant to left/right lean.
			mfLastTimestampSeconds = afTimestampSeconds;
			mbHasTimestamp = true;

			if(!mbCalibrated)
			{
				AddCalibrationSample(fAngle);
				if(!mbCalibrated) return false;
				afLean = 0.0f;
				return true;
			}

			float fRelativeAngle =
				MobileLeanWrapAngle(fAngle - mfNeutralAngle);
			if(!mbRecentering && std::fabs(fRelativeAngle) >
				mSettings.mfFullLeanRadians +
				mSettings.mfRecenterOvershootRadians)
			{
				mbRecentering = true;
				mfRecenteringDirection =
					fRelativeAngle < 0.0f ? -1.0f : 1.0f;
			}
			if(mbRecentering)
			{
				const float fSignedRelative =
					mfRecenteringDirection * fRelativeAngle;
				if(fSignedRelative >= mSettings.mfFullLeanRadians)
				{
					mfNeutralAngle = MobileLeanWrapAngle(
						fAngle - mfRecenteringDirection *
						mSettings.mfFullLeanRadians);
					fRelativeAngle = mfRecenteringDirection *
						mSettings.mfFullLeanRadians;
				}
				else if(fSignedRelative < mSettings.mfFullLeanRadians -
					mSettings.mfRecenterOvershootRadians)
				{
					mbRecentering = false;
					mfRecenteringDirection = 0.0f;
				}
			}

			const float fAbsoluteAngle = std::fabs(fRelativeAngle);
			float fTargetLean = 0.0f;
			if(fAbsoluteAngle > mSettings.mfDeadZoneRadians)
			{
				const float fRange = mSettings.mfFullLeanRadians -
					mSettings.mfDeadZoneRadians;
				if(fRange > 0.0f)
				{
					const float fMagnitude = Minimum(1.0f,
						(fAbsoluteAngle - mSettings.mfDeadZoneRadians) / fRange);
					fTargetLean = fRelativeAngle < 0.0f ?
						-fMagnitude : fMagnitude;
				}
			}

			const float fAlpha = ExponentialAlpha(fDeltaSeconds,
				mSettings.mfSmoothingSeconds);
			mfFilteredLean += (fTargetLean - mfFilteredLean) * fAlpha;
			if(fTargetLean == 0.0f && std::fabs(mfFilteredLean) < 0.005f)
				mfFilteredLean = 0.0f;
			afLean = mfFilteredLean;
			return true;
		}

		bool IsCalibrated() const { return mbCalibrated; }
		float GetFilteredLean() const { return mfFilteredLean; }
		float GetNeutralAngle() const { return mfNeutralAngle; }
		int GetCalibrationSampleCount() const { return mlCalibrationSampleCount; }

	private:
		static bool IsFinite(float afValue)
		{
			return std::isfinite(static_cast<double>(afValue));
		}

		static float Minimum(float afA, float afB)
		{
			return afA < afB ? afA : afB;
		}

		static float DegreesToRadians(float afDegrees)
		{
			return afDegrees * 3.14159265358979323846f / 180.0f;
		}

		static float GetLateralRollAngle(float afScreenX, float afScreenY,
			float afScreenZ)
		{
			return std::atan2(-afScreenX, std::sqrt(
				afScreenY * afScreenY + afScreenZ * afScreenZ));
		}

		static float ExponentialAlpha(float afDeltaSeconds,
			float afTimeConstant)
		{
			if(afDeltaSeconds <= 0.0f) return 0.0f;
			if(afTimeConstant <= 0.0f) return 1.0f;
			const float fClampedDelta = Minimum(afDeltaSeconds, 0.10f);
			return 1.0f - std::exp(-fClampedDelta / afTimeConstant);
		}

		void AddCalibrationSample(float afAngle)
		{
			if(mlCalibrationSampleCount > 0)
			{
				const float fMean = std::atan2(mfCalibrationSin,
					mfCalibrationCos);
				if(std::fabs(MobileLeanWrapAngle(afAngle - fMean)) >
					mSettings.mfCalibrationToleranceRadians)
				{
					mlCalibrationSampleCount = 0;
					mfCalibrationSin = 0.0f;
					mfCalibrationCos = 0.0f;
				}
			}

			mfCalibrationSin += std::sin(afAngle);
			mfCalibrationCos += std::cos(afAngle);
			++mlCalibrationSampleCount;
			if(mlCalibrationSampleCount >= mSettings.mlCalibrationSamples)
			{
				mfNeutralAngle = std::atan2(mfCalibrationSin,
					mfCalibrationCos);
				mfFilteredLean = 0.0f;
				mbCalibrated = true;
			}
		}

		cMobileLeanSettings mSettings;
		bool mbCalibrated;
		bool mbRecentering;
		bool mbHasAccelerometerGravity;
		bool mbHasTimestamp;
		int mlCalibrationSampleCount;
		float mfCalibrationSin;
		float mfCalibrationCos;
		float mfNeutralAngle;
		float mfRecenteringDirection;
		float mfFilteredLean;
		float mfAccelerometerRollAngle;
		double mfLastTimestampSeconds;
	};
}

#endif // HPL_MOBILE_LEAN_INPUT_H
