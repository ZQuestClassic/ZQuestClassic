#include "std.zh"
#include "auto/test_runner.zs"

// Some bitmap commands used the screen instead of the bitmap they were called on, and some with an
// invalid bitmap made later draws translucent.
generic script bug_bitmap_draws_use_screen
{
	const int COLOR = 0x21;
	const int TILE = 1000;

	int countPixels(bitmap b, int w, int h)
	{
		int count = 0;
		for (int y = 0; y < h; y += 1)
		{
			for (int x = 0; x < w; x += 1)
			{
				if (b->GetPixel(x, y) > 0)
					count += 1;
			}
		}
		return count;
	}

	void run()
	{
		Test::Init();

		bitmap source = Game->CreateBitmap(16, 16);
		source->ClearToColor(0, COLOR);
		source->WriteTile(0, 0, 0, TILE);
		Waitframe();

		// Scaled, rotated and translucent.
		bitmap tile = Game->CreateBitmap(64, 64);
		tile->DrawTile(0, 16, 16, TILE, 1, 1, 0, 32, 32, 16, 16, 45, 0, true, OP_TRANS);

		// A color of 0 is drawn as 255 first, and then replaced.
		bitmap ellipse = Game->CreateBitmap(400, 64);
		ellipse->ClearToColor(0, COLOR);
		ellipse->Ellipse(0, 350, 32, 20, 20, 0);

		bitmap invalid = Game->LoadBitmapID(RT_BITMAP3);
		bitmap solid = Game->CreateBitmap(16, 16);
		invalid->PutPixel(0, 0, 0, COLOR, 0, 0, 0, OP_TRANS);
		solid->Rectangle(0, 0, 0, 15, 15, COLOR);
		bitmap solid2 = Game->CreateBitmap(16, 16);
		invalid->Spline(0, 0, 0, 5, 5, 10, 10, 15, 15, COLOR, OP_TRANS);
		solid2->Rectangle(0, 0, 0, 15, 15, COLOR);
		Waitframe();

		Test::Assert(countPixels(tile, 64, 64) > 0, "the tile is drawn to the bitmap");
		Test::AssertEqual(ellipse->GetPixel(350, 32), 0, "middle of the ellipse");
		Test::AssertEqual(solid->GetPixel(8, 8), COLOR, "color after PutPixel to an invalid bitmap");
		Test::AssertEqual(solid2->GetPixel(8, 8), COLOR, "color after Spline to an invalid bitmap");

		Test::End();
	}
}
