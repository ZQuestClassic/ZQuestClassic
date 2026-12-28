#include "std.zh"
#include "auto/test_runner.zs"

// When an item's action script was run by using a key or boss key, by the stomp boots, or by the
// Triforce cutscene, everything it owned was released after its first frame, even if it was still
// running.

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
		Test::AssertEqual(destruct_count, 1, name);
	}

	void openChest(int type, int state)
	{
		combodata chest = Game->LoadComboData(100);
		chest->Type = type;
		chest->TrigFlags[TRIGFLAG_CTYPE_EFFECTS] = true;
		Screen->State[state] = false;
		Screen->ComboD[40] = 100;
		Test::Assert(Screen->TriggerCombo(0, 40), "opened chest");
		Waitframes(4);
	}

	void useKey()
	{
		start(I_KEY);
		Game->Counter[CR_KEYS] = 1;
		openChest(CT_LOCKEDCHEST, ST_LOCKEDCHEST);
	}

	void useBossKey()
	{
		start(I_BOSSKEY);
		Game->LItems[Game->GetCurLevel()] |= LI_BOSSKEY;
		openChest(CT_BOSSCHEST, ST_BOSSCHEST);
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
		// The script ended this frame: itemScriptEngine has released what it owned by the next.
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
		OwnObject(object);
		int array[] = {2, 3};
		Waitframe();
		Test::AssertEqual(ItemScriptRelease::destruct_count, 0, "object kept");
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
		Game->FFRules[qr_ITEMSCRIPTSKEEPRUNNING] = true;

		ItemScriptRelease::useKey();
		ItemScriptRelease::check("key");

		ItemScriptRelease::useBossKey();
		ItemScriptRelease::check("boss key");

		ItemScriptRelease::stomp();
		ItemScriptRelease::check("stomp boots");

		ItemScriptRelease::triforce(true);
		ItemScriptRelease::check("triforce");

		ItemScriptRelease::triforce(false);
		ItemScriptRelease::check("triforce, item scripts don't keep running");

		Test::End();
	}
}
