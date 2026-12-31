// Regression test for a mirror reflecting an eweapon, which turns it into an lweapon,
// when there is no room for another lweapon. The player crashed because the weapon was
// deleted while it was animating.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_reflect_full_weapon_list
{
	void run()
	{
		Test::Init();

		Game->FFRules[qr_OLD_WEAPON_REFLECTION] = false;
		Game->FFRules[qr_WEAPONS_EXTRA_DEATH_FRAME] = false;
		Player->X = 16;
		Player->Y = 144;
		Screen->ComboD[90] = 65000;
		Game->LoadComboData(65000)->Type = CT_MIRROR;

		Game->MaxLWeapons(1);
		lweapon other = Screen->CreateLWeapon(LW_SCRIPT1);
		other->X = 16;
		other->Y = 16;
		eweapon arrow = Screen->CreateEWeapon(EW_ARROW);
		arrow->X = 112;
		arrow->Y = 80;
		arrow->Dir = DIR_RIGHT;
		arrow->Step = 200;
		Waitframes(60);

		Test::Assert(!arrow->isValid(), "the arrow was removed");
		Test::Assert(other->isValid(), "the other weapon was not");
		Test::AssertEqual(Screen->NumLWeapons(), 1, "number of lweapons");
		Test::AssertEqual(Screen->NumEWeapons(), 0, "number of eweapons");

		Test::End();
	}
}
