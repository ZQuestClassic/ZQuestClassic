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
#include "items.h"
#include "core/misctypes.h"
#include "zc/zc_sys.h"
#include "zc/zasm_utils.h"
#include "pal.h"
#include "tiles.h"
#include "zalleg/pal_tables.h"
#include "core/msgstr.h"
#include "components/scc/scc.h"
#include "components/zasm/defines.h"
#include "zc/zelda.h"
#include "zalleg/zalleg.h"
#include "zinfo.h"
#include "zc/maps.h"
#include <fmt/format.h>
#include <array>
#include <set>
#include <nlohmann/json.hpp>

using json = nlohmann::json;

extern char* guy_string[];
extern const char* screenstate_string[32];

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

	mapscr* s = &TheMaps[map_screen_index(lmap - 1, scr.layerscreen[layer - 1])];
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

// Whether a script can trigger screen secrets: whether the code its entry function reaches
// through calls has an instruction that does. It doesn't know whether that code runs.
static bool script_can_trigger_secrets(const script_data* sd)
{
	if (!sd || !sd->valid())
		return false;

	struct analysis
	{
		StructuredZasm structured;
		std::map<pc_t, std::vector<pc_t>> callees;
	};
	const zasm_script* zs = sd->zasm_script.get();
	static std::map<const zasm_script*, analysis> cache;
	auto it = cache.find(zs);
	if (it == cache.end())
	{
		analysis a{zasm_construct_structured(zs), {}};
		for (const auto& fn : a.structured.functions)
			for (pc_t caller : fn.called_by_functions)
				a.callees[caller].push_back(fn.id);
		it = cache.emplace(zs, std::move(a)).first;
	}
	const StructuredZasm& structured = it->second.structured;
	const auto& callees = it->second.callees;

	auto entry = structured.start_pc_to_function.find(sd->pc);
	if (entry == structured.start_pc_to_function.end())
		return false;

	std::set<pc_t> seen = {entry->second};
	std::vector<pc_t> pending = {entry->second};
	while (!pending.empty())
	{
		const ZasmFunction& fn = structured.functions[pending.back()];
		pending.pop_back();
		for (pc_t pc = fn.start_pc; pc <= fn.final_pc && pc < zs->size; pc++)
		{
			int command = zs->zasm[pc].command;
			if (command == SECRETS || command == REGION_TRIGGER_SECRETS)
				return true;
		}
		if (auto c = callees.find(fn.id); c != callees.end())
			for (pc_t callee : c->second)
				if (seen.insert(callee).second)
					pending.push_back(callee);
	}
	return false;
}

// A script from one of the script arrays by id, or nullptr if the id is out of range (it comes
// from quest data).
template <size_t N>
static script_data* script_at(script_data* const (&scripts)[N], int id)
{
	return id >= 0 && size_t(id) < N ? scripts[id] : nullptr;
}

// A script's name from its slot list, which is indexed one less than the script array for some
// script types; `slot` is its index there.
static std::string script_name(const std::map<int32_t, script_slot_data>& slots, int slot, const script_data* sd)
{
	if (auto it = slots.find(slot); it != slots.end() && !it->second.scriptname.empty())
		return it->second.scriptname;
	if (sd && !sd->meta.get().script_name.empty())
		return sd->meta.get().script_name;
	return "";
}

// The name of script `id` (counting from 1, 0 being none) of a script type whose slot list is
// indexed one less than its script array, as for every type but global scripts.
template <size_t N>
static std::string script_name(const std::map<int32_t, script_slot_data>& slots, script_data* const (&scripts)[N], int id)
{
	return id ? script_name(slots, id - 1, script_at(scripts, id)) : "";
}

// Whether a string, or one it continues into, has the SCC that triggers secrets.
static bool string_triggers_secrets(int str)
{
	std::set<int> seen;
	while (str > 0 && str < msg_count && seen.insert(str).second)
	{
		const MsgStr& msg = MsgStrings[str];
		msg.parse();
		for (const auto& cmd : msg.parsed_msg_str.commands)
			if (cmd.code == MSGC_TRIGSECRETS)
				return true;
		str = msg.nextstring;
	}
	return false;
}

// Where `cid` is placed on the screen: {layer, pos} for each position, FFCs as {ffc}, and, for a
// combo that is only there once something changes, {layer, secret_combo} or {undercombo}.
static json combo_placements(mapscr& scr, int cid)
{
	json placements = json::array();
	for (int layer = 0; layer <= 6; layer++)
	{
		const mapscr* s = layer ? layer_screen(scr, layer) : &scr;
		if (!s)
			continue;

		for (int pos = 0; pos < 176; pos++)
			if (s->data[pos] == cid)
				placements.push_back({{"layer", layer}, {"pos", pos}, {"x", pos % 16}, {"y", pos / 16}});
		for (int i = 0; i < 128; i++)
			if (s->secretcombo[i] == cid)
				placements.push_back({{"layer", layer}, {"secret_combo", i}});
	}
	for (word i = 0; i < scr.numFFC(); i++)
		if (scr.getFFC(i).data == cid)
			placements.push_back({{"ffc", i}});
	if (scr.undercombo == cid)
		placements.push_back({{"undercombo", true}});
	return placements;
}

// Whether a flag makes pushing the block on its position trigger the screen's secrets (in the
// direction the flag allows).
static bool is_push_trigger_flag(int flag)
{
	switch (flag)
	{
		case mfPUSHUD: case mfPUSHLR: case mfPUSH4:
		case mfPUSHU: case mfPUSHD: case mfPUSHL: case mfPUSHR:
			return true;
	}
	return false;
}

struct secret_step
{
	int flag;
	int to;
};

