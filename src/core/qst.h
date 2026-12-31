#pragma once

#include "core/zdefs.h"
#include "items.h"
#include "new_subscr.h"
#include "components/zasm/debug_data.h"

struct miscQdata;
struct MsgStr;

extern std::vector<std::shared_ptr<zasm_script>> zasm_scripts;
extern DebugData zasm_debug_data;

bool write_deprecated_section_cversion(word section_version, PACKFILE* f);
bool read_deprecated_section_cversion(PACKFILE* f);

struct script_slot_data
{
	std::string slotname;
	std::string scriptname;
	byte format;
	std::string output;
	
	script_slot_data() : slotname(""), scriptname(""), format(SCRIPT_FORMAT_DEFAULT), output("") {}

	void update();
	
	void updateName(std::string newname)
	{
		if(newname.at(0) == '+' || newname.at(0) == '=')
		{
			scriptname = newname.substr(2);
		}
		else scriptname = newname;
		update();
	}
	
	void clear()
	{
		slotname = "";
		scriptname = "";
		format = SCRIPT_FORMAT_DEFAULT;
		output = "";
	}
	
	bool hasScriptData()
	{
		return (scriptname != "") && (format != SCRIPT_FORMAT_INVALID);
	}
	
	bool isEmpty()
	{
		return scriptname == "";
	}
};

extern std::map<int32_t, script_slot_data > ffcmap;
extern std::map<int32_t, script_slot_data > globalmap;
extern std::map<int32_t, script_slot_data > genericmap;
extern std::map<int32_t, script_slot_data > itemmap;
extern std::map<int32_t, script_slot_data > npcmap;
extern std::map<int32_t, script_slot_data > ewpnmap;
extern std::map<int32_t, script_slot_data > lwpnmap;
extern std::map<int32_t, script_slot_data > playermap;
extern std::map<int32_t, script_slot_data > dmapmap;
extern std::map<int32_t, script_slot_data > screenmap;
extern std::map<int32_t, script_slot_data > itemspritemap;
extern std::map<int32_t, script_slot_data > comboscriptmap;
extern std::map<int32_t, script_slot_data > subscreenmap;

#define MAX_COMBO_COLS 4
extern int32_t First[MAX_COMBO_COLS],combo_alistpos[MAX_COMBO_COLS],combo_pool_listpos[MAX_COMBO_COLS], combo_auto_listpos[MAX_COMBO_COLS];
typedef struct map_and_screen
{
    int32_t map;
    int32_t screen;
} map_and_screen;
#define MAX_MAPPAGE_BTNS 9
extern map_and_screen map_page[MAX_MAPPAGE_BTNS];

#define checkstatus(ret)\
          switch (ret)  \
        {               \
          case 0:       \
          break;        \
          case qe_invalid:\
          goto invalid; \
          break;        \
          default:      \
          pack_fclose(f);\
          if(!oldquest) \
            util::delete_file(tmpfilename);\
          return ret;   \
          break;        \
        }

extern bool bad_version(int32_t ver);

enum
{
    qe_OK, qe_notfound, qe_invalid, qe_version, qe_obsolete,
    qe_missing, qe_internal, qe_pwd, qe_match, qe_minver,
    qe_nomem, qe_debug, qe_cancel, qe_silenterr, qe_no_qst
};

enum
{
    zgp_tiles, zgp_combos, zgp_pals, zgp_items, zgp_wpns, zgp_misc,
    zgp_maps, zgp_doors
};

enum
{
    skip_header, skip_rules, skip_strings, skip_misc,
    skip_tiles, skip_combos, skip_comboaliases, skip_csets,
    skip_maps, skip_dmaps, skip_doors, skip_items,
    skip_weapons, skip_colors, skip_icons, skip_initdata,
    skip_guys, skip_herosprites, skip_subscreens, skip_ffscript,
    skip_sfx, skip_midis, skip_cheats, skip_itemdropsets,
    skip_favorites, skip_zinfo, skip_adv_music, skip_max
};

