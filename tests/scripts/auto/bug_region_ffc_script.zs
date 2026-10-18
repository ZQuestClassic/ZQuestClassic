// Changing ffc->Script in a region:
// - for an FFC on another screen, it restarted the matching FFC on the
//   top-left screen instead.
// - the "an ffc can't change its own script" guard compared the running ffc's
//   region-wide id against the target ffc's index within its screen, so on
//   other region screens an ffc could change its own script, and one ffc could
//   be refused changing another's.
// - mapdata->FFCRunning[] had the same problem: clearing it for an FFC on
//   another screen restarted the matching FFC on the top-left screen.

#include "auto/test_runner.zs"

// Plain globals rather than arrays, so the test doesn't shift other tests' object ids.
int bug_region_ffc_script_starts_0;
int bug_region_ffc_script_starts_1;
ffc bug_region_ffc_script_ffc_1;
bool bug_region_ffc_script_other_started;
int bug_region_ffc_script_guard_other;
bool bug_region_ffc_script_guard_change_other;
ffc bug_region_ffc_script_guard_ffc_1;
int bug_region_ffc_script_guard_self_after;
int bug_region_ffc_script_guard_ffc_1_after;

ffc script bug_region_ffc_script_counting
{
	void run()
	{
		if (Screen->Index == 0)
			bug_region_ffc_script_starts_0++;
		else if (Screen->Index == 1)
		{
			bug_region_ffc_script_ffc_1 = this;
			bug_region_ffc_script_starts_1++;
		}
		while (true)
			Waitframe();
	}
}

ffc script bug_region_ffc_script_other
{
	void run()
	{
		bug_region_ffc_script_other_started = true;
		while (true)
			Waitframe();
	}
}

// An ffc script may not change its own Script, but may change other ffcs'.
ffc script bug_region_ffc_script_guard
{
	void run()
	{
		if (Screen->Index == 1)
		{
			bug_region_ffc_script_guard_ffc_1 = this;
			if (!bug_region_ffc_script_guard_change_other)
			{
				this->Script = bug_region_ffc_script_guard_other;
				bug_region_ffc_script_guard_self_after = this->Script;
			}
		}
		else if (Screen->Index == 0 && bug_region_ffc_script_guard_change_other)
		{
			Waitframe();
			bug_region_ffc_script_guard_ffc_1->Script = bug_region_ffc_script_guard_other;
			bug_region_ffc_script_guard_ffc_1_after = bug_region_ffc_script_guard_ffc_1->Script;
		}
		while (true)
			Waitframe();
	}
}

generic script bug_region_ffc_script
{
	void run()
	{
		Test::Init();

		restartsTheRightFFC();
		ownScriptGuard();

		Test::End();
	}

	void placeFFCs(int script_id)
	{
		int map = Game->LoadDMapData(Test::TestingDmap)->Map;
		for (int screen = 0; screen < 2; screen++)
		{
			mapdata scr = Game->LoadMapData(map, screen);
			scr->FFCData[1] = script_id ? 1 : 0;
			scr->FFCScript[1] = script_id;
		}
	}

	void restartsTheRightFFC()
	{
		int counting = Game->GetFFCScript("bug_region_ffc_script_counting");
		int other = Game->GetFFCScript("bug_region_ffc_script_other");
		Test::Assert(counting > 0 && other > 0, "could not find ffc scripts");
		placeFFCs(counting);

		Test::loadRegion(0, 2);
		Waitframes(2);
		Test::AssertEqual(bug_region_ffc_script_starts_0, 1, "screen 0 ffc should start once");
		Test::AssertEqual(bug_region_ffc_script_starts_1, 1, "screen 1 ffc should start once");

		Game->LoadTempScreen(0, 1)->FFCRunning[1] = false;
		Waitframes(2);
		Test::AssertEqual(bug_region_ffc_script_starts_0, 1, "clearing FFCRunning on screen 1 should not restart screen 0's ffc");
		Test::AssertEqual(bug_region_ffc_script_starts_1, 2, "clearing FFCRunning on screen 1 should restart its ffc");

		bug_region_ffc_script_ffc_1->Script = other;
		Waitframes(2);
		Test::AssertEqual(bug_region_ffc_script_starts_0, 1, "changing screen 1's ffc script should not restart screen 0's");
		Test::Assert(bug_region_ffc_script_other_started, "screen 1's ffc should run its new script");

		placeFFCs(0);
		Test::reset(0);
	}

	void ownScriptGuard()
	{
		int guard = Game->GetFFCScript("bug_region_ffc_script_guard");
		bug_region_ffc_script_guard_other = Game->GetFFCScript("bug_region_ffc_script_other");
		Test::Assert(guard > 0 && bug_region_ffc_script_guard_other > 0, "could not find ffc scripts");
		// First the screen 1 ffc tries to change its own script, then (in a fresh
		// load) the screen 0 ffc changes the screen 1 ffc's script.
		for (int pass = 0; pass < 2; pass++)
		{
			bug_region_ffc_script_guard_change_other = pass == 1;
			placeFFCs(guard);

			Test::loadRegion(0, 2);
			Waitframes(3);
			if (pass == 0)
				Test::AssertEqual(bug_region_ffc_script_guard_self_after, guard, "an ffc should not change its own script");
			else
				Test::AssertEqual(bug_region_ffc_script_guard_ffc_1_after, bug_region_ffc_script_guard_other, "an ffc should change another ffc's script");

			placeFFCs(0);
			Test::reset(0);
		}
	}
}
