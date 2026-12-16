#include "std.zh"
#include "auto/test_runner.zs"

// A saved portal is for a portal that is remembered: entering its screen makes the portal. Only
// the Magic Mirror's portal was being made.
generic script bug_saved_portal_not_loaded
{
	void run()
	{
		Test::Init();

		savedportal saved = Game->CreateSavedPortal();
		saved->SrcDMap = Test::TestingDmap;
		saved->SrcScreen = 1;
		saved->DestDMap = Test::TestingDmap;
		saved->DestScreen = 0;
		// Away from where the Hero arrives.
		saved->X = 200.5;
		saved->Y = 120;
		saved->WarpSFX = 6;
		Test::AssertEqual(Screen->NumPortals, 0, "not on this screen");

		Hero->Warp(Test::TestingDmap, 1);
		Waitframe();
		Test::AssertEqual(Game->CurScreen, 1, "on the saved portal's screen");
		Test::AssertEqual(Screen->NumPortals, 1, "portal made");
		portal p = Screen->Portals[0];
		Test::Assert(p->SavedPortal == saved, "portal->SavedPortal");
		Test::Assert(saved->Portal == p, "savedportal->Portal");
		Test::AssertEqual(p->X, 200.5, "X");
		Test::AssertEqual(p->Y, 120, "Y");
		Test::AssertEqual(p->DMap, Test::TestingDmap, "DMap");
		Test::AssertEqual(p->WarpSFX, 6, "WarpSFX");

		// A portal a script made is not remembered.
		Screen->CreatePortal();
		Test::AssertEqual(Screen->NumPortals, 2, "script portal added");

		Hero->Warp(Test::TestingDmap, 0);
		Waitframe();
		Test::AssertEqual(Screen->NumPortals, 0, "none on another screen");

		Hero->Warp(Test::TestingDmap, 1);
		Waitframe();
		Test::AssertEqual(Screen->NumPortals, 1, "portal made again");

		saved->Remove();
		Test::End();
	}
}
