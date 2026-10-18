// Hero->SetItemSlot() with the Y slot made the X button use that item.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_setitemslot_y_button
{
	void run()
	{
		Test::Init();

		bool old_rule = Game->FFRules[qr_SET_XBUTTON_ITEMS];
		Game->FFRules[qr_SET_XBUTTON_ITEMS] = true;

		// Two otherwise unused boomerang items. Which one the X button used shows
		// up as the boomerang weapon's parent item.
		int a = 1000;
		int b = 1001;
		for (int id = a; id <= b; id++)
		{
			itemdata data = Game->LoadItemData(id);
			data->Type = IC_BRANG;
			Hero->Item[id] = true;
		}
		Hero->ItemX = a;
		Hero->SetItemSlot(b, ITM_SLOT_Y, ITM_REQUIRE_NONE);
		Test::AssertEqual(Hero->ItemY, b, "Hero->SetItemSlot should set the Y button item");
		Test::AssertEqual(Hero->ItemX, a, "Hero->SetItemSlot should not change the X button item");

		// Press the button after the engine reads the real inputs, which would
		// otherwise replace it.
		WaitTo(SCR_TIMING_POST_POLL_INPUT);
		Hero->InputEx1 = true;
		Waitframe();

		lweapon brang;
		for (int i = Screen->NumLWeapons(); i > 0; i--)
		{
			lweapon w = Screen->LoadLWeapon(i);
			if (w->Type == LW_BRANG)
				brang = w;
		}
		Test::Assert(brang, "the X button should throw a boomerang");
		Test::AssertEqual(brang->Parent, a, "the X button should use its own item");
		brang->Remove();

		Hero->ItemX = -1;
		Hero->ItemY = -1;
		for (int id = a; id <= b; id++)
		{
			itemdata data = Game->LoadItemData(id);
			data->Type = 0;
			Hero->Item[id] = false;
		}
		Game->FFRules[qr_SET_XBUTTON_ITEMS] = old_rule;

		Test::End();
	}
}
