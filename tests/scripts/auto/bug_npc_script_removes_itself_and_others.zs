// Regression test for an enemy's script removing its own enemy, and other enemies.
// Clearing every enemy left one behind. Enemies removed one by one left the list of
// enemies, but some were never deleted.

#include "std.zh"
#include "auto/test_runner.zs"

bool removes_itself_clear;
int removes_itself_resumes;
int removes_itself_destructors;

class RemovesItselfObject
{
	~RemovesItselfObject()
	{
		removes_itself_destructors += 1;
	}
}

npc script bug_npc_script_removes_itself_and_others_npc
{
	void run()
	{
		RemovesItselfObject object = new RemovesItselfObject();
		Waitframes(3);

		if (Screen->LoadNPC(2) == this)
		{
			if (removes_itself_clear)
			{
				Screen->ClearSprites(SL_GUYS);
			}
			else
			{
				// An enemy that removes itself with Remove() quits its script, so
				// have another script do it.
				int remover_script = Game->GetGenericScript("bug_npc_script_removes_itself_and_others_remover");
				Game->LoadGenericData(remover_script)->RunFrozen();
			}
			removes_itself_resumes += 1;
			Test::AssertEqual(Screen->NumNPCs(), 0, "every enemy is gone");
		}

		while (true)
			Waitframe();
	}
}

generic script bug_npc_script_removes_itself_and_others_remover
{
	void run()
	{
		// This removes the enemy that is running a script, then the ones before it.
		for (int i = Screen->NumNPCs(); i > 0; i--)
			Screen->LoadNPC(i)->Remove();
	}
}

generic script bug_npc_script_removes_itself_and_others
{
	void check(bool clear, int screen)
	{
		removes_itself_clear = clear;
		removes_itself_resumes = 0;
		removes_itself_destructors = 0;

		mapdata scr = Game->LoadMapData(Game->LoadDMapData(Test::TestingDmap)->Map, screen);
		for (int i = 0; i < 4; i++)
			scr->Enemy[i] = NPC_GEL;
		Player->Warp(Test::TestingDmap, screen);
		Waitframes(10);

		Test::AssertEqual(removes_itself_resumes, 1, "the script went on until it waited");
		Test::AssertEqual(Screen->NumNPCs(), 0, "every enemy is still gone");
		Test::AssertEqual(removes_itself_destructors, 4, "every enemy was deleted");
	}

	void run()
	{
		Test::Init();

		int npc_script = Game->GetNPCScript("bug_npc_script_removes_itself_and_others_npc");
		Test::Assert(npc_script > 0, "npc script exists");
		Game->LoadNPCData(NPC_GEL)->Script = npc_script;

		check(true, 0x22);
		check(false, 0x24);

		Test::End();
	}
}
