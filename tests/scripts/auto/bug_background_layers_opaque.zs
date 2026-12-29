#include "std.zh"
#include "auto/test_runner.zs"

// Without the old draw order, layer 2 draws above layer 3 when both are background layers. But
// layer 2 was still drawn opaque, as if it were the bottommost layer, which hid layer 3. A
// background layer 3 hid the draws on layers -4 to -7 in the same way.
generic script bug_background_layers_opaque
{
	bitmap grab;

	const int BLANK_COMBO = 2001;
	const int SOLID_COMBO = 2002;
	const int DRAW_COLOR = 0x57;
	// Where the screen is read, away from the Hero.
	const int X = 168;
	const int Y = 88;

	void fill(mapdata m, int combo, int cset)
	{
		for (int i = 0; i < 176; ++i)
		{
			m->ComboD[i] = combo;
			m->ComboC[i] = cset;
		}
	}

	// Returns the color drawn at (X, Y), optionally with a draw on layer -4.
	int read_color(bool draw = false)
	{
		grab->ClearToColor(7, 0xEE);
		if (draw)
			Screen->Rectangle(-4, 0, 0, 255, 175, DRAW_COLOR);
		// Unmasked, so that color 0 is copied too.
		Game->LoadBitmapID(RT_SCREEN)->Blit(7, grab, 0, 0, 256, 176, 0, 0, 256, 176, 0, 0, 0, 0, 0, false);
		Waitframe();
		return grab->GetPixel(X, Y);
	}

	void set_background(bool layer2, bool layer3)
	{
		Screen->Flag[SFL_LAYER2BG] = layer2;
		Screen->Flag[SFL_LAYER3BG] = layer3;
	}

	void check(bool old_order)
	{
		printf("old draw order: %d\n", old_order);
		Game->FFRules[qr_OLD_LAYER_DRAW_ORDER] = old_order;
		mapdata layer2 = Game->LoadTempScreen(2);
		mapdata layer3 = Game->LoadTempScreen(3);
		Screen->LayerOpacity[2] = 255;

		// The color of each layer on its own.
		fill(layer2, SOLID_COMBO, 2);
		fill(layer3, BLANK_COMBO, 0);
		set_background(false, false);
		int color2 = read_color();
		fill(layer2, BLANK_COMBO, 0);
		fill(layer3, SOLID_COMBO, 0);
		int color3 = read_color();
		Test::Assert(color2 != color3, "the layers must have different colors");

		set_background(true, true);
		Test::AssertEqual(read_color(), color3, "layer 3 with a blank layer 2");

		fill(layer2, SOLID_COMBO, 2);
		Test::AssertEqual(read_color(), old_order ? color3 : color2, "the top layer");

		Screen->LayerOpacity[2] = 128;
		int blended = read_color();
		printf("  layer 2: %d, layer 3: %d, translucent layer 2 and layer 3: %d\n", color2, color3, blended);
		if (old_order)
			Test::AssertEqual(blended, color3, "layer 3 above a translucent layer 2");
		else
			Test::Assert(blended != color2 && blended != color3, "translucent layer 2 above layer 3");
		Screen->LayerOpacity[2] = 255;

		// The old draw order has no layer -4.
		fill(layer2, BLANK_COMBO, 0);
		fill(layer3, BLANK_COMBO, 0);
		set_background(false, true);
		Test::AssertEqual(read_color(true), old_order ? 0 : DRAW_COLOR, "layer -4 with a blank layer 3");
		set_background(true, false);
		Test::AssertEqual(read_color(true), old_order ? 0 : DRAW_COLOR, "layer -4 with a blank layer 2");
	}

	void run()
	{
		Test::Init();

		grab = new bitmap(256, 176);
		Test::setupCombo(BLANK_COMBO, CT_NONE)->Tile = 0;
		Test::setupCombo(SOLID_COMBO, CT_NONE);

		int map = Game->LoadDMapData(Test::TestingDmap)->Map;
		mapdata m = Game->LoadMapData(map, 1);
		fill(m, BLANK_COMBO, 0);
		for (int layer = 2; layer <= 3; ++layer)
		{
			m->LayerMap[layer] = map;
			m->LayerScreen[layer] = 0x20 + layer;
		}
		Player->Warp(Test::TestingDmap, 1);
		Waitframe();
		Hero->X = 32;
		Hero->Y = 32;

		check(true);
		check(false);

		Test::End();
	}
}