// What a position becomes when the screen's secrets trigger, step by step, as
// trigger_secrets_for_screen_internal does it: first the trigger flags (weapon flags and the
// like) change it, unless `high16only`, and then flags 16 to 31 ("Secret Tile 00" to "15") do,
// which also see the flag and combo the first pass left behind. `cid` and `sflag` are the
// combo and placed flag (0 for an FFC); `s` is the screen whose secret combos the position uses.
static std::vector<secret_step> secret_steps(const mapscr& s, int cid, int sflag, bool high16only)
{
	std::vector<secret_step> steps;
	auto valid = [](int c) { return c >= 0 && c < int(combobuf.size()); };
	if (!valid(cid))
		return steps;

	if (!high16only)
	{
		int msflag = 0;
		int inherent = combobuf[cid].flag;
		if (sflag >= mfSECRETS01 && sflag <= mfSECRETS16)
			msflag = sSECRET01 + sflag - mfSECRETS01;
		else if (inherent >= mfSECRETS01 && inherent <= mfSECRETS16)
			msflag = sSECRET01 + inherent - mfSECRETS01;

		int newflag = -1;
		for (int iter = 0; iter < 2; iter++)
		{
			int flag = iter == 0 ? int(combobuf[cid].flag) : sflag;
			int ft = combo_trigger_flag_to_secret_combo_index(flag);
			if (ft == -1)
				continue;

			if (msflag)
				ft = msflag;
			cid = ft == sSECNEXT ? cid + 1 : s.secretcombo[ft];
			if (!valid(cid))
				return steps;
			steps.push_back({flag, cid});
			newflag = s.secretflag[ft];
		}
		if (newflag > -1)
			sflag = newflag;
	}

	for (int iter = 0; iter < 2; iter++)
	{
		int flag = iter == 0 ? int(combobuf[cid].flag) : sflag;
		if (flag >= mfSECRETS01 && flag <= mfSECRETS16)
		{
			cid = s.secretcombo[flag - mfSECRETS01 + sSECRET01];
			if (!valid(cid))
				return steps;
			steps.push_back({flag, cid});
		}
	}
	return steps;
}

