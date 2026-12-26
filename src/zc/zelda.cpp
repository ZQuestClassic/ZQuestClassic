#include "zc/zelda.h"

#include "a5alleg.h"
#include "allegro/file.h"
#include "base/util.h"
#include "base/version.h"
#include "base/win_encoding.h"
#include "base/zapp.h"
#include "base/zc_math.h"
#include "components/sound/zcmusic.h"
#include "components/zasm/debug_data.h"
#include "control_scheme.h"
#include "core/cpool.h"
#include "core/dmap.h"
#include "core/jwinfsel.h"
#include "core/misctypes.h"
#include "core/msgstr.h"
#include "core/qrs.h"
#include "core/qst.h"
#include "core/qst.h"
#include "core/zdefs.h"
#include "dialog/info.h"
#include "drawing.h"
#include "fontsdat.h"
#include "gamedata.h"
#include "gui/jwin.h"
#include "init.h"
#include "iter.h"
#include "music_playback.h"
#include "pal.h"
#include "particles.h"
#include "play_midi.h"
#include "subscr.h"
#include "tiles.h"
#include "zalleg/colors.h"
#include "zalleg/packfile.h"
#include "zalleg/pal_tables.h"
#include "zalleg/render.h"
#include "zalleg/zalleg.h"
#include "zalleg/zsys.h"
#include "zc/cheats.h"
#include "zc/combos.h"
#include "zc/combo_trigger_log.h"
#include "zc/commands.h"
#include "zc/fuzz.h"
#include "zc/debugger/debugger.h"
#include "zc/ffscript.h"
#include "zc/frame_timings.h"
#include "zc/script_timings.h"
#include "zc/scripting/jit/jit.h"
#include "zc/matrix.h"
#include "zc/crt_filter.h"
#include "zc/render.h"
#include "zc/rendertarget.h"
#include "zc/replay_upload.h"
#include "zc/replay.h"
#include "zc/replay_compat.h"
#include "zc/saves.h"
#include "zc/script_debug.h"
#include "zc/scripting/script_object.h"
#include "zc/scripting/types/genericdata.h"
#include "zc/zasm_optimize.h"
#include "zc/zasm_pipeline.h"
#include "zc/zasm_utils.h"
#include "zc/zc_subscr.h"
#include "zc/zscriptversion.h"
#include "zconfig.h"
#include "zconsole/ConsoleLogger.h"
#include "zinfo.h"

#include <fmt/format.h>
#include <fmt/std.h>

#include <array>
#include <assert.h>
#include <cstdlib>
#include <cstring>
#include <ctype.h>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <stdio.h>
#include <stdlib.h>
#include <stdlib.h>
#include <string>
#include <thread>
#include <vector>

#ifdef HAS_UUID
#include <uuid.h>
#endif

#ifdef _MSC_VER
#include <crtdbg.h>
#define getcwd _getcwd
#endif

#ifdef __EMSCRIPTEN__
#include "base/emscripten_utils.h"
#endif

using namespace util;

extern bool epilepsyFlashReduction;
extern char runningItemScripts[256];

int32_t DMapEditorLastMaptileUsed = 0;
int32_t switch_type = 0;
bool zqtesting_mode = false;
bool test_mode_auto_restart = false;
static std::string testingqst_name;
bool use_testingst_start = false;
static uint16_t testingqst_dmap = 0;
static uint8_t testingqst_screen = 0;
static uint8_t testingqst_retsqr = 0;
static std::string testingqst_init_data;
static bool replay_debug = false;

extern CConsoleLoggerEx zscript_coloured_console;

static zc_randgen drunk_rng;

void mark_save_dirty(){}

// MSVC fix
#if _MSC_VER >= 1900
FILE _iob[] = { *stdin, *stdout, *stderr };
extern "C" FILE * __cdecl __iob_func(void) { return _iob; }
#endif

#if DEVLEVEL > 0
bool dev_logging = false;
bool dev_debug = false; //UNUSED
bool dev_timestmp = false;
#endif

ZCMUSIC *zcmusic = NULL;
ZCMIXER *zcmixer = NULL;
extern int32_t potion_life, potion_magic;
int32_t colordepth;
int32_t db=0;
int32_t detail_int[10];                                         //temporary holder for things you want to detail
int32_t strike_hint_counter=0;
int32_t strike_hint_timer=0;
int32_t strike_hint = 0;
int32_t slot_arg = 0, slot_arg2 = 0;
int32_t previous_DMap = -1;
CScriptDrawingCommands script_drawing_commands;

using std::string;
using std::pair;

int32_t zq_screen_w = 0, zq_screen_h = 0;
int32_t passive_subscreen_height=56;
int32_t original_playing_field_offset=56;
int32_t playing_field_offset=original_playing_field_offset;
bool show_bottom_8px;
extern int32_t directItemA;
extern int32_t directItemB;
extern int32_t directItemY;
extern int32_t directItemX;
extern int32_t hangcount;

extern bool kb_typing_mode;

bool is_compact = false;

bool standalone_mode=false;
fs::path standalone_quest;
std::string standalone_save_path;
bool disable_save_to_disk=false;

int32_t favorite_combos[MAXFAVORITECOMBOS] = {0};
byte favorite_combo_modes[MAXFAVORITECOMBOS] = {0};

//Prevent restarting during ending sequence from creating a rect clip
int32_t draw_screen_clip_rect_x1=0;
int32_t draw_screen_clip_rect_x2=255;
int32_t draw_screen_clip_rect_y1=0;
int32_t draw_screen_clip_rect_y2=231;

extern int32_t script_hero_cset;

bool trip=false;
extern byte midi_suspended;
extern int32_t paused_midi_pos;

bool doThrottle()
{
#ifdef ALLEGRO_MACOSX
	int toggle_key = KEY_BACKQUOTE;
#else
	int toggle_key = KEY_TILDE;
#endif
	return (Throttlefps ^ (zc_get_system_key(toggle_key)!=0))
		|| (get_qr(qr_NOFASTMODE) && !replay_is_replaying());
}

int32_t onHelp()
{
    return D_O_K;
}
int32_t d_dropdmaplist_proc(int32_t ,DIALOG *,int32_t)
{
    return D_O_K;
}


int32_t curr_tb_page=0;

BITMAP     *framebuf, *menu_bmp, *gui_bmp, *scrollbuf, *scrollbuf_old, *tmp_bmp, *tmp_scr, *screen2,
		   *pricesdisplaybuf, *tb_page[3], *prim_bmp,
		   *script_menu_buf, *f6_menu_buf;
BITMAP* framebuf_no_passive_subscreen;
// The image actually displayed each frame: framebuf after the presentation-only
// transforms in updatescr (wavy distortion, the no-subscreen recentering). Kept
// separate so those transforms never feed back into framebuf, which blocking
// loops (fades, wipes) rely on persisting between frames.
BITMAP* presentbuf;
// Whether framebuf has been composed (draw_screen) since the last present
// (updatescr). Tells captures of "the current screen" whether framebuf holds
// this frame's image or still holds the previous frame's.
bool framebuf_composed_since_present;

// The most recent image of the game screen: this frame's compose if one has
// happened, otherwise the previous frame as displayed. The source for anything
// that captures the screen - menu and subscreen backdrops, warp wipes.
BITMAP* latest_screen_image()
{
	return framebuf_composed_since_present ? framebuf : presentbuf;
}
BITMAP     *zcmouse[NUM_ZCMOUSE];
PALETTE    pal_gui;
byte       *colordata, *trashbuf;
comboclass *combo_class_buf;
item_drop_object    item_drop_sets[MAXITEMDROPSETS];
ZCHEATS    zcheats;
byte       use_cheats;
byte       use_tiles;

bool ewind_restart=false;

BITMAP   *darkscr_bmp = NULL,
         *darkscr_bmp_trans = NULL;
BITMAP *lightbeam_bmp = NULL;
bool lightbeam_present;
word     door_combo_set_count;
word     introclk  = 0, intropos = 0, dmapmsgclk = 0;
word msg_count = 0;
int16_t    lensclk = 0;
int32_t     lensid = 0; // Lens's item id. -1 if lens is off.
// Temporary storage for "has hero interacted with this position recently". Used for slash triggering, wands, hammer pounds, etc.
// No need to have a copy per screen in regions, since hero cannot touch tiles with the same index at the same time.
byte screengrid[22];
byte screengrid_layer[2][22];
bool halt=false;
bool screenscrolling=false;
PALETTE tempbombpal;
bool usebombpal = false;

int32_t readsize = 0, writesize = 0;
bool fake_pack_writing=false;

int32_t sfxdat = 0;

extern int32_t jwin_pal[jcMAX];
int32_t gui_colorset=99;
int32_t fullscreen = 0;
byte console_enabled = 0;
int32_t home_screen,global_frame=0,cur_map=0,dlevel,scrolling_hero_screen=0,scrolling_map=0,scrolling_dmap=0,scrolling_destdmap=-1;
dword light_wave_clk = 0;
bool scrolling_using_new_region_coords;
int32_t cur_screen=0;
int32_t currscr_for_passive_subscr;
direction scrolling_dir;
int32_t newscr_clk=0,cur_dmap=0,fadeclk=-1;
int32_t lastentrance=0,lastentrance_dmap=0,prices[3]= {0},loadside = 0;
ButtonItemData Bwpn, Awpn, Xwpn, Ywpn;
int32_t digi_volume = 0,midi_volume = 0,sfx_volume = 0,emusic_volume = 0,currmidi = -1,whistleclk = 0,pan_style = 0;
int32_t Quit=0;
uint32_t GameFlags=0;
int32_t ss_speed = 0, ss_density = 0, ss_seconds = -1;
bool ss_enable = false;
int32_t hs_startx = 0, hs_starty = 0, hs_xdist = 0, hs_ydist = 0, clockclk = 0;
std::vector<std::pair<int32_t, int32_t>> clock_zoras;
int32_t cheat_goto_dmap=0, cheat_goto_screen=0, currcset = 0, currspal6 = -1, currspal14 = -1;
int32_t gfc = 0, gfc2 = 0, pitx = 0, pity = 0, refill_what = 0, refill_why = 0, heart_beep_timer=0, new_enemy_tile_start=1580;
int32_t nets=1580, magicitem=-1,div_prot_item=-1, magiccastclk = 0, quakeclk=0, wavy=0, castx = 0, casty = 0, df_x = 0, df_y = 0, nl1_x = 0, nl1_y = 0, nl2_x = 0, nl2_y = 0;
int32_t conveyclk=3;
byte newconveyorclk = 0;
bool cheats_execute_goto=false, cheats_execute_light=false;
int32_t checkx = 0, checky = 0;
std::string loadlast;
int32_t skipcont=0;

bool palette_user_tinted = false;

bool show_layers[7] = {true,true,true,true,true,true,true};
     //oveheard combos     //pushblocks
bool show_layer_over=true, show_layer_push=true, show_sprites=true, show_ffcs=true, show_hitboxes=false, show_walkflags=false, show_ff_scripts=false, show_effectflags = false, show_trigger_prox = false, show_trigger_log = false, show_viewport_follow = false;


bool Throttlefps = true, MenuOpen = false, ClickToFreeze=false, Paused=false, Saving=false,
	Advance=false, ShowFPS = true, Showpal=false, disableClickToFreeze=false, SaveDragResize=false,
	DragAspect=false, SaveWinPos=false, scaleForceInteger=false, stretchGame=false;
int ShowGameTime=0;
bool SkipTitle = false;
int32_t Maxfps = 0;
double aspect_ratio = 0.75;
int window_min_width = 320, window_min_height = 240;
bool Playing, ViewingMap, FrameSkip=false, TransLayers = true,clearConsoleOnLoad = true,clearConsoleOnReload = true;
bool GameLoaded = false;
bool __debug=false,debug_enabled = false;
bool refreshpal,blockpath = false,loaded_guys= false,
    drawguys= false,watch= false;
bool freeze_holdup = false, freeze_message = false, freeze_general = false, freeze_ffc = false;
bool BSZ= false;

bool region_is_lit, scrolling_region_is_lit, darkroom, naturaldark;
bool is_any_room_dark;

bool down_control_states[controls::btnLast] = {false};
bool SystemKeys=true,NESquit= false,volkeys= false,boughtsomething=false,
     hookshot_used=false, hookshot_frozen=false,
     pull_hero=false, hs_fix=false, hs_switcher=false,
     cheat_superman=false, gofast=false, didpit=false, heart_beep=true,
     castnext=false, add_df1asparkle= false, add_df1bsparkle= false, add_nl1asparkle= false, add_nl1bsparkle= false, add_nl2asparkle= false, add_nl2bsparkle= false,
     activated_timed_warp=false;
rpos_t hooked_comborpos = rpos_t::None;
int32_t switchhook_cost_item = -1;
int32_t is_conveyor_stunned = 0, is_on_conveyor = 0;
uint16_t hooked_layerbits = 0;
int32_t hooked_undercombos[14] = {0};
solid_object* switching_object = NULL;

byte COOLSCROLL = 0;

int32_t  add_asparkle=0, add_bsparkle=0;
int32_t SnapshotFormat, NameEntryMode, ShowBottomPixels;
byte SnapshotScale;

char   zeldadat_sig[52]={0};
char   fontsdat_sig[52]={0};
int32_t  visited[6]={0};
std::array<std::map<int, byte>, 8> activation_counters;
mapscr* origin_scr;
mapscr special_warp_return_scrs[7];
mapscr* special_warp_return_scr = &special_warp_return_scrs[0];
mapscr* hero_scr;
mapscr* prev_hero_scr;
std::vector<std::shared_ptr<zasm_script>> zasm_scripts;
DebugData zasm_debug_data;
script_data *ffscripts[NUMSCRIPTFFC];
script_data *itemscripts[NUMSCRIPTITEM];
script_data *globalscripts[NUMSCRIPTGLOBAL];
script_data *genericscripts[NUMSCRIPTSGENERIC];
script_data *guyscripts[NUMSCRIPTGUYS];
script_data *lwpnscripts[NUMSCRIPTWEAPONS];
script_data *ewpnscripts[NUMSCRIPTWEAPONS];
script_data *playerscripts[NUMSCRIPTHERO];
script_data *screenscripts[NUMSCRIPTSCREEN];
script_data *dmapscripts[NUMSCRIPTSDMAP];
script_data *itemspritescripts[NUMSCRIPTSITEMSPRITE];
script_data *comboscripts[NUMSCRIPTSCOMBODATA];
script_data *subscreenscripts[NUMSCRIPTSSUBSCREEN];

std::vector<ZScriptArray> globalRAM;
ZScriptArray localRAM[NUM_ZSCRIPT_ARRAYS];
std::map<int32_t,ZScriptArray> objectRAM;
ArrayOwner arrayOwner[NUM_ZSCRIPT_ARRAYS];

bool pending_save_from_save_menu;

//script bitmap drawing
ZScriptDrawingRenderTarget* zscriptDrawingRenderTarget;

void setZScriptVersion(int32_t s_version)
{
    ZScriptVersion::setVersion(s_version);
}

void initZScriptArrayRAM(bool firstplay)
{
    for(int i = 0; i < NUM_ZSCRIPT_ARRAYS; i++)
    {
        localRAM[i].Clear();
        arrayOwner[i].clear();
    }

	if (!firstplay)
		return;

	if (!ZScriptVersion::gc_arrays())
	{
		//leave to global script ~Init to allocate global memory first time round
		game->globalRAM.clear();
		game->globalRAM.resize(getNumGlobalArrays());
	}
}

void initZScriptGlobalRAM()
{
	for (int32_t q = 0; q < NUMSCRIPTGLOBAL; ++q)
	{
		FFCore.reset_script_engine_data(ScriptType::Global, q);
	}
}

void initZScriptGlobalScript(int32_t ID)
{
	FFCore.reset_script_engine_data(ScriptType::Global, ID);
}

dword getNumGlobalArrays()
{
	word scommand, ret = 0;
	auto& init_script = *globalscripts[GLOBAL_SCRIPT_INIT];
	if (!init_script.valid())
		return 0;

	auto& zasm = init_script.zasm_script->zasm;
	uint32_t start_pc = init_script.pc, end_pc = init_script.end_pc;

	for (auto pc = start_pc; pc < end_pc; pc++)
	{
		scommand = zasm[pc].command;
		
		if(scommand == ALLOCATEGMEMV || scommand == ALLOCATEGMEMR)
			ret++;
	}

	return ret;
}

int32_t window_width = 0, window_height = 0;
extern byte pause_in_background;
extern signed char pause_in_background_menu_init;
bool walk_through_walls=false;
bool ignoreSideview=false;
int32_t script_mouse_x;
int32_t script_mouse_y;
int32_t script_mouse_z;
int32_t script_mouse_b;

int32_t cheat = (DEVLEVEL > 1) ? 4 : 0;                         // 0 = none; 1,2,3,4 = cheat level
int32_t maxcheat = (DEVLEVEL > 1) ? 4 : 0;

int32_t mouse_down=0;                                             // used to hold the last reading of 'gui_mouse_b()' status
int32_t idle_count=0, active_count=0;


// quest file data
zquestheader QHeader;
int32_t					msg_strings_size=0;
byte                *quest_file;
dword               quest_map_pos[MAPSCRS*MAXMAPS]={0};

char     *qstpath=NULL;
char     *qstdir=NULL;

// if set, the titlescreen will automatically create a new save with this quest.
std::string load_qstpath;
// if set, no file select is possible for the title screen, and only this quest apply to new saves.
std::string only_qstpath;

volatile int32_t lastfps=0;
volatile int32_t framecnt=0;

bool update_hw_pal = false;
PALETTE* hw_palette = NULL;
void update_hw_screen()
{
	if (is_headless())
	{
		if (update_hw_pal && hw_palette)
		{
			zc_set_palette(*hw_palette);
			update_hw_pal = false;
		}

		zscript_debugger_update();

		extern std::function<void()> test_update;
		if (test_update)
			test_update();

		return;
	}

	framecnt = framecnt + 1;

	zalleg_process_display_events();
	if (update_hw_pal && hw_palette)
	{
		zc_set_palette(*hw_palette);
		update_hw_pal = false;
	}

	// This keeps FPS from going over the configured rate. By default,
	// that's 60 fps, but uses a user-provided valued when ~ is held down.
	// Only makes sense during gameplay, so 60 fps when paused or in system menus.
	bool is_unthrottled = !doThrottle() && !Paused && !is_sys_pal;
	render_timer_start(is_unthrottled ? Maxfps : 60);
	render_timer_wait();

	// When unthrottled, we only want to ship a frame 60 times a second to save on CPU.
	// This also avoid any issue of vsync being enabled that would otherwise limit the
	// unthrottled FPS.
	if (is_unthrottled)
	{
		bool can_skip = !render_fake_vsync_check();
		if (can_skip)
			return;
	}

	render_zc();
	zscript_debugger_update();

	extern std::function<void()> test_update;
	if (test_update)
		test_update();
}

/*
enum { 	SAVESC_BACKGROUND, 		SAVESC_TEXT, 			SAVESC_USETILE, 	
	SAVESC_CURSOR_CSET, 		SAVESC_CUR_SOUND,  		SAVESC_TEXT_CONTINUE_COLOUR, 
	SAVESC_TEXT_SAVE_COLOUR, 	SAVESC_TEXT_RETRY_COLOUR, 	SAVESC_TEXT_CONTINUE_FLASH, 
	SAVESC_TEXT_SAVE_FLASH, 	SAVESC_TEXT_RETRY_FLASH,	SAVESC_MIDI,
	SAVESC_CUR_FLIP, 		    SAVESC_TEXT_DONTSAVE_COLOUR, 	SAVESC_TEXT_SAVEQUIT_COLOUR, 
	SAVESC_TEXT_SAVE2_COLOUR, 	SAVESC_TEXT_QUIT_COLOUR, 	SAVESC_TEXT_DONTSAVE_FLASH,
	SAVESC_TEXT_SAVEQUIT_FLASH,	SAVESC_TEXT_SAVE2_FLASH, 	SAVESC_TEXT_QUIT_FLASH,
	SAVESC_EXTRA1, 			SAVESC_EXTRA2,			SAVESC_EXTRA3,			
	SAVESC_LAST	}; */
#define SAVESC_DEF_TILE 2
int32_t SaveScreenSettings[24] = {
	BLACK, 			WHITE, 			SAVESC_DEF_TILE, 
	1, 			WAV_CHINK,	 	QMisc.colors.msgtext,
	QMisc.colors.msgtext,	QMisc.colors.msgtext,	QMisc.colors.caption,
	QMisc.colors.caption,	QMisc.colors.caption,	-4,
	0, 			QMisc.colors.msgtext, 	QMisc.colors.msgtext, 
	QMisc.colors.msgtext, 	QMisc.colors.msgtext,  	QMisc.colors.caption,
	QMisc.colors.caption,	QMisc.colors.caption,	QMisc.colors.caption,
	0, 			0, 			0 }; //BG, Text, Cursor CSet, Sound, UseTile, Misc
char SaveScreenText[7][32]={"CONTINUE", "SAVE AND QUIT", "QUIT WITHOUT SAVING", "DON'T SAVE", "SAVE AND QUIT", "SAVE", "QUIT" };

void ResetSaveScreenSettings()
{
	SaveScreenSettings[SAVESC_TEXT_CONTINUE_COLOUR] = QMisc.colors.msgtext; 
	SaveScreenSettings[SAVESC_TEXT_SAVE_COLOUR] = QMisc.colors.msgtext; 
	SaveScreenSettings[SAVESC_TEXT_RETRY_COLOUR] = QMisc.colors.msgtext; 
	SaveScreenSettings[SAVESC_TEXT_CONTINUE_FLASH] = QMisc.colors.caption; 
	SaveScreenSettings[SAVESC_TEXT_SAVE_FLASH] = QMisc.colors.caption; 
	SaveScreenSettings[SAVESC_TEXT_RETRY_FLASH] = QMisc.colors.caption;
	SaveScreenSettings[SAVESC_MIDI] = -4;
	//SaveScreenSettings[SAVESC_BACKGROUND] = BLACK;
	SaveScreenSettings[SAVESC_BACKGROUND] = 0; //Isle of Rebirth changed the game over background by changing color 0 of the palette; this needs to be respected!
	SaveScreenSettings[SAVESC_TEXT] = QMisc.colors.msgtext;
	SaveScreenSettings[SAVESC_USETILE] = SAVESC_DEF_TILE;
	SaveScreenSettings[SAVESC_CURSOR_CSET] = 1;
	SaveScreenSettings[SAVESC_CUR_SOUND] =  WAV_CHINK;
	SaveScreenSettings[SAVESC_CUR_FLIP] = 0;
	SaveScreenSettings[SAVESC_TEXT_DONTSAVE_COLOUR] = QMisc.colors.msgtext;
	SaveScreenSettings[SAVESC_TEXT_SAVEQUIT_COLOUR] = QMisc.colors.msgtext;
	SaveScreenSettings[SAVESC_TEXT_SAVE2_COLOUR] = QMisc.colors.msgtext;
	SaveScreenSettings[SAVESC_TEXT_QUIT_COLOUR] = QMisc.colors.msgtext;
	SaveScreenSettings[SAVESC_TEXT_DONTSAVE_FLASH] = QMisc.colors.caption;
	SaveScreenSettings[SAVESC_TEXT_SAVEQUIT_FLASH] = QMisc.colors.caption;
	SaveScreenSettings[SAVESC_TEXT_SAVE2_FLASH] = QMisc.colors.caption;
	SaveScreenSettings[SAVESC_TEXT_QUIT_FLASH] = QMisc.colors.caption;
	SaveScreenSettings[SAVESC_EXTRA1] = 0;
	SaveScreenSettings[SAVESC_EXTRA2] = 0;
	SaveScreenSettings[SAVESC_EXTRA3] = 0;
}

