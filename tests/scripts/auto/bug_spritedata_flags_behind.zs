// spritedata->Flags[] was one flag short, so SPRFL_BEHIND could not be used.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_spritedata_flags_behind
{
	void run()
	{
		Test::Init();

		spritedata sd = Game->LoadSpriteData(1);
		Test::AssertEqual(SizeOfArray(sd->Flags), NUM_SPRFL);
		sd->Flags[SPRFL_BEHIND] = true;
		Test::AssertEqual(sd->Flags[SPRFL_BEHIND], true);
		Test::AssertEqual(sd->Misc & 0x10, 0x10);
		sd->Flags[SPRFL_BEHIND] = false;
		Test::AssertEqual(sd->Misc & 0x10, 0);

		Test::End();
	}
}
