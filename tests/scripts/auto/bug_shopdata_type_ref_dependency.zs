// shopdata->Type didn't declare that it reads the shopdata pointer, so the
// optimizer moved a read of it past the load of another shop, and it returned
// that shop's type. Only fails with -optimize-zasm-experimental (as the replay
// tests run). The debugger showed the wrong shop's Type for the same reason.
//
// Found by scripts/check_register_deps.py, which checks that what the ZASM
// register table says each register's getter/setter reads matches the engine
// code.

#include "auto/test_runner.zs"

generic script bug_shopdata_type_ref_dependency
{
	void run()
	{
		Test::Init();

		shopdata item_shop = Game->LoadShopData(0);
		shopdata info_shop = Game->LoadInfoShopData(1);

		// Both reads stay alive while the other shop is loaded.
		int a = item_shop->Type + info_shop->Type * 10;
		Test::AssertEqual(a, 21, "Type + Type");
		Test::Assert(item_shop->Type != info_shop->Type, "Type != Type");
		Test::AssertEqual(item_shop->Type, 1);
		Test::AssertEqual(info_shop->Type, 2);

		Test::End();
	}
}
