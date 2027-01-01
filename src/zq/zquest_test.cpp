// Editor tests. Run via `zeditor -test-zc <tests dir>` (see
// zeditor_handle_commands); tests/test_zeditor.py drives that.

#include "zalleg/packfile.h"
#include "core/combo.h"
#include "core/dmap.h"
#include "core/fonts.h"
#include "core/initdata.h"
#include "core/mapscr.h"
#include "core/misctypes.h"
#include "core/msgstr.h"
#include "core/qrs.h"
#include "core/qst.h"
#include "drawing.h"
#include "ffc.h"
#include "items.h"
#include "new_subscr.h"
#include "save_menu.h"
#include "sprite_data.h"
#include "subscr.h"
#include "test_runner/assert.h"
#include "test_runner/test_runner.h"
#include "tiles.h"
#include "zalleg/colors.h"
#include "zq/dialog/compilezscript.h"
#include "zq/script_slot_remap.h"
#include "zq/zq_class.h"
#include "zq/zq_files.h"
#include "zq/zq_misc.h"
#include "zq/zquest.h"

#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

extern std::string zScript;
extern script_data *ffscripts[NUMSCRIPTFFC];
extern script_data *itemscripts[NUMSCRIPTITEM];
extern script_data *guyscripts[NUMSCRIPTGUYS];
extern script_data *lwpnscripts[NUMSCRIPTWEAPONS];
extern script_data *ewpnscripts[NUMSCRIPTWEAPONS];
extern script_data *globalscripts[NUMSCRIPTGLOBAL];
extern script_data *genericscripts[NUMSCRIPTSGENERIC];
extern script_data *playerscripts[NUMSCRIPTHERO];
extern script_data *screenscripts[NUMSCRIPTSCREEN];
extern script_data *dmapscripts[NUMSCRIPTSDMAP];
extern script_data *itemspritescripts[NUMSCRIPTSITEMSPRITE];
extern script_data *comboscripts[NUMSCRIPTSCOMBODATA];
extern script_data *subscreenscripts[NUMSCRIPTSSUBSCREEN];

extern uint8_t ViewLayer2BG, ViewLayer3BG;
extern int32_t LayerDitherBG, LayerDitherSz;
extern int32_t prv_mode;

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
	bounded_vec<word, itemdata> items;
	bounded_vec<word, sprite_data> sprites;
};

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
	s.items = itemsbuf;
	s.sprites = sprite_data_buf;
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
	load(test_dir / "replays/classic_1st/classic_1st.qst");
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
	assertTrue(after.items != before.items);
	assertTrue(after.sprites != before.sprites);

	// Same path init_section opens the template by, relative to the cwd.
	load("modules/classic/default.qst");
	auto expected = snapshot_defaults();
	assertTrue(after.combos == expected.combos);
	assertTrue(after.tiles == expected.tiles);
	assertTrue(after.colors == expected.colors);
	assertTrue(after.items == expected.items);
	assertTrue(after.sprites == expected.sprites);
}

int find_ffc_slot(std::string const& name)
{
	for (int i = 1; i < NUMSCRIPTFFC; i++)
		if (ffscripts[i] && ffscripts[i]->meta.get().script_name == name)
			return i;
	throw std::runtime_error(fmt::format("script {} not assigned to a slot", name));
}

void compile(std::string const& source)
{
	zScript = source;
	// Smart assign, to put new scripts in slots.
	if (!do_compile_and_slots(2, false))
		throw std::runtime_error("failed to compile");
}

