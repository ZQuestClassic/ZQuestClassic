// bitmap->Quad, Triangle, Quad3D and Triangle3D mixed up the rows of a bitmap
// texture whose width isn't a power of two, and read past its end.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_bitmap_texture_odd_size
{
	// Checks the part of a 32x32 draw where the texture's x is below 12.
	void CheckLeftPart(char32[] what, bitmap b, int color)
	{
		int wrong = 0;
		for (int y = 2; y <= 26; y += 2)
		{
			for (int x = 2; x <= 20 && x + y <= 28; x += 2)
			{
				if (b->GetPixel(x, y) != color)
					++wrong;
			}
		}
		printf("%s: %d wrong pixels\n", what, wrong);
		Test::Assert(wrong == 0, "the texture was drawn wrong");
	}

	void run()
	{
		Test::Init();

		const int LEFT = 0x21;
		const int RIGHT = 0x57;
		bitmap tex = Game->CreateBitmap(24, 24);
		tex->Rectangle(0, 0, 0, 11, 23, LEFT, 1, 0, 0, 0, true, OP_OPAQUE);
		tex->Rectangle(0, 12, 0, 23, 23, RIGHT, 1, 0, 0, 0, true, OP_OPAQUE);
		Waitframe();

		bitmap quad = Game->CreateBitmap(32, 32);
		bitmap tri = Game->CreateBitmap(32, 32);
		bitmap quad3d = Game->CreateBitmap(32, 32);
		bitmap tri3d = Game->CreateBitmap(32, 32);

		quad->Quad(0, 0, 0, 0, 31, 31, 31, 31, 0, 16, 16, 0, 0, 0, PT_TEXTURE, tex);
		tri->Triangle(0, 0, 0, 0, 31, 31, 0, 16, 16, 0, 0, 0, PT_TEXTURE, tex);

		int quad_pos[] = {0, 0, 1, 31, 0, 1, 31, 31, 1, 0, 31, 1};
		int quad_uv[] = {0, 0, 16, 0, 16, 16, 0, 16};
		int quad_cs[] = {0, 0, 0, 0};
		int size[] = {24, 24};
		quad3d->Quad3D(0, quad_pos, quad_uv, quad_cs, size, 0, 0, PT_TEXTURE, tex);

		int tri_pos[] = {0, 0, 1, 31, 0, 1, 0, 31, 1};
		int tri_uv[] = {0, 0, 16, 0, 0, 16};
		int tri_cs[] = {0, 0, 0};
		tri3d->Triangle3D(0, tri_pos, tri_uv, tri_cs, size, 0, 0, PT_TEXTURE, tex);
		Waitframe();

		CheckLeftPart("Quad", quad, LEFT);
		CheckLeftPart("Quad3D", quad3d, LEFT);
		CheckLeftPart("Triangle3D", tri3d, LEFT);
		// Triangle always uses (0, 0), (0, h) and (w, h) of the texture as its corners.
		int color = tri->GetPixel(2, 4);
		printf("Triangle: %d\n", color);
		Test::AssertEqual(color, LEFT, "Triangle");

		Test::End();
	}
}
