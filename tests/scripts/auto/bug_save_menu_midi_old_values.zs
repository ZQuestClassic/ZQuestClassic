#include "std.zh"
#include "auto/test_runner.zs"

// The deprecated save_menu::MIDI uses the old values: -4 is the game over
// music, -3 is none (the menu keeps whatever music is playing), -2 to 0 are
// the overworld, dungeon and level 9 music, and 1 and up are the quest's own
// MIDIs. A menu with no music used to read back as 0, the level 9 music, so a
// script that saved a menu's MIDI and put it back later made it play that.
generic script bug_save_menu_midi_old_values
{
	void run()
	{
		Test::Init();

		save_menu menu = Game->LoadSaveMenu(1);
		musicdata original = menu->Music;

		menu->Music = NULL;
		Test::AssertEqual(menu->MIDI, -3, "a menu with no music has the old 'none' MIDI");
		menu->MIDI = menu->MIDI;
		Test::Assert(menu->Music == NULL, "writing the MIDI back keeps the menu with no music");

		for (int midi = -4; midi <= 3; ++midi)
		{
			menu->MIDI = midi;
			Test::AssertEqual(menu->MIDI, midi, "save_menu::MIDI reads back what was set");
		}

		menu->Music = original;
		Test::End();
	}
}
