// npcdata->Tile/STile were capped at 255, ExTile/FrozenTile could go past
// the last tile, and the draw/hit offsets could not be negative.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_npcdata_tile_offset_limits
{
	void run()
	{
		Test::Init();

		npcdata nd = Game->LoadNPCData(NPC_ARMOS);
		nd->Tile = 300;
		Test::AssertEqual(nd->Tile, 300, "npcdata->Tile");
		nd->STile = 400;
		Test::AssertEqual(nd->STile, 400, "npcdata->STile");
		nd->ExTile = 214747;
		Test::AssertEqual(nd->ExTile, MAX_TILES, "npcdata->ExTile");
		nd->DrawXOffset = -4;
		Test::AssertEqual(nd->DrawXOffset, -4, "npcdata->DrawXOffset");
		nd->HitYOffset = -3;
		Test::AssertEqual(nd->HitYOffset, -3, "npcdata->HitYOffset");

		Test::End();
	}
}
