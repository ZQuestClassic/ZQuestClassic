// Game->SwapActiveSubscreens and friends treated their (integer) indices as
// raw values, so any index but 0 was rejected as out of range.

#include "auto/test_runner.zs"

generic script bug_swap_subscreens
{
	void run()
	{
		Test::Init();

		if (Game->NumPassiveSubscreens < 2)
			Game->NumPassiveSubscreens = 2;
		Game->LoadPSubData(0)->SetName("first");
		Game->LoadPSubData(1)->SetName("second");
		Game->SwapPassiveSubscreens(0, 1);
		char32 name[1];
		Game->LoadPSubData(0)->GetName(name);
		Test::AssertEqual(strcmp(name, "second"), 0);
		Game->LoadPSubData(1)->GetName(name);
		Test::AssertEqual(strcmp(name, "first"), 0);

		Test::End();
	}
}
