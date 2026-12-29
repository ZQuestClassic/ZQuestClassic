#include "std.zh"
#include "auto/test_runner.zs"

// With 'Block Triggers improved locking', a block that can only be pushed once didn't count as
// covering its trigger on another layer. With more than one trigger, the secrets never happened.
generic script bug_once_push_blocks_multiple_triggers
{
	const int CMB_CLASSIC = 2010;
	const int CMB_GENERIC = 2011;
	const int CMB_DOOR = 3140;
	const int CMB_OPEN_DOOR = 3141;
	const int COL = 7;
	const int ROW_1 = 3;
	const int ROW_2 = 5;

	// Pushes the block at the given row one to the right, onto the trigger.
	void push(mapdata layer, int row)
	{
		int block = layer->ComboD[Test::pos(COL, row)];
		Hero->X = (COL - 1) * 16;
		Hero->Y = row * 16;
		Hero->Dir = DIR_RIGHT;
		for (int i = 0; i < 60; i++)
		{
			// Input is polled right before this timing, so this write is what the player sees.
			WaitTo(SCR_TIMING_POST_POLL_INPUT);
			Input->Button[CB_RIGHT] = true;
			Waitframe();
			if (layer->ComboD[Test::pos(COL, row)] != block)
				break;
		}
		// Wait for the block to stop.
		Waitframes(45);
		Test::AssertEqual(layer->ComboD[Test::pos(COL + 1, row)], block, "block is on the trigger");
	}

	// Loads the screen with two triggers on layer 0, and returns layer 1.
	mapdata setUpScreen()
	{
		Player->Warp(Test::TestingDmap, 0);
		Waitframe();
		Player->Warp(Test::TestingDmap, 1);
		Waitframe();

		mapdata layer = Game->LoadTempScreen(1);
		for (int i = 0; i < 176; i++)
		{
			Screen->ComboD[i] = 0;
			Screen->ComboF[i] = 0;
			layer->ComboD[i] = 0;
			layer->ComboF[i] = 0;
		}
		int door = Test::pos(12, 8);
		Screen->ComboD[door] = CMB_DOOR;
		Screen->ComboF[door] = CF_SECRETS01;
		Screen->SecretCombo[SECCMB_SECRET01] = CMB_OPEN_DOOR;
		Screen->ComboF[Test::pos(COL + 1, ROW_1)] = CF_BLOCKTRIGGER;
		Screen->ComboF[Test::pos(COL + 1, ROW_2)] = CF_BLOCKTRIGGER;
		return layer;
	}

	void check(char32[] label, bool improved_locking, int flag, int block_1, int block_2)
	{
		Game->FFRules[qr_BLOCKS_DONT_LOCK_OTHER_LAYERS] = improved_locking;
		mapdata layer = setUpScreen();
		int door = Test::pos(12, 8);
		layer->ComboD[Test::pos(COL, ROW_1)] = block_1;
		layer->ComboD[Test::pos(COL, ROW_2)] = block_2;
		if (block_1 == CMB_CLASSIC)
			layer->ComboF[Test::pos(COL, ROW_1)] = flag;
		if (block_2 == CMB_CLASSIC)
			layer->ComboF[Test::pos(COL, ROW_2)] = flag;

		push(layer, ROW_1);
		int after_first = Screen->ComboD[door];
		push(layer, ROW_2);
		int after_second = Screen->ComboD[door];
		printf("%s, improved locking %d: door %d, then %d\n", label, improved_locking, after_first, after_second);
		Test::AssertEqual(after_first, CMB_DOOR, "one trigger isn't covered yet");
		Test::AssertEqual(after_second, CMB_OPEN_DOOR, "all triggers are covered");
	}

	// A puzzle can have a trigger on two layers for the same block. That works even with 'Block holes /
	// triggers only trigger on same layer as block' on.
	void checkTriggersOnBothLayers(char32[] label, int flag)
	{
		Game->FFRules[qr_BLOCKS_DONT_LOCK_OTHER_LAYERS] = true;
		Game->FFRules[qr_BLOCKHOLE_SAME_ONLY] = true;
		mapdata layer = setUpScreen();
		int[] rows = {ROW_1, ROW_2};
		for (int i = 0; i < 2; i++)
		{
			layer->ComboD[Test::pos(COL, rows[i])] = CMB_CLASSIC;
			layer->ComboF[Test::pos(COL, rows[i])] = flag;
			layer->ComboF[Test::pos(COL + 1, rows[i])] = CF_BLOCKTRIGGER;
		}

		int door = Test::pos(12, 8);
		push(layer, ROW_1);
		int after_first = Screen->ComboD[door];
		push(layer, ROW_2);
		int after_second = Screen->ComboD[door];
		printf("%s, triggers on both layers: door %d, then %d\n", label, after_first, after_second);
		Test::AssertEqual(after_first, CMB_DOOR, "one trigger isn't covered yet");
		Test::AssertEqual(after_second, CMB_OPEN_DOOR, "all triggers are covered");
		Game->FFRules[qr_BLOCKHOLE_SAME_ONLY] = false;
	}

	void run()
	{
		Test::Init();

		int map = Game->LoadDMapData(Test::TestingDmap)->Map;
		mapdata m = Game->LoadMapData(map, 1);
		m->LayerMap[1] = map;
		m->LayerScreen[1] = 0x20;
		Game->LoadMapData(map, 0x20)->Valid = 1;

		Test::setupCombo(CMB_CLASSIC, CT_NONE)->Walk = 0xF;
		combodata generic_block = Test::setupCombo(CMB_GENERIC, CT_PUSH_GENERIC);
		generic_block->Walk = 0xF;
		generic_block->Flags[3] = true; // Pushable right.
		Test::setupCombo(CMB_DOOR, CT_NONE);
		Test::setupCombo(CMB_OPEN_DOOR, CT_NONE);
		Game->FFRules[qr_PUSHBLOCK_LAYER_1_2] = true;
		Game->FFRules[qr_BLOCKHOLE_SAME_ONLY] = false;

		check("many", true, CF_PUSH4WAYINS, CMB_CLASSIC, CMB_CLASSIC);
		check("once", false, CF_PUSH4WAYNS, CMB_CLASSIC, CMB_CLASSIC);
		check("once", true, CF_PUSH4WAYNS, CMB_CLASSIC, CMB_CLASSIC);
		check("once, then generic", true, CF_PUSH4WAYNS, CMB_CLASSIC, CMB_GENERIC);
		check("generic, then once", true, CF_PUSH4WAYNS, CMB_GENERIC, CMB_CLASSIC);
		checkTriggersOnBothLayers("many", CF_PUSH4WAYINS);
		checkTriggersOnBothLayers("once", CF_PUSH4WAYNS);

		Test::End();
	}
}
