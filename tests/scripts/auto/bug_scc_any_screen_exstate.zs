#include "std.zh"
#include "auto/test_runner.zs"

// The string codes for the ExState of any screen used the current screen instead.
generic script bug_scc_any_screen_exstate
{
	const int STATE = 4;

	void run()
	{
		Test::Init();

		int map = Game->LoadDMapData(Test::TestingDmap)->Map + 1;
		int screen = 0x12;
		mapdata m = Game->LoadMapData(map, screen);

		playMessage("\\SetAnyScreenExState\\%d\\%d\\4\\1\\", map, screen);
		Test::Assert(m->ExState[STATE], "set");
		Test::Assert(!Screen->ExState[STATE], "current screen is not set");

		// Switches to string 2 if the state is set.
		Game->MCounter[CR_SCRIPT1] = 1;
		Game->Counter[CR_SCRIPT1] = 0;
		Game->LoadMessageData(2)->Set("switched\\CounterSet\\7\\1\\");
		playMessage("\\GoIfAnyScreenExState\\%d\\%d\\4\\1\\2\\", map, screen);
		Test::AssertEqual(Game->Counter[CR_SCRIPT1], 1, "switched strings");

		playMessage("\\SetAnyScreenExState\\%d\\%d\\4\\0\\", map, screen);
		Test::Assert(!m->ExState[STATE], "unset");

		Test::End();
	}

	void playMessage(char32[] format, int map, int screen)
	{
		char32 str[100];
		sprintf(str, format, map, screen);
		messagedata msg = Game->LoadMessageData(1);
		msg->Set(str);
		msg->Next = 0;
		Screen->Message(1);
		while (Screen->ShowingMessage)
		{
			WaitTo(SCR_TIMING_POST_DRAW);
			Input->Button[CB_A] = true;
			Waitframe();
		}
	}
}