void SetSaveScreenSetting(int32_t indx, int32_t value)
{
	switch(indx)
	{
		case SAVESC_BACKGROUND:
			SaveScreenSettings[SAVESC_BACKGROUND] = vbound(value,0,255);
			break;
		case SAVESC_TEXT:
			SaveScreenSettings[SAVESC_TEXT] = vbound(value,0,255);
			break;
		case SAVESC_USETILE:
			SaveScreenSettings[SAVESC_USETILE] = vbound(value,0,NEWMAXTILES);
			break; 
		case SAVESC_CURSOR_CSET:
			SaveScreenSettings[SAVESC_CURSOR_CSET] = vbound(value,0,14);
			break;
		case SAVESC_CUR_SOUND:
			SaveScreenSettings[SAVESC_CUR_SOUND] = vbound(value,0,255); //MAX_SOUNDS
			break;
		case SAVESC_TEXT_CONTINUE_COLOUR:
			SaveScreenSettings[SAVESC_TEXT_CONTINUE_COLOUR] = vbound(value,0,255);
			break;
		case SAVESC_TEXT_SAVE_COLOUR:
			SaveScreenSettings[SAVESC_TEXT_SAVE_COLOUR] = vbound(value,0,255);
			break;
		case SAVESC_TEXT_RETRY_COLOUR:
			SaveScreenSettings[SAVESC_TEXT_RETRY_COLOUR] = vbound(value,0,255);
			break;
		case SAVESC_TEXT_CONTINUE_FLASH:
			SaveScreenSettings[SAVESC_TEXT_CONTINUE_FLASH] = vbound(value,0,255);
			break;
		case SAVESC_TEXT_SAVE_FLASH:
			SaveScreenSettings[SAVESC_TEXT_SAVE_FLASH] = vbound(value,0,255);
			break;
		case SAVESC_TEXT_RETRY_FLASH:
			SaveScreenSettings[SAVESC_TEXT_RETRY_FLASH] = vbound(value,0,255);
			break;
		case SAVESC_MIDI:
			SaveScreenSettings[SAVESC_MIDI] = vbound(value,0,255);
			break;
		case SAVESC_CUR_FLIP:
			SaveScreenSettings[SAVESC_CUR_FLIP] = vbound(value,0,3);
			break;
		case SAVESC_TEXT_DONTSAVE_COLOUR:
			SaveScreenSettings[SAVESC_TEXT_DONTSAVE_COLOUR] = vbound(value,0,255);
			break;
		case SAVESC_TEXT_SAVEQUIT_COLOUR:
			SaveScreenSettings[SAVESC_TEXT_SAVEQUIT_COLOUR] = vbound(value,0,255);
			break;
		case SAVESC_TEXT_SAVE2_COLOUR:
			SaveScreenSettings[SAVESC_TEXT_SAVE2_COLOUR] = vbound(value,0,255);
			break;
		case SAVESC_TEXT_QUIT_COLOUR:
			SaveScreenSettings[SAVESC_TEXT_QUIT_COLOUR] = vbound(value,0,255);
			break;
		case SAVESC_TEXT_DONTSAVE_FLASH:
			SaveScreenSettings[SAVESC_TEXT_DONTSAVE_FLASH] = vbound(value,0,255);
			break;
		case SAVESC_TEXT_SAVEQUIT_FLASH:
			SaveScreenSettings[SAVESC_TEXT_SAVEQUIT_FLASH] = vbound(value,0,255);
			break;
		case SAVESC_TEXT_SAVE2_FLASH:
			SaveScreenSettings[SAVESC_TEXT_SAVE2_FLASH] = vbound(value,0,255);
			break;
		case SAVESC_TEXT_QUIT_FLASH:
			SaveScreenSettings[SAVESC_TEXT_QUIT_FLASH] = vbound(value,0,255);
			break;
		default: break;
	}
}


void ChangeSubscreenText(int32_t index, const char *f)
{
	index = vbound(index, 0, SAVESC_END-1);
	strncpy(SaveScreenText[index], f, 31);
	SaveScreenText[index][31]='\0';
}


const int8_t startguy[8] = {-13,-13,-13,-14,-15,-18,-21,-40};
const int8_t gambledat[12*6] =
{
    20,-10,-10, 20,-10,-10, 20,-40,-10, 20,-10,-40,
    50,-10,-10, 50,-10,-10, 50,-40,-10, 50,-10,-40,
    -10,20,-10, -10,20,-10, -40,20,-10, -10,20,-40,
    -10,50,-10, -10,50,-10, -40,50,-10, -10,50,-40,
    -10,-10,20, -10,-10,20, -10,-40,20, -40,-10,20,
    -10,-10,50, -10,-10,50, -10,-40,50, -40,-10,50
};
const byte stx[4][9] =
{
    { 48, 80, 80, 96,112,144,160,160,192},
    { 48, 80, 80, 96,128,144,160,160,192},
    { 80, 80,128,128,160,160,192,192,208},
    { 32, 48, 48, 80, 80,112,112,160,160}
};
const byte sty[4][9] =
{
    {112, 64,128, 96, 80, 96, 64,128,112},
    { 48, 32, 96, 64, 80, 64, 32, 96, 48},
    { 32,128, 64, 96, 64, 96, 48,112, 80},
    { 80, 48,112, 64, 96, 64, 96, 32,128}
};

const byte ten_rupies_x[10] = {120,112,128,96,112,128,144,112,128,120};
const byte ten_rupies_y[10] = {49,65,65,81,81,81,81,97,97,113};

zctune tunes[MAXMIDIS] =
{
	// title                  s   ls   le   l   vol
	{ "Engine - Dungeon",     0,  -1,  -1,  1,  176 },
	{ "Engine - Ending",      0, 129, 225,  1,  160 },
	{ "Engine - Game Over",   0,  -1,  -1,  1,  224 },
	{ "Engine - Level 9",     0,  -1,  -1,  1,  255 },
	{ "Engine - Overworld",   0,  17,  -1,  1,  208 },
	{ "Engine - Title",       0,  -1,  -1,  0,  168 },
	{ "Engine - Triforce",    0,  -1,  -1,  0,  168 },
};

void clearmsgnext(int32_t str)
{
	MsgStrings[str].nextstring = 0;
}

void dointro()
{
    if(game->visited[cur_dmap]!=1 || (DMaps[cur_dmap].flags&dmfALWAYSMSG)!=0)
    {
		if(get_qr(qr_OLD_DMAP_INTRO_STRINGS))
		{
			dmapmsgclk = 0;
			game->visited[cur_dmap] = 1;
			introclk = intropos = 0;
		}
		else
		{
			if(DMaps[cur_dmap].intro_string_id)
				msgstr::do_new(hero_scr, DMaps[cur_dmap].intro_string_id);
			game->visited[cur_dmap] = 1;
		}
    }
    else
    {
        introclk=intropos=72;
    }
}

bool bad_version(int32_t version)
{
    // minimum zquest version allowed for any quest file
    if(version < 0x183)
        return true;
        
    return false;
}

extern char *guy_string[];

bool get_debug()
{
    //return false; //remove later
    return __debug;
}

void set_debug(bool d)
{
    __debug=d;
    return;
}

void hit_close_button()
{
    close_button_quit=true;
    return;
}



// Yay, more extern globals.
extern ScriptType curScriptType;
extern word curScriptNum;

static void Z_eventlog_v(const char *format, va_list ap)
{
	char buf[2048];
	vsnprintf(buf, 2048, format, ap);
	al_trace("%s",buf);

	if ( console_enabled ) {zscript_coloured_console.cprintf((CConsoleLoggerEx::COLOR_GREEN | CConsoleLoggerEx::COLOR_RED | CConsoleLoggerEx::COLOR_INTENSITY | 
		CConsoleLoggerEx::COLOR_BACKGROUND_BLACK),"%s",buf); }
}

void Z_eventlog(const char *format,...)
{
	if (!Playing)
		return;

    if(get_qr(qr_LOG) || DEVLEVEL > 0)
    {
        va_list ap;
        va_start(ap, format);
        Z_eventlog_v(format, ap);
        va_end(ap);
    }
}

void Z_eventlog_force(const char *format,...)
{
	va_list ap;
	va_start(ap, format);
	Z_eventlog_v(format, ap);
	va_end(ap);
}

// TODO: callers should always end with a newline otherwise the log will render poorly in the console / allegro.log.
// Should instead add a \n here and remove from all callers. Same for Z_scripterrlog_force_trace. Probably Z_eventlog too.
void Z_scripterrlog(const char * const format,...)
{
	char buf[2048];

	va_list ap;
	va_start(ap, format);
	vsnprintf(buf, 2048, format, ap);
	va_end(ap);

	if (script_is_within_debugger_vm)
	{
		if (auto debugger = zscript_debugger_get_if_open())
			debugger->AddConsoleMessage(buf);
		return;
	}

	zscript_debugger_on_error();
	FFCore.handle_trace(buf, true);
}

// TODO: remove if Z_scripterrlog ever is changed to ignore qr_SCRIPTERRLOG, at least for allegro.log.
// Use this for logs that are too important to not show somewhere.
void Z_scripterrlog_force_trace(const char * const format,...)
{
	char buf[2048];

	zscript_debugger_on_error();

	if(get_qr(qr_SCRIPTERRLOG) || DEVLEVEL > 0)
	{
		FFCore.PrintTracePrefix(true);
		
		va_list ap;
		va_start(ap, format);
		vsnprintf(buf, 2048, format, ap);
		va_end(ap);
		al_trace("%s",buf);
		if (replay_is_recording() && replay_get_meta_bool("script_trace"))
			replay_step_comment(fmt::format("error: {}", buf));
		
		if ( console_enabled ) 
		{
			zscript_coloured_console.cprintf((CConsoleLoggerEx::COLOR_RED | CConsoleLoggerEx::COLOR_INTENSITY | 
				CConsoleLoggerEx::COLOR_BACKGROUND_BLACK),"%s",buf);
		}
	}
	else
	{
		va_list ap;
		va_start(ap, format);
		vsnprintf(buf, 2048, format, ap);
		va_end(ap);
		al_trace("%s",buf);
		if (replay_is_recording() && replay_get_meta_bool("script_trace"))
			replay_step_comment(fmt::format("error: {}", buf));
	}
}

#include "sprite.h"
movingblock mblock2;
portal mirror_portal;

sprite_list  guys, items, Ewpns, Lwpns, chainlinks, decorations, portals;

#include "hero_tiles.h"
#include "zc/hero.h"

#include "zc/maps.h"
#include "subscr.h"
#include "zc/guys.h"

#include "zc/title.h"
#include "zc/ending.h"

#include "zc/zc_sys.h"

void ALLOFF(bool messagesToo, bool decorationsToo, bool force)
{
    if(messagesToo)
    {
        msgstr::clear_display_bmps();
    }
    
    clear_bitmap(pricesdisplaybuf);
    set_clip_state(pricesdisplaybuf, 1);
    
    if(items.idCount(iPile))
    {
        loadlvlpal(DMaps[cur_dmap].color);
    }
    
    items.clear(force);
    guys.clear(force);
    Lwpns.clear(force);
    Ewpns.clear(force);
    chainlinks.clear(force);
	mirror_portal.clear();
	portals.clear(force);
    clearScriptHelperData();
    
    if(decorationsToo)
        decorations.clear(force);
        
    particles.clear();
    
    if(Hero.getDivineProtectionShieldClk())
    {
        Hero.setDivineProtectionShieldClk(Hero.getDivineProtectionShieldClk());
    }
    
    Hero.resetflags(false);
    Hero.reset_hookshot();
    msgstr::linked_clk = 0;
    add_asparkle=0;
    add_bsparkle=0;
    add_df1asparkle=false;
    add_df1bsparkle=false;
    add_nl1asparkle=false;
    add_nl1bsparkle=false;
    add_nl2asparkle=false;
    add_nl2bsparkle=false;
    mblock2.clk=0;
    msgstr::dismiss();
    fadeclk=-1;
    introclk=intropos=72;
    
    lensclk = 0;
    lensid=-1;
    drawguys=true;
    
    if(watch && !cheat_superman)
    {
        Hero.setClock(false);
    }

    if (origin_scr) for_every_base_screen_in_region([&](mapscr* scr, unsigned int, unsigned int) {
        get_screen_state(scr->screen).loaded_enemies = false;
    });

    watch=loaded_guys=blockpath=false;
	freeze_holdup = false;
    maze_state = {};
    stop_sfx(WAV_BRANG);
    
	activation_counters.fill({});

    reset_side_load_states();
	mblock2.clear();
    fairy_cnt=0;
    
    if(usebombpal)
    {
        memcpy(RAMpal, tempbombpal, PAL_SIZE*sizeof(RGB));
        refreshpal=true;
        usebombpal=false;
    }

	clear_camera_effect();
}
zfix  HeroX()
{
    return Hero.getX();
}
zfix  HeroY()
{
    return Hero.getY();
}
zfix  HeroZ()
{
    return Hero.getZ();
}
zfix  HeroFakeZ()
{
    return Hero.getFakeZ();
}
int32_t  HeroHClk()
{
    return Hero.getHClk();
}
int32_t  HeroAction()
{
    return Hero.getAction();
}
bool  HeroInOutgoingWhistleWarp()
{
	return Hero.getAction() == inwind && Hero.whirlwind == 0;
}
bool  HeroInWhistleWarp()
{
	return Hero.getAction() == inwind;
}
int32_t  HeroCharged()
{
    return Hero.isCharged();
}
int32_t  HeroDivineProtectionShieldClk()
{
    return Hero.getDivineProtectionShieldClk();
}
int32_t  HeroHoverClk()
{
    return Hero.getHoverClk();
}
int32_t  HeroSwordClk()
{
    return Hero.getSwordClk();
}
int32_t  HeroItemClk()
{
    return Hero.getItemClk();
}
int32_t  HeroShieldClk()
{
	return Hero.getShieldClk();
}
void setSwordClk(int32_t newclk)
{
    Hero.setSwordClk(newclk);
}
void setItemClk(int32_t newclk)
{
    Hero.setItemClk(newclk);
}
void setShieldClk(int32_t newclk)
{
	Hero.setShieldClk(newclk);
}
bool HeroIsJinxed()
{
	return (HeroSwordClk() || HeroItemClk() || HeroShieldClk());
}
int32_t  HeroLStep()
{
    return Hero.getLStep();
}

void HeroCheckItems(int32_t index)
{
    Hero.checkitems(index);
}
int HeroIsInvisible()
{
    return Hero.invis_timer;
}
zfix  GuyX(int32_t j)
{
    return guys.getX(j);
}
zfix  GuyY(int32_t j)
{
    return guys.getY(j);
}
int32_t  GuyID(int32_t j)
{
    return guys.getID(j);
}
int32_t  GuyMisc(int32_t j)
{
    return guys.getMisc(j);
}
bool  GuySuperman(int32_t j)
{
    if((j>=guys.Count())||(j<0))
    {
        return true;
    }
    
    return ((enemy*)guys.spr(j))->superman !=0;
}

int32_t  GuyCount()
{
    return guys.Count();
}
void StunGuy(int32_t j,int32_t stun)
{
    if(stun<=0) return;
    
    if(((enemy*)guys.spr(j))->z==0 && ((enemy*)guys.spr(j))->fakez==0 && canfall(((enemy*)guys.spr(j))->id))
    {
        ((enemy*)guys.spr(j))->stunclk=zc_min(360,stun*4);
        ((enemy*)guys.spr(j))->fall=-zc_min(FEATHERJUMP,(stun*8)+zc_oldrand()%5);
    }
    else if(((enemy*)guys.spr(j))->z==0 && ((enemy*)guys.spr(j))->fakez==0 && ((enemy*)guys.spr(j))->type == eeLEV && get_qr(qr_QUAKE_STUNS_LEEVERS))
    {
        ((enemy*)guys.spr(j))->stunclk=zc_min(360,stun*4);
    }
}

zfix HeroModifiedX()
{
    return Hero.getModifiedX();
}
zfix HeroModifiedY()
{
    return Hero.getModifiedY();
}
int32_t HeroDir()
{
    return Hero.getDir();
}
void add_grenade(int32_t wx, int32_t wy, int32_t wz, int32_t size, int32_t parentid)
{
    // TODO(crash): check that .add succeeds.
    if(size)
    {
        Lwpns.add(new weapon((zfix)wx,(zfix)wy,(zfix)wz,wSBomb,0,16*game->get_hero_dmgmult(),HeroDir(),
                             -1, parentid));
        Lwpns.spr(Lwpns.Count()-1)->id=wSBomb;
    }
    else
    {
        Lwpns.add(new weapon((zfix)wx,(zfix)wy,(zfix)wz,wBomb,0,4*game->get_hero_dmgmult(),HeroDir(),
                             -1, parentid));
        Lwpns.spr(Lwpns.Count()-1)->id=wBomb;
    }
    
    Lwpns.spr(Lwpns.Count()-1)->clk=48;
    Lwpns.spr(Lwpns.Count()-1)->misc=50;
}

zfix distance(int32_t x1, int32_t y1, int32_t x2, int32_t y2)

{
    return (zfix)sqrt(zc::math::Pow((double)abs(x1-x2),2)+zc::math::Pow((double)abs(y1-y2),2));
}

bool getClock()
{
    return Hero.getClock();
}
void setClock(bool state)
{
    Hero.setClock(state);
}
void CatchBrang()
{
    Hero.Catch();
}

int8_t smart_vercmp(char const* a, char const* b)
{
	// TODO: Attempting to make this not overflow given version
	// string data may not be null terminated.
	// I did my best here with the first two loops, but I can't understand the
	// rest of this function to know if there is still a problem.
	// Should probably rewrite this to use regular std::string splitting.
	int VERSION_LEN = 9;

	for(int q = 0; q < VERSION_LEN && a[q]; ++q)
	{
		if((a[q] >= '0' && a[q] <= '9') || a[q] == '.')
			continue;
		return strcmp(a, b);
	}
	for(int q = 0; q < VERSION_LEN && b[q]; ++q)
	{
		if((b[q] >= '0' && b[q] <= '9') || b[q] == '.')
			continue;
		return strcmp(a, b);
	}
	char *cpya = (char*)malloc(strlen(a)+1), *cpyb = (char*)malloc(strlen(b)+1);
	strcpy(cpya, a); strcpy(cpyb, b);
	char *ptra = cpya, *ptrb = cpyb, *tmpa = cpya, *tmpb = cpyb;
	std::vector<int32_t> avec, bvec;
	while(*(ptra++))
	{
		if(*ptra == '.')
		{
			*ptra = 0;
			avec.push_back(atoi(tmpa));
			tmpa = ++ptra;
			if(!*ptra) break;
		}
		if(!*ptra)
		{
			avec.push_back(atoi(tmpa));
			break;
		}
	}
	while(*(ptrb++))
	{
		if(*ptrb == '.')
		{
			*ptrb = 0;
			bvec.push_back(atoi(tmpb));
			tmpb = ++ptrb;
			if(!*ptrb) break;
		}
		if(!*ptrb)
		{
			avec.push_back(atoi(tmpb));
			break;
		}
	}
	free(cpya); free(cpyb);
	while(avec.size() < bvec.size())
		avec.push_back(0);
	while(bvec.size() < avec.size())
		bvec.push_back(0);
	for(uint32_t q = 0; q < avec.size(); ++q)
	{
		if(avec.at(q) < bvec.at(q))
			return -1;
		if(avec.at(q) > bvec.at(q))
			return 1;
	}
	return 0;
}

int32_t load_quest(gamedata *g, bool report, byte printmetadata)
{
	zscript_debugger_clear();

	chop_path(qstpath);
	int32_t ret = 0;
	int32_t qst_num = g->get_quest();

	// In standalone mode, play the quest given on the command line, even if the save
	// file recorded a different path for it (the quest was moved, or a sandbox like
	// Flatpak handed it over from a different location last time).
	if (standalone_mode && !standalone_quest.empty())
		g->header.qstpath = standalone_quest.string();

	if (g->header.qstpath.empty() && !qst_num)
	{
		bool chose = prompt_for_quest_path("");
		if (chose)
			g->header.qstpath = qstpath;
		else
			return qe_cancel;
	}

	if (!qst_num)
	{
		qst_num = 0xFF;
		g->set_quest(qst_num);
	}

	if (g->header.qstpath.empty() && qst_num)
	{
		return qe_no_qst;
	}

	if (!g->header.qstpath.empty())
	{
		std::string saved_qstpath = g->get_qstpath();
		if (util::is_relative_path(saved_qstpath))
		{
			auto qstpath_fs = fs::path(qstdir) / fs::path(saved_qstpath);
			snprintf(qstpath, 2048, "%s", qstpath_fs.string().c_str());
		}
		else
		{
			snprintf(qstpath, 2048, "%s", saved_qstpath.c_str());
		}

		// The saved path may have been written by a different installation, or even on a
		// different platform, so if it doesn't resolve just search for the quest by
		// dropping leading directories one at a time, trying each suffix both in the
		// quest directory and as-is (which resolves relative to the current directory) -
		// and failing that, by looking for the file name anywhere under the quest
		// directory. This lets save files keep working when quests (or entire folders of
		// them) get moved around.
		if (!util::file_exists(qstpath))
		{
			Z_error("File not found \"%s\". Searching...\n", qstpath);

			bool found = false;
			// `stored` is the form the path takes in the save file, where relative
			// paths resolve against the quest directory. On a hit, update the
			// save's recorded path so the search isn't needed again.
			auto try_path = [&](const std::string& candidate, const std::string& stored) {
				if (util::file_exists(candidate))
				{
					snprintf(qstpath, 2048, "%s", candidate.c_str());
					g->header.qstpath = stored;
					Z_error("Set quest path to \"%s\".\n", qstpath);
					found = true;
				}
				return found;
			};

			std::string search = saved_qstpath;
			while (!found)
			{
				if (try_path((fs::path(qstdir) / fs::path(search)).string(), search))
					break;
				if (try_path(search, (fs::current_path() / fs::path(search)).string()))
					break;

				size_t sep = search.find_first_of("/\\");
				if (sep == std::string::npos)
					break;

				search = search.substr(sep + 1);
			}

			// Last resort: walk the quest directory looking for the quest by its file
			// name, or by the file contents recorded in the save. A content match wins
			// over a name match: the file may have been renamed, and a different quest
			// could share its name. Only files of exactly the recorded size are hashed,
			// so the walk stays cheap.
			if (!found)
			{
				Z_error("Searching quest folder \"%s\" by file name and contents.\n", qstdir);

				std::string filename = fs::path(saved_qstpath).filename().string();
				bool has_hash = !g->header.qst_hash.empty();
				fs::path name_match, hash_match;

				auto matches_hash = [&](const fs::path& path) {
					auto md5sum = util::md5_file(path);
					return md5sum &&
						util::make_hex_string(md5sum->begin(), md5sum->end()) == g->header.qst_hash;
				};

				std::error_code ec;
				auto it = fs::recursive_directory_iterator(qstdir,
					fs::directory_options::skip_permission_denied, ec);
				for (auto end = fs::end(it); !ec && it != end; it.increment(ec))
				{
					if (!it->is_regular_file(ec))
						continue;

					if (has_hash && it->file_size(ec) == g->header.qst_file_size &&
						matches_hash(it->path()))
					{
						hash_match = it->path();
						break;
					}

					if (name_match.empty() && !filename.empty() && it->path().filename() == filename)
						name_match = it->path();
				}

				if (!hash_match.empty())
					Z_error("Found a quest file with matching contents.\n");
				else if (!name_match.empty())
					Z_error("Found a quest file with a matching file name.\n");

				fs::path match = !hash_match.empty() ? hash_match : name_match;
				if (!match.empty())
					try_path(match.string(), match.lexically_relative(qstdir).string());
			}
		}
	}

	if (replay_is_active() && !testingqst_name.empty())
	{
		snprintf(qstpath, 2048, "%s", testingqst_name.c_str());
	}
	
	if(!util::file_exists(qstpath)) ret = qe_notfound;
	
	if(!ret)
	{
		//setPackfilePassword(datapwd);
		byte skip_flags[4];
		
		for(int32_t i=0; i<4; ++i)
		{
			skip_flags[i]=0;
		}
		
		ret = loadquest(qstpath,&QHeader,&QMisc,tunes+ZC_MIDI_COUNT,false,skip_flags,printmetadata,report,qst_num);

		if (!ret)
		{
			// Record the quest file's content identity, so the save file can find it
			// again even if it gets renamed.
			std::string hash = QHeader.hash();
			std::error_code ec;
			auto size = fs::file_size(qstpath, ec);
			if (!hash.empty() && !ec)
			{
				g->header.qst_hash = hash;
				g->header.qst_file_size = (dword)size;
			}
		}

		const char* title = g->header.title.c_str();
		if(!title[0] || g->get_hasplayed() == 0)
		{
			g->header.title = QHeader.title;
			strncpy(g->version,QHeader.version,sizeof(g->version));
		}
		else
		{
			if(!ret && strncmp(title,QHeader.title,sizeof(QHeader.title)))
			{
				ret = qe_match;
			}
		}
		
		if(QHeader.minver[0])
		{
			if(smart_vercmp(g->version,QHeader.minver) < 0)
				ret = qe_minver;
		}
	}
	if(ret && report)
	{
		if (is_ci())
		{
			abort();
		}

		std::ostringstream oss;
		if(ret == qe_no_qst)
		{
			oss << qst_error[ret] << ". Press the 'A' button twice to select a custom quest.";
		}
		else
		{
			oss << "Error loading " << util::find_filename(qstpath)
				<< ":\n" << qst_error[ret] << "\n" << qstpath;
		}

		if (is_headless())
		{
			Z_error("File Error: %s\n", oss.str().c_str());
		}
		else
		{
			enter_sys_pal();
			InfoDialog("File Error",oss.str()).show();
			exit_sys_pal();
		}

		if(standalone_mode)
		{
			abort();
		}
	}

	return ret;
}

