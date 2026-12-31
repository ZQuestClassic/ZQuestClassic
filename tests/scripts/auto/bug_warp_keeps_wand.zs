// Regression test for warps not removing every sword or wand. The weapon after each
// removed one was skipped.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_warp_keeps_wand
{
	void run()
	{
		Test::Init();

		// This warp is canceled, since it goes to a screen off the edge of the map. Most
		// other warps remove every weapon later on.
		Game->LoadDMapData(Test::TestingDmap)->Offset = -7;
		Screen->SetSideWarp(0, 0x00, Test::TestingDmap, WT_IWARP);
		Game->LoadComboData(65000)->Type = CT_AWARPA;
		Screen->ComboD[0] = 65000;

		for (int i = 0; i < 5; i++)
		{
			lweapon wand = Screen->CreateLWeapon(LW_SCRIPT1);
			wand->ID = LW_WAND;
		}
		lweapon other = Screen->CreateLWeapon(LW_SCRIPT1);
		Test::AssertEqual(Screen->NumLWeapons(), 6, "the weapons were made");

		// The player warps while animating. Check before the weapons animate, since that
		// removes a wand that isn't being used.
		WaitTo(SCR_TIMING_POST_PLAYER_ANIMATE);
		Test::AssertEqual(Screen->NumLWeapons(), 1, "every wand was removed");
		Test::Assert(Screen->LoadLWeapon(1) == other, "the other weapon was not");

		Test::End();
	}
}
