/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_VITA_REAR_TOUCH_LEAN_POLICY_H
#define LUX_VITA_REAR_TOUCH_LEAN_POLICY_H

#include <cmath>

class cLuxVitaRearTouchLeanPolicy
{
public:
	static const int kMaxContacts = 8;

	explicit cLuxVitaRearTouchLeanPolicy(long long alRearTouchId = 2,
		float afEnterHalfWidth = 0.04f, float afReleaseHalfWidth = 0.02f)
		: mlRearTouchId(alRearTouchId),
		  mfEnterHalfWidth(afEnterHalfWidth >= 0.0f ? afEnterHalfWidth : 0.04f),
		  mfReleaseHalfWidth(afReleaseHalfWidth >= 0.0f ?
			afReleaseHalfWidth : 0.02f)
	{
		if(mfReleaseHalfWidth > mfEnterHalfWidth)
			mfReleaseHalfWidth = mfEnterHalfWidth;
		Reset();
	}

	void SetRearTouchId(long long alRearTouchId)
	{
		if(mlRearTouchId == alRearTouchId) return;
		mlRearTouchId = alRearTouchId;
		Reset();
	}

	bool FingerDown(long long alTouchId, long long alFingerId, float afX)
	{
		if(alTouchId != mlRearTouchId || !IsFinite(afX)) return false;

		cContact* pExisting = Find(alFingerId);
		if(pExisting)
		{
			pExisting->mSide = ResolveSide(pExisting->mSide, Clamp01(afX));
			return true;
		}

		for(int i = 0; i < kMaxContacts; ++i)
		{
			if(!mvContacts[i].mbActive)
			{
				mvContacts[i].mbActive = true;
				mvContacts[i].mlFingerId = alFingerId;
				mvContacts[i].mSide = ResolveSide(eSide_None, Clamp01(afX));
				return true;
			}
		}
		return false;
	}

	bool FingerMotion(long long alTouchId, long long alFingerId, float afX)
	{
		if(alTouchId != mlRearTouchId || !IsFinite(afX)) return false;
		cContact* pContact = Find(alFingerId);
		if(!pContact) return false;
		pContact->mSide = ResolveSide(pContact->mSide, Clamp01(afX));
		return true;
	}

	bool FingerUp(long long alTouchId, long long alFingerId)
	{
		if(alTouchId != mlRearTouchId) return false;
		cContact* pContact = Find(alFingerId);
		if(!pContact) return false;
		pContact->mbActive = false;
		pContact->mlFingerId = 0;
		pContact->mSide = eSide_None;
		return true;
	}

	float GetLean() const
	{
		bool bHasLeft = false;
		bool bHasRight = false;
		for(int i = 0; i < kMaxContacts; ++i)
		{
			if(!mvContacts[i].mbActive) continue;
			bHasLeft = bHasLeft || mvContacts[i].mSide == eSide_Left;
			bHasRight = bHasRight || mvContacts[i].mSide == eSide_Right;
		}
		if(bHasLeft == bHasRight) return 0.0f;
		return bHasLeft ? -1.0f : 1.0f;
	}

	int GetActiveContactCount() const
	{
		int lCount = 0;
		for(int i = 0; i < kMaxContacts; ++i)
			if(mvContacts[i].mbActive) ++lCount;
		return lCount;
	}

	long long GetRearTouchId() const { return mlRearTouchId; }

	void Reset()
	{
		for(int i = 0; i < kMaxContacts; ++i)
		{
			mvContacts[i].mbActive = false;
			mvContacts[i].mlFingerId = 0;
			mvContacts[i].mSide = eSide_None;
		}
	}

private:
	enum eSide
	{
		eSide_None,
		eSide_Left,
		eSide_Right
	};

	struct cContact
	{
		bool mbActive;
		long long mlFingerId;
		eSide mSide;
	};

	static bool IsFinite(float afValue)
	{
		return std::isfinite(static_cast<double>(afValue));
	}

	static float Clamp01(float afValue)
	{
		if(afValue < 0.0f) return 0.0f;
		if(afValue > 1.0f) return 1.0f;
		return afValue;
	}

	eSide ResolveSide(eSide aPrevious, float afX) const
	{
		const float fCenter = 0.5f;
		if(aPrevious == eSide_Left &&
			afX <= fCenter - mfReleaseHalfWidth)
			return eSide_Left;
		if(aPrevious == eSide_Right &&
			afX >= fCenter + mfReleaseHalfWidth)
			return eSide_Right;
		if(afX <= fCenter - mfEnterHalfWidth) return eSide_Left;
		if(afX >= fCenter + mfEnterHalfWidth) return eSide_Right;
		return eSide_None;
	}

	cContact* Find(long long alFingerId)
	{
		for(int i = 0; i < kMaxContacts; ++i)
			if(mvContacts[i].mbActive &&
				mvContacts[i].mlFingerId == alFingerId)
				return &mvContacts[i];
		return 0;
	}

	long long mlRearTouchId;
	float mfEnterHalfWidth;
	float mfReleaseHalfWidth;
	cContact mvContacts[kMaxContacts];
};

#endif // LUX_VITA_REAR_TOUCH_LEAN_POLICY_H
