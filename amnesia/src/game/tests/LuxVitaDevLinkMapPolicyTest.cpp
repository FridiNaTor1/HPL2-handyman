/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxVitaDevLinkMapPolicy.h"

#include <string>

#define CHECK(aCondition) do { if(!(aCondition)) return __LINE__; } while(false)

int main()
{
	CHECK(LuxIsSafeRelativeMapPath("01_old_archives.map"));
	CHECK(LuxIsSafeRelativeMapPath("maps/main/ch01/02_entrance_hall.MAP"));
	CHECK(LuxIsSafeRelativeMapPath("custom stories/Test Story/start.map"));

	CHECK(!LuxIsSafeRelativeMapPath(""));
	CHECK(!LuxIsSafeRelativeMapPath("map"));
	CHECK(!LuxIsSafeRelativeMapPath("/absolute.map"));
	CHECK(!LuxIsSafeRelativeMapPath("../escape.map"));
	CHECK(!LuxIsSafeRelativeMapPath("maps/../escape.map"));
	CHECK(!LuxIsSafeRelativeMapPath("maps/./map.map"));
	CHECK(!LuxIsSafeRelativeMapPath("maps//map.map"));
	CHECK(!LuxIsSafeRelativeMapPath("maps\\map.map"));
	CHECK(!LuxIsSafeRelativeMapPath("ux0:data/map.map"));
	CHECK(!LuxIsSafeRelativeMapPath("map.map\nRESTART"));
	CHECK(!LuxIsSafeRelativeMapPath(std::string("map") +
		static_cast<char>(0x80) + ".map"));
	CHECK(!LuxIsSafeRelativeMapPath(std::string(237u, 'a') + ".map"));

	cLuxVitaDevLinkMapRequest request;
	CHECK(LuxParseVitaDevLinkMapCommand("LOADMAP 01_old_archives.map",
		request));
	CHECK(request.mMode == eLuxVitaDevLinkMapMode_Normal);
	CHECK(request.msPath == "01_old_archives.map");

	CHECK(LuxParseVitaDevLinkMapCommand(
		"LOADMAP_FRESH maps/main/ch01/01_old_archives.map", request));
	CHECK(request.mMode == eLuxVitaDevLinkMapMode_Fresh);
	CHECK(request.msPath == "maps/main/ch01/01_old_archives.map");

	CHECK(!LuxParseVitaDevLinkMapCommand("LOADMAP_FRESH ../escape.map",
		request));
	CHECK(!LuxParseVitaDevLinkMapCommand("LOADMAP_FRESH ", request));
	CHECK(!LuxParseVitaDevLinkMapCommand("LOADMAP", request));
	CHECK(!LuxParseVitaDevLinkMapCommand("RESTART", request));

	return 0;
}