std::string create_replay_path_for_save(const gamedata_header& header)
{
	fs::path replay_file_dir = zc_get_config("zeldadx", "replay_file_dir", "replays/");
	fs::create_directory(replay_file_dir);
	std::string qst_name = !header.title.empty() ? header.title : util::find_filename(qstpath);
	std::string filename_prefix = fmt::format("{}-{}", qst_name, header.name);
	sanitize(filename_prefix);
	return create_new_file_path(replay_file_dir, filename_prefix, REPLAY_EXTENSION).string();
}

void init_dmap()
{
    // readjust disabled items; could also do dmap-specific scripts here
	game->items_off = DMaps[cur_dmap].disabled_items;
    
    flushItemCache();
    // also update subscreens
    update_subscreens();
    verifyBothWeapons();
    
    return;
}

// The life the hero has after continuing. Never 0, as that would just kill
// the hero again immediately.
static int get_continue_life()
{
	int maxlife = game->get_maxlife();
	int hp_per_heart = game->get_hp_per_heart();
	int life;
	if(game->get_cont_percent())
	{
		life = maxlife*game->get_cont_hearts()/100;
		// Round down to whole hearts, but not below one heart.
		if(maxlife%hp_per_heart==0)
			life = std::max(life - life%hp_per_heart, hp_per_heart);
	}
	else life = game->get_cont_hearts();
	return std::max(life, 1);
}

// Sets globals to their default values.
void init_game_vars(bool is_cont_game = false)
{
	new_subscreen_map = new_subscreen_active = new_subscreen_passive = new_subscreen_overlay = nullptr;
	subscreen_open = false;

	// There are many replay tests that were made when these globals were not being reset
	// on continue. Let's not break them.
	if (is_cont_game && !(replay_version_check(32) || replay_get_meta_str("qst") == "grassland_attack.qst"))
		return;

	origin_scr = nullptr;
	hero_scr = nullptr;
	prev_hero_scr = nullptr;

	Hero.unfreeze();
	Hero.reset_hookshot();
	Hero.reset_ladder();
	// Most of the above Hero function calls are redundant, but some do set global variables that HeroClass::init wouldn't.
	Hero.init();
	// Not reset by any of the above. A previous in-process game's leftover value is read by
	// walkability checks on the first gameplay frame before it's recomputed, nudging hero
	// movement (and rng-desyncing). Not reset in HeroClass::init() because init() also runs
	// on continue/level-restart, where a reset would desync already-recorded replays.
	Hero.climb_cover_x = 0;
	Hero.climb_cover_y = 0;

	if (!is_cont_game)
	{
		// Don't reset cheats on continue.
		cheat=0;
		show_layers[0]=show_layers[1]=show_layers[2]=show_layers[3]=show_layers[4]=show_layers[5]=show_layers[6]=true;
		show_layer_over=show_layer_push=show_sprites=show_ffcs=true;
		cheat_superman=cheats_execute_light=cheats_execute_goto=show_walkflags=show_effectflags=show_ff_scripts=show_hitboxes=show_trigger_prox=show_trigger_log=show_viewport_follow=gofast=false;

		// The mirror portal outlives every other sprite, so it must not keep a uid that is about
		// to be handed out again.
		mirror_portal.takeUID();
		sprite::reset_uid_counter();
		ResetSaveScreenSettings();
		FFCore.shutdown();
		HeroClass::reset_step_statics();
		Hero.swordclk = 0;
		ALLOFF(true,true,true);
	}

	// Various things use the global_frame counter to do random stuff (ex: runDrunkRNG).
	// We only bother setting it to 0 here so that recordings will play back the
	// same way, even if manually started in the ZC UI.
	global_frame = 0;

	viewport_mode = ViewportMode::CenterAndBound;
	clear_camera_effect();
	screenscrolling = false;
	scrolling_using_new_region_coords = false;
	for (int i = 0; i < sstMAX; i++)
		new_sub_indexes[i] = -1;
	loadside = 0;
	view_map_show_mode = 3;
	for ( int32_t q = 0; q < 256; q++ ) runningItemScripts[q] = 0; //Clear scripts that were running before. 
	draw_screen_clip_rect_x1=0;
	draw_screen_clip_rect_x2=255;
	draw_screen_clip_rect_y1=0;
	draw_screen_clip_rect_y2=231;	
	screenscrolling = false;
	scrolling_hero_screen = 0;
	scrolling_map = 0;
	scrolling_dmap = 0;
	scrolling_region = {};
	skipcont = 0;
	isUserTinted(false);
	mblock2.clear();
	clear_screen_states();
	add_asparkle=0;
	add_bsparkle=0;
	add_df1asparkle=false;
	add_df1bsparkle=false;
	add_nl1asparkle=false;
	add_nl1bsparkle=false;
	add_nl2asparkle=false;
	add_nl2bsparkle=false;
	boughtsomething = false;
	castnext = false;
	clock_zoras.clear();
	hooked_comborpos = rpos_t::None;
	hooked_layerbits = 0;
	conveyclk = 3;
	newconveyorclk = 0;
	hookshot_frozen = false;
	hookshot_used = false;
	hs_fix = false;
	hs_switcher = false;
	is_conveyor_stunned = 0;
	is_on_conveyor = 0;
	pull_hero = false;
	switchhook_cost_item = -1;
	wavy=quakeclk=0;
	if (zscriptDrawingRenderTarget) zscriptDrawingRenderTarget->SetCurrentRenderTarget(-1);
	Hero.scripttile = -1;
	Hero.scriptflip = -1;
	Hero.old_script_tile = 0;
	Hero.old_script_flip = -1;
	script_hero_cset = -1;
	region_is_lit=darkroom=naturaldark=false;
	Bwpn = Awpn = Xwpn = Ywpn = {};
	FFCore.kb_typing_mode = false;
	activated_timed_warp=false;
	light_wave_clk = 0;
	clockclk=0;
	fadeclk=-1;
	whistleclk=-1;
	newscr_clk=0;
	subscr_item_clk=0;
	wavy=quakeclk=0;
	show_subscreen_dmap_dots=true;
	show_subscreen_items=true;
	show_subscreen_numbers=true;
	show_subscreen_life=true;
	maps_init_game_vars();
	guys_init_game_vars();
	combos_init_game_vars();
	reset_lens_hints();
	for(int32_t i=0; i<6; i++)
	{
		visited[i]=-1;
	}
	pending_save_from_save_menu = false;

	GameFlags = 0;
	Playing = true;
	Paused = false;
	db = 0;
	idle_count = 0;
	active_count = 0;
	strike_hint_counter = 0;
	strike_hint_timer = 0;
	strike_hint = 0;
	black_opening_count = 0;
	black_fade_hold = false;
	introclk = intropos = 0;
	drawguys = true;
	lensclk = 0;
	lensid = -1;
	potion_life = 0;
	potion_magic = 0;
	repaircharge = 0;
	adjustmagic = false;
	learnslash = false;
	wallm_load_clk = 0;
	vhead = 0;

	watch = loaded_guys = blockpath = false;
	freeze_holdup = false;
	fairy_cnt = 0;
	didpit = false;
	onload_gswitch_timers();
	refresh_subscr_buttonitems();
	kill_subscr_items();
	msgstr::init_string_vars();
}

int32_t init_game()
{
	frame_timings_init(get_flag_bool("-frame-timings").value_or(false));
	script_timings_init(get_flag_bool("-script-timings").value_or(false));

	if (saves_current_selection() == -1)
		Z_error_fatal("Failed to load save: init_game\n");
	if (auto r = saves_select(saves_current_selection()); !r)
		Z_error_fatal("Failed to load save slot: %s\n", r.error().c_str());

	if(clearConsoleOnLoad)
		clearConsole();
	GameLoaded = true;
	init_game_vars();

	bool firstplay = (game->get_hasplayed() == 0);

	// The following code is the setup for recording a save file, enabled via "replay_new_saves" config.
	// It allows users to start a recording on a new quest, or to continue a recording on an existing quest.
	// This block runs _only_ for recordings associated with a save file. See `-replay` above for how recordings
	// are handled for `-test` mode.
	bool replay_new_saves = zc_get_config("zeldadx", "replay_new_saves", false);
	if (!zqtesting_mode && (replay_new_saves || !firstplay) && !replay_is_active())
	{
		if (firstplay && replay_new_saves)
		{
			std::string replay_path = create_replay_path_for_save(game->header);
			game->header.replay_file = replay_path;
			replay_start(ReplayMode::Record, replay_path, -1);
			replay_set_debug(replay_debug);
			replay_set_sync_rng(true);
			replay_set_meta("qst", relativize_path(game->header.qstpath));
			replay_set_meta("name", game->get_name());
#ifdef HAS_UUID
			if (!replay_has_meta("uuid"))
			{
				auto uuid = uuids::uuid_system_generator{}();
				replay_set_meta("uuid", uuids::to_string(uuid));
			}
#endif
			replay_save();
		}
		else if (!firstplay && !game->header.replay_file.empty())
		{
			if (!std::filesystem::exists(game->header.replay_file))
			{
				std::string msg = fmt::format("Replay file {} does not exist. Cannot continue recording.",
					game->header.replay_file);
				enter_sys_pal();
				InfoDialog("Recording",msg).show();
				exit_sys_pal();
			}
			else
			{
				replay_continue(game->header.replay_file);
			}
		}
	}

	replay_on_init_game();
	replay_step_comment("init_game");
	replay_forget_input();

	// Strip the title screen's logo layers off the game layer - but the cheat/debug info
	// layer lives there too (it renders through the CRT filters), so re-attach it.
	rti_game.remove_children();
	rti_game.add_child(&rti_infolayer);

	int initial_seed = time(0);
	replay_register_rng(zc_get_default_rand());
	replay_register_rng(&drunk_rng);
	zc_game_srand(initial_seed);
	zc_game_srand(initial_seed, &drunk_rng);

	if (replay_init_game_in_new_process() && replay_compat_unequip_a_button_on_load_bug() && game->forced_awpn == -1)
		game->awpn = 255;

	int32_t ret = load_quest(game);
	if(ret != qe_OK)
	{
		saves_unselect();
		Quit = qERROR;
		GameLoaded = false;
		return 1;
	}

	zscript_debugger_init();
	update_quest_control_path(qstpath); // load quest-specific keybinds

	flushItemCache();

	print_quest_metadata(QHeader, qstpath);

	if (replay_is_active())
	{
		if (!game->header.title.empty())
			replay_set_meta("qst_title", game->header.title);

#ifdef HAS_UUID
		if (!replay_has_meta("uuid"))
		{
			auto uuid = uuids::uuid_system_generator{}();
			replay_set_meta("uuid", uuids::to_string(uuid));
		}
#endif

		std::optional<std::string> previous_hash;
		if (replay_has_meta("qst_hash"))
			previous_hash = replay_get_meta_str("qst_hash");

		std::string hash = QHeader.hash();
		if (!replay_has_meta("qst_hash"))
			replay_set_meta("qst_hash", hash);

		if (previous_hash && previous_hash != hash)
			replay_set_meta_bool("qst_modified", true);
	}

	zasm_pipeline_init();

	if (replay_compat_hidden_bottom_8_pixels())
		set_qr(qr_HIDE_BOTTOM_8_PIXELS, 1);
	updateShowBottomPixels();

	// Apply the user's preference for this QR, but only if not replaying.
	if (!replay_is_replaying() && ShowBottomPixels != 0)
	{
		int qr = qr_HIDE_BOTTOM_8_PIXELS;
		bool value = false;
		if (ShowBottomPixels == 1)
			value = false;
		else if (ShowBottomPixels == 2)
			value = true;
		enqueue_qr_change(qr, value);
	}

	// Apply the first frame's QR changes. When replaying, this must come after some
	// other step (the "init_game" comment) is recorded this frame, as replay_do_qrs
	// only treats QR steps before any such step as recorded at the start of the frame.
	process_enqueued_qr_changes(false);

	FFCore.init();
	FFCore.user_bitmaps_init();
	FFCore.user_files_init();
	FFCore.user_dirs_init();
	FFCore.user_stacks_init();
	FFCore.user_paldata_init();
	FFCore.user_websockets_init();
	FFCore.user_weapondata_init();
	FFCore.script_arrays_init();
	script_init_name_to_slot_index_maps();

	if (testingqst_init_data.size())
	{
		std::string error;
		zinitdata* new_init = apply_init_data_delta(&zinit, testingqst_init_data, error);
		if (new_init)
		{
			zinit = *new_init;
			if (firstplay)
				resetItems(game, new_init, false);
			ringcolor(false);
			delete new_init;

			if (replay_is_recording())
				replay_set_meta("init_data", testingqst_init_data);
		}
		else
		{
			Z_error_fatal("error applying init data delta: %s\n", error.c_str());
		}
	}

	if (!firstplay) load_genscript(*game);
	genscript_timing = SCR_TIMING_START_FRAME;
	timeExitAllGenscript(GENSCR_ST_RELOAD);
	if(firstplay) load_genscript(zinit);
	countGenScripts();
	
	ResetSaveScreenSettings();
	
	maxcheat = game->get_cheat();
	
	//setPackfilePassword(NULL);
	
	bool setcheat=false;
	if(use_testingst_start)
	{
		setcheat=true;
		zprint2("Cheats enabled: Test Mode active\n");
	}
	else if(devpwd())
	{
		setcheat=true;
		zprint2("Cheats enabled: Dev Override active\n");
	}
	else if(check_keyfiles(qstpath, {KEYFILE_MASTER,KEYFILE_CHEAT}, &QHeader))
		setcheat = true;
	
	if(setcheat)
	{
		cheat = 4;
		maxcheat = 4;
	}
	else
	{
		cheat = 0;
	}
	
	//Calculate the quest's script-file-storage path -Em
	{
		memset(qst_files_path, 0, sizeof(qst_files_path));
		string str(qstpath);
		size_t pos = str.find_last_of("/\\");
		if(pos==string::npos) pos=0;
		else ++pos;
		size_t dotpos = str.find_last_of(".");
		snprintf(qst_files_path, sizeof(qst_files_path), "Files/%s",str.substr(pos, dotpos-pos).c_str());
		util::regulate_path(qst_files_path);
	}

	identifyCFEnemies();

	if(firstplay)
	{
		// Without this, during replay assert there is a difference (for rings only?) on playback.
		// Seems like the `game` field should be in a known, zero'd out state, but on the original
		// playthrough it isn't. I guess it's related to whatever happened to be in saves[currgame] which
		// was copied above.
		game->items_owned.clear();

		if (!use_testingst_start)
			game->set_continue_dmap(zinit.start_dmap);
		resetItems(game,&zinit,true);
		if ( quest_format[vZelda] < 0x190 )
		{
			game->set_maxbombs(8);
		}
	}
	
	timeExitAllGenscript(GENSCR_ST_CHANGE_DMAP);
	timeExitAllGenscript(GENSCR_ST_CHANGE_LEVEL);
	previous_DMap = cur_dmap = game->get_continue_dmap();
	init_dmap();
	
	if(game->get_continue_scrn() >= 0x80)
	{
		if((DMaps[cur_dmap].type&dmfTYPE)==dmOVERW)
		{
			home_screen = cur_screen = Hero.current_screen = DMaps[cur_dmap].cont;
		}
		else
		{
			home_screen = cur_screen = Hero.current_screen = DMaps[cur_dmap].cont + DMaps[cur_dmap].xoff;
		}
	}
	else
	{
		home_screen = cur_screen = Hero.current_screen = game->get_continue_scrn();
	}
	
	lastentrance = cur_screen;
	game->set_continue_scrn(lastentrance);
	lastentrance_dmap = cur_dmap;
	cur_map = DMaps[cur_dmap].map;
	dlevel = DMaps[cur_dmap].level;
	
	game->lvlitems[9] &= ~(1 << li_boss_killed);
	
	ALLOFF(true,true,true);
	
	currcset=DMaps[cur_dmap].color;
	
	special_warp_return_scr->zero_memory();
	clear_temporary_screens();
	//clear initialise dmap script 
	FFCore.reset_script_engine_data(ScriptType::DMap);
	//Script-related nonsense
	script_drawing_commands.Clear();

	init_script_objects();
	initZScriptArrayRAM(firstplay);
	initZScriptGlobalRAM();
	FFCore.initZScriptHeroScripts();
	FFCore.initZScriptDMapScripts();
	FFCore.initZScriptScriptedActiveSubscreen();
	FFCore.initZScriptItemScripts();

	if (!get_qr(qr_OLD_SCRIPT_VOLUME))
	{
		FFCore.usr_sfx_volume = 10000 * 100;
		FFCore.usr_music_volume = 10000 * 100;
	}
	
	loadscr(cur_dmap, cur_screen, -1, false);

	if(!firstplay && !get_qr(qr_OLD_INIT_SCRIPT_TIMING))
	{
		ZScriptVersion::RunScript(ScriptType::Global, GLOBAL_SCRIPT_ONSAVELOAD, GLOBAL_SCRIPT_ONSAVELOAD); //Do this after global arrays have been loaded
		FFCore.deallocateAllScriptOwned(ScriptType::Global, GLOBAL_SCRIPT_ONSAVELOAD);
	}

	if (is_in_scrolling_region())
	{
		switch (game->get_regionmapping())
		{
			case REGION_MAPPING_FULL:
				for_every_base_screen_in_region([&](mapscr*, unsigned int x, unsigned int y) {
					mark_visited(cur_screen + x + y*16);
				});
				break;
			case REGION_MAPPING_PHYSICAL:
				mark_visited(Hero.current_screen);
				break;
		}
	}
	else mark_visited(cur_screen);

	Hero.init();
	if (use_testingst_start
		&& Hero.current_screen == testingqst_screen
		&& cur_dmap == testingqst_dmap)
	{
		if (hero_scr->warpreturnx[testingqst_retsqr] != 0 || hero_scr->warpreturny[testingqst_retsqr] != 0)
		{
			Hero.setX(hero_scr->warpreturnx[testingqst_retsqr]);
			Hero.setY(hero_scr->warpreturny[testingqst_retsqr]);
		}
		else
		{
			Hero.setX(16 * 8);
			Hero.setY(16 * 5);
		}

		Hero.x += region_scr_dx*256;
		Hero.y += region_scr_dy*176;
		reset_viewport_follow();
		update_viewport();
	}

	if(DMaps[cur_dmap].flags&dmfBUNNYIFNOPEARL)
	{
		int32_t itemid = current_item_id(itype_pearl);
		if(itemid < 0)
		{
			Hero.setBunnyClock(-1);
		}
	}
	
	if(firstplay) //Move up here, so that arrays are initialised before we run Hero's Init script.
	{
		engine_object_storage_clear(engine_object_storage::screen_d);
		if(!get_qr(qr_OLD_INIT_SCRIPT_TIMING))
		{
			ZScriptVersion::RunScript(ScriptType::Global, GLOBAL_SCRIPT_INIT, GLOBAL_SCRIPT_INIT);
			FFCore.deallocateAllScriptOwned(ScriptType::Global, GLOBAL_SCRIPT_INIT); //Deallocate LOCAL arrays declared in the init script. This function does NOT deallocate global arrays.
		}
		if ( quest_format[vZelda] >= 0x255 )
		{
			ZScriptVersion::RunScript(ScriptType::Hero, SCRIPT_HERO_INIT); //We run this here so that the user can set up custom
									//positional data, sprites, tiles, csets, invisibility states, and the like.
		}
		FFCore.initZScriptHeroScripts(); //Clear the stack and the refinfo data to be ready for Hero's active script.
		Hero.set_respawn_point(); //This should be after the init script, so that Hero->X and Hero->Y set by the script
						//are properly set by the engine.
	}
	Hero.resetflags(true); //This should probably occur after running Hero's init script. 

	BITMAP* gui_pal_bitmap = load_bitmap("assets/gui_pal.bmp", pal_gui);
	if (!gui_pal_bitmap)
		Z_error_fatal("Missing required file %s\n", "assets/gui_pal.bmp");
	copy_pal(pal_gui,RAMpal);
	destroy_bitmap(gui_pal_bitmap);

	loadfullpal();
	ringcolor(false);
	loadlvlpal(DMaps[cur_dmap].color);
	lighting(false,true);
	
	if(firstplay)
	{
		game->set_life(zinit.counter[crLIFE]);
	}
	else
	{
		game->set_life(get_continue_life());
	}
	
	if(firstplay)
		game->set_hasplayed(1);
	
	if(firstplay)
	{
		if(!get_qr(qr_OLD_SUBSCR) && new_subscreen_active)
		{
			game->awpn = new_subscreen_active->def_btns[0];
			game->bwpn = new_subscreen_active->def_btns[1];
			game->xwpn = new_subscreen_active->def_btns[2];
			game->ywpn = new_subscreen_active->def_btns[3];
			
			if((game->awpn&0xFF) >= new_subscreen_active->pages.size())
				game->awpn = 0xFF;
			if((game->bwpn&0xFF) >= new_subscreen_active->pages.size())
				game->bwpn = 0xFF;
			if((game->xwpn&0xFF) >= new_subscreen_active->pages.size())
				game->xwpn = 0xFF;
			if((game->ywpn&0xFF) >= new_subscreen_active->pages.size())
				game->ywpn = 0xFF;
		}
		else
		{
			game->awpn=game->bwpn=game->ywpn=game->xwpn=255;
		}
		game->forced_awpn = game->forced_bwpn =
			game->forced_xwpn = game->forced_ywpn = -1;
	}
		
	update_subscreens();
	
	refresh_subscr_items();
	
	//load the previous weapons -DD	
	
	bool usesaved = (game->get_quest() == 0xFF); //What was wrong with firstplay?
	int32_t apos = 0xFF, bpos = 0xFF, xpos = 0xFF, ypos = 0xFF;
	
	//Setup button items
	{
		bool use_x = get_qr(qr_SET_XBUTTON_ITEMS), use_y = get_qr(qr_SET_YBUTTON_ITEMS);
		if (new_subscreen_active)
		{
			if (get_qr(qr_OLD_SUBSCR))
			{
				SubscrPage& pg = new_subscreen_active->cur_page();
				if (use_x || use_y)
				{
					if (!get_qr(qr_SELECTAWPN))
					{
						Awpn = {selectSword()};
						bpos = pg.movepos_legacy(SEL_VERIFY_RIGHT, usesaved ? game->bwpn : 0xFF);
						if (use_x)
							xpos = pg.movepos_legacy(SEL_VERIFY_RIGHT, usesaved ? game->xwpn : 0xFF, bpos);
						if (use_y)
							ypos = pg.movepos_legacy(SEL_VERIFY_RIGHT, usesaved ? game->ywpn : 0xFF, bpos, xpos);
						directItemA = -1;
					}
					else
					{
						apos = pg.movepos_legacy(SEL_VERIFY_RIGHT, usesaved ? game->awpn : 0xFF);
						bpos = pg.movepos_legacy(SEL_VERIFY_RIGHT, usesaved ? game->bwpn : 0xFF, apos);
						if (use_x)
							xpos = pg.movepos_legacy(SEL_VERIFY_RIGHT, usesaved ? game->xwpn : 0xFF, apos, bpos);
						if (use_y)
							ypos = pg.movepos_legacy(SEL_VERIFY_RIGHT, usesaved ? game->ywpn : 0xFF, apos, bpos, xpos);

						Awpn = pg.get_item_pos(apos >> 8);
						directItemA = Awpn.id;
					}

					game->awpn = apos;

					game->bwpn = bpos;
					Bwpn = pg.get_item_pos(bpos >> 8);
					directItemB = Bwpn.id;

					game->xwpn = xpos;
					Xwpn = pg.get_item_pos(xpos >> 8);
					directItemX = Xwpn.id;

					game->ywpn = ypos;
					Ywpn = pg.get_item_pos(ypos >> 8);
					directItemY = Ywpn.id;

					animate_subscr_buttonitems();

					refresh_subscr_buttonitems();
				}
				else
				{
					if (!get_qr(qr_SELECTAWPN))
					{
						Awpn = {selectSword()};
						apos = 0xFF;
						bpos = pg.movepos_legacy(SEL_VERIFY_RIGHT, usesaved ? game->bwpn : 0xFF);
						directItemA = -1;
					}
					else
					{
						apos = pg.movepos_legacy(SEL_VERIFY_RIGHT, usesaved ? game->awpn : 0xFF);
						bpos = pg.movepos_legacy(SEL_VERIFY_RIGHT, usesaved ? game->bwpn : 0xFF, apos);

						if (bpos == 0xFF)
						{
							bpos = apos;
							apos = 0xFF;
						}

						Awpn = pg.get_item_pos(apos >> 8);
						directItemA = Awpn.id;
					}

					game->awpn = apos;
					game->bwpn = bpos;
					Bwpn = pg.get_item_pos(bpos >> 8);
					directItemB = Bwpn.id;
					animate_subscr_buttonitems();

					refresh_subscr_buttonitems();
				}
			}
			else
			{
				if(get_qr(qr_SELECTAWPN))
				{
					Awpn = new_subscreen_active->get_item_pos(game->awpn);
					directItemA = Awpn.id;
				}
				else
				{
					Awpn = {selectSword()};
					directItemA = -1;
				}
				Bwpn = new_subscreen_active->get_item_pos(game->bwpn);
				directItemB = Bwpn.id;
				Xwpn = new_subscreen_active->get_item_pos(game->xwpn);
				directItemX = Xwpn.id;
				Ywpn = new_subscreen_active->get_item_pos(game->ywpn);
				directItemY = Ywpn.id;
			}
		}
	}
	
	Playing=true;
	
	map_bkgsfx(true);
	
	//Run after Init/onSaveLoad, regardless of firstplay -V
	FFCore.runOnLaunchEngine();
	FFCore.deallocateAllScriptOwned(ScriptType::Global, GLOBAL_SCRIPT_ONLAUNCH);
	
	FFCore.runGenericPassiveEngine(SCR_TIMING_INIT);
	throwGenScriptEvent(GENSCR_EVENT_INIT);
	
	if(!get_qr(qr_FFCPRELOAD_BUGGED_LOAD)) ffscript_engine(true);
	
	
	Hero.set_engine_invis(false);
	initZScriptGlobalScript(GLOBAL_SCRIPT_GAME); // before 'openscreen' incase FFCore.warpScriptCheck()
	FFCore.initZScriptHeroScripts();
	FFCore.initZScriptDMapScripts();
	FFCore.initZScriptItemScripts();
	FFCore.initZScriptScriptedActiveSubscreen();
	openscreen();
	dointro();
	if(!(hero_scr->room==rGANON && !get_qr(qr_GANON_CANT_SPAWN_ON_CONTINUE)))
	{
		loadguys();
	}

	newscr_clk = global_frame;
	
	if(isdungeon() && cur_dmap>0) // cur_dmap>0 is weird, but at least one quest (Mario's Insane Rampage) depends on it
	{
		Hero.stepforward(get_qr(qr_LTTPWALK) ? 11: 12, false);
	}
	
	if(!Quit)
	{
		if(hero_scr->room==rGANON && !get_qr(qr_GANON_CANT_SPAWN_ON_CONTINUE))
		{
			Hero.ganon_intro();
		}
		else playLevelMusic();
	}

	 
	//2.53 timing
	if(get_qr(qr_OLD_INIT_SCRIPT_TIMING))
	{
		if(firstplay)
		{
			engine_object_storage_clear(engine_object_storage::screen_d);
			ZScriptVersion::RunScript(ScriptType::Global, GLOBAL_SCRIPT_INIT, GLOBAL_SCRIPT_INIT);
			if(!get_qr(qr_DO_NOT_DEALLOCATE_INIT_AND_SAVELOAD_ARRAYS) ) FFCore.deallocateAllScriptOwned(ScriptType::Global, GLOBAL_SCRIPT_INIT); //Deallocate LOCAL arrays declared in the init script. This function does NOT deallocate global arrays.
		}
		else
		{
			ZScriptVersion::RunScript(ScriptType::Global, GLOBAL_SCRIPT_ONSAVELOAD, GLOBAL_SCRIPT_ONSAVELOAD); //Do this after global arrays have been loaded
			if(!get_qr(qr_DO_NOT_DEALLOCATE_INIT_AND_SAVELOAD_ARRAYS) ) FFCore.deallocateAllScriptOwned(ScriptType::Global, GLOBAL_SCRIPT_ONSAVELOAD);
		}	
	}
	
	if(get_qr(qr_FFCPRELOAD_BUGGED_LOAD)) ffscript_engine(true);  //Here is a much safer place...

#ifdef DEBUG_REGISTER_DEPS
	print_d_register_deps();
#endif

	return 0;
}

