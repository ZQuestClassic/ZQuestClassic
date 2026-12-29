#include "std.zh"
#include "auto/test_runner.zs"

// On a dungeon dmap without permanent secrets, coming back to a solved light puzzle showed its
// targets lit but its secrets not triggered, and it couldn't be solved again.
int light_puzzle_special_state = 0; // 1: started, 2: done

namespace LightPuzzle
{
	const int CMB_SPOTLIGHT = 3120;
	const int CMB_TARGET = 3130; // The next combo is the lit version.
	const int CMB_DOOR = 3140;
	const int CMB_OPEN_DOOR = 3141;
	const int SCREEN = 1;
	const int EMPTY_SCREEN = 2;
	const int REGION_SCREEN_1 = 0x40;
	const int REGION_SCREEN_2 = 0x41;

	void enter(int screen)
	{
		// A warp out of a special screen only leaves the cave, so a second one is needed.
		for (int i = 0; i < 2; i++)
		{
			Player->Warp(Test::TestingDmap, EMPTY_SCREEN);
			Waitframes(90);
		}
		Player->Warp(Test::TestingDmap, screen);
		Waitframes(3);
	}

	void check(int screen, char32[] label, bool lit, bool open)
	{
		int target = Screen->ComboD[Test::pos(14, 2)];
		int door = Screen->ComboD[Test::pos(8, 8)];
		Test::AssertEqual(Game->CurScreen, screen, "screen");
		printf("%s: target %d, door %d, state %d\n", label, target, door, Screen->State[ST_LIGHTBEAM]);
		Test::AssertEqual(target, lit ? CMB_TARGET + 1 : CMB_TARGET, "target");
		Test::AssertEqual(door, open ? CMB_OPEN_DOOR : CMB_DOOR, "door");
	}

	// The player leaves the screen right away if they arrive at its edge.
	void placeReturnSquares(mapdata m)
	{
		for (int i = 0; i < 4; i++)
		{
			m->WarpReturnX[i] = 120;
			m->WarpReturnY[i] = 80;
		}
	}

	void setUpScreen(int screen)
	{
		mapdata m = Game->LoadMapData(Game->LoadDMapData(Test::TestingDmap)->Map, screen);
		m->Valid = 1;
		for (int i = 0; i < 176; i++)
		{
			m->ComboD[i] = 0;
			m->ComboF[i] = 0;
		}
		m->ComboD[Test::pos(14, 2)] = CMB_TARGET;
		m->ComboD[Test::pos(8, 8)] = CMB_DOOR;
		m->ComboF[Test::pos(8, 8)] = CF_SECRETS01;
		m->SecretCombo[SECCMB_SECRET01] = CMB_OPEN_DOOR;
		placeReturnSquares(m);
	}

	void checkPuzzle(int screen, bool perm_secrets)
	{
		printf("screen %d, permanent secrets: %d\n", screen, perm_secrets);
		Game->FFRules[qr_DUNGEON_DMAPS_PERM_SECRETS] = perm_secrets;
		// Special screens use the state of the screen the player came from.
		int state_screen = screen >= 0x80 ? EMPTY_SCREEN : screen;
		mapdata m = Game->LoadMapData(Game->LoadDMapData(Test::TestingDmap)->Map, state_screen);
		m->State[ST_SECRET] = false;
		m->State[ST_LIGHTBEAM] = false;

		enter(screen);
		check(screen, "start", false, false);

		Screen->ComboD[Test::pos(1, 2)] = CMB_SPOTLIGHT;
		Waitframes(3);
		check(screen, "solved", true, true);
		Screen->ComboD[Test::pos(1, 2)] = 0;
		Waitframes(3);
		check(screen, "solved, light off", true, true);

		enter(screen);
		// Secrets are never restored on special screens.
		bool restored = perm_secrets && screen < 0x80;
		check(screen, "came back", restored, restored);
		Test::Assert(m->State[ST_LIGHTBEAM], "scripts can still tell that it was solved");

		Screen->ComboD[Test::pos(1, 2)] = CMB_SPOTLIGHT;
		Waitframes(3);
		check(screen, "solved again", true, true);
		Screen->ComboD[Test::pos(1, 2)] = 0;
		Waitframes(3);
		check(screen, "solved again, light off", true, true);
	}

