#include "std.zh"
#include "auto/test_runner.zs"

// Built-in functions whose compiled code put an argument in a different
// register than the engine reads it from, so they used some leftover value
// instead.

char32 global_str[] = "MiXeD";

generic script bug_binding_registers
{
	void run()
	{
		Test::Init();

		testStrncmp();
		testCaseConversion();
		testSetItemSlot();
		testMakeAngular();
		testRepairShield();
		testWebsocketGetError();

		// Can't observe sound in a replay, but this checks it compiles to
		// code that passes the sound where the engine reads it.
		Audio->ContinueSound(SFX_ARROW);

		Test::End();
	}

	void testStrncmp()
	{
		// Only the first 'num_chars' characters count.
		Test::AssertEqual(strncmp("abcX", "abcY", 3), 0);
		Test::AssertEqual(strncmp("abX", "abY", 2), 0);
		Test::AssertEqual(strncmp("abX", "abY", 3), -1);
		Test::AssertEqual(strncmp("abY", "abX", 3), 1);
		Test::AssertEqual(strncmp("abc", "abd", 0), 0);
		// The result's sign follows the argument order.
		Test::AssertEqual(strncmp("a", "b", 1), -1);
		Test::AssertEqual(strncmp("b", "a", 1), 1);

		Test::AssertEqual(strnicmp("ABCx", "abcy", 3), 0);
		Test::AssertEqual(strnicmp("ABX", "aby", 3), -1);
		Test::AssertEqual(strnicmp("ABY", "abx", 3), 1);
		Test::AssertEqual(strnicmp("a", "B", 1), -1);
		Test::AssertEqual(strnicmp("B", "a", 1), 1);
	}

	void testCaseConversion()
	{
		char32 local_str[] = "Local";

		// A global argument skipped the register the engine reads, so some
		// other array was changed instead.
		utol(local_str);
		ltou(global_str);
		Test::AssertEqual(strcmp(local_str, "local"), 0);
		Test::AssertEqual(strcmp(global_str, "MIXED"), 0);

		utol(local_str);
		utol(global_str);
		Test::AssertEqual(strcmp(local_str, "local"), 0);
		Test::AssertEqual(strcmp(global_str, "mixed"), 0);

		utol(local_str);
		convcase(global_str);
		Test::AssertEqual(strcmp(local_str, "local"), 0);
		Test::AssertEqual(strcmp(global_str, "MIXED"), 0);
	}

	void testSetItemSlot()
	{
		// A constant 'force' was ignored, and the item id used instead. Any
		// 'force' above 3 does nothing, so the item wasn't set.
		int itm = I_CANDLE1;
		Hero->SetItemSlot(itm, ITM_SLOT_B, ITM_REQUIRE_NONE);
		Test::AssertEqual(Hero->ItemB, itm);
	}

	void testMakeAngular()
	{
		// These used whichever weapon was accessed last, not the one they
		// were called on. Setting the other weapon's Step makes it the last
		// one accessed.
		lweapon lw = Screen->CreateLWeapon(LW_ARROW);
		lweapon lw_other = Screen->CreateLWeapon(LW_ARROW);
		lw->Dir = DIR_RIGHT;
		lw_other->Step = 100;
		lw->MakeAngular();
		Test::Assert(lw->Angular, "lweapon MakeAngular");
		Test::Assert(!lw_other->Angular, "lweapon MakeAngular other");
		lw_other->Step = 100;
		lw->MakeDirectional();
		Test::Assert(!lw->Angular, "lweapon MakeDirectional");

		eweapon ew = Screen->CreateEWeapon(EW_ARROW);
		eweapon ew_other = Screen->CreateEWeapon(EW_ARROW);
		ew->Dir = DIR_RIGHT;
		ew_other->Step = 100;
		ew->MakeAngular();
		Test::Assert(ew->Angular, "eweapon MakeAngular");
		Test::Assert(!ew_other->Angular, "eweapon MakeAngular other");
		ew_other->Step = 100;
		ew->MakeDirectional();
		Test::Assert(!ew->Angular, "eweapon MakeDirectional");

		Remove(lw);
		Remove(lw_other);
		Remove(ew);
		Remove(ew_other);
	}

	void testRepairShield()
	{
		// RepairShield used whichever npc was accessed last. With this rule,
		// breaking and repairing a shield changes the npc's tile, which is
		// how to see which npc was repaired.
		Game->FFRules[qr_BRKNSHLDTILES] = true;

		npc n = Screen->CreateNPC(NPC_DARKNUT1);
		npc other = Screen->CreateNPC(NPC_DARKNUT1);
		int shielded_tile = n->OriginalTile;
		n->BreakShield();
		other->BreakShield();
		int broken_tile = n->OriginalTile;
		Test::Assert(shielded_tile != broken_tile, "breaking a shield changes the tile");

		// Breaking the shield also clears the shield flags.
		n->Flags[NPCF_SHIELD_FRONT] = true;
		other->Flags[NPCF_SHIELD_FRONT] = true;
		n->RepairShield();
		Test::AssertEqual(n->OriginalTile, shielded_tile);
		Test::AssertEqual(other->OriginalTile, broken_tile);

		Remove(n);
		Remove(other);
		Game->FFRules[qr_BRKNSHLDTILES] = false;
	}

	void testWebsocketGetError()
	{
		// The optimizer thought GetError only wrote its buffer register, so
		// it dropped the code that loaded the buffer.
		websocket ws = NULL;
		char32 buf[1];
		ws->GetError(buf);
		Test::AssertEqual(strcmp(buf, "Invalid pointer"), 0);
	}
}