// What can trigger the screen's secrets, and what each position changes into when they do.
//
// Secrets are the usual answer to "how does this door open", and the hardest thing to see in the
// rest of the dump: the switch that triggers them may be under a pot, a different screen may carry
// its secrets over to this one, and the door it opens may be on a layer, which uses its own
// layer screen's secret combos.
//
// These are the sources the engine has that a dump can see. It can't tell what a script does,
// only whether its code can trigger secrets at all.
struct secrets_dump
{
	json triggered_by;
	json changes;
};
static secrets_dump dump_secrets(mapscr& scr, int map, int screen)
{
	const std::set<int> placed = placed_combos(scr);
	const auto reached = reachable_combos(placed);

	json triggered_by = json::array();
	bool has_stairs = (scr.stairx || scr.stairy) && scr.secretcombo[sSTAIRS];
	// Pushed blocks only trigger flags on layers they can be pushed on.
	int max_block_layer = get_qr(qr_PUSHBLOCK_LAYER_1_2) ? 2 : 0;

	// Where a reached combo can be: where the placed combos it comes from are.
	auto origin_placements = [&](int cid) {
		json placements = json::array();
		std::set<int> seen = {cid};
		std::vector<int> pending = {cid};
		while (!pending.empty())
		{
			int c = pending.back();
			pending.pop_back();
			if (placed.contains(c))
			{
				for (auto& p : combo_placements(scr, c))
					placements.push_back(p);
				continue;
			}
			if (auto it = reached.find(c); it != reached.end())
				for (const auto& [from, how] : it->second)
					if (seen.insert(from).second)
						pending.push_back(from);
		}
		return placements;
	};

	std::set<int> strings_shown_by_combos;
	auto add_combo_sources = [&](int cid, json from) {
		const newcombo& cmb = combobuf[cid];
		json placements = from.is_null() ? combo_placements(scr, cid) : origin_placements(cid);
		auto describe = [&](json j, const json& where) {
			j["combo"] = cid;
			j["type_name"] = ZI.getComboTypeName(cmb.type);
			if (from.is_null())
				j["placements"] = where;
			else
			{
				j["reached_from"] = from;
				j["origin_placements"] = where;
			}
			triggered_by.push_back(j);
		};

		switch (cmb.type)
		{
			case cTRIGNOFLAG: case cTRIGFLAG: case cSTRIGNOFLAG: case cSTRIGFLAG:
			{
				// The hero only steps on combos on layer 0 and FFCs.
				json where = json::array();
				for (const auto& p : placements)
					if (p.contains("ffc") || p.contains("undercombo") || p.value("layer", -1) == 0)
						where.push_back(p);
				if (where.empty())
					break;

				const char* cause = cmb.only_gentrig ?
					"Only through one of its triggers' ->ComboType Effects; stepping on it does nothing" :
					"Stepping on it";
				describe({{"kind", "combo_type"}, {"cause", cause}}, where);
				break;
			}
			case cLIGHTTARGET:
				describe({{"kind", "combo_type"}, {"cause", "Lighting every light target on the screen"}}, placements);
				break;
			case cSIGNPOST:
				if (int str = cmb.c_attributes[0].getTrunc(); str > 0)
					strings_shown_by_combos.insert(str);
				break;
		}

		for (const auto& trig : cmb.triggers)
		{
			if (trig.trig_msgstr > 0)
				strings_shown_by_combos.insert(trig.trig_msgstr);
			if (trig.fail_msgstr > 0)
				strings_shown_by_combos.insert(trig.fail_msgstr);
			if (!trig.trigger_flags.get(TRIGFLAG_SECRETS))
				continue;

			auto parts = trig.summarize_parts(cmb, cid);
			json causes = json::array();
			for (auto line : util::split(parts.causes, "\n"))
			{
				util::trimstr(line);
				if (!line.empty())
					causes.push_back(line);
			}
			describe({{"kind", "combo_trigger"}, {"causes", causes}}, placements);
		}

		int script = cmb.scrconfig.script;
		if (script && script_can_trigger_secrets(script_at(comboscripts, script)))
		{
			describe({{"kind", "combo_script"}, {"script", script},
				{"script_name", script_name(comboscriptmap, comboscripts, script)}}, placements);
		}
	};
	for (int cid : placed)
		add_combo_sources(cid, nullptr);
	for (const auto& [cid, froms] : reached)
	{
		json from = json::array();
		for (const auto& [from_cid, how] : froms)
			from.push_back({{"combo", from_cid}, {"how", how}});
		add_combo_sources(cid, from);
	}

	// Flags that trigger the secrets when the hero does something to their position: hits it
	// with a weapon, plays the whistle on it, pushes blocks onto all of them, pushes the block
	// on it, ...
	std::map<int, json> flag_positions;
	for (int layer = 0; layer <= 6; layer++)
	{
		const mapscr* s = layer ? layer_screen(scr, layer) : &scr;
		if (!s)
			continue;

		for (int pos = 0; pos < 176; pos++)
		{
			int placed_flag = s->sflag[pos], inherent_flag = combobuf[s->data[pos]].flag;
			for (int i = 0; i < 2; i++)
			{
				int flag = i == 0 ? placed_flag : inherent_flag;
				// The same flag both placed and inherent is still one position.
				if (i == 1 && flag == placed_flag)
					continue;

				bool block_flag = flag == mfBLOCKTRIGGER || is_push_trigger_flag(flag);
				if (block_flag && layer > max_block_layer)
					continue;

				bool is_trigger = block_flag || flag == mfWHISTLE ||
					(combo_trigger_flag_to_secret_combo_index(flag) != -1 && flag != mfSECRETSNEXT);
				if (!is_trigger)
					continue;

				json p = {{"layer", layer}, {"pos", pos}, {"x", pos % 16}, {"y", pos / 16}};
				// Trigger->Self: the other flag on the position makes triggering this one change
				// only this position (and with "16-31", flags 16 to 31 too), with no carryover.
				int other = flag == placed_flag ? inherent_flag : placed_flag;
				if (!block_flag && other == mfSINGLE)
					p["changes"] = "Only this position";
				else if (!block_flag && other == mfSINGLE16)
					p["changes"] = "Only this position, and flags 16 to 31";
				flag_positions[flag].push_back(p);
			}
		}
	}
	for (auto& [flag, positions] : flag_positions)
	{
		json j = {{"kind", "flag"}, {"flag", flag}, {"flag_name", ZI.getMapFlagName(flag)}};
		json notes = json::array();
		if (flag == mfBLOCKTRIGGER || is_push_trigger_flag(flag))
		{
			j["cause"] = flag == mfBLOCKTRIGGER ? "Pushing blocks onto every one of them" :
				"Pushing the block there, in a direction the flag allows";
			if (has_stairs)
				notes.push_back("Reveals the screen's hidden stairs instead of triggering its secrets");
			else
				notes.push_back("Only flags 16 to 31 change");
			if (scr.flags & fSHUTTERS)
				notes.push_back("Also opens the shutters, in a dungeon (Block->Shutters)");
		}
		else
		{
			j["cause"] = flag == mfWHISTLE ? "Playing the whistle on one" : "Hitting one with that weapon";
			if (scr.flags6 & fTRIGGERF1631)
				notes.push_back("Flags 16 to 31 only change once no trigger flags are left (Hit All Triggers->16-31)");
			if (scr.flags6 & fTRIGGERFPERM)
				notes.push_back("Only permanent once no trigger flags are left (Hit All Triggers->Perm Secret)");
		}
		if (!notes.empty())
			j["notes"] = notes;
		j["positions"] = positions;
		triggered_by.push_back(j);
	}

	if (scr.flags2 & fCLEARSECRET)
	{
		json j = {{"kind", "screen_flag"}, {"cause", "Killing every enemy on the screen"}};
		if (get_qr(qr_ENEMIES_SECRET_ONLY_16_31))
			j["notes"] = {"Only flags 16 to 31 change"};
		triggered_by.push_back(j);
	}
	if (scr.flags8 & fITEMSECRET)
		triggered_by.push_back({{"kind", "screen_flag"}, {"cause", "Picking up the screen's item"}});

	for (int i = 0; i < 10; i++)
	{
		int id = scr.enemy[i];
		if (id <= 0 || id >= MAXGUYS)
			continue;

		const guydata& guy = guysbuf[id];
		if (std::find(std::begin(guy.defense), std::end(guy.defense), edTRIGGERSECRETS) != std::end(guy.defense))
		{
			triggered_by.push_back({{"kind", "enemy"}, {"cause", "Hitting it with a weapon it has the Trigger Secrets defense for"},
				{"enemy", id}, {"enemy_name", guy_string[id]}});
		}

		int script = guy.scrconfig.script;
		if (script && script_can_trigger_secrets(script_at(guyscripts, script)))
		{
			triggered_by.push_back({{"kind", "npc_script"}, {"enemy", id}, {"enemy_name", guy_string[id]},
				{"script", script}, {"script_name", script_name(npcmap, guyscripts, script)}});
		}
	}

	if (string_triggers_secrets(scr.str))
		triggered_by.push_back({{"kind", "string"}, {"cause", "Showing the screen's string"}, {"string", scr.str}});
	for (int str : strings_shown_by_combos)
	{
		if (str != scr.str && string_triggers_secrets(str))
			triggered_by.push_back({{"kind", "string"}, {"cause", "Showing a string a combo on the screen shows (a signpost, or a trigger's string)"}, {"string", str}});
	}

	for (word i = 0; i < scr.numFFC(); i++)
	{
		const ffcdata& ffc = scr.getFFC(i);
		int id = ffc.scrconfig.script;
		if (id && script_can_trigger_secrets(script_at(ffscripts, id)))
		{
			triggered_by.push_back({{"kind", "ffc_script"}, {"ffc", i}, {"script", id},
				{"script_name", script_name(ffcmap, ffscripts, id)}});
		}
	}
	if (int id = scr.scrconfig.script; id && script_can_trigger_secrets(script_at(screenscripts, id)))
	{
		triggered_by.push_back({{"kind", "screen_script"}, {"script", id},
			{"script_name", script_name(screenmap, screenscripts, id)}});
	}
	for (int i = 0; i < MAXDMAPS; i++)
	{
		const dmap& d = DMaps[i];
		if (d.map != map)
			continue;

		for (const script_config* config : {&d.active_scrconfig, &d.active_sub_scrconfig, &d.passive_sub_scrconfig, &d.onmap_scrconfig})
		{
			int id = config->script;
			if (id && script_can_trigger_secrets(script_at(dmapscripts, id)))
			{
				triggered_by.push_back({{"kind", "dmap_script"}, {"dmap", i}, {"script", id},
					{"script_name", script_name(dmapmap, dmapscripts, id)}});
			}
		}
	}

	// Scripts that run no matter the screen. The global ones' slots count from 0.
	struct script_kind
	{
		const char* type;
		script_data* const* scripts;
		int count;
		const std::map<int32_t, script_slot_data>* slots;
		int slot_offset;
	};
	const script_kind script_kinds[] = {
		{"global", globalscripts, NUMSCRIPTGLOBAL, &globalmap, 0},
		{"generic", genericscripts, NUMSCRIPTSGENERIC, &genericmap, -1},
		{"hero", playerscripts, NUMSCRIPTHERO, &playermap, -1},
		{"item", itemscripts, NUMSCRIPTITEM, &itemmap, -1},
		{"lweapon", lwpnscripts, NUMSCRIPTWEAPONS, &lwpnmap, -1},
		{"eweapon", ewpnscripts, NUMSCRIPTWEAPONS, &ewpnmap, -1},
		{"itemsprite", itemspritescripts, NUMSCRIPTSITEMSPRITE, &itemspritemap, -1},
		{"subscreen", subscreenscripts, NUMSCRIPTSSUBSCREEN, &subscreenmap, -1},
	};
	for (const auto& kind : script_kinds)
	{
		for (int id = kind.slot_offset ? 1 : 0; id < kind.count; id++)
		{
			if (!script_can_trigger_secrets(kind.scripts[id]))
				continue;

			triggered_by.push_back({{"kind", "global_script"}, {"script_type", kind.type},
				{"cause", "May trigger any screen's secrets"}, {"script", id},
				{"script_name", script_name(*kind.slots, id + kind.slot_offset, kind.scripts[id])}});
		}
	}

	// Screens whose secrets carry over to this one. The chain is followed from every screen, as
	// the engine does (nextmap counts from 1), and only the first screen's "no carryover" matters.
	for (int m = 0; m < map_count; m++)
	{
		for (int s = 0; s < 128; s++)
		{
			if (m == map && s == screen)
				continue;

			const mapscr& from = TheMaps[map_screen_index(m, s)];
			if (from.nocarry & mSECRET)
				continue;

			std::set<int> seen = {map_screen_index(m, s)};
			int nmap = from.nextmap, nscr = from.nextscr;
			while (nmap != 0 && nmap <= map_count && nscr < 128 && seen.insert(map_screen_index(nmap - 1, nscr)).second)
			{
				if (nmap - 1 == map && nscr == screen)
				{
					triggered_by.push_back({{"kind", "carryover"},
						{"cause", "Triggering that screen's secrets permanently, or at all if both screens are in the same scrolling region"},
						{"map", m}, {"screen", s}});
					break;
				}
				const mapscr& next = TheMaps[map_screen_index(nmap - 1, nscr)];
				nmap = next.nextmap;
				nscr = next.nextscr;
			}
		}
	}

	// What changes. Each layer reads its own layer screen's secret combos. A position can change
	// twice in one trigger (see secret_steps); "becomes" is where it ends up. Only flags 16 to 31
	// change when pushed blocks (or, with some quest rules, killed enemies) trigger the secrets;
	// where a position ends up then, if that's different, is "becomes_when_only_16_31" (its own
	// combo, if it doesn't change at all).
	json changes = json::array();
	auto add_change = [&](const mapscr& s, json where, int cid, int sflag) {
		auto steps = secret_steps(s, cid, sflag, false);
		if (steps.empty())
			return;

		auto high16_steps = secret_steps(s, cid, sflag, true);
		json j_steps = json::array();
		for (const auto& step : steps)
			j_steps.push_back({{"flag", step.flag}, {"flag_name", ZI.getMapFlagName(step.flag)}, {"becomes", step.to}});

		int to = steps.back().to;
		const newcombo& to_cmb = combobuf[to];
		where.update({
			{"combo", cid},
			{"flag", steps[0].flag},
			{"flag_name", ZI.getMapFlagName(steps[0].flag)},
			{"becomes", to},
			{"becomes_type_name", ZI.getComboTypeName(to_cmb.type)},
			{"becomes_walk", to_cmb.walk},
		});
		if (int high16_to = high16_steps.empty() ? cid : high16_steps.back().to; high16_to != to)
			where["becomes_when_only_16_31"] = high16_to;
		if (steps.size() > 1)
			where["steps"] = j_steps;
		changes.push_back(where);
	};
	for (int layer = 0; layer <= 6; layer++)
	{
		const mapscr* s = layer ? layer_screen(scr, layer) : &scr;
		if (!s)
			continue;

		for (int pos = 0; pos < 176; pos++)
			add_change(*s, {{"layer", layer}, {"pos", pos}, {"x", pos % 16}, {"y", pos / 16}}, s->data[pos], s->sflag[pos]);
	}
	for (word i = 0; i < scr.numFFC(); i++)
		if (scr.getFFC(i).data)
			add_change(scr, {{"ffc", i}}, scr.getFFC(i).data, 0);

	// The hidden stairs: placed when a pushed block would otherwise trigger the secrets, and when
	// the screen loads with its secrets already triggered.
	if (has_stairs)
	{
		int pos = (scr.stairy & 0xF0) + (scr.stairx >> 4);
		int to = scr.secretcombo[sSTAIRS];
		changes.push_back({
			{"layer", 0}, {"pos", pos}, {"x", pos % 16}, {"y", pos / 16},
			{"combo", scr.data[pos]},
			{"hidden_stairs", true},
			{"becomes", to},
			{"becomes_type_name", ZI.getComboTypeName(combobuf[to].type)},
			{"becomes_walk", combobuf[to].walk},
		});
	}

	return {triggered_by, changes};
}

