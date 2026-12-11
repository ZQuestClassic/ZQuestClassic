// Read-only inspection commands for quest files.

#include "zc/commands.h"
#include "base/util.h"
#include "base/zapp.h"
#include "core/dmap.h"
#include "core/mapscr.h"
#include "core/qrs.h"
#include "core/qst.h"
#include "core/trigger_graph.h"
#include "ffc.h"
#include "core/misctypes.h"
#include "zc/zc_sys.h"
#include "zc/zelda.h"
#include "zalleg/zalleg.h"
#include "zinfo.h"
#include <fmt/format.h>
#include <set>
#include <nlohmann/json.hpp>

using json = nlohmann::json;

// Loads just enough to inspect quest data: no scripts compiled, no JIT, no save file.
static void load_quest_for_inspection(const char* quest_path)
{
	set_headless_mode();

	// Console output is muted for -dump-* commands during startup so that stdout holds
	// only the dump; the load still writes to allegro.log if something needs diagnosing.
	byte skip_flags[] = {0, 0, 0, 0};
	int ret = loadquest(quest_path, &QHeader, &QMisc, tunes + ZC_MIDI_COUNT, false, skip_flags, 0, false);
	if (ret)
	{
		fprintf(stderr, "failed to load %s: %s\n", quest_path, qst_error[ret]);
		zapp_exit(ret);
	}

	strcpy(qstpath, quest_path);
}

void do_dump_qrs_command(const char* quest_path)
{
	load_quest_for_inspection(quest_path);

	// Everything identifying goes to stderr so that stdout is a clean, diffable list.
	fprintf(stderr, "%s: %s (zelda_version=0x%x build=%d)\n", quest_path,
		QHeader.getVerStr(), QHeader.zelda_version, QHeader.build);

	for (int q = 0; q < qr_MAX; q++)
	{
		// The enum has reserved gaps with no constant; report them by value so the
		// output stays a complete, stable list to diff against.
		if (const char* name = qr_name(q))
			printf("%s %d\n", name, get_qr(q) ? 1 : 0);
		else
			printf("qr_%d %d\n", q, get_qr(q) ? 1 : 0);
	}

	zapp_exit(0);
}

void do_dump_dmaps_command(const char* quest_path)
{
	load_quest_for_inspection(quest_path);

	// One line per dmap: index, map, level, type and name. Handy for finding which
	// dmap to start a test-mode replay on for a given map.
	for (int i = 0; i < MAXDMAPS; i++)
	{
		const dmap& d = DMaps[i];
		if (d.map == 0 && d.level == 0 && d.name[0] == 0 && d.title.empty())
			continue;
		printf("%d map=%d level=%d type=%d xoff=%d name=\"%s\" title=\"%s\"\n",
			i, d.map, d.level, d.type, d.xoff, d.name, d.title.c_str());
	}

	zapp_exit(0);
}

static json dump_combo_position(const mapscr& scr, int pos)
{
	int cid = scr.data[pos];
	const newcombo& cmb = combobuf[cid];

	json j;
	j["pos"] = pos;
	j["x"] = pos % 16;
	j["y"] = pos / 16;
	j["combo"] = cid;
	j["cset"] = scr.cset[pos];
	j["type"] = cmb.type;
	j["type_name"] = ZI.getComboTypeName(cmb.type);
	j["sflag"] = scr.sflag[pos];
	j["sflag_name"] = ZI.getMapFlagName(scr.sflag[pos]);
	// The combo's own inherent flag, which is easy to miss and behaves like a flag
	// placed on every screen position using that combo.
	j["cflag"] = cmb.flag;
	j["cflag_name"] = ZI.getMapFlagName(cmb.flag);
	j["walk"] = cmb.walk;
	j["usrflags"] = cmb.usrflags;
	return j;
}

