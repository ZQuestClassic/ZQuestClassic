#include "gamedata.h"
#include "test_runner/test_runner.h"
#include "zalleg/packfile.h"
#include "zc/saves.h"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <system_error>
#include <vector>
#include <fmt/format.h>
#include <fmt/ranges.h>

#ifndef _WIN32
#include <csignal>
#include <sys/resource.h>
#endif

template<std::size_t N, class T>
constexpr std::size_t countof(T(&)[N]) { return N; }

template <typename T>
static bool gd_compare(T a, T b)
{
	return a == b;
}

static bool gd_compare(const char* a, const char* b)
{
	return strcmp(a, b) == 0;
}

template <typename T>
static auto& element_at(T& container, int i)
{
	return container[i];
}
template <typename Container, typename Index>
static auto& element_at(typed_index<Container, Index>& container, int i)
{
	return container[Index(i)];
}

TestResults test_saves([[maybe_unused]] bool verbose)
{
	TestResults tr{};

	// For some reason MSVC hangs on compiling gamedata==
#ifndef _WIN32
	// First make sure there are not accidentally equalities that are impossible,
	// like fields that have pointers to objects.
	gamedata* g1 = new gamedata();
	gamedata* g2 = new gamedata();
	g1->saved_mirror_portal.clearUID();
	g2->saved_mirror_portal.clearUID();
	if (*g1 != *g2)
	{
		delete g1;
		delete g2;
		printf("failed: g1 == g2\n");
		tr.total++;
		tr.failed++;
		return tr;
	}
	delete g1;
	delete g2;
#endif

	gamedata* game = new gamedata();
	game->header.qstpath = "somegame.qst";
	game->header.title = "I am a test";
	game->header.name = "test";
	game->header.deaths = 10;
	game->header.has_played = true;
	game->header.life = game->get_life();
	game->header.maxlife = game->get_maxlife();
	game->header.hp_per_heart_container = game->get_hp_per_heart();
	game->OverrideItems[0] = 0;
	game->OverrideItems[511] = 511;
	game->pos_states[screen_state_index_t{5}][10] = 3;
	game->pos_states[screen_state_index_t{163}][175] = 0x80;
	game->ffcpos_states[screen_state_index_t{200}][2] = 0xFF;
	// Scripts size these, so each entry has its own size: the shorter must not cut off the longer.
	game->gen_data[0].resize(4);
	game->gen_data[0][3] = 30000;
	game->gen_data[1].resize(10);
	game->gen_data[1][9] = 90000;
	game->screen_data[2].resize(10);
	game->screen_data[2][9] = 7;
	game->screen_data[5].resize(3);
	game->screen_data[5][1] = 8;
	game->engine_object_slots = {
		{{engine_object_storage::screen_d, 640, 4}, script_object_type::object},
		{{engine_object_storage::screen_data, 272, 1000}, script_object_type::array},
		{{engine_object_storage::generic_data, 48, 0}, script_object_type::stack},
	};
	// Does not persist.
	// game->header.did_cheat = true;

	save_t save;
	save.game = game;
	save.header = &game->header;
	save.path = "test.sav";
	save.write_to_disk = true;

	std::string err;
	tr.total++;
	if (!_write_save(&save, err))
	{
		printf("failed write_save: %s\n", err.c_str());
		tr.failed++;
		return tr;
	}

	save.game = nullptr;
	save.header = nullptr;

	if (!_load_from_save_file_expect_one(ReadMode::All, save.path, save, err))
	{
		printf("failed load_from_save_file_expect_one: %s\n", err.c_str());
		return {1, 1};
	}

	#define SAVE_TEST_FIELD(field) tr.total++; if (!gd_compare(game->field, save.game->field)) {\
		printf("game->%s != save.game->%s\n", #field, #field);\
		printf("%s\n", fmt::format("{} != {}", game->field, save.game->field).c_str());\
		tr.failed++;\
	}

	#define SAVE_TEST_FIELD_NOFMT(field) tr.total++; if (!gd_compare(game->field, save.game->field)) {\
		printf("game->%s != save.game->%s\n", #field, #field);\
		tr.failed++;\
	}

	#define SAVE_TEST_VECTOR(field) tr.total++; for (int i = 0; i < game->field.size(); i++) {\
		if (!gd_compare(element_at(game->field, i), element_at(save.game->field, i))) {\
			printf("game->%s[%d] != save.game->%s[%d]\n", #field, i, #field, i);\
			printf("%s\n", fmt::format("{} != {}", element_at(game->field, i), element_at(save.game->field, i)).c_str());\
			tr.failed++;\
		}\
	}

	#define SAVE_TEST_VECTOR_NOFMT(field) tr.total++; for (int i = 0; i < game->field.size(); i++) {\
		if (!gd_compare(element_at(game->field, i), element_at(save.game->field, i))) {\
			printf("game->%s[%d] != save.game->%s[%d]\n", #field, i, #field, i);\
			tr.failed++;\
		}\
	}
	
	#define SAVE_TEST_VECTOR_2D(field) tr.total++; for (int i = 0; i < game->field.size(); ++i) {\
		if (element_at(game->field, i).size() != element_at(save.game->field, i).size()) {\
			printf("game->%s[%d].size() != save.game->%s[%d].size()\n", #field, i, #field, i);\
			printf("%s\n", fmt::format("{} != {}", element_at(game->field, i).size(), element_at(save.game->field, i).size()).c_str());\
			tr.failed++;\
		}\
		for(int j = 0; j < element_at(game->field, i).size(); ++j) {\
			if (!gd_compare(element_at(game->field, i)[j], element_at(save.game->field, i)[j])) {\
				printf("game->%s[%d][%d] != save.game->%s[%d][%d]\n", #field, i, j, #field, i, j);\
				printf("%s\n", fmt::format("{} != {}", element_at(game->field, i)[j], element_at(save.game->field, i)[j]).c_str());\
				tr.failed++;\
			}\
		}\
	}
	
	#define SAVE_TEST_VECTOR_MAP(field) tr.total++; for (int i = 0; i < game->field.size(); ++i) {\
		auto& basemap = game->field[i];\
		auto& savemap = save.game->field[i];\
		for (auto& [key, val] : basemap)\
		{\
			if (!savemap.contains(key))\
			{\
				printf("game->%s[%d][%d] != save.game->%s[%d][%d]\n", #field, i, key, #field, i, key);\
				printf("%s\n", fmt::format("{} != {}", int(val), "null").c_str());\
				tr.failed++;\
			}\
			else\
			{\
				if (auto newval = savemap[key]; val != newval)\
				{\
					printf("game->%s[%d][%d] != save.game->%s[%d][%d]\n", #field, i, key, #field, i, key);\
					printf("%s\n", fmt::format("{} != {}", int(val), int(newval)).c_str());\
					tr.failed++;\
				}\
			}\
		}\
		for (auto& [key, val] : savemap)\
		{\
			if (!basemap.contains(key))\
			{\
				printf("game->%s[%d][%d] != save.game->%s[%d][%d]\n", #field, i, key, #field, i, key);\
				printf("%s\n", fmt::format("{} != {}", "null", int(val)).c_str());\
				tr.failed++;\
			}\
		}\
	}
	
	// For nested bounded_maps with large bounds: compares without materializing
	// default entries (operator== reads via const get()), and only walks the
	// populated entries when printing a mismatch.
	#define SAVE_TEST_SPARSE_MAP_2D(field) tr.total++; if (!(game->field == save.game->field)) {\
		printf("game->%s != save.game->%s\n", #field, #field);\
		for (auto const& [i, inner] : game->field.inner()) {\
			for (auto const& [j, v] : inner.inner()) {\
				if (!gd_compare(v, element_at(save.game->field, i).get(j)))\
					printf("%s\n", fmt::format("[{}][{}]: {} != {}", i, j, v, element_at(save.game->field, i).get(j)).c_str());\
			}\
		}\
		tr.failed++;\
	}

	#define SAVE_TEST_BITSTRING(field) \
		SAVE_TEST_VECTOR(field.inner())

	#define SAVE_TEST_ARRAY(field) tr.total++; for (int i = 0; i < countof(game->field); i++) {\
		if (!gd_compare(game->field[i], save.game->field[i])) {\
			printf("game->%s[%d] != save.game->%s[%d]\n", #field, i, #field, i);\
			printf("%s\n", fmt::format("{} != {}", game->field[i], save.game->field[i]).c_str());\
			tr.failed++;\
		}\
	}

	#define SAVE_TEST_ARRAY_NOFMT(field) tr.total++; for (int i = 0; i < countof(game->field); i++) {\
		if (!gd_compare(game->field[i], save.game->field[i])) {\
			printf("game->%s[%d] != save.game->%s[%d]\n", #field, i, #field, i);\
			tr.failed++;\
		}\
	}

	#define SAVE_TEST_ARRAY_2D(field) tr.total++; for (int i = 0; i < countof(game->field); i++) {\
		for (int j = 0; j < countof(game->field[0]); j++) {\
			if (!gd_compare(game->field[i][j], save.game->field[i][j])) {\
				printf("game->%s[%d][%d] != save.game->%s[%d][%d]\n", #field, i, j, #field, i, j);\
				printf("%s\n", fmt::format("{} != {}", game->field[i][j], save.game->field[i][j]).c_str());\
				tr.failed++;\
			}\
		}\
	}

	#define SAVE_TEST_ARRAY_2D_NOFMT(field) tr.total++; for (int i = 0; i < countof(game->field); i++) {\
		for (int j = 0; j < countof(game->field[0]); j++) {\
			if (!gd_compare(game->field[i][j], save.game->field[i][j])) {\
				printf("game->%s[%d][%d] != save.game->%s[%d][%d]\n", #field, i, j, #field, i, j);\
				tr.failed++;\
			}\
		}\
	}

	// Test some (but not all ... I got lazy) of the fields, in the order found in the save format.
	SAVE_TEST_FIELD(get_name());
	SAVE_TEST_FIELD(get_quest());
	SAVE_TEST_FIELD(get_deaths());
	SAVE_TEST_FIELD(_cheat);
	SAVE_TEST_BITSTRING(items_owned);
	SAVE_TEST_ARRAY(version);
	SAVE_TEST_FIELD(get_hasplayed());
	SAVE_TEST_FIELD(get_time());
	SAVE_TEST_FIELD(get_timevalid());
	SAVE_TEST_VECTOR(lvlitems);
	SAVE_TEST_FIELD(get_continue_scrn());
	SAVE_TEST_FIELD(get_continue_dmap());
	SAVE_TEST_ARRAY(visited);
	SAVE_TEST_VECTOR(bmaps);
	SAVE_TEST_VECTOR(maps);
	SAVE_TEST_SPARSE_MAP_2D(pos_states);
	SAVE_TEST_SPARSE_MAP_2D(ffcpos_states);
	SAVE_TEST_VECTOR(guys);
	SAVE_TEST_VECTOR(lvlkeys);
	SAVE_TEST_VECTOR_2D(screen_d);
	SAVE_TEST_ARRAY(global_d);
	SAVE_TEST_ARRAY(_counter);
	SAVE_TEST_ARRAY(_maxcounter);
	SAVE_TEST_ARRAY(_dcounter);
	SAVE_TEST_FIELD(awpn);
	SAVE_TEST_FIELD(bwpn);
	SAVE_TEST_FIELD_NOFMT(globalRAM);
	SAVE_TEST_FIELD(forced_awpn);
	SAVE_TEST_FIELD(forced_bwpn);
	SAVE_TEST_FIELD(forced_xwpn);
	SAVE_TEST_FIELD(forced_ywpn);
	SAVE_TEST_FIELD(xwpn);
	SAVE_TEST_FIELD(ywpn);
	SAVE_TEST_VECTOR(lvlswitches);
	SAVE_TEST_BITSTRING(item_messages_played);
	SAVE_TEST_ARRAY(bottleSlots);

	game->saved_mirror_portal.clearUID();
	save.game->saved_mirror_portal.clearUID();
	tr.total++;
	if (game->saved_mirror_portal != save.game->saved_mirror_portal)
	{
		printf("game->saved_mirror_portal != save.game->saved_mirror_portal\n");
		tr.failed++;
		return tr;
	}

	SAVE_TEST_BITSTRING(gen_doscript);
	SAVE_TEST_VECTOR(gen_exitState);
	SAVE_TEST_VECTOR(gen_reloadState);
	SAVE_TEST_VECTOR_2D(gen_initd);
	SAVE_TEST_VECTOR_MAP(gen_inst_init);
	SAVE_TEST_VECTOR_2D(gen_data);
	SAVE_TEST_VECTOR_2D(screen_data);
	SAVE_TEST_VECTOR(xstates);
	SAVE_TEST_VECTOR_2D(xdoors);
	SAVE_TEST_VECTOR(gen_eventstate);
	SAVE_TEST_VECTOR(gswitch_timers);
	SAVE_TEST_VECTOR_NOFMT(compat_saved_user_objects);
	SAVE_TEST_VECTOR_NOFMT(user_portals);
	SAVE_TEST_VECTOR(OverrideItems);
	tr.total++;
	if (game->engine_object_slots.size() != save.game->engine_object_slots.size())
	{
		printf("game->engine_object_slots.size() != save.game->engine_object_slots.size()\n");
		tr.failed++;
	}
	else
	{
		SAVE_TEST_VECTOR_NOFMT(engine_object_slots);
	}

	// Now do the header.
	tr.total++;
	if (game->header != save.game->header)
	{
		printf("game->header != save.game->header\n");
		tr.failed++;
		return tr;
	}

#ifndef _WIN32
	// Now do the entire thing.
	tr.total++;
	if (*game != *save.game)
	{
		printf("game != save.game\n");
		tr.failed++;
		return tr;
	}
#endif

	// Old builds wrote saves whose gen_initd vecs were bounded below 8
	// (the save-file split migration stamped default-constructed state).
	// Loading such a save must not throw, and normalize() must heal the
	// bounds without losing the stored args.
	tr.total++;
	{
		gamedata* bad = new gamedata();
		bad->gen_initd[7] = bounded_vec<byte,int32_t>{3};
		bad->gen_initd[7][0] = 1234;
		bool threw = false;
		extern void load_genscript(const gamedata& gd);
		try { load_genscript(*bad); }
		catch (std::exception const&) { threw = true; }
		bad->normalize();
		if (threw || bad->gen_initd[7].size() != 8 || bad->gen_initd[7][0] != 1234)
		{
			printf("failed short-bounded gen_initd test\n");
			tr.failed++;
		}
		delete bad;
	}

	// An unreadable save file must not stop the saves folder from loading. Done in a
	// temporary working directory, so the default saves folder (and no config file) is used.
	tr.total++;
	{
		auto old_cwd = fs::current_path();
		auto dir = fs::temp_directory_path() / "zc_saves_test";
		fs::remove_all(dir);
		fs::create_directories(dir / "saves");
		fs::current_path(dir);

		save_t good;
		good.game = game;
		good.header = &game->header;
		good.path = "saves/good.sav";
		good.write_to_disk = true;
		bool wrote = _write_save(&good, err);
		good.game = nullptr;
		good.header = nullptr;

		std::ofstream("saves/bad.sav", std::ios::binary) << "not a save file";

		bool loaded = wrote && saves_load(err);
		int good_slots = 0, bad_slots = 0;
		for (int i = 0; loaded && i < saves_count(); i++)
		{
			if (saves_get_slot(i))
				good_slots++;
			else
				bad_slots++;
		}

		fs::current_path(old_cwd);
		fs::remove_all(dir);

		if (!loaded || good_slots != 1 || bad_slots != 1)
		{
			printf("failed unreadable save test: loaded %d, good %d, bad %d, err: %s\n", loaded, good_slots, bad_slots, err.c_str());
			tr.failed++;
		}
	}

	// A save from a newer version should say so, instead of a generic read error.
	tr.total++;
	{
		auto path = fs::temp_directory_path() / "zc_saves_test_too_new.sav";
		PACKFILE* f = pack_fopen(path.string().c_str(), F_WRITE_PACKED);
		bool wrote = f && p_mputl(ID_SAVEGAME, f) && p_iputw(V_SAVEGAME + 1, f);
		if (f)
			pack_fclose(f);

		save_t too_new;
		std::string load_err;
		bool loaded = wrote && _load_from_save_file_expect_one(ReadMode::Header, path, too_new, load_err);
		fs::remove(path);

		if (!wrote || loaded || !load_err.contains("newer version"))
		{
			printf("failed too-new save test: wrote %d, loaded %d, err: %s\n", wrote, loaded, load_err.c_str());
			tr.failed++;
		}
	}

	// Saving moves the old save into the backup folder, numbered after the newest backup
	// there, and then deletes the oldest backups past the limit.
	tr.total++;
	{
		auto old_cwd = fs::current_path();
		auto dir = fs::temp_directory_path() / "zc_saves_test_backups";
		fs::remove_all(dir);
		fs::create_directories(dir / "saves/backup/save");
		fs::current_path(dir);
		for (int i = 1; i <= 12; i++)
			std::ofstream(fmt::format("saves/backup/save/save-backup-{:03}.sav", i), std::ios::binary) << "old backup";
		std::ofstream("saves/backup/save/unrelated.txt", std::ios::binary) << "keep me";
		std::ofstream("saves/save.sav", std::ios::binary) << "old save";

		auto list_backups = [] {
			std::vector<std::string> names;
			for (auto& entry : fs::directory_iterator("saves/backup/save"))
				names.push_back(entry.path().filename().string());
			std::sort(names.begin(), names.end());
			return names;
		};

		save_t s;
		s.game = game;
		s.header = &game->header;
		s.path = "saves/save.sav";
		s.write_to_disk = true;
		std::string write_err;
		bool wrote = _write_save(&s, write_err, 3);
		auto after_first = list_backups();
		std::ifstream in("saves/backup/save/save-backup-013.sav", std::ios::binary);
		std::string newest((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
		in.close();
		wrote = wrote && _write_save(&s, write_err, 0);
		auto after_second = list_backups();
		bool save_exists = fs::exists("saves/save.sav");

		// A standalone game's save can have any extension.
		std::ofstream("saves/other.dat", std::ios::binary) << "old save";
		s.path = "saves/other.dat";
		wrote = wrote && _write_save(&s, write_err, 3) && _write_save(&s, write_err, 3);
		bool kept_both = fs::exists("saves/backup/other/other-backup-001.dat") && fs::exists("saves/backup/other/other-backup-002.dat");
		s.game = nullptr;
		s.header = nullptr;

		fs::current_path(old_cwd);
		fs::remove_all(dir);

		std::vector<std::string> expected_first = {"save-backup-011.sav", "save-backup-012.sav", "save-backup-013.sav", "unrelated.txt"};
		std::vector<std::string> expected_second = {"unrelated.txt"};
		if (!wrote || after_first != expected_first || newest != "old save" || after_second != expected_second || !save_exists || !kept_both)
		{
			printf("failed save backup test: wrote %d, kept both: %d, err: %s, first: %s, second: %s, newest: %s\n",
				wrote, kept_both, write_err.c_str(), fmt::format("{}", fmt::join(after_first, ",")).c_str(),
				fmt::format("{}", fmt::join(after_second, ",")).c_str(), newest.c_str());
			tr.failed++;
		}
	}

// The web build's file system ignores the file size limit, so writes can't be made to fail.
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
	// When the disk refuses a write (here a file size limit stands in for a full disk),
	// saving should fail and say why, and leave the existing save alone. Once with a small
	// save, which only reaches the disk when the file is closed, and once with big global
	// arrays, which reach it while they are written.
	for (bool big : {false, true})
	{
		tr.total++;

		auto old_cwd = fs::current_path();
		auto dir = fs::temp_directory_path() / "zc_saves_test_write_error";
		fs::remove_all(dir);
		fs::create_directories(dir / "saves");
		fs::current_path(dir);
		std::ofstream("saves/save.sav", std::ios::binary) << "old save";

		gamedata* g = new gamedata();
		if (big)
		{
			g->globalRAM.resize(1);
			g->globalRAM[0].Resize(100000);
			for (int i = 0; i < 100000; i++)
				g->globalRAM[0][i] = i * 7919;
		}

		save_t s;
		s.game = g;
		s.header = &g->header;
		s.path = "saves/save.sav";
		s.write_to_disk = true;

		struct rlimit old_limit;
		getrlimit(RLIMIT_FSIZE, &old_limit);
		struct rlimit limit = old_limit;
		limit.rlim_cur = 64;
		auto old_handler = signal(SIGXFSZ, SIG_IGN);
		setrlimit(RLIMIT_FSIZE, &limit);
		std::string write_err;
		bool wrote = _write_save(&s, write_err);
		setrlimit(RLIMIT_FSIZE, &old_limit);
		signal(SIGXFSZ, old_handler);

		std::ifstream in("saves/save.sav", std::ios::binary);
		std::string contents((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
		in.close();

		s.game = nullptr;
		s.header = nullptr;
		delete g;
		fs::current_path(old_cwd);
		fs::remove_all(dir);

		std::string reason = std::generic_category().message(EFBIG);
		if (wrote || !write_err.contains(reason) || contents != "old save")
		{
			printf("failed write error test (big: %d): wrote %d, err: %s, old save kept: %d\n", big, wrote, write_err.c_str(), contents == "old save");
			tr.failed++;
		}
	}
#endif

	return tr;
}
