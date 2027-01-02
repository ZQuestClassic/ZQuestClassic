#include "std.zh"
#include "auto/test_runner.zs"

// Bombing open a door between two screens of a scrolling region only opened the side of the door
// that was bombed. The other side stayed a wall until the region was loaded again.
generic script bug_region_bomb_door_far_side
{
	// The middle of a 3x3 region.
	const int SCREEN = 0x11;

	void run()
	{
		Test::Init();

		Game->LoadDMapData(Test::TestingDmap)->Type = DMAP_DUNGEON;
		int map = Game->LoadDMapData(Test::TestingDmap)->Map;
		for (int dir = 0; dir < 4; dir += 1)
		{
			Game->LoadMapData(map, SCREEN)->Door[dir] = D_BOMB;
			Game->LoadMapData(map, screenInDir(dir))->Door[OppositeDir(dir)] = D_BOMB;
		}
		Test::loadRegion(0, 3);

		bombDoor(DIR_UP, 120, 16);
		bombDoor(DIR_DOWN, 120, 144);
		bombDoor(DIR_LEFT, 16, 80);
		bombDoor(DIR_RIGHT, 224, 80);

		Test::End();
	}

	int screenInDir(int dir)
	{
		switch (dir)
		{
			case DIR_UP: return SCREEN - 0x10;
			case DIR_DOWN: return SCREEN + 0x10;
			case DIR_LEFT: return SCREEN - 1;
		}
		return SCREEN + 1;
	}

	void bombDoor(int dir, int x, int y)
	{
		mapdata near = Game->LoadTempScreen(0, SCREEN);
		mapdata far = Game->LoadTempScreen(0, screenInDir(dir));
		int far_side = OppositeDir(dir);
		int far_pos = far_side == DIR_UP ? 7 : far_side == DIR_DOWN ? 151 : far_side == DIR_LEFT ? 81 : 94;
		int far_combo = far->ComboD[far_pos];

		printf("dir %d\n", dir);
		Test::AssertEqual(near->Door[dir], D_BOMB, "near side starts as a wall");
		Test::AssertEqual(far->Door[far_side], D_BOMB, "far side starts as a wall");

		lweapon blast = Screen->CreateLWeapon(LW_SCRIPT1);
		blast->Weapon = LW_BOMBBLAST;
		blast->X = 256 + x;
		blast->Y = 176 + y;
		Waitframes(5);
		Remove(blast);

		Test::AssertEqual(near->Door[dir], D_BOMBED, "near side is bombed");
		Test::AssertEqual(far->Door[far_side], D_BOMBED, "far side is bombed");
		Test::Assert(far->ComboD[far_pos] != far_combo, "the combos of the far side changed");
	}
}