static json ffc_flag_names(uint32_t flags)
{
	static const std::pair<uint32_t, const char*> names[] = {
		{ffc_overlay, "overlay"}, {ffc_trans, "trans"}, {ffc_solid, "solid"},
		{ffc_carryover, "carryover"}, {ffc_stationary, "stationary"}, {ffc_changer, "changer"},
		{ffc_preload, "preload"}, {ffc_lensvis, "lensvis"}, {ffc_scriptreset, "scriptreset"},
		{ffc_ethereal, "ethereal"}, {ffc_ignoreholdup, "ignoreholdup"},
		{ffc_ignorechanger, "ignorechanger"}, {ffc_imprecisionchanger, "imprecisionchanger"},
		{ffc_lensinvis, "lensinvis"}, {ffc_platform, "platform"}, {ffc_cmb_solid, "cmb_solid"},
		{ffc_changespeed, "changespeed"}, {ffc_changethis, "changethis"},
		{ffc_changeprev, "changeprev"}, {ffc_changenext, "changenext"},
		{ffc_swapprev, "swapprev"}, {ffc_swapnext, "swapnext"},
	};

	json j = json::array();
	for (auto [flag, name] : names)
	{
		if (flags & flag)
		{
			j.push_back(name);
			flags &= ~flag;
		}
	}
	// Bits with no name, so nothing set goes unreported.
	if (flags)
		j.push_back(fmt::format("0x{:x}", flags));
	return j;
}

// The screen a layer of `scr` shows (1 to 6), or nullptr if it has none. A layer screen that
// isn't valid is no layer at all, as the engine has it (get_scr_layer_valid).
static mapscr* layer_screen(const mapscr& scr, int layer)
{
	// Stored one-based, with 0 meaning "no layer".
	int lmap = scr.layermap[layer - 1];
	if (!lmap || lmap > map_count || scr.layerscreen[layer - 1] >= MAPSCRS)
		return nullptr;

	mapscr* s = &TheMaps[(lmap - 1) * MAPSCRS + scr.layerscreen[layer - 1]];
	return s->is_valid() ? s : nullptr;
}

struct combo_change
{
	int to;
	std::string how;
};

// The combos `cid` can turn into during play, and what does it: its combo type's own
// behaviour (a pot that is cut, a chest that is opened), its animation cycling, being lifted,
// and its triggers' combo changes. Not the screen's secrets, which are per position.
static std::vector<combo_change> combo_changes(int cid)
{
	std::vector<combo_change> changes;
	if (cid <= 0 || cid >= int(combobuf.size()))
		return changes;

	auto add = [&](int to, std::string how) {
		if (to > 0 && to < int(combobuf.size()) && to != cid)
			changes.push_back({to, std::move(how)});
	};

	const newcombo& cmb = combobuf[cid];
	std::string type_name = ZI.getComboTypeName(cmb.type);
	// A combo that is only triggered by its triggers doesn't do its type's own thing, unless a
	// trigger runs it with "->ComboType Effects".
	if (cmb.only_gentrig)
		type_name += " (only through a trigger's ->ComboType Effects)";

	int type_change = 0;
	if (isNextType(cmb.type))
		type_change = 1;
	switch (cmb.type)
	{
		case cSTEP: case cSTEPSAME: case cSTEPALL: case cSTEPCOPY:
		case cPOUND:
		case cBSGRAVE:
		case cSPINTILE1:
		// The "2" types are copycats: they open along with the screen's chest or lock block.
		case cCHEST: case cCHEST2: case cLOCKEDCHEST: case cLOCKEDCHEST2:
		case cBOSSCHEST: case cBOSSCHEST2:
		case cLOCKBLOCK: case cLOCKBLOCK2: case cBOSSLOCKBLOCK: case cBOSSLOCKBLOCK2:
			type_change = 1;
			break;
		case cSTEPSFX:
			if (!(cmb.usrflags & cflag3)) // "Don't Advance"
				type_change = 1;
			break;
		case cLIGHTTARGET:
			// The unlit version becomes the next combo when lit; the lit ("Solved") version
			// becomes the previous one when the light leaves it.
			type_change = (cmb.usrflags & cflag1) ? -1 : 1;
			break;
		case cCSWITCH: case cCSWITCHBLOCK:
			type_change = cmb.c_attributes[0].getTrunc();
			break;
	}
	if (type_change)
		add(cid + type_change, type_name);

	if (cmb.nextcombo)
		add(cmb.nextcombo, "Animation cycles into");

	if ((cmb.liftflags & LF_LIFTABLE) && cmb.liftundercmb)
		add(cmb.liftundercmb, "Lifting leaves");

	for (const auto& trig : cmb.triggers)
	{
		if (!trig.trigchange)
			continue;

		int to = trig.trigger_flags.get(TRIGFLAG_CMB_CHANGE_ABSOLUTE) ? trig.trigchange : cid + trig.trigchange;
		add(to, trig.trigger_flags.get(TRIGFLAG_CMB_CHANGE_ABSOLUTE) ?
			fmt::format("Trigger changes combo to {}", trig.trigchange) :
			fmt::format("Trigger changes combo by {}", trig.trigchange));
	}

	return changes;
}

