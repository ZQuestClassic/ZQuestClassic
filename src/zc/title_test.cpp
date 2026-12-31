// Exercises the title screen's reload paths (`Quit == qRELOAD`, standalone mode), which
// replays cannot reach: they run in test mode, which skips titlescreen() entirely.
// Also covers the save icon it shows.
//
// Run with `zplayer -test-zc <tests dir>`.

#include "gamedata.h"
#include "base/zapp.h"
#include "core/misctypes.h"
#include "core/zdefs.h"
#include "items.h"
#include "test_runner/test_runner.h"
#include "tiles.h"
#include "zc/saves.h"
#include "zc/title.h"
#include "zc/zelda.h"
#include "zconfig.h"
#include <algorithm>
#include <filesystem>
#include <fmt/format.h>

TestResults test_title_reload([[maybe_unused]] bool verbose)
{
	TestResults tr{};

	int test_zc_arg = zapp_check_switch("-test-zc", {"test_dir"});
	std::string test_dir = zapp_get_arg_string(test_zc_arg + 1);

	init_zplayer_for_test();

	// A save slot for a game that has already been played, so a reload restores its saved
	// state instead of starting a fresh game.
	gamedata* saved = new gamedata();
	saved->header.qstpath = test_dir + "/replays/playground/playground.qst";
	saved->set_quest(0xFF);
	saved->set_name("Hero");
	saved->set_timevalid(1);
	saved->set_continue_scrn(0xFF);
	saved->set_hasplayed(1);
	saved->set_counter(123, crMONEY);
	save_t* save = saves_create_test_slot(saved, "");

	tr.total++;
	if (auto r = saves_select(save); !r)
	{
		fmt::println("failed: saves_select: {}", r.error());
		tr.failed++;
		return tr;
	}

	// Diverge the running game from its save, then reload the way instant reload on death
	// and Game->Reload() do.
	game->set_counter(7, crMONEY);
	Quit = qRELOAD;
	titlescreen(0);

	tr.total++;
	if (Quit != 0 || !GameLoaded)
	{
		fmt::println("failed: reload did not start the game (Quit={}, GameLoaded={})", Quit, GameLoaded);
		tr.failed++;
	}

	tr.total++;
	if (saves_current_selection() != save->index)
	{
		fmt::println("failed: reload lost the selected save slot ({})", saves_current_selection());
		tr.failed++;
	}

	tr.total++;
	if (game->get_counter(crMONEY) != 123)
	{
		fmt::println("failed: reload did not restore the saved state (money={})", game->get_counter(crMONEY));
		tr.failed++;
	}

	return tr;
}

