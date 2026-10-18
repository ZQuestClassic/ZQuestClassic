// Writing subscreenwidget->Counter[] on a counter percent bar widget crashed
// the player.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_subscreenwidget_counter_percent_bar
{
	void run()
	{
		Test::Init();

		subscreendata sub = Game->LoadASubData(0);
		subscreenwidget w = sub->Pages[0]->CreateWidget(SUBWIDG_COUNTERPERCBAR);
		Test::Assert(w);
		w->Counter[0] = CR_BOMBS;
		Test::AssertEqual(w->Counter[0], CR_BOMBS);

		Test::End();
	}
}