// Values set for a script's exported variables follow the variables when the
// script is recompiled with its variables moved around.
void test_inst_var_remap()
{
	load(test_dir / "replays/classic_1st/classic_1st.qst");

	// Another script with the same variable names is left alone.
	std::string other_script = R"zs(
		ffc script remap_other
		{
			@Export("Speed")
			nonstatic int speed;
			void run() { Trace(speed); }
		}
	)zs";
	compile(other_script + R"zs(
		ffc script remap_test
		{
			@Export("Speed")
			nonstatic int speed;
			@Export("Health")
			nonstatic int health;
			@Export("Old Name")
			nonstatic int old_name;
			void run() { Trace(speed + health + old_name); }
		}
	)zs");

	int slot = find_ffc_slot("remap_test");
	int other_slot = find_ffc_slot("remap_other");
	auto& ffc = TheMaps[0].getFFC(0);
	ffc.scrconfig.script = slot;
	ffc.scrconfig.inst_init = {{1, 10}, {2, 20}, {3, 30}};
	auto& other_ffc = TheMaps[0].getFFC(1);
	other_ffc.scrconfig.script = other_slot;
	other_ffc.scrconfig.inst_init = {{1, 10}};
	// An FFC on another screen.
	auto& ffc_on_other_screen = TheMaps[5].getFFC(3);
	ffc_on_other_screen.scrconfig.script = slot;
	ffc_on_other_screen.scrconfig.inst_init = {{2, 25}};

	// Inserts a variable at the top, swaps two, and renames one. Headless, so
	// the renamed variable's values are discarded rather than asking.
	compile(other_script + R"zs(
		ffc script remap_test
		{
			nonstatic int counter;
			@Export("Health")
			nonstatic int health;
			@Export("Speed")
			nonstatic int speed;
			@Export("New Name")
			nonstatic int new_name;
			void run() { counter++; Trace(speed + health + new_name + counter); }
		}
	)zs");

	assertEqual(find_ffc_slot("remap_test"), slot);
	assertEqual(TheMaps[0].getFFC(0).scrconfig.inst_init, (std::map<word, int>{{2, 20}, {3, 10}}));
	assertEqual(TheMaps[0].getFFC(1).scrconfig.inst_init, (std::map<word, int>{{1, 10}}));
	assertEqual(TheMaps[5].getFFC(3).scrconfig.inst_init, (std::map<word, int>{{2, 25}}));
}

int find_slot(script_data** scripts, int count, std::string const& name)
{
	for (int i = 0; i < count; i++)
		if (scripts[i] && scripts[i]->meta.get().script_name == name)
			return i;
	throw std::runtime_error(fmt::format("script {} not assigned to a slot", name));
}

