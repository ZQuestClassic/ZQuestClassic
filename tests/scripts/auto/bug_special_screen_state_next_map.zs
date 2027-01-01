#include "std.zh"
#include "auto/test_runner.zs"

// A cave (special screen 0x80 and up) has no saved state. Opening an ExDoor there opened the one of a
// screen of the next map instead: for screen 0x81, that of screen 0x01.
generic script bug_special_screen_state_next_map
{
	const int CMB_EXDOOR = 3140;
	const int CMB_WARP = 3143;
	const int SCREEN = 0x81;
	const int POS = 40;

	void run()
	{
		Test::Init();

		int map = Game->LoadDMapData(Test::TestingDmap)->Map;
		combodata cd = Game->LoadComboData(CMB_EXDOOR);
		cd->Type = CT_NONE;
		cd->Walk = 0;
		cd->TrigExDoorDir = DIR_UP;
		cd->TrigExDoorIndex = 2;
		cd = Game->LoadComboData(CMB_WARP);
		cd->Type = CT_AWARPA;
		cd->Walk = 0;

		mapdata home = Game->LoadMapData(map, Game->GetCurScreen());
		mapdata m = Game->LoadMapData(map, SCREEN);
		m->Valid = 1;
		for (int i = 0; i < 176; i += 1)
		{
			m->ComboD[i] = 0;
			m->ComboF[i] = 0;
		}
		m->ComboD[POS] = CMB_EXDOOR;
		// The player leaves the screen right away if they arrive at its edge.
		for (int i = 0; i < 4; i += 1)
		{
			m->WarpReturnX[i] = 120;
			m->WarpReturnY[i] = 80;
			home->WarpReturnX[i] = 120;
			home->WarpReturnY[i] = 80;
		}

		testLockedDoor(map);

		mapdata next_map = Game->LoadMapData(map + 1, SCREEN - 0x80);

		// A passageway always leads to screen 0x81.
		Screen->SetSideWarp(0, 0, Test::TestingDmap, WT_PASSAGE);
		Screen->ComboD[0] = CMB_WARP;
		for (int i = 0; i < 600 && Game->GetCurScreen() != SCREEN; i += 1)
			Waitframe();
		Waitframes(3);
		Test::AssertEqual(Game->GetCurScreen(), SCREEN, "screen");

		Screen->TriggerCombo(0, POS);
		Test::Assert(!next_map->GetExDoor(DIR_UP, 2), "door of the next map");
		Test::Assert(home->GetExDoor(DIR_UP, 2), "door of the screen the player came from");

		// Going through a walk-through wall.
		Game->LoadDMapData(Test::TestingDmap)->Type = DMAP_DUNGEON;
		Screen->Door[DIR_DOWN] = D_WALKTHRU;
		// The player has to push against it.
		Screen->ComboS[151] = 15;
		Screen->ComboS[152] = 15;
		Player->X = 120;
		Player->Y = 128;
		for (int i = 0; i < 120 && Player->Action != LA_SCROLLING; i += 1)
		{
			Player->Dir = DIR_DOWN;
			WaitTo(SCR_TIMING_POST_POLL_INPUT);
			Input->Button[CB_DOWN] = true;
			Waitframe();
		}
		Test::Assert(Player->Y > 128, "went through the wall");
		Test::Assert(!next_map->State[ST_DOORDOWN], "bottom door of the next map");

		Test::End();
	}

	void warpTo(int screen)
	{
		int warp[] = {WT_IWARP, Test::TestingDmap, screen, 120, 80, WARPEFFECT_NONE, 0, WARP_FLAG_DONT_RESET_DM_SCRIPT, DIR_UP};
		Player->WarpEx(warp);
		Waitframes(5);
		Test::AssertEqual(Game->GetCurScreen(), screen, "screen");
	}

	// If a warp leads directly to a special screen, its locked doors stay open after a visit.
	void testLockedDoor(int map)
	{
		dmapdata dmap = Game->LoadDMapData(Test::TestingDmap);
		int old_type = dmap->Type;
		dmap->Type = DMAP_DUNGEON;
		Game->LoadMapData(map, SCREEN)->Door[DIR_UP] = D_LOCKED;
		Game->Counter[CR_KEYS] = 1;

		warpTo(SCREEN);
		Test::AssertEqual(Screen->Door[DIR_UP], D_LOCKED, "door is locked");

		Player->X = 120;
		Player->Y = 32;
		for (int i = 0; i < 60 && Screen->Door[DIR_UP] == D_LOCKED; i += 1)
		{
			Player->Dir = DIR_UP;
			WaitTo(SCR_TIMING_POST_POLL_INPUT);
			Input->Button[CB_UP] = true;
			Waitframe();
		}
		Test::AssertEqual(Screen->Door[DIR_UP], D_UNLOCKED, "door is opened");
		Test::AssertEqual(Game->Counter[CR_KEYS], 0, "key is used");

		warpTo(0);
		warpTo(SCREEN);
		Test::AssertEqual(Screen->Door[DIR_UP], D_UNLOCKED, "door stays open");

		dmap->Type = old_type;
		warpTo(0);
	}
}
