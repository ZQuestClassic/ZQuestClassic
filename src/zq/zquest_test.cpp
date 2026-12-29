// Editor tests. Run via `zeditor -test-zc <tests dir>` (see
// zeditor_handle_commands); tests/test_zeditor.py drives that.

#include "base/combo.h"
#include "base/misctypes.h"
#include "base/zdefs.h"
#include "qst.h"
#include "items.h"
#include "base/packfile.h"
#include "new_subscr.h"
#include "test_runner/assert.h"
#include "test_runner/test_runner.h"
#include "tiles.h"
#include "base/colors.h"
#include "zq/zq_class.h"
#include "zq/zquest.h"

#include <cstring>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace fs = std::filesystem;

static fs::path test_dir;

void set_zquest_test_dir(std::string const& dir)
{
	test_dir = dir;
}

namespace
{

// What Quest > Defaults resets, captured from the loaded quest so two
// quest loads can be compared.
struct ComboKey
{
	int32_t tile;
	byte flip, walk, type, csets, frames, speed;
	word nextcombo;
	byte nextcset, flag;
	bool operator==(ComboKey const&) const = default;
};

struct Tile
{
	byte format;
	std::vector<byte> data;
	bool operator==(Tile const&) const = default;
};

struct DefaultsSnapshot
{
	std::vector<ComboKey> combos;
	std::vector<Tile> tiles;
	std::vector<byte> colors;
	std::vector<itemdata> items;
	std::vector<wpndata> sprites;
};

// itemdata has no operator==, but the loader memsets each entry before
// filling it, so a byte compare is sound.
template<typename T>
bool bytes_equal(std::vector<T> const& a, std::vector<T> const& b)
{
	return a.size() == b.size() && memcmp(a.data(), b.data(), a.size() * sizeof(T)) == 0;
}

// wpndata has no operator== either, and the loader copies it in from a
// stack local without zeroing it first, so its padding byte holds whatever
// was on the stack. Compare the fields, not the bytes.
bool wpns_equal(std::vector<wpndata> const& a, std::vector<wpndata> const& b)
{
	if (a.size() != b.size())
		return false;
	for (size_t i = 0; i < a.size(); ++i)
	{
		auto const& x = a[i];
		auto const& y = b[i];
		if (x.tile != y.tile || x.misc != y.misc || x.csets != y.csets
			|| x.frames != y.frames || x.speed != y.speed || x.type != y.type
			|| x.script != y.script)
			return false;
	}
	return true;
}

DefaultsSnapshot snapshot_defaults()
{
	DefaultsSnapshot s;
	for (auto const& c : combobuf)
		s.combos.push_back({c.tile, c.flip, c.walk, c.type, c.csets, c.frames, c.speed,
			c.nextcombo, c.nextcset, c.flag});
	for (int32_t t = 0; t < NEWMAXTILES; ++t)
	{
		Tile tile{newtilebuf[t].format, {}};
		if (newtilebuf[t].data)
			tile.data.assign(newtilebuf[t].data, newtilebuf[t].data + tilesize(tile.format));
		s.tiles.push_back(std::move(tile));
	}
	s.colors.assign(colordata, colordata + psTOTAL255);
	s.items.assign(itemsbuf, itemsbuf + MAXITEMS);
	s.sprites.assign(wpnsbuf, wpnsbuf + MAXWPNS);
	return s;
}

void load(fs::path const& path)
{
	int32_t ret = load_quest(path.string().c_str(), false);
	if (ret)
		throw std::runtime_error(fmt::format("failed to load {}: ret == {}", path.string(), ret));
}

// Quest > Defaults reads sections out of the template quest with another
// quest open. Each must succeed and leave that part of the open quest
// matching the template.
void test_defaults_apply()
{
	load(test_dir / "replays/classic_1st.qst");
	auto before = snapshot_defaults();

	assertTrue(init_combos(true, &header));
	assertTrue(init_tiles(true, &header));
	assertTrue(init_colordata(true, &header, &QMisc));
	assertTrue(reset_items(true, &header));
	assertTrue(reset_wpns(true, &header));
	auto after = snapshot_defaults();

	// The two quests differ, so a reset that did nothing shows up here.
	assertTrue(after.combos != before.combos);
	assertTrue(after.tiles != before.tiles);
	assertTrue(after.colors != before.colors);
	assertTrue(!bytes_equal(after.items, before.items));
	assertTrue(!wpns_equal(after.sprites, before.sprites));

	// Same path init_section opens the template by, relative to the cwd.
	load("modules/classic/default.qst");
	auto expected = snapshot_defaults();
	assertTrue(after.combos == expected.combos);
	assertTrue(after.tiles == expected.tiles);
	assertTrue(after.colors == expected.colors);
	assertTrue(bytes_equal(after.items, expected.items));
	assertTrue(wpns_equal(after.sprites, expected.sprites));
}

// Files that can't be imported are reported as failures.
void test_import_errors()
{
	load(test_dir / "replays/classic_1st.qst");

	auto path = (fs::temp_directory_path() / "zquest_test_import.dat").string();
	auto write_header = [&](dword section_id, std::optional<word> version) {
		PACKFILE* f = pack_fopen_password(path.c_str(), F_WRITE, "");
		assertTrue(f != nullptr);
		assertTrue(p_mputl(section_id, f));
		if (version)
			assertTrue(p_iputw(*version, f));
		pack_fclose(f);
	};

	ZCSubscreen sub{};
	sub.name = "test";
	assertTrue(save_subscreen(path.c_str(), sub));
	ZCSubscreen loaded{};
	assertTrue(load_subscreen(path.c_str(), loaded));
	assertEqual(loaded.name, sub.name);

	// From a newer version.
	write_header(ID_SUBSCREEN, V_SUBSCREEN + 1);
	assertTrue(!load_subscreen(path.c_str(), loaded));
	assertEqual(loaded.name, sub.name);

	// Cut off before and after the section version.
	write_header(ID_GRAPHICSPACK, std::nullopt);
	assertTrue(!load_zgp(path.c_str()));
	write_header(ID_GRAPHICSPACK, V_GRAPHICSPACK);
	assertTrue(!load_zgp(path.c_str()));

	assertTrue(save_zgp(path.c_str()));
	assertTrue(load_zgp(path.c_str()));

	fs::remove(path);
}

// Runs for every new quest, and shows an error if it fails.
void test_reset_templates()
{
	load(test_dir / "replays/classic_1st.qst");
	assertTrue(Map.reset_templates(false));
}

// An ordinary load isn't a change. (Headless, the bugfix popup is declined.)
void test_load_is_saved()
{
	mark_save_dirty();
	load(test_dir / "replays/classic_1st.qst");
	assertTrue(saved);
	assertTrue(autosaved);
}

} // namespace

TestResults test_zquest(bool verbose)
{
	TestResults tr{};
	struct { const char* name; void (*fn)(); } tests[] = {
		{ "defaults_apply", test_defaults_apply },
		{ "import_errors", test_import_errors },
		{ "reset_templates", test_reset_templates },
		{ "load_is_saved", test_load_is_saved },
	};

	for (auto& test : tests)
	{
		++tr.total;
		try
		{
			test.fn();
			if (verbose)
				fmt::println("  [PASS] {}", test.name);
		}
		catch (const std::exception& e)
		{
			++tr.failed;
			fmt::println("  [FAIL] {}\n{}", test.name, e.what());
		}
	}

	return tr;
}
