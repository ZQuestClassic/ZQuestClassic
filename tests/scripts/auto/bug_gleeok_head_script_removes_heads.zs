// Regression test for the scripts of Gleeok heads removing heads while the Gleeok is
// being killed (which runs each head once more). The player crashed when it went on to
// use a head that was gone.

#include "std.zh"
#include "auto/test_runner.zs"

enum
{
	GLEEOK_HEADS_IDLE,
	GLEEOK_HEADS_REMOVE_THEMSELVES,
	GLEEOK_HEADS_CLEAR_ALL
};

int gleeok_heads_mode;
int gleeok_heads_removals;

npc script bug_gleeok_head_script_removes_heads_head
{
	void run()
	{
		until (gleeok_heads_mode != GLEEOK_HEADS_IDLE)
			Waitframe();

		gleeok_heads_removals += 1;
		if (gleeok_heads_mode == GLEEOK_HEADS_CLEAR_ALL)
			Screen->ClearSprites(SL_GUYS);
		else
			this->Remove();
	}
}

generic script bug_gleeok_head_script_removes_heads
{
	// Doesn't count other npcs, since the body can drop a fairy.
	int count_gleeok()
	{
		int count = 0;
		for (int i = Screen->NumNPCs(); i > 0; i--)
		{
			if (Screen->LoadNPC(i)->ID == NPC_GLEEOK3)
				count += 1;
		}
		return count;
	}

	void check(int mode, int screen, int expected_removals)
	{
		gleeok_heads_mode = GLEEOK_HEADS_IDLE;
		gleeok_heads_removals = 0;

		Game->LoadMapData(Game->LoadDMapData(Test::TestingDmap)->Map, screen)->Enemy[0] = NPC_GLEEOK3;
		Player->Warp(Test::TestingDmap, screen);
		Waitframes(30);
		Test::AssertEqual(count_gleeok(), 4, "the body and its heads loaded");

		int head_script = Game->GetNPCScript("bug_gleeok_head_script_removes_heads_head");
		Test::Assert(head_script > 0, "head script exists");
		for (int i = 2; i <= 4; i++)
			Screen->LoadNPC(i)->Script = head_script;
		Waitframes(2);

		gleeok_heads_mode = mode;
		Screen->LoadNPC(1)->HP = -1000;
		Waitframe();
		Test::AssertEqual(gleeok_heads_removals, expected_removals, "the scripts of the heads ran");

		// The body can still fire from a random head while it dies.
		Waitframes(120);
		Test::AssertEqual(count_gleeok(), 0, "the body and its heads are gone");
	}

	void run()
	{
		Test::Init();

		check(GLEEOK_HEADS_REMOVE_THEMSELVES, 0x22, 3);
		check(GLEEOK_HEADS_CLEAR_ALL, 0x24, 1);

		Test::End();
	}
}
