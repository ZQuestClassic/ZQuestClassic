// Regression test for an eweapon that is reflected by a mirror and blocked on the same
// frame. The eweapon before it was removed instead.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_reflect_removes_other_weapon
{
	void run()
	{
		Test::Init();

		Game->FFRules[qr_OLD_WEAPON_REFLECTION] = false;
		Game->FFRules[qr_WEAPONS_EXTRA_DEATH_FRAME] = false;
		Player->X = 16;
		Player->Y = 144;

		// A combo that blocks weapons, on top of a mirror.
		Screen->ComboD[90] = 65000;
		Game->LoadComboData(65000)->Type = CT_MIRROR;
		Game->LoadComboData(64999)->Type = CT_BLOCKALL;
		ffc block = Screen->LoadFFC(1);
		block->Data = 64999;
		block->X = 160;
		block->Y = 80;

		eweapon other = Screen->CreateEWeapon(EW_SCRIPT1);
		other->X = 16;
		other->Y = 16;
		eweapon magic = Screen->CreateEWeapon(EW_MAGIC);
		magic->X = 112;
		magic->Y = 80;
		magic->Dir = DIR_RIGHT;
		magic->Step = 200;
		Waitframes(60);

		Test::Assert(!magic->isValid(), "the reflected weapon was removed");
		Test::Assert(other->isValid(), "the other weapon was not");

		Test::End();
	}
}
