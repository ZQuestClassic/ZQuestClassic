#include "std.zh"
#include "auto/test_runner.zs"

// A locked door in a cave was locked again on every visit, and used another key.
generic script bug_cave_locked_door
{
	const int CMB_WARP = 3143;
	const int SCREEN = 0x81;

	void run()
	{
		Test::Init();

		dmapdata dmap = Game->LoadDMapData(Test::TestingDmap);
		dmap->Type = DMAP_DUNGEON;
		combodata cd = Game->LoadComboData(CMB_WARP);
		cd->Type = CT_AWARPA;
		cd->Walk = 0;

		mapdata m = Game->LoadMapData(dmap->Map, SCREEN);
		m->Valid = 1;
		for (int i = 0; i < 176; i += 1)
		{
			m->ComboD[i] = 0;
			m->ComboF[i] = 0;
		}
		m->Door[DIR_UP] = D_LOCKED;
		// The player leaves the screen right away if they arrive at its edge.
		for (int i = 0; i < 4; i += 1)
		{
			m->WarpReturnX[i] = 120;
			m->WarpReturnY[i] = 80;
		}

		Game->Counter[CR_KEYS] = 1;
		enterCave();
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

		int warp[] = {WT_IWARP, Test::TestingDmap, 0, 120, 80, WARPEFFECT_NONE, 0, WARP_FLAG_DONT_RESET_DM_SCRIPT, DIR_UP};
		Player->WarpEx(warp);
		Waitframes(5);
		Test::AssertEqual(Game->GetCurScreen(), 0, "screen outside");

		enterCave();
		Test::AssertEqual(Screen->Door[DIR_UP], D_UNLOCKED, "door stays open");

		Test::End();
	}

	void enterCave()
	{
		// A passageway always leads to screen 0x81.
		Screen->SetSideWarp(0, 0, Test::TestingDmap, WT_PASSAGE);
		Screen->ComboD[0] = CMB_WARP;
		for (int i = 0; i < 600 && Game->GetCurScreen() != SCREEN; i += 1)
			Waitframe();
		Waitframes(3);
		Test::AssertEqual(Game->GetCurScreen(), SCREEN, "screen");
	}
}