// Values set on every kind of placement that has script configs follow their
// variables, using the right slot type for each.
void test_inst_var_remap_all_placements()
{
	load(test_dir / "replays/playground/playground.qst");

	struct ScriptType { const char* keyword; const char* name; script_data** scripts; int count; };
	// Global and hero scripts are only smart-assigned to the slot of their name.
	ScriptType types[] = {
		{"ffc", "remap_ffc", ffscripts, NUMSCRIPTFFC},
		{"itemdata", "remap_item", itemscripts, NUMSCRIPTITEM},
		{"npc", "remap_npc", guyscripts, NUMSCRIPTGUYS},
		{"lweapon", "remap_lweapon", lwpnscripts, NUMSCRIPTWEAPONS},
		{"eweapon", "remap_eweapon", ewpnscripts, NUMSCRIPTWEAPONS},
		{"global", "onLaunch", globalscripts, NUMSCRIPTGLOBAL},
		{"generic", "remap_generic", genericscripts, NUMSCRIPTSGENERIC},
		{"player", "onWin", playerscripts, NUMSCRIPTHERO},
		{"screendata", "remap_screen", screenscripts, NUMSCRIPTSCREEN},
		{"dmapdata", "remap_dmap", dmapscripts, NUMSCRIPTSDMAP},
		{"itemsprite", "remap_itemsprite", itemspritescripts, NUMSCRIPTSITEMSPRITE},
		{"combodata", "remap_combo", comboscripts, NUMSCRIPTSCOMBODATA},
		{"subscreendata", "remap_subscreen", subscreenscripts, NUMSCRIPTSSUBSCREEN},
	};
	auto source = [&](bool reordered) {
		std::string s;
		for (auto& type : types)
			s += fmt::format(R"zs(
				{} script {}
				{{
					{}
					@Export("A")
					nonstatic int a;
					@Export("B")
					nonstatic int b;
					void run() {{ Trace(a + b); }}
				}}
			)zs", type.keyword, type.name, reordered ? "nonstatic int pad;" : "");
		// A generic script converted from InitD, for Init Data's generic InitD.
		s += reordered
			? "generic script remap_initd { @Export(\"A\") nonstatic int a; void run() { Trace(a); } }"
			: "generic script remap_initd { void run(int a) { Trace(a); } }";
		return s;
	};

	compile(source(false));
	std::map<std::string, int> slots;
	for (auto& type : types)
		slots[type.name] = find_slot(type.scripts, type.count, type.name);
	int initd_slot = find_slot(genericscripts, NUMSCRIPTSGENERIC, "remap_initd");

	assertTrue(!subscreens_active.empty() && !subscreens_active[0].pages.empty()
		&& !subscreens_active[0].pages[0].contents.empty());
	if (QMisc.save_menus[0].options.empty())
		QMisc.save_menus[0].options.emplace_back();

	auto& shooter = combobuf[3];
	shooter.type = cSHOOTER;
	shooter.c_attributes[9] = wEnemyWeapons; // fires an eweapon

	struct Placement { const char* what; const char* script; std::function<script_config&()> config; };
	Placement placements[] = {
		{"screen", "remap_screen", [&]() -> script_config& { return TheMaps[0].scrconfig; }},
		{"ffc", "remap_ffc", [&]() -> script_config& { return TheMaps[0].getFFC(0).scrconfig; }},
		{"combo", "remap_combo", [&]() -> script_config& { return combobuf[1].scrconfig; }},
		{"combo lift weapon", "remap_lweapon", [&]() -> script_config& { return combobuf[2].lift_weap_data.mut().scrconfig; }},
		{"combo misc weapon", "remap_eweapon", [&]() -> script_config& { return shooter.misc_weap_data.mut().scrconfig; }},
		{"dmap active", "remap_dmap", [&]() -> script_config& { return DMaps[0].active_scrconfig; }},
		{"dmap active subscreen", "remap_dmap", [&]() -> script_config& { return DMaps[0].active_sub_scrconfig; }},
		{"dmap passive subscreen", "remap_dmap", [&]() -> script_config& { return DMaps[0].passive_sub_scrconfig; }},
		{"dmap map", "remap_dmap", [&]() -> script_config& { return DMaps[0].onmap_scrconfig; }},
		{"item action", "remap_item", [&]() -> script_config& { return itemsbuf[1].scrconfig; }},
		{"item pickup", "remap_item", [&]() -> script_config& { return itemsbuf[1].collect_scrconfig; }},
		{"item sprite", "remap_itemsprite", [&]() -> script_config& { return itemsbuf[1].sprite_scrconfig; }},
		{"item weapon", "remap_lweapon", [&]() -> script_config& { return itemsbuf[1].weap_data.scrconfig; }},
		{"enemy", "remap_npc", [&]() -> script_config& { return guysbuf[1].scrconfig; }},
		{"enemy weapon", "remap_eweapon", [&]() -> script_config& { return guysbuf[1].weap_data.scrconfig; }},
		{"subscreen", "remap_subscreen", [&]() -> script_config& { return subscreens_active[0].scrconfig; }},
		{"subscreen widget", "remap_generic", [&]() -> script_config& { return subscreens_active[0].pages[0].contents[0]->generic_scrconfig; }},
		{"save menu option", "remap_generic", [&]() -> script_config& { return QMisc.save_menus[0].options[0].gen_scrconfig; }},
	};
	for (auto& p : placements)
	{
		auto& cfg = p.config();
		cfg.script = slots[p.script];
		cfg.inst_init = {{1, 10}, {2, 20}};
	}
	// Init Data's configs are indexed by slot, rather than storing it.
	zinit.global_scrconfig[slots["onLaunch"]].inst_init = {{1, 10}, {2, 20}};
	zinit.hero_scrconfig[slots["onWin"]].inst_init = {{1, 10}, {2, 20}};
	zinit.gen_inst_init[slots["remap_generic"]] = {{1, 10}, {2, 20}};
	zinit.gen_initd[initd_slot][0] = 30000;

	// `pad` moves a and b from ids 1, 2 to 2, 3.
	compile(source(true));
	std::map<word, int> expected = {{2, 10}, {3, 20}};
	for (auto& p : placements)
	{
		if (p.config().inst_init != expected)
			throw std::runtime_error(fmt::format("{}: got {}", p.what, p.config().inst_init));
	}
	assertEqual(zinit.global_scrconfig[slots["onLaunch"]].inst_init, expected);
	assertEqual(zinit.hero_scrconfig[slots["onWin"]].inst_init, expected);
	assertEqual(zinit.gen_inst_init.get(slots["remap_generic"]), expected);
	assertEqual(zinit.gen_inst_init.get(initd_slot), (std::map<word, int>{{1, 30000}}));
}

// A script converted from run() parameters to exported variables gets each
// placement's InitD values copied to the variable of the same name.
void test_initd_to_variables()
{
	load(test_dir / "replays/classic_1st/classic_1st.qst");

	compile(R"zs(
		ffc script initd_test
		{
			void run(int speed, int count) { Trace(speed + count); }
		}
	)zs");
	int slot = find_ffc_slot("initd_test");
	auto& ffc = TheMaps[0].getFFC(0);
	ffc.scrconfig.script = slot;
	ffc.scrconfig.run_args = {30000, 0};

	compile(R"zs(
		ffc script initd_test
		{
			@Export("Count")
			nonstatic int count = 4;
			@Export("Speed")
			nonstatic int speed;
			void run() { Trace(speed + count); }
		}
	)zs");

	// count's InitD of 0 is copied too, so the script behaves as before.
	assertEqual(TheMaps[0].getFFC(0).scrconfig.inst_init, (std::map<word, int>{{1, 0}, {2, 30000}}));
	// InitD is left as is.
	assertEqual(TheMaps[0].getFFC(0).scrconfig.run_args[0], 30000);
}

