// Checks that per-quest settings survive a round trip through the config file,
// whose parser ends section and key names at characters like '#' and '=', and
// that rewriting a config file doesn't disturb another program reading it.
//
// Run with `zplayer -test-zc <tests dir>`.

#include "allegro/config.h"
#include "test_runner/test_runner.h"
#include "zconfig.h"
#include <filesystem>
#include <fmt/format.h>
#include <fstream>
#include <iterator>
#include <string>

TestResults test_qst_cfg_header([[maybe_unused]] bool verbose)
{
	TestResults tr{};

	auto dir = std::filesystem::temp_directory_path() / "zc_qst_cfg_header_test";
	std::filesystem::create_directories(dir);
	std::string cfg_path = (dir / "test.cfg").string();
	std::filesystem::remove(cfg_path);

	const char* quest_paths[] = {
		"#Quests/My Quest/quest.qst",
		"Quests/key=value/quest.qst",
		"Quests/[Beta] Quest #2.qst",
	};

	push_config_state();
	set_config_file(cfg_path.c_str());
	for (auto quest_path : quest_paths)
	{
		std::string header = qst_cfg_header_from_path((dir / quest_path).string());
		// Per-quest settings use the header both as a section (e.g. Test Init
		// Data) and inside a key (e.g. the quest's control scheme).
		set_config_string(header.c_str(), "value", "section");
		set_config_string("Controls", fmt::format("qst_controls__{}", header).c_str(), "key");
	}
	flush_config_file();

	// Reload from disk, so the names go through the parser.
	set_config_file(cfg_path.c_str());
	for (auto quest_path : quest_paths)
	{
		std::string header = qst_cfg_header_from_path((dir / quest_path).string());
		std::string as_section = get_config_string(header.c_str(), "value", "");
		std::string as_key = get_config_string("Controls", fmt::format("qst_controls__{}", header).c_str(), "");

		tr.total++;
		if (as_section != "section" || as_key != "key")
		{
			fmt::println("failed: {}: header \"{}\" read back section=\"{}\" key=\"{}\"", quest_path, header, as_section, as_key);
			tr.failed++;
		}
	}
	pop_config_state();

	std::filesystem::remove_all(dir);
	return tr;
}

// Several programs can share a config file: two copies of the player, the
// launcher (which edits the other programs' configs), or a parallel test run.
// A config is saved by writing a new file and moving it over the old one, so
// one of the others reading at that moment gets a whole config - not an empty
// or half-written one that it would later save back, losing every setting.
TestResults test_config_shared_file([[maybe_unused]] bool verbose)
{
	TestResults tr{};

	auto check = [&](const char* what, bool ok) {
		tr.total++;
		if (!ok)
		{
			fmt::println("failed: {}", what);
			tr.failed++;
		}
	};
	auto read_all = [](std::istream& in) {
		return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
	};

	auto dir = std::filesystem::temp_directory_path() / "zc_config_shared_file_test";
	std::filesystem::remove_all(dir);
	std::filesystem::create_directories(dir);
	auto cfg_path = dir / "test.cfg";

	push_config_state();
	set_config_file(cfg_path.string().c_str());
	// Enough to not fit in a single write.
	const int num_keys = 500;
	for (int i = 0; i < num_keys; i++)
		set_config_int("section", fmt::format("key_{}", i).c_str(), i);
	flush_config_file();

	std::string before;
	{
		std::ifstream in(cfg_path, std::ios::binary);
		before = read_all(in);
	}
	check("config was written", before.find("key_499 = 499") != std::string::npos);

	// Someone starts reading, then the config is rewritten before they finish.
	{
		std::ifstream reader(cfg_path, std::ios::binary);
		set_config_int("section", "key_0", 12345);
		flush_config_file();
#ifndef _WIN32
		// Windows doesn't allow replacing a file that is open, so there the
		// save waits a moment for readers to finish, then writes in place.
		check("a reader mid-rewrite sees the old config, whole", reader && read_all(reader) == before);
#endif
	}

	// Reload from disk.
	set_config_file(cfg_path.string().c_str());
	check("rewrite saved the change", get_config_int("section", "key_0", -1) == 12345);
	check("rewrite kept the rest", get_config_int("section", "key_499", -1) == 499);
	pop_config_state();

	// The same, for the other kind of config file (controls.cfg).
	auto a5_cfg_path = dir / "test_a5.cfg";
	{
		zc_a5_cfg cfg(a5_cfg_path.string());
		for (int i = 0; i < num_keys; i++)
			cfg.set_config("section", fmt::format("key_{}", i).c_str(), i);
		check("a5 config was written", cfg.save());

		{
			std::ifstream in(a5_cfg_path, std::ios::binary);
			before = read_all(in);
		}

		{
			std::ifstream reader(a5_cfg_path, std::ios::binary);
			cfg.set_config("section", "key_0", 12345);
			check("a5 rewrite saved", cfg.save());
#ifndef _WIN32
			check("a5: a reader mid-rewrite sees the old config, whole", reader && !before.empty() && read_all(reader) == before);
#endif
		}

		check("a5 rewrite saved the change", cfg.load() && cfg.get_config_int("section", "key_0") == 12345);
		check("a5 rewrite kept the rest", cfg.get_config_int("section", "key_499") == 499);
	}

	int num_files = 0;
	for ([[maybe_unused]] auto& entry : std::filesystem::directory_iterator(dir))
		num_files++;
	check("no temporary files left behind", num_files == 2);

	std::filesystem::remove_all(dir);
	return tr;
}
