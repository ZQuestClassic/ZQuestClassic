#include "std.zh"
#include "auto/test_runner.zs"

// Bombing a door charted the room behind it too, before the player ever visited it, but only if the
// number of the dmap was one less than the number of its map.
generic script bug_bomb_door_charts_next_room
{
	const int DMAP = 0;
	const int SCREEN = 0x33;

	void run()
	{
		Test::Init();

		dmapdata dmap = Game->LoadDMapData(DMAP);
		// Maps count from 1, and dmaps from 0.
		Test::AssertEqual(dmap->Map, DMAP + 1, "the dmap number is one less than its map");

		Player->Warp(DMAP, SCREEN);
		Waitframe();

		bombDoor(dmap, DIR_UP, SCREEN - 0x10, ST_DOORDOWN, 120, 16);
		bombDoor(dmap, DIR_DOWN, SCREEN + 0x10, ST_DOORUP, 120, 144);
		bombDoor(dmap, DIR_LEFT, SCREEN - 1, ST_DOORRIGHT, 16, 80);
		bombDoor(dmap, DIR_RIGHT, SCREEN + 1, ST_DOORLEFT, 224, 80);

		Test::End();
	}

	void bombDoor(dmapdata dmap, int dir, int next_screen, int next_state, int x, int y)
	{
		Screen->Door[dir] = D_BOMB;
		dmap->Charted[SCREEN] = 0;

		lweapon blast = Screen->CreateLWeapon(LW_SCRIPT1);
		blast->Weapon = LW_BOMBBLAST;
		blast->X = x;
		blast->Y = y;
		Waitframes(5);
		Remove(blast);

		printf("dir %d\n", dir);
		Test::AssertEqual(Screen->Door[dir], D_BOMBED, "door is bombed");
		mapdata next = Game->LoadMapData(dmap->Map, next_screen);
		Test::Assert(next->State[next_state], "the other side of the door is open");
		Test::Assert(dmap->Charted[SCREEN] & CHRT_VISITED, "this room is charted");
		Test::AssertEqual(dmap->Charted[next_screen], 0, "the next room is not charted");
	}
}
