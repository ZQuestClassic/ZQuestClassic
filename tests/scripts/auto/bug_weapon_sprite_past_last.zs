// npcdata->WeaponSprite and npc->WeaponSprite could be set past the last
// sprite, which could crash the game when the enemy fired.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_weapon_sprite_past_last
{
	void run()
	{
		Test::Init();

		npcdata nd = Game->LoadNPCData(NPC_OCTOROCK1F);
		int old_sprite = nd->WeaponSprite;
		nd->WeaponSprite = 9000;
		Test::AssertEqual(nd->WeaponSprite, 8191, "npcdata->WeaponSprite");
		nd->WeaponSprite = old_sprite;

		npc n = Screen->CreateNPC(NPC_OCTOROCK1F);
		n->WeaponSprite = 9000;
		Test::AssertEqual(n->WeaponSprite, 8191, "npc->WeaponSprite");
		n->Remove();

		Test::End();
	}
}