int32_t cont_game()
{
	handle_region_unload_trigger();
	init_game_vars(true);
	replay_step_comment("cont_game");
	GameLoaded = true;
	timeExitAllGenscript(GENSCR_ST_CONTINUE);
	throwGenScriptEvent(GENSCR_EVENT_CONTINUE);
	FFCore.init(true);
	Hero.unfreeze();
	Hero.reset_hookshot();
	Hero.reset_ladder();

	bool changedlevel = false;
	bool changeddmap = false;
	if(cur_dmap != lastentrance_dmap)
	{
		timeExitAllGenscript(GENSCR_ST_CHANGE_DMAP);
		changeddmap = true;
	}
	if(dlevel != DMaps[lastentrance_dmap].level)
	{
		timeExitAllGenscript(GENSCR_ST_CHANGE_LEVEL);
		changedlevel = true;
	}
	dlevel = DMaps[lastentrance_dmap].level;
	cur_dmap = lastentrance_dmap;
	if(changeddmap)
	{
		throwGenScriptEvent(GENSCR_EVENT_CHANGE_DMAP);
	}
	if(changedlevel)
	{
		throwGenScriptEvent(GENSCR_EVENT_CHANGE_LEVEL);
	}

	cur_map = DMaps[cur_dmap].map;
	init_dmap();
	
	for(int32_t i=0; i<6; i++)
	{
		visited[i]=-1;
	}
	
	if(dlevel==0)
	{
		game->lvlitems[9]&=~(1 << li_boss_killed);
	}
	
	ALLOFF();
	whistleclk=-1;
	currcset=DMaps[cur_dmap].color;
	region_is_lit=darkroom=naturaldark=false;
	special_warp_return_scr->zero_memory();
	clear_temporary_screens();
	
	loadscr(cur_dmap, lastentrance, -1, false);
	script_drawing_commands.Clear();
	
	//preloaded freeform combos
	ffscript_engine(true);
	
	loadfullpal();
	ringcolor(false);
	loadlvlpal(DMaps[cur_dmap].color);
	lighting(false,true);
	Hero.init();
	if (use_testingst_start
		&& Hero.current_screen == testingqst_screen
		&& cur_dmap == testingqst_dmap)
	{
		Hero.setX(hero_scr->warpreturnx[testingqst_retsqr]);
		Hero.setY(hero_scr->warpreturny[testingqst_retsqr]);
		Hero.x += region_scr_dx*256;
		Hero.y += region_scr_dy*176;
		reset_viewport_follow();
		update_viewport();
	}

	if(DMaps[cur_dmap].flags&dmfBUNNYIFNOPEARL)
	{
		int32_t itemid = current_item_id(itype_pearl);
		if(itemid < 0)
		{
			Hero.setBunnyClock(-1);
		}
	}
	
	wavy=quakeclk=0;
	
	game->set_life(get_continue_life());
	
	initZScriptGlobalScript(GLOBAL_SCRIPT_ONCONTGAME);
	ZScriptVersion::RunScript(ScriptType::Global, GLOBAL_SCRIPT_ONCONTGAME, GLOBAL_SCRIPT_ONCONTGAME);	
	FFCore.deallocateAllScriptOwned(ScriptType::Global, GLOBAL_SCRIPT_ONCONTGAME);
	
	initZScriptGlobalScript(GLOBAL_SCRIPT_GAME);
	FFCore.initZScriptHeroScripts();
	FFCore.initZScriptDMapScripts();
	FFCore.initZScriptScriptedActiveSubscreen();
	FFCore.initZScriptItemScripts();

	if (!get_qr(qr_OLD_SCRIPT_VOLUME))
	{
		FFCore.usr_sfx_volume = 10000 * 100;
		FFCore.usr_music_volume = 10000 * 100;
	}

	update_subscreens();
	Playing=true;
	map_bkgsfx(true);
	openscreen();
	show_subscreen_numbers=true;
	show_subscreen_life=true;
	dointro();
	if(!(hero_scr->room==rGANON && !get_qr(qr_GANON_CANT_SPAWN_ON_CONTINUE)))
	{
		loadguys();
	}

	
	if(!Quit)
	{
		if(!(hero_scr->room==rGANON && !get_qr(qr_GANON_CANT_SPAWN_ON_CONTINUE))) playLevelMusic();
		
		if(isdungeon())
			Hero.stepforward(get_qr(qr_LTTPWALK)?11:12, false);
			
		newscr_clk=global_frame;
		activated_timed_warp=false;
		if(hero_scr->room==rGANON && !get_qr(qr_GANON_CANT_SPAWN_ON_CONTINUE))
		{
			Hero.ganon_intro();
		}
	}
	return 0;
}

void restart_level()
{
	Hero.finish_auto_walk();
	blackscr(16,true);
	map_bkgsfx(false);
	handle_region_unload_trigger();
	
	if(dlevel && !get_qr(qr_LEVEL_RESTART_CONT_POINT))
	{
		bool changedlevel = false;
		bool changeddmap = false;
		if(cur_dmap != lastentrance_dmap)
		{
			timeExitAllGenscript(GENSCR_ST_CHANGE_DMAP);
			changeddmap = true;
		}
		if(dlevel != DMaps[lastentrance_dmap].level)
		{
			timeExitAllGenscript(GENSCR_ST_CHANGE_LEVEL);
			changedlevel = true;
		}
		dlevel = DMaps[lastentrance_dmap].level;
		cur_dmap = lastentrance_dmap;
		if(changeddmap)
		{
			throwGenScriptEvent(GENSCR_EVENT_CHANGE_DMAP);
		}
		if(changedlevel)
		{
			throwGenScriptEvent(GENSCR_EVENT_CHANGE_LEVEL);
		}
		home_screen = cur_screen = Hero.current_screen = lastentrance;
		init_dmap();
	}
	else
	{
		if((DMaps[cur_dmap].type&dmfTYPE)==dmOVERW)
		{
			home_screen = cur_screen = Hero.current_screen = DMaps[cur_dmap].cont;
		}
		else
		{
			home_screen = cur_screen = Hero.current_screen = DMaps[cur_dmap].cont + DMaps[cur_dmap].xoff;
		}
	}
	
	cur_map = DMaps[cur_dmap].map;
	dlevel = DMaps[cur_dmap].level;
	
	for(int32_t i=0; i<6; i++)
		visited[i]=-1;
		
	ALLOFF();
	whistleclk=-1;
	region_is_lit=darkroom=naturaldark=false;
	special_warp_return_scr->zero_memory();
	clear_temporary_screens();
	
	loadscr(cur_dmap, cur_screen, -1, false);
	//preloaded freeform combos
	ffscript_engine(true);
	
	loadfullpal();
	ringcolor(false);
	loadlvlpal(DMaps[cur_dmap].color);
	lighting(false,true);
	Hero.init();
	if(DMaps[cur_dmap].flags&dmfBUNNYIFNOPEARL)
	{
		int32_t itemid = current_item_id(itype_pearl);
		if(itemid < 0)
		{
			Hero.setBunnyClock(-1);
		}
	}
	
	currcset=DMaps[cur_dmap].color;
	openscreen();
	map_bkgsfx(true);
	Hero.set_respawn_point();
	Hero.trySideviewLadder();
	show_subscreen_numbers=true;
	show_subscreen_life=true;
	if(!(hero_scr->room==rGANON && !get_qr(qr_GANON_CANT_SPAWN_ON_CONTINUE)))
	{
		loadguys();
	}
	
	if(!Quit)
	{
		if(!(hero_scr->room==rGANON && !get_qr(qr_GANON_CANT_SPAWN_ON_CONTINUE))) playLevelMusic();
		
		if(isdungeon())
			Hero.stepforward(get_qr(qr_LTTPWALK)?11:12, false);
			
		newscr_clk=global_frame;
		activated_timed_warp=false;
		if(hero_scr->room==rGANON && !get_qr(qr_GANON_CANT_SPAWN_ON_CONTINUE))
		{
			Hero.ganon_intro();
		}
	}
}

void show_ffscript_names()
{
	int32_t ypos = 8;
	
	for_every_ffc([&](const ffc_handle_t& ffc_handle) {
		if(ypos > 224) return;

		if (ffc_handle.ffc->scrconfig.script)
		{
			textout_shadowed_ex(framebuf,font, ffcmap[ffc_handle.ffc->scrconfig.script-1].scriptname.c_str(),2,ypos,WHITE,BLACK,-1);
			ypos+=12;
		}
	});
}

void do_magic_casting()
{
    static int32_t tempx, tempy;
    static byte herotilebuf[256];
    int32_t ltile=0;
    int32_t lflip=0;
    
    if(magicitem==-1)
    {
        return;
    }

    // TODO(crash): check that .add succeeds.
	auto const& magic_item = get_item_data(magicitem);
    
    switch(magic_item.type)
    {
    case itype_divinefire:
    {
        if(magiccastclk==0)
        {
            Lwpns.add(new weapon(HeroX(),HeroY(),HeroZ(),wPhantom,pDIVINEFIREROCKET,0,up, magicitem, Hero.getUID()));
            weapon *w1 = (weapon*)(Lwpns.spr(Lwpns.Count()-1));
	    w1->fakez = HeroFakeZ();
            w1->step=4;
            //          Hero.tile=(BSZ)?32:29;
            Hero.set_state_tile(Hero.IsSideSwim()?ls_sidewaterhold2:ls_landhold2, Hero.getDir());
            
            if(get_qr(qr_EXPANDEDLTM) && Hero.engine_sets_tile())
            {
                Hero.tile+=Hero.getTileModifier();
            }
            
            casty=Hero.getY();
        }
        
        if(magiccastclk==64)
        {
            // TODO(crash): check that .add succeeds.
            Lwpns.add(new weapon((zfix)HeroX(),(zfix)(-32),(zfix)HeroZ(),wPhantom,pDIVINEFIREROCKETRETURN,0,down, magicitem, Hero.getUID()));
            weapon *w1 = (weapon*)(Lwpns.spr(Lwpns.Count()-1));
	    w1->fakez = HeroFakeZ();
            w1->step=4;
            //          Hero.tile=29;
            Hero.set_state_tile(Hero.IsSideSwim()?ls_sidewaterhold2:ls_landhold2, Hero.getDir());
            
            if(get_qr(qr_EXPANDEDLTM) && Hero.engine_sets_tile())
            {
                Hero.tile+=Hero.getTileModifier();
            }
            
            castnext=false;
        }
        
        if(castnext)
        {
            Hero.set_state_tile(Hero.IsSideSwim()?ls_sideswimcast:ls_cast, Hero.getDir());
            
            if(get_qr(qr_EXPANDEDLTM) && Hero.engine_sets_tile())
            {
                Hero.tile+=Hero.getTileModifier();
            }
            
            if(get_qr(qr_MORESOUNDS))
                sfx(magic_item.usesound,pan(int32_t(Hero.getX())));
                
            int32_t flamemax=magic_item.misc1;
            
            for(int32_t flamecounter=((-1)*(flamemax/2))+1; flamecounter<=((flamemax/2)+1); flamecounter++)
            {
		    //divine fire level fix to go here
                //Lwpns.add(new weapon((zfix)HeroX(),(zfix)HeroY(),(zfix)HeroZ(),wFire,3,magic_item.power*game->get_hero_dmgmult(),
                Lwpns.add(new weapon((zfix)HeroX(),(zfix)HeroY(),(zfix)HeroZ(),wFire,magic_item.level,magic_item.power*game->get_hero_dmgmult(),
                                     isSideViewGravity() ? (flamecounter<flamemax ? left : right) : 0, magicitem, Hero.getUID(), false, 0, 0, 0));
                weapon *w = (weapon*)(Lwpns.spr(Lwpns.Count()-1));
		w->fakez = HeroFakeZ();
                w->step=(magic_item.misc2/100.0);
                w->angular=true;
                w->angle=(flamecounter*PI/(flamemax/2.0));
            }
            
            castnext=false;
            magiccastclk=128;
        }
        
        if((magiccastclk++)>=226)
        {
            magicitem=-1;
            magiccastclk=0;
        }
    }
    break;
    
    case itype_divineescape:
    {
        if(magiccastclk==0)
        {
            herotile(&ltile, &lflip, Hero.IsSideSwim()?ls_sideswimstab:ls_stab, down, zinit.heroAnimationStyle);
            Hero.apply_old_script_graphics(ltile, lflip);
            
            if(get_qr(qr_EXPANDEDLTM))
            {
                ltile+=Hero.getTileModifier();
            }
            
            unpack_tile(newtilebuf, ltile, lflip, true);
            memcpy(herotilebuf, unpackbuf, 256);
            tempx=Hero.getX();
            tempy=Hero.getY();
            Hero.set_state_tile(Hero.IsSideSwim()?ls_sideswimpound:ls_pound, down);
            
            if(get_qr(qr_EXPANDEDLTM) && Hero.engine_sets_tile())
            {
                Hero.tile+=Hero.getTileModifier();
            }
        }
        
        if(magiccastclk>=0&&magiccastclk<64)
        {
            Hero.setX(tempx+((zc_oldrand()%3)-1));
            Hero.setY(tempy+((zc_oldrand()%3)-1));
        }
        
        if(magiccastclk==64)
        {
            Hero.setX(tempx);
            Hero.setY(tempy);
            Hero.set_state_tile(Hero.IsSideSwim()?ls_sideswimstab:ls_stab, down);
            
            if(get_qr(qr_EXPANDEDLTM) && Hero.engine_sets_tile())
            {
                Hero.tile+=Hero.getTileModifier();
            }
        }
        
        if(magiccastclk==96)
        {
            if(get_qr(qr_MORESOUNDS))
                sfx(magic_item.usesound,pan(int32_t(Hero.getX())));
                
            Hero.set_engine_invis(true);
            
            for(int32_t i=0; i<16; ++i)
            {
                for(int32_t j=0; j<16; ++j)
                {
                    if(herotilebuf[i*16+j])
                    {
                        if(magic_item.misc1==1)  // Twilight
                        {
                            particles.add(new pTwilight(Hero.getX()+j, Hero.getY()-Hero.getZ()+i, 6, 0, 0, (zc_oldrand()%8)+i*4));
                            int32_t k=particles.Count()-1;
                            particle *p = (particles.at(k));
                            p->step=3;
                        }
                        else if(magic_item.misc1==2)  // Sands of Hours
                        {
                            particles.add(new pTwilight(Hero.getX()+j, Hero.getY()-Hero.getZ()+i, 6, 1, 2, (zc_oldrand()%16)+i*2));
                            int32_t k=particles.Count()-1;
                            particle *p = (particles.at(k));
                            p->step=4;
                            
                            if(zc_oldrand()%10 < 2)
                            {
                                p->color=1;
                                p->cset=0;
                            }
                        }
                        else
                        {
                            particles.add(new pDivineEscapeDust(Hero.getX()+j, Hero.getY()-Hero.getZ()+i, 6, 6, herotilebuf[i*16+j], zc_oldrand()%96));
                            
                            int32_t k=particles.Count()-1;
                            particle *p = (particles.at(k));
                            p->angular=true;
                            p->angle=zc_oldrand();
                            p->step=(((double)j)/8);
                            p->yofs=Hero.getYOfs();
                        }
                    }
                }
            }
        }
        
        if((magiccastclk++)>=226)
        {
			if(magic_item.flags & item_flag1) //Act as F6->Continue
			{
				Quit = qCONT;
				skipcont = 1;
			}
			else
			{
				//attackclk=0;
				int32_t div_prot_temp=div_prot_item;
				restart_level();
				div_prot_item=div_prot_temp;
				//xofs=0;
				//action=none;
				magicitem=-1;
				magiccastclk=0;
				Hero.set_engine_invis(false);
			}
        }
    }
    break;
    
    case itype_divineprotection:
    {
        // See also hero.cpp, HeroClass::checkhit().
        if(magiccastclk==0)
        {
            // TODO(crash): check that .add succeeds.
            Lwpns.add(new weapon(HeroX(),HeroY(),(zfix)0,wPhantom,pDIVINEPROTECTIONROCKET1,0,left, magicitem, Hero.getUID()));
            weapon *w1 = (weapon*)(Lwpns.spr(Lwpns.Count()-1));
            w1->step=4;
            Lwpns.add(new weapon(HeroX(),HeroY(),(zfix)0,wPhantom,pDIVINEPROTECTIONROCKET2,0,right, magicitem, Hero.getUID()));
            w1 = (weapon*)(Lwpns.spr(Lwpns.Count()-1));
            w1->step=4;
            //          Hero.tile=(BSZ)?32:29;
            Hero.set_state_tile(Hero.IsSideSwim()?ls_sideswimcast:ls_cast, Hero.getDir());
            
            if(get_qr(qr_EXPANDEDLTM) && Hero.engine_sets_tile())
            {
                Hero.tile+=Hero.getTileModifier();
            }
            
            castx=Hero.getX();
        }
        
        if(magiccastclk==64)
        {
            for(int32_t i=0; i<Lwpns.Count(); i++)
            {
                weapon* w=static_cast<weapon*>(Lwpns.spr(i));
                if(w->id==wPhantom &&
                  w->level>=pDIVINEPROTECTIONROCKET1 && w->level<=pDIVINEPROTECTIONROCKETTRAILRETURN2)
                    Lwpns.del(i);
            }
            
            int32_t d=zc_max(HeroX(),256-HeroX())+32;
            Lwpns.add(new weapon((zfix)(HeroX()-d),(zfix)HeroY(),(zfix)HeroZ(),wPhantom,pDIVINEPROTECTIONROCKETRETURN1,0,right, magicitem,Hero.getUID()));
            weapon *w1 = (weapon*)(Lwpns.spr(Lwpns.Count()-1));
	    w1->fakez = HeroFakeZ();
            w1->step=4;
            Lwpns.add(new weapon((zfix)(HeroX()+d),(zfix)HeroY(),(zfix)HeroZ(),wPhantom,pDIVINEPROTECTIONROCKETRETURN2,0,left, magicitem,Hero.getUID()));
            w1 = (weapon*)(Lwpns.spr(Lwpns.Count()-1));
	    w1->fakez = HeroFakeZ();
            w1->step=4;
            //          Hero.tile=29;
            Hero.set_state_tile(Hero.IsSideSwim()?ls_sideswimcast:ls_cast, Hero.getDir());
            
            if(get_qr(qr_EXPANDEDLTM) && Hero.engine_sets_tile())
            {
                Hero.tile+=Hero.getTileModifier();
            }
            
            castnext=false;
        }
        
        if(castnext)
        {
            //          Hero.tile=4;
            Hero.set_state_tile(Hero.IsSideSwim()?ls_sidewaterhold2:ls_landhold2, Hero.getDir());
            
            if(get_qr(qr_EXPANDEDLTM) && Hero.engine_sets_tile())
            {
                Hero.tile+=Hero.getTileModifier();
            }
            
            Hero.setDivineProtectionShieldClk(magic_item.misc1);
            
            if(get_qr(qr_MORESOUNDS))
            {
                if (valid_item_id(div_prot_item))
                {
					auto const& itm = itemsbuf.get(div_prot_item);
                    stop_sfx(itm.usesound+1);
                    stop_sfx(itm.usesound);
                }
                
                cont_sfx(magic_item.usesound);
            }
            
            castnext=false;
            magiccastclk=128;
            div_prot_item = magicitem;
        }
        
        // Finish the final spell pose
        if((magiccastclk++)>=160)
        {
            for(int32_t i=0; i<Lwpns.Count(); i++)
            {
                weapon* w=static_cast<weapon*>(Lwpns.spr(i));
                if(w->id==wPhantom &&
                  w->level>=pDIVINEPROTECTIONROCKET1 && w->level<=pDIVINEPROTECTIONROCKETTRAILRETURN2)
                    Lwpns.del(i);
            }
            
            magicitem=-1;
            magiccastclk=0;
        }
    }
    break;
    
    default:
        magiccastclk=0;
        break;
    }
}

