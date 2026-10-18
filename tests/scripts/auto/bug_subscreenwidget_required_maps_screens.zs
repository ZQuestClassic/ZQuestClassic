// subscreenwidget->RequiredMaps[] and RequiredScreens[] read and wrote each
// other's data.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_subscreenwidget_required_maps_screens
{
	void run()
	{
		Test::Init();

		subscreendata sub = Game->LoadASubData(0);
		subscreenwidget w = sub->Pages[0]->CreateWidget(SUBWIDG_COUNTERPERCBAR);
		Test::Assert(w);
		// Indexed by map number, which starts at 1.
		Test::AssertEqual(SizeOfArray(w->RequiredMaps), 256);
		Test::AssertEqual(SizeOfArray(w->RequiredScreens), 128);
		w->RequiredMaps[255] = true;
		Test::AssertEqual(w->RequiredMaps[255], true);
		w->RequiredScreens[100] = true;
		Test::AssertEqual(w->RequiredScreens[100], true);
		Test::AssertEqual(w->RequiredMaps[100], false);

		Test::End();
	}
}
