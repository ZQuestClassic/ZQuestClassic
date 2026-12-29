#include "std.zh"
#include "auto/test_runner.zs"

// Starting a test on a return square that isn't placed puts the player in the middle of the
// screen. Continuing put them in the top left corner instead.
bool test_mode_continued = false;

// Game->Continue() ends the calling script, and the test must keep running.
generic script test_mode_continue_trigger
{
	void run()
	{
		Game->Continue();
	}
}

generic script bug_test_mode_continue_position
{
	void run()
	{
		printf("position: %d, %d\n", Hero->X, Hero->Y);
		Test::Init();

		if (!test_mode_continued)
		{
			Test::AssertEqual(Screen->WarpReturnX[0], 0, "return square A is not placed");
			Test::AssertEqual(Screen->WarpReturnY[0], 0, "return square A is not placed");
			test_mode_continued = true;
			// The test runner runs this script again after the continue.
			Game->LoadGenericData(Game->GetGenericScript("test_mode_continue_trigger"))->Running = true;
			while (true) Waitframe();
		}

		Test::AssertEqual(Hero->X, 128, "x after continuing");
		Test::AssertEqual(Hero->Y, 80, "y after continuing");

		Test::End();
	}
}
