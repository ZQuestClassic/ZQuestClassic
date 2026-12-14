// combodata->Script could be set past the last combo script.

#include "auto/test_runner.zs"

generic script bug_combodata_script_past_last
{
	void run()
	{
		Test::Init();

		combodata cd = Game->LoadComboData(1);
		int old_script = cd->Script;
		cd->Script = 30000;
		Test::AssertEqual(cd->Script, 511, "combodata->Script");
		cd->Script = old_script;

		Test::End();
	}
}