extern const char *qst_error[];
extern word msg_count;
extern char palnames[MAXLEVELS][PALNAMESIZE];
extern word door_combo_set_count;
extern int32_t favorite_combos[MAXFAVORITECOMBOS];
extern byte favorite_combo_modes[MAXFAVORITECOMBOS];

char *VerStrFromHex(int32_t version);
char *ordinal(int32_t num);

void clear_quest_tmpfile();
// stream_decode: When true, legacy-encoded files decode on demand, skipping the usual checksum
// check (which requires decoding the entire file). Readers that stop early (such as the quest
// browser's icon/metadata scans) and prefer speed over validating file integrity should set this to
// true. Files the on-demand path can't open still take the full path: this includes 1.84/1.90
// quests (they use Allegro's old-crypt packfile format, where the password is applied per LZSS code
// and needs a file-backed packfile) or invalid qst files.
PACKFILE *open_quest_file(int32_t *open_error, const char *filename, bool show_progress, bool stream_decode = false);
PACKFILE *open_quest_template(zquestheader *Header, const char *filename, bool validate);

void clear_combo(int32_t i);
void clear_combos();
void fix_maps(mapscr *buf,int32_t cnt);

extern void(*reset_scripts_hook)();

int32_t get_qst_buffers();
void del_qst_buffers();
int32_t count_dmaps();
int32_t count_shops(miscQdata *Misc);
int32_t count_infos(miscQdata *Misc);
int32_t count_warprings(miscQdata *Misc);
int32_t count_palcycles(miscQdata *Misc);

std::string get_last_loaded_qstpath();
// stream_decode: see open_quest_file.
int32_t loadquest(const char *filename, zquestheader *Header, miscQdata *Misc,
	zctune *tunes, bool show_progress, byte *skip_flags, byte printmetadata = 1,
	bool report = true, byte qst_num = 0, dword tileset_flags = 0,
	bool stream_decode = false);

// Snapshots the globals readheader writes straight into - quest rules,
// map_count, quest_format, the midi flags, and the zinfo flags - and
// restores them when it leaves scope. Wrap any header read of a quest file
// other than the loaded one in this; nothing else puts those back. (A
// skip_flags loadquest restores the rules and map_count itself, but not
// the rest.)
class ScopedQuestHeaderGlobals
{
public:
	ScopedQuestHeaderGlobals();
	~ScopedQuestHeaderGlobals();
	ScopedQuestHeaderGlobals(ScopedQuestHeaderGlobals const&) = delete;
	ScopedQuestHeaderGlobals& operator=(ScopedQuestHeaderGlobals const&) = delete;

private:
	std::vector<byte> held_quest_rules;
	std::vector<byte> held_extra_rules;
	std::vector<int32_t> held_format;
	word held_map_count;
	bitstring held_midi_bitstr;
	bool held_read_zinfo;
	bool held_read_ext_zinfo;
};

// Reads data from another quest file without disturbing the currently
// loaded quest. Points the global tile buffer at `tile_scratch` for the
// guard's lifetime (a foreign quest's tiles land there; the contents are
// the caller's to use and clear), and snapshots/restores the other globals
// a partial read writes: colordata, DMapEditorLastMaptileUsed, and the
// header globals (see ScopedQuestHeaderGlobals).
//
// Use with skip_flags to read select sections, or around a bare readheader;
// see the quest browser's scan_meta/scan_icon and the tile grabber's
// load_imagebuf. Create one via make_partial_quest_load_guard(), which
// supplies the usual scratch buffer:
//
//   auto quest_load_guard = make_partial_quest_load_guard();
class ScopedPartialQuestLoad
{
public:
	explicit ScopedPartialQuestLoad(tiledata* tile_scratch);
	~ScopedPartialQuestLoad();
	ScopedPartialQuestLoad(ScopedPartialQuestLoad const&) = delete;
	ScopedPartialQuestLoad& operator=(ScopedPartialQuestLoad const&) = delete;

private:
	ScopedQuestHeaderGlobals held_header_globals;
	tiledata* held_tilebuf;
	std::vector<byte> held_colordata;
	int32_t held_last_maptile;
};