// Every combo the screen starts with: on each layer, on its FFCs, as one of its secret combos
// or as its undercombo.
static std::set<int> placed_combos(mapscr& scr)
{
	std::set<int> cids;
	for (int layer = 0; layer <= 6; layer++)
	{
		const mapscr* s = layer ? layer_screen(scr, layer) : &scr;
		if (!s)
			continue;

		for (int pos = 0; pos < 176; pos++)
			cids.insert(s->data[pos]);
		for (int i = 0; i < 128; i++)
			cids.insert(s->secretcombo[i]);
	}
	for (word i = 0; i < scr.numFFC(); i++)
		cids.insert(scr.getFFC(i).data);
	cids.insert(scr.undercombo);
	cids.erase(0);
	return cids;
}

// The combos the screen's combos can turn into (see combo_changes) that it doesn't start with,
// following each change to the next. A pot that becomes a floor switch when cut, and the switch
// that triggers the secrets, are only found this way.
//
// `truncated`, if given, is set to whether there were more than the limit, and some were left out.
static std::map<int, std::vector<std::pair<int, std::string>>> reachable_combos(const std::set<int>& placed, bool* truncated = nullptr)
{
	// Long animation cycles and runs of "next" combos could pull in much of the combo list.
	constexpr size_t max_combos = 256;

	if (truncated)
		*truncated = false;
	std::map<int, std::vector<std::pair<int, std::string>>> reached;
	std::vector<int> pending(placed.begin(), placed.end());
	while (!pending.empty())
	{
		int cid = pending.back();
		pending.pop_back();
		for (const auto& change : combo_changes(cid))
		{
			if (placed.contains(change.to))
				continue;

			bool is_new = !reached.contains(change.to);
			if (is_new && reached.size() >= max_combos)
			{
				if (truncated)
					*truncated = true;
				continue;
			}

			reached[change.to].push_back({cid, change.how});
			if (is_new)
				pending.push_back(change.to);
		}
	}
	return reached;
}

