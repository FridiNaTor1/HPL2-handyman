/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef HPL_ANDROID_LEAN_INPUT_H
#define HPL_ANDROID_LEAN_INPUT_H

#include <cmath>

namespace hpl
{
	enum eAndroidLeanOrientation
	{
		eAndroidLeanOrientation_Unknown,
		eAndroidLeanOrientation_Landscape,
		eAndroidLeanOrientation_LandscapeFlipped,
		eAndroidLeanOrientation_Portrait,
		eAndroidLeanOrientation_PortraitFlipped
	};

	struct cAndroidLeanSettings
	{
		cAndroidLeanSettings()
			: mfDeadZoneRadians(4.0f * 3.14159265358979323846f / 180.0f),
			mfFullLeanRadians(18.0f * 3.14159265358979323846f / 180.0f),
			mfSmoothingSeconds(0.10f),
			mfAccelerometerSmoothingSeconds(0.20f),
			mfCalibrationToleranceRadians(
				3.0f * 3.14159265358979323846f / 180.0f),
			mfMinimumGravity(6.5f),
			mfMaximumGravity(13.0f),
			mfMinimumPlanarGravity(2.5f),
			mlCalibrationSamples(10)
		{
		}

		float mfDeadZoneRadians;
		float mfFullLeanRadians;
		float mfSmoothingSeconds;
		float mfAccelerometerSmoothingSeconds;
		float mfCalibrationToleranceRadians;
		float mfMinimumGravity;
		float mfMaximumGravity;
		float mfMinimumPlanarGravity;
		int mlCalibrationSamples;
	};

	inline float AndroidLeanWrapAngle(float afAngle)
	{
		return std::atan2(std::sin(afAngle), std::cos(afAngle));
	}

	inline bool AndroidLeanOrientGravity(eAndroidLeanOrientation aOrientation,
		float afDeviceX, float afDeviceY, float& afScreenX, float& afScreenY)
	{
		switch(aOrientation)
		{
		case eAndroidLeanOrientation_Landscape:
			// SDL calls this the orientation with the device's right side up.
			afScreenX = -afDeviceY;
			afScreenY = afDeviceX;
			return true;
		case eAndroidLeanOrientation_LandscapeFlipped:
			afScreenX = afDeviceY;
			afScreenY = -afDeviceX;
			return true;
		case eAndroidLeanOrientation_Portrait:
			afScreenX = afDeviceX;
			afScreenY = afDeviceY;
			return true;
		case eAndroidLeanOrientation_PortraitFlipped:
			afScreenX = -afDeviceX;
			afScreenY = -afDeviceY;
			return true;
		default:
			afScreenX = 0.0f;
			afScreenY = 0.0f;
			return false;
		}
	}

	class cAndroidLeanFilter
	{
	public:
		explicit cAndroidLeanFilter(
			const cAndroidLeanSettings& aSettings = cAndroidLeanSettings())
			: mSettings(aSettings)
		{
			Reset();
		}

		void Reset()
		{
			mbCalibrated = false;
			mbHasAccelerometerGravity = false;
			mbHasTimestamp = false;
			mlCalibrationSampleCount = 0;
			mfCalibrationSin = 0.0f;
			mfCalibrationCos = 0.0f;
			mfNeutralAngle = 0.0f;
			mfFilteredLean = 0.0f;
			mfAccelerometerGravityX = 0.0f;
			mfAccelerometerGravityY = 0.0f;
			mfAccelerometerGravityZ = 0.0f;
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

			if(abAccelerometerFallback)
			{
				if(!mbHasAccelerometerGravity)
				{
					mfAccelerometerGravityX = afScreenX;
					mfAccelerometerGravityY = afScreenY;
					mfAccelerometerGravityZ = afScreenZ;
					mbHasAccelerometerGravity = true;
				}
				else
				{
					const float fCurrentAngle = std::atan2(
						-mfAccelerometerGravityX, mfAccelerometerGravityY);
					const float fIncomingAngle = std::atan2(-afScreenX, afScreenY);
					const float fAllowedAngle = DegreesToRadians(8.0f) +
						DegreesToRadians(180.0f) * Minimum(fDeltaSeconds, 0.20f);
					if(std::fabs(AndroidLeanWrapAngle(
						fIncomingAngle - fCurrentAngle)) > fAllowedAngle)
						return false;

					const float fAlpha = ExponentialAlpha(fDeltaSeconds,
						mSettings.mfAccelerometerSmoothingSeconds);
					mfAccelerometerGravityX +=
						(afScreenX - mfAccelerometerGravityX) * fAlpha;
					mfAccelerometerGravityY +=
						(afScreenY - mfAccelerometerGravityY) * fAlpha;
					mfAccelerometerGravityZ +=
						(afScreenZ - mfAccelerometerGravityZ) * fAlpha;
				}

				afScreenX = mfAccelerometerGravityX;
				afScreenY = mfAccelerometerGravityY;
				afScreenZ = mfAccelerometerGravityZ;
			}

			const float fPlanarGravity = std::sqrt(
				afScreenX * afScreenX + afScreenY * afScreenY);
			if(fPlanarGravity < mSettings.mfMinimumPlanarGravity)
				return false;

			const float fAngle = std::atan2(-afScreenX, afScreenY);
			mfLastTimestampSeconds = afTimestampSeconds;
			mbHasTimestamp = true;

			if(!mbCalibrated)
			{
				AddCalibrationSample(fAngle);
				if(!mbCalibrated) return false;
				afLean = 0.0f;
				return true;
			}

			const float fRelativeAngle =
				AndroidLeanWrapAngle(fAngle - mfNeutralAngle);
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
					fTargetLean = fRelativeAngle < 0.0f ? -fMagnitude : fMagnitude;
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

		static float ExponentialAlpha(float afDeltaSeconds, float afTimeConstant)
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
				if(std::fabs(AndroidLeanWrapAngle(afAngle - fMean)) >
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

		cAndroidLeanSettings mSettings;
		bool mbCalibrated;
		bool mbHasAccelerometerGravity;
		bool mbHasTimestamp;
		int mlCalibrationSampleCount;
		float mfCalibrationSin;
		float mfCalibrationCos;
		float mfNeutralAngle;
		float mfFilteredLean;
		float mfAccelerometerGravityX;
		float mfAccelerometerGravityY;
		float mfAccelerometerGravityZ;
		double mfLastTimestampSeconds;
	};
}

#endif // HPL_ANDROID_LEAN_INPUT_H
