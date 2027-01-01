#include "std.zh"
#include "auto/test_runner.zs"

// When a weapon that acts as a sword cut an FFC, the settings of the combo below the FFC were used.
generic script bug_sword_weapon_cut_ffc
{
	const int CMB_BUSH = 3140;
	const int CMB_FLOOR = 3141;
	const int ITEM_BUSH = 4;
	const int ITEM_FLOOR = 5;
	const int POS = 84;

	void run()
	{
		Test::Init();

		setupDrop(CMB_BUSH, CT_BUSHC, ITEM_BUSH);
		setupDrop(CMB_FLOOR, CT_NONE, ITEM_FLOOR);
		Screen->ComboD[POS] = CMB_FLOOR;

		ffc f = Screen->LoadFFC(1);
		f->Data = CMB_BUSH;
		f->X = ComboX(POS);
		f->Y = ComboY(POS);
		Waitframe();

		lweapon w = Screen->CreateLWeapon(LW_SCRIPT1);
		w->X = ComboX(POS);
		w->Y = ComboY(POS);
		w->Weapon = LW_SWORD;
		w->DeadState = 2;
		Waitframes(2);

		Test::Assert(f->Data != CMB_BUSH, "the FFC is cut");
		Test::AssertEqual(Screen->ComboD[POS], CMB_FLOOR, "the combo below is not cut");
		Test::AssertEqual(Screen->NumItems(), 1, "items dropped");
		Test::AssertEqual(Screen->LoadItem(1)->ID, ITEM_BUSH, "item dropped");

		Test::End();
	}

	void setupDrop(int combo_id, int type, int item_id)
	{
		combodata cd = Game->LoadComboData(combo_id);
		cd->Type = type;
		cd->Walk = 0;
		for (int i = 0; i < 16; i += 1)
			cd->Flags[i] = false;
		cd->Flags[1] = true; // Drops an item,
		cd->Flags[10] = true; // which is the one in Attribytes[1].
		cd->Attribytes[1] = item_id;
	}
}
