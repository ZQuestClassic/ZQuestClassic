// Setting eweapon->Vx/Vy truncated the speed to whole pixels per frame.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_eweapon_vx_vy_fractional
{
	void run()
	{
		Test::Init();

		eweapon e = Screen->CreateEWeapon(EW_ARROW);
		e->Vx = 0.5;
		Test::AssertEqual(e->Vx, 0.5, "eweapon->Vx");
		e->Vy = 0.25;
		Test::AssertEqual(e->Vy, 0.25, "eweapon->Vy");
		e->Remove();

		Test::End();
	}
}
