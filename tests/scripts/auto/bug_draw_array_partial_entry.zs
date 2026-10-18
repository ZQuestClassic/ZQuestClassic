// Screen->PutPixels/Lines/DrawTiles/DrawCombos read their arrays in sets of
// 4/10/5/5 values. An array that ended partway through a set made the
// renderer read past the end of its copy of the array, which threw an
// uncaught exception and crashed the player. The partial set is now ignored.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_draw_array_partial_entry
{
	void run()
	{
		Test::Init();

		int pixels[] = {10, 10, 5, OP_OPAQUE, 20};
		Screen->PutPixels(6, pixels, 0, 0, 0);
		int lines[] = {0, 0, 10, 10, 5, 1, 0, 0, 0, OP_OPAQUE, 20};
		Screen->Lines(6, lines);
		int tiles[] = {0, 0, 1, 0, OP_OPAQUE, 16};
		Screen->DrawTiles(6, tiles);
		int combos[] = {0, 0, 1, 0, OP_OPAQUE, 16};
		Screen->DrawCombos(6, combos);
		// The bad reads happened at render time.
		Waitframe();

		Test::End();
	}
}
