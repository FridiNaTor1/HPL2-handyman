/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxSaveHeaderPolicy.h"

#include <cstdlib>
#include <iostream>
#include <string>

namespace
{
	int gFailures = 0;

	void Check(bool abCondition, const char* apMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << apMessage << '\n';
		++gFailures;
	}

	bool Parse(const std::string& asXml, const std::string& asFolder,
		const std::string& asFile)
	{
		cLuxSaveMapHeader header;
		return LuxSaveHeaderPolicy::ParseMapHeaderPrefix(asXml, header) &&
			header.msMapFolder == asFolder && header.msMapFile == asFile;
	}

	void TestStreamedSavePrefix()
	{
		const std::string sPrefix =
			"<SaveGame>\n"
			"  <class type=\"cLuxSaveGame_SaveData\" name=\"\">\n"
			"    <var type=\"1\" name=\"mbHardmode\" val=\"false\" />\n"
			"    <var type=\"4\" name=\"msMapFolder\" val=\"maps/\" />\n"
			"    <class type=\"cLuxSavedMap\" name=\"mMap\">\n"
			"      <var type=\"4\" name=\"msFileName\" "
			"val=\"maps/02_Consumption.map\" />\n";
		Check(Parse(sPrefix, "maps/", "maps/02_Consumption.map"),
			"streamed Vita save prefix exposes its destination map");
	}

	void TestFormattingAndEntities()
	{
		const std::string sPrefix = std::string("\xef\xbb\xbf") +
			"<?xml version='1.0'?>\n<!-- bounded header -->\n"
			"<SaveGame><class name='' type='cLuxSaveGame_SaveData'>"
			"<var val='custom_stories/A&amp;B/' name='msMapFolder' type='4'/>"
			"<class name='ignored' type='FutureData'><var type='4' "
			"name='msFileName' val='wrong.map'/></class>"
			"<class name='mMap' type='cLuxSavedMap'>"
			"<var val='maps/Room_&#x32;&apos;s.map' type='4' "
			"name='msFileName'/></class></class></SaveGame>";
		Check(Parse(sPrefix, "custom_stories/A&B/", "maps/Room_2's.map"),
			"attribute order, quotes, comments, BOM, and XML entities are supported");
	}

	void TestResidentMapIdentity()
	{
		cLuxSaveMapHeader header;
		header.msMapFolder = "custom_stories/first/maps/";
		header.msMapFile =
			"custom_stories/first/maps/shared_name.map";
		Check(LuxSaveHeaderPolicy::MatchesResidentMap(header,
			"custom_stories/first/maps/",
			"custom_stories/first/maps/shared_name.map"),
			"the exact resident folder and file reuse the current map");
		Check(!LuxSaveHeaderPolicy::MatchesResidentMap(header,
			"custom_stories/second/maps/",
			"custom_stories/second/maps/shared_name.map"),
			"duplicate custom-story map basenames never alias");
		Check(!LuxSaveHeaderPolicy::MatchesResidentMap(header,
			"custom_stories/first/maps/", "shared_name.map"),
			"a bare filename cannot alias the stored qualified map");
		Check(!LuxSaveHeaderPolicy::MatchesResidentMap(header,
			"custom_stories/first/maps",
			"custom_stories/first/maps/shared_name.map"),
			"folder spelling changes fail closed");
		Check(!LuxSaveHeaderPolicy::MatchesResidentMap(header,
			"custom_stories\\first\\maps\\",
			"custom_stories\\first\\maps\\shared_name.map"),
			"separator changes fail closed");
		Check(!LuxSaveHeaderPolicy::MatchesResidentMap(header,
			"CUSTOM_STORIES/first/maps/",
			"custom_stories/first/maps/shared_name.map"),
			"case changes fail closed");
		Check(!LuxSaveHeaderPolicy::MatchesResidentMap(header, "", ""),
			"an absent resident identity never selects reuse");
	}

	void TestMalformedPrefixes()
	{
		const char* malformed[] = {
			"",
			"<Wrong><class type='cLuxSaveGame_SaveData'>"
				"<var type='4' name='msMapFolder' val='maps/'/>"
				"<class type='cLuxSavedMap' name='mMap'>"
				"<var type='4' name='msFileName' val='maps/a.map'/>",
			"<SaveGame><class type='Wrong'>",
			"<SaveGame><class type='cLuxSaveGame_SaveData'>"
				"<var type='4' name='msMapFolder' val=''/>"
				"<class type='cLuxSavedMap' name='mMap'>"
				"<var type='4' name='msFileName' val='maps/a.map'/>",
			"<SaveGame><class type='cLuxSaveGame_SaveData'>"
				"<var type='3' name='msMapFolder' val='maps/'/>"
				"<class type='cLuxSavedMap' name='mMap'>"
				"<var type='4' name='msFileName' val='maps/a.map'/>",
			"<SaveGame><class type='cLuxSaveGame_SaveData'>"
				"<var type='4' name='msMapFolder' val='maps/'/>"
				"<class type='Wrong' name='mMap'>"
				"<var type='4' name='msFileName' val='maps/a.map'/>",
			"<SaveGame><class type='cLuxSaveGame_SaveData'>"
				"<var type='4' name='msMapFolder' val='maps/'/>"
				"<class type='cLuxSavedMap' name='mMap'>"
				"<var type='4' name='msFileName' val=''/>",
			"<SaveGame><class type='cLuxSaveGame_SaveData'>"
				"<var type='4' name='msMapFolder' val='maps/'/>"
				"<class type='cLuxSavedMap' name='mMap'>"
				"<var type='4' name='msFileName' val='maps/a&amp'/>",
			"<SaveGame><class type='cLuxSaveGame_SaveData'>"
				"<var type='4' name='msMapFolder' val='maps/'/>"
				"<class type='cLuxSavedMap' name='mMap'>"
				"<var type='4' name='msFileName' val='maps/a.map'",
			"<SaveGame><class type='cLuxSaveGame_SaveData'>"
				"<var type='4' name='msMapFolder' val='maps/'/>"
				"<class type='cLuxSavedMap' name='mMap'>"
				"<var type='4' name='msFileName' val='maps/not-a-map.txt'/>"
		};

		for(size_t i = 0; i < sizeof(malformed) / sizeof(malformed[0]); ++i)
		{
			cLuxSaveMapHeader header;
			Check(!LuxSaveHeaderPolicy::ParseMapHeaderPrefix(malformed[i], header),
				"malformed or incomplete save prefix is rejected");
			Check(header.msMapFolder.empty() && header.msMapFile.empty(),
				"failed preflight does not publish a partial map identity");
		}

		std::string sOversized(LuxSaveHeaderPolicy::kMaxPrefixBytes + 1, ' ');
		cLuxSaveMapHeader header;
		Check(!LuxSaveHeaderPolicy::ParseMapHeaderPrefix(sOversized, header),
			"preflight memory is bounded to the documented prefix size");
	}
}

int main()
{
	TestStreamedSavePrefix();
	TestFormattingAndEntities();
	TestResidentMapIdentity();
	TestMalformedPrefixes();
	if(gFailures != 0)
	{
		std::cerr << gFailures << " save-header policy test(s) failed\n";
		return EXIT_FAILURE;
	}

	std::cout << "Save-header policy tests passed\n";
	return EXIT_SUCCESS;
}