static json screen_flag_names(const mapscr& scr)
{
	struct named_flag
	{
		byte mapscr::* field;
		int mask;
		const char* name;
	};
#define F(byte, name, mask) {&mapscr::byte, mask, #name},
	static const named_flag names[] = {SCREEN_FLAGS(F)};
#undef F

	json j = json::array();
	for (const auto& f : names)
		if (scr.*f.field & f.mask)
			j.push_back(f.name);
	return j;
}

static const json walkability_legend = {
	{"#", "solid"},
	{".", "walkable"},
	{"B", "push block"},
	{"o", "pitfall"},
	{"~", "liquid"},
	{",", "shallow liquid"},
	{"x", "damages the hero"},
	{"w", "warp"},
};

// The dmap the game would show a screen on: the first one on the map whose columns include the
// screen (any one on the map, for a cave or item cellar, at 0x80 and up), or -1 if none does.
static int dmap_for_screen(int map, int screen)
{
	for (int i = 0; i < MAXDMAPS; i++)
	{
		const dmap& d = DMaps[i];
		if (d.map != map)
			continue;

		int col = (screen % 16) - d.xoff;
		if (screen >= 0x80 || (d.type & dmfTYPE) == dmOVERW || (col >= 0 && col < 8))
			return i;
	}
	return -1;
}

