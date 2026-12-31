// Regression test for an enemy script that removes its own enemy the first time
// it runs. Enemies loaded with the screen run their script right away, and the
// player crashed using the enemy afterwards if it was the only one. If it wasn't,
// another enemy's script could skip a frame.

#include "std.zh"
#include "auto/test_runner.zs"

int remove_first_frame_runs = 0;
int remove_first_frame_bystander_runs = 0;

npc script bug_npc_script_remove_first_frame_npc
{
	void run()
	{
		remove_first_frame_runs += 1;
		this->Remove();
	}
}

npc script bug_npc_script_remove_first_frame_bystander
{
	void run()
	{
		while (true)
		{
			remove_first_frame_bystander_runs += 1;
			Waitframe();
		}
	}
}

generic script bug_npc_script_remove_first_frame
{
	void setEnemies(int screen, int enemy1, int enemy2)
	{
		int map = Game->LoadDMapData(Test::TestingDmap)->Map;
		mapdata scr = Game->LoadMapData(map, screen);
		scr->Enemy[0] = enemy1;
		scr->Enemy[1] = enemy2;
	}

	void run()
	{
		Test::Init();

		int npc_script = Game->GetNPCScript("bug_npc_script_remove_first_frame_npc");
		Test::Assert(npc_script > 0, "npc script exists");
		Game->LoadNPCData(NPC_GEL)->Script = npc_script;

		// The only enemies on the screen all remove themselves.
		setEnemies(0x22, NPC_GEL, NPC_GEL);
		Player->Warp(Test::TestingDmap, 0x22);
		Waitframes(10);
		Test::AssertEqual(remove_first_frame_runs, 2, "both scripts ran once");
		Test::AssertEqual(Screen->NumNPCs(), 0, "both enemies removed themselves");

		// The same, when a script loads the enemies.
		Screen->SpawnScreenEnemies();
		Waitframes(10);
		Test::AssertEqual(remove_first_frame_runs, 4, "both scripts ran again");
		Test::AssertEqual(Screen->NumNPCs(), 0, "both spawned enemies removed themselves");

		// Another enemy loaded before it is left alone.
		int bystander_script = Game->GetNPCScript("bug_npc_script_remove_first_frame_bystander");
		Test::Assert(bystander_script > 0, "bystander script exists");
		Game->LoadNPCData(NPC_OCTOROCK1S)->Script = bystander_script;
		setEnemies(0x24, NPC_OCTOROCK1S, NPC_GEL);
		Player->Warp(Test::TestingDmap, 0x24);
		Waitframes(10);
		Test::AssertEqual(remove_first_frame_runs, 5, "the script ran once");
		Test::AssertEqual(Screen->NumNPCs(), 1, "only the scripted enemy was removed");
		Test::AssertEqual(Screen->LoadNPC(1)->ID, NPC_OCTOROCK1S, "the other enemy is still there");

		// Its script also runs every frame while a script loads more enemies.
		Screen->Enemy[0] = NPC_GEL;
		Screen->Enemy[1] = 0;
		int bystander_runs = remove_first_frame_bystander_runs;
		Screen->SpawnScreenEnemies();
		Waitframes(10);
		Test::AssertEqual(remove_first_frame_runs, 6, "the script ran once more");
		Test::AssertEqual(remove_first_frame_bystander_runs - bystander_runs, 10, "the other enemy's script ran every frame");

		Test::End();
	}
}
