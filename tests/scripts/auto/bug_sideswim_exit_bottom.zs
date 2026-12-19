#include "std.zh"
#include "auto/test_runner.zs"

// In sideview with sideview swimming, swimming down to the bottom edge of water that has air
// under it got the Hero stuck there: the check that ends swimming and the check that starts it
// looked one pixel apart, so every frame the Hero stopped swimming and started again, and
// couldn't move. "Nostalrul Plus" hardlocked on this in its last level.
generic script bug_sideswim_exit_bottom
{
	const int CMB_AIR = 3300;
	const int CMB_SOLID = 3301;
	const int CMB_WATER = 3302;
	// Open water from the quest's tileset, to draw the water with.
	const int CMB_WATER_LOOK = 190;

	bool swimming()
	{
		return Hero->Action == LA_SWIMMING || Hero->Action == LA_SIDESWIM;
	}

	// 0 is the old movement, 1 is 'New Hero Movement' and 2 is 'Newer Hero Movement'.
	void useMovement(int mode)
	{
		Game->FFRules[qr_NEW_HERO_MOVEMENT] = mode == 1;
		Game->FFRules[qr_NEW_HERO_MOVEMENT2] = mode == 2;
		char32[] name = mode == 0 ? "Old movement" : (mode == 1 ? "New Hero Movement" : "Newer Hero Movement");
		Test::Sublabel(name);
		printf("%s:\n", name);
	}

	// Puts the Hero in the pool at x, then holds Down. Returns the Hero's y once they are out
	// of the water and standing on something, or -1 if that didn't happen.
	int swimOutBottom(int x)
	{
		Hero->X = x;
		Hero->Y = 48;
		Waitframes(2);
		Test::Assert(swimming(), "the Hero is swimming");
		for (int i = 0; i < 180; i++)
		{
			// Input is polled right before this timing, so this write is what the player sees.
			WaitTo(SCR_TIMING_POST_POLL_INPUT);
			Input->Button[CB_DOWN] = true;
			Waitframe();
			if (!swimming() && Hero->Standing)
			{
				printf("x=%d: out at y=%d after %d frames\n", x, Hero->Y, i);
				return Hero->Y;
			}
		}
		printf("x=%d: stuck at y=%d action=%d\n", x, Hero->Y, Hero->Action);
		return -1;
	}

	void run()
	{
		Test::Init();

		Game->FFRules[qr_SIDESWIM] = true;
		Game->FFRules[qr_DROWN] = true;
		Hero->Item[I_FLIPPERS] = true;

		Test::setupCombo(CMB_AIR, CT_NONE);
		combodata solid = Test::setupCombo(CMB_SOLID, CT_NONE);
		solid->Walk = 1111b;
		combodata water = Test::setupCombo(CMB_WATER, CT_WATER);
		combodata look = Game->LoadComboData(CMB_WATER_LOOK);
		water->Tile = look->Tile;
		water->CSet = look->CSet;
		water->Frames = look->Frames;
		water->ASpeed = look->ASpeed;

		dmapdata dm = Game->LoadDMapData(Test::TestingDmap);
		dm->Sideview = true;

		// A pool from y=32 to y=96, with air under it, over a floor whose top is at y=160. A
		// ledge under the pool's right end, with its top at y=112.
		mapdata scr = Game->LoadTempScreen(0);
		for (int i = 0; i < 176; i++)
			scr->ComboD[i] = CMB_AIR;
		for (int col = 0; col < 16; col++)
			scr->ComboD[Test::pos(col, 10)] = CMB_SOLID;
		for (int col = 4; col < 12; col++)
			for (int row = 2; row < 6; row++)
				scr->ComboD[Test::pos(col, row)] = CMB_WATER;
		for (int col = 10; col < 12; col++)
			scr->ComboD[Test::pos(col, 7)] = CMB_SOLID;

		for (int mode = 0; mode < 3; mode++)
		{
			useMovement(mode);
			Test::AssertEqual(swimOutBottom(96), 144, "the Hero drops out of the pool onto the floor");
			Test::AssertEqual(swimOutBottom(168), 96, "the Hero drops out of the pool onto the ledge");
		}

		dm->Sideview = false;
		Test::End();
	}
}
