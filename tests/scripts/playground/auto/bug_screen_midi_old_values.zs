#include "std.zh"
#include "auto/test_runner.zs"

// The deprecated Screen->MIDI and mapdata->MIDI still speak the old values:
// -4 uses the dmap's music, -3 is no music, -2 to 0 are the built-in MIDIs
// (overworld, dungeon, level 9) and 1 and up are the quest's own MIDIs. A
// screen with no music used to read back as 0, the level 9 music, so a script
// that saved a silent screen's MIDI and put it back later made it play that.
generic script bug_screen_midi_old_values
{
	void run()
	{
		Test::Init();

		musicdata original = Screen->Music;
		// The quest's own copy of the screen, which Screen-> does not change.
		mapdata m = Game->LoadMapData(Game->CurMap, Game->CurScreen);
		musicdata originalMap = m->Music;

		for (int midi = -4; midi <= 3; ++midi)
		{
			Screen->MIDI = midi;
			m->MIDI = midi;
			printf("MIDI = %d: Screen reads %d, mapdata reads %d\n", midi, Screen->MIDI, m->MIDI);
			Test::AssertEqual(Screen->MIDI, midi, "Screen->MIDI reads back what was set");
			Test::AssertEqual(m->MIDI, midi, "mapdata->MIDI reads back what was set");
		}

		Screen->Music = original;
		m->Music = originalMap;
		Test::End();
	}
}
