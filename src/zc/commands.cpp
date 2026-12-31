#include "zc/commands.h"
#include "zc/fuzz.h"
#include "core/misctypes.h"
#include "core/qst.h"
#include "base/zapp.h"
#include "test_runner/test_runner.h"
#include "zc/scripting/jit/jit.h"
#include "zc/replay_upload.h"
#include "zc/saves.h"
#include "zc/script_debug.h"
#include "zc/zasm_optimize.h"
#include "zc/zasm_pipeline.h"
#include "zc/zasm_utils.h"
#include "zc/zc_sys.h"
#include "zc/zelda.h"
#include <fstream>

static void do_load_and_quit_command(const char* quest_path, bool jit_precompile)
{
	byte skip_flags[] = {0, 0, 0, 0};
	int ret = loadquest(quest_path,&QHeader,&QMisc,tunes+ZC_MIDI_COUNT,false,skip_flags,true,false,0xFF);
	if (ret)
		zapp_exit(ret);

	strcpy(qstpath, quest_path);
	printf("Hash: %s\n", QHeader.hash().c_str());

	if (jit_precompile)
		jit_set_enabled(true);
	zasm_pipeline_init(true);

	zapp_exit(0);
}

static void do_extract_zasm_command(const char* quest_path)
{
	byte skip_flags[] = {0, 0, 0, 0};
	int ret = loadquest(quest_path,&QHeader,&QMisc,tunes+ZC_MIDI_COUNT,false,skip_flags,false,false,0xFF);
	if (ret)
		zapp_exit(ret);

	DEBUG_PRINT_TO_FILE = true;
	strcpy(qstpath, quest_path);
	bool top_functions = true;
	bool generate_yielder = get_flag_bool("-extract-zasm-yielder").value_or(false);
	if (get_flag_bool("-jit").value_or(false))
		jit_set_enabled(true);
	zasm_pipeline_init(true);
	zasm_for_every_script(true, [&](zasm_script* script){
		ScriptDebugHandle h(script, ScriptDebugHandle::OutputSplit::ByScript, script->name);
		h.print(zasm_to_string(script, top_functions, generate_yielder).c_str());
	});
	if (zasm_debug_data.exists())
	{
		auto output_folder = get_flag_string("-script-runtime-debug-folder").value_or("zscript-debug");
		for (auto source_file : zasm_debug_data.source_files)
		{
			std::string path = fmt::format("{}/scripts/{}/{}", output_folder, util::find_filename(qstpath), source_file.path);
			util::replstr(path, "..", "");
			fs::create_directories(fs::path(path).parent_path().string());
			std::ofstream out(path, std::ios::binary);
			out << source_file.contents;
			out.close();
		}
	}

	zapp_exit(0);
}

