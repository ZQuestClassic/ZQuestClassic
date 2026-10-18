// combodata->CSet2 used the raw value and decoded negatives wrong;
// CSet2Flags used the raw value.

#include "auto/test_runner.zs"

generic script bug_combodata_cset2
{
	void run()
	{
		Test::Init();

		combodata cd = Game->LoadComboData(1);
		int old_cset2 = cd->CSet2;
		int old_flags = cd->CSet2Flags;

		cd->CSet2 = 3;
		Test::AssertEqual(cd->CSet2, 3, "combodata->CSet2 = 3");
		cd->CSet2 = -1;
		Test::AssertEqual(cd->CSet2, -1, "combodata->CSet2 = -1");
		cd->CSet2 = -8;
		Test::AssertEqual(cd->CSet2, -8, "combodata->CSet2 = -8");
		Test::AssertEqual(cd->CSet2Flags, old_flags, "combodata->CSet2 should not change CSet2Flags");
		cd->CSet2Flags = 10;
		Test::AssertEqual(cd->CSet2Flags, 10, "combodata->CSet2Flags = 10");
		Test::AssertEqual(cd->CSet2, -8, "combodata->CSet2Flags should not change CSet2");

		cd->CSet2 = old_cset2;
		cd->CSet2Flags = old_flags;

		Test::End();
	}
}