// A script converted from InitD asks the user to confirm, unless there's no
// exported variable the values could go to.
void test_initd_conversion_needs_user_mapping()
{
	SlotRemap r;
	r.remap.old_params = {{0, "speed", "int", InstVarKind::Int}};
	r.initd_value_counts = {{0, 3}};
	r.remap.new_candidates.emplace();
	assertTrue(!r.needs_user_mapping());

	// A misspelled export can be picked for it.
	r.remap.new_vars[1] = {1, "sped", "int", InstVarKind::Int};
	r.remap.new_candidates->insert(1);
	assertTrue(r.needs_user_mapping());

	// No InitD values set anywhere: nothing to confirm.
	r.initd_value_counts.clear();
	assertTrue(!r.needs_user_mapping());
}

// Weapon scripts set on combos (lifting, and step/shooter weapons) are visited
// with the right slot array.
void test_inst_init_walker_combo_weapons()
{
	load(test_dir / "replays/classic_1st/classic_1st.qst");

	auto& lifter = combobuf[1];
	lifter.lift_weap_data.mut().scrconfig.script = 2;
	auto& shooter = combobuf[2];
	shooter.type = cSHOOTER;
	shooter.c_attributes[9] = wEnemyWeapons; // fires an eweapon
	shooter.misc_weap_data.mut().scrconfig.script = 3;

	bool saw_lift = false, saw_shooter = false;
	int combo_weapon_configs = 0;
	for_each_inst_init([&](script_data** scripts, int slot, std::map<word, int>& inst_init, auto&) {
		if (&inst_init == &lifter.lift_weap_data.get().scrconfig.inst_init)
			saw_lift = scripts == lwpnscripts && slot == 2;
		if (&inst_init == &shooter.misc_weap_data.get().scrconfig.inst_init)
			saw_shooter = scripts == ewpnscripts && slot == 3;
		for (auto& combo : combobuf)
			if (&inst_init == &combo.lift_weap_data.get().scrconfig.inst_init
				|| &inst_init == &combo.misc_weap_data.get().scrconfig.inst_init)
				combo_weapon_configs++;
	});
	assertTrue(saw_lift);
	assertTrue(saw_shooter);
	// Combos left with the default weapon data are skipped.
	assertEqual(combo_weapon_configs, 2);
}

