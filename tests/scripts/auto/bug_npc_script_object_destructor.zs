// Regression test for objects with a destructor that belong to an enemy's script.
// The destructor runs while the enemy is being deleted, or after that. The player
// used the deleted enemy, or crashed because the enemy wasn't there anymore.

#include "std.zh"
#include "auto/test_runner.zs"

enum
{
	OBJECT_DESTRUCTOR_CLEAR_FIRST_FRAME,
	OBJECT_DESTRUCTOR_CLEAR_LATER,
	OBJECT_DESTRUCTOR_REMOVED_BY_OTHER,
	OBJECT_DESTRUCTOR_NEVER_REMOVED
};

int object_destructor_mode;
int object_destructor_count;
int object_destructor_resumes;

class ObjectDestructorTracked
{
	int value;

	ObjectDestructorTracked()
	{
		this->value = 7;
	}

	~ObjectDestructorTracked()
	{
		Test::AssertEqual(this->value, 7, "the object is intact in its destructor");
		object_destructor_count += 1;
	}
}

npc script bug_npc_script_object_destructor_owner
{
	void run()
	{
		ObjectDestructorTracked object = new ObjectDestructorTracked();

		if (object_destructor_mode == OBJECT_DESTRUCTOR_CLEAR_LATER)
			Waitframes(3);

		if (object_destructor_mode == OBJECT_DESTRUCTOR_REMOVED_BY_OTHER)
		{
			Screen->Enemy[0] = NPC_KEESE1;
			Screen->SpawnScreenEnemies();
		}
		else if (object_destructor_mode != OBJECT_DESTRUCTOR_NEVER_REMOVED)
		{
			Screen->ClearSprites(SL_GUYS);
		}

		// If this enemy is gone, its script still goes on until it waits.
		ObjectDestructorTracked object2 = new ObjectDestructorTracked();
		Test::AssertEqual(object->value, 7, "the first object is intact");
		Test::AssertEqual(object2->value, 7, "the second object is intact");
		object_destructor_resumes += 1;

		while (true)
			Waitframe();
	}
}

npc script bug_npc_script_object_destructor_remover
{
	void run()
	{
		for (int i = Screen->NumNPCs(); i > 0; i--)
		{
			npc n = Screen->LoadNPC(i);
			if (n->ID == NPC_GEL)
				n->Remove();
		}
	}
}

generic script bug_npc_script_object_destructor
{
	void check(int mode, int screen, int expected_npcs)
	{
		object_destructor_mode = mode;
		object_destructor_count = 0;
		object_destructor_resumes = 0;

		int map = Game->LoadDMapData(Test::TestingDmap)->Map;
		Game->LoadMapData(map, screen)->Enemy[0] = NPC_GEL;
		Player->Warp(Test::TestingDmap, screen);
		Waitframes(10);

		Test::AssertEqual(object_destructor_resumes, 1, "the script ran until it waited");
		Test::AssertEqual(object_destructor_count, 2, "both destructors ran once");
		Test::AssertEqual(Screen->NumNPCs(), expected_npcs, "only the expected enemies are left");
	}

	// The enemy that a moving fairy item follows can have a script too.
	void checkFairy()
	{
		object_destructor_mode = OBJECT_DESTRUCTOR_NEVER_REMOVED;
		object_destructor_count = 0;
		Game->LoadNPCData(NPC_ITEMFAIRY)->Script = Game->GetNPCScript("bug_npc_script_object_destructor_owner");
		Game->LoadItemData(I_FAIRY)->Attributes[2] = 1;

		Player->Warp(Test::TestingDmap, 0x28);
		Waitframes(4);
		itemsprite fairy_item = Screen->CreateItem(I_FAIRY);
		fairy_item->X = 80;
		fairy_item->Y = 64;
		Waitframes(4);

		Test::AssertEqual(Screen->NumNPCs(), 1, "the item has a fairy enemy");
		npc fairy = Screen->LoadNPC(1);
		fairy->Remove();
		Test::AssertEqual(object_destructor_count, 2, "both destructors of the fairy ran once");

		// Moving the item also moves its fairy, if there is one. The new fairy isn't
		// the item's, but probably reuses the memory of the one that was.
		fairy_item->X = 32;
		npc other = Screen->CreateNPC(NPC_ITEMFAIRY);
		other->X = 160;
		Test::AssertEqual(fairy_item->X, 32, "the item doesn't use another enemy's position");
		fairy_item->X = 48;
		Test::AssertEqual(other->X, 160, "the item doesn't move another enemy");
	}

	void run()
	{
		Test::Init();

		int owner_script = Game->GetNPCScript("bug_npc_script_object_destructor_owner");
		int remover_script = Game->GetNPCScript("bug_npc_script_object_destructor_remover");
		Test::Assert(owner_script > 0, "owner script exists");
		Test::Assert(remover_script > 0, "remover script exists");
		Game->LoadNPCData(NPC_GEL)->Script = owner_script;
		Game->LoadNPCData(NPC_KEESE1)->Script = remover_script;

		check(OBJECT_DESTRUCTOR_CLEAR_FIRST_FRAME, 0x22, 0);
		check(OBJECT_DESTRUCTOR_CLEAR_LATER, 0x24, 0);
		check(OBJECT_DESTRUCTOR_REMOVED_BY_OTHER, 0x26, 1);
		checkFairy();

		Test::End();
	}
}