static const char* door_name(int door)
{
	switch (door)
	{
		case dWALL: return "Wall";
		case dOPEN: return "Open";
		case dLOCKED: return "Locked";
		case dUNLOCKED: return "Unlocked";
		case dSHUTTER: return "Shutter";
		case dBOMB: return "Bombable";
		case dBOMBED: return "Bombed";
		case dWALK: return "Walk-through wall";
		case dBOSS: return "Boss";
		case dOPENBOSS: return "Open boss";
		case dOPENSHUTTER: return "Open shutter";
		case d1WAYSHUTTER: return "One-way shutter";
		case dNONE: return "None";
	}
	return "?";
}

// Whether a screen gets its dungeon doors (door[]) when shown on `dmap`, as isdungeon decides.
static bool screen_has_doors(const mapscr& scr, int dmap_index)
{
	if (dmap_index < 0 || dmap_index >= MAXDMAPS)
		return false;
	if ((DMaps[dmap_index].type & dmfTYPE) == dmDNGN)
		return !(scr.flags6 & fCAVEROOM);
	return scr.flags6 & fDUNGEONROOM;
}

// The screen as it is when the hero enters it from somewhere else: with its dungeon doors put in
// place, as loading the screen does. A locked door that was opened before isn't known here.
static mapscr screen_on_entry(const mapscr& scr, int dmap_index)
{
	mapscr copy = scr;
	if (screen_has_doors(scr, dmap_index))
		for (int side = 0; side < 4; side++)
			update_door(&copy, side, copy.door[side]);
	return copy;
}

// The screen as the hero walks it: one character per 8x8 pixel quarter of a combo (32 across, 22
// down), and the combo types that matter for getting around. See walkability_legend. Solidity is
// the engine's own (_walkflag_new): layers 0 to 2, with bridges and (with their quest rules)
// liquid on layers 1 and 2 changing what's below, bridges above layer 2, and solid FFCs. The hero
// collides with the lower half of their 16x16 box, so a corridor one character high is wide
// enough left to right, while going up or down needs one two characters wide (four with the "Big
// Hitbox" quest rule). `dmap_index` decides whether the screen has dungeon doors. Doesn't know
// about anything that changes during play, like doors opened by secrets: see "secret_changes".
static std::vector<std::string> walkability_grid(mapscr& base, int dmap_index = -1)
{
	mapscr scr = screen_on_entry(base, dmap_index);
	// A layer the screen doesn't have is the screen itself, as the engine has it.
	std::array<const mapscr*, 7> screens = {&scr};
	for (int layer = 1; layer <= 6; layer++)
	{
		screens[layer] = layer_screen(scr, layer);
		if (!screens[layer])
			screens[layer] = &scr;
	}

	std::vector<std::string> grid(22, std::string(32, '.'));
	auto cell = [&](int pos, int q) -> char& {
		// Quadrant bits 0 to 3: top-left, bottom-left, top-right, bottom-right.
		return grid[(pos / 16) * 2 + q % 2][(pos % 16) * 2 + q / 2];
	};

	// _walkflag_new asks whether the whistle has dried up the hero's screen's lake; with no
	// game running, it hasn't.
	mapscr* old_hero_scr = hero_scr;
	int old_whistleclk = whistleclk;
	hero_scr = &scr;
	whistleclk = -1;
	for (int y = 0; y < 176; y += 8)
		for (int x = 0; x < 256; x += 8)
			if (_walkflag_new(screens, x, y, 0, false))
				grid[y / 8][x / 8] = '#';
	hero_scr = old_hero_scr;
	whistleclk = old_whistleclk;

	// Combo types, where the hero can be. Pitfalls and liquid only act on the quarters their
	// combo's effect flags (the high bits of its walkability) say.
	for (int layer = 0; layer <= 2; layer++)
	{
		if (layer && screens[layer] == screens[0])
			continue;

		for (int pos = 0; pos < 176; pos++)
		{
			const newcombo& cmb = combobuf[screens[layer]->data[pos]];
			char kind = 0;
			bool by_effect = false;
			if (cmb.type == cPITFALL)
				kind = 'o', by_effect = true;
			else if (cmb.type == cSHALLOWWATER)
				kind = ',', by_effect = true;
			else if (iswater_type(cmb.type) && (layer == 0 || get_qr(layer == 1 ? qr_WATER_ON_LAYER_1 : qr_WATER_ON_LAYER_2)))
				kind = '~', by_effect = true;
			else if (isDamageType(cmb.type))
				kind = 'x';
			else if (isWarpType(cmb.type))
				kind = 'w';
			if (!kind)
				continue;

			for (int q = 0; q < 4; q++)
			{
				if (by_effect && !((cmb.walk >> 4) & (1 << q)))
					continue;
				if (cell(pos, q) != '#')
					cell(pos, q) = kind;
			}
		}
	}

	for (word i = 0; i < scr.numFFC(); i++)
	{
		const ffcdata& ffc = scr.getFFC(i);
		if (!ffc.data || (ffc.flags & ffc_changer) || !ffc.checkSolid())
			continue;

		int x0 = ffc.x.getInt(), y0 = ffc.y.getInt();
		for (int y = std::max(0, y0 / 8); y < std::min(22, (y0 + scr.ffEffectHeight(i) + 7) / 8); y++)
			for (int x = std::max(0, x0 / 8); x < std::min(32, (x0 + scr.ffEffectWidth(i) + 7) / 8); x++)
				grid[y][x] = '#';
	}

	// Push blocks, on the layers blocks can be pushed on.
	for (int layer = 0; layer <= (get_qr(qr_PUSHBLOCK_LAYER_1_2) ? 2 : 0); layer++)
	{
		if (layer && screens[layer] == screens[0])
			continue;

		for (int pos = 0; pos < 176; pos++)
			if (is_push(const_cast<mapscr*>(screens[layer]), pos))
				for (int q = 0; q < 4; q++)
					cell(pos, q) = 'B';
	}

	return grid;
}

