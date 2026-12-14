// combodata->Tile and spritedata->Tile could be set past the last tile.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_tile_setters_past_last_tile
{
	void run()
	{
		Test::Init();

		combodata cd = Game->LoadComboData(1);
		int old_combo_tile = cd->Tile;
		cd->Tile = 214747;
		Test::AssertEqual(cd->Tile, MAX_TILES, "combodata->Tile");
		cd->Tile = old_combo_tile;

		spritedata sd = Game->LoadSpriteData(1);
		int old_sprite_tile = sd->Tile;
		sd->Tile = 214747;
		Test::AssertEqual(sd->Tile, MAX_TILES, "spritedata->Tile");
		sd->Tile = old_sprite_tile;

		Test::End();
	}
}
