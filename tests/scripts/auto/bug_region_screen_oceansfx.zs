// In a region, setting Screen->OceanSFX was ignored unless Screen was the
// Hero's screen.

#include "auto/test_runner.zs"

generic script bug_region_screen_oceansfx
{
	void run()
	{
		Test::Init();

		Test::loadRegion(0, 2);
		Hero->X = 256 + 120;
		Hero->Y = 80;
		Waitframes(2);
		Test::AssertEqual(Screen->Index, 0, "Screen should be the region's top-left screen");
		Test::AssertEqual(Hero->CurrentScreen, 1, "Hero should be on screen 1");

		int old = Screen->OceanSFX;
		Screen->OceanSFX = 5;
		Test::AssertEqual(Screen->OceanSFX, 5, "Screen->OceanSFX");
		Screen->OceanSFX = old;

		Test::reset(0);

		Test::End();
	}
}
