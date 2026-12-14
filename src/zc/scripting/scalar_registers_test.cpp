// Tests for scripting registers that current ZScript can no longer reach
// (they have no binding anymore, or are read-only now), but scripts compiled by
// older versions still use.
// The ones ZScript can reach are covered by auto script tests (tests/scripts/auto).
// Registers that need an enemy can't be tested here, since constructing one needs a
// loaded quest.
//
// Run with `zplayer -test-zc <tests dir>`.

#include "components/zasm/defines.h"
#include "core/zdefs.h"
#include "gamedata.h"
#include "test_runner/test_runner.h"
#include "zc/ffscript.h"
#include "zc/scripting/arrays.h"
#include "zc/scripting/types/game.h"
#include "zc/scripting/types/screendata.h"
#include "zc/scripting/types/itemsprite.h"
#include "zc/scripting/types/npc.h"
#include "zc/scripting/types/npcdata.h"
#include "zc/scripting/types/hero.h"
#include "zc/zelda.h"
#include "items.h"
#include <fmt/format.h>
#include <string>
#include <vector>

extern refInfo *ri;
extern int32_t directItemA, directItemB, directItemX, directItemY;

namespace {

struct Checker
{
	TestResults tr{};
	std::vector<std::string> failures;

	template <typename T>
	void expect_eq(T actual, T expected, const char* what)
	{
		tr.total++;
		if (actual != expected)
		{
			tr.failed++;
			failures.push_back(fmt::format("{}: expected {} but got {}", what, expected, actual));
		}
	}
};

// NPCDATAFLAGS1/NPCDATAFLAGS2 are the low/high 32 bits of guydata::flags.
void test_npcdata_flags(Checker& c)
{
	const int id = 1;
	auto old_flags = guysbuf[id].flags;
	ri->npcdataref() = id;

	guysbuf[id].flags = guy_flags(0x0000000500000003ULL);
	npcdata_set_register(NPCDATAFLAGS2, 7 * 10000);
	c.expect_eq<uint64_t>(guysbuf[id].flags, 0x0000000700000003ULL, "npcdata Flags2 setter");
	npcdata_set_register(NPCDATAFLAGS1, 9 * 10000);
	c.expect_eq<uint64_t>(guysbuf[id].flags, 0x0000000700000009ULL, "npcdata Flags setter");
	c.expect_eq(npcdata_get_register(NPCDATAFLAGS1), 9 * 10000, "npcdata Flags getter");
	c.expect_eq(npcdata_get_register(NPCDATAFLAGS2), 7 * 10000, "npcdata Flags2 getter");

	guysbuf[id].flags = old_flags;
}

// Hero->SetItemSlot(item, slot, force) is read-only now (it was a function). force is the
// value being set, and was read from a register nothing set.
void test_set_item_slot(Checker& c)
{
	gamedata test_game;
	gamedata* old_game = game;
	game = &test_game;
	auto old_bwpn = Bwpn, old_awpn = Awpn, old_xwpn = Xwpn, old_ywpn = Ywpn;
	auto old_direct_b = directItemB, old_direct_a = directItemA, old_direct_x = directItemX, old_direct_y = directItemY;

	const int itm = 5;
	ri->d[rINDEX] = itm * 10000;
	ri->d[rINDEX2] = 0; // the B button
	// Junk in the register force used to be read from: "requires inventory", which the
	// hero doesn't have.
	ri->d[rEXP1] = 1 * 10000;
	hero_set_register(SETITEMSLOT, 0);
	c.expect_eq<int>(game->forced_bwpn, itm, "SetItemSlot with force 0 sets the slot");

	ri->d[rINDEX2] = 1 * 10000; // the A button
	hero_set_register(SETITEMSLOT, 1 * 10000);
	c.expect_eq<int>(game->forced_awpn, -1, "SetItemSlot with force 1 needs the item");

	// The Y button's item went on the X button.
	ri->d[rINDEX2] = 3 * 10000;
	directItemX = directItemY = -1;
	hero_set_register(SETITEMSLOT, 0);
	c.expect_eq<int>(directItemY, itm, "SetItemSlot sets the Y button");
	c.expect_eq<int>(directItemX, -1, "SetItemSlot for Y leaves X alone");

	Bwpn = old_bwpn; Awpn = old_awpn; Xwpn = old_xwpn; Ywpn = old_ywpn;
	directItemB = old_direct_b; directItemA = old_direct_a; directItemX = old_direct_x; directItemY = old_direct_y;
	game = old_game;
}

// ITEMSHADOWXOFS/ITEMSHADOWYOFS getters returned each other's value.
void test_item_shadow_offsets(Checker& c)
{
	// An invalid item id skips loading anything from the item editor data.
	item* itm = new item(0_zf, 0_zf, 0_zf, -1, 0, 0, false);
	ri->itemref() = itm->getUID();

	itemsprite_set_register(ITEMSHADOWXOFS, 3 * 10000);
	itemsprite_set_register(ITEMSHADOWYOFS, 5 * 10000);
	c.expect_eq(itemsprite_get_register(ITEMSHADOWXOFS), 3 * 10000, "itemsprite ShadowXOffset");
	c.expect_eq(itemsprite_get_register(ITEMSHADOWYOFS), 5 * 10000, "itemsprite ShadowYOffset");

	delete itm;
}

// Game->Misc[] has no binding anymore. It read and wrote the counters' max values
// instead of the quest's misc values.
void test_game_misc(Checker& c)
{
	gamedata test_game;
	gamedata* old_game = game;
	game = &test_game;
	auto old_misc = QMisc.questmisc[2];
	int old_max = game->get_maxcounter(2);

	int scale = get_qr(qr_OLDQUESTMISC) ? 10000 : 1;
	zasm_array_set(GAMEMISC, 0, 2, 7 * scale, script_object_type::none);
	c.expect_eq(QMisc.questmisc[2], 7, "Game->Misc setter");
	c.expect_eq<int>(game->get_maxcounter(2), old_max, "Game->Misc setter leaves the max counter alone");
	QMisc.questmisc[2] = 9;
	c.expect_eq(zasm_array_get(GAMEMISC, 0, 2), 9 * scale, "Game->Misc getter");

	QMisc.questmisc[2] = old_misc;
	game = old_game;
}

// These are read-only now, but older scripts could write them. That used to crash.
void test_readonly_writes(Checker& c)
{
	game_set_register(GAMESTANDALONE, 10000);
	hero_set_register(INPUTMOUSEB, 10000);
	npc_set_register(NPCMFLAGS, 10000);
	screendata_set_register(PUSHBLOCKX, 10000);
	screendata_set_register(PUSHBLOCKY, 10000);
	c.expect_eq(true, true, "writing read-only registers");
}

} // end namespace

TestResults test_scalar_registers([[maybe_unused]] bool verbose)
{
	Checker c;

	refInfo test_ri{};
	refInfo* old_ri = ri;
	ri = &test_ri;

	test_npcdata_flags(c);
	test_set_item_slot(c);
	test_item_shadow_offsets(c);
	test_readonly_writes(c);
	test_game_misc(c);

	ri = old_ri;

	for (auto& failure : c.failures)
		fmt::println("{}", failure);
	return c.tr;
}
