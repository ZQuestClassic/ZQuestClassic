// Reads and writes subscreen widget arrays that only uploaded replays used to
// reach: the type-specific Flags[], CSet[] and VisibleFlags[].

#include "std.zh"
#include "auto/test_runner.zs"

generic script api_subscreenwidget
{
	void Label(char32[] what)
	{
		printf("== %s\n", what);
	}

	void run()
	{
		Test::Init();

		subscreendata sub = Game->LoadASubData(0);
		subscreenpage page = sub->Pages[0];

		// Frames have two type-specific flags.
		Label("Flags");
		subscreenwidget frame = page->CreateWidget(SUBWIDG_FRAME);
		Test::Assert(frame, "frame widget");
		frame->Flags[0] = false;
		frame->Flags[1] = true;
		Test::Assert(!frame->Flags[0] && frame->Flags[1], "flag 1 set");
		frame->Flags[0] = true;
		frame->Flags[1] = false;
		Test::Assert(frame->Flags[0] && !frame->Flags[1], "flag 0 set");

		Label("VisibleFlags");
		frame->VisibleFlags[SUBVISIB_CLOSED] = false;
		Test::Assert(!frame->VisibleFlags[SUBVISIB_CLOSED], "visible flag cleared");
		frame->VisibleFlags[SUBVISIB_CLOSED] = true;
		Test::Assert(frame->VisibleFlags[SUBVISIB_CLOSED], "visible flag set");

		// Frames have one cset, gauge pieces have four.
		Label("CSet");
		frame->CSet[0] = 5;
		Test::AssertEqual(frame->CSet[0], 5);

		subscreenwidget gauge = page->CreateWidget(SUBWIDG_LGAUGE);
		Test::Assert(gauge, "gauge widget");
		for (int i = 0; i < 4; ++i)
			gauge->CSet[i] = i + 2;
		for (int i = 0; i < 4; ++i)
			Test::AssertEqual(gauge->CSet[i], i + 2);

		Test::End();
	}
}
