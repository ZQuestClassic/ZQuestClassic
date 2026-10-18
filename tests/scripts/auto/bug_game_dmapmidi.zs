// Game->DMapMIDI[] wrote the wrong MIDI (a switch fall-through), and read
// and wrote the new music system's MIDI ids as if they were the old dmap ids.

#include "auto/test_runner.zs"

generic script bug_game_dmapmidi
{
	void run()
	{
		Test::Init();

		// Game->DMapMIDI[] uses -6 for Dungeon, -3 for Level 9, -2 for
		// Overworld and 0 for None. dmapdata->MIDI uses the old dmap ids: -1,
		// 0, -2 and -3.
		dmapdata dm = Game->LoadDMapData(0);
		Game->DMapMIDI[0] = -6;
		Test::AssertEqual(Game->DMapMIDI[0], -6);
		Test::AssertEqual(dm->MIDI, -1);
		Game->DMapMIDI[0] = 0;
		Test::AssertEqual(Game->DMapMIDI[0], 0);
		Test::AssertEqual(dm->MIDI, -3);
		Game->DMapMIDI[0] = 2;
		Test::AssertEqual(Game->DMapMIDI[0], 2);
		Test::AssertEqual(dm->MIDI, 2);
		dm->MIDI = 0;
		Test::AssertEqual(Game->DMapMIDI[0], -3);
		dm->MIDI = -2;
		Test::AssertEqual(Game->DMapMIDI[0], -2);

		Test::End();
	}
}
