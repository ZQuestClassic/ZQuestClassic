#include "std.zh"
#include "auto/test_runner.zs"

// Game->LoadSavedPortal(-1) is how to reach the saved portal of the Magic Mirror, but it gave an
// invalid pointer.
generic script bug_load_saved_portal_mirror
{
	void run()
	{
		Test::Init();

		savedportal mirror = Game->LoadSavedPortal(-1);
		Test::Assert(mirror, "loaded");
		Test::Assert(Game->LoadSavedPortal(-1) == mirror, "same pointer each time");

		mirror->DestDMap = 2;
		mirror->DestScreen = 0x12;
		mirror->X = 96.5;
		Test::AssertEqual(mirror->DestDMap, 2, "DestDMap");
		Test::AssertEqual(mirror->DestScreen, 0x12, "DestScreen");
		Test::AssertEqual(Game->LoadSavedPortal(-1)->X, 96.5, "X");

		// It is not one of Game->SavedPortals[].
		Test::AssertEqual(Game->NumSavedPortals, 0, "NumSavedPortals");
		savedportal other = Game->CreateSavedPortal();
		Test::Assert(other != mirror, "not a created saved portal");
		Test::AssertEqual(other->DestScreen, 0, "created saved portal is its own");
		other->Remove();

		Test::End();
	}
}
