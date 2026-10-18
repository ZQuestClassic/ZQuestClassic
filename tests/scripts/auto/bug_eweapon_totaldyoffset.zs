// eweapon->TotalDYOffset didn't scale the Y offset.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_eweapon_totaldyoffset
{
	void run()
	{
		Test::Init();

		eweapon e = Screen->CreateEWeapon(EW_ARROW);
		e->DrawYOffset = 8;
		Test::AssertEqual(e->TotalDYOffset, 8);
		e->Remove();

		Test::End();
	}
}