void update_hookshot()
{
    int32_t hs_x, hs_y, hs_z,hs_dx, hs_dy;
    bool check_hs=false;
    int32_t dist_bx, dist_by, hs_w;
    chainlinks.animate();
    //  char tempbuf[80];
    //  char tempbuf2[80];
    
    //find out where the head is and make it
    //easy to reference
    if(Lwpns.idFirst(wHookshot)>-1)
    {
        check_hs=true;
    }
    
    if(check_hs)
    {
		weapon* hookweap = (weapon*)Lwpns.spr(Lwpns.idFirst(wHookshot));
        int32_t parentitem = hookweap->parentitem;
		auto const& prnt_itm = get_item_data(parentitem);
        hs_x=hookweap->x;
        hs_y=hookweap->y;
        hs_z=hookweap->z;
        hs_dx=hs_x-hs_startx;
        hs_dy=hs_y-hs_starty;
        
        //extending
        if(hookweap->misc==0)
        {
            int32_t maxchainlinks = prnt_itm.misc2;
            
            if(chainlinks.Count()<maxchainlinks)           //extending chain
            {
                if(abs(hs_dx)>=hs_xdist+8)
                {
                    hs_xdist=abs(hs_x-hs_startx);
                    chainlinks.add(new weapon((zfix)hs_x, (zfix)hs_y, (zfix)hs_z,wHSChain, 0,0,Hero.getDir(), parentitem,Hero.getUID()));
                }
                else if(abs(hs_dy)>=hs_ydist+8)
                {
                    hs_ydist=abs(hs_y-hs_starty);
                    chainlinks.add(new weapon((zfix)hs_x, (zfix)hs_y, (zfix)hs_z,wHSChain, 0,0,Hero.getDir(), parentitem,Hero.getUID()));
                }
            }                                                     //stretching chain
            else
            {
                dist_bx=(abs(hs_dx)-(8*chainlinks.Count()))/(chainlinks.Count()+1);
                dist_by=(abs(hs_dy)-(8*chainlinks.Count()))/(chainlinks.Count()+1);
                hs_w=8;
                
                if(hs_dx<0)
                {
                    dist_bx=0-dist_bx;
                    hs_w=-8;
                }
                
                if(hs_dy<0)
                {
                    dist_by=0-dist_by;
                    hs_w=-8;
                }
                
                for(int32_t counter=0; counter<chainlinks.Count(); counter++)
                {
                    if(Hero.getDir()>down)                            //chain is moving horizontally
                    {
                        chainlinks.spr(counter)->x=hs_startx+hs_w+dist_bx+(counter*(hs_w+dist_bx));
                    }
                    else
                    {
                        chainlinks.spr(counter)->y=hs_starty+hs_w+dist_by+(counter*(hs_w+dist_by));
                    }
                }
            }
        }                                                       //retracting
        else if(hookweap->misc==1)
        {
            dist_bx=(abs(hs_dx)-(8*chainlinks.Count()))/(chainlinks.Count()+1);
            dist_by=(abs(hs_dy)-(8*chainlinks.Count()))/(chainlinks.Count()+1);
            hs_w=8;
            
            if(hs_dx<0)
            {
                dist_bx=0-dist_bx;
                hs_w=-8;
            }
            
            if(hs_dy<0)
            {
                dist_by=0-dist_by;
                hs_w=-8;
            }
            
            /* With ZScript modification, chains can conceivably move diagonally.*/
            //if (Hero.getDir()>down)                               //chain is moving horizontally
            {
                if(abs(hs_dx)-(8*chainlinks.Count())>0)             //chain is stretched
                {
                    for(int32_t counter=0; counter<chainlinks.Count(); counter++)
                    {
                        chainlinks.spr(counter)->x=hs_startx+hs_w+dist_bx+(counter*(hs_w+dist_bx));
                    }
                }
                else
                {
                    if(abs(hs_x-hs_startx)<=hs_xdist-8)
                    {
                        hs_xdist=abs(hs_x-hs_startx);
                        
                        if(pull_hero==false)
                        {
                            chainlinks.del(chainlinks.idLast(wHSChain));
                        }
                        else
                        {
                            chainlinks.del(chainlinks.idFirst(wHSChain));
                        }
                    }
                }
            }                                                     //chain is moving vertically
            //else
            {
                if(abs(hs_dy)-(8*chainlinks.Count())>0)             //chain is stretched
                {
                    for(int32_t counter=0; counter<chainlinks.Count(); counter++)
                    {
                        chainlinks.spr(counter)->y=hs_starty+hs_w+dist_by+(counter*(hs_w+dist_by));
                    }
                }
                else
                {
                    if(abs(hs_y-hs_starty)<=hs_ydist-8)
                    {
                        hs_ydist=abs(hs_y-hs_starty);
                        
                        if(pull_hero==false)
                        {
                            chainlinks.del(chainlinks.idLast(wHSChain));
                        }
                        else
                        {
                            chainlinks.del(chainlinks.idFirst(wHSChain));
                        }
                    }
                }
            }
        }
    }
}

void do_dcounters()
{
    for(int32_t i=0; i<MAX_COUNTERS; i++)
    {
        if(game->get_dcounter(i)==0)
        {
            continue;
        }
        
		word sfx_to_use = 0;
        if(global_frame&1)
        {
            if(game->get_dcounter(i)>0)
            {
				sfx_to_use = QMisc.miscsfx[sfxREFILL];
                int32_t drain = (i==4 ? game->get_mp_per_block()/4 : 1);
				if(get_qr(qr_FASTCOUNTERDRAIN)) drain *= 4;
                drain = zc_min(game->get_dcounter(i),drain);
                
                if(game->get_counter(i) < game->get_maxcounter(i))
                {
                    game->change_counter(drain, i);
                    game->change_dcounter(-drain, i);
                    
                    if(game->get_dcounter(i) < 0)  // Better safe
                        game->set_dcounter(0, i);
                }
                else
                {
                    game->set_dcounter(0, i);
                    game->set_counter(game->get_maxcounter(i), i);
                }
            }
            else
            {
                if(i==1)   // Only rupee drain is sounded
                    sfx_to_use = QMisc.miscsfx[sfxDRAIN];;
                    
                int32_t drain = (i==4 ? 2*game->get_magicdrainrate() : 1);
				if(get_qr(qr_FASTCOUNTERDRAIN)) drain *= 4;
                drain = zc_min(-game->get_dcounter(i),drain);
                
                if(game->get_counter(i)>0)
                {
                    game->change_counter(-drain, i);
                    game->change_dcounter(drain, i);
                    
                    if(game->get_dcounter(i) > 0)  // Better safe
                        game->set_dcounter(0, i);
                }
                else
                {
                    game->set_dcounter(0, i);
                    game->set_counter(0, i);
                }
            }
        }
        
        if((sfx_to_use) && !lensclk && (i<2 || i==4)) // Life, Rupees and Magic
            sfx(sfx_to_use);
    }
}

#define F7 46+7
void game_loop()
{
	while(true)
	{
		GameFlags &= ~GAMEFLAG_RESET_GAME_LOOP;
		genscript_timing = SCR_TIMING_START_FRAME;
		if (midi_suspended==midissuspRESUME )
		{
			if (unsigned(currmidi) < MAXMIDIS)
			{
				int32_t digi_vol, midi_vol;
			
				get_volume(&digi_vol, &midi_vol);
				zc_stop_midi();
				// Resumes what was playing, which a replay can't know.
				MusicRequestScope unrecorded(std::nullopt);
				jukebox(currmidi);
				zc_set_volume(digi_vol, midi_vol);
				zc_midi_seek(paused_midi_pos);
			}
			midi_suspended = midissuspNONE;
		}

		runDrunkRNG();
		clear_darkroom_bitmaps();
		Hero.check_platform_ffc();
		
		// Three kinds of freezes: freeze, freeze_message, freeze_ffc
		
		// freeze_message if message is being printed && qr_MSGFREEZE is on,
		// or if a message is being prepared && qr_MSGDISAPPEAR is on.
		freeze_message = get_qr(qr_MSGFREEZE)
			&& ((intropos && intropos<72)
				|| (!msgstr::nofreeze && (msgstr::active || (msgstr::linked_clk && get_qr(qr_MSGDISAPPEAR)))));
		if (!get_qr(qr_SCRIPTDRAWSFROZENMSG))
			FFCore.skipscriptdraws = freeze_message;
		if(!freeze_message || get_qr(qr_SCRIPTDRAWSFROZENMSG))
		{
			if ( !FFCore.system_suspend[susptSCRIPDRAWCLEAR] ) script_drawing_commands.Clear();
		}
		FFCore.runGenericPassiveEngine(SCR_TIMING_START_FRAME);
		trigger_log_start_frame();
		
		if(fadeclk>=0 && !freeze_message)
		{
			if(fadeclk==0 && cur_screen<128)
				blockpath=false;
				
			--fadeclk;
		}

		// Messages also freeze FF combos.
		freeze_ffc = freeze_message;
		freeze_general = false;

		if (auto camera_effect = get_active_camera_effect(); camera_effect && camera_effect->freeze_game)
		{
			freeze_ffc = true;
			freeze_general = true;
			tick_camera_effect();
		}
		else
		{
			// TODO: this is an expensive loop due to touching the memory of every combo position. ~5%
			// of the game loop for z3.zplay.
			//
			// It could be fixed by running some code on every change of a combo data to update the
			// `freeze_general` / `freeze_ffc` states, instead of doing it all here every frame. Part of the solution is using
			// these:
			//
			//   - screen_combo_modify_postroutine
			//   - screen_combo_modify_post
			//
			// ... but that doesn't handle _every_ change to combo data.
			// (ex: rpos_handle_t::increment_data()), so that needs to be resolved first.
			for_every_combo([&](const auto& handle) {
				if (handle.ctype() == cSCREENFREEZE)
					freeze_general = true;
				if (handle.ctype() == cSCREENFREEZEFF)
					freeze_ffc = true;
			}, true);
		}

		if (!freeze_holdup && !freeze_general && !freeze_message && !FFCore.system_suspend[susptGUYS])
		{
			for (auto counters : activation_counters)
				for (auto q : counters)
					if (q.second > 0)
						q.second -= 1;
		}
		if ( !FFCore.system_suspend[susptCOMBOANIM] )
		{
			animate_combos();
			cpos_update();
		}
		run_gswitch_timers();
		FFCore.runGenericPassiveEngine(SCR_TIMING_POST_COMBO_ANIM);
		if ( !FFCore.system_suspend[susptCONTROLSTATE] ) load_control_state();
		FFCore.runGenericPassiveEngine(SCR_TIMING_POST_POLL_INPUT);

		update_slopes();
		if(!freeze_ffc)
		{
			update_freeform_combos();
		}
		
		FFCore.runGenericPassiveEngine(SCR_TIMING_POST_FFCS);
		// Arbitrary Rule 637: neither 'freeze_general' nor 'freeze_ffc' freeze the global script.
		if (!FFCore.system_suspend[susptGLOBALGAME] && !freeze_message && FFCore.doscript(ScriptType::Global, GLOBAL_SCRIPT_GAME))
		{
			ZScriptVersion::RunScript(ScriptType::Global, GLOBAL_SCRIPT_GAME, GLOBAL_SCRIPT_GAME);
		}
		FFCore.runGenericPassiveEngine(SCR_TIMING_POST_GLOBAL_ACTIVE);
		if(!FFCore.system_suspend[susptHEROACTIVE] && !freeze_message && FFCore.doscript(ScriptType::Hero) && quest_format[vZelda] >= 0x255)
		{
			ZScriptVersion::RunScript(ScriptType::Hero, SCRIPT_HERO_ACTIVE);
		}
		FFCore.runGenericPassiveEngine(SCR_TIMING_POST_PLAYER_ACTIVE);
		if(!FFCore.system_suspend[susptDMAPSCRIPT] && !freeze_message && FFCore.doscript(ScriptType::DMap) && quest_format[vZelda] >= 0x255)
		{
			ZScriptVersion::RunScript(ScriptType::DMap, DMaps[cur_dmap].active_scrconfig.script,cur_dmap);
		}
		FFCore.runGenericPassiveEngine(SCR_TIMING_POST_DMAPDATA_ACTIVE);
		if(!FFCore.system_suspend[susptDMAPSCRIPT] && !freeze_message && FFCore.doscript(ScriptType::ScriptedPassiveSubscreen) && quest_format[vZelda] >= 0x255)
		{
			ZScriptVersion::RunScript(ScriptType::ScriptedPassiveSubscreen, DMaps[cur_dmap].passive_sub_scrconfig.script,cur_dmap);
		}
		FFCore.runGenericPassiveEngine(SCR_TIMING_POST_DMAPDATA_PASSIVESUBSCREEN);
		if ( !FFCore.system_suspend[susptCOMBOSCRIPTS] && !freeze_message && quest_format[vZelda] >= 0x255 )
		{
			FFCore.combo_script_engine(false);    
		}
		FFCore.runGenericPassiveEngine(SCR_TIMING_POST_COMBOSCRIPT);
		
		
		if(!freeze_general && !freeze_message)
		{
			if ( !FFCore.system_suspend[susptMOVINGBLOCKS] )  mblock2.animate(0);
			FFCore.runGenericPassiveEngine(SCR_TIMING_POST_PUSHBLOCK);
			if ( !FFCore.system_suspend[susptITEMSPRITESCRIPTS] )  FFCore.itemSpriteScriptEngine();
			FFCore.runGenericPassiveEngine(SCR_TIMING_POST_ITEMSPRITE_SCRIPT);
			if ( !FFCore.system_suspend[susptITEMS] ) items.animate();
		
			//Can't be called in items.animate(), as ZQuest also uses this function.
			if ( !FFCore.system_suspend[susptCONVEYORSITEMS] ) items.check_conveyor();
			FFCore.runGenericPassiveEngine(SCR_TIMING_POST_ITEMSPRITE_ANIMATE);
			if ( !FFCore.system_suspend[susptGUYS] ) guys.animate();
			FFCore.runGenericPassiveEngine(SCR_TIMING_POST_NPC_ANIMATE);
			if ( !FFCore.system_suspend[susptROAMINGITEM] ) roaming_item();
			if ( !FFCore.system_suspend[susptDRAGGINGITEM] ) dragging_item();
			if ( !FFCore.system_suspend[susptEWEAPONS] ) Ewpns.animate();
			FFCore.runGenericPassiveEngine(SCR_TIMING_POST_EWPN_ANIMATE);
			if ( !FFCore.system_suspend[susptEWEAPONSCRIPTS] ) FFCore.eweaponScriptEngine();
			FFCore.runGenericPassiveEngine(SCR_TIMING_POST_EWPN_SCRIPT);
			
			
			if ( !FFCore.system_suspend[susptONEFRAMECONDS] )  clear_script_one_frame_conditions(); //clears npc->HitBy[] for this frame: the timing on this may need adjustment. 
			
			if ( get_qr(qr_OLD_ITEMDATA_SCRIPT_TIMING) && !FFCore.system_suspend[susptITEMSCRIPTENGINE] )
				FFCore.itemScriptEngine(); //run before lweapon scripts
			FFCore.runGenericPassiveEngine(SCR_TIMING_POST_OLD_ITEMDATA_SCRIPT);
			if ( !FFCore.system_suspend[susptHERO] )
			{
				for(int32_t i = 0; i < (gofast ? 8 : 1); i++)
				{
					if(Hero.animate(0))
					{
						if(!Quit)
						{
							replay_step_comment("hero died");
							Quit = qGAMEOVER;
							if (unsigned(QMisc.savemenu_game_over-1) < NUM_SAVE_MENUS && QMisc.save_menus[QMisc.savemenu_game_over-1].is_valid())
							{
								QMisc.save_menus[QMisc.savemenu_game_over-1].run();
								// Quit should be changed to something else by this menu, always
								replay_step_quit(Quit);
							}
						}
						
						return;
					}
					else Hero.post_animate();
					if(GameFlags & GAMEFLAG_RESET_GAME_LOOP) break; //break the for()
				}

				if (!screenscrolling && !HeroInWhistleWarp())
				{
					if (has_active_camera_effect())
						tick_camera_effect();
					else
						tick_viewport_follow();
				}

				if(GameFlags & GAMEFLAG_RESET_GAME_LOOP) continue; //continue the game_loop while(true)
			}
			FFCore.runGenericPassiveEngine(SCR_TIMING_POST_PLAYER_ANIMATE);
			if ( !get_qr(qr_OLD_ITEMDATA_SCRIPT_TIMING) && !FFCore.system_suspend[susptITEMSCRIPTENGINE] )
				FFCore.itemScriptEngine(); //run before lweapon scripts
			FFCore.runGenericPassiveEngine(SCR_TIMING_POST_NEW_ITEMDATA_SCRIPT);
			
			//FFCore.itemScriptEngine(); //run before lweapon scripts
			Hero.cleanupByrna(); //Prevent sfx glitches with Cane of Byrna if it fails to initialise; ported from 2.53. -Z
			if ( !FFCore.system_suspend[susptMAGICCAST] ) do_magic_casting();
			FFCore.runGenericPassiveEngine(SCR_TIMING_POST_CASTING);
			//perhaps add sprite.waitdraw, and call sprite script here too?
			//FFCore.lweaponScriptEngine();
			if ( !FFCore.system_suspend[susptLWEAPONS] ) Lwpns.animate();
			FFCore.runGenericPassiveEngine(SCR_TIMING_POST_LWPN_ANIMATE);
			
			//FFCore.lweaponScriptEngine();
			
			if ( !FFCore.system_suspend[susptDECORATIONS] ) decorations.animate();
			if ( !FFCore.system_suspend[susptPARTICLES] ) particles.animate();
			FFCore.runGenericPassiveEngine(SCR_TIMING_POST_DECOPARTICLE_ANIMATE);
			if ( !FFCore.system_suspend[susptHOOKSHOT] ) update_hookshot();
			
			if(conveyclk<=0)
			{
				conveyclk=3;
			}
			
			--conveyclk;
			if ( !FFCore.system_suspend[susptCOLLISIONS] ) check_collisions();
			if ( !FFCore.system_suspend[susptLAKES] ) dryuplake();
			if ( !FFCore.system_suspend[susptPALCYCLE] ) cycle_palette();
			FFCore.runGenericPassiveEngine(SCR_TIMING_POST_COLLISIONS_PALETTECYCLE);
		}
		else if(freeze_message)
		{
			FFCore.runGenericPassiveEngine(SCR_TIMING_POST_ITEMSPRITE_ANIMATE);
			for(int32_t i=0; i<guys.Count(); i++)
			{
				if(((enemy*)guys.spr(i))->ignore_msg_freeze())
				{
					if ( !FFCore.system_suspend[susptGUYS] ) guys.spr(i)->animate(i);
				}
			}
			FFCore.runGenericPassiveEngine(SCR_TIMING_POST_NPC_ANIMATE);
		}

		FFCore.runGenericPassiveEngine(SCR_TIMING_WAITDRAW);
		if (!FFCore.system_suspend[susptGLOBALGAME] && FFCore.waitdraw(ScriptType::Global, GLOBAL_SCRIPT_GAME))
		{
			ZScriptVersion::RunScript(ScriptType::Global, GLOBAL_SCRIPT_GAME, GLOBAL_SCRIPT_GAME);
			FFCore.waitdraw(ScriptType::Global, GLOBAL_SCRIPT_GAME) = false;
		}
		FFCore.runGenericPassiveEngine(SCR_TIMING_POST_GLOBAL_WAITDRAW);
		if ( !FFCore.system_suspend[susptHEROACTIVE] && FFCore.waitdraw(ScriptType::Hero) && quest_format[vZelda] >= 0x255 )
		{
			ZScriptVersion::RunScript(ScriptType::Hero, SCRIPT_HERO_ACTIVE);
			FFCore.waitdraw(ScriptType::Hero) = false;
		}
		FFCore.runGenericPassiveEngine(SCR_TIMING_POST_PLAYER_WAITDRAW);
		if ( !FFCore.system_suspend[susptDMAPSCRIPT] && FFCore.waitdraw(ScriptType::DMap) && quest_format[vZelda] >= 0x255 )
		{
			ZScriptVersion::RunScript(ScriptType::DMap, DMaps[cur_dmap].active_scrconfig.script,cur_dmap);
			FFCore.waitdraw(ScriptType::DMap) = false;
		}
		FFCore.runGenericPassiveEngine(SCR_TIMING_POST_DMAPDATA_ACTIVE_WAITDRAW);
		if ( (!( FFCore.system_suspend[susptDMAPSCRIPT] )) && FFCore.waitdraw(ScriptType::ScriptedPassiveSubscreen) && quest_format[vZelda] >= 0x255 )
		{
			ZScriptVersion::RunScript(ScriptType::ScriptedPassiveSubscreen, DMaps[cur_dmap].passive_sub_scrconfig.script,cur_dmap);
			FFCore.waitdraw(ScriptType::ScriptedPassiveSubscreen) = false;
		}
		FFCore.runGenericPassiveEngine(SCR_TIMING_POST_DMAPDATA_PASSIVESUBSCREEN_WAITDRAW);
		
		if (quest_format[vZelda] >= 0x255 && !FFCore.system_suspend[susptSCREENSCRIPTS])
		{
			for_every_base_screen_in_region([&](mapscr* scr, unsigned int, unsigned int) {
				if (scr->scrconfig.script != 0 && FFCore.doscript(ScriptType::Screen, scr->screen) && FFCore.waitdraw(ScriptType::Screen, scr->screen))
				{
					ZScriptVersion::RunScript(ScriptType::Screen, scr->scrconfig.script, scr->screen);  
					FFCore.waitdraw(ScriptType::Screen, scr->screen) = 0;
				}
			});
		}
		FFCore.runGenericPassiveEngine(SCR_TIMING_POST_SCREEN_WAITDRAW);
		
		for_every_ffc([&](const ffc_handle_t& ffc_handle) {
			if (FFCore.waitdraw(ScriptType::FFC, ffc_handle.ffc_id))
			{
				if (ffc_handle.ffc->scrconfig.script != 0 && !FFCore.system_suspend[susptFFCSCRIPTS] )
				{
					ZScriptVersion::RunScript(ScriptType::FFC, ffc_handle.ffc->scrconfig.script, ffc_handle.ffc_id);
					FFCore.waitdraw(ScriptType::FFC, ffc_handle.ffc_id) = false;
				}
			}
		});
		FFCore.runGenericPassiveEngine(SCR_TIMING_POST_FFC_WAITDRAW);
		
		if ( !FFCore.system_suspend[susptCOMBOSCRIPTS] && quest_format[vZelda] >= 0x255 )
		{
			FFCore.combo_script_engine(false, true);    
		}
		FFCore.runGenericPassiveEngine(SCR_TIMING_POST_COMBO_WAITDRAW);
		
		//Waitdraw for item scripts. 
		if ( !FFCore.system_suspend[susptITEMSCRIPTENGINE] ) FFCore.itemScriptEngineOnWaitdraw();
		FFCore.runGenericPassiveEngine(SCR_TIMING_POST_ITEM_WAITDRAW);
		
		//Sprite scripts on Waitdraw in order of : npc, ewpn, lwpn, itemsprite
		if ( !FFCore.system_suspend[susptNPCSCRIPTS] ) FFCore.npcScriptEngineOnWaitdraw();
		FFCore.runGenericPassiveEngine(SCR_TIMING_POST_NPC_WAITDRAW);
		if ( !FFCore.system_suspend[susptEWEAPONSCRIPTS] ) FFCore.eweaponScriptEngineOnWaitdraw();
		FFCore.runGenericPassiveEngine(SCR_TIMING_POST_EWPN_WAITDRAW);
		if ( !FFCore.system_suspend[susptLWEAPONSCRIPTS] ) FFCore.lweaponScriptEngineOnWaitdraw();
		FFCore.runGenericPassiveEngine(SCR_TIMING_POST_LWPN_WAITDRAW);
		if ( !FFCore.system_suspend[susptITEMSPRITESCRIPTS] ) FFCore.itemSpriteScriptEngineOnWaitdraw();
		FFCore.runGenericPassiveEngine(SCR_TIMING_POST_ITEMSPRITE_WAITDRAW);

		// When opening the active subscreen (dosubscr called via Hero.animate() above), the
		// previous frame is used as the background to crawl the passive and active subscreens over.
		// Normally framebuf would contain the passive subscreen too, so if the passive subscreen is
		// transparent this could create a problem in scrolling regions (the passive subscreen would
		// appear twice). To resolve this, we also draw everything except the passive subscreen to
		// another bitmap: framebuf_no_passive_subscreen.
		// All this happens only when in extended height mode, since otherwise the passive subscreen
		// will have a solid background and thus the duplication can't be seen. So no need to do the
		// extra work in that case.
		bool drawPassiveSubscreenSeparate = false;
		if ( !FFCore.system_suspend[susptSCREENDRAW] )
		{
			// Only supported when the nesfix qr_SUBSCREENOVERSPRITES is on. Otherwise, there'd be
			// too much double drawing.
			drawPassiveSubscreenSeparate = is_extended_height_mode() && get_qr(qr_SUBSCREENOVERSPRITES);
			draw_screen(true, true, drawPassiveSubscreenSeparate);
		}
		else FFCore.runGenericPassiveEngine(SCR_TIMING_POST_DRAW);

		msgstr::draw_icons(drawPassiveSubscreenSeparate);
		
		if(!freeze_general)
			msgstr::run_intro();
		
		if(dmapmsgclk>0)
		{
			Hero.Freeze();
			
			if(dmapmsgclk<=50)
			{
				--dmapmsgclk;
			}
		}
		
		if(dmapmsgclk==1)
		{
			Hero.finishedmsg();
			dmapmsgclk=0;
			introclk=72;
			msgstr::clear_display_bmps();
			//    clear_bitmap(pricesdisplaybuf);
		}
		
		FFCore.runGenericPassiveEngine(SCR_TIMING_POST_STRINGS);
		
		if(!freeze_general)
		{
			if(introclk==0 || (introclk>=72 && dmapmsgclk==0))
			{
				msgstr::run();
				if(GameFlags & GAMEFLAG_RESET_GAME_LOOP) continue; //continue the game_loop while(true)
			}
			do_dcounters();
			
			if (!freeze_message)
			{
				if (current_item(itype_heartring))
				{
					int32_t itemid = current_item_id(itype_heartring);
					auto const& itm = get_item_data(itemid);
					int32_t fskip = itm.misc2;
					
					if(fskip == 0 || global_frame % fskip == 0)
						game->set_life(zc_min(game->get_life() + itm.misc1, game->get_maxlife()));
				}
				if (current_item(itype_magicring))
				{
					int32_t itemid = current_item_id(itype_magicring);
					auto const& itm = get_item_data(itemid);
					int32_t fskip = itm.misc2;
					
					if(fskip == 0 || global_frame % fskip == 0)
					{
						game->set_magic(zc_min(game->get_magic() + itm.misc1, game->get_maxmagic()));
					}
				}
				if (current_item(itype_wallet))
				{
					int32_t itemid = current_item_id(itype_wallet);
					auto const& itm = get_item_data(itemid);
					int32_t fskip = itm.misc2;
					
					if(fskip == 0 || global_frame % fskip == 0)
					{
						game->set_rupies(zc_min(game->get_rupies() + itm.misc1, game->get_maxcounter(1)));
					}
				}
				if (current_item(itype_bombbag))
				{
					int32_t itemid = current_item_id(itype_bombbag);
					auto const& itm = get_item_data(itemid);
					
					if (itm.misc1)
					{
						int32_t fskip = itm.misc2;
						
						if(fskip == 0 || global_frame % fskip == 0)
						{
							game->set_bombs(zc_min(game->get_bombs() + itm.misc1, game->get_maxbombs()));
						}
						
						if((itm.flags & item_flag1) && zinit.bomb_ratio)
						{
							int32_t ratio = zinit.bomb_ratio;
							
							fskip = itm.misc2 * ratio;
							
							if(fskip == 0 || global_frame % fskip == 0)
							{
								game->set_sbombs(zc_min(game->get_sbombs() + zc_max(itm.misc1 / ratio, 1), game->get_maxbombs() / ratio));
							}
						}
					}
				}
				if (current_item(itype_quiver) && game->get_arrows() != game->get_maxarrows())
				{
					int32_t itemid = current_item_id(itype_quiver);
					auto const& itm = get_item_data(itemid);
					int32_t fskip = itm.misc2;
					
					if (fskip == 0 || global_frame % fskip == 0)
					{
						game->set_arrows(zc_min(game->get_arrows() + itm.misc1, game->get_maxarrows()));
					}
				}
			}
			// In extended height mode, the lens effect has to be done before drawing the subscreen.
			if(!is_in_scrolling_region() && lensclk && !FFCore.system_suspend[susptLENS])
			{
				draw_lens_over(framebuf);
				if (drawPassiveSubscreenSeparate)
					draw_lens_over(framebuf_no_passive_subscreen);
				--lensclk;
			}

			// By default, this is 56 pixels tall. In extended height mode it is 0. Scripts might set their own viewport
			// height, so this math also supports that.
			playing_field_offset = std::max(0, 232 - viewport.h);

			// Earthquake!
			if(quakeclk>0 && !FFCore.system_suspend[susptQUAKE] )
			{
				playing_field_offset += (int32_t)(zc::math::Sin((double)(--quakeclk*2-global_frame)) * 4);
			}
			
		if ( previous_DMap != cur_dmap )
		{
			FFCore.initZScriptDMapScripts();
			FFCore.initZScriptScriptedActiveSubscreen();
			previous_DMap = cur_dmap;
		}
			// Other effects in zc_sys.cpp
		}

		FFCore.runGenericPassiveEngine(SCR_TIMING_END_FRAME);
		break;
	}
}

