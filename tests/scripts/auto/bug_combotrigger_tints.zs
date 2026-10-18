// With 6-bit script colors, combo trigger tints read back as their 8-bit
// values.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_combotrigger_tints
{
	void run()
	{
		Test::Init();

		bool old_rule = Game->FFRules[qr_SCRIPTS_6_BIT_COLOR];
		Game->FFRules[qr_SCRIPTS_6_BIT_COLOR] = true;

		combodata cd = Game->LoadComboData(1);
		int old_num = cd->NumTriggers;
		if (cd->NumTriggers < 1)
			cd->NumTriggers = 1;

		cd->TrigTintR = 10;
		Test::AssertEqual(cd->TrigTintR, 10, "combodata->TrigTintR");

		combotrigger t = cd->Triggers[0];
		t->TintG = -16;
		Test::AssertEqual(t->TintG, -16, "combotrigger->TintG");

		cd->TrigTintR = 0;
		t->TintG = 0;
		cd->NumTriggers = old_num;
		Game->FFRules[qr_SCRIPTS_6_BIT_COLOR] = old_rule;

		Test::End();
	}
}
