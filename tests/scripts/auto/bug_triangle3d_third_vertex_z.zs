// Triangle3D only read the first 8 of the 9 values in its position array,
// so the third vertex's z was always 0. With a perspective-correct texture
// (which divides by z) that warped the texture; with all z equal it should
// match the plain texture mapping exactly.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_triangle3d_third_vertex_z
{
	void run()
	{
		Test::Init();

		// Textured with a tile: the left half one color, the right half another.
		const int TILE = 1;
		for (int y = 0; y < 16; ++y)
		{
			for (int x = 0; x < 16; ++x)
				Graphics->SetTilePixel(TILE, x, y, x < 8 ? 1 : 2);
		}

		bitmap affine = Game->CreateBitmap(64, 128);
		bitmap perspective = Game->CreateBitmap(64, 128);
		int pos[] = {0, 0, 1, 63, 0, 1, 0, 63, 1};
		int uv[] = {0, 0, 15, 0, 0, 15};
		int cs[] = {0, 0, 0};
		int size[] = {1, 1};
		affine->Triangle3D(0, pos, uv, cs, size, 0, TILE, PT_TEXTURE, NULL);
		perspective->Triangle3D(0, pos, uv, cs, size, 0, TILE, PT_PTEXTURE, NULL);
		Waitframe();

		int drawn = 0;
		int mismatches = 0;
		for (int y = 0; y < 128; y += 2)
		{
			for (int x = 0; x < 64; x += 2)
			{
				int a = affine->GetPixel(x, y);
				if (a)
					++drawn;
				if (a != perspective->GetPixel(x, y))
					++mismatches;
			}
		}
		Test::Assert(drawn > 0, "Triangle3D drew nothing");
		Test::AssertEqual(mismatches, 0, "Triangle3D perspective texture differs from affine with equal z");

		Test::End();
	}
}
