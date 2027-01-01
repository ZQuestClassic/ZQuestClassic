#include "std.zh"
#include "auto/test_runner.zs"

// Screens that aren't part of the dmap have no D[]. They used the D[] of a screen of another dmap
// instead: for screen 0x81, that of screen 0x01 of the next dmap.
generic script bug_screen_d_other_dmap
{
	const int SCREEN = 0x81;

	void run()
	{
		Test::Init();

		int dmap = Test::TestingDmap;
		dmapdata dm = Game->LoadDMapData(dmap);
		int screen = Game->GetCurScreen();

		Screen->D[1] = 5;
		Test::AssertEqual(Screen->D[1], 5, "D[]");
		Test::AssertEqual(Game->GetDMapScreenD(dmap, screen, 1), 5, "D[] of the dmap");

		// A screen before the first one of the dmap.
		int type = dm->Type;
		int offset = dm->Offset;
		dm->Type = DMAP_DUNGEON;
		dm->Offset = 8;
		int previous = screen - 8 + 0x80;
		Game->SetDMapScreenD(dmap - 1, previous, 1, 6);
		Test::AssertEqual(Screen->D[1], 0, "D[] before the dmap");
		Screen->D[1] = 7;
		Test::AssertEqual(Game->GetDMapScreenD(dmap - 1, previous, 1), 6, "D[] of the previous dmap");
		dm->Type = type;
		dm->Offset = offset;

		// A special screen.
		mapdata m = Game->LoadMapData(dm->Map, SCREEN);
		m->Valid = 1;
		for (int i = 0; i < 4; i += 1)
		{
			m->WarpReturnX[i] = 120;
			m->WarpReturnY[i] = 80;
		}
		Game->SetDMapScreenD(dmap + 1, SCREEN - 0x80, 1, 8);
		Player->Warp(dmap, SCREEN);
		Waitframes(3);
		Test::AssertEqual(Game->GetCurScreen(), SCREEN, "screen");
		Test::AssertEqual(Screen->D[1], 0, "D[] of a special screen");
		Screen->D[1] = 9;
		Test::AssertEqual(Game->GetDMapScreenD(dmap + 1, SCREEN - 0x80, 1), 8, "D[] of the next dmap");

		Test::End();
	}
}
