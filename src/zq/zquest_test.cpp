// Editor tests. Run via `zeditor -test-zc <tests dir>` (see
// zeditor_handle_commands); tests/test_zeditor.py drives that.

#include "base/combo.h"
#include "base/fonts.h"
#include "base/misctypes.h"
#include "base/zdefs.h"
#include "drawing.h"
#include "qst.h"
#include "items.h"
#include "base/packfile.h"
#include "new_subscr.h"
#include "test_runner/assert.h"
#include "test_runner/test_runner.h"
#include "tiles.h"
#include "base/colors.h"
#include "zq/zq_class.h"
#include "zq/zq_misc.h"
#include "zq/zquest.h"

#include <cstring>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace fs = std::filesystem;

extern uint8_t ViewLayer2BG, ViewLayer3BG;
extern int32_t LayerDitherBG, LayerDitherSz;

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

// Screen 0x00 with a solid background layer 2 (screen 0x10) and layer 3 (screen 0x11). Its own
// combos are blank. The tiles are one color, the same as the layer's number.
struct BackgroundLayersFixture
{
	static constexpr int BLANK = 1;

	// Which labels and overlays to draw (cFLAGS, cWALK, ...).
	int flags = 0;

	BackgroundLayersFixture()
	{
		// The labels need a font, which -test-zc doesn't otherwise set up.
		if (!get_zc_font(font_z3smallfont))
			a4fonts[font_z3smallfont] = font;

		load(test_dir / "replays/classic_1st.qst");
		for (int color = 0; color < 8; ++color)
		{
			int tile = 100 + color;
			reset_tile(newtilebuf, tile, tf8Bit);
			memset(newtilebuf[tile].data, color, 256);
			auto& combo = combobuf[BLANK + color];
			combo.clear();
			combo.set_tile(tile);
		}
		register_blank_tiles();

		for (int i = 0; i < 0x80; ++i)
		{
			TheMaps[i].zero_memory();
			TheMaps[i].valid = mVALID;
		}
		fill(0x00, 0);
		fill(0x10, 2);
		fill(0x11, 3);
		screen().flags7 = fLAYER2BG | fLAYER3BG;
		set_layer(2, 0x10);
		set_layer(3, 0x11);
		set_view(false, false);
		for (int& mask : LayerMaskInt)
			mask = 1;
	}

	~BackgroundLayersFixture()
	{
		set_view(false, false);
		for (int& mask : LayerMaskInt)
			mask = 1;
		LayerDitherBG = -1;
		CurrentLayer = 0;
		Map.setCurrScr(0x00);
	}

	mapscr& screen()
	{
		return TheMaps[0];
	}

	void fill(int screen, int color)
	{
		for (int i = 0; i < 176; ++i)
			TheMaps[screen].data[i] = BLANK + color;
	}

	void set_layer(int layer, int layer_screen)
	{
		screen().layermap[layer - 1] = 1;
		screen().layerscreen[layer - 1] = layer_screen;
		screen().layeropacity[layer - 1] = 255;
	}

	void set_view(bool layer_2_bg, bool layer_3_bg)
	{
		ViewLayer2BG = layer_2_bg;
		ViewLayer3BG = layer_3_bg;
	}

	template <typename Fn>
	int draw(Fn fn, int start_color = 0)
	{
		BITMAP* bmp = create_bitmap_ex(8, 256, 176);
		clear_to_color(bmp, start_color);
		fn(bmp);
		// Also inside the dithered overlays.
		int color = getpixel(bmp, 4, 6);
		destroy_bitmap(bmp);
		return color;
	}

	int draw_screen()
	{
		return draw([&](BITMAP* bmp) { Map.draw(bmp, 0, 0, flags, 0, 0, -1); });
	}

	// The preview of a screen past the edge of the current one: a row, a column, and a corner.
	void check_edges(int color, int start_color = 0)
	{
		assertEqual(draw([&](BITMAP* bmp) { Map.drawrow(bmp, 0, 0, flags, 0, 0, 0); }, start_color), color);
		assertEqual(draw([&](BITMAP* bmp) { Map.drawcolumn(bmp, 0, 0, flags, 0, 0, 0); }, start_color), color);
		assertEqual(draw([&](BITMAP* bmp) { Map.drawblock(bmp, 0, 0, flags, 0, 0, 0); }, start_color), color);
	}

