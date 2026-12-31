// Regression test for loading a weapon by the UID of the other kind of weapon. This
// used to work, instead of being an error.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_load_weapon_by_uid_wrong_type
{
	void run()
	{
		Test::Init();

		lweapon lw = Screen->CreateLWeapon(LW_SCRIPT1);
		eweapon ew = Screen->CreateEWeapon(EW_SCRIPT1);
		Test::Assert(Screen->LoadLWeaponByUID(<int>lw) == lw, "an lweapon loads as one");
		Test::Assert(Screen->LoadEWeaponByUID(<int>ew) == ew, "an eweapon loads as one");
		Test::Assert(!Screen->LoadLWeaponByUID(<int>ew), "an eweapon doesn't load as an lweapon");
		Test::Assert(!Screen->LoadEWeaponByUID(<int>lw), "an lweapon doesn't load as an eweapon");

		Test::End();
	}
}