// Standalone mode (`-standalone quest.qst`) has one save slot and no file select screen, so
// quitting shows a screen that either closes the program or loads that slot again. Loading it
// again used to survive exactly one return to titlescreen() (the startup code set `-slot 1` as
// a side effect, which titlescreen() consumes on first use) and then die with "Failed to load
// save: init_game" on the next one.
//
// See https://github.com/ZQuestClassic/ZQuestClassic/issues/1217
TestResults test_title_standalone([[maybe_unused]] bool verbose)
{
	TestResults tr{};

	int test_zc_arg = zapp_check_switch("-test-zc", {"test_dir"});
	std::string test_dir = zapp_get_arg_string(test_zc_arg + 1);

	init_zplayer_for_test();

	// A fresh config would otherwise pop the "Upload replays?" prompt from titlescreen().
	zc_set_config("zeldadx", "replay_upload_prompt", 1);

	standalone_mode = true;
	standalone_quest = test_dir + "/replays/playground/playground.qst";
	standalone_save_path = "test-title-standalone.sav";
	std::filesystem::path save_path = std::filesystem::path(zc_get_config("zeldadx", "save_folder", "saves")) / standalone_save_path;
	std::filesystem::remove(save_path);

	// The save must really reach disk: quitting unloads the slot and reads it back. The
	// debugger tests run the main loop with a replay, which turns disk writes off.
	bool prev_disable_save_to_disk = disable_save_to_disk;
	disable_save_to_disk = false;

	auto cleanup = [&] {
		saves_unselect();
		disable_save_to_disk = prev_disable_save_to_disk;
		std::filesystem::remove(save_path);
		standalone_mode = false;
		standalone_quest.clear();
		standalone_save_path.clear();
		standalone_quit_choice_for_test.reset();
		Quit = 0;
	};

	// Drop whatever slot the previous test left selected; saves_load() replaces the slots.
	saves_unselect();

	std::string err;
	tr.total++;
	if (!saves_load(err))
	{
		fmt::println("failed: saves_load: {}", err);
		tr.failed++;
		cleanup();
		return tr;
	}

	auto check_loaded = [&] (const char* what) {
		tr.total++;
		if (Quit != 0 || !GameLoaded || saves_current_selection() != 0)
		{
			fmt::println("failed: {} did not load the standalone save (Quit={}, GameLoaded={}, selection={})",
				what, Quit, GameLoaded, saves_current_selection());
			tr.failed++;
		}
	};

	// First launch. The quit screen only follows a loaded game, so even Quit == qQUIT here must
	// load the save without asking.
	standalone_quit_choice_for_test = StandaloneQuitChoice::QuitToDesktop;
	Quit = qQUIT;
	titlescreen(0);
	check_loaded("first launch");

	// Quit, then load the last save - twice, the sequence from the crash report.
	standalone_quit_choice_for_test = StandaloneQuitChoice::LoadLastSave;
	for (int i = 0; i < 2; i++)
	{
		Quit = qQUIT;
		titlescreen(0);
		check_loaded(i == 0 ? "first quit" : "second quit");
	}

	// Dying without a continue screen loads the last save without asking.
	standalone_quit_choice_for_test = StandaloneQuitChoice::QuitToDesktop;
	Quit = qGAMEOVER;
	titlescreen(0);
	check_loaded("no-continue-screen death");

	auto check_closed = [&] (const char* what) {
		tr.total++;
		if (Quit != qEXIT || GameLoaded || saves_current_selection() != -1)
		{
			fmt::println("failed: {} did not close the program (Quit={}, GameLoaded={}, selection={})",
				what, Quit, GameLoaded, saves_current_selection());
			tr.failed++;
		}
	};

	// Quit to desktop closes the program without loading anything.
	Quit = qQUIT;
	titlescreen(0);
	check_closed("quit to desktop");

	// Game->SaveAndQuit() gets the same screen.
	Quit = qGAMEOVER; // Back into the game - this path doesn't ask.
	titlescreen(0);
	Quit = qSAVE;
	titlescreen(0);
	check_closed("quit to desktop after Game->SaveAndQuit()");

	cleanup();
	return tr;
}

// Standalone mode plays the quest given on the command line, even when its save file
// recorded a different path for that quest - because the quest was moved, or because a
// sandbox like Flatpak handed the quest over through a different path last time (its
// document portal gives a file a path of its own, which keeps resolving).
TestResults test_title_standalone_quest_path([[maybe_unused]] bool verbose)
{
	TestResults tr{};

	int test_zc_arg = zapp_check_switch("-test-zc", {"test_dir"});
	std::string test_dir = zapp_get_arg_string(test_zc_arg + 1);

	init_zplayer_for_test();
	zc_set_config("zeldadx", "replay_upload_prompt", 1);

	// The save is created from one copy of the quest, which still exists when the other copy
	// is played - so nothing triggers the search for a missing quest.
	std::filesystem::path quest = std::filesystem::absolute(test_dir + "/replays/playground/playground.qst");
	std::filesystem::path old_dir = std::filesystem::temp_directory_path() / "zc-test-standalone-quest-path";
	std::filesystem::path old_quest = old_dir / "playground.qst";
	std::filesystem::create_directories(old_dir);
	std::filesystem::copy_file(quest, old_quest, std::filesystem::copy_options::overwrite_existing);

	standalone_mode = true;
	standalone_save_path = "test-title-standalone-quest-path.sav";
	std::filesystem::path save_path = std::filesystem::path(zc_get_config("zeldadx", "save_folder", "saves")) / standalone_save_path;
	std::filesystem::remove(save_path);

	bool prev_disable_save_to_disk = disable_save_to_disk;
	disable_save_to_disk = false;

	auto cleanup = [&] {
		saves_unselect();
		disable_save_to_disk = prev_disable_save_to_disk;
		std::filesystem::remove(save_path);
		std::filesystem::remove_all(old_dir);
		standalone_mode = false;
		standalone_quest.clear();
		standalone_save_path.clear();
		Quit = 0;
	};

	auto launch = [&] (const std::filesystem::path& qst, const char* what) {
		standalone_quest = qst;
		saves_unselect();
		std::string err;
		tr.total++;
		if (!saves_load(err))
		{
			fmt::println("failed: {}: saves_load: {}", what, err);
			tr.failed++;
			return false;
		}

		Quit = qQUIT;
		titlescreen(0);
		tr.total++;
		if (Quit != 0 || !GameLoaded)
		{
			fmt::println("failed: {} did not load the standalone save (Quit={}, GameLoaded={})", what, Quit, GameLoaded);
			tr.failed++;
			return false;
		}

		tr.total++;
		if (std::filesystem::path(qstpath) != qst)
		{
			fmt::println("failed: {} loaded {}, expected {}", what, qstpath, qst.string());
			tr.failed++;
			return false;
		}

		return true;
	};

	// First launch creates the save from the old copy; the next launch plays the other one.
	if (launch(old_quest, "first launch"))
		launch(quest, "launch from a new path");

	cleanup();
	return tr;
}

