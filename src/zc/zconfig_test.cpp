// Checks that per-quest settings survive a round trip through the config file,
// whose parser ends section and key names at characters like '#' and '=', that
// rewriting a config file doesn't disturb another program reading it, and that
// a config file is only rewritten when something in it changed.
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

// Setting a value to what it already is should not write the config file out
// again. Every write is a chance for another program to lose a change it made
// in between, and the player sets a few values every time it closes.
TestResults test_config_unchanged_set([[maybe_unused]] bool verbose)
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

	auto dir = std::filesystem::temp_directory_path() / "zc_config_unchanged_set_test";
	std::filesystem::remove_all(dir);
	std::filesystem::create_directories(dir);
	auto cfg_path = dir / "test.cfg";
	std::string cfg_path_str = cfg_path.string();

	// Stands in for the file having been written by someone else: if the next
	// flush writes the config, this is gone.
	const std::string marker = "[other]\nwritten_by = someone else\n";
	auto put_marker = [&] {
		std::ofstream(cfg_path, std::ios::binary | std::ios::trunc) << marker;
	};
	auto has_marker = [&] {
		std::ifstream in(cfg_path, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()) == marker;
	};
	// Loads the config, runs `set`, swaps in the marker file, and flushes.
	// Returns whether the flush wrote the config.
	auto writes = [&](auto set) {
		std::ofstream(cfg_path, std::ios::binary | std::ios::trunc)
			<< "[section]\ntext = hello world\nnumber = 5\nHex=0x1F\n";
		set_config_file(cfg_path_str.c_str());
		set();
		put_marker();
		flush_config_file();
		return !has_marker();
	};

	push_config_state();

	check("same string is not written", !writes([] { set_config_string("section", "text", "hello world"); }));
	check("same int is not written", !writes([] { set_config_int("section", "number", 5); }));
	check("names match without regard to case", !writes([] { set_config_int("SECTION", "Number", 5); }));
	check("deleting a missing key is not written", !writes([] { set_config_string("section", "missing", nullptr); }));
	check("deleting from a missing section is not written", !writes([] { set_config_string("nowhere", "missing", ""); }));

	check("different string is written", writes([] { set_config_string("section", "text", "hello"); }));
	check("string differing in case is written", writes([] { set_config_string("section", "text", "Hello World"); }));
	check("different int is written", writes([] { set_config_int("section", "number", 6); }));
	// The same number, but not as it is stored in the file.
	check("same value in another form is written", writes([] { set_config_int("section", "hex", 31); }));
	check("new key is written", writes([] { set_config_int("section", "new", 5); }));
	check("same key in another section is written", writes([] { set_config_int("section2", "number", 5); }));
	check("deleting a key is written", writes([] { set_config_string("section", "number", nullptr); }));
	// One real change is enough, whatever else was set.
	check("a change among unchanged sets is written", writes([] {
		set_config_int("section", "number", 5);
		set_config_string("section", "text", "bye");
		set_config_string("section", "missing", nullptr);
	}));

	// A file that doesn't exist yet is created by the first real value.
	std::filesystem::remove(cfg_path);
	set_config_file(cfg_path_str.c_str());
	set_config_string("section", "missing", nullptr);
	flush_config_file();
	check("deleting a key doesn't create the file", !std::filesystem::exists(cfg_path));
	set_config_int("section", "number", 5);
	flush_config_file();
	check("a new value creates the file", std::filesystem::exists(cfg_path));

	// Leave a config that has nothing to write behind, for the pop.
	set_config_file(cfg_path_str.c_str());
	pop_config_state();

	std::filesystem::remove_all(dir);
	return tr;
}
