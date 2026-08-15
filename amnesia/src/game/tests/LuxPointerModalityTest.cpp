/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxPointerModality.h"

#include <iostream>

int main()
{
	const unsigned int lTouchMouseDevice = ~0u;
	cLuxPointerModality modality;
	if(modality.HadActivity() || modality.UsesPhysicalMouse())
		return 1;

	modality.RecordMouse(3, lTouchMouseDevice);
	if(!modality.HadActivity() || !modality.UsesPhysicalMouse())
		return 1;

	modality.BeginPoll();
	if(modality.HadActivity() || !modality.UsesPhysicalMouse())
		return 1;

	modality.RecordMouse(lTouchMouseDevice, lTouchMouseDevice);
	if(!modality.HadActivity() || modality.UsesPhysicalMouse())
		return 1;

	modality.RecordMouse(9, lTouchMouseDevice);
	modality.RecordTouch();
	if(!modality.HadActivity() || modality.UsesPhysicalMouse())
		return 1;

	modality.Reset();
	if(modality.HadActivity() || modality.UsesPhysicalMouse())
		return 1;

	std::cout << "Pointer modality tests passed\n";
	return 0;
}
