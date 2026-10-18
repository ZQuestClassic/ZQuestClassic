// npcdata->InitD[] and WeaponInitD[] were bounded to 0 - 21.4747.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_npcdata_initd_limits
{
	void run()
	{
		Test::Init();

		npcdata nd = Game->LoadNPCData(NPC_ARMOS);
		nd->InitD[0] = 50;
		Test::AssertEqual(nd->InitD[0], 50);
		nd->InitD[1] = -2.5;
		Test::AssertEqual(nd->InitD[1], -2.5);
		nd->WeaponInitD[0] = 1000;
		Test::AssertEqual(nd->WeaponInitD[0], 1000);

		Test::End();
	}
}
