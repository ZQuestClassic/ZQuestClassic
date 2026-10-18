// Sprite data 0 was treated as invalid.

#include "auto/test_runner.zs"

generic script bug_spritedata_zero
{
	void run()
	{
		Test::Init();

		spritedata sd = Game->LoadSpriteData(0);
		int old_cset = sd->CSet;
		sd->CSet = 5;
		Test::AssertEqual(sd->CSet, 5);
		sd->CSet = old_cset;

		Test::End();
	}
}
