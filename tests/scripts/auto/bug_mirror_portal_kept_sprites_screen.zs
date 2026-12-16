#include "std.zh"
#include "auto/test_runner.zs"

// A warp that keeps the sprites updates the screen of every kept sprite, so it refers to a screen
// in the new region. The Magic Mirror's portal is not kept: the new screen loads it again, already
// on the right screen. It was updated all the same once a script had a pointer to it, which put it
// on the wrong screen. So was the portal of any other saved portal.
generic script bug_mirror_portal_kept_sprites_screen
{
	const int CMB_WARP = 3310;

	void run()
	{
		Test::Init();

		// A 3x1 region at screen 0, warping to the 2x1 region at screen 3.
		int map = Game->LoadDMapData(Test::TestingDmap)->Map;
		for (int screen = 0; screen < 5; screen++)
		{
			mapdata scr = Game->LoadMapData(map, screen);
			scr->Valid = 1;
			scr->RegionID = screen < 3 ? 1 : 2;
		}
		Player->Warp(Test::TestingDmap, 0);
		Waitframe();

		// The mirror's portal is on the first screen of the second region, away from where the
		// Hero arrives.
		savedportal saved = Game->LoadSavedPortal(-1);
		saved->SrcDMap = Test::TestingDmap;
		saved->SrcScreen = 3;
		saved->DestDMap = Test::TestingDmap;
		saved->DestScreen = 0;
		saved->X = 200;
		saved->Y = 120;

		portal m = Screen->LoadPortal(-1);
		Test::Assert(m, "mirror portal");

		// So is the portal of a saved portal a script made.
		savedportal other = Game->CreateSavedPortal();
		other->SrcDMap = Test::TestingDmap;
		other->SrcScreen = 3;
		other->DestDMap = Test::TestingDmap;
		other->DestScreen = 0;
		other->X = 120;
		other->Y = 120;

		Screen->Flag[SFL_WARP_SPRITE_CARRYOVER] = true;
		Screen->SideWarpType[0] = WT_IWARP;
		Screen->SideWarpDMap[0] = Test::TestingDmap;
		Screen->SideWarpScreen[0] = 3;

		combodata cd = Game->LoadComboData(CMB_WARP);
		cd->Type = CT_AWARPA;
		Screen->ComboD[0] = CMB_WARP;

		while (Game->CurScreen != 3)
			Waitframe();
		Waitframe();

		Test::Assert(Screen->LoadPortal(-1) == m, "same pointer after warping");
		Test::AssertEqual(m->X, 200, "portal loaded on the new screen");
		Test::AssertEqual(m->Y, 120, "portal loaded on the new screen");
		Test::AssertEqual(m->SpawnScreen, 3, "portal's screen after warping");

		Test::AssertEqual(Screen->NumPortals, 1, "saved portal loaded on the new screen");
		Test::AssertEqual(Screen->Portals[0]->SpawnScreen, 3, "saved portal's screen after warping");
		other->Remove();

		Test::End();
	}
}
