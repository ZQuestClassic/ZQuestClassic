#include "std.zh"
#include "auto/test_runner.zs"

// For a Push (Generic) combo with 'Separate Directions', '0 limit is none' also did what
// 'Opposites Cancel' does, even if that wasn't checked.
generic script bug_push_generic_opposites_cancel
{
	const int CMB_BLOCK = 2010;
	const int COL = 7;
	const int ROW = 5;

	// Turns a combo into a blank one of the given type, with a visible tile.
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

	// Walks into the block at the given column. Returns the column it ends up in.
	int push(int col, int dir)
	{
		Hero->X = (dir == DIR_RIGHT ? col - 1 : col + 1) * 16;
		Hero->Y = ROW * 16;
		Hero->Dir = dir;
		for (int i = 0; i < 60; i++)
		{
			// Input is polled right before this timing, so this write is what the player sees.
			WaitTo(SCR_TIMING_POST_POLL_INPUT);
			Input->Button[dir == DIR_RIGHT ? CB_RIGHT : CB_LEFT] = true;
			Waitframe();
			// Stop once it moves, to not push it twice.
			if (Screen->ComboD[pos(col, ROW)] != CMB_BLOCK)
				break;
		}
		// Wait for the block to stop.
		Waitframes(45);
		for (int i = 0; i < 16; i++)
		{
			if (Screen->ComboD[pos(i, ROW)] == CMB_BLOCK)
				return i;
		}
		return -1;
	}

	// Pushes the block right, left, then right again, with a limit of one push each way.
	void check(bool opposites_cancel, bool zero_is_none)
	{
		printf("opposites cancel: %d, 0 limit is none: %d\n", opposites_cancel, zero_is_none);
		combodata cd = setupCombo(CMB_BLOCK, CT_PUSH_GENERIC);
		cd->Walk = 0xF;
		cd->Flags[2] = true; // Pushable left.
		cd->Flags[3] = true; // Pushable right.
		cd->Flags[4] = true; // Separate directions.
		cd->Flags[7] = opposites_cancel;
		cd->Flags[8] = zero_is_none;
		cd->Attribytes[4 + DIR_LEFT] = 1;
		cd->Attribytes[4 + DIR_RIGHT] = 1;

		// Reloads the screen, so that no pushes are counted yet.
		Player->Warp(Test::TestingDmap, 0);
		Waitframe();
		Player->Warp(Test::TestingDmap, 1);
		Waitframe();
		for (int i = 0; i < 176; i++)
		{
			Screen->ComboD[i] = 0;
			Screen->ComboF[i] = 0;
		}
		Screen->ComboD[pos(COL, ROW)] = CMB_BLOCK;

		Test::AssertEqual(push(COL, DIR_RIGHT), COL + 1, "first push right");
		Test::AssertEqual(push(COL + 1, DIR_LEFT), COL, "push back left");
		Test::AssertEqual(push(COL, DIR_RIGHT), opposites_cancel ? COL + 1 : COL, "second push right");
	}

	void run()
	{
		Test::Init();

		check(false, false);
		check(true, false);
		check(false, true);
		check(true, true);

		Test::End();
	}
}
