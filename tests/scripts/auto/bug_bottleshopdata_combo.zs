// bottleshopdata->Combo[] was bounded to the number of counters instead of
// the number of combos.

#include "auto/test_runner.zs"

generic script bug_bottleshopdata_combo
{
	void run()
	{
		Test::Init();

		bottleshopdata shop = Game->LoadBottleShopData(0);
		shop->Combo[0] = 500;
		Test::AssertEqual(shop->Combo[0], 500);

		Test::End();
	}
}
