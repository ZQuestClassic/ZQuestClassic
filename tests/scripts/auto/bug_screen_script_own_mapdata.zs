// A screen script can't change its own Script through Screen->Script, but it
// could through mapdata->Script, which reset it while it was running.

#include "auto/test_runner.zs"

// Plain globals rather than arrays, so the test doesn't shift other tests' object ids.
int bug_screen_script_own_mapdata_map;
int bug_screen_script_own_mapdata_other;
bool bug_screen_script_own_mapdata_change_stored;
int bug_screen_script_own_mapdata_starts;
int bug_screen_script_own_mapdata_self_after;
int bug_screen_script_own_mapdata_stored_after;

screendata script bug_screen_script_own_mapdata_guard
{
	void run()
	{
		bug_screen_script_own_mapdata_starts++;
		if (bug_screen_script_own_mapdata_change_stored)
		{
			// The stored screen, not the one in play: changing it doesn't touch this script.
			mapdata stored = Game->LoadMapData(bug_screen_script_own_mapdata_map, 0);
			stored->Script = bug_screen_script_own_mapdata_other;
			bug_screen_script_own_mapdata_stored_after = stored->Script;
		}
		else
		{
			mapdata self = Game->LoadTempScreen(0);
			self->Script = bug_screen_script_own_mapdata_other;
			bug_screen_script_own_mapdata_self_after = self->Script;
		}
		while (true)
			Waitframe();
	}
}

screendata script bug_screen_script_own_mapdata_idle
{
	void run()
	{
		while (true)
			Waitframe();
	}
}

generic script bug_screen_script_own_mapdata
{
	void run()
	{
		Test::Init();

		int guard = Game->GetScreenScript("bug_screen_script_own_mapdata_guard");
		bug_screen_script_own_mapdata_other = Game->GetScreenScript("bug_screen_script_own_mapdata_idle");
		Test::Assert(guard > 0 && bug_screen_script_own_mapdata_other > 0, "could not find screen scripts");

		int map = Game->LoadDMapData(Test::TestingDmap)->Map;
		bug_screen_script_own_mapdata_map = map;
		mapdata scr = Game->LoadMapData(map, 0);
		// First the screen 0 script tries to change its own script, then (in a fresh
		// load) the script of the stored screen.
		for (int pass = 0; pass < 2; pass++)
		{
			bug_screen_script_own_mapdata_change_stored = pass == 1;
			bug_screen_script_own_mapdata_starts = 0;
			scr->Script = guard;

			Test::reset(0);
			Waitframes(3);
			Test::AssertEqual(bug_screen_script_own_mapdata_starts, 1, "the screen script should start once");
			if (pass == 0)
				Test::AssertEqual(bug_screen_script_own_mapdata_self_after, guard, "a screen script should not change its own script");
			else
				Test::AssertEqual(bug_screen_script_own_mapdata_stored_after, bug_screen_script_own_mapdata_other, "a screen script should change the stored screen's script");

			scr->Script = 0;
			Test::reset(0);
		}

		Test::End();
	}
}
