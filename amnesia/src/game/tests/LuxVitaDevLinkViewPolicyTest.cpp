/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxVitaDevLinkViewPolicy.h"

#include <cmath>
#include <string>

#define CHECK(aCondition) do { if(!(aCondition)) return __LINE__; } while(false)

int main()
{
	cLuxVitaDevLinkViewRequest request;
	CHECK(LuxParseVitaDevLinkViewCommand(
		"SETVIEW 54 -3.95 5.75 -1.5708 0", request));
	CHECK(std::fabs(request.mfFeetX - 54.0f) < 0.0001f);
	CHECK(std::fabs(request.mfFeetY + 3.95f) < 0.0001f);
	CHECK(std::fabs(request.mfYaw + 1.5708f) < 0.0001f);
	CHECK(!request.mbHasRollAndFOV);

	CHECK(LuxParseVitaDevLinkViewCommand(
		"SETVIEW 0.220236 0.0990528 -1.08751 -3.14159 0 0.125 1.1",
		request));
	CHECK(request.mbHasRollAndFOV);
	CHECK(std::fabs(request.mfRoll - 0.125f) < 0.0001f);
	CHECK(std::fabs(request.mfFOV - 1.1f) < 0.0001f);

	CHECK(!LuxParseVitaDevLinkViewCommand("SETVIEW", request));
	CHECK(!LuxParseVitaDevLinkViewCommand("SETVIEW 0 0 0 0", request));
	CHECK(!LuxParseVitaDevLinkViewCommand("SETVIEW 0 0 0 0 0 0", request));
	CHECK(!LuxParseVitaDevLinkViewCommand("SETVIEW 0 0 0 0 0 0 1 extra",
		request));
	CHECK(!LuxParseVitaDevLinkViewCommand("SETVIEW nan 0 0 0 0", request));
	CHECK(!LuxParseVitaDevLinkViewCommand("SETVIEW inf 0 0 0 0", request));
	CHECK(!LuxParseVitaDevLinkViewCommand("SETVIEW 0x1p0 0 0 0 0", request));
	CHECK(!LuxParseVitaDevLinkViewCommand("SETVIEW 1_0 0 0 0 0", request));
	CHECK(!LuxParseVitaDevLinkViewCommand("SETVIEW 1e100 0 0 0 0", request));
	CHECK(!LuxParseVitaDevLinkViewCommand("SETVIEW 10000.1 0 0 0 0", request));
	CHECK(!LuxParseVitaDevLinkViewCommand("SETVIEW 0 0 0 12.57 0", request));
	CHECK(!LuxParseVitaDevLinkViewCommand("SETVIEW 0 0 0 0 1.23", request));
	CHECK(!LuxParseVitaDevLinkViewCommand("SETVIEW 0 0 0 0 0 0 0.09", request));
	CHECK(!LuxParseVitaDevLinkViewCommand("SETVIEW 0 0 0 0 0 0 3.01", request));
	CHECK(!LuxParseVitaDevLinkViewCommand("SETVIEW 0\t0 0 0 0", request));
	CHECK(!LuxParseVitaDevLinkViewCommand("LOADMAP map.map", request));

	return 0;
}