// The screen's dungeon doors, if it has them on `dmap_index`.
static json dump_doors(const mapscr& scr, int dmap_index)
{
	json doors = json::array();
	if (!screen_has_doors(scr, dmap_index))
		return doors;

	static const char* sides[] = {"up", "down", "left", "right"};
	for (int side = 0; side < 4; side++)
		if (scr.door[side] != dNONE)
			doors.push_back({{"side", sides[side]}, {"door", scr.door[side]}, {"door_name", door_name(scr.door[side])}});
	return doors;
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

	mapscr& scr = TheMaps[map_screen_index(map, screen)];

	json j;
	j["quest"] = quest_path;
	j["version"] = QHeader.getVerStr();
	j["map"] = map;
	j["screen"] = screen;
	j["valid"] = scr.is_valid();

	// Screen flags as raw bytes, and the names (as in mapscr.h) of the ones set.
	j["flags"] = {scr.flags, scr.flags2, scr.flags3, scr.flags4, scr.flags5, scr.flags6,
		scr.flags7, scr.flags8, scr.flags9, scr.flags10, scr.flags11};
	j["flag_names"] = screen_flag_names(scr);

	// The screen this one's state carries over to: when this screen's secrets are triggered
	// permanently, a door unlocked, a chest opened and so on, that screen's are too, and so on
	// down the chain - except for the states in "not_carried" (the screen's "No Carryover"). This
	// is the reverse of a "carryover" in "secrets_triggered_by".
	if (scr.nextmap)
	{
		json not_carried = json::array();
		for (int i = 0; i < 32; i++)
			if ((scr.nocarry & (1u << i)) && strcmp(screenstate_string[i], "<Unused>") != 0)
				not_carried.push_back(screenstate_string[i]);
		j["carryover"] = {{"map", scr.nextmap - 1}, {"screen", scr.nextscr}, {"not_carried", not_carried}};
	}
	else
		j["carryover"] = nullptr;

	j["script"] = scr.scrconfig.script;
	j["script_name"] = script_name(screenmap, screenscripts, scr.scrconfig.script);
	j["script_initd"] = scr.scrconfig.run_args;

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

	// The same for layers 1 to 6, which is where much of a screen's solidity and many of its
	// doors are. Each entry also has its layer.
	j["layer_combos"] = json::array();
	for (int layer = 1; layer <= 6; layer++)
	{
		const mapscr* s = layer_screen(scr, layer);
		if (!s)
			continue;

		for (int pos = 0; pos < 176; pos++)
		{
			if (!s->data[pos] && !s->sflag[pos])
				continue;

			json c = dump_combo_position(*s, pos);
			c["layer"] = layer;
			j["layer_combos"].push_back(c);
		}
	}

	j["walkability_legend"] = walkability_legend;
	// Doors and walkability depend on the dmap the screen is shown on.
	int dmap_index = dmap_for_screen(map, screen);
	j["dmap"] = dmap_index;
	j["doors"] = dump_doors(scr, dmap_index);
	j["walkability"] = walkability_grid(scr, dmap_index);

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
			{"script_name", script_name(ffcmap, ffscripts, ffc.scrconfig.script)},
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

	auto secrets = dump_secrets(scr, map, screen);
	j["secrets_triggered_by"] = secrets.triggered_by;
	j["secret_changes"] = secrets.changes;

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

static json item_flag_names(uint32_t flags)
{
	// The numbered ones mean something different for each item type; they are Flags[] in ZScript,
	// which counts from 0.
	static const char* names[] = {
		"gamedata", "edible", "combine", "downgrade", "flag1", "flag2", "keep_old", "rupee_magic",
		"unused", "gain_old", "flag3", "flag4", "flag5", "flag6", "flag7", "flag8", "flag9",
		"flag10", "flag11", "flag12", "flag13", "flag14", "flag15", "passive_script",
		"validate_only", "sideswim_disabled", "bunny_enabled", "validate_only_2", "jinx_immune",
		"flip_jinx", "burning_sprites",
	};

	json j = json::array();
	for (size_t i = 0; i < std::size(names); i++)
		if (flags & (1u << i))
			j.push_back(names[i]);
	return j;
}

void do_dump_items_command(const char* quest_path)
{
	load_quest_for_inspection(quest_path);

	// One line per item, as JSON. Fields that are unset are left out, to keep the lines short.
	for (int i = 0; i < MAXITEMS; i++)
	{
		const itemdata& itm = itemsbuf[i];
		nlohmann::ordered_json j = {{"index", i}, {"name", itm.name}};
		size_t identity_fields = j.size();

		auto add = [&](const char* key, int value, int unset = 0)
		{
			if (value != unset)
				j[key] = value;
		};
		auto add_script = [&](const char* key, const script_config& config, std::string name)
		{
			if (config.script)
				j[key] = {{"script", config.script}, {"script_name", name}, {"initd", config.run_args}};
		};

		if (!itm.display_name.empty())
			j["display_name"] = itm.display_name;
		if (itm.type != itype_misc)
		{
			j["type"] = itm.type;
			j["type_name"] = ZI.getItemClassName(itm.type);
			j["level"] = itm.level;
		}
		add("power", itm.power);
		if (itm.flags)
			j["flags"] = item_flag_names(itm.flags);

		// Attributes, by number as in the item editor (and in ZScript's Attributes[], which counts from 0).
		json attributes = json::object();
		for (int q = 0; q < 10; q++)
			if (int value = itm.misc(q))
				attributes[std::to_string(q + 1)] = value;
		if (!attributes.empty())
			j["attributes"] = attributes;

		json costs = json::array();
		for (int q = 0; q < 2; q++)
		{
			if (itm.cost_amount[q] && itm.cost_counter[q] != crNONE)
				costs.push_back({{"counter", itm.cost_counter[q]},
					{"counter_name", ZI.getCtrName(itm.cost_counter[q])},
					{"amount", itm.cost_amount[q]}, {"timer", itm.magiccosttimer[q]}});
		}
		if (!costs.empty())
			j["costs"] = costs;
		add("cooldown", itm.cooldown);

		// What picking the item up gives.
		// The top two bits of the amount are flags: 0x4000 is negative, 0x8000 is gradual.
		int amount = itm.amount & 0x3FFF;
		if (itm.count != crNONE && (amount || itm.setmax))
		{
			j["pickup_counter"] = {{"counter", itm.count}, {"counter_name", ZI.getCtrName(itm.count)},
				{"amount", itm.amount & 0x4000 ? -amount : amount}, {"gradual", (itm.amount & 0x8000) != 0},
				{"max_increase", itm.setmax}, {"max_limit", itm.max}};
		}
		add("pickup_string", itm.pstring);

		add("tile", itm.tile);
		add("cset", itm.csets & 15);
		json sprites = json::object();
		for (size_t q = 0; q < std::size(itm.wpn_sprites); q++)
			if (int sprite = itm.wpn_sprites[q])
				sprites[std::to_string(q + 1)] = sprite;
		if (!sprites.empty())
			j["weapon_sprites"] = sprites;

		add_script("action_script", itm.scrconfig, script_name(itemmap, itemscripts, itm.scrconfig.script));
		add_script("pickup_script", itm.collect_scrconfig, script_name(itemmap, itemscripts, itm.collect_scrconfig.script));
		add_script("sprite_script", itm.sprite_scrconfig, script_name(itemspritemap, itemspritescripts, itm.sprite_scrconfig.script));
		add_script("weapon_script", itm.weap_data.scrconfig, script_name(lwpnmap, lwpnscripts, itm.weap_data.scrconfig.script));

		if (j.size() > identity_fields)
			printf("%s\n", j.dump(-1, ' ', false, json::error_handler_t::replace).c_str());
	}

	zapp_exit(0);
}

void do_dump_strings_command(const char* quest_path)
{
	load_quest_for_inspection(quest_path);

	// One line per string, as JSON: its number, the string it continues into, and its text as the
	// string editor shows it (SCCs included).
	for (int i = 1; i < msg_count; i++)
	{
		const MsgStr& msg = MsgStrings[i];
		if (msg.s.empty() && !msg.nextstring)
			continue;

		json j = {{"index", i}, {"next", msg.nextstring}, {"text", msg.serialize()}};
		printf("%s\n", j.dump().c_str());
	}

	zapp_exit(0);
}

// Draws `color` on every other pixel of a rectangle of a 32-bit bitmap, so what's under it shows
// through.
static void checker_rect(BITMAP* dest, int x0, int y0, int w, int h, int color)
{
	for (int y = y0; y < y0 + h; y++)
		for (int x = x0; x < x0 + w; x++)
			if (((x + y) & 1) == 0)
				putpixel(dest, x, y, color);
}

// Blends a color over a rectangle of a 32-bit bitmap, `alpha` (0 to 255) being how much of it.
static void tint_rect(BITMAP* dest, int x0, int y0, int w, int h, int r, int g, int b, int alpha)
{
	auto mix = [&](int under, int over) { return (under * (255 - alpha) + over * alpha) / 255; };
	for (int y = y0; y < y0 + h; y++)
	{
		for (int x = x0; x < x0 + w; x++)
		{
			int c = getpixel(dest, x, y);
			putpixel(dest, x, y, makeacol32(mix(getr32(c), r), mix(getg32(c), g), mix(getb32(c), b), 255));
		}
	}
}

// Draws a screen as the game would on entry (with its dungeon doors, without anything only the
// Lens of Truth shows), with no sprites, as a PNG. It is drawn by the map view's code, in the
// layer order the quest's rules give, translucent layers included. With `overlay`, it is drawn
// at twice the size, in full color, with the walkability grid over it (solid quarters tinted red,
// liquid checkered blue, pitfalls black, damaging combos orange; push blocks outlined yellow,
// warps magenta) and every position that secrets change outlined green.
void do_render_screen_command(const char* quest_path, int map, int screen, const char* out_path, int dmap_index, bool overlay)
{
	load_quest_for_inspection(quest_path);

	if (map < 0 || map >= map_count || screen < 0 || screen >= MAPSCRS)
	{
		fprintf(stderr, "-render-screen: quest has %d maps and %d screens per map; got map %d, screen %d\n",
			map_count, MAPSCRS, map, screen);
		zapp_exit(1);
	}

	if (dmap_index < 0)
		dmap_index = dmap_for_screen(map, screen);
	else if (dmap_index >= MAXDMAPS)
	{
		fprintf(stderr, "-render-screen: there are only %d dmaps; got -render-dmap %d\n", MAXDMAPS, dmap_index);
		zapp_exit(1);
	}
	if (dmap_index < 0)
	{
		fprintf(stderr, "-render-screen: no dmap shows map %d screen %d; pass one with -render-dmap\n", map, screen);
		zapp_exit(1);
	}

	// Caves and item cellars (screens 0x80 and up) use level palette 0xB, whatever the dmap's.
	int level_palette = screen >= 0x80 ? 0xB : DMaps[dmap_index].color;
	fprintf(stderr, "dmap %d, level palette %d\n", dmap_index, level_palette);

	loadfullpal();
	loadlvlpal(level_palette);

	// As the screen is when the hero enters it, with its dungeon doors in place, and its layers.
	// Value-initialized, so that a layer the screen doesn't have isn't valid.
	std::array<mapscr, 7> scrs{};
	scrs[0] = screen_on_entry(TheMaps[map_screen_index(map, screen)], dmap_index);
	for (int layer = 1; layer <= 6; layer++)
	{
		if (mapscr* s = layer_screen(scrs[0], layer); s && s->is_valid())
			scrs[layer] = *s;
	}
	screen_handles_t screen_handles;
	for (int i = 0; i <= 6; i++)
		screen_handles[i] = {&scrs[0], scrs[i].is_valid() ? &scrs[i] : nullptr, screen, i};

	// Drawn by the map view's own code, which follows the quest's layer rules. It reads these
	// globals: the dmap decides which layers are background ones, and while ViewingMap the combos
	// aren't looked up where the hero is.
	cur_map = map;
	cur_screen = screen;
	cur_dmap = dmap_index;
	ViewingMap = true;
	color_map = trans_table;

	BITMAP* bmp = create_bitmap_ex(8, 256, 176);
	clear_bitmap(bmp);
	draw_screen_for_map_view(bmp, screen_handles, 0, -playing_field_offset);
	// No darkness is drawn, so these go on top of everything.
	if (get_qr(qr_NEWDARK_L6))
		do_ffc_layer(bmp, 7, screen_handles[0], 0, -playing_field_offset);

	PALETTE pal;
	memcpy(pal, RAMpal, sizeof(PALETTE));

	if (overlay)
	{
		// The overlay blends with what's under it, which an 8-bit image can't, so it is drawn on a
		// 32-bit copy of the screen.
		BITMAP* big = create_bitmap_ex(32, 512, 352);
		for (int y = 0; y < big->h; y++)
		{
			for (int x = 0; x < big->w; x++)
			{
				const RGB& c = pal[getpixel(bmp, x / 2, y / 2)];
				putpixel(big, x, y, makeacol32(c.r, c.g, c.b, 255));
			}
		}
		destroy_bitmap(bmp);
		bmp = big;

		int blue = makeacol32(0, 80, 255, 255), black = makeacol32(0, 0, 0, 255);
		int orange = makeacol32(255, 140, 0, 255), yellow = makeacol32(255, 255, 0, 255);
		int magenta = makeacol32(255, 0, 255, 255), green = makeacol32(0, 255, 0, 255);

		std::vector<std::string> grid = walkability_grid(TheMaps[map_screen_index(map, screen)], dmap_index);
		for (int gy = 0; gy < 22; gy++)
		{
			const std::string& row = grid[gy];
			for (int gx = 0; gx < 32; gx++)
			{
				int x = gx * 16, y = gy * 16;
				switch (row[gx])
				{
					case '#': tint_rect(bmp, x, y, 16, 16, 255, 0, 0, 170); break;
					case '~': case ',': checker_rect(bmp, x, y, 16, 16, blue); break;
					case 'o': checker_rect(bmp, x, y, 16, 16, black); break;
					case 'x': checker_rect(bmp, x, y, 16, 16, orange); break;
				}
			}
		}
		for (int pos = 0; pos < 176; pos++)
		{
			// Any of the combo's quarters, since some of a warp can be solid.
			auto has = [&](char kind) {
				int gx = (pos % 16) * 2, gy = (pos / 16) * 2;
				return grid[gy][gx] == kind || grid[gy][gx + 1] == kind ||
					grid[gy + 1][gx] == kind || grid[gy + 1][gx + 1] == kind;
			};
			int x = (pos % 16) * 32, y = (pos / 16) * 32;
			if (has('B'))
				rect(bmp, x + 1, y + 1, x + 30, y + 30, yellow);
			else if (has('w'))
				rect(bmp, x + 1, y + 1, x + 30, y + 30, magenta);
		}

		for (const auto& change : dump_secrets(TheMaps[map_screen_index(map, screen)], map, screen).changes)
		{
			if (change.contains("ffc"))
				continue;

			int pos = change["pos"];
			int x = (pos % 16) * 32, y = (pos / 16) * 32;
			rect(bmp, x, y, x + 31, y + 31, green);
			rect(bmp, x + 2, y + 2, x + 29, y + 29, green);
		}
	}

	if (save_bitmap(out_path, bmp, pal))
	{
		fprintf(stderr, "-render-screen: could not write %s\n", out_path);
		zapp_exit(1);
	}
	destroy_bitmap(bmp);
	zapp_exit(0);
}
