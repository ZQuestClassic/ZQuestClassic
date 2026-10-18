// The combotrigger screen state arrays were 256 long, instead of one element
// per screen state.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_combotrigger_screen_state_sizes
{
	void run()
	{
		Test::Init();

		combodata cd = Game->LoadComboData(5000);
		cd->NumTriggers = 1;
		combotrigger t = cd->Triggers[0];
		Test::AssertEqual(SizeOfArray(t->ReqScreenState), ST_NO_ENEMIES_RETURN + 1);
		Test::AssertEqual(SizeOfArray(t->UnreqScreenState), ST_NO_ENEMIES_RETURN + 1);
		Test::AssertEqual(SizeOfArray(t->ReqScreenExState), 32);
		Test::AssertEqual(SizeOfArray(t->UnreqScreenExState), 32);
		t->ReqScreenExState[31] = true;
		Test::AssertEqual(t->ReqScreenExState[31], true);
		cd->NumTriggers = 0;

		Test::End();
	}
}
