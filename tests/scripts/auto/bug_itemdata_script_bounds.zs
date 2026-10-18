// The itemdata script variables clamped to 256, one past the last script.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_itemdata_script_bounds
{
	void run()
	{
		Test::Init();

		itemdata id = Game->LoadItemData(I_RUPEE1);
		int old_script = id->Script;
		int old_pscript = id->PScript;
		int old_sprite_script = id->SpriteScript;

		id->Script = 1000;
		Test::AssertEqual(id->Script, 255, "itemdata->Script");
		id->PScript = 1000;
		Test::AssertEqual(id->PScript, 255, "itemdata->PScript");
		id->SpriteScript = 1000;
		Test::AssertEqual(id->SpriteScript, 255, "itemdata->SpriteScript");

		id->Script = old_script;
		id->PScript = old_pscript;
		id->SpriteScript = old_sprite_script;

		Test::End();
	}
}