	// Draws each edge where it is on the whole screen, which it must match, and nothing past it.
	void check_edges_match_screen()
	{
		BITMAP* screen_bmp = create_bitmap_ex(8, 256, 176);
		BITMAP* bmp = create_bitmap_ex(8, 256, 176);
		clear_bitmap(screen_bmp);
		Map.draw(screen_bmp, 0, 0, 0, 0, 0, -1);

		auto check = [&](int pos, int w, int h, auto draw_fn)
		{
			int x = (pos % 16) * 16;
			int y = (pos / 16) * 16;
			clear_bitmap(bmp);
			(Map.*draw_fn)(bmp, x, y, 0, pos, 0, 0);
			int mismatches = 0;
			for (int py = 0; py < bmp->h; ++py)
			{
				for (int px = 0; px < bmp->w; ++px)
				{
					bool inside = px >= x && px < x + w && py >= y && py < y + h;
					if (getpixel(bmp, px, py) != (inside ? getpixel(screen_bmp, px, py) : 0))
						++mismatches;
				}
			}
			assertEqual(mismatches, 0);
		};
		for (int pos : {0, 160})
			check(pos, 256, 16, &zmap::drawrow);
		for (int pos : {0, 15})
			check(pos, 16, 176, &zmap::drawcolumn);
		for (int pos : {0, 15, 160, 175})
			check(pos, 16, 16, &zmap::drawblock);

		destroy_bitmap(bmp);
		destroy_bitmap(screen_bmp);
	}
};

void test_edge_preview_background_layer_3()
{
	BackgroundLayersFixture f;
	f.fill(0x10, 0);
	assertEqual(f.draw_screen(), 3);
	f.check_edges(3);
}

void test_edge_preview_hidden_background_layers()
{
	BackgroundLayersFixture f;
	LayerMaskInt[2] = 0;
	assertEqual(f.draw_screen(), 3);
	f.check_edges(3);

	LayerMaskInt[3] = 0;
	assertEqual(f.draw_screen(), 0);
	f.check_edges(0);
}

// Every edge shows the right part of the screen.
void test_edge_preview_positions()
{
	BackgroundLayersFixture f;
	// The combos next to each other differ, and so do the corners.
	for (int i = 0; i < 176; ++i)
		f.screen().data[i] = f.BLANK + 1 + (i % 16 + 3 * (i / 16)) % 7;
	f.check_edges_match_screen();
}

void test_edge_preview_background_layers_under_screen()
{
	BackgroundLayersFixture f;
	f.fill(0x00, 1);
	assertEqual(f.draw_screen(), 1);
	f.check_edges(1);
}

// Nothing that was already in the bitmap shows through when the screen itself is hidden.
void test_edge_preview_hidden_screen()
{
	BackgroundLayersFixture f;
	f.screen().flags7 = 0;
	for (int& mask : LayerMaskInt)
		mask = 0;
	f.check_edges(0, 7);
}

// Background layer 3 is above layer 2.
void test_edge_preview_background_layer_order()
{
	BackgroundLayersFixture f;
	const int top_layer = 3;

	f.screen().flags7 = fLAYER2BG | fLAYER3BG;
	f.set_view(false, false);
	assertEqual(f.draw_screen(), top_layer);
	f.check_edges(top_layer);

	f.screen().flags7 = 0;
	f.set_view(true, true);
	assertEqual(f.draw_screen(), top_layer);
	f.check_edges(top_layer);
}

// The bottom background layer is drawn opaque, even if it is translucent.
void test_edge_preview_translucent_background_layer()
{
	BackgroundLayersFixture f;
	f.screen().layeropacity[2 - 1] = 128;
	f.screen().layeropacity[3 - 1] = 128;
	for (int layer : {2, 3})
	{
		f.screen().flags7 = layer == 2 ? fLAYER2BG : fLAYER3BG;
		LayerMaskInt[2] = layer == 2;
		LayerMaskInt[3] = layer == 3;
		assertEqual(f.draw_screen(), layer);
		f.check_edges(layer);
	}

	// With both, only the bottom one is opaque.
	f.screen().flags7 = fLAYER2BG | fLAYER3BG;
	LayerMaskInt[2] = LayerMaskInt[3] = 1;
	bool blends = false;
	for (int color = 1; color < 8; ++color)
	{
		f.fill(0x10, color);
		int blended = f.draw_screen();
		blends |= blended != 3;
		f.check_edges(blended);
	}
	assertTrue(blends);
}

// The background color option shows where the screen is hidden.
void test_edge_preview_background_color()
{
	BackgroundLayersFixture f;
	f.screen().flags7 = 0;
	LayerMaskInt[2] = LayerMaskInt[3] = 0;
	for (int option : {-1, 5})
	{
		LayerDitherBG = option;
		int color = option == -1 ? 0 : vc(option);

		LayerMaskInt[0] = 0;
		assertEqual(f.draw_screen(), color);
		f.check_edges(color, 7);
	}
}

// Overhead combos are drawn with the rest of layer 0, and again above the other layers. The
// first time is opaque, which shows where they are transparent.
void test_edge_preview_overhead_combos()
{
	BackgroundLayersFixture f;
	f.screen().flags7 = 0;
	LayerMaskInt[2] = LayerMaskInt[3] = 0;
	for (int i = 0; i < 176; ++i)
		f.screen().cset[i] = 2;
	combobuf[f.BLANK].type = cOVERHEAD;
	f.check_edges(f.draw_screen(), 7);
}

// A layer that a screen doesn't have is not made of combo 0.
void test_edge_preview_walkability_missing_layer()
{
	BackgroundLayersFixture f;
	f.fill(0x00, 1);
	f.flags = cWALK;
	combobuf[0].clear();
	combobuf[0].walk = 0xFF;
	assertEqual(f.draw_screen(), 1);
	f.check_edges(1);
}

