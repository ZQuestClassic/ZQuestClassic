// A screen script can't change its own Script through Screen->Script, but it
// could through mapdata->Script, which restarted it while it was running.

#include "auto/test_runner.zs"

// Plain globals rather than arrays, so the test doesn't shift other tests' object ids.
int bug_screen_script_own_mapdata_other;
bool bug_screen_script_own_mapdata_change_other;
int bug_screen_script_own_mapdata_starts;
int bug_screen_script_own_mapdata_self_after;
int bug_screen_script_own_mapdata_other_after;

screendata script bug_screen_script_own_mapdata_guard
{
	void run()
	{
		bug_screen_script_own_mapdata_starts++;
		if (bug_screen_script_own_mapdata_change_other)
		{
			mapdata other = Game->LoadTempScreen(0, 1);
			other->Script = bug_screen_script_own_mapdata_other;
			bug_screen_script_own_mapdata_other_after = other->Script;
		}
		else
		{
			mapdata self = Game->LoadTempScreen(0, 0);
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
		mapdata scr = Game->LoadMapData(map, 0);
		// First the screen 0 script tries to change its own script, then (in a fresh
		// load) the script of screen 1 in the same region.
		for (int pass = 0; pass < 2; pass++)
		{
			bug_screen_script_own_mapdata_change_other = pass == 1;
			bug_screen_script_own_mapdata_starts = 0;
			scr->Script = guard;
			Game->LoadMapData(map, 1)->Script = 0;

			Test::loadRegion(0, 2);
			Waitframes(3);
			if (pass == 0)
			{
				Test::AssertEqual(bug_screen_script_own_mapdata_self_after, guard, "a screen script should not change its own script");
				Test::AssertEqual(bug_screen_script_own_mapdata_starts, 1, "the screen script should start once");
			}
			else
				Test::AssertEqual(bug_screen_script_own_mapdata_other_after, bug_screen_script_own_mapdata_other, "a screen script should change another screen's script");

			scr->Script = 0;
			Game->LoadMapData(map, 1)->Script = 0;
			Test::reset(0);
		}

		Test::End();
	}
}
