#include "std.zh"
#include "auto/test_runner.zs"

// Two switch blocks at the same position, on different layers, that each toggle the other's layer.
// Each should only be toggled once: by its own switch, not again by the other block.
generic script bug_switch_blocks_toggle_layers_twice
{
	const int CMB_BLOCK = 2010; // The next combos are what it toggles to.
	const int CMB_OTHER_BLOCK = 2020;

	void setupBlock(int cid, int other_layer)
	{
		combodata cd = Test::setupCombo(cid, CT_SWITCHBLOCK);
		cd->Attributes[0] = 1; // Combo change.
		cd->Attributes[8] = 0; // Switch number.
		cd->Flags[other_layer] = true;
		Test::setupCombo(cid + 1, CT_NONE);
		Test::setupCombo(cid + 2, CT_NONE);
	}

	void run()
	{
		Test::Init();

		Game->FFRules[qr_OLD_SCRIPT_LEVEL_GLOBAL_STATES] = false;
		setupBlock(CMB_BLOCK, 1);
		setupBlock(CMB_OTHER_BLOCK, 0);

		int map = Game->LoadDMapData(Test::TestingDmap)->Map;
		mapdata m = Game->LoadMapData(map, 1);
		m->LayerMap[1] = map;
		m->LayerScreen[1] = 0x21;
		Player->Warp(Test::TestingDmap, 1);
		Waitframe();

		int pos = Test::pos(8, 5);
		mapdata layer0 = Game->LoadTempScreen(0);
		mapdata layer1 = Game->LoadTempScreen(1);
		layer0->ComboD[pos] = CMB_BLOCK;
		layer1->ComboD[pos] = CMB_OTHER_BLOCK;

		Game->LevelStates[Game->CurLevel] ^= 1L;
		printf("layer 0: %d, layer 1: %d\n", layer0->ComboD[pos], layer1->ComboD[pos]);
		Test::AssertEqual(layer0->ComboD[pos], CMB_BLOCK + 1, "layer 0 toggles once");
		Test::AssertEqual(layer1->ComboD[pos], CMB_OTHER_BLOCK + 1, "layer 1 toggles once");

		Test::End();
	}
}