// If the background layer is hidden or missing, the background color is behind the screen.
void test_edge_preview_missing_background_layer()
{
	BackgroundLayersFixture f;
	int old_dither_size = LayerDitherSz;
	LayerDitherSz = 0;
	for (int layer : {2, 3})
	{
		f.screen().flags7 = layer == 2 ? fLAYER2BG : fLAYER3BG;
		LayerMaskInt[2] = LayerMaskInt[3] = 0;
		LayerDitherBG = -1;
		f.check_edges(0, 7);
		LayerDitherBG = 5;
		f.check_edges(vc(5), 7);
	}

	LayerMaskInt[2] = LayerMaskInt[3] = 1;
	f.screen().layermap[1] = f.screen().layermap[2] = 0;
	f.check_edges(vc(5), 7);

	// With a dither pattern, it is behind the edges too.
	bool has_color = false, has_gap = false;
	for (int size = 1; size <= 5; ++size)
	{
		LayerDitherSz = size;
		int expected = f.draw([&](BITMAP* bmp) { ditherblit(bmp, nullptr, vc(5), dithChecker, size); });
		(expected == vc(5) ? has_color : has_gap) = true;
		f.check_edges(expected, 7);
	}
	assertTrue(has_color && has_gap);
	LayerDitherSz = old_dither_size;
}

// 'Layer 2/3 is Background' (in the View menu) swaps whether the layer is above or below the screen.
void test_edge_preview_view_as_background()
{
	BackgroundLayersFixture f;
	f.fill(0x00, 1);
	for (int flags : {0, (int)fLAYER2BG, (int)fLAYER3BG, fLAYER2BG | fLAYER3BG})
	{
		f.screen().flags7 = flags;
		for (int view = 0; view < 4; ++view)
		{
			f.set_view(view & 1, view & 2);
			bool layer_2_bg = bool(flags & fLAYER2BG) != bool(view & 1);
			bool layer_3_bg = bool(flags & fLAYER3BG) != bool(view & 2);
			int expected = !layer_3_bg ? 3 : !layer_2_bg ? 2 : 1;
			assertEqual(f.draw_screen(), expected);
			f.check_edges(expected);
		}
	}
}

// Doors are drawn from the door combo set, even if the combos of the screen differ.
void test_edge_preview_doors()
{
	BackgroundLayersFixture f;
	Map.setCurrMap(0);
	f.fill(0x00, 1);
	f.screen().door_combo_set = 0;
	auto& set = DoorComboSets[0];
	set = {};
	for (word& combo : set.doorcombo_u[dt_lock])
		combo = f.BLANK + 4;
	for (word& combo : set.doorcombo_d[dt_lock])
		combo = f.BLANK + 5;
	for (word& combo : set.doorcombo_l[dt_lock])
		combo = f.BLANK + 6;
	for (word& combo : set.doorcombo_r[dt_lock])
		combo = f.BLANK + 7;
	for (byte& door : f.screen().door)
		door = dLOCKED;
	f.check_edges_match_screen();
}

// Combo flags only show for the layer that is being edited.
void test_edge_preview_combo_flags()
{
	BackgroundLayersFixture f;
	// The screen's combos are only drawn with their labels if there are no background layers.
	f.screen().flags7 = 0;
	f.fill(0x10, 0);
	f.fill(0x11, 0);
	f.fill(0x00, 1);
	for (int i = 0; i < 176; ++i)
		f.screen().sflag[i] = 3;
	f.flags = cFLAGS;

	CurrentLayer = 2;
	assertEqual(f.draw_screen(), 1);
	f.check_edges(1);

	CurrentLayer = 0;
	int label = f.draw_screen();
	assertTrue(label != 1);
	f.check_edges(label);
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
		{ "edge_preview_background_layer_3", test_edge_preview_background_layer_3 },
		{ "edge_preview_hidden_background_layers", test_edge_preview_hidden_background_layers },
		{ "edge_preview_positions", test_edge_preview_positions },
		{ "edge_preview_background_layers_under_screen", test_edge_preview_background_layers_under_screen },
		{ "edge_preview_hidden_screen", test_edge_preview_hidden_screen },
		{ "edge_preview_background_layer_order", test_edge_preview_background_layer_order },
		{ "edge_preview_translucent_background_layer", test_edge_preview_translucent_background_layer },
		{ "edge_preview_background_color", test_edge_preview_background_color },
		{ "edge_preview_overhead_combos", test_edge_preview_overhead_combos },
		{ "edge_preview_walkability_missing_layer", test_edge_preview_walkability_missing_layer },
		{ "edge_preview_missing_background_layer", test_edge_preview_missing_background_layer },
		{ "edge_preview_view_as_background", test_edge_preview_view_as_background },
		{ "edge_preview_doors", test_edge_preview_doors },
		{ "edge_preview_combo_flags", test_edge_preview_combo_flags },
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
