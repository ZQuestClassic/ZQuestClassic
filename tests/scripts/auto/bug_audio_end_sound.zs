#include "std.zh"
#include "auto/test_runner.zs"

// Audio->EndSound, PauseSound and ResumeSound ignored the sound they were given. Tests play no
// sound, so this passes invalid ones: each should log an error with the number it was given.
generic script bug_audio_end_sound
{
	void run()
	{
		Test::Init();

		Audio->EndSound(-2);
		Audio->PauseSound(-3);
		Audio->ResumeSound(-4);

		Audio->EndSound(2);
		Audio->PauseSound(3);
		Audio->ResumeSound(4);

		Test::End();
	}
}