void do_dump_screen_command(const char* quest_path, int map, int screen)
{
	load_quest_for_inspection(quest_path);

	if (unsigned(map) >= map_count || unsigned(screen) >= MAPSCRS)
	{
		fprintf(stderr, "-dump-screen: quest has %d maps and %d screens per map; got map %d, screen %d\n",
			map_count, MAPSCRS, map, screen);
		zapp_exit(1);
	}

	mapscr& scr = TheMaps[map * MAPSCRS + screen];

	json j;
	j["quest"] = quest_path;
	j["version"] = QHeader.getVerStr();
	j["map"] = map;
	j["screen"] = screen;
	j["valid"] = scr.is_valid();

	// Screen flags are raw bytes; the fSOMETHING names are plain #defines with no
	// table to decode against, so emit the numbers and let the caller consult mapscr.h.
	j["flags"] = {scr.flags, scr.flags2, scr.flags3, scr.flags4, scr.flags5, scr.flags6,
		scr.flags7, scr.flags8, scr.flags9, scr.flags10, scr.flags11};

	j["undercombo"] = scr.undercombo;
	j["undercset"] = scr.undercset;
	j["guy"] = scr.guy;
	j["room"] = scr.room;
	j["item"] = scr.item;
	j["hasitem"] = scr.hasitem;
	j["enemies"] = json::array();
	for (int i = 0; i < 10; i++)
		if (scr.enemy[i])
			j["enemies"].push_back(scr.enemy[i]);

	j["layers"] = json::array();
	for (int i = 0; i < 6; i++)
	{
		// Stored one-based, with 0 meaning "no layer".
		if (!scr.layermap[i])
			continue;

		j["layers"].push_back({{"layer", i + 1}, {"map", scr.layermap[i] - 1}, {"screen", scr.layerscreen[i]}});
	}

	// Warps. Types are the wtSOMETHING enum in mapscr.h. A warp's "return" picks which
	// of the *destination* screen's return squares the hero arrives on; a return square
	// left at 0,0 puts the hero in the top-left corner.
	j["tile_warps"] = json::array();
	j["side_warps"] = json::array();
	for (int i = 0; i < 4; i++)
	{
		j["tile_warps"].push_back({
			{"index", i},
			{"type", scr.tilewarptype[i]},
			{"dmap", scr.tilewarpdmap[i]},
			{"screen", scr.tilewarpscr[i]},
			{"return", (scr.warpreturnc >> (i * 2)) & 3},
		});
		j["side_warps"].push_back({
			{"index", i},
			{"type", scr.sidewarptype[i]},
			{"dmap", scr.sidewarpdmap[i]},
			{"screen", scr.sidewarpscr[i]},
			{"return", (scr.warpreturnc >> (8 + i * 2)) & 3},
		});
	}
	j["side_warp_index"] = scr.sidewarpindex;
	j["warp_returns"] = json::array();
	for (int i = 0; i < 4; i++)
		j["warp_returns"].push_back({{"x", scr.warpreturnx[i]}, {"y", scr.warpreturny[i]}});
	j["warp_arrival"] = {{"x", scr.warparrivalx}, {"y", scr.warparrivaly}};
	j["timed_warp_tics"] = scr.timedwarptics;
	j["string"] = scr.str;

	// Only positions with something on them, so a screen is readable at a glance.
	j["combos"] = json::array();
	for (int pos = 0; pos < 176; pos++)
	{
		if (!scr.data[pos] && !scr.sflag[pos])
			continue;

		j["combos"].push_back(dump_combo_position(scr, pos));
	}

	j["secrets"] = json::array();
	for (int i = 0; i < 128; i++)
	{
		if (!scr.secretcombo[i])
			continue;

		const newcombo& cmb = combobuf[scr.secretcombo[i]];
		j["secrets"].push_back({
			{"index", i},
			{"combo", scr.secretcombo[i]},
			{"cset", scr.secretcset[i]},
			{"type", cmb.type},
			{"type_name", ZI.getComboTypeName(cmb.type)},
			// The flag the position ends up with once the secret triggers, and the
			// revealed combo's own inherent flag.
			{"flag", scr.secretflag[i]},
			{"flag_name", ZI.getMapFlagName(scr.secretflag[i])},
			{"cflag", cmb.flag},
			{"cflag_name", ZI.getMapFlagName(cmb.flag)},
		});
	}

	j["ffcs"] = json::array();
	for (word i = 0; i < scr.numFFC(); i++)
	{
		ffcdata& ffc = scr.getFFC(i);
		// A changer can be placed with no combo, so keep any ffc with flags set.
		if (!ffc.data && !ffc.flags)
			continue;

		const newcombo& cmb = combobuf[ffc.data];
		j["ffcs"].push_back({
			{"index", i},
			{"combo", ffc.data},
			{"cset", ffc.cset},
			{"type", cmb.type},
			{"type_name", ZI.getComboTypeName(cmb.type)},
			{"flags", ffc_flag_names(ffc.flags)},
			{"x", ffc.x.getInt()},
			{"y", ffc.y.getInt()},
			{"vx", ffc.vx.getFloat()},
			{"vy", ffc.vy.getFloat()},
			{"ax", ffc.ax.getFloat()},
			{"ay", ffc.ay.getFloat()},
			// The editor's "Combo W./H." - the area, in pixels, where the combo type
			// takes effect (damage, solidity, ...). Separate from the drawn tile size.
			{"effect_width", scr.ffEffectWidth(i)},
			{"effect_height", scr.ffEffectHeight(i)},
			{"tile_width", scr.ffTileWidth(i)},
			{"tile_height", scr.ffTileHeight(i)},
			{"delay", ffc.delay},
			{"link", ffc.link},
			{"layer", ffc.layer},
			{"script", ffc.scrconfig.script},
			{"initd", ffc.scrconfig.run_args},
		});
	}

	// Combos the screen doesn't start with but can turn into, with what turns each one into
	// it. The combos a screen *becomes* are as much a part of it as the ones placed.
	std::set<int> cids = placed_combos(scr);
	bool reachable_truncated;
	auto reached = reachable_combos(cids, &reachable_truncated);
	// Whether some were left out, for there being too many to list.
	j["reachable_combos_truncated"] = reachable_truncated;
	j["reachable_combos"] = json::array();
	for (const auto& [cid, froms] : reached)
	{
		const newcombo& cmb = combobuf[cid];
		json from = json::array();
		for (const auto& [from_cid, how] : froms)
			from.push_back({{"combo", from_cid}, {"how", how}});
		j["reachable_combos"].push_back({
			{"combo", cid},
			{"type", cmb.type},
			{"type_name", ZI.getComboTypeName(cmb.type)},
			{"cflag", cmb.flag},
			{"cflag_name", ZI.getMapFlagName(cmb.flag)},
			{"walk", cmb.walk},
			{"from", from},
		});
		cids.insert(cid);
	}

	// Triggers of every combo the screen uses or can turn into, keyed by combo id. Triggers
	// can act on their own every frame (trigger groups, timers, ...), so they explain a lot
	// of "this screen does something odd" reports.

	j["combo_triggers"] = json::object();
	for (int cid : cids)
	{
		const newcombo& cmb = combobuf[cid];
		if (!cid || cmb.triggers.empty())
			continue;

		json triggers = json::array();
		for (const auto& trig : cmb.triggers)
			triggers.push_back(util::split(trig.summarize(cmb, cid), "\n"));
		j["combo_triggers"][std::to_string(cid)] = triggers;
	}

	// The same triggers as a graph of the combos, their combo changes and what links them
	// (copycats, trigger groups, states, secrets), with every layer and FFC: what the
	// editor's Combo Triggers diagram draws. In a scrolling region, the combos on the other
	// screens that share its copycats and trigger groups are noted too.
	auto region = trigger_graph_region(map, screen);
	if (region.size() > 1)
	{
		j["region"] = json::array();
		for (auto const& s : region)
			j["region"].push_back(s.screen);
	}
	j["trigger_graph"] = trigger_graph_json(build_trigger_graph(region, screen));

	printf("%s\n", j.dump(2).c_str());
	zapp_exit(0);
}

void do_dump_region_command(const char* quest_path, int map, int screen)
{
	load_quest_for_inspection(quest_path);

	if (unsigned(map) >= map_count || unsigned(screen) >= MAPSCRS)
	{
		fprintf(stderr, "-dump-region: quest has %d maps and %d screens per map; got map %d, screen %d\n",
			map_count, MAPSCRS, map, screen);
		zapp_exit(1);
	}

	auto region = trigger_graph_region(map, screen);
	json j;
	j["quest"] = quest_path;
	j["version"] = QHeader.getVerStr();
	j["map"] = map;
	j["screens"] = json::array();
	for (auto const& s : region)
		j["screens"].push_back(s.screen);
	j["trigger_graph"] = trigger_graph_json(build_trigger_graph(region));

	printf("%s\n", j.dump(2).c_str());
	zapp_exit(0);
}