void runDrunkRNG(){
	//Runs the RNG for drunk for each control which makes use of drunk toggling. 
	//Index 0-10 refer to control_state[0]-[10]
	for(int32_t i = 0; i<sizeof(drunk_toggle_state); i++){
		if((!(global_frame%((zc_oldrand(&drunk_rng)%100)+1)))&&(zc_oldrand(&drunk_rng)%MAXDRUNKCLOCK<Hero.DrunkClock())){
			drunk_toggle_state[i] = (zc_oldrand(&drunk_rng)%2)?true:false;
		} else {
			drunk_toggle_state[i] = false;
		}
	}
}

int32_t get_currdmap()
{
	return cur_dmap;
}

int32_t get_dlevel()
{
    return dlevel;
}

int32_t get_currscr()
{
    return cur_screen;
}

int32_t get_currmap()
{
    return cur_map;
}

int32_t get_homescr()
{
    return home_screen;
}

int32_t get_bmaps(int32_t si)
{
    return game->bmaps.get(si);
}

bool no_subscreen()
{
    return (hero_scr->flags3&fNOSUBSCR)!=0;
}

bool isUserTinted()
{
	return palette_user_tinted;
}
void isUserTinted(bool state)
{
	palette_user_tinted = state;
}

enum { colourNONE, colourGREY, colourRED, colourGREEN, colourBLUE, colourVIOLET, colourTEAL, colourAMBER, colourCYAN };
enum { baseUNIFORM, baseDISTRIBUTED = 1000 };
enum { tint_r, tint_g, tint_b, tint_bool_dist};

int16_t lastCustomTint[4] = {0,0,0,0}; // The current custom tint information. 0/1/2: R/G/B, 3: Base

static constexpr std::array<double, 256> make_grey_weights(double weight)
{
	std::array<double, 256> weights{};
	for (int i = 0; i < 256; i++)
		weights[i] = weight * i;
	return weights;
}

// Weighted greyscale of a color: 0.299*r + 0.587*g + 0.114*b, rounded down.
//
// Written out as plain arithmetic, the result depends on the architecture: arm64 fuses a
// multiply and an add into one operation, which rounds differently for some colors. So
// the products come from tables built at compile time, and the sum is done in a fixed
// order. This gives what x64 always has.
static int32_t distributed_grey(RGB c)
{
	static constexpr auto weights_r = make_grey_weights(0.299);
	static constexpr auto weights_g = make_grey_weights(0.587);
	static constexpr auto weights_b = make_grey_weights(0.114);

	volatile double rg = weights_r[c.r] + weights_g[c.g];
	return rg + weights_b[c.b];
}

void shiftColour(int32_t rshift, int32_t gshift, int32_t bshift, int32_t base)
{
	for(int32_t i=0; i <= 0xEF; i++)
	{
		if(base==baseUNIFORM){//Recolor the palette to uniform greyscale before tinting
			int32_t grey = (RAMpal[i].r+RAMpal[i].g+RAMpal[i].b)/3;
			RAMpal[i] = _RGB(grey,grey,grey);
		} else if(base==baseDISTRIBUTED){//Recolor the palette to distributed greyscale before tinting
			int32_t grey = distributed_grey(RAMpal[i]);
			RAMpal[i] = _RGB(grey,grey,grey);
		}
		//Bit-shifting negatives throws errors. If negative, shift in the other direction.
		if(rshift>=0){
			RAMpal[i].r = zc_min(RAMpal[i].r >> rshift,255);
		} else {
			RAMpal[i].r = zc_min(RAMpal[i].r << -rshift,255);
		}
		if(gshift>=0){
			RAMpal[i].g = zc_min(RAMpal[i].g >> gshift,255);
		} else {
			RAMpal[i].g = zc_min(RAMpal[i].g << -gshift,255);
		}
		if(bshift>=0){
			RAMpal[i].b = zc_min(RAMpal[i].b >> bshift,255);
		} else {
			RAMpal[i].b = zc_min(RAMpal[i].b << -bshift,255);
		}
	}
}

void addColour(int32_t radd, int32_t gadd, int32_t badd, int32_t base)
{
	for(int32_t i=0; i <= 0xEF; i++)
	{
		if(base==baseUNIFORM){//Recolor the palette to uniform greyscale before tinting
			int32_t grey = (RAMpal[i].r+RAMpal[i].g+RAMpal[i].b)/3;
			RAMpal[i] = _RGB(grey,grey,grey);
		} else if(base==baseDISTRIBUTED){//Recolor the palette to distributed greyscale before tinting
			int32_t grey = distributed_grey(RAMpal[i]);
			RAMpal[i] = _RGB(grey,grey,grey);
		}
		//Add the r/g/b adds to the r/g/b values, clamping between 0 and 255.
		RAMpal[i].r = vbound(RAMpal[i].r + radd,0,255);
		RAMpal[i].g = vbound(RAMpal[i].g + gadd,0,255);
		RAMpal[i].b = vbound(RAMpal[i].b + badd,0,255);
	}
}

void doGFXMonohue(int32_t _r, int32_t _g, int32_t _b, bool m)
{
	if(isUserTinted()) { // A tint already is active. Tint should then cascade.
		//Restore RAMpal
		memcpy(RAMpal, tempgreypal, PAL_SIZE*sizeof(RGB));
		//Add the current tint parameters to the previous ones
		lastCustomTint[0] = vbound(lastCustomTint[0]+_r,-32768,32767);
		lastCustomTint[1] = vbound(lastCustomTint[1]+_g,-32768,32767);
		lastCustomTint[2] = vbound(lastCustomTint[2]+_b,-32768,32767);
		//Force the base to the new base; bases do NOT cascade, they override.
		lastCustomTint[3] = m?baseDISTRIBUTED:baseUNIFORM;
		//Color with the new args
		addColour(lastCustomTint[0],lastCustomTint[1],lastCustomTint[2],lastCustomTint[3]);
	} else { // No tint is active.
		memcpy(tempgreypal, RAMpal, PAL_SIZE*sizeof(RGB));//Back up RAMpal into tempgreypal
		lastCustomTint[0] = _r;
		lastCustomTint[1] = _g;
		lastCustomTint[2] = _b;
		lastCustomTint[3] = m?baseDISTRIBUTED:baseUNIFORM;
		addColour(_r,_g,_b,m?baseDISTRIBUTED:baseUNIFORM);
	}
	isUserTinted(true);
	refreshpal = true;
}

void doTint(int32_t _r, int32_t _g, int32_t _b)
{
	if(isUserTinted()) { // A tint already is active. Tint should then cascade.
		//Restore RAMpal
		memcpy(RAMpal, tempgreypal, PAL_SIZE*sizeof(RGB));
		//Add the current tint parameters to the previous ones
		lastCustomTint[0] = vbound(lastCustomTint[0]+_r,-32768,32767);
		lastCustomTint[1] = vbound(lastCustomTint[1]+_g,-32768,32767);
		lastCustomTint[2] = vbound(lastCustomTint[2]+_b,-32768,32767);
		//Force the base to the new base; bases do NOT cascade, they override.
		lastCustomTint[3] = -1;
		//Color with the new args
		addColour(lastCustomTint[0],lastCustomTint[1],lastCustomTint[2],lastCustomTint[3]);
	} else { // No tint is active
		memcpy(tempgreypal, RAMpal, PAL_SIZE*sizeof(RGB));//Back up RAMpal into tempgreypal
		lastCustomTint[0] = _r;
		lastCustomTint[1] = _g;
		lastCustomTint[2] = _b;
		lastCustomTint[3] = -1;
		addColour(_r,_g,_b,-1);
	}
	isUserTinted(true);
	refreshpal = true;
}

void doClearTint()
{
	//If a color mode was active, restore RAMpal from the backup
	if(isUserTinted()){
		memcpy(RAMpal, tempgreypal, PAL_SIZE*sizeof(RGB));
		isUserTinted(false);
		refreshpal = true;
	}
}

void restoreTint(){
	if(isUserTinted()){
		memcpy(RAMpal, tempgreypal, PAL_SIZE*sizeof(RGB));
		addColour(lastCustomTint[0],lastCustomTint[1],lastCustomTint[2],lastCustomTint[3]);
		refreshpal = true;
	}
}

void refreshTints()
{
	restoreTint();
}

int32_t getTint(int32_t color)
{
	return lastCustomTint[color];
}

bool screenIsScrolling()
{
    return screenscrolling;
}

int32_t isFullScreen()
{
    return !is_windowed_mode();
}

static bool load_replay_file_deffered_called = false;
static std::string load_replay_file_filename;
static ReplayMode load_replay_file_mode;
static int load_replay_file_frame = -1;
// Because using "Load Replay" GUI menu can happen while another replay is
// within an inner game-loop (like scrollscr), which can bleed the old replay
// into the new one if `replay_start` is called from the GUI control code.
// Instead, save the information needed to call load_replay_file later.
void load_replay_file_deferred(ReplayMode mode, std::string replay_file, int frame)
{
	load_replay_file_deffered_called = true;
	load_replay_file_mode = mode;
	load_replay_file_filename = replay_file;
	load_replay_file_frame = frame;
}

// State for -replay-batch: a list of replays run sequentially in one process. Each entry
// may carry its own frame limit (-1 = run to completion), so per-replay -frame / max
// duration limits are honored in batch mode.
struct ReplayBatchEntry
{
	std::string path;
	int frame;
};
static std::vector<ReplayBatchEntry> replay_batch_queue;
static size_t replay_batch_pos = 0;
static bool replay_batch_initialized = false;
static ReplayMode replay_batch_mode = ReplayMode::Assert;

bool replay_batch_load_next()
{
	if (replay_batch_queue.empty())
		return false;
	if (++replay_batch_pos >= replay_batch_queue.size())
		return false;

	// Reuse the same mechanism the GUI "Load Replay" uses to swap replays mid-session:
	// defer the load to the safe point at the top of the main loop, and break out of the
	// current game loop with qRESET.
	const ReplayBatchEntry& entry = replay_batch_queue[replay_batch_pos];
	load_replay_file_deferred(replay_batch_mode, entry.path, entry.frame);
	Quit = qRESET;
	return true;
}

static bool current_session_is_replay = false;
static void load_replay_file(ReplayMode mode, std::string replay_file, int frame)
{
	ASSERT(mode == ReplayMode::Replay || mode == ReplayMode::Assert || mode == ReplayMode::Update);

	if (!replay_start(mode, replay_file, frame))
	{
		// replay_start leaves replay mode Off on failure, so no replay_quit() is needed.
		Z_error("Failed to load replay file: %s\n", replay_file.c_str());

		// A modal dialog would block forever in headless runs (e.g. -replay-batch).
		if (!is_headless())
		{
			enter_sys_pal();
			InfoDialog("Error loading replay", fmt::format("Could not load replay file:\n{}", replay_file)).show();
			exit_sys_pal();
		}

		testingqst_name = "";

		if (!load_replay_file_deffered_called)
		{
			// This was called from the CLI, so abort.
			abort();
		}
		return;
	}

	std::string qst_meta = replay_get_meta_str("qst");
	util::legacy_path_to_utf8(qst_meta);
	testingqst_name = qst_meta;
	// If the path resolved relative to the .zplay file exists, use that instead.
	if (!std::filesystem::path(qst_meta).is_absolute())
	{
		auto resolved_qst = std::filesystem::path(replay_file).parent_path() / qst_meta;
#ifdef __EMSCRIPTEN__
		if (em_is_lazy_file(resolved_qst))
		{
			em_fetch_file(resolved_qst);
		}
#endif
		if (std::filesystem::is_regular_file(resolved_qst))
		{
			testingqst_name = resolved_qst.string();
		}
	}

	// TODO: consolidate code from load_quest to resolve a quest file path.
	if (std::filesystem::path(qst_meta).is_relative() && !std::filesystem::is_regular_file(testingqst_name))
	{
		fs::path qstpath_fs = fs::path(qstdir) / fs::path(qst_meta);
#ifdef __EMSCRIPTEN__
		if (em_is_lazy_file(qstpath_fs))
		{
			em_fetch_file(qstpath_fs);
		}
#endif
		if (std::filesystem::is_regular_file(qstpath_fs))
			testingqst_name = qstpath_fs.string();
	}

	if (!std::filesystem::is_regular_file(testingqst_name))
	{
		Z_error("File not found: %s\n", testingqst_name.c_str());

		// A modal dialog would block forever in headless runs (e.g. -replay-batch).
		if (!is_headless())
		{
			enter_sys_pal();
			InfoDialog("Error loading replay", fmt::format("File not found: {}", testingqst_name)).show();
			exit_sys_pal();
		}

		replay_quit();
		testingqst_name = "";

		if (!load_replay_file_deffered_called)
		{
			// This was called from the CLI, so abort.
			abort();
		}
		return;
	}

	if (replay_get_meta_bool("test_mode"))
	{
		testingqst_dmap = replay_get_meta_int("starting_dmap");
		testingqst_screen = replay_get_meta_int("starting_scr");
		testingqst_retsqr = replay_get_meta_int("starting_retsqr");
		testingqst_init_data = replay_get_meta_str("init_data");
		use_testingst_start = true;
	}
	else
	{
		use_testingst_start = false;
		testingqst_init_data.clear();
	}

	if (strlen(zc_get_config("zeldadx", "replay_snapshot", "")) > 0)
		replay_add_snapshot_frame(zc_get_config("zeldadx", "replay_snapshot", ""));

	// Older quests don't initialize all sections themselves, so defaults are set for some things by loading the default quest.
	// So do that here, since not all code paths to this will have done it already.
	// init_NES_mode();
}

void zc_game_srand(int seed, zc_randgen* rng)
{
	if (rng == nullptr)
		rng = zc_get_default_rand();

	if (replay_is_active())
		replay_set_rng_seed(rng, seed);
	else
		zc_srand(seed, rng);
}


