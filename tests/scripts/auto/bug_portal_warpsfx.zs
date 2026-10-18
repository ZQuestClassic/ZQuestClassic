// portal->WarpSFX and WarpEffect read back as 0 or 1.

#include "auto/test_runner.zs"

generic script bug_portal_warpsfx
{
	void run()
	{
		Test::Init();

		portal p = Screen->CreatePortal();
		p->WarpSFX = 5;
		Test::AssertEqual(p->WarpSFX, 5, "portal->WarpSFX");
		p->WarpEffect = 2;
		Test::AssertEqual(p->WarpEffect, 2, "portal->WarpEffect");
		p->Remove();

		Test::End();
	}
}
