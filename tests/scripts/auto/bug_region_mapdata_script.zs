// In a region, setting mapdata->Script on a temp screen restarted the screen
// script of the screen the running script is on, rather than of the mapdata's
// screen (or none, for a layer).

#include "auto/test_runner.zs"

// How many times the screen script started on screens 0 and 1.
int bug_region_mapdata_script_starts_0;
int bug_region_mapdata_script_starts_1;
bool bug_region_mapdata_script_other_started;

screendata script bug_region_mapdata_script_counting
{
	void run()
	{
		if (Screen->Index == 0)
			bug_region_mapdata_script_starts_0++;
		else if (Screen->Index == 1)
			bug_region_mapdata_script_starts_1++;
		while (true)
			Waitframe();
	}
}

screendata script bug_region_mapdata_script_other
{
	void run()
	{
		bug_region_mapdata_script_other_started = true;
		while (true)
			Waitframe();
	}
}

generic script bug_region_mapdata_script
{
	void run()
	{
		Test::Init();

		int counting = Game->GetScreenScript("bug_region_mapdata_script_counting");
		int other = Game->GetScreenScript("bug_region_mapdata_script_other");
		Test::Assert(counting > 0 && other > 0, "could not find screen scripts");

		Test::loadRegion(0, 2);
		Game->LoadTempScreen(0, 0)->Script = counting;
		Game->LoadTempScreen(0, 1)->Script = counting;
		Waitframes(2);
		Test::AssertEqual(bug_region_mapdata_script_starts_0, 1, "screen 0 script should start once");
		Test::AssertEqual(bug_region_mapdata_script_starts_1, 1, "screen 1 script should start once");

		// This script runs on screen 0. Reassigning screen 1's script restarts only that one.
		Game->LoadTempScreen(0, 1)->Script = counting;
		Waitframes(2);
		Test::AssertEqual(bug_region_mapdata_script_starts_0, 1, "screen 0 is untouched");
		Test::AssertEqual(bug_region_mapdata_script_starts_1, 2, "screen 1 restarts");

		// Layers don't run screen scripts, so nothing restarts.
		Game->LoadTempScreen(1, 0)->Script = 0;
		Waitframes(2);
		Test::AssertEqual(bug_region_mapdata_script_starts_0, 1, "a layer doesn't restart screen 0");
		Test::AssertEqual(bug_region_mapdata_script_starts_1, 2, "a layer doesn't restart screen 1");

		Game->LoadTempScreen(0, 1)->Script = other;
		Waitframes(2);
		Test::AssertEqual(bug_region_mapdata_script_starts_0, 1, "changing screen 1's script should not restart screen 0's");
		Test::Assert(bug_region_mapdata_script_other_started, "screen 1 should run its new script");

		Game->LoadTempScreen(0, 0)->Script = 0;
		Game->LoadTempScreen(0, 1)->Script = 0;
		Test::reset(0);

		Test::End();
	}
}
