// npcdata->SizeFlags was declared as a bool, so any value set became just
// SZFLAG_TILEWIDTH, and it could not be read back as an int.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_npcdata_size_flags
{
	void run()
	{
		Test::Init();

		npcdata nd = Game->LoadNPCData(NPC_OCTOROCK1S);
		nd->HitWidth = 32;
		nd->HitHeight = 24;
		nd->TileWidth = 2;

		nd->SizeFlags = SZFLAG_HIT_WIDTH | SZFLAG_HIT_HEIGHT;
		Test::AssertEqual(nd->SizeFlags, SZFLAG_HIT_WIDTH | SZFLAG_HIT_HEIGHT, "npcdata->SizeFlags");
		Test::Assert(nd->SizeFlags & SZFLAG_HIT_WIDTH, "SZFLAG_HIT_WIDTH is set");
		Test::Assert(!(nd->SizeFlags & SZFLAG_TILEWIDTH), "SZFLAG_TILEWIDTH is not set");

		// Only the sizes whose flags are set apply to a new npc.
		npc n = Screen->CreateNPC(NPC_OCTOROCK1S);
		Test::AssertEqual(n->HitWidth, 32, "npc->HitWidth");
		Test::AssertEqual(n->HitHeight, 24, "npc->HitHeight");
		Test::AssertEqual(n->TileWidth, 1, "npc->TileWidth");
		Remove(n);

		nd->SizeFlags = SZFLAG_ALL;
		Test::AssertEqual(nd->SizeFlags, SZFLAG_ALL, "npcdata->SizeFlags all");
		nd->SizeFlags = 0;
		Test::AssertEqual(nd->SizeFlags, 0, "npcdata->SizeFlags none");

		Test::End();
	}
}
