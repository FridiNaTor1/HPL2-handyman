/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_POINTER_MODALITY_H
#define LUX_POINTER_MODALITY_H

class cLuxPointerModality
{
public:
	cLuxPointerModality() { Reset(); }

	void BeginPoll() { mbHadActivity = false; }
	void RecordTouch()
	{
		mbHadActivity = true;
		mbPhysicalMouse = false;
	}
	void RecordMouse(unsigned int alDevice, unsigned int alTouchMouseDevice)
	{
		mbHadActivity = true;
		mbPhysicalMouse = alDevice != alTouchMouseDevice;
	}
	void Reset()
	{
		mbHadActivity = false;
		mbPhysicalMouse = false;
	}

	bool HadActivity() const { return mbHadActivity; }
	bool UsesPhysicalMouse() const { return mbPhysicalMouse; }

private:
	bool mbHadActivity;
	bool mbPhysicalMouse;
};

#endif