// Files that can't be imported are reported as failures.
void test_import_errors()
{
	load(test_dir / "replays/classic_1st/classic_1st.qst");

	auto path = (fs::temp_directory_path() / "zquest_test_import.dat").string();
	auto write_header = [&](dword section_id, std::optional<word> version) {
		PACKFILE* f = zalleg_pack_fopen_password(path.c_str(), F_WRITE, "");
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
	load(test_dir / "replays/classic_1st/classic_1st.qst");
	assertTrue(Map.reset_templates(false));
}

// An ordinary load isn't a change. (Headless, the bugfix popup is declined.)
void test_load_is_saved()
{
	mark_save_dirty();
	load(test_dir / "replays/classic_1st/classic_1st.qst");
	assertTrue(saved);
	assertTrue(autosaved);
}

// The string fix keeps a dialog's copy of the rules in sync, and never resizes strings that were
// already fixed.
void test_string_fix_dialog_rules()
{
	load(test_dir / "replays/classic_1st/classic_1st.qst");
	assertTrue(msg_count > 1);
	set_qr(qr_OLD_STRING_EDITOR_MARGINS, 1);
	set_qr(qr_STRING_FRAME_OLD_WIDTH_HEIGHT, 1);
	int w = MsgStrings[1].w, h = MsgStrings[1].h;

	byte local_qrs[QR_SZ];
	memcpy(local_qrs, quest_rules, QR_SZ);

	// Headless, the prompts are declined, so nothing changes.
	applyRuleTemplateWithConfirmation(ruletemplateFixCompat, local_qrs);
	assertEqual((int)MsgStrings[1].w, w);
	assertTrue(get_qr(qr_STRING_FRAME_OLD_WIDTH_HEIGHT));
	assertTrue(get_bit(local_qrs, qr_STRING_FRAME_OLD_WIDTH_HEIGHT) != 0);

	applyRuleTemplateWithoutConfirmation(ruletemplateFixCompat, local_qrs);
	assertEqual((int)MsgStrings[1].w, w + 16);
	assertEqual((int)MsgStrings[1].h, h + 16);
	for (int qr : {qr_OLD_STRING_EDITOR_MARGINS, qr_STRING_FRAME_OLD_WIDTH_HEIGHT})
	{
		assertTrue(!get_qr(qr));
		assertTrue(!get_bit(local_qrs, qr));
	}

	// On only in the dialog's copy: cleared, without resizing again.
	set_bit(local_qrs, qr_STRING_FRAME_OLD_WIDTH_HEIGHT, 1);
	applyRuleTemplateWithoutConfirmation(ruletemplateFixCompat, local_qrs);
	assertEqual((int)MsgStrings[1].w, w + 16);
	assertTrue(!get_bit(local_qrs, qr_STRING_FRAME_OLD_WIDTH_HEIGHT));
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
		// The labels need fonts, which -test-zc doesn't otherwise set up.
		if (!get_zc_font(font_lfont_l))
			initFonts();

		load(test_dir / "replays/classic_1st/classic_1st.qst");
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
		set_qr(qr_OLD_LAYER_DRAW_ORDER, 0);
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
	for (bool old_draw_order : {false, true})
	{
		set_qr(qr_OLD_LAYER_DRAW_ORDER, old_draw_order);
		f.check_edges_match_screen();
	}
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
	for (bool old_draw_order : {false, true})
	{
		set_qr(qr_OLD_LAYER_DRAW_ORDER, old_draw_order);
		f.check_edges(0, 7);
	}
}

// The old draw order has background layer 3 above layer 2. The new one has layer 2 above.
void test_edge_preview_background_layer_order()
{
	BackgroundLayersFixture f;
	for (bool old_draw_order : {false, true})
	{
		set_qr(qr_OLD_LAYER_DRAW_ORDER, old_draw_order);
		int top_layer = old_draw_order ? 3 : 2;

		f.screen().flags7 = fLAYER2BG | fLAYER3BG;
		f.set_view(false, false);
		assertEqual(f.draw_screen(), top_layer);
		f.check_edges(top_layer);

		f.screen().flags7 = 0;
		f.set_view(true, true);
		assertEqual(f.draw_screen(), top_layer);
		f.check_edges(top_layer);
	}
}

// The old draw order draws the bottom background layer opaque, even if it is translucent.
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

		set_qr(qr_OLD_LAYER_DRAW_ORDER, 1);
		assertEqual(f.draw_screen(), layer);
		f.check_edges(layer);

		set_qr(qr_OLD_LAYER_DRAW_ORDER, 0);
		int blended = f.draw_screen();
		assertTrue(blended != layer);
		f.check_edges(blended);
	}

	// With both, only the bottom one is opaque.
	f.screen().flags7 = fLAYER2BG | fLAYER3BG;
	LayerMaskInt[2] = LayerMaskInt[3] = 1;
	set_qr(qr_OLD_LAYER_DRAW_ORDER, 1);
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

// The background color option shows where the screen is blank or hidden.
void test_edge_preview_background_color()
{
	BackgroundLayersFixture f;
	f.screen().flags7 = 0;
	LayerMaskInt[2] = LayerMaskInt[3] = 0;
	for (int option : {-1, 5})
	{
		LayerDitherBG = option;
		int color = option == -1 ? 0 : vc(option);

		LayerMaskInt[0] = 1;
		set_qr(qr_OLD_LAYER_DRAW_ORDER, 0);
		assertEqual(f.draw_screen(), color);
		f.check_edges(color, 7);

		LayerMaskInt[0] = 0;
		for (bool old_draw_order : {false, true})
		{
			set_qr(qr_OLD_LAYER_DRAW_ORDER, old_draw_order);
			assertEqual(f.draw_screen(), color);
			f.check_edges(color, 7);
		}
	}
}