// The save icon on the title screen is one of four tiles, picked by the level of the best ring
// owned when saving. The last one is for level 4 and higher.
TestResults test_title_save_icon([[maybe_unused]] bool verbose)
{
	TestResults tr{};

	int test_zc_arg = zapp_check_switch("-test-zc", {"test_dir"});
	std::string test_dir = zapp_get_arg_string(test_zc_arg + 1);

	init_zplayer_for_test();

	gamedata* saved = new gamedata();
	saved->header.qstpath = test_dir + "/replays/playground/playground.qst";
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

	int ring_id = -1;
	for (int i = 0; i < itemsbuf.capacity(); i++)
	{
		if (itemsbuf.get(i).type != itype_ring)
			continue;

		game->set_item_no_flush(i, false);
		if (ring_id == -1)
			ring_id = i;
	}

	tr.total++;
	if (ring_id == -1)
	{
		fmt::println("failed: the quest has no ring");
		tr.failed++;
		return tr;
	}

	bool prev_disable_save_to_disk = disable_save_to_disk;
	disable_save_to_disk = true;
	int prev_level = itemsbuf[ring_id].level;
	int prev_icons[4];
	std::copy_n(QMisc.icons, 4, prev_icons);

	// Give each icon a tile filled with its own color.
	const int first_tile = 1000;
	tiledata prev_tiles[4];
	byte pixels[4][256];
	for (int i = 0; i < 4; i++)
	{
		std::fill_n(pixels[i], 256, i + 1);
		prev_tiles[i] = newtilebuf[first_tile + i];
		newtilebuf[first_tile + i].format = tf4Bit;
		newtilebuf[first_tile + i].data = pixels[i];
		QMisc.icons[i] = first_tile + i;
	}

	auto check_icon = [&] (int level, int expected) {
		itemsbuf[ring_id].level = level;
		saves_write();

		tr.total++;
		int color = save->game->header.icon[0] & 15;
		if (color != expected + 1)
		{
			fmt::println("failed: ring level {} did not use icon {} (color={})", level, expected, color);
			tr.failed++;
		}
	};

	check_icon(1, 0);
	game->set_item_no_flush(ring_id, true);
	check_icon(0, 0);
	check_icon(1, 0);
	check_icon(2, 1);
	check_icon(3, 2);
	check_icon(4, 3);
	check_icon(5, 3);
	check_icon(10, 3);

	for (int i = 0; i < 4; i++)
		newtilebuf[first_tile + i] = prev_tiles[i];
	std::copy_n(prev_icons, 4, QMisc.icons);
	itemsbuf[ring_id].level = prev_level;
	disable_save_to_disk = prev_disable_save_to_disk;

	return tr;
}
