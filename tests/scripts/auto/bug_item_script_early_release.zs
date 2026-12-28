// When an item's action script was run by using a key, by the stomp boots, or by the Triforce
// cutscene, everything it held was released after its first frame, even if it was still running.

#include "auto/test_runner.zs"

namespace ItemScriptRelease
{
	int destruct_count = 0;
	int finished = 0;

	class Tracked
	{
		int value;

		Tracked(int value)
		{
			this->value = value;
		}

		~Tracked()
		{
			destruct_count += 1;
		}

		int waitThenGetValue()
		{
			Waitframe();
			return this->value;
		}
	}

	void start(int item_id)
	{
		destruct_count = 0;
		finished = 0;
		Game->LoadItemData(item_id)->Script = Game->GetItemScript("bug_item_script_early_release_item");
	}

	void check(char32[] name)
	{
		Test::AssertEqual(finished, 1, name);
		Test::AssertEqual(destruct_count, 2, name);
	}

	void useKey()
	{
		start(I_KEY);
		Game->Counter[CR_KEYS] = 1;
		combodata chest = Test::setupCombo(100, CT_LOCKEDCHEST);
		chest->NumTriggers = 1;
		chest->Triggers[0]->Flags[TRIGFLAG_CTYPE_EFFECTS] = true;
		Screen->State[ST_LOCKEDCHEST] = false;
		Screen->ComboD[40] = 100;
		Test::Assert(Screen->TriggerCombo(0, 40), "opened chest");
		Waitframes(4);
	}

	void stomp()
	{
		start(I_STOMPBOOTS);
		Hero->Item[I_STOMPBOOTS] = true;
		npc enemy = Screen->CreateNPC(NPC_OCTOROCK1S);
		enemy->HP = 100;
		enemy->Step = 0;
		// Wait for the spawn animation to end.
		Waitframes(40);
		enemy->X = Hero->X;
		enemy->Y = Hero->Y;
		Hero->Z = 8;
		for (int i = 0; i < 20 && !finished; i++)
			Waitframe();
		enemy->Remove();
		Hero->Z = 0;
		Hero->Item[I_STOMPBOOTS] = false;
	}

	void triforce(bool keep_running)
	{
		start(I_TRIFORCE);
		itemdata data = Game->LoadItemData(I_TRIFORCE);
		data->Flags[0] = false; // Don't warp out.
		data->Flags[12] = true; // Run the action script on collection.
		Game->FFRules[qr_ITEMSCRIPTSKEEPRUNNING] = keep_running;
		itemsprite it = Screen->CreateItem(I_TRIFORCE);
		it->X = Hero->X;
		it->Y = Hero->Y;
		it->Pickup = 0;
		Waitframes(8);
		Game->FFRules[qr_ITEMSCRIPTSKEEPRUNNING] = true;
	}
}

itemdata script bug_item_script_early_release_item
{
	void run()
	{
		// The Triforce cutscene starts it again each time it ends.
		if (ItemScriptRelease::finished)
			return;

		ItemScriptRelease::Tracked object = new ItemScriptRelease::Tracked(1);
		int array[] = {2, 3};
		Test::AssertEqual((new ItemScriptRelease::Tracked(4))->waitThenGetValue(), 4, "this");
		Test::AssertEqual(object->value, 1, "object");
		Test::AssertEqual(SizeOfArray(array), 2, "array size");
		Test::AssertEqual(array[1], 3, "array");
		ItemScriptRelease::finished += 1;
	}
}

generic script bug_item_script_early_release
{
	void run()
	{
		Test::Init();
		Test::Assert(Game->FFRules[qr_ITEMSCRIPTSKEEPRUNNING]);

		ItemScriptRelease::useKey();
		ItemScriptRelease::check("key");

		ItemScriptRelease::stomp();
		ItemScriptRelease::check("stomp boots");

		ItemScriptRelease::triforce(true);
		ItemScriptRelease::check("triforce");

		ItemScriptRelease::triforce(false);
		ItemScriptRelease::check("triforce, item scripts don't keep running");

		Test::End();
	}
}
