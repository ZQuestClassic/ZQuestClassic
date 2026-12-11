// The scripts of the quest the auto tests run in (tests/replays/playground/auto_tests.qst).
// That quest is generated from the classic quest template by tests/lib/auto_tests_qst.py:
// see tests/scripts/README.md.
//
// Whatever else the tests need from the quest is set up here, when the game starts.

#include "std.zh"
#include "auto/auto.zs"

global script Init
{
	void run()
	{
		// Tests start on screen 0 of this DMap, which runs the test (see TestRunner).
		dmapdata dmap = Game->LoadDMapData(Test::TestingDmap);
		dmap->Type = DMAP_OVERWORLD;
		dmap->Script = Game->GetDMapScript("TestRunner");

		// Every screen of its map (which DMap 0 also shows) is valid, and plain walkable
		// floor.
		for (int screen = 0; screen < 0x80; screen++)
		{
			mapdata m = Game->LoadMapData(dmap->Map, screen);
			m->Valid = 1;
			for (int i = 0; i < 176; i++)
			{
				m->ComboD[i] = 12;
				m->ComboC[i] = 2;
			}
		}

		// The template has one string. Tests use strings 1 to 3.
		while (Game->NumMessages < 3)
			Game->CreateMessage()->CopyStyle(Game->LoadMessageData(1));
	}
}
