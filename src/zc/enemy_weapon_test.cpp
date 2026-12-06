// Checks that a weapon a script gives an enemy (npc->Weapon) in a quest made before 3.0
// moves at that weapon's usual speed, whatever weapon the enemy has in the editor.
// See https://github.com/ZQuestClassic/ZQuestClassic/issues/1443
//
// Run with `zplayer -test-zc <tests dir>`.

#include "gamedata.h"
#include "base/zapp.h"
#include "test_runner/test_runner.h"
#include "zc/guys.h"
#include "zc/saves.h"
#include "zc/zelda.h"
#include <fmt/format.h>

extern sprite_list guys;

TestResults test_old_quest_enemy_weapon_step([[maybe_unused]] bool verbose)
{
	TestResults tr{};

	int test_zc_arg = zapp_check_switch("-test-zc", {"test_dir"});
	std::string test_dir = zapp_get_arg_string(test_zc_arg + 1);

	init_zplayer_for_test();

	// Made in 2.53.
	gamedata* saved = new gamedata();
	saved->header.qstpath = test_dir + "/replays/classic_1st/classic_1st.qst";
	saved->set_quest(0xFF);
	saved->set_name("Hero");
	save_t* save = saves_create_test_slot(saved, "");

	tr.total++;
	if (auto r = saves_select(save); !r)
	{
		fmt::println("failed: saves_select: {}", r.error());
		tr.failed++;
		return tr;
	}

	tr.total++;
	if (init_game())
	{
		fmt::println("failed: the game did not start");
		tr.failed++;
		return tr;
	}

	// The Octorok fires rocks itself, the Moblin fires arrows (which are slower), and the
	// Keese has no weapon in the editor.
	for (int32_t id : {eOCTO1S, eMOBLIN1, eKEESE1})
	{
		tr.total++;
		if (!addenemy(cur_screen, 128, 80, id, 0))
		{
			fmt::println("failed: could not spawn enemy {}", id);
			tr.failed++;
			continue;
		}

		enemy* e = (enemy*)guys.spr(guys.Count() - 1);
		e->wpn = ewRock;
		weapon w(e->x, e->y, e->z, ewRock, 0, e->wdp, left, -1, e->getUID(), false);
		if (w.step != 3)
		{
			fmt::println("failed: enemy {} (editor weapon {}) fired a rock with speed {}, expected 3",
				id, guysbuf[id].weapon, w.step.getFloat());
			tr.failed++;
		}
		guys.del(guys.Count() - 1);
	}

	return tr;
}
