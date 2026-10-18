// Fixed-point combotrigger variables read back as their integer part / 10000.

#include "auto/test_runner.zs"

generic script bug_combotrigger_fixed_point
{
	void run()
	{
		Test::Init();

		combodata cd = Game->LoadComboData(1);
		int old_num = cd->NumTriggers;
		if (cd->NumTriggers < 1)
			cd->NumTriggers = 1;

		combotrigger t = cd->Triggers[0];
		t->DestHeroX = 32.5;
		Test::AssertEqual(t->DestHeroX, 32.5, "combotrigger->DestHeroX");
		t->ReqHeroJump = -1.25;
		Test::AssertEqual(t->ReqHeroJump, -1.25, "combotrigger->ReqHeroJump");
		t->ForceIceVx = 2.5;
		Test::AssertEqual(t->ForceIceVx, 2.5, "combotrigger->ForceIceVx");
		t->GravityStrength = 0.5;
		Test::AssertEqual(t->GravityStrength, 0.5, "combotrigger->GravityStrength");

		t->DestHeroX = 0;
		t->ReqHeroJump = 0;
		t->ForceIceVx = 0;
		t->GravityStrength = 0;
		cd->NumTriggers = old_num;

		Test::End();
	}
}
