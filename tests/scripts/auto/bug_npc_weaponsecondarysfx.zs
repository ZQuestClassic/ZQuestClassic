// Reading or writing npc->WeaponSecondarySFX or npcdata->WeaponSecondarySFX
// crashed the player.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_npc_weaponsecondarysfx
{
	void run()
	{
		Test::Init();

		npcdata nd = Game->LoadNPCData(NPC_ARMOS);
		nd->WeaponSecondarySFX = 20;
		Test::AssertEqual(nd->WeaponSecondarySFX, 20);

		npc n = Screen->CreateNPC(NPC_ARMOS);
		n->WeaponSecondarySFX = 30;
		Test::AssertEqual(n->WeaponSecondarySFX, 30);
		n->Remove();

		Test::End();
	}
}