// Foreign tiles land in the grab scratch buffer (grabtilebuf).
ScopedPartialQuestLoad make_partial_quest_load_guard();

// > 0 while a ScopedPartialQuestLoad is active, i.e. the tile buffer being
// read into is scratch, not the loaded quest's.
extern int partial_quest_load_depth;

bool valid_zqt(PACKFILE *f);
bool valid_zqt(const char *filename);
bool reset_mapstyles(miscQdata *Misc);
bool reset_items(bool validate, zquestheader *Header);
bool reset_guys();
bool reset_wpns(bool validate, zquestheader *Header);
bool init_tiles(bool validate, zquestheader *Header);
bool init_tiles_for_190(bool validate, zquestheader *Header);
bool init_colordata(bool validate, zquestheader *Header, miscQdata *Misc);
bool init_combos(bool validate, zquestheader *Header);

void get_questpwd(char *encrypted_pwd, int16_t pwdkey, char *pwd);
bool devpwd();
bool check_questpwd(zquestheader *Header, char *pwd);

enum
{
	KEYFILE_MASTER,
	KEYFILE_CHEAT,
	KEYFILE_ZPWD,
	KEYFILE_NUMTY
};
bool check_keyfiles(char const* path, vector<uint> types, zquestheader* Header);

void initMsgStr(MsgStr *str);
void init_msgstrings(int32_t start, int32_t end);

int32_t copyquest(PACKFILE *f);
void print_quest_metadata(zquestheader const& tempheader, char const* path = NULL);
int32_t readheader(PACKFILE *f, zquestheader *Header, byte printmetadata = 0);
int32_t readrules(PACKFILE *f, zquestheader *Header);
int32_t readstrings(PACKFILE *f, zquestheader *Header);
int32_t write_door_entry(PACKFILE *f, int32_t i);
int32_t read_door_entry(PACKFILE *f, int32_t i, int32_t zelda_version, bool skip);
int32_t readdoorcombosets(PACKFILE *f, zquestheader *Header);
int32_t read_one_dmap(PACKFILE* f, zquestheader *Header, int s_version, int index);
int32_t readdmaps(PACKFILE *f, zquestheader *Header, word version, word build, word start_dmap, word max_dmaps);
int32_t readmisccolors(PACKFILE *f, zquestheader *Header, miscQdata *Misc);
int32_t readgameicons(PACKFILE *f, zquestheader *Header, miscQdata *Misc);
int32_t readmisc(PACKFILE *f, zquestheader *Header, miscQdata *Misc);
void update_old_item(word s_version, word index, word version, word build);
int32_t read_single_item(PACKFILE *f, word s_version, word index, word version, word build);
int32_t readitems(PACKFILE *f, word version, word build);
int32_t read_single_spritedata(PACKFILE *f, zquestheader *Header, word s_version, word index);
int32_t readweapons(PACKFILE *f, zquestheader *Header);
int32_t readguy_single(PACKFILE *f, word guyversion, word guy_cversion, zquestheader *Header, int32_t i, guydata& tempguy);
int32_t readguys(PACKFILE *f, zquestheader *Header);
int32_t readherosprites(PACKFILE *f, zquestheader *Header);
int32_t readherosprites2(PACKFILE *f, int32_t v_herosprites);
int32_t readmapscreen(PACKFILE *f, zquestheader *Header, mapscr *temp_mapscr, word version, int scrind = -1, bool keep_music = false);
int32_t readmaps(PACKFILE *f, zquestheader *Header);
int32_t readcombos(PACKFILE *f, zquestheader *Header, word version, word build, word start_combo, word max_combos);
int32_t readcomboaliases(PACKFILE *f, zquestheader *Header, word version, word build);
int32_t readcolordata(PACKFILE *f, miscQdata *Misc, word version, word build, word start_cset, word max_csets);
int32_t read_tile_entry(PACKFILE *f, tiledata *buf, int32_t i, byte *temp_tile, bool skip = false);
int32_t readtiles(PACKFILE *f, tiledata *buf, zquestheader *Header, word version, word build, word start_tile, int32_t max_tiles, bool from_init);
int32_t readmidis(PACKFILE *f, zquestheader *Header, zctune *tunes);
int32_t readcheatcodes(PACKFILE *f, zquestheader *Header);
int32_t readinitdata(PACKFILE *f, zquestheader *Header);
int32_t readffscript(PACKFILE *f, zquestheader *Header);
int32_t readsfx(PACKFILE *f, zquestheader *Header);
int32_t readitemdropsets(PACKFILE *f, int32_t version);
int32_t readfavorites(PACKFILE *f, int32_t);
int32_t read_adv_music(PACKFILE *f);