	// Scripts can light the targets, without triggering the secrets.
	void checkScriptState()
	{
		printf("state set by a script\n");
		Game->FFRules[qr_DUNGEON_DMAPS_PERM_SECRETS] = false;
		enter(SCREEN);
		check(SCREEN, "came back", false, false);
		Screen->State[ST_LIGHTBEAM] = true;
		Waitframes(3);
		check(SCREEN, "state set", true, false);
	}

	// The state carries over to another screen of the region, which already has it on the second visit.
	void checkCarryover()
	{
		int map = Game->LoadDMapData(Test::TestingDmap)->Map;
		mapdata m = Game->LoadMapData(map, REGION_SCREEN_1);
		m->RegionID = 1;
		m->NoCarryState[ST_LIGHTBEAM] = false;
		m->NextMap = map;
		m->NextScreen = REGION_SCREEN_2;
		Game->LoadMapData(map, REGION_SCREEN_2)->RegionID = 1;

		int target = Test::pos(14, 2);
		for (int visit = 1; visit <= 2; visit++)
		{
			enter(REGION_SCREEN_1);
			printf("carryover, visit %d\n", visit);
			mapdata other = Game->LoadTempScreen(0, REGION_SCREEN_2);
			Test::AssertEqual(other->ComboD[target], CMB_TARGET, "target of the other screen");
			Screen->State[ST_LIGHTBEAM] = true;
			Waitframes(3);
			Test::AssertEqual(Screen->ComboD[target], CMB_TARGET + 1, "target");
			Test::AssertEqual(other->ComboD[target], CMB_TARGET + 1, "target of the other screen");
		}
	}
}

// Leaving a special screen makes the test runner run the test again. This script isn't affected.
generic script light_puzzle_special_screen
{
	void run()
	{
		LightPuzzle::checkPuzzle(0x81, false);
		LightPuzzle::checkPuzzle(0x81, true);
		light_puzzle_special_state = 2;
	}
}

using namespace LightPuzzle;

generic script bug_dungeon_light_puzzle_stuck
{
	void waitForSpecialScreen()
	{
		while (light_puzzle_special_state != 2)
			Waitframe();
		Test::End();
	}

	void run()
	{
		if (light_puzzle_special_state > 0)
			waitForSpecialScreen();

		Test::Init();

		dmapdata dm = Game->LoadDMapData(Test::TestingDmap);
		dm->Type = (dm->Type & ~11b) | DMAP_DUNGEON;

		combodata spot = Test::setupCombo(CMB_SPOTLIGHT, CT_SPOTLIGHT);
		spot->Attributes[8] = DIR_RIGHT;
		Test::setupCombo(CMB_TARGET, CT_LIGHT_TARGET);
		Test::setupCombo(CMB_TARGET + 1, CT_LIGHT_TARGET)->Flags[0] = true;
		Test::setupCombo(CMB_DOOR, CT_NONE);
		Test::setupCombo(CMB_OPEN_DOOR, CT_NONE);

		setUpScreen(EMPTY_SCREEN);
		setUpScreen(SCREEN);
		setUpScreen(REGION_SCREEN_1);
		setUpScreen(REGION_SCREEN_2);
		setUpScreen(0x81);

		checkPuzzle(SCREEN, false);
		checkPuzzle(SCREEN, true);
		checkScriptState();
		checkCarryover();

		light_puzzle_special_state = 1;
		Game->LoadGenericData(Game->GetGenericScript("light_puzzle_special_screen"))->Running = true;
		waitForSpecialScreen();
	}
}
