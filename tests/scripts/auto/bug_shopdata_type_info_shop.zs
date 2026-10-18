// shopdata->Type said the first info shop was an item shop.

#include "auto/test_runner.zs"

generic script bug_shopdata_type_info_shop
{
	void run()
	{
		Test::Init();

		Test::AssertEqual(Game->LoadShopData(255)->Type, 1, "last item shop");
		Test::AssertEqual(Game->LoadInfoShopData(0)->Type, 2, "first info shop");
		Test::AssertEqual(Game->LoadInfoShopData(255)->Type, 2, "last info shop");

		Test::End();
	}
}