int32_t readsubscreens(PACKFILE *f);
void reset_old_subscreen_fixup_state();
void fixup_old_dmap_subscreen_indices();
int32_t read_one_old_subscreen(PACKFILE* f, subscreen_group* g, word s_version);

int32_t read_weap_data(weapon_data& data, PACKFILE* f);
int32_t write_weap_data(weapon_data const& data, PACKFILE* f);
int32_t writecombo_triggers_loop(PACKFILE *f, combo_trigger const& tmp_trig);
int32_t writecombo_loop(PACKFILE *f, newcombo const& tmp_cmb);

void init_msgstr(MsgStr *str);

int32_t get_version_and_build(PACKFILE *f, word *version, word *build);
bool find_section(PACKFILE *f, int32_t section_id_requested);

void reset_subscreens();
int32_t setupsubscreens();
void setupsfx();
void reset_itembuf(itemdata *item, int32_t id);
void init_guys(int32_t guyversion);
void init_item_drop_sets();
void init_favorites();

#define CHAS_ATTRIB            0x0001
#define CHAS_FLAG              0x0002
#define CHAS_TRIG              0x0004
#define CHAS_ANIM              0x0008
#define CHAS_SCRIPT            0x0010
#define CHAS_BASIC             0x0020
#define CHAS_LIFT              0x0040
#define CHAS_GENERAL           0x0080
#define CHAS_MISC_WEAP_DATA    0x0100

#define SCRHAS_ROOMDATA  0x00000001
#define SCRHAS_ITEM      0x00000002
#define SCRHAS_TWARP     0x00000004
#define SCRHAS_SWARP     0x00000008
#define SCRHAS_WARPRET   0x00000010
#define SCRHAS_LAYERS    0x00000020
#define SCRHAS_MAZE      0x00000040
#define SCRHAS_D_S_U     0x00000080
#define SCRHAS_FLAGS     0x00000100
#define SCRHAS_ENEMY     0x00000200
#define SCRHAS_CARRY     0x00000400
#define SCRHAS_SCRIPT    0x00000800
#define SCRHAS_UNUSED    0x00001000
#define SCRHAS_SECRETS   0x00002000
#define SCRHAS_COMBOFLAG 0x00004000
#define SCRHAS_MISC      0x00008000



#define TILESET_CLEARMAPS      0x01
#define TILESET_CLEARSCRIPTS   0x02
#define TILESET_CLEARHEADER    0x04
#define TILESET_BUGFIX         0x08
#define TILESET_SCR_BUGFIX     0x10
// What File > New uses unless the user changes it.
#define TILESET_NEW_QUEST_DEFAULTS (TILESET_CLEARHEADER|TILESET_BUGFIX|TILESET_SCR_BUGFIX)

// Implemented by each app.
void setZScriptVersion(int32_t s_version);
void mark_save_dirty();