static void allocate_crap()
{
	for(int32_t i=0; i<eMAXGUYS; i++)
	{
		guy_string[i] = new char[64];
	}
	
	for(int32_t i=0; i<NUMSCRIPTFFC; i++)
	{
		ffscripts[i] = new script_data(ScriptType::FFC, i);
	}
	
	for(int32_t i=0; i<NUMSCRIPTITEM; i++)
	{
		itemscripts[i] = new script_data(ScriptType::Item, i);
	}
	
	for(int32_t i=0; i<NUMSCRIPTGUYS; i++)
	{
		guyscripts[i] = new script_data(ScriptType::NPC, i);
	}
	
	for(int32_t i=0; i<NUMSCRIPTSCREEN; i++)
	{
		screenscripts[i] = new script_data(ScriptType::Screen, i);
	}
	
	for(int32_t i=0; i<NUMSCRIPTGLOBAL; i++)
	{
		globalscripts[i] = new script_data(ScriptType::Global, i);
	}
	
	for(int32_t i=0; i<NUMSCRIPTHERO; i++)
	{
		playerscripts[i] = new script_data(ScriptType::Hero, i);
	}
	
	for(int32_t i=0; i<NUMSCRIPTWEAPONS; i++)
	{
		lwpnscripts[i] = new script_data(ScriptType::Lwpn, i);
	}
	 for(int32_t i=0; i<NUMSCRIPTWEAPONS; i++)
	{
		ewpnscripts[i] = new script_data(ScriptType::Ewpn, i);
	}
	
	for(int32_t i=0; i<NUMSCRIPTSDMAP; i++)
	{
		dmapscripts[i] = new script_data(ScriptType::DMap, i);
	}
	for(int32_t i=0; i<NUMSCRIPTSITEMSPRITE; i++)
	{
		itemspritescripts[i] = new script_data(ScriptType::ItemSprite, i);
	}
	for(int32_t i=0; i<NUMSCRIPTSCOMBODATA; i++)
	{
		comboscripts[i] = new script_data(ScriptType::Combo, i);
	}
	for(int32_t i=0; i<NUMSCRIPTSGENERIC; i++)
	{
		genericscripts[i] = new script_data(ScriptType::Generic, i);
	}
	for(int32_t i=0; i<NUMSCRIPTSSUBSCREEN; i++)
	{
		subscreenscripts[i] = new script_data(ScriptType::EngineSubscreen, i);
	}
}

static void init_bitmaps()
{
	set_color_depth(8);

	// Note: These will be recreated in apply_qr_rule.
	framebuf  = create_bitmap_ex(8,256,224);
	framebuf_no_passive_subscreen = create_bitmap_ex(8,256,224);
	presentbuf = create_bitmap_ex(8,256,224);
	clear_bitmap(presentbuf);
	darkscr_bmp = create_bitmap_ex(8, 256, 224);
	darkscr_bmp_trans = create_bitmap_ex(8, 256, 224);

	// These are always the largest size that framebuf can be, as a script can change that while its
	// menu is open.
	script_menu_buf = create_bitmap_ex(8, 256, 232);
	f6_menu_buf = create_bitmap_ex(8, 256, 232);

	menu_bmp  = create_bitmap_ex(8,640,480);
	// TODO: old scrolling code is silly and needs a big scrollbuf bitmap.
	scrollbuf_old = create_bitmap_ex(8,512,406);
	scrollbuf = create_bitmap_ex(8,256,176+56);
	screen2   = create_bitmap_ex(8,320,240);
	tmp_scr   = create_bitmap_ex(8,320,240);
	tmp_bmp   = create_bitmap_ex(8,32,32);
	prim_bmp  = create_bitmap_ex(8,512,512);
	pricesdisplaybuf = create_bitmap_ex(8,256, 224);
	lightbeam_bmp = create_bitmap_ex(8, 256, 176);
	
	if(!framebuf || !scrollbuf || !tmp_bmp || !tmp_scr || !screen2
		|| !pricesdisplaybuf || !script_menu_buf || !f6_menu_buf
		|| !msgstr::allocate_bmps())
	{
		Z_error_fatal("Error");
	}
	
	clear_bitmap(lightbeam_bmp);
	clear_bitmap(scrollbuf);
	clear_bitmap(framebuf);
	msgstr::clear_bmps();
	clear_bitmap(pricesdisplaybuf);
	set_clip_state(pricesdisplaybuf, 1);
}

int main(int argc, char **argv)
{
	int test_zc_arg = used_switch(argc, argv, "-test-zc");
	if (test_zc_arg > 0)
		set_headless_mode();
#ifdef ZC_FUZZ
	if (zplayer_fuzz_requested())
		set_headless_mode();
#endif

	qstdir = (char*)malloc(2048);
	qstpath = (char*)malloc(2048);
	qstdir[0] = 0;
	qstpath[0] = 0;
	reset_scripts_hook = zasm_pipeline_shutdown;
	zfix_round_force_nearest = []{ return replay_version_check(0, 23); };

#ifdef _WIN32
	// For purposes of packaging a standalone app.
	if (used_switch(argc, argv, "-package"))
	{
		if (!std::filesystem::exists("zc_args.txt"))
		{
			Z_error_fatal("zc_args.txt does not exist");
		}

		std::vector<std::string> args = util::split_args(read_text_file("zc_args.txt"));
		args.insert(args.begin(), argv[0]);

		argv = new char*[args.size()];
		for (int index = 0; index < args.size(); index++)
		{
			argv[index] = strdup(args[index].c_str());
		}
		argc = args.size();
	}
#endif

	zalleg_setup_allegro(App::zelda, argc, argv);
	// Save the replay when a CHECK fails, so the crash can be played back. This runs before
	// abort(), in normal code, so the program's state is still intact.
	// Real crashes (segfaults, etc.) could do the same from Sentry's crash callback (see
	// zapp_add_crash_cb), but that was decided against: the heap may be corrupted by then,
	// which could corrupt the replay file, and a crash inside the allocator would leave its
	// lock held, so saving would hang and the Sentry report would never be sent.
	// Only on the main thread: worker threads (ex: the JIT compiling scripts) have CHECKs too,
	// and the replay is only safe to read from the main thread.
	static const std::thread::id main_thread_id = std::this_thread::get_id();
	SetCheckFailedHandler([](const char* file, int line, const char* func, const char* condition) {
		std::string message = zalleg_log_check_failure(file, line, func, condition);
		if (std::this_thread::get_id() != main_thread_id)
			return;

		// Another CHECK can fail while handling this one (ex: building the script stack trace).
		// Only the first one gets the extra reporting, to avoid recursing.
		static bool handling;
		if (handling)
			return;
		handling = true;

		std::string script = report_running_script_for_crash();
		if (!script.empty())
		{
			fprintf(stderr, "%s\n", script.c_str());
			al_trace("%s\n", script.c_str());
		}
		replay_save_crash(message);
	});
	zapp_add_crash_cb([]() {
		// Script state is only meaningful when the main thread crashed.
		if (std::this_thread::get_id() == main_thread_id)
			report_running_script_at_crash();
	});
	allocate_crap();
	set_should_zprint_cb([]() {
		return get_qr(qr_SCRIPTERRLOG) || DEVLEVEL > 0;
	});
	zc_log_cb = [](const char* str){
		if (auto debugger = zscript_debugger_get_if_open())
			debugger->AddConsoleMessage(str);
	};

	FFCore.clear_combo_scripts();

	Z_title("ZQuest Classic Player, %s\n", getVersionString());
	
	if(!get_qst_buffers())
	{
		Z_error_fatal("Error");
	}
	load_control_schemes(); // initializes the control schemes

	zplayer_handle_commands();

	init_and_run_main_zplayer_loop();

	zc_exit(0);
	return 0;
}
END_OF_MAIN()

static void init_display()
{
	int argc = zapp_get_argc();
	char** argv = zapp_get_argv();

	int gfx_mode = GFX_AUTODETECT;
	if(used_switch(argc,argv,"-fullscreen") ||
			(!used_switch(argc, argv, "-windowed") && zc_get_config("zeldadx","fullscreen",0)==1))
	{
		gfx_mode = GFX_AUTODETECT_FULLSCREEN;
	}
	else if(used_switch(argc,argv,"-windowed") || zc_get_config("zeldadx","fullscreen",0)==0)
	{
		gfx_mode = GFX_AUTODETECT_WINDOWED;
	}

	// Set in load_game_configs, but may be overriden by -res CLI args.
	int saved_window_width = window_width;
	int saved_window_height = window_height;

	int res_arg = used_switch(argc,argv,"-res");
	if(res_arg && (argc>(res_arg+2)))
	{
		saved_window_width = atoi(argv[res_arg+1]);
		saved_window_height = atoi(argv[res_arg+2]);
	}

	const char* window_title = "ZQuest Classic";
	int window_title_arg = used_switch(argc, argv, "-window-title");
	if (window_title_arg > 0)
		window_title = argv[window_title_arg + 1];

	// This defines the resolution for the GUI (the System menu).
	// The main game bitmap is a smaller resolution defined by framebuf.
	zq_screen_w = 640;
	zq_screen_h = 480;

	// Shader support, for the CRT display filters. Allegro still installs its default
	// shaders with this flag, so all other drawing is unaffected.
	all_set_display_flags(all_get_display_flags() | ALLEGRO_PROGRAMMABLE_PIPELINE);

	// The web canvas is normally the virtual screen size and enlarged by CSS, but the CRT
	// filters need real output pixels - at ~2x scale their scanlines only alias.
	crt_filter_update_web_display_size();

	zalleg_create_window(window_title, gfx_mode, zq_screen_w, zq_screen_h, saved_window_width, saved_window_height);
	zalleg_redraw_display = render_zc;

#ifndef __EMSCRIPTEN__
	if (!all_get_fullscreen_flag() && !is_headless())
	{
		int new_x = zc_get_config("zeldadx","window_x",0);
		int new_y = zc_get_config("zeldadx","window_y",0);
#ifdef ALLEGRO_MACOSX
		if (new_x && new_y)
			al_set_window_position(all_get_display(), new_x, new_y);
#else
		if (new_x == 0 && new_y == 0)
		{
			int window_w = al_get_display_width(all_get_display());
			int window_h = al_get_display_height(all_get_display());

			ALLEGRO_MONITOR_INFO info;
			al_get_monitor_info(0, &info);

			new_x = (info.x2 - info.x1) / 2 - window_w / 2;
			new_y = (info.y2 - info.y1) / 2 - window_h / 2;
		}
		al_set_window_position(all_get_display(), new_x, new_y);
#endif
	}
#endif

	if (is_headless())
	{
		screen = create_bitmap_ex(8, 256, 240);
	}
	else
	{
		// Update with the real display size.
		window_width = al_get_display_width(all_get_display());
		window_height = al_get_display_height(all_get_display());

		for (int q = 0; q < NUM_ZCMOUSE; q++)
			zcmouse[q] = NULL;
		load_mouse();
	}

	for(int32_t i=240; i<256; i++)
		RAMpal[i]=pal_gui[i];

	zc_set_palette(RAMpal);
	hw_palette = &RAMpal;
	clear_to_color(screen, BLACK);
}

// Brings up the parts of the engine that starting a game depends.
void init_zplayer_for_test()
{
	if (framebuf)
		return;

	load_game_configs();
	init_bitmaps();
	zcmusic_init();
	zcmixer = zcmixer_create();
	set_color_conversion(COLORCONV_NONE);
	zscriptDrawingRenderTarget = new ZScriptDrawingRenderTarget();
	Z_init_sound();
	init_display();
	render_zc();
	fix_dialogs();
	saves_init();
}

