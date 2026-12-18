// Regression test for bitmap->CountColor reading outside of the bitmap when
// the mask is placed partly off its left or top edge. Off the left, each row
// counted pixels from the end of the row above. Off the top, it read memory
// before the bitmap, which could crash. Only the part of the mask that is on
// the bitmap should be counted.

#include "auto/test_runner.zs"

generic script bug_bitmap_countcolor_negative_coords
{
	void run()
	{
		Test::Init();

		// Color 5 fills the right half of the top row, and marks three other pixels.
		bitmap b = Game->CreateBitmap(16, 16);
		b->ClearToColor(0, 0);
		b->Rectangle(0, 8, 0, 15, 0, 5);
		b->PutPixel(0, 0, 1, 5);
		b->PutPixel(0, 1, 2, 5);
		b->PutPixel(0, 15, 15, 5);

		// Every pixel of the mask matches.
		bitmap mask = Game->CreateBitmap(8, 8);
		mask->ClearToColor(0, 1);

		// Draws to a bitmap happen at the end of the frame.
		Waitframe();

		// All of the mask is on the bitmap.
		Test::AssertEqual(b->CountColor(mask, 0, 0, 5), 2);
		Test::AssertEqual(b->CountColor(mask, 8, 0, 5), 8);
		// Off the left: columns 0-3 of rows 1-8. The row above ends in color 5,
		// which must not be counted.
		Test::AssertEqual(b->CountColor(mask, -4, 1, 5), 2);
		// Off the top: columns 8-15 of rows 0-3.
		Test::AssertEqual(b->CountColor(mask, 8, -4, 5), 8);
		// Off the top-left corner: columns 0-3 of rows 0-3.
		Test::AssertEqual(b->CountColor(mask, -4, -4, 5), 2);
		// Off the right and bottom: columns 12-15 of rows 12-15.
		Test::AssertEqual(b->CountColor(mask, 12, 12, 5), 1);
		// None of the mask is on the bitmap.
		Test::AssertEqual(b->CountColor(mask, -8, 0, 5), 0);
		Test::AssertEqual(b->CountColor(mask, 0, -8, 5), 0);
		Test::AssertEqual(b->CountColor(mask, -100, -100, 5), 0);
		Test::AssertEqual(b->CountColor(mask, 16, 16, 5), 0);

		Test::End();
	}
}
