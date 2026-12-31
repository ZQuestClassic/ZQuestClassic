// Regression test for an object's destructor removing enemies, when it runs because
// the enemy whose script owns the object is being deleted. That enemy was still in
// the list of enemies, so it was deleted twice.

#include "std.zh"
#include "auto/test_runner.zs"

enum
{
	DESTRUCTOR_REMOVES_ALL,
	DESTRUCTOR_REMOVES_FIRST,
	DESTRUCTOR_REMOVES_NOTHING
};

int destructor_removes_mode;
int destructor_removes_count;

class DestructorRemovesObject
{
	~DestructorRemovesObject()
	{
		destructor_removes_count += 1;
		if (destructor_removes_mode == DESTRUCTOR_REMOVES_ALL)
		{
			Screen->ClearSprites(SL_GUYS);
		}
		else if (destructor_removes_mode == DESTRUCTOR_REMOVES_FIRST)
		{
			destructor_removes_mode = DESTRUCTOR_REMOVES_NOTHING;
			Screen->LoadNPC(1)->Remove();
		}
	}
}

npc script bug_npc_script_destructor_removes_npcs_owner
{
	void run()
	{
		DestructorRemovesObject object = new DestructorRemovesObject();
		while (true)
			Waitframe();
	}
}

generic script bug_npc_script_destructor_removes_npcs
{
	void setup(int screen)
	{
		destructor_removes_mode = DESTRUCTOR_REMOVES_NOTHING;
		mapdata scr = Game->LoadMapData(Game->LoadDMapData(Test::TestingDmap)->Map, screen);
		for (int i = 0; i < 4; i++)
			scr->Enemy[i] = NPC_GEL;
		Player->Warp(Test::TestingDmap, screen);
		Waitframes(4);
		Test::AssertEqual(Screen->NumNPCs(), 4, "the enemies loaded");
		destructor_removes_count = 0;
	}

	void run()
	{
		Test::Init();

		int owner_script = Game->GetNPCScript("bug_npc_script_destructor_removes_npcs_owner");
		Test::Assert(owner_script > 0, "owner script exists");
		Game->LoadNPCData(NPC_GEL)->Script = owner_script;

		setup(0x22);
		destructor_removes_mode = DESTRUCTOR_REMOVES_ALL;
		Screen->LoadNPC(2)->Remove();
		Test::AssertEqual(Screen->NumNPCs(), 0, "every enemy was removed");
		Test::AssertEqual(destructor_removes_count, 4, "each destructor ran once");
		Waitframes(4);

		setup(0x24);
		npc second = Screen->LoadNPC(2);
		npc third = Screen->LoadNPC(3);
		npc fourth = Screen->LoadNPC(4);
		destructor_removes_mode = DESTRUCTOR_REMOVES_FIRST;
		third->Remove();
		Test::AssertEqual(Screen->NumNPCs(), 2, "two enemies were removed");
		Test::AssertEqual(destructor_removes_count, 2, "both destructors ran once");
		Test::Assert(Screen->LoadNPC(1) == second, "the second enemy is still there");
		Test::Assert(Screen->LoadNPC(2) == fourth, "the fourth enemy is still there");
		Waitframes(4);

		Test::End();
	}
}
