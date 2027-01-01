#include "std.zh"
#include "auto/test_runner.zs"

// Special screens (0x80 and up) have no saved state. Some things used the state of a screen of the
// next map instead: for screen 0x81, that of screen 0x01.
generic script bug_special_screen_state_next_map
{
	const int SCREEN = 0x81;
	const int OTHER_SCREEN = 0x80;

	void run()
	{
		Test::Init();

		int map = Game->LoadDMapData(Test::TestingDmap)->Map;
		setUpScreen(map, SCREEN);
		setUpScreen(map, OTHER_SCREEN);

		mapdata home = Game->LoadMapData(map, Game->CurScreen);
		mapdata next_map = Game->LoadMapData(map + 1, SCREEN - 0x80);
		next_map->GuyCount = 3;

		Player->Warp(Test::TestingDmap, SCREEN);
		Waitframes(3);
		Test::AssertEqual(Game->CurScreen, SCREEN, "screen");

		Screen->GuyCount = 5;
		Test::AssertEqual(next_map->GuyCount, 3, "enemy count of the next map");

		Screen->SetExDoor(DIR_UP, 2, true);
		Test::Assert(!next_map->GetExDoor(DIR_UP, 2), "door of the next map");
		Test::Assert(Screen->GetExDoor(DIR_UP, 2), "door");
		Test::Assert(home->GetExDoor(DIR_UP, 2), "door of the screen the player came from");

		// From one special screen to another.
		Player->WarpEx(WT_IWARP, Test::TestingDmap, OTHER_SCREEN, 120, 80, WARPEFFECT_NONE, 0, WARP_FLAG_DONT_RESET_DM_SCRIPT);
		Waitframes(3);
		Test::AssertEqual(Game->CurScreen, OTHER_SCREEN, "other screen");
		Screen->State[ST_ITEM] = true;
		Test::Assert(Screen->State[ST_ITEM], "state");
		Test::Assert(home->State[ST_ITEM], "state of the screen the player came from");
		Test::Assert(!next_map->State[ST_ITEM], "state of the next map");

		Test::End();
	}

	void setUpScreen(int map, int screen)
	{
		mapdata m = Game->LoadMapData(map, screen);
		m->Valid = 1;
		for (int i = 0; i < 176; i++)
		{
			m->ComboD[i] = 0;
			m->ComboF[i] = 0;
		}
		// The player leaves the screen right away if they arrive at its edge.
		for (int i = 0; i < 4; i++)
		{
			m->WarpReturnX[i] = 120;
			m->WarpReturnY[i] = 80;
		}
	}
}
