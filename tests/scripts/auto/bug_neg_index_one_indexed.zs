// Regression test for negative indexing of 1-indexed internal arrays. The
// wrap-around formula reused the 0-indexed math (size + index) instead of
// (size + index + 1), so for a 1-indexed array (valid 1..size) index -1
// mapped to size-1 (the second-to-last element) instead of size (the last),
// and -size errored instead of mapping to 1. Screen->LayerOpacity is such a
// 1-indexed internal array (size 6).
//
// The mapdata FFC arrays (mapdata->FFCData[] etc.) are also 1-indexed and had
// the same off-by-one in their own negative index handling.

#include "auto/test_runner.zs"

generic script bug_neg_index_one_indexed
{
	void run()
	{
		Test::Init();

		// Give the first and last layers distinct values so the wrap target
		// is unambiguous.
		Screen->LayerOpacity[1] = 50;
		Screen->LayerOpacity[5] = 30;
		Screen->LayerOpacity[6] = 100;

		// -1 must wrap to the last element (6), not 5.
		Test::AssertEqual(Screen->LayerOpacity[-1], Screen->LayerOpacity[6]);
		// -6 must wrap to the first element (1).
		Test::AssertEqual(Screen->LayerOpacity[-6], Screen->LayerOpacity[1]);

		mapdata md = Game->LoadTempScreen(0);
		md->FFCData[1] = 11;
		md->FFCData[2] = 22;
		Test::AssertEqual(SizeOfArray(md->FFCData), 2);
		// -1 must wrap to the last FFC (2), not 1.
		Test::AssertEqual(md->FFCData[-1], 22);
		// -2 must wrap to the first FFC (1).
		Test::AssertEqual(md->FFCData[-2], 11);
		md->FFCData[-1] = 33;
		Test::AssertEqual(md->FFCData[2], 33);
		Test::AssertEqual(md->FFCData[1], 11);

		// mapdata->FFCPosState[] crashed on a negative index, because it
		// indexed the state with the unresolved index.
		mapdata md2 = Game->LoadMapData(1, 0x10);
		md2->FFCData[1] = 1;
		md2->FFCData[2] = 2;
		md2->FFCPosState[1] = 4;
		md2->FFCPosState[2] = 3;
		Test::AssertEqual(md2->FFCPosState[-1], 3);
		Test::AssertEqual(md2->FFCPosState[-2], 4);
		md2->FFCPosState[-1] = 5;
		Test::AssertEqual(md2->FFCPosState[2], 5);
		Test::AssertEqual(md2->FFCPosState[1], 4);

		Test::End();
	}
}
