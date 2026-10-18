// dropsetdata->Items[] and Chances[] treated dropset 0 as invalid.

#include "auto/test_runner.zs"

generic script bug_dropsetdata_zero
{
	void run()
	{
		Test::Init();

		dropsetdata d = Game->LoadDropset(0);
		int old_item = d->Items[0];
		int old_chance = d->Chances[0];
		d->Items[0] = 7;
		d->Chances[0] = 3;
		Test::AssertEqual(d->Items[0], 7);
		Test::AssertEqual(d->Chances[0], 3);
		d->Items[0] = old_item;
		d->Chances[0] = old_chance;

		Test::End();
	}
}
