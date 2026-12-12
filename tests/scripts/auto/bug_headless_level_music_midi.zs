#include "std.zh"
#include "auto/test_runner.zs"

// Nothing plays when the player has no window (as replays in CI run), but the
// engine still has to keep track of what would be playing, since scripts can
// read it. The level music used to leave the current MIDI untouched there, so
// [Audio->MIDI] read differently than in a window.
generic script bug_headless_level_music_midi
{
	void run()
	{
		Test::Init();

		musicdata original = Screen->Music;

		// The deprecated setter finds (or makes) a music for the MIDI. It does
		// not play it.
		Screen->MIDI = 3;
		musicdata music = Screen->Music;
		Test::AssertEqual(music->MIDI, 3, "the screen's music is the MIDI");

		// Setting the music of the current screen plays it right away.
		Test::Assert(Audio->EngineMusicActive, "the engine plays the level music");
		Screen->Music = MUSIC_SILENCE;
		// Audio->MIDI is in the numbering Audio->PlayMIDI takes, which is the
		// engine's minus 6, so no MIDI (the engine's -1) reads as -7.
		Test::AssertEqual(Audio->MIDI, -7, "no MIDI plays on a silent screen");

		Screen->Music = music;
		Test::AssertEqual(Audio->MIDI, 3, "the screen's MIDI plays");

		Screen->Music = original;
		Test::End();
	}
}
