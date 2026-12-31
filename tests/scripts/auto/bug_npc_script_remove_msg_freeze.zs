// Regression test for the script of a guy removing every enemy while a message
// freezes the game. Guys still run then, and the player crashed because the guy was
// deleted while its script was running.

#include "std.zh"
#include "auto/test_runner.zs"

int remove_msg_freeze_runs;
int remove_msg_freeze_resumes;
bool remove_msg_freeze_now;

npc script bug_npc_script_remove_msg_freeze_guy
{
	void run()
	{
		int values[4] = {1, 2, 3, 4};
		until (remove_msg_freeze_now)
		{
			remove_msg_freeze_runs += 1;
			Waitframe();
		}

		Screen->ClearSprites(SL_GUYS);

		int sum = 0;
		for (int i = 0; i < 4; i++)
			sum += values[i];
		Test::AssertEqual(sum, 10, "the script's array is intact");
		remove_msg_freeze_resumes += 1;

		Waitframe();
		Test::Fail("the script of a removed enemy should not run again");
	}
}

generic script bug_npc_script_remove_msg_freeze
{
	void run()
	{
		Test::Init();

		int guy_script = Game->GetNPCScript("bug_npc_script_remove_msg_freeze_guy");
		Test::Assert(guy_script > 0, "guy script exists");
		Game->LoadNPCData(NPC_ABEI)->Script = guy_script;
		Game->FFRules[qr_MSGFREEZE] = true;

		Game->LoadMapData(Game->LoadDMapData(Test::TestingDmap)->Map, 0x22)->Guy = NPC_ABEI;
		Player->Warp(Test::TestingDmap, 0x22);
		Waitframes(30);
		int npcs = Screen->NumNPCs();
		Test::Assert(npcs > 0, "the guy loaded");

		Game->LoadMessageData(1)->Set("THIS MESSAGE STAYS UP FOR LONG ENOUGH TO TEST WITH");
		Screen->Message(1);
		Waitframes(2);
		int runs = remove_msg_freeze_runs;
		Waitframes(4);
		Test::AssertEqual(remove_msg_freeze_runs - runs, 4, "the guy's script runs during the message");

		remove_msg_freeze_now = true;
		Waitframes(4);
		Test::AssertEqual(remove_msg_freeze_resumes, 1, "the script went on until it waited");
		Test::AssertEqual(Screen->NumNPCs(), 0, "the guy is gone");

		Test::End();
	}
}
