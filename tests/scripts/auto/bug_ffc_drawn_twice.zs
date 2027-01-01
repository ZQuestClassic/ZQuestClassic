#include "std.zh"
#include "auto/test_runner.zs"

// Without the old draw order, an FFC on layer 1 or 4 to 7 was also drawn below the screen, on the
// negative layer of the same number. A translucent FFC showed this where the screen is blank: it
// was blended twice.
generic script bug_ffc_drawn_twice
{
	bitmap grab;

	const int BLANK_COMBO = 2001;
	const int SOLID_COMBO = 2002;
	// Where the FFC is, away from the Hero.
	const int X = 160;
	const int Y = 80;

	int read_color(ffc f, int layer)
	{
		f->Layer = layer;
		Test::AssertEqual(f->Layer, layer, "Layer");
		grab->ClearToColor(7, 0xEE);
		// Unmasked, so that color 0 is copied too.
		Game->LoadBitmapID(RT_SCREEN)->Blit(7, grab, 0, 0, 256, 176, 0, 0, 256, 176, 0, 0, 0, 0, 0, false);
		Waitframe();
		return grab->GetPixel(X + 8, Y + 8);
	}

	void check(ffc f, bool old_order)
	{
		Game->FFRules[qr_OLD_LAYER_DRAW_ORDER] = old_order;
		int once = read_color(f, 0);
		printf("old draw order: %d, color: %d\n", old_order, once);
		Test::Assert(once != 0, "the FFC must be visible");
		for (int layer = 1; layer <= 6; ++layer)
			Test::AssertEqual(read_color(f, layer), once, "FFC layer");

		// An FFC moves to the background along with its layer.
		Screen->Flag[SFL_LAYER2BG] = true;
		Screen->Flag[SFL_LAYER3BG] = true;
		for (int layer = 2; layer <= 3; ++layer)
			Test::AssertEqual(read_color(f, layer), once, "FFC background layer");
		Screen->Flag[SFL_LAYER2BG] = false;
		Screen->Flag[SFL_LAYER3BG] = false;

		if (!old_order)
			for (int layer = -7; layer < 0; ++layer)
				Test::AssertEqual(read_color(f, layer), once, "negative FFC layer");
	}

	void run()
	{
		Test::Init();

		grab = new bitmap(256, 176);
		Test::setupCombo(BLANK_COMBO, CT_NONE)->Tile = 0;
		Test::setupCombo(SOLID_COMBO, CT_NONE);

		Player->Warp(Test::TestingDmap, 1);
		Waitframe();
		Hero->X = 32;
		Hero->Y = 32;
		for (int i = 0; i < 176; ++i)
			Screen->ComboD[i] = BLANK_COMBO;

		ffc f = Screen->LoadFFC(1);
		f->Data = SOLID_COMBO;
		f->CSet = 2;
		f->X = X;
		f->Y = Y;
		f->Flags[FFCF_TRANS] = true;

		check(f, true);
		check(f, false);

		Test::End();
	}
}
