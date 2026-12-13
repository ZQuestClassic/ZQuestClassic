#include "std.zh"
#include "auto/test_runner.zs"

generic script instant_reload_on_death
{
	void run()
	{
		Test::Init();

		// This replay test is funky - let it run once manually (die, reload game)
		// then hold down the A button to actually end the test. Check for A over two
		// frames: a press on the frame the test starts may not show until the next.
		for (int i = 0; i < 2; i++)
		{
			if (Input->Button[CB_A]) return;
			Waitframe();
		}

		Game->FFRules[qr_INSTANT_RESPAWN] = true;
		Hero->HP = 0;
		while (true) Waitframe();
	}
}