// Overhead combos are drawn with the rest of layer 0, and again above the other layers. In the old
// draw order the first time is opaque, which shows where they are transparent.
void test_edge_preview_overhead_combos()
{
	BackgroundLayersFixture f;
	f.screen().flags7 = 0;
	LayerMaskInt[2] = LayerMaskInt[3] = 0;
	for (int i = 0; i < 176; ++i)
		f.screen().cset[i] = 2;
	combobuf[f.BLANK].type = cOVERHEAD;
	for (bool old_draw_order : {false, true})
	{
		set_qr(qr_OLD_LAYER_DRAW_ORDER, old_draw_order);
		f.check_edges(f.draw_screen(), 7);
	}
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

	// Nor is it a bridge over the other layers.
	const int SOLID = 7;
	f.fill(0x00, SOLID);
	combobuf[f.BLANK + SOLID].walk = 0xFF;
	combobuf[0].type = cBRIDGE;
	combobuf[0].walk = 0xF0;
	assertEqual(f.draw_screen(), vc(4));
	f.check_edges(vc(4));

	// Nor a ladder or platform.
	f.fill(0x00, 1);
	combobuf[0].clear();
	for (int flag : {mfSIDEVIEWLADDER, mfSIDEVIEWPLATFORM})
	{
		combobuf[0].flag = flag;
		BITMAP* bmp = create_bitmap_ex(8, 256, 176);
		Map.draw(bmp, 0, 0, cWALK, 0, 0, -1);
		int color = getpixel(bmp, 0, 0);
		destroy_bitmap(bmp);
		assertEqual(color, 1);
	}
}

