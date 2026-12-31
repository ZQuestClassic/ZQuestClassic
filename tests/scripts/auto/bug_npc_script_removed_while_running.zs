// Regression test for an enemy being removed while its script is running, by
// the script of another enemy. The first enemy's script loads the second enemy
// the first time it runs, which runs the second enemy's script right away. The
// player crashed when it went back to running the first enemy's script.

#include "std.zh"
#include "auto/test_runner.zs"

int removed_while_running_resumes = 0;
int removed_while_running_removals = 0;

npc script bug_npc_script_removed_while_running_loader
{
	void run()
	{
		int values[4] = {1, 2, 3, 4};
		Screen->Enemy[0] = NPC_KEESE1;
		Screen->SpawnScreenEnemies();

		// This enemy is gone now, but its script goes on until it waits.
		int sum = 0;
		for (int i = 0; i < 4; i++)
			sum += values[i];
		Test::AssertEqual(sum, 10, "the script's array is intact");
		removed_while_running_resumes += 1;

		Waitframe();
		Test::Fail("the script of a removed enemy should not run again");
	}
}

npc script bug_npc_script_removed_while_running_remover
{
	void run()
	{
		for (int i = Screen->NumNPCs(); i > 0; i--)
		{
			npc n = Screen->LoadNPC(i);
			if (n->ID == NPC_GEL)
			{
				n->Remove();
				removed_while_running_removals += 1;
			}
		}

		// The enemy that is running this is also removed, on odd rounds.
		if (removed_while_running_removals % 2)
			this->Remove();
	}
}

generic script bug_npc_script_removed_while_running
{
	void run()
	{
		Test::Init();

		int loader_script = Game->GetNPCScript("bug_npc_script_removed_while_running_loader");
		int remover_script = Game->GetNPCScript("bug_npc_script_removed_while_running_remover");
		Test::Assert(loader_script > 0, "loader script exists");
		Test::Assert(remover_script > 0, "remover script exists");
		Game->LoadNPCData(NPC_GEL)->Script = loader_script;
		Game->LoadNPCData(NPC_KEESE1)->Script = remover_script;

		int map = Game->LoadDMapData(Test::TestingDmap)->Map;
		for (int round = 1; round <= 4; round++)
		{
			int screen = 0x20 + round * 2;
			Game->LoadMapData(map, screen)->Enemy[0] = NPC_GEL;
			Player->Warp(Test::TestingDmap, screen);
			Waitframes(10);

			Test::AssertEqual(removed_while_running_removals, round, "the first enemy was removed");
			Test::AssertEqual(removed_while_running_resumes, round, "its script ran until it waited");
			Test::AssertEqual(Screen->NumNPCs(), round % 2 ? 0 : 1, "only the expected enemies are left");
		}

		Test::End();
	}
}
