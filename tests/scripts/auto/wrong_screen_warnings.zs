#include "std.zh"
#include "auto/test_runner.zs"

// Some Game functions use a screen of another map or dmap if given a screen that doesn't exist.
// Quests depend on that, so it still works, but is logged once per screen.
generic script wrong_screen_warnings
{
	void run()
	{
		Test::Init();

		int dmap = Test::TestingDmap;
		int map = Game->LoadDMapData(dmap)->Map + 1;

		// Each should be logged once.
		for (int i = 0; i < 3; i += 1)
		{
			Game->SetDMapScreenD(dmap, 0x81, 1, 5);
			Test::AssertEqual(Game->GetDMapScreenD(dmap + 1, 0x01, 1), 5, "SetDMapScreenD");
			Test::AssertEqual(Game->GetDMapScreenD(dmap, 0x81, 1), 5, "GetDMapScreenD");
			Game->SetScreenD(0x82, 1, 6);
			Test::AssertEqual(Game->GetDMapScreenD(dmap + 1, 0x02, 1), 6, "SetScreenD");
			Test::AssertEqual(Game->GetScreenD(0x82, 1), 6, "GetScreenD");

			Game->SetComboData(map, -1, 5, 10);
			Test::AssertEqual(Game->GetComboData(map - 1, 0x87, 5), 10, "SetComboData");
			Test::AssertEqual(Game->GetComboData(map, -1, 5), 10, "GetComboData");
			Waitframe();
		}

		// Another screen is logged too.
		Game->SetDMapScreenD(dmap, -1, 1, 7);
		Test::AssertEqual(Game->GetDMapScreenD(dmap - 1, 0x7F, 1), 7, "SetDMapScreenD with a negative screen");

		Game->SetComboType(map, -1, 5, CT_NONE);
		Game->SetComboInherentFlag(map, -1, 5, CF_NONE);
		Game->SetComboSolid(map, -1, 5, 0);

		Test::End();
	}
}
