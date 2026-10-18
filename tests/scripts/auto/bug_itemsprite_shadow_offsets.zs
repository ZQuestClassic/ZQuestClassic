// itemsprite->ShadowXOffset and ShadowYOffset read back each other's value.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_itemsprite_shadow_offsets
{
	void run()
	{
		Test::Init();

		itemsprite it = Screen->CreateItem(I_RUPEE1);
		it->ShadowXOffset = 3;
		it->ShadowYOffset = 5;
		Test::AssertEqual(it->ShadowXOffset, 3, "itemsprite->ShadowXOffset");
		Test::AssertEqual(it->ShadowYOffset, 5, "itemsprite->ShadowYOffset");
		it->Remove();

		Test::End();
	}
}
