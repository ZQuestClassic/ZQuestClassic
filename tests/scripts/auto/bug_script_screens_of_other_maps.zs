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

		// Drawing screen 0x88 drew screen 0x00 of the next map.
		bitmap source = Game->CreateBitmap(16, 16);
		source->ClearToColor(0, COLOR);
		source->WriteTile(0, 0, 0, TILE);
		Waitframe();

		Game->LoadComboData(COMBO)->Tile = TILE;
		mapdata m = Game->LoadMapData(map + 1, 0x00);
		m->Valid = 1;
		m->ComboD[0] = COMBO;

		bitmap valid = Game->CreateBitmap(256, 176);
		valid->DrawScreen(0, map + 1, 0x00, 0, 0, 0);
		bitmap screen = Game->CreateBitmap(256, 176);
		screen->DrawScreen(0, map, 0x88, 0, 0, 0);
		bitmap layer = Game->CreateBitmap(256, 176);
		layer->DrawLayer(0, map, 0x88, 0, 0, 0, 0, OP_OPAQUE);
		Waitframe();

		Test::AssertEqual(valid->GetPixel(8, 8), COLOR, "screen of the next map");
		Test::AssertEqual(screen->GetPixel(8, 8), 0, "DrawScreen");
		Test::AssertEqual(layer->GetPixel(8, 8), 0, "DrawLayer");

		Test::End();
	}
}
