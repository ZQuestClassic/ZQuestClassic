// messagedata Tile and PortraitTile clamped to one past the last tile.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_messagedata_tile_bounds
{
	void run()
	{
		Test::Init();

		messagedata md = Game->LoadMessageData(1);
		int old_tile = md->Tile;
		int old_portrait = md->PortraitTile;

		md->Tile = 214700;
		Test::AssertEqual(md->Tile, MAX_TILES, "messagedata->Tile");
		md->PortraitTile = 214700;
		Test::AssertEqual(md->PortraitTile, MAX_TILES, "messagedata->PortraitTile");

		md->Tile = old_tile;
		md->PortraitTile = old_portrait;

		Test::End();
	}
}
