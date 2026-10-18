// subscreenwidget->PageTransArgs[] was bounded to 0 - 0.0255.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_subscreenwidget_pagetransargs
{
	void run()
	{
		Test::Init();

		subscreendata sub = Game->LoadASubData(0);
		subscreenwidget w = sub->Pages[0]->CreateWidget(SUBWIDG_COUNTERPERCBAR);
		Test::Assert(w);
		w->PageTransType = TRANS_TY_PIXEL;
		w->PageTransArgs[TRANS_PIXEL_ARG_DURATION] = 30;
		Test::AssertEqual(w->PageTransArgs[TRANS_PIXEL_ARG_DURATION], 30);

		Test::End();
	}
}