// If the background layer is hidden or missing, the background color is behind the screen.
void test_edge_preview_missing_background_layer()
{
	BackgroundLayersFixture f;
	int old_dither_size = LayerDitherSz;
	LayerDitherSz = 0;
	set_qr(qr_OLD_LAYER_DRAW_ORDER, 1);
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
	for (bool old_draw_order : {false, true})
	{
		set_qr(qr_OLD_LAYER_DRAW_ORDER, old_draw_order);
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
	// In the old draw order, a screen's combos are only drawn with their labels if there are no
	// background layers.
	f.screen().flags7 = 0;
	f.fill(0x10, 0);
	f.fill(0x11, 0);
	f.fill(0x00, 1);
	for (int i = 0; i < 176; ++i)
		f.screen().sflag[i] = 3;
	f.flags = cFLAGS;
	for (bool old_draw_order : {false, true})
	{
		set_qr(qr_OLD_LAYER_DRAW_ORDER, old_draw_order);

		CurrentLayer = 1;
		assertEqual(f.draw_screen(), 1);
		f.check_edges(1);

		CurrentLayer = 0;
		int label = f.draw_screen();
		assertTrue(label != 1);
		f.check_edges(label);
	}
}

// The walkability of a nearby screen has nothing to do with the combos of the current screen.
void test_edge_preview_walkability()
{
	BackgroundLayersFixture f;
	const int PLAIN = 1, DAMAGE = 5, BRIDGE = 6, SOLID = 7;
	combobuf[f.BLANK + DAMAGE].type = cDAMAGE1;
	combobuf[f.BLANK + DAMAGE].walk = 0xF0;
	combobuf[f.BLANK + BRIDGE].type = cBRIDGE;
	combobuf[f.BLANK + BRIDGE].walk = 0xF0;
	combobuf[f.BLANK + SOLID].walk = 0xFF;
	f.flags = cWALK;

	const int current_screen = 0x20;
	Map.setCurrMap(0);
	f.fill(0x21, BRIDGE);
	for (int combo : {PLAIN, DAMAGE, SOLID})
	{
		f.fill(0x00, combo);
		f.fill(current_screen, combo);
		Map.setCurrScr(0x00);
		int expected = f.draw_screen();
		assertEqual(expected == combo, combo == PLAIN);

		Map.setCurrScr(current_screen);
		for (int current_combo : {PLAIN, DAMAGE, SOLID})
		{
			f.fill(current_screen, current_combo);
			TheMaps[current_screen].layermap[0] = 0;
			f.check_edges(expected);

			// With a bridge above it, on layer 1.
			TheMaps[current_screen].layermap[0] = 1;
			TheMaps[current_screen].layerscreen[0] = 0x21;
			f.check_edges(expected);
		}
	}
}

// Only the topmost combo of a sideview ladder can be stood on, and has a line for that.
void test_walkability_ladder_top()
{
	BackgroundLayersFixture f;
	Map.setCurrMap(0);
	Map.setCurrScr(0x00);
	f.fill(0x00, 1);
	for (int pos : {16, 32, 48})
		f.screen().sflag[pos] = mfSIDEVIEWLADDER;

	BITMAP* bmp = create_bitmap_ex(8, 256, 176);
	Map.draw(bmp, 0, 0, cWALK, 0, 0, -1);
	// The first row of each combo, between the sides of the ladder.
	int top = getpixel(bmp, 7, 16);
	int middle = getpixel(bmp, 7, 32);
	int bottom = getpixel(bmp, 7, 48);
	int side = getpixel(bmp, 0, 32);
	destroy_bitmap(bmp);

	assertEqual(top, side);
	assertEqual(middle, 1);
	assertEqual(bottom, 1);
}

// Bridges make the combos below them walkable, even if the layer of the bridge is hidden.
void test_walkability_bridges()
{
	BackgroundLayersFixture f;
	const int BRIDGE = 6, SOLID = 7;
	f.flags = cWALK;
	f.screen().flags7 = 0;
	f.fill(0x00, SOLID);
	f.fill(0x10, BRIDGE);
	combobuf[f.BLANK + SOLID].walk = 0xFF;
	combobuf[f.BLANK + BRIDGE].type = cBRIDGE;
	combobuf[f.BLANK + BRIDGE].walk = 0xF0;
	for (int layer = 1; layer <= 6; ++layer)
		LayerMaskInt[layer] = 0;

	for (int layer = 1; layer <= 6; ++layer)
	{
		for (int i = 0; i < 6; ++i)
			f.screen().layermap[i] = 0;
		f.set_layer(layer, 0x10);
		for (bool old_bridges : {false, true})
		{
			set_qr(qr_OLD_BRIDGE_COMBOS, old_bridges);
			for (bool above_2 : {false, true})
			{
				set_qr(qr_BRIDGES_ABOVE_2, above_2);
				int expected = layer <= 2 || above_2 ? SOLID : vc(4);
				assertEqual(f.draw_screen(), expected);
				f.check_edges(expected);
			}
		}
	}
}

// When many screens are visible, each shows its own walkability and not the current screen's.
void test_walkability_other_screens()
{
	BackgroundLayersFixture f;
	const int PLAIN = 1, SOLID = 7;
	combobuf[f.BLANK + SOLID].walk = 0xFF;
	f.flags = cWALK;

	const int current_screen = 0x20;
	Map.setCurrMap(0);
	for (int combo : {PLAIN, SOLID})
	{
		f.fill(0x00, combo);
		Map.setCurrScr(0x00);
		int expected = f.draw_screen();
		assertEqual(expected == combo, combo == PLAIN);

		f.fill(current_screen, combo == PLAIN ? SOLID : PLAIN);
		Map.setCurrScr(current_screen);
		assertEqual(f.draw_screen(), expected);

		// Preview mode draws a copy of the screen.
		Map.setCurrScr(0x00);
		Map.set_prvscr(0, 0x00);
		f.fill(0x00, combo == PLAIN ? SOLID : PLAIN);
		prv_mode = 1;
		int preview = f.draw_screen();
		prv_mode = 0;
		assertEqual(preview, expected);
	}
}

// A hookshot combo on layer 1 or 2 can't be crossed if another of layers 0 to 2 is solid.
void test_walkability_hookshot()
{
	BackgroundLayersFixture f;
	const int HOOKSHOT = 6, OTHER = 7;
	f.flags = cWALK;
	f.screen().flags7 = 0;
	for (int layer : {1, 2, 3})
		f.set_layer(layer, 0x10 + layer);
	combobuf[f.BLANK + HOOKSHOT].type = cHOOKSHOTONLY;
	combobuf[f.BLANK + HOOKSHOT].walk = 0xFF;
	// Without this, solid water shows as being crossable by ladder.
	set_qr(qr_NO_SOLID_SWIM, 1);

	auto is_crossable = [&](int hookshot_layer, int other_layer, int other_type)
	{
		combobuf[f.BLANK + OTHER].type = other_type;
		combobuf[f.BLANK + OTHER].walk = 0xFF;
		for (int layer = 0; layer <= 3; ++layer)
		{
			int combo = layer == hookshot_layer ? HOOKSHOT : layer == other_layer ? OTHER : 0;
			f.fill(layer == 0 ? 0x00 : 0x10 + layer, combo);
			// Only show the hookshot combo. Hidden layers still count.
			LayerMaskInt[layer] = layer == hookshot_layer;
		}
		int color = f.draw_screen();
		assertTrue(color == vc(4) || color == vc(7));
		return color == vc(7);
	};

	for (int layer : {1, 2})
	{
		assertTrue(is_crossable(layer, -1, cNONE));
		assertTrue(!is_crossable(layer, 0, cNONE));
		assertTrue(!is_crossable(layer, 3 - layer, cNONE));
		assertTrue(is_crossable(layer, 3, cNONE));

		// These don't block hookshots, even if solid.
		for (int type : {cWATER, cHOOKSHOTONLY})
			for (int other_layer : {0, 3 - layer})
				assertTrue(is_crossable(layer, other_layer, type));
		// On layer 0 these would show as being crossable by ladder too.
		assertTrue(is_crossable(layer, 3 - layer, cLADDERHOOKSHOT));
		assertTrue(!is_crossable(layer, 3 - layer, cLADDERONLY));
	}
}

// FFCs on layer -1 are below the screen. Only 'Draw Over' FFCs are above layer 5.
void test_ffc_layer_below_screen()
{
	BackgroundLayersFixture f;
	f.screen().flags7 = 0;
	f.screen().layermap[1] = f.screen().layermap[2] = 0;
	auto& ffc = f.screen().getFFC(0);
	ffc.data = BackgroundLayersFixture::BLANK + 4;
	ffc.txsz = ffc.tysz = 1;
	ffc.layer = -1;
	assertEqual(f.draw_screen(), 4);

	// The old draw order has no layer -1.
	set_qr(qr_OLD_LAYER_DRAW_ORDER, 1);
	LayerMaskInt[0] = 0;
	assertEqual(f.draw_screen(), 0);
	set_qr(qr_OLD_LAYER_DRAW_ORDER, 0);
	LayerMaskInt[0] = 1;

	f.fill(0x00, 1);
	assertEqual(f.draw_screen(), 1);

	// Get the FFC again, in case drawing reallocated the FFCs.
	f.screen().getFFC(0).flags = ffc_overlay;
	assertEqual(f.draw_screen(), 4);
	f.set_layer(5, 0x10);
	assertEqual(f.draw_screen(), 4);
	f.set_layer(6, 0x11);
	assertEqual(f.draw_screen(), 3);
}

// An FFC on layer 2 or 3 moves below the screen when that layer is a background.
void test_ffc_on_background_layer()
{
	BackgroundLayersFixture f;
	for (int layer : {2, 3})
	{
		auto& ffc = f.screen().getFFC(0);
		ffc.data = BackgroundLayersFixture::BLANK + 4;
		ffc.txsz = ffc.tysz = 1;
		ffc.layer = layer;
		// Only the FFC's own layer, so that nothing else covers it.
		LayerMaskInt[2] = layer == 2;
		LayerMaskInt[3] = layer == 3;

		for (bool old_draw_order : {false, true})
		{
			set_qr(qr_OLD_LAYER_DRAW_ORDER, old_draw_order);
			for (int color : {0, 1})
			{
				f.fill(0x00, color);
				int below = color == 0 ? 4 : 1;

				f.screen().flags7 = 0;
				f.set_view(false, false);
				assertEqual(f.draw_screen(), 4);

				// Only the FFC's own layer matters.
				f.screen().flags7 = layer == 2 ? fLAYER2BG : fLAYER3BG;
				assertEqual(f.draw_screen(), below);
				f.screen().flags7 = layer == 2 ? fLAYER3BG : fLAYER2BG;
				assertEqual(f.draw_screen(), 4);

				f.screen().flags7 = 0;
				f.set_view(layer == 2, layer == 3);
				assertEqual(f.draw_screen(), below);
				f.set_view(layer == 3, layer == 2);
				assertEqual(f.draw_screen(), 4);
			}
		}
	}
}

} // namespace

TestResults test_zquest(bool verbose)
{
	TestResults tr{};
	struct { const char* name; void (*fn)(); } tests[] = {
		{ "defaults_apply", test_defaults_apply },
		{ "inst_var_remap", test_inst_var_remap },
		{ "inst_var_remap_all_placements", test_inst_var_remap_all_placements },
		{ "inst_init_walker_combo_weapons", test_inst_init_walker_combo_weapons },
		{ "initd_to_variables", test_initd_to_variables },
		{ "initd_conversion_needs_user_mapping", test_initd_conversion_needs_user_mapping },
		{ "import_errors", test_import_errors },
		{ "reset_templates", test_reset_templates },
		{ "load_is_saved", test_load_is_saved },
		{ "string_fix_dialog_rules", test_string_fix_dialog_rules },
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
		{ "edge_preview_walkability", test_edge_preview_walkability },
		{ "walkability_ladder_top", test_walkability_ladder_top },
		{ "walkability_bridges", test_walkability_bridges },
		{ "walkability_other_screens", test_walkability_other_screens },
		{ "walkability_hookshot", test_walkability_hookshot },
		{ "ffc_layer_below_screen", test_ffc_layer_below_screen },
		{ "ffc_on_background_layer", test_ffc_on_background_layer },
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
