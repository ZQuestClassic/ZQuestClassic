#include "std.zh"
#include "auto/test_runner.zs"

// Swapping a push block onto a block trigger or block hole used to move the trigger/hole to where
// the block was, instead of leaving the undercombo there. If the combo itself had the flag (rather
// than it being placed on the screen), that was a new trigger/hole, and the secrets never happened.
generic script bug_switch_hook_block_triggers
{
	const int CMB_BLOCK = 2010;
	const int CMB_FILLED_HOLE = 2011;
	const int CMB_SWITCH_BLOCK = 2014;
	const int CMB_FLOOR = 2020;
	const int CMB_TRIGGER = 2030;
	const int CMB_HOLE = 2040;
	const int CMB_UNDER = 2050;
	const int CMB_DOOR = 3140;
	const int CMB_OPEN_DOOR = 3141;
	const int PLAYER_COL = 4;
	const int BLOCK_COL = 8;
	const int ROW_1 = 3;
	const int ROW_2 = 6;
	const int DOOR_POS = 140;

	combodata setupCombo(int cid, int type)
	{
		combodata cd = Game->LoadComboData(cid);
		cd->Type = type;
		cd->Tile = Game->LoadComboData(12)->Tile;
		cd->Walk = 0;
		for (int i = 0; i < 16; i++)
			cd->Flags[i] = false;
		for (int i = 0; i < 4; i++)
			cd->Attributes[i] = 0;
		for (int i = 0; i < 8; i++)
			cd->Attribytes[i] = 0;
		return cd;
	}

	int pos(int col, int row)
	{
		return col + row * 16;
	}

	// Loads the screen again, with no combos except for the door that the secrets open.
	void clearScreen()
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
		Screen->ComboD[DOOR_POS] = CMB_DOOR;
		Screen->ComboF[DOOR_POS] = CF_SECRETS01;
		Screen->SecretCombo[SECCMB_SECRET01] = CMB_OPEN_DOOR;
	}

	void placeBlock(mapdata layer, int block, int row)
	{
		int pos = pos(BLOCK_COL, row);
		layer->ComboD[pos] = block;
		layer->ComboF[pos] = CF_PUSH4WAYNS;
	}

	void swap(int row)
	{
		Hero->X = PLAYER_COL * 16;
		Hero->Y = row * 16;
		Waitframe();
		Test::Assert(Hero->SwitchCombo(pos(BLOCK_COL, row), SW_EFF_RISE), "the swap started");
		Waitframes(70);
		Test::AssertEqual(Hero->X, BLOCK_COL * 16, "the player moved");
	}

	// Two blocks on the same layer as two triggers.
	void checkTriggers(char32[] label, int block, int floor, int flag)
	{
		clearScreen();
		int[] rows = {ROW_1, ROW_2};
		for (int i = 0; i < 2; i++)
		{
			placeBlock(Game->LoadTempScreen(0), block, rows[i]);
			Screen->ComboD[pos(PLAYER_COL, rows[i])] = floor;
			Screen->ComboF[pos(PLAYER_COL, rows[i])] = flag;
		}
		for (int i = 0; i < 2; i++)
		{
			swap(rows[i]);
			int under_block = Screen->ComboD[pos(BLOCK_COL, rows[i])];
			int door = Screen->ComboD[DOOR_POS];
			printf("%s, swap %d: left %d, door %d\n", label, i + 1, under_block, door);
			Test::AssertEqual(Screen->ComboD[pos(PLAYER_COL, rows[i])], block, "block is on the trigger");
			Test::AssertEqual(under_block, CMB_UNDER, "undercombo is where the block was");
			Test::AssertEqual(door, i == 0 ? CMB_DOOR : CMB_OPEN_DOOR, "secrets need both triggers");
		}
	}

	void checkHole()
	{
		clearScreen();
		placeBlock(Game->LoadTempScreen(0), CMB_BLOCK, ROW_1);
		Screen->ComboD[pos(PLAYER_COL, ROW_1)] = CMB_HOLE;
		swap(ROW_1);
		int under_block = Screen->ComboD[pos(BLOCK_COL, ROW_1)];
		printf("hole: left %d\n", under_block);
		Test::AssertEqual(Screen->ComboD[pos(PLAYER_COL, ROW_1)], CMB_FILLED_HOLE, "the hole is filled");
		Test::AssertEqual(under_block, CMB_UNDER, "undercombo is where the block was");
	}

	// The combo the player is on still swaps if there is no trigger on the layer of the block.
	void checkStillSwaps(char32[] label, int block_layer, int flag)
	{
		clearScreen();
		mapdata layer = Game->LoadTempScreen(block_layer);
		placeBlock(layer, CMB_BLOCK, ROW_1);
		Screen->ComboF[pos(PLAYER_COL, ROW_1)] = flag;
		layer->ComboD[pos(PLAYER_COL, ROW_1)] = CMB_FLOOR;
		swap(ROW_1);
		int under_block = layer->ComboD[pos(BLOCK_COL, ROW_1)];
		printf("%s: left %d\n", label, under_block);
		Test::AssertEqual(layer->ComboD[pos(PLAYER_COL, ROW_1)], CMB_BLOCK, "the block moved");
		Test::AssertEqual(under_block, CMB_FLOOR, "the floor swapped with the block");
	}

	void run()
	{
		Test::Init();

		int map = Game->LoadDMapData(Test::TestingDmap)->Map;
		mapdata m = Game->LoadMapData(map, 1);
		m->LayerMap[1] = map;
		m->LayerScreen[1] = 0x20;
		m->UnderCombo = CMB_UNDER;
		Game->LoadMapData(map, 0x20)->UnderCombo = CMB_UNDER;
		Game->FFRules[qr_HOOKSHOTLAYERFIX] = true;
		Game->FFRules[qr_PUSHBLOCK_LAYER_1_2] = true;
		Game->FFRules[qr_BLOCKHOLE_SAME_ONLY] = false;
		Game->FFRules[qr_BLOCKS_DONT_LOCK_OTHER_LAYERS] = false;

		setupCombo(CMB_BLOCK, CT_NONE)->GenFlags[1] = true; // Switch hookable.
		setupCombo(CMB_FILLED_HOLE, CT_NONE);
		setupCombo(CMB_SWITCH_BLOCK, CT_SWITCHHOOK_BLOCK)->Flags[6] = true; // Counts as a push block.
		setupCombo(CMB_FLOOR, CT_NONE);
		setupCombo(CMB_TRIGGER, CT_NONE)->Flag = CF_BLOCKTRIGGER;
		setupCombo(CMB_HOLE, CT_NONE)->Flag = CF_BLOCKHOLE;
		setupCombo(CMB_UNDER, CT_NONE);
		setupCombo(CMB_DOOR, CT_NONE);
		setupCombo(CMB_OPEN_DOOR, CT_NONE);

		checkTriggers("inherent triggers", CMB_BLOCK, CMB_TRIGGER, 0);
		checkTriggers("placed triggers", CMB_BLOCK, CMB_FLOOR, CF_BLOCKTRIGGER);
		checkTriggers("switch hook block combo", CMB_SWITCH_BLOCK, CMB_TRIGGER, 0);
		checkHole();
		checkStillSwaps("no trigger", 0, 0);
		checkStillSwaps("trigger on another layer", 1, CF_BLOCKTRIGGER);
	}
}
