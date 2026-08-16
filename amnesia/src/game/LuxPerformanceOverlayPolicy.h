/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_PERFORMANCE_OVERLAY_POLICY_H
#define LUX_PERFORMANCE_OVERLAY_POLICY_H

#include <cmath>
#include <cstdio>
#include <string>

struct cLuxPerformanceOverlayMetrics
{
	cLuxPerformanceOverlayMetrics()
		: mfFPS(0.0f), mfAverageFrameMs(0.0f), mfMaximumFrameMs(0.0f),
		  mbValid(false)
	{
	}

	float mfFPS;
	float mfAverageFrameMs;
	float mfMaximumFrameMs;
	bool mbValid;
};

class cLuxPerformanceOverlayPolicy
{
public:
	cLuxPerformanceOverlayPolicy()
	{
		Reset();
	}

	void Reset()
	{
		mMetrics = cLuxPerformanceOverlayMetrics();
		ResetWindow();
	}

	bool AddFrame(float afFrameSeconds)
	{
		if(!std::isfinite(afFrameSeconds) || afFrameSeconds <= 0.0f)
			return false;

		// A hitch this large is normally a map load, focus transition, or
		// debugger stop rather than useful gameplay pacing information.
		if(afFrameSeconds > 0.250f)
		{
			ResetWindow();
			return false;
		}

		mfWindowSeconds += afFrameSeconds;
		mfFrameTimeSum += afFrameSeconds;
		if(afFrameSeconds > mfMaximumFrameSeconds)
			mfMaximumFrameSeconds = afFrameSeconds;
		++mlFrameCount;

		if(mfWindowSeconds < 0.750f)
			return false;

		mMetrics.mfFPS = static_cast<float>(mlFrameCount) / mfWindowSeconds;
		mMetrics.mfAverageFrameMs =
			(mfFrameTimeSum / static_cast<float>(mlFrameCount)) * 1000.0f;
		mMetrics.mfMaximumFrameMs = mfMaximumFrameSeconds * 1000.0f;
		mMetrics.mbValid = true;
		ResetWindow();
		return true;
	}

	const cLuxPerformanceOverlayMetrics& GetMetrics() const
	{
		return mMetrics;
	}

private:
	void ResetWindow()
	{
		mfWindowSeconds = 0.0f;
		mfFrameTimeSum = 0.0f;
		mfMaximumFrameSeconds = 0.0f;
		mlFrameCount = 0;
	}

	cLuxPerformanceOverlayMetrics mMetrics;
	float mfWindowSeconds;
	float mfFrameTimeSum;
	float mfMaximumFrameSeconds;
	unsigned int mlFrameCount;
};

inline std::string LuxFormatPerformanceOverlay(
	const cLuxPerformanceOverlayMetrics& aMetrics)
{
	char sText[96];
	std::snprintf(sText, sizeof(sText),
		"FPS %.1f | avg %.1f ms | max %.1f ms",
		aMetrics.mfFPS, aMetrics.mfAverageFrameMs,
		aMetrics.mfMaximumFrameMs);
	return std::string(sText);
}

#endif // LUX_PERFORMANCE_OVERLAY_POLICY_H
