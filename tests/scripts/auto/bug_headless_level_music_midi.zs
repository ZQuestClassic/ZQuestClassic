#include "std.zh"
#include "auto/test_runner.zs"

// Nothing plays when the player has no window (as replays in CI run), but the
// engine still has to keep track of what would be playing, since scripts can
// read it. The level music and Audio->PlayMIDI used to leave the current MIDI
// untouched there, so Audio->MIDI read differently than in a window.
generic script bug_headless_level_music_midi
{
	void run()
	{
		Test::Init();

		int map = Game->LoadDMapData(Test::TestingDmap)->Map;
		mapdata dest = Game->LoadMapData(map, 1);
		dest->Valid = 1;
		dest->MIDI = 2;

		Audio->PlayMIDI(5);
		Test::AssertEqual(Audio->MIDI, 5, "the script's MIDI plays");

		// Stopping the music reads as no MIDI, which is -7 in the numbering
		// Audio->PlayMIDI takes.
		Audio->PlayMIDI(0);
		Test::AssertEqual(Audio->MIDI, -7, "no MIDI plays");

		// Arriving on a screen plays its music.
		Player->Warp(Test::TestingDmap, 1);
		Waitframe();
		Test::AssertEqual(Audio->MIDI, 2, "the new screen's MIDI plays");

		Test::End();
	}
}
