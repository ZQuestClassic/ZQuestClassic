// Regression test for Graphics->SetTilePixel on a blank tile. Drawing skips
// tiles that are marked blank, and writing a pixel did not update that mark,
// so a tile built from nothing by a script was never drawn. Graphics->ClearTile
// did not update it either, which left a cleared tile marked as not blank.

#include "auto/test_runner.zs"

generic script bug_set_tile_pixel_blank_tile
{
	void run()
	{
		Test::Init();

		// A tile far past anything the quest uses, so it starts out blank.
		const int TILE = 200000;
		Test::AssertEqual(Graphics->GetTilePixel(TILE, 3, 4, 0), 0);

		Graphics->SetTilePixel(TILE, 3, 4, 5);
		Graphics->SetTilePixel(TILE, 12, 12, 6);
		Test::AssertEqual(Graphics->GetTilePixel(TILE, 3, 4, 0), 5);

		bitmap whole = Game->CreateBitmap(16, 16);
		whole->Clear(0);
		whole->FastTile(0, 0, 0, TILE, 0, OP_OPAQUE);
		// The bottom-right quarter, which holds the second pixel.
		bitmap quarter = Game->CreateBitmap(16, 16);
		quarter->Clear(0);
		quarter->DrawMiniTile(0, 0, 0, TILE, CORNER_BR, 0, OP_OPAQUE);
		Waitframe();

		Test::AssertEqual(whole->GetPixel(3, 4), 5);
		Test::AssertEqual(whole->GetPixel(12, 12), 6);
		Test::AssertEqual(whole->GetPixel(0, 0), 0);
		Test::AssertEqual(quarter->GetPixel(4, 4), 6);

		// Clearing the tile makes it blank again, and a later write still shows.
		ClearTile(TILE);
		Test::AssertEqual(Graphics->GetTilePixel(TILE, 3, 4, 0), 0);
		Graphics->SetTilePixel(TILE, 1, 1, 7);
		whole->Clear(0);
		whole->FastTile(0, 0, 0, TILE, 0, OP_OPAQUE);
		Waitframe();
		Test::AssertEqual(whole->GetPixel(1, 1), 7);
		Test::AssertEqual(whole->GetPixel(3, 4), 0);

		ClearTile(TILE);
		Test::End();
	}
}
