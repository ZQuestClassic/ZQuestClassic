#include "std.zh"
#include "auto/test_runner.zs"

// The player got stuck inside the far wall when going through a bombed door or a walk-through wall
// between two screens of a scrolling region. The tiles of both are solid: the player is walked
// through them, but was only walked through the half on the first screen.
generic script bug_region_doorway_stuck
{
	// The middle of a 3x3 region.
	const int SCREEN = 0x11;
	const int SOLID_COMBO = 1;
	const int SLOW_COMBO = 2;

	void run()
	{
		Test::Init();

		Test::AssertEqual(Game->LoadComboData(SOLID_COMBO)->Walk & 1111b, 1111b, "combo is solid");
		combodata slow = Game->LoadComboData(SLOW_COMBO);
		slow->Type = CT_WALKSLOW;
		slow->Walk = 1111b;
		Game->LoadDMapData(Test::TestingDmap)->Type = DMAP_DUNGEON;

		printf("bombed\n");
		loadDoors(D_BOMBED, D_BOMBED, SOLID_COMBO);
		testMovements(32, true);
		testCharging();

		printf("walk-through\n");
		loadDoors(D_WALKTHRU, D_WALKTHRU, SOLID_COMBO);
		testDirections(32);

		printf("walk-through, slow\n");
		loadDoors(D_WALKTHRU, D_WALKTHRU, SLOW_COMBO);
		testMovements(32, false);

		// How far the player walks in depends on the door they come out of.
		printf("bombed to open\n");
		loadDoors(D_BOMBED, D_OPEN, 0);
		testDirections(16);

		printf("bombed to none\n");
		loadDoors(D_BOMBED, D_NONE, 0);
		testDirections(0);

		// Doors do nothing on a screen that isn't part of the dungeon.
		printf("bombed to interior\n");
		int map = Game->LoadDMapData(Test::TestingDmap)->Map;
		for (int dir = 0; dir < 4; dir += 1)
			Game->LoadMapData(map, screenInDir(dir))->Flag[SFL_INTERIOR] = true;
		loadDoors(D_BOMBED, D_WALL, 0);
		testDirections(0);

		Test::End();
	}

	void loadDoors(int near_door, int far_door, int combo)
	{
		int map = Game->LoadDMapData(Test::TestingDmap)->Map;
		for (int dir = 0; dir < 4; dir += 1)
		{
			setDoor(Game->LoadMapData(map, SCREEN), dir, near_door, combo);
			setDoor(Game->LoadMapData(map, screenInDir(dir)), OppositeDir(dir), far_door, combo);
		}

		// Leave the region first, so that it loads again.
		Hero->WarpEx(WT_IWARP, Test::TestingDmap, 0x77, 120, 80, WARPEFFECT_NONE, 0, WARP_FLAG_DONT_RESET_DM_SCRIPT);
		Waitframes(3);
		Test::loadRegion(0, 3);
	}

	void setDoor(mapdata scr, int dir, int door, int combo)
	{
		scr->Door[dir] = door;
		if (!combo)
			return;

		int positions[] = {
			7, 8, 23, 24, 0, 0,
			151, 152, 167, 168, 0, 0,
			64, 65, 80, 81, 96, 97,
			78, 79, 94, 95, 110, 111
		};
		for (int i = 0; i < (dir < DIR_LEFT ? 4 : 6); i += 1)
			scr->ComboD[positions[dir * 6 + i]] = combo;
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

	void setMovement(bool diagonal, bool new_movement, bool newer_movement)
	{
		Game->FFRules[qr_LTTPWALK] = diagonal;
		Game->FFRules[qr_NEW_HERO_MOVEMENT] = new_movement;
		Game->FFRules[qr_NEW_HERO_MOVEMENT2] = newer_movement;
		printf("diagonal %d, new %d, newer %d\n", diagonal, new_movement, newer_movement);
	}

	// Goes through every door with each way of moving, or only through one door with each.
	void testMovements(int depth, bool every_direction)
	{
		for (int i = 0; i < 7; i += 1)
		{
			bool diagonal = i >= 3 && i < 6;
			setMovement(diagonal, i % 3 == 1, i % 3 == 2);
			// The last one is the first again, but with this rule.
			Game->FFRules[qr_DISABLE_4WAY_GRIDLOCK] = i == 6;

			if (every_direction)
				testDirections(depth);
			else
				testDirection(i % 4, depth);
		}

		Game->FFRules[qr_DISABLE_4WAY_GRIDLOCK] = false;
	}

	void testDirections(int depth)
	{
		for (int dir = 0; dir < 4; dir += 1)
			testDirection(dir, depth);
	}

	void testDirection(int dir, int depth)
	{
		placeInFrontOf(dir);
		goThrough(dir, false);

		// The player lands where scrolling to the screen would have left them.
		int x = 256 + 120;
		int y = 176 + 80;
		switch (dir)
		{
			case DIR_UP: y = 160 - depth; break;
			case DIR_DOWN: y = 352 + depth; break;
			case DIR_LEFT: x = 240 - depth; break;
			case DIR_RIGHT: x = 512 + depth; break;
		}
		printf("dir %d: %d,%d\n", dir, Hero->X, Hero->Y);
		Test::AssertEqual(Hero->X, x, "x after the door");
		Test::AssertEqual(Hero->Y, y, "y after the door");
	}

	// Charging the sword while going through a door left the player unable to use it again.
	void testCharging()
	{
		printf("charging\n");
		Hero->Item[I_SWORD1] = true;
		Hero->Item[I_SPINSCROLL1] = true;
		Hero->ItemB = I_SWORD1;

		placeInFrontOf(DIR_UP);
		Hero->Y += 48;
		for (int i = 0; i < 100; i += 1)
			hold(-1, true, i == 0);
		Test::AssertEqual(Hero->Action, LA_CHARGING, "charging the sword");
		goThrough(DIR_UP, true);
		Waitframes(30);

		for (int i = 0; i < 5; i += 1)
			hold(-1, true, i == 0);
		Test::AssertEqual(Hero->Action, LA_ATTACKING, "the sword still works");
		Waitframes(30);

		Hero->Item[I_SPINSCROLL1] = false;
	}

	void placeInFrontOf(int dir)
	{
		Hero->X = 256 + (dir == DIR_LEFT ? 32 : dir == DIR_RIGHT ? 208 : 120);
		Hero->Y = 176 + (dir == DIR_UP ? 32 : dir == DIR_DOWN ? 128 : 80);
		Waitframes(2);
	}

	// Only holds the direction until the player is on the other screen, so that they have to be
	// walked the rest of the way.
	void goThrough(int dir, bool hold_sword)
	{
		for (int i = 0; i < 180 && isOnMiddleScreen(); i += 1)
			hold(dir, hold_sword, false);
		Waitframes(5);
		Test::AssertEqual(Game->HeroScreen, screenInDir(dir), "player is on the other screen");
	}

	// Game->HeroScreen only changes the frame after.
	bool isOnMiddleScreen()
	{
		int x = Hero->X + 8 - 256;
		int y = Hero->Y + 8 - 176;
		return x >= 0 && x < 256 && y >= 0 && y < 176;
	}

	// Holds buttons for one frame.
	void hold(int dir, bool sword, bool press_sword)
	{
		// Input is polled right before this timing, so this write is what the player sees.
		WaitTo(SCR_TIMING_POST_POLL_INPUT);
		// The buttons are in the same order as the directions.
		if (dir != -1)
			Input->Button[CB_UP + dir] = true;
		Input->Button[CB_B] = sword;
		Input->Press[CB_B] = press_sword;
		Waitframe();
	}
}
