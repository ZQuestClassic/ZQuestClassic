// sprite->ShadowXOffset/ShadowYOffset overflowed past 21 pixels.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_sprite_shadow_offsets
{
	void run()
	{
		Test::Init();

		npc n = Screen->CreateNPC(NPC_DARKNUT1);
		n->ShadowXOffset = 30;
		Test::AssertEqual(n->ShadowXOffset, 30, "sprite->ShadowXOffset");
		n->ShadowYOffset = -40;
		Test::AssertEqual(n->ShadowYOffset, -40, "sprite->ShadowYOffset");
		n->Remove();

		Test::End();
	}
}