void init_and_run_main_zplayer_loop()
{
	int argc = zapp_get_argc();
	char** argv = zapp_get_argv();

	// TODO: can't move to zplayer_handle_commands b/c doesn't support optional args yet.
	int standalone_arg = zapp_check_switch("-standalone", {"qst"});
	if (standalone_arg)
	{
		standalone_mode=true;
		
		if (standalone_arg == argc-1)
		{
			Z_error_fatal("-standalone requires a quest file, e.g.\n" \
					"  -standalone MyQuest.qst\n" \
					"  -standalone \"Name with spaces.qst\"\n" \
					"Paths may be absolute, or relative to the quest directory.\n" \
					"An optional second argument can be used to specify a sav file");
		}

		// TODO make qstdir a fs::path and absoulute
		standalone_quest = (fs::current_path() / fs::path(qstdir) / zapp_get_arg_string(standalone_arg + 1)).lexically_normal();
		if (standalone_arg + 2 < argc && zapp_get_arg_string(standalone_arg + 2)[0] != '-')
		{
			standalone_save_path = zapp_get_arg_string(standalone_arg + 2);
		}
		else
		{
			standalone_save_path = "standalone-" + standalone_quest.stem().string() + ".sav";
		}
	}

	three_finger_flag=false;

	// TODO: digi_volume has been removed as a user controllable setting. It is a global volume control for
	// a4 music streams, but we use emusic_volume for all enhanced music, so it was a weird double volume control.
	// Should remove all usages of digi_volume (maybe replacing with emusic_volume where appropriate). For now,
	// just set to 255.
	digi_volume = 255;
	
	load_game_configs();
	
	if (is_headless())
		console_enabled = false;
	if ( console_enabled )
	{
		FFCore.ZScriptConsole(true);
	}

	bool timerfail = false;
	if (!render_timer_start())
		timerfail = true;
	if(!timerfail && !Z_init_timers())
		timerfail = true;
	
	if(timerfail)
	{
		Z_error_fatal("Couldn't Allocate Timers");
	}

	init_bitmaps();
	Z_message("Initializing music... ");
	zcmusic_init();
	zcmixer = zcmixer_create();
	Z_message("OK\n");
	
	if(used_switch(argc,argv,"-v0")) Throttlefps=false;
	
	if(used_switch(argc,argv,"-v1")) Throttlefps=true;
	if(used_switch(argc,argv,"-show-fps")) ShowFPS=true;
	if(used_switch(argc,argv,"-show-time")) ShowGameTime=true;
	
	debug_enabled = used_switch(argc,argv,"-d") && !strcmp(zc_get_config("zeldadx","debug",""),zeldapwd);
	set_debug(debug_enabled);

	int32_t load_save=0;
	
	load_save = used_switch(argc,argv,"-load");
	load_save = load_save?(argc>load_save+1)?atoi(argv[load_save+1]):0:0;
	if(!load_save)
	{
		load_save = zc_get_config("zeldadx","quickload_slot",0);
	}
			
	slot_arg = used_switch(argc,argv,"-slot");
	
	if(argc <= (slot_arg+1))
	{
		slot_arg = 0;
	}
	else
	{
		slot_arg2 = vbound(atoi(argv[slot_arg+1]), 1, 100000);
	}
	
	set_color_conversion(COLORCONV_NONE);
	
	//script drawing bitmap allocation
	zscriptDrawingRenderTarget = new ZScriptDrawingRenderTarget();
	
	Z_init_sound();

	// quick quit
	if(used_switch(argc,argv,"-q"))
	{
		printf("-q switch used, quitting program.\n");
		zc_exit(0);
		return;
	}

	if(zc_get_config("gui","disable_window_resizing",0))
		all_set_resize_flag(false);

	init_display();

	switch_type = pause_in_background ? SWITCH_PAUSE : SWITCH_BACKGROUND;

	if (!is_headless())
	{
		set_display_switch_mode(is_windowed_mode()?SWITCH_PAUSE:switch_type);
		set_display_switch_callback(SWITCH_OUT, switch_out_callback);
		set_display_switch_callback(SWITCH_IN, switch_in_callback);
	}

	// Initialize render tree.
	render_zc();
	
	set_close_button_callback((void (*)()) hit_close_button);

	fix_dialogs();
	gui_mouse_focus = FALSE;
	
	// TODO: we are repeating this code (See few lines above) but different switch mode ...
	if (!is_headless())
	{
		set_display_switch_mode(is_windowed_mode()?(pause_in_background ? SWITCH_PAUSE : SWITCH_BACKGROUND):SWITCH_BACKAMNESIA);
		set_display_switch_callback(SWITCH_OUT, switch_out_callback);
		set_display_switch_callback(SWITCH_IN, switch_in_callback);
	}

#ifdef ZC_WIN_32
	{
		enter_sys_pal();
		info_dsa("Windows 32-bit is deprecated!",
			"There are known issues with the 32 bit version of ZC. Use 64-bit instead, if you can.",
			"dsa_32bit");
		exit_sys_pal();
	}
#endif

reload_for_replay_file:

	int32_t test_init_data_arg = used_switch(argc,argv,"-test-init-data");
	if (test_init_data_arg > 0)
		testingqst_init_data = argv[test_init_data_arg + 1];

	int32_t test_arg = used_switch(argc,argv,"-test");
	zqtesting_mode = test_arg > 0;
	if(zqtesting_mode)
	{
		test_mode_auto_restart = used_switch(argc, argv, "-test-auto-restart") > 0;

		clearConsole();
		Z_message("Initializing test mode...\n");
		if(test_arg+3 >= argc)
		{
			Z_error_fatal( "-test missing parameters:\n"
				"-test \"quest_file_path\" test_dmap test_screen\n" );
		}
		bool error = false;
		testingqst_name = argv[test_arg+1];
		int32_t dm = atoi(argv[test_arg+2]);
		int32_t screen = atoi(argv[test_arg+3]);
		int32_t retsqr = (test_arg+4 >= argc) ? 0 : atoi(argv[test_arg+4]);

#ifdef __EMSCRIPTEN__
		if (em_is_lazy_file(testingqst_name))
		{
			em_fetch_file(testingqst_name);
		}
#endif

		if(!fileexists(testingqst_name.c_str()))
		{
			Z_error_fatal( "-test invalid parameter: 'quest_file_path' was '%s',"
				" but that file does not exist!\n", testingqst_name.c_str());
		}
		if(unsigned(dm) >= MAXDMAPS)
		{
			Z_error_fatal( "-test invalid parameter: 'test_dmap' was '%d'."
				" Must be '0 <= test_dmap < %d'\n", dm, MAXDMAPS);
		}
		if(unsigned(screen) >= 0x80)
		{
			Z_error_fatal( "-test invalid parameter: 'test_screen' was '%d'."
				" Must be '0 <= test_screen < 128'\n", screen);
		}
		if(unsigned(retsqr) > 3) retsqr = 0;
		
		if(error)
		{
			Z_error_fatal("Failed '-test \"%s\" %d %d'\n", testingqst_name.c_str(), dm, screen);
		}
		use_testingst_start = true;
		testingqst_dmap = (uint16_t)dm;
		testingqst_screen = (uint8_t)screen;
		testingqst_retsqr = (uint8_t)retsqr;
	}

#ifdef DEBUG_REGISTER_DEPS
	CHECK(used_switch(argc, argv, "-debug-print-register-deps"));
	zqtesting_mode = true;
	use_testingst_start = true;
	testingqst_name = "quests/examples/255example.qst";
#endif

	if (used_switch(argc, argv, "-replay-exit-when-done") > 0)
		replay_enable_exit_when_done();

	if (used_switch(argc, argv, "-replay-save-games") > 0)
		saves_enable_save_current_replay();

	int replay_arg = used_switch(argc, argv, "-replay");
	int snapshot_arg = used_switch(argc, argv, "-snapshot");
	int record_arg = used_switch(argc, argv, "-record");
	int assert_arg = used_switch(argc, argv, "-assert");
	int update_arg = used_switch(argc, argv, "-update");
	int frame_arg = used_switch(argc, argv, "-frame");
	int replay_batch_arg = used_switch(argc, argv, "-replay-batch");
	// In batch mode the -replay/-assert/-update switches select the mode for the whole
	// batch (used as bare flags), rather than naming a single replay file to load.
	bool is_replay_batch = replay_batch_arg > 0;

	int frame = -1;
	if (frame_arg > 0)
		frame = std::stoi(argv[frame_arg + 1]);

	replay_debug = zc_get_config("zeldadx","replay_debug",0) == 1 || used_switch(argc, argv, "-replay-debug") > 0;

	int replay_output_dir_arg = used_switch(argc, argv, "-replay-output-dir");
	if (replay_output_dir_arg > 0)
		replay_set_output_dir(argv[replay_output_dir_arg + 1]);

	int replay_coverage_dir_arg = used_switch(argc, argv, "-replay-coverage-dir");
	if (replay_coverage_dir_arg > 0 && !replay_set_coverage_dir(argv[replay_coverage_dir_arg + 1]))
	{
		fprintf(stderr, "-replay-coverage-dir needs a build with WANT_REPLAY_COVERAGE\n");
		exit(1);
	}

	int state_hash_log_arg = used_switch(argc, argv, "-state-hash-log");
	if (state_hash_log_arg > 0)
		set_state_hash_log(argv[state_hash_log_arg + 1]);

	if (is_replay_batch)
	{
		// Handled below; the mode switches are bare flags, not single-file loads.
	}
	else if (replay_arg > 0)
	{
		load_replay_file(ReplayMode::Replay, argv[replay_arg + 1], frame);
	}
	else if (assert_arg > 0)
	{
		load_replay_file(ReplayMode::Assert, argv[assert_arg + 1], frame);
	}
	else if (update_arg > 0)
	{
		load_replay_file(ReplayMode::Update, argv[update_arg + 1], frame);
	}
	else if (record_arg > 0)
	{
		ASSERT(zqtesting_mode);
		int replay_name_arg = used_switch(argc, argv, "-replay-name");

		replay_start(ReplayMode::Record, argv[record_arg + 1], frame);
		replay_set_debug(replay_debug);
		replay_set_sync_rng(true);
		replay_set_meta("qst", testingqst_name);
		replay_set_meta_bool("test_mode", true);
		replay_set_meta("starting_dmap", testingqst_dmap);
		replay_set_meta("starting_scr", testingqst_screen);
		replay_set_meta("starting_retsqr", testingqst_retsqr);
		// The name the editor gave the -test-init-data, so it can show which one a recording used.
		if (auto init_data_name = get_flag_string("-test-init-data-name"))
			replay_set_meta("init_data_name", *init_data_name);
		if (used_switch(argc, argv, "-replay-name") > 0)
			replay_set_meta("name", argv[replay_name_arg + 1]);
		if (used_switch(argc, argv, "-replay-script-trace") > 0)
			replay_set_meta_bool("script_trace", true);
		use_testingst_start = true;
	}
	if (snapshot_arg > 0)
		replay_add_snapshot_frame(argv[snapshot_arg + 1]);

	// -replay-batch <listfile>: run every replay listed in the file back-to-back in this
	// single process. Each line is "<path> [frame]" ('#' comments and blank lines ignored);
	// the optional trailing integer is a per-replay frame limit (as if -frame were passed).
	// The mode defaults to assert; pass a bare -replay or -update alongside to choose another.
	// Initialized only once; the CLI block above re-runs on every reload_for_replay_file,
	// and subsequent replays are loaded by replay_batch_load_next via the deferred mechanism.
	if (is_replay_batch && !replay_batch_initialized)
	{
		replay_batch_initialized = true;

		if (replay_arg > 0)
			replay_batch_mode = ReplayMode::Replay;
		else if (update_arg > 0)
			replay_batch_mode = ReplayMode::Update;
		else
			replay_batch_mode = ReplayMode::Assert;

		const char* listfile_path = argv[replay_batch_arg + 1];
		std::ifstream listfile(listfile_path);
		if (!listfile.is_open())
			Z_error_fatal("could not open -replay-batch list file: %s\n", listfile_path);

		std::string line;
		while (std::getline(listfile, line))
		{
			auto start = line.find_first_not_of(" \t\r\n");
			if (start == std::string::npos)
				continue;
			auto end = line.find_last_not_of(" \t\r\n");
			line = line.substr(start, end - start + 1);
			if (line.empty() || line[0] == '#')
				continue;

			// Split off an optional trailing integer frame limit. Replay paths end in
			// ".zplay", so a trailing all-digits token is unambiguously a frame, even for
			// quest/replay paths that contain spaces.
			int frame = -1;
			auto sep = line.find_last_of(" \t");
			if (sep != std::string::npos)
			{
				std::string tail = line.substr(sep + 1);
				if (!tail.empty() &&
					tail.find_first_not_of("0123456789") == std::string::npos)
				{
					frame = std::stoi(tail);
					line = line.substr(0, line.find_last_not_of(" \t", sep) + 1);
				}
			}

			replay_batch_queue.push_back({line, frame});
		}

		if (replay_batch_queue.empty())
			Z_error_fatal("-replay-batch list file is empty: %s\n", listfile_path);

		replay_enable_batch_when_done();
		load_replay_file_deferred(replay_batch_mode, replay_batch_queue[0].path,
			replay_batch_queue[0].frame);
	}

	saves_init();

	// This will either quick load the first save file for this quest,
	// or if that doesn't exist prompt the player for a save file name
	// and then load the quest.
	int web_open_arg = used_switch(argc, argv, "-web-open");
	if (web_open_arg)
	{
		std::string qstpath_to_load = argv[web_open_arg + 1];

		if (qstpath_to_load.starts_with("https://"))
		{
			qstpath_to_load = "/https:/" + qstpath_to_load.substr(6);
		}
		else
		{
			qstpath_to_load = (fs::current_path() / qstpath_to_load).string();

			char temppath[2048];
			memset(temppath, 0, 2048);
			// TODO: zc_make_relative_filename really shouldn't require trailing slash, but it does.
			std::string rel_dir = fmt::format("{}/", (fs::current_path() / fs::path(qstdir)).string());
			zc_make_relative_filename(temppath, rel_dir.c_str(), qstpath_to_load.c_str(), 2047);
			if (temppath[0] != 0)
				qstpath_to_load = temppath;
		}

		std::string err;
		if (!saves_load(err)) 
			Z_error_fatal("Failed to load saves: %s\n", err.c_str());

		int save_index = -1;
		int savecnt = saves_count();
		for (int i = 0; i < savecnt; i++)
		{
			if (auto r = saves_get_slot(i); r && r.value()->header->quest && qstpath_to_load == r.value()->header->qstpath)
			{
				if (save_index == -1)
					save_index = i;
				else
				{
					save_index = -1;
					break;
				}
			}
		}

		if (save_index == -1)
		{
			load_qstpath = qstpath_to_load;
		}
		else
		{
			load_save = save_index + 1;
		}
	}

	set_display_switch_callback(SWITCH_IN,switch_in_callback);
	set_display_switch_callback(SWITCH_OUT,switch_out_callback);
	
	// play the game
	fix_menu();
	reset_items(true, &QHeader);
	
	clear_to_color(screen,BLACK);
	Quit = 0;
	
	rgb_map = rgb_table;
	
	DEBUG_PRINT_TO_FILE = zc_get_config("ZSCRIPT", "print_zasm_to_file", true);
	DEBUG_PRINT_TO_CONSOLE = zc_get_config("ZSCRIPT", "print_zasm_to_console", false);
	DEBUG_JIT_PRINT_ASM = is_feature_enabled("-jit-print-asm", "ZSCRIPT", "jit_print_asm", false);
	DEBUG_JIT_EXIT_ON_COMPILE_FAIL = is_feature_enabled("-jit-fatal-compile-errors", "ZSCRIPT", "jit_fatal_compile_errors", false);
	disable_script_error_logs = used_switch(argc, argv, "-experimental-disable-script-error-logs") > 0;
	FFCore.log_stack_trace_on_trace = is_feature_enabled("-log-stack-trace-on-trace", "ZSCRIPT", "log_stack_trace_on_trace", false);
	hangcount = zc_get_config("ZSCRIPT","ZASM_Hangcount",100000);
	jit_set_enabled(is_feature_enabled("-jit", "ZSCRIPT", "jit", true));

#ifdef __EMSCRIPTEN__
	em_mark_ready_status();
#endif
	
	if (load_replay_file_deffered_called)
	{
		load_replay_file(load_replay_file_mode, load_replay_file_filename, load_replay_file_frame);
		load_replay_file_deffered_called = false;
		saves_init();
	}

	// If a -replay-batch entry failed to load (missing file or quest), the replay won't be
	// active. Record the failure and advance to the next entry rather than falling through
	// to the title screen, which would hang a headless run.
	if (replay_batch_initialized && !replay_is_active())
	{
		replay_batch_note_failure();
		if (replay_batch_load_next())
			goto reload_for_replay_file;
		replay_batch_exit();
	}

	current_session_is_replay = replay_is_active();
	disable_save_to_disk = zqtesting_mode || replay_is_active();

	if (!disable_save_to_disk)
	{
		zprint2("Loading Saved Games\n");
		std::string err;
		if (!saves_load(err)) 
			Z_error_fatal("Failed to load saves: %s\n", err.c_str());
		zprint2("Finished Loading Saved Games\n");

		if(!load_save)
		{
			if(used_switch(argc,argv,"-loadlast") || zc_get_config("zeldadx","quickload_last",0))
				load_save = saves_find_index(loadlast) + 1;
		}
	}

	if (zqtesting_mode || replay_is_active())
	{
		save_t* save = nullptr;
		if (replay_is_active() && replay_get_meta_str("sav").size())
		{
			auto save_path = replay_get_replay_path().parent_path() / replay_get_meta_str("sav");
			save = saves_create_test_slot(nullptr, save_path);
		}
		else
		{
			gamedata* new_game = new gamedata();
			if (use_testingst_start)
			{
				new_game->set_continue_dmap(testingqst_dmap);
				new_game->set_continue_scrn(testingqst_screen);
			}
			else
			{
				new_game->set_continue_scrn(0xFF);
			}
			new_game->header.qstpath = testingqst_name;
			new_game->set_quest(0xFF);
			if (replay_is_active())
			{
				std::string replay_name = replay_get_meta_str("name", "Hero");
				new_game->set_name(replay_name.c_str());
			}
			else
			{
				new_game->set_name("Hero");
			}
			new_game->set_timevalid(1);

			save = saves_create_test_slot(new_game, "");
		}

		if (auto r = saves_select(save); !r)
			Z_error_fatal("Failed to load test save slot: %s\n", r.error().c_str());

		if (use_testingst_start)
			Z_message("Test mode: \"%s\", %d, %d\n", testingqst_name.c_str(), testingqst_dmap, testingqst_screen);
		if (replay_is_active())
			printf("Replay is active\n");
	}
	
	while(Quit!=qEXIT)
	{
		// this is here to continually fix the keyboard repeat
		set_keyboard_rate(250,33);
		walk_through_walls = false;
		ignoreSideview=false;
		clear_bitmap(lightbeam_bmp);
		if(Quit!=qCONT)
		{
			update_quest_control_path(""); // revert quest-specific keybinds, go back to general keybinds
			game_mouse_index = ZCM_BLANK; //Force game mouse to blank
			game_mouse();
			MouseSprite::clear(ZCM_CUSTOM); //Delete any custom cursor between quests
		}
		if (zqtesting_mode || replay_is_replaying())
		{
			int32_t q = Quit;
			Quit = 0;
			if (q == qCONT)
			{
				cont_game();
			}
			else if(init_game())
			{
				//Failed initializing? Keep trying.
				while (Quit != qEXIT)
				{
					handle_close_btn_quit();
					if (Quit == qEXIT) break;
					
					Quit = 0;
					init_game();
				}
			}
			game_pal();
		}
		else 
		{
			if (Quit != qCONT)
				init_game_vars();
			titlescreen(load_save);
		}
		if(clearConsoleOnReload)
			clearConsole();
		load_save=0;
		load_qstpath="";
		setup_combo_animations();
		setup_combo_animations2();
		active_cutscene.clear();
		game_mouse();
		
		while(Quit<=0)
		{
			game_loop();
			advanceframe(true);
			FFCore.runF6Engine();
		}
		active_cutscene.clear();
		clear_info_bmp();

		if (load_replay_file_deffered_called)
		{
			Quit = 0;
			goto reload_for_replay_file;
		}

		// This is weird! One thing this does is prevent the "Continue" screen shown in `gameover` from
		// rendering with the `fNOSUBSCR` flag set.
		if (origin_scr)
			origin_scr->flags3 = 0;
		Playing=Paused=false;
		//Clear active script array ownership
		FFCore.deallocateAllScriptOwned(ScriptType::Global, GLOBAL_SCRIPT_GAME);
		switch(Quit)
		{
			case qSAVE:
			case qQUIT:
			case qGAMEOVER:
			case qRELOAD:
			case qCONT:
			case qSAVECONT:
			{
				playing_field_offset=56; // Fixes an issue with Hero being drawn wrong when quakeclk>0
				show_subscreen_dmap_dots=true;
				show_subscreen_numbers=true;
				show_subscreen_items=true;
				show_subscreen_life=true;
				show_ff_scripts=false;
				introclk=intropos=0;
				for ( int32_t q = 0; q < 256; q++ ) runningItemScripts[q] = 0; //Clear scripts that were running before. 

				initZScriptGlobalScript(GLOBAL_SCRIPT_END);
				FFCore.initZScriptHeroScripts(); //Should we not be calling this AFTER running the exit script!!
				FFCore.initZScriptDMapScripts(); //Should we not be calling this AFTER running the exit script!!
				FFCore.initZScriptItemScripts(); //Should we not be calling this AFTER running the exit script!!
				FFCore.initZScriptScriptedActiveSubscreen();
				FFCore.clear_combo_scripts(); //clear running combo script data
				//Run Global script OnExit
				ZScriptVersion::RunScript(ScriptType::Global, GLOBAL_SCRIPT_END, GLOBAL_SCRIPT_END);

				if(!skipcont&&!get_qr(qr_NOCONTINUE)) game_over(get_qr(qr_NOSAVE));
				
				if(Quit==qSAVE)
				{
					save_game(false);
				}
				else if(Quit==qSAVECONT)
				{
					save_game(false);
					Quit = qCONT;
				}
				else if (pending_save_from_save_menu)
				{
					save_game(false);
				}
				pending_save_from_save_menu = false;
				
				if (get_qr(qr_OLD_SCRIPT_VOLUME))
				{
					//restore user volume settings
					if (FFCore.coreflags & FFCORE_SCRIPTED_MIDI_VOLUME)
					{
						master_volume(-1, ((int32_t)FFCore.usr_midi_volume));
					}
					if (FFCore.coreflags & FFCORE_SCRIPTED_DIGI_VOLUME)
					{
						master_volume((int32_t)(FFCore.usr_digi_volume), 1);
					}
					if (FFCore.coreflags & FFCORE_SCRIPTED_MUSIC_VOLUME)
					{
						emusic_volume = (int32_t)FFCore.usr_music_volume;
					}
					if (FFCore.coreflags & FFCORE_SCRIPTED_SFX_VOLUME)
					{
						sfx_volume = (int32_t)FFCore.usr_sfx_volume;
					}
				}
				if ( FFCore.coreflags&FFCORE_SCRIPTED_PANSTYLE )
				{
					pan_style = (int32_t)FFCore.usr_panstyle;
				}
			}
			break;
			
			case qWON:
			{
				show_subscreen_dmap_dots=true;
				show_subscreen_numbers=true;
				show_subscreen_items=true;
				show_subscreen_life=true;
				for ( int32_t q = 0; q < 256; q++ ) runningItemScripts[q] = 0; //Clear scripts that were running before. 

				initZScriptGlobalScript(GLOBAL_SCRIPT_END);
				FFCore.initZScriptHeroScripts(); //get ready for the onWin script
				FFCore.initZScriptDMapScripts();
				FFCore.initZScriptItemScripts();
				FFCore.initZScriptScriptedActiveSubscreen();
				FFCore.clear_combo_scripts();
				//Run global script OnExit
				//ZScriptVersion::RunScript(ScriptType::Hero, SCRIPT_HERO_WIN); //runs in ending()
				//while(player_doscript) advanceframe(true); //Not safe. The script can run for only one frame. 
				//We need a special routine for win and death player scripts. Otherwise, they work. 
				ZScriptVersion::RunScript(ScriptType::Global, GLOBAL_SCRIPT_END, GLOBAL_SCRIPT_END);
			
			
				ending();
				set_uformat(U_UTF8);
			}
			break;
			
			case qINCQST:
			{
				Hero.invis_timer = -1;
				//Hero.setCharging(0);//don't have the sword out during the ending. 
				//Hero.setSwordClk(0);
				show_subscreen_dmap_dots=true;
				show_subscreen_numbers=true;
				show_subscreen_items=true;
				show_subscreen_life=true;
		
				initZScriptGlobalRAM();
				ZScriptVersion::RunScript(ScriptType::Global, GLOBAL_SCRIPT_END, GLOBAL_SCRIPT_END);
				ending_scripted();
			}
			break;
		}
		skipcont = 0;
		FFCore.deallocateAllScriptOwned(ScriptType::Global, GLOBAL_SCRIPT_END);
		//Restore original palette before exiting for any reason!
		doClearTint();
		Hero.invis_timer = 0;
		if(Quit != qCONT)
		{
			memset(disabledKeys, 0, sizeof(disabledKeys));
			memset(disable_control, 0, sizeof(disable_control));
			objectRAM.clear();
			FFCore.deallocateAllScriptOwned();
		}
		else
		{
			FFCore.deallocateAllScriptOwnedCont();
		}
		
		GameFlags = 0; //Clear game flags on ANY exit
		kill_sfx();
		music_stop();
		clear_to_color(screen,BLACK);

		if (replay_is_active())
		{
			if (replay_is_assert_done())
			{
				Quit = qQUIT;
				replay_stop();
			}
			else if (replay_get_mode() != ReplayMode::Record && Quit == qEXIT)
			{
				replay_on_program_exit();
				replay_poll();
				Quit = qQUIT;
			}
			else if (Quit == qQUIT)
			{
				replay_poll();
			}
		}

		if (current_session_is_replay && !replay_is_active() && Quit != qEXIT && Quit != qCONT)
		{
			// If in -test-zc, just bail now.
			if (zapp_check_switch("-test-zc"))
				return;

			// With -replay-exit-when-done the replay was stopped by hand to keep playing. Now
			// that's over too, exit rather than start the replay again. (A reset does restart it.)
			if (replay_is_exit_when_done() && Quit != qRESET)
			{
				Quit = qEXIT;
				continue;
			}

			// Replay is over, so jump up to load the real saves.
			Quit = 0;
			use_testingst_start = false;
			saves_unselect();
			goto reload_for_replay_file;
		}
	}
}

void remove_installed_timers()
{
    al_trace("Removing timers. \n");
    Z_remove_timers();
}

void quit_game()
{
	if (replay_get_mode() == ReplayMode::Record) replay_save();
	replay_stop();

	quest_sounds.clear();

	script_drawing_commands.Dispose(); //for allegro bitmaps
	
	remove_installed_timers();
	
	al_trace("Freeing Data: \n");
	
	delete game;
	game = NULL;
	
	al_trace("Bitmaps... \n");
	destroy_bitmap(framebuf);
	destroy_bitmap(scrollbuf);
	destroy_bitmap(tmp_scr);
	destroy_bitmap(screen2);
	destroy_bitmap(tmp_bmp);
	destroy_bitmap(prim_bmp);
	msgstr::cleanup_bmps();
	set_clip_state(pricesdisplaybuf, 1);
	destroy_bitmap(pricesdisplaybuf);
	destroy_bitmap(zcmouse[0]);
	destroy_bitmap(script_menu_buf);
	destroy_bitmap(f6_menu_buf);
	destroy_bitmap(darkscr_bmp);
	destroy_bitmap(darkscr_bmp_trans);
	destroy_bitmap(lightbeam_bmp);
		
	al_trace("SFX... \n");
	zcmusic_exit();
	zcmixer_exit(zcmixer);
	
	al_trace("Misc... \n");
	
	for(int32_t i=0; i<eMAXGUYS; i++)
	{
		delete [] guy_string[i];
	}
	
	al_trace("Script buffers... \n");
	
	for(int32_t i=0; i<NUMSCRIPTFFC; i++)
	{
		if(ffscripts[i]!=NULL) delete ffscripts[i];
		ffscripts[i] = NULL;
	}
	for(int32_t i=0; i<NUMSCRIPTITEM; i++)
	{
		if(itemscripts[i]!=NULL) delete itemscripts[i];
		itemscripts[i] = NULL;
	}
	for(int32_t i=0; i<NUMSCRIPTGUYS; i++)
	{
		if(guyscripts[i]!=NULL) delete guyscripts[i];
		guyscripts[i] = NULL;
	}
	for(int32_t i=0; i<NUMSCRIPTWEAPONS; i++)
	{
		if(ewpnscripts[i]!=NULL) delete ewpnscripts[i];
		ewpnscripts[i] = NULL;
	}
	for(int32_t i=0; i<NUMSCRIPTWEAPONS; i++)
	{
		if(lwpnscripts[i]!=NULL) delete lwpnscripts[i];
		lwpnscripts[i] = NULL;
	}
	for(int32_t i=0; i<NUMSCRIPTSCREEN; i++)
	{
		if(screenscripts[i]!=NULL) delete screenscripts[i];
		screenscripts[i] = NULL;
	}
	for(int32_t i=0; i<NUMSCRIPTGLOBAL; i++)
	{
		if(globalscripts[i]!=NULL) delete globalscripts[i];
		globalscripts[i] = NULL;
	}
	for(int32_t i=0; i<NUMSCRIPTHERO; i++)
	{
		if(playerscripts[i]!=NULL) delete playerscripts[i];
		playerscripts[i] = NULL;
	}
	for(int32_t i=0; i<NUMSCRIPTSDMAP; i++)
	{
		if(dmapscripts[i]!=NULL) delete dmapscripts[i];
		dmapscripts[i] = NULL;
	}
	for(int32_t i=0; i<NUMSCRIPTSITEMSPRITE; i++)
	{
		if(itemspritescripts[i]!=NULL) delete itemspritescripts[i];
		itemspritescripts[i] = NULL;
	}
	for(int32_t i=0; i<NUMSCRIPTSCOMBODATA; i++)
	{
		if(comboscripts[i]!=NULL) delete comboscripts[i];
		comboscripts[i] = NULL;
	}
	for(int32_t i=0; i<NUMSCRIPTSSUBSCREEN; i++)
	{
		if(subscreenscripts[i]!=NULL) delete subscreenscripts[i];
		subscreenscripts[i] = NULL;
	}
	
	delete zscriptDrawingRenderTarget;
	
	al_trace("Deleting quest buffers... \n");
	del_qst_buffers();
	
	if(qstdir) free(qstdir);
	
	if(qstpath) free(qstpath);

	FFCore.shutdown();

#ifdef HAS_CURL
	replay_upload_auto();
#endif
}

bool isSideViewGravity(mapscr* scr)
{
	return (((scr->flags7 & fSIDEVIEW)!=0) != (DMaps[cur_dmap].sideview));
}
bool isSideViewGravity(int32_t t)
{
	if (t == 1) return (((special_warp_return_scr->flags7 & fSIDEVIEW)!=0) != (DMaps[cur_dmap].sideview));
	return (((hero_scr->flags7 & fSIDEVIEW)!=0) != (DMaps[cur_dmap].sideview));
}

bool isSideViewHero(int32_t t)
{
	return !ignoreSideview && isSideViewGravity(t);
}


int32_t d_timer_proc(int32_t, DIALOG *, int32_t)
{
    return D_O_K;
}

#ifdef __EMSCRIPTEN__
extern "C" void get_shareable_url()
{
	EM_ASM({
		ZC.setShareableUrl({test: UTF8ToString($0), dmap: $1, screen: $2});
	}, qstpath, cur_dmap, cur_screen);
}
#endif

bool checkCost(int32_t ctr, int32_t amnt)
{
	if(!game) return true;
	if(amnt <= 0) return true;
	switch (ctr)
	{
		case crMONEY: //rupees
		{
			if ( current_item_power(itype_wallet) ) return true;
			break;
		}
		case crMAGIC: //magic
		{
			if (get_qr(qr_ENABLEMAGIC))
			{
				return (((current_item_power(itype_magicring) > 0)
					 ? game->get_maxmagic()
					 : game->get_magic()+game->get_dmagic())>=amnt*game->get_magicdrainrate());
			}
			return true;
		}
		case crARROWS:
		{
			if(current_item_power(itype_quiver))
				return true;
			if(!get_qr(qr_TRUEARROWS))
				return checkCost(crMONEY, amnt);
			break;
		}
		case crBOMBS:
		{
			if(current_item_power(itype_bombbag))
				return true;
			break;
		}
		case crSBOMBS:
		{
			auto const& itm = get_item_data(current_item_id(itype_bombbag));
			if(itm.power && (itm.flags & item_flag1))
				return true;
			break;
		}
	}
	return (game->get_counter(ctr)+game->get_dcounter(ctr)>=amnt);
}
bool checkmagiccost(int32_t itemid, bool checkTime)
{
	if (invalid_item_id(itemid))
		return false;
	itemdata const& id = itemsbuf.get(itemid);
	bool ret = true;
	if(!checkTime || !id.magiccosttimer[0] || !(global_frame%id.magiccosttimer[0]))
		ret = checkCost(id.cost_counter[0], id.cost_amount[0]);
	if(!ret) return false;
	if(!checkTime || !id.magiccosttimer[1] || !(global_frame%id.magiccosttimer[1]))
		ret = checkCost(id.cost_counter[1], id.cost_amount[1]);
	return ret;
}

void payCost(int32_t ctr, int32_t amnt, int32_t tmr, bool ignoreTimer)
{
	if(!game) return;
	if(!amnt) return;
	if(tmr > 0 && !ignoreTimer && (global_frame%tmr))
		return;
	bool cost = amnt > 0;
	switch(ctr)
	{
		case crMAGIC:
		{
			if(!get_qr(qr_ENABLEMAGIC))
				return;
			if(cost && current_item_power(itype_magicring) > 0)
				return;
			if(cost)
				amnt *= game->get_magicdrainrate();
			break;
		}
		case crMONEY:
		{
			if(!cost) break;
			if ( current_item_power(itype_wallet) )
				return;
			if(get_qr(qr_OLDINFMAGIC) && current_item_power(itype_magicring) > 0)
				return;
			break;
		}
		case crARROWS:
		{
			if(cost && current_item_power(itype_quiver))
				return;
			if(!get_qr(qr_TRUEARROWS))
				return payCost(crMONEY, amnt, tmr, ignoreTimer);
			break;
		}
		case crBOMBS:
		{
			if(cost && current_item_power(itype_bombbag))
				return;
			break;
		}
		case crSBOMBS:
		{
			if (cost)
			{
				itemdata const& itm = get_item_data(current_item_id(itype_bombbag));
				if (itm.power && (itm.flags & item_flag1))
					return;
			}
			break;
		}
	}
	game->change_counter(-amnt, ctr);
}
void paymagiccost(int32_t itemid, bool ignoreTimer, bool onlyTimer)
{
	if (invalid_item_id(itemid))
		return;
	itemdata const& id = itemsbuf.get(itemid);
	if(!(id.flags&item_validate_only) && (!onlyTimer || id.magiccosttimer[0]))
		payCost(id.cost_counter[0], id.cost_amount[0], id.magiccosttimer[0], ignoreTimer);
	if(!(id.flags&item_validate_only_2) && (!onlyTimer || id.magiccosttimer[1]))
		payCost(id.cost_counter[1], id.cost_amount[1], id.magiccosttimer[1], ignoreTimer);
}

std::string getComboTypeHelpText([[maybe_unused]] int32_t id) { return ""; }
std::string getMapFlagHelpText([[maybe_unused]] int32_t id) { return ""; }

string get_box_cfg_hdr([[maybe_unused]] int num)
{
	return "misc";
}

ffcdata* slopes_getFFC(int id)
{
	return &get_scr_for_region_index_offset(id / MAXFFCS)->getFFC(id % MAXFFCS);
}

