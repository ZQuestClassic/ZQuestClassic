#include "std.zh"
#include "auto/test_runner.zs"

// Scripts that gave a screen that its map doesn't have, or one without the thing asked for, got that
// of a screen of another map.
generic script bug_script_screens_of_other_maps
{
	const int COLOR = 0x21;
	const int TILE = 1000;
	const int COMBO = 65000;

	void run()
	{
		Test::Init();

		int map = Game->LoadDMapData(Test::TestingDmap)->Map;

		// The state of special screens: that of 0x81 was the one of screen 0x01 of the next map.
		Game->SetScreenState(map + 1, 0x01, ST_ITEM, true);
		Test::Assert(Game->GetScreenState(map + 1, 0x01, ST_ITEM), "state");
		Test::Assert(!Game->GetScreenState(map, 0x81, ST_ITEM), "state of a special screen");
		Game->SetScreenState(map, 0x81, ST_ITEM, false);
		Test::Assert(Game->GetScreenState(map + 1, 0x01, ST_ITEM), "state of the next map");

		// The D[] of special screens.
		mapdata special = Game->LoadMapData(map, 0x81);
		mapdata next_map = Game->LoadMapData(map + 1, 0x01);
		next_map->D[1] = 5;
		Test::AssertEqual(next_map->D[1], 5, "D[]");
		Test::AssertEqual(SizeOfArray(special->D), 0, "size of the D[] of a special screen");
		special->D[1] = 6;
		Test::AssertEqual(next_map->D[1], 5, "D[] of the next map");

		// Drawing screen 0x88 drew screen 0x00 of the next map.
		bitmap source = new bitmap(16, 16);
		source->ClearToColor(0, COLOR);
		source->WriteTile(0, 0, 0, TILE);
		Waitframe();

		Game->LoadComboData(COMBO)->Tile = TILE;
		mapdata m = Game->LoadMapData(map + 1, 0x00);
		m->Valid = 1;
		m->ComboD[0] = COMBO;

		bitmap valid = new bitmap(256, 176);
		valid->DrawScreen(0, map + 1, 0x00, 0, 0, 0);
		bitmap screen = new bitmap(256, 176);
		screen->DrawScreen(0, map, 0x88, 0, 0, 0);
		bitmap layer = new bitmap(256, 176);
		layer->DrawLayer(0, map, 0x88, 0, 0, 0, 0, OP_OPAQUE);
		Waitframe();

		Test::AssertEqual(valid->GetPixel(8, 8), COLOR, "screen of the next map");
		Test::AssertEqual(screen->GetPixel(8, 8), 0, "DrawScreen");
		Test::AssertEqual(layer->GetPixel(8, 8), 0, "DrawLayer");

		Test::End();
	}
}