void zplayer_handle_commands()
{
#ifdef ZC_FUZZ
	if (zplayer_fuzz_requested())
		zplayer_fuzz_main();
#endif

	int test_zc_arg = zapp_check_switch("-test-zc");
	if (test_zc_arg)
	{
		int fake_errno = 0;
		allegro_errno = &fake_errno;

		bool verbose = zapp_check_switch("-verbose") || zapp_check_switch("-v");
		bool success = true;

		extern TestResults test_packfile(bool);
		if (!run_tests(test_packfile, "test_packfile", verbose)) success = false;

		extern TestResults test_saves(bool);
		if (!run_tests(test_saves, "test_saves", verbose)) success = false;

		extern TestResults test_zasm_optimize(bool);
		if (!run_tests(test_zasm_optimize, "test_zasm_optimize", verbose)) success = false;

		extern TestResults test_arrays(bool);
		if (!run_tests(test_arrays, "test_arrays", verbose)) success = false;

		extern TestResults test_register_routing(bool);
		if (!run_tests(test_register_routing, "test_register_routing", verbose)) success = false;

		extern TestResults test_user_objects(bool);
		if (!run_tests(test_user_objects, "test_user_objects", verbose)) success = false;

		extern TestResults test_parse_user_path(bool);
		if (!run_tests(test_parse_user_path, "test_parse_user_path", verbose)) success = false;

		extern TestResults test_zcmusic(bool);
		if (!run_tests(test_zcmusic, "test_zcmusic", verbose)) success = false;

		extern TestResults test_scalar_registers(bool);
		if (!run_tests(test_scalar_registers, "test_scalar_registers", verbose)) success = false;

#ifndef __EMSCRIPTEN__
		extern TestResults test_debugger(bool);
		if (!run_tests(test_debugger, "test_debugger", verbose)) success = false;
#endif

		extern TestResults test_control_scheme(bool);
		if (!run_tests(test_control_scheme, "test_control_scheme", verbose)) success = false;

		extern TestResults test_font_coverage(bool);
		if (!run_tests(test_font_coverage, "test_font_coverage", verbose)) success = false;

		extern TestResults test_lightbeam(bool);
		if (!run_tests(test_lightbeam, "test_lightbeam", verbose)) success = false;

		extern TestResults test_trigger_graph(bool);
		if (!run_tests(test_trigger_graph, "test_trigger_graph", verbose)) success = false;

		extern TestResults test_qst_cfg_header(bool);
		if (!run_tests(test_qst_cfg_header, "test_qst_cfg_header", verbose)) success = false;

		extern TestResults test_config_shared_file(bool);
		if (!run_tests(test_config_shared_file, "test_config_shared_file", verbose)) success = false;

		extern TestResults test_config_unchanged_set(bool);
		if (!run_tests(test_config_unchanged_set, "test_config_unchanged_set", verbose)) success = false;

#ifndef __EMSCRIPTEN__
		// These load a quest from the tests folder on the host, which the web build can't reach.
		extern TestResults test_title_reload(bool);
		if (!run_tests(test_title_reload, "test_title_reload", verbose)) success = false;

		extern TestResults test_title_standalone(bool);
		if (!run_tests(test_title_standalone, "test_title_standalone", verbose)) success = false;

		extern TestResults test_title_standalone_quest_path(bool);
		if (!run_tests(test_title_standalone_quest_path, "test_title_standalone_quest_path", verbose)) success = false;

		extern TestResults test_title_save_icon(bool);
		if (!run_tests(test_title_save_icon, "test_title_save_icon", verbose)) success = false;

		extern TestResults test_old_quest_enemy_weapon_step(bool);
		if (!run_tests(test_old_quest_enemy_weapon_step, "test_old_quest_enemy_weapon_step", verbose)) success = false;
#endif

		if (success)
			printf("all tests passed\n");
		else
			printf("tests failed\n");

		// Stop the JIT worker threads before exit handlers run.
		zasm_pipeline_shutdown();

		zapp_exit(success ? 0 : 1);
	}

	if (zapp_check_switch("-upload-replays"))
	{
#ifdef HAS_CURL
		replay_upload();
		zapp_exit(0);
#else
		zapp_exit(1);
#endif
	}

	int only_arg = zapp_check_switch("-only", {"qst"});
	if (only_arg)
	{
		fs::path only_path = fs::current_path() / zapp_get_arg_string(only_arg + 1);
		only_qstpath = only_path.string();
		if (only_path.extension() != ".qst")
			Z_error_fatal("-only value must be a qst file, but got: %s\n", only_qstpath.c_str());
		if (!fs::exists(only_path))
			Z_error_fatal("Could not find file: %s\n", only_qstpath.c_str());
	}

	int test_opt_zasm_arg = zapp_check_switch("-test-optimize-zasm", {"qst"});
	if (test_opt_zasm_arg)
	{
		std::string path = zapp_get_arg_string(test_opt_zasm_arg + 1);
		zasm_optimize_run_for_file(path);
		zapp_exit(0);
	}

	int load_and_quit_arg = zapp_check_switch("-load-and-quit", {"qst"});
	if (load_and_quit_arg > 0)
	{
		std::string path = zapp_get_arg_string(load_and_quit_arg + 1);
		bool jit_precompile = zapp_check_switch("-jit-precompile");
		do_load_and_quit_command(path.c_str(), jit_precompile);
	}

	int dump_qrs_arg = zapp_check_switch("-dump-qrs", {"qst"});
	if (dump_qrs_arg > 0)
	{
		std::string path = zapp_get_arg_string(dump_qrs_arg + 1);
		do_dump_qrs_command(path.c_str());
	}

	int dump_dmaps_arg = zapp_check_switch("-dump-dmaps", {"qst"});
	if (dump_dmaps_arg > 0)
	{
		std::string path = zapp_get_arg_string(dump_dmaps_arg + 1);
		do_dump_dmaps_command(path.c_str());
	}

	int dump_screen_arg = zapp_check_switch("-dump-screen", {"qst", "map", "screen"});
	if (dump_screen_arg > 0)
	{
		std::string path = zapp_get_arg_string(dump_screen_arg + 1);
		int map = zapp_get_arg_int(dump_screen_arg + 2);
		int screen = zapp_get_arg_int(dump_screen_arg + 3);
		do_dump_screen_command(path.c_str(), map, screen);
	}

	int dump_region_arg = zapp_check_switch("-dump-region", {"qst", "map", "screen"});
	if (dump_region_arg > 0)
	{
		std::string path = zapp_get_arg_string(dump_region_arg + 1);
		int map = zapp_get_arg_int(dump_region_arg + 2);
		int screen = zapp_get_arg_int(dump_region_arg + 3);
		do_dump_region_command(path.c_str(), map, screen);
	}

	int dump_items_arg = zapp_check_switch("-dump-items", {"qst"});
	if (dump_items_arg > 0)
	{
		std::string path = zapp_get_arg_string(dump_items_arg + 1);
		do_dump_items_command(path.c_str());
	}

	int dump_strings_arg = zapp_check_switch("-dump-strings", {"qst"});
	if (dump_strings_arg > 0)
	{
		std::string path = zapp_get_arg_string(dump_strings_arg + 1);
		do_dump_strings_command(path.c_str());
	}

	int render_screen_arg = zapp_check_switch("-render-screen", {"qst", "map", "screen", "out.png"});
	if (render_screen_arg > 0)
	{
		std::string path = zapp_get_arg_string(render_screen_arg + 1);
		int map = zapp_get_arg_int(render_screen_arg + 2);
		int screen = zapp_get_arg_int(render_screen_arg + 3);
		std::string out_path = zapp_get_arg_string(render_screen_arg + 4);
		int dmap_arg = zapp_check_switch("-render-dmap", {"dmap"});
		int dmap_index = dmap_arg > 0 ? zapp_get_arg_int(dmap_arg + 1) : -1;
		bool overlay = zapp_check_switch("-render-overlay") > 0;
		do_render_screen_command(path.c_str(), map, screen, out_path.c_str(), dmap_index, overlay);
	}

	int extract_zasm_arg = zapp_check_switch("-extract-zasm", {"qst"});
	if (extract_zasm_arg > 0)
	{
		std::string path = zapp_get_arg_string(extract_zasm_arg + 1);
		do_extract_zasm_command(path.c_str());
	}

	int create_save_arg = zapp_check_switch("-create-save", {"qst"});
	if (create_save_arg)
	{
		set_headless_mode();

		std::string path = zapp_get_arg_string(create_save_arg + 1);

		gamedata* new_game = new gamedata();
		new_game->header.name = "hiro";
		new_game->header.qstpath = path;
		new_game->set_maxlife(3*16);
		new_game->set_life(3*16);
		new_game->set_maxbombs(8);
		new_game->set_continue_dmap(0);
		new_game->set_continue_scrn(0xFF);

		if (auto r = saves_create_slot(new_game); !r)
			Z_error_fatal("failed to create save file: %s\n", r.error().c_str());

		zapp_exit(0);
	}

	if (zapp_check_switch("-no_console"))
		console_enabled = false;
}
