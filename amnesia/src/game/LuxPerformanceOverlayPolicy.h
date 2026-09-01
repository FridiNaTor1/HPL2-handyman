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
		  mbValid(false), mfCurrentFPS(0.0f), mfCurrentFrameMs(0.0f),
		  mfAverageFPS(0.0f), mfOnePercentLowFPS(0.0f)
	{
	}

	// Existing window metrics retain their original names and semantics.
	float mfFPS;
	float mfAverageFrameMs;
	float mfMaximumFrameMs;
	bool mbValid;

	// The current values are instantaneous at the publication frame. Average FPS
	// covers the existing publication window, while 1% low uses bounded recent
	// history and is the reciprocal of the slowest 1% mean frame time.
	float mfCurrentFPS;
	float mfCurrentFrameMs;
	float mfAverageFPS;
	float mfOnePercentLowFPS;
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
		ResetHistory();
	}

	bool AddFrame(float afFrameSeconds)
	{
		// Reject invalid timer samples and sub-microsecond values that cannot be
		// useful on Vita and could overflow reciprocal/accumulator calculations.
		if(!std::isfinite(afFrameSeconds) || afFrameSeconds < 0.000001f)
			return false;

		// A hitch this large is normally a map load, focus transition, or
		// debugger stop rather than useful gameplay pacing information.
		if(afFrameSeconds > 0.250f)
		{
			ResetWindow();
			ResetHistory();
			return false;
		}

		AppendHistory(afFrameSeconds);
		mfWindowSeconds += afFrameSeconds;
		mfFrameTimeSum += afFrameSeconds;
		if(afFrameSeconds > mfMaximumFrameSeconds)
			mfMaximumFrameSeconds = afFrameSeconds;
		++mlFrameCount;

		// The count limit makes even a broken high-resolution timer bounded.
		if(mfWindowSeconds < 0.750f &&
			mlFrameCount < kFrameHistoryCapacity)
			return false;

		mMetrics.mfAverageFPS =
			static_cast<float>(mlFrameCount) / mfWindowSeconds;
		mMetrics.mfFPS = mMetrics.mfAverageFPS;
		mMetrics.mfAverageFrameMs =
			(mfFrameTimeSum / static_cast<float>(mlFrameCount)) * 1000.0f;
		mMetrics.mfMaximumFrameMs = mfMaximumFrameSeconds * 1000.0f;
		mMetrics.mfCurrentFrameMs = afFrameSeconds * 1000.0f;
		mMetrics.mfCurrentFPS = 1.0f / afFrameSeconds;
		mMetrics.mfOnePercentLowFPS = CalculateOnePercentLowFPS();
		mMetrics.mbValid = true;
		ResetWindow();
		return true;
	}

	const cLuxPerformanceOverlayMetrics& GetMetrics() const
	{
		return mMetrics;
	}

private:
	enum
	{
		// Ten seconds at 60 FPS, or the most recent 600 frames at higher rates.
		kFrameHistoryCapacity = 600,
		kMaximumOnePercentSamples =
			(kFrameHistoryCapacity + 99) / 100
	};

	void ResetWindow()
	{
		mfWindowSeconds = 0.0f;
		mfFrameTimeSum = 0.0f;
		mfMaximumFrameSeconds = 0.0f;
		mlFrameCount = 0;
	}

	void ResetHistory()
	{
		mlHistoryStart = 0;
		mlHistoryCount = 0;
		mfHistorySeconds = 0.0f;
	}

	void RemoveOldestHistoryFrame()
	{
		if(mlHistoryCount == 0) return;
		mfHistorySeconds -= maFrameHistory[mlHistoryStart];
		if(mfHistorySeconds < 0.0f) mfHistorySeconds = 0.0f;
		mlHistoryStart = (mlHistoryStart + 1) % kFrameHistoryCapacity;
		--mlHistoryCount;
	}

	void AppendHistory(float afFrameSeconds)
	{
		if(mlHistoryCount == kFrameHistoryCapacity)
			RemoveOldestHistoryFrame();
		const unsigned int index =
			(mlHistoryStart + mlHistoryCount) % kFrameHistoryCapacity;
		maFrameHistory[index] = afFrameSeconds;
		++mlHistoryCount;
		mfHistorySeconds += afFrameSeconds;

		// At low frame rates the frame limit would otherwise retain very stale
		// samples. Keep no more than approximately ten seconds as well.
		while(mlHistoryCount > 1 && mfHistorySeconds > 10.0f)
			RemoveOldestHistoryFrame();
	}

	float CalculateOnePercentLowFPS() const
	{
		if(mlHistoryCount == 0) return 0.0f;
		const unsigned int slowFrameCount =
			(mlHistoryCount + 99) / 100;
		float slowest[kMaximumOnePercentSamples] = { 0.0f };

		for(unsigned int i = 0; i < mlHistoryCount; ++i)
		{
			const float frame = maFrameHistory[
				(mlHistoryStart + i) % kFrameHistoryCapacity];
			unsigned int insertAt = slowFrameCount;
			for(unsigned int j = 0; j < slowFrameCount; ++j)
			{
				if(frame > slowest[j])
				{
					insertAt = j;
					break;
				}
			}
			if(insertAt == slowFrameCount) continue;
			for(unsigned int j = slowFrameCount - 1; j > insertAt; --j)
				slowest[j] = slowest[j - 1];
			slowest[insertAt] = frame;
		}

		float slowSeconds = 0.0f;
		for(unsigned int i = 0; i < slowFrameCount; ++i)
			slowSeconds += slowest[i];
		return slowSeconds > 0.0f ?
			static_cast<float>(slowFrameCount) / slowSeconds : 0.0f;
	}

	cLuxPerformanceOverlayMetrics mMetrics;
	float mfWindowSeconds;
	float mfFrameTimeSum;
	float mfMaximumFrameSeconds;
	unsigned int mlFrameCount;
	float maFrameHistory[kFrameHistoryCapacity];
	unsigned int mlHistoryStart;
	unsigned int mlHistoryCount;
	float mfHistorySeconds;
};

inline std::string LuxFormatPerformanceOverlay(
	const cLuxPerformanceOverlayMetrics& aMetrics)
{
	char sText[128];
	std::snprintf(sText, sizeof(sText),
		"FPS %.1f | %.1f ms | avg %.1f | 1%% low %.1f | max %.1f ms",
		aMetrics.mfCurrentFPS, aMetrics.mfCurrentFrameMs,
		aMetrics.mfAverageFPS, aMetrics.mfOnePercentLowFPS,
		aMetrics.mfMaximumFrameMs);
	return std::string(sText);
}

#endif // LUX_PERFORMANCE_OVERLAY_POLICY_H
