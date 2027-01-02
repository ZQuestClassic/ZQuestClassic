#pragma once

#include <optional>
#include <set>
#include <utility>
#include "base/compiler.h"
#include "base/general.h"
#include "core/handles.h"
#include "core/viewport_follow.h"
#include "../ffc.h"
#include "sprite.h"
#include "zc/zelda.h"

struct newcombo;
struct BITMAP;
class solid_object;

// How large the current region is in pixels.
// If not currently in a scrolling region, this is just the size of a single screen (256, 176).
extern int world_w, world_h;
// The "viewport" in the above world-space coordinates.
// (viewport.x, viewport.y) is the point in world-space to draw as the top-left corner of the visible screen.
// In region mode, by default x and y are set such that the hero in the middle of the screen when possible, snapping
// to the region edges when not. This behavior is modified by `viewport_mode`.
//
// If not currently in a scrolling region:
//  - x, y is 0
//  - w, h is 256, 176
extern viewport_t viewport;
extern ViewportMode viewport_mode;
// The screen offset from the region origin that the hero is currently standing in. If not currently
// in a scrolling region, this is just 0.
extern int region_scr_dx, region_scr_dy;
// Number of screens in the current region.
extern int region_scr_count;
// Maximum value for 'rpos' in the current region. This is the number of possible combo positions, minus 1.
// If not currently in a scrolling region, this is just 175.
extern rpos_t region_max_rpos;
// Number of unique values for 'rpos' in the current region. This is the number of possible combo positions.
// If not currently in a scrolling region, this is just 176.
extern int region_num_rpos;

/*
    z3-style scrolling is implemented via "Regions".

	Regions:

        - are a NxM set of screens within a single map
        - even 1x1 (one screen) areas are regions. A region containing a single screen is called
		  a "non-scrolling region", otherwise it is a "scrolling region"
        - must be a rectangle
		- are defined in the Region Editor by assigning each screen an id, but other than
		  grouping screens into the same region
		  this id currently has no purpose in-engine
        - can border other regions or single screens, and supports scrolling between them
		  (including side warps)
        - when moving around a scrolling region, by default the viewport is updated to keep
		  the player drawn in the center of the screen. When moving close to the region edge,
		  the viewport bounds to the edges. This behavior is modified by `viewport_mode`, which
		  can be modified by scripts via `Viewport->`
		- the top-left screen is loaded as `cur_screen` / `origin_scr`
        - `Hero.current_screen` / `hero_scr` is the screen where the hero currently is, and updates as the
		  player moves around.
*/
struct region_t
{
	int region_id;
	int map;
	int origin_screen;
	int origin_screen_x;
	int origin_screen_y;
	// The screens size of the region that the hero is currently standing in. If not currently
	// in a non-scrolling region, this is just 1.
	int screen_width, screen_height;
	int screen_count;
	// World coordinates.
	int width, height;
};
extern region_t cur_region, scrolling_region;

void maps_init_game_vars();

#define DRIEDLAKE ((hero_scr->flags7 & fWHISTLEWATER) && (whistleclk>=88))

ZC_FORCE_INLINE bool is_valid_rpos(rpos_t rpos)
{
	return (int)rpos >= 0 && rpos <= region_max_rpos;
}

ZC_FORCE_INLINE bool is_in_world_bounds(int x, int y)
{
	return x >= 0 && y >= 0 && x < world_w && y < world_h;
}

ZC_FORCE_INLINE int get_region_relative_dx(int screen, int origin_screen)
{
	return screen % 16 - origin_screen % 16;
}
ZC_FORCE_INLINE int get_region_relative_dx(int screen)
{
	return get_region_relative_dx(screen, cur_screen);
}
ZC_FORCE_INLINE int get_region_relative_dy(int screen, int origin_screen)
{
	return screen / 16 - origin_screen / 16;
}
ZC_FORCE_INLINE int get_region_relative_dy(int screen)
{
	return get_region_relative_dy(screen, cur_screen);
}

// `rpos` must be valid for the current region.
ZC_FORCE_INLINE int32_t RPOS_TO_POS(rpos_t rpos)
{
	DCHECK(is_valid_rpos(rpos));
	return std::to_underlying(rpos)%176;
}
ZC_FORCE_INLINE rpos_t POS_TO_RPOS(int32_t pos, int32_t scr_dx, int32_t scr_dy)
{
	// Ignore this invariant when drawing the map, for now.
	// See replay: enigma_of_basilischi_island_basilse_2_of_2.zplay frame 48860 (remove_xstatecombos)
	DCHECK(ViewingMap || (scr_dx >= 0 && scr_dy >= 0 && scr_dx < cur_region.width && scr_dy < cur_region.height));
	DCHECK_RANGE_EXCLUSIVE(pos, 0, 176);
	return static_cast<rpos_t>((scr_dx + scr_dy * cur_region.screen_width)*176 + pos);
}
ZC_FORCE_INLINE rpos_t POS_TO_RPOS(int32_t pos, int32_t screen)
{
	DCHECK_RANGE_EXCLUSIVE(pos, 0, 176);
	return POS_TO_RPOS(pos, get_region_relative_dx(screen), get_region_relative_dy(screen));
}

// Converts world coordinates to a combo pos (0-175). Input must be a valid screen coordinate.
int32_t COMBOPOS(int32_t x, int32_t y);
// Converts world coordinates to a combo pos (0-175) within the screen that contains them, such as
// the one get_scr_for_world_xy returns. Input must be a valid world coordinate, and the result is
// only meaningful for that screen's combos.
int32_t COMBOPOS_IN_SCREEN(int32_t x, int32_t y);
int32_t COMBOX(int32_t pos);
int32_t COMBOY(int32_t pos);

// Converts world coordinates to a combo rpos. Input must be a valid world coordinate for the current region.
rpos_t COMBOPOS_REGION(int32_t x, int32_t y);
// Bounded - if input is not within the current region, returns rpos_t::None.
rpos_t COMBOPOS_REGION_B(int32_t x, int32_t y);
std::pair<int32_t, int32_t> COMBOXY_REGION(rpos_t rpos);
int32_t COMBOX_REGION(rpos_t rpos);
int32_t COMBOY_REGION(rpos_t rpos);

// Same as above, but for the given region instead of the current one.
rpos_t COMBOPOS_REGION(const region_t& region, int32_t x, int32_t y);
// Same as COMBOXY_REGION, but not multiplied by 16.
rpos_t COMBOPOS_REGION_INDEX(const region_t& region, int32_t x, int32_t y);
std::pair<int32_t, int32_t> COMBOXY_REGION_INDEX(const region_t& region, rpos_t rpos);

// The index of a screen's saved state: `game->maps`, `xstates`, `xdoors`, `guys`, `pos_states` and
// `ffcpos_states`. `map` counts from 0.
//
// Special screens (0x80 and up) have no saved state, and must not be given here: their index would
// be that of a screen of the next map. The overload below uses the screen the player came from.
//
// Not for `TheMaps`, which has more screens per map. See `map_screen_index`.
screen_state_index_t mapind(int32_t map, int32_t screen);
screen_state_index_t mapind(mapscr* scr);
// Same, for a screen of the current map.
screen_state_index_t get_state_mi(int screen);
// The {map, screen} of an index from `mapind`.
std::pair<int, int> from_mapind(screen_state_index_t mi);
// Forgets the screen that the player entered a special screen from.
void reset_last_normal_home_screen();
// The index into `game->screen_d` of the D[] of a screen, which is saved per dmap. Special screens, and
// screens before the dmap's first one, have no D[].
std::optional<int> get_screen_d_index(int screen);
bool ffcIsAt(const ffc_handle_t& ffc_handle, int32_t x, int32_t y);

extern int32_t view_map_show_mode;
// True while the spacebar map view is rendering a screen via loadscr2.
extern bool g_is_map_view;

struct maze_state_t {
	bool active;
	bool lost;
	bool can_get_lost;
	bool loopy;
	mapscr* scr;
	int exit_screen;
	byte transition_wipe;
	int last_check_herox;
	int last_check_heroy;
	direction enter_dir = dir_invalid;
};

extern maze_state_t maze_state;

struct CameraState
{
	enum class Stage
	{
		Running,
		Idle,
		Returning,
		Done,
		Parked, // finished with no return; holds position until explicitly cleared
	};

	Stage stage;
	zfix x;
	zfix y;
	int idle_clock;
	int num_frames_since_start;
};

enum class CameraEffectInterpolationMode
{
	Linear,
	EaseIn,
	EaseOut,
	EaseInOut,
	Smoothstep,
	Smootherstep,
	EaseOutCubic,
	EaseOutBack,

	First = Linear,
	Last = EaseOutBack,
};

enum class CameraEffectSubType
{
	RelativeToCombo,
	RelativeToHero,
	RelativeToViewport,
	Absolute,
	ReturnToHero,
	
	First = RelativeToCombo,
	Last = ReturnToHero,
};

enum class CameraEffectCausesMode
{
	OnFinish,
	BeforeReturn,
	BeforeIdle,
	
	First = OnFinish,
	Last = BeforeIdle,
};

struct CameraEffect
{
	combined_handle_t handle;
	int cid;
	zfix speed;
	zfix start_x;
	zfix start_y;
	zfix dest_x;
	zfix dest_y;
	int duration_in_frames;
	CameraEffectInterpolationMode interpolation_mode;
	int idle_frames;
	bool return_to_hero;
	bool freeze_game;
	CameraEffectCausesMode causes_mode;
	CameraState state;
};

// Holds the last solved screen maze, only used within a scrolling region to remember
// that a maze was solved.
extern int scrolling_maze_last_solved_screen;

int get_region_id(int map, int screen);
int get_current_region_id();
bool is_in_current_region(int map, int screen);
bool is_in_current_region(int screen);
bool is_in_current_region(mapscr* scr);
// Returns true if the screen is inside the region currently being scrolled away from (scrolling_region).
bool is_in_screenscrolling_region(int screen);
void calculate_region(int map, int screen, region_t& region, int& region_scr_dx, int& region_scr_dy);
void load_region(int dmap, int screen);
// Returns a rpos_handle of the top-left position for every valid
// screen (including each layer) for the current region.
// The first item is the first element of the array of rpos_handles,
// and the second item is the number of elements.
std::tuple<const rpos_handle_t*, int> get_current_region_handles();
std::tuple<const rpos_handle_t*, int> get_current_region_handles(mapscr* scr);
void mark_current_region_handles_dirty();
void delete_temporary_screens(mapscr** screens);
void clear_temporary_screens();
std::vector<mapscr*> take_temporary_scrs();
void calculate_viewport(viewport_t& viewport, int dmap, int screen, int world_w, int world_h, int x, int y);
sprite* get_viewport_sprite();
void set_viewport_sprite(sprite* spr);
void set_camera_effect(CameraEffect camera_effect);
std::optional<CameraEffect> get_active_camera_effect();
bool has_active_camera_effect();
void clear_camera_effect();
void tick_camera_effect();
void tick_viewport_follow();
void reset_viewport_follow(bool keep_lookahead = false);
std::pair<zfix, zfix> get_viewport_lookahead_offset();
void drop_viewport_lookahead();
// Script overrides for the follow settings (unset = use the configured value), written via
// Viewport->. Cleared (= {}) by Viewport->ResetFollowSettings(), at game start and on continue,
// but not by scrolling (unlike Viewport->Mode/Target). The script setters validate the range.
struct ViewportFollowOverrides
{
	std::optional<int> deadzone_w, deadzone_h, lookahead_x, lookahead_y, recenter_delay;
	std::optional<zfix> lookahead_speed, recenter_speed;
};
extern ViewportFollowOverrides viewport_follow_overrides;
// The follow settings in effect: each script override if set, else the configured value (the
// current dmap's own if it has dmfCUSTOM_VIEWPORT_FOLLOW, else Init Data's), clamped to its
// valid range.
ViewportFollowSettings get_viewport_follow_settings();
void update_viewport();
mapscr* determine_hero_screen_from_coords();
bool edge_of_region(direction dir);
int get_screen_for_world_xy(int x, int y);
int get_screen_for_rpos(rpos_t rpos);
mapscr* get_scr_for_rpos(rpos_t rpos);
mapscr* get_scr_for_rpos_layer(rpos_t rpos, int layer);
rpos_handle_t get_rpos_handle(rpos_t rpos, int layer);
rpos_handle_t get_rpos_handle_for_world_xy(int x, int y, int layer);
rpos_handle_t get_rpos_handle_for_screen(int screen, int layer, int pos);
rpos_handle_t get_rpos_handle_for_scr(mapscr* scr, int layer, int pos);
void change_rpos_handle_layer(rpos_handle_t& rpos_handle, int layer);
combined_handle_t get_combined_handle_for_world_xy(int x, int y, int layer);
mapscr* get_scr_for_world_xy(int x, int y);
mapscr* get_scr_for_world_xy_layer(int x, int y, int layer);


int get_region_screen_offset(int screen);
int get_screen_for_region_index_offset(int offset);
mapscr* get_scr_for_region_index_offset(int offset);
bool is_in_scrolling_region();
bool is_extended_height_mode();
mapscr* get_scr(int map, int screen);
mapscr* get_scr(int screen);
mapscr* get_scr_maybe(int map, int screen);
mapscr* get_scr_if_loaded(int screen);
void remap_kept_sprites_to_new_region(int prev_origin_screen, const std::set<int32_t>* only_uids = nullptr);
mapscr* get_scr_layer(int map, int screen, int layer);
mapscr* get_scr_layer(int screen, int layer);
mapscr* get_scr_layer_valid(int screen, int layer);

mapscr* get_scr_current_region_dir(int screen, direction dir);

ffc_handle_t get_ffc_handle(ffc_id_t id);
ffc_handle_t get_ffc_handle(ffcdata* ffc);
// The ffc's id in the current region (what script engine data and ffc refs use).
ffc_id_t get_ffc_id(const ffcdata* ffc);

std::pair<int32_t, int32_t> translate_screen_coordinates_to_world(int screen, int x, int y);
std::pair<int32_t, int32_t> translate_screen_coordinates_to_world(int screen);

int32_t count_dmaps();
int32_t isdungeon();
int32_t isdungeon(int32_t screen);
int32_t isdungeon(int32_t dmap, int32_t screen);
bool canPermSecret(int32_t dmap, int32_t screen);
int32_t MAPCOMBO(int32_t x, int32_t y);
int32_t MAPCOMBO(const rpos_handle_t& rpos_handle);
int32_t MAPFFCOMBO(int32_t x,int32_t y);
int32_t MAPCSET(int32_t x,int32_t y);
int32_t MAPFLAG(int32_t x,int32_t y);
int32_t MAPCOMBOFLAG(int32_t x,int32_t y);
int32_t MAPFFCOMBOFLAG(int32_t x,int32_t y);
int32_t COMBOTYPE(int32_t x,int32_t y);
int32_t FFCOMBOTYPE(int32_t x, int32_t y);
int32_t FFORCOMBO(int32_t x, int32_t y);
int32_t MAPCOMBO2(int32_t layer,int32_t x,int32_t y);
void handle_region_load_trigger();
void handle_region_unload_trigger();
std::optional<mapscr> load_temp_mapscr_and_apply_secrets(int32_t map, int32_t screen, int32_t layer, bool secrets, bool secrets_do_replay_comment = true);
int32_t MAPCOMBO3(int32_t map, int32_t screen, int32_t layer, int32_t x, int32_t y, bool secrets = false);
int32_t MAPFLAG2(int32_t layer,int32_t x,int32_t y);
int32_t MAPCOMBOFLAG2(int32_t layer,int32_t x,int32_t y);

bool HASFLAG(int32_t flag, int32_t layer, rpos_t rpos);
bool HASFLAG_ANY(int32_t flag, rpos_t rpos);

//specific layers 1 to 6 -Z
int32_t MAPCOMBOL(int32_t layer,int32_t x,int32_t y);
int32_t MAPFLAGL(int32_t layer,int32_t x,int32_t y);
int32_t COMBOTYPEL(int32_t layer,int32_t x,int32_t y);
int32_t MAPCOMBOFLAGL(int32_t layer,int32_t x,int32_t y);

std::optional<ffc_handle_t> getFFCAt(int32_t x, int32_t y);
void eventlog_mapflags();

void setmapflag(mapscr* scr, uint32_t flag);
void setmapflag_homescr(uint32_t flag);
void setmapflag(screen_state_index_t mi, uint32_t flag);
void setmapflag(mapscr* scr, screen_state_index_t mi, uint32_t flag);
void unsetmapflag(mapscr* scr, screen_state_index_t mi, uint32_t flag, bool anyflag=false);
void unsetmapflag(screen_state_index_t mi, uint32_t flag, bool anyflag=false);
void unsetmapflag(mapscr* scr, uint32_t flag, bool anyflag = false);
bool getmapflag(int32_t screen, uint32_t flag);
bool getmapflag(mapscr* scr, uint32_t flag);

void setxmapflag(int32_t screen, uint32_t flag);
void setxmapflag(screen_state_index_t mi, uint32_t flag);
void unsetxmapflag(int32_t screen, uint32_t flag);
void unsetxmapflag(screen_state_index_t mi, uint32_t flag);
bool getxmapflag(int32_t screen, uint32_t flag);
bool getxmapflag(mapscr* scr, uint32_t flag);
bool getxmapflag(screen_state_index_t mi, uint32_t flag);

void setxdoor(screen_state_index_t mi, uint dir, uint ind, bool state = true);
bool getxdoor(screen_state_index_t mi, uint dir, uint ind);
bool getxdoor(int32_t screen, uint dir, uint ind);
bool getxdoor(mapscr* scr, uint dir, uint ind);

void set_doorstate(screen_state_index_t mi,uint dir);
void set_doorstate(uint screen, uint dir);
// Saves that a locked or boss door was opened. Unlike other doors, this also works for special screens.
void save_locked_door_opened(int screen, int dir);
void set_xdoorstate(screen_state_index_t mi,uint dir, uint ind, bool state = true);
void set_xdoorstate(int32_t screen,uint dir, uint ind, bool state = true);

int32_t WARPCODE(int32_t dmap,int32_t screen,int32_t dw);
void update_combo_cycling();
bool isSVLadder(int32_t x, int32_t y);
bool isSVPlatform(int32_t x, int32_t y);
bool checkSVLadderPlatform(int32_t x, int32_t y);
int32_t iswaterex_z3(int32_t combo, int32_t layer, int32_t x, int32_t y, bool secrets = true, bool fullcheck = false, bool LayerCheck = true, bool ShallowCheck = false, bool hero = true, optional<combined_handle_t>* out_handle = nullptr);
int32_t iswaterex(int32_t combo, int32_t map, int32_t screen, int32_t layer, int32_t x, int32_t y, bool secrets = true, bool fullcheck = false, bool LayerCheck = true, bool ShallowCheck = false, bool hero = true, optional<combined_handle_t>* out_handle = nullptr);
int32_t iswaterexzq(int32_t combo, int32_t map, int32_t screen, int32_t layer, int32_t x, int32_t y, bool secrets = true, bool fullcheck = false, bool LayerCheck = true);
bool iswater_type(int32_t type);
bool ispitfall(int32_t combo);
bool ispitfall_type(int32_t type);
bool isdamage_type(int32_t type);
bool ispitfall(int32_t x, int32_t y);
int32_t getpitfall(int32_t x, int32_t y);
optional<combined_handle_t> get_pitfall_handle(int32_t x, int32_t y);
enum
{
	ICY_BLOCK,
	ICY_PLAYER,
	ICY_MAX
};
bool check_icy(newcombo const& cmb, int type);
int get_icy(int x, int y, int type);
bool isGrassType(int32_t type);
bool isFlowersType(int32_t type);
bool isBushType(int32_t type);
bool isCuttableNextType(int32_t type);
bool isTouchyType(int32_t type);
bool isCuttableType(int32_t type);
bool isCuttableItemType(int32_t type);
bool isstepable(int32_t combo);                                 //can use ladder on it
bool isHSComboFlagType(int32_t type);
bool isHSGrabbable(newcombo const& cmb);
bool isSwitchHookable(newcombo const& cmb);
bool check_hshot(int32_t layer, int32_t x, int32_t y, bool switchhook, rpos_t *out_rpos = nullptr, ffcdata **out_ffc = nullptr);
bool ishookshottable(int32_t bx, int32_t by);
bool reveal_hidden_stairs(mapscr *s, int32_t screen, bool redraw);

bool remove_xstatecombos(const std::array<screen_handle_t, 7>& screen_handles, byte xflag, bool triggers = false);
bool remove_xstatecombos(const std::array<screen_handle_t, 7>& screen_handles, screen_state_index_t mi, byte xflag, bool triggers);
void clear_xstatecombos(const std::array<screen_handle_t, 7>& screen_handles, bool triggers = false);
void clear_xstatecombos(const std::array<screen_handle_t, 7>& screen_handles, screen_state_index_t mi, bool triggers = false);

void clear_combopos_combos(const screen_handles_t& screen_handles, screen_state_index_t mi);
void clear_combopos_combos(const screen_handles_t& screen_handles);

bool remove_xdoors(const std::array<screen_handle_t, 7>& screen_handles, screen_state_index_t mi, uint dir, uint ind, bool triggers);
void clear_xdoors(const std::array<screen_handle_t, 7>& screen_handles, bool triggers = false);
void clear_xdoors(const std::array<screen_handle_t, 7>& screen_handles, screen_state_index_t mi, bool triggers = false);

std::array<screen_handle_t, 7> create_screen_handles_one(mapscr* base_scr);
std::array<screen_handle_t, 7> create_screen_handles(mapscr* base_scr);

bool remove_screenstatecombos2(const std::array<screen_handle_t, 7>& screen_handles, bool do_layers, int32_t what1, int32_t what2);
bool remove_lockblocks(const std::array<screen_handle_t, 7>& screen_handles);
bool remove_bosslockblocks(const std::array<screen_handle_t, 7>& screen_handles);
bool remove_chests(const std::array<screen_handle_t, 7>& screen_handles);
bool remove_lockedchests(const std::array<screen_handle_t, 7>& screen_handles);
bool remove_bosschests(const std::array<screen_handle_t, 7>& screen_handles);

void delete_fireball_shooter(const rpos_handle_t& rpos_handle);

enum class TriggerSource {
	Unspecified,
	Singular,
	EnemiesScreenFlag,
	SecretsScreenState,
	Script,
	ItemsSecret,
	GenericCombo,
	LightTrigger,
	SCC,
	CheatTemp,
	CheatPerm,
};
void trigger_secrets_for_screen(TriggerSource source, mapscr* scr, bool high16only=false, int32_t single=-1);
void trigger_secrets_for_screen(TriggerSource source, int32_t screen, bool high16only=false, int32_t single=-1);
void trigger_secrets_for_screen_internal(const std::array<screen_handle_t, 7>& screen_handles, bool from_active_screen, bool high16only, int32_t single, bool do_replay_comment);

void update_freeform_combos();
void update_slopes();
bool has_bridge_at(int x, int y, int layer);
bool has_bridge_above(int x, int y, int target_layer);
bool trigger_secrets_if_flag(int32_t x, int32_t y, int32_t flag, bool setflag);
optional<screen_state_index_t> nextscr(int screen, int dir);
optional<screen_state_index_t> nextscr(screen_state_index_t mi, int dir);
std::pair<int32_t, int32_t> nextscr2(int32_t dir);
// Follows the scrolling sidewarps of `warp_scr` (default: the hero's screen).
std::pair<int32_t, int32_t> nextscr2(int m, int s, int32_t dir, const mapscr* warp_scr = nullptr);
void open_opposite_door_in_region(int screen, direction dir, int closed_door, int open_door);
void bombdoor(int32_t x,int32_t y);
bool lenscheck(mapscr* scr, int layer);
void do_ffc_layer(BITMAP* bmp, int32_t layer, const screen_handle_t& screen_handle, int32_t x, int32_t y);
void do_scrolling_layer(BITMAP *bmp, int32_t type, const screen_handle_t& screen_handle, int32_t x, int32_t y);
void do_layer(BITMAP *bmp, int32_t type, const screen_handle_t& screen_handle, int32_t x, int32_t y);
void do_layer_primitives(BITMAP *bmp, int32_t layer);
void do_walkflags(const std::array<screen_handle_t, 7>& screen_handles ,int32_t x, int32_t y);
void do_walkflags(int32_t x, int32_t y);
void do_effectflags(mapscr* scr, int32_t x, int32_t y);
void do_script_draws(BITMAP *bmp, mapscr *scr, int32_t x, int32_t y, bool hideLayer7 = false);
// Runs the queued draws that write to an offscreen bitmap and haven't run yet, on every layer, then
// removes every draw that writes to an offscreen bitmap from the queue (unless draws to the screen
// are queued too, as those may need them if they run again). For a warp, when what
// draws the frame the draws were queued on may not run them all (ex: it doesn't draw the Hero,
// whose special layers then don't run), or the frame is never drawn.
void run_pending_offscreen_script_draws();
// As run_pending_offscreen_script_draws, then empties the queue. For when what follows may draw
// the queue any number of times.
void flush_offscreen_script_draws();
void calc_darkroom_combos(screen_handles_t screen_handles, int offx, int offy);
void calc_darkroom_ffcs(mapscr* scr, int offx, int offy);
void draw_screen(bool showhero=true, bool runGeneric = false, bool drawPassiveSubscreenSeparate = false);
void put_door(mapscr* scr, BITMAP *dest, int32_t pos, int32_t side, int32_t type, bool redraw, bool even_walls=false);
void update_door(mapscr* scr, int32_t side, int32_t door, bool even_walls=false);
void putdoor(mapscr* scr, BITMAP *dest, int32_t side, int32_t door, bool redraw=true, bool even_walls=false);
void showbombeddoor(mapscr* scr, BITMAP *dest, int32_t side, int32_t offx, int32_t offy);
void openshutters(mapscr* scr);
void loadscr(int32_t destdmap, int32_t screen, int32_t ldir, bool origin_screen_overlay=false, bool no_x80_dir=false);
void clear_darkroom_bitmaps();
bool is_dark(const mapscr* scr);
bool scrolling_is_dark(const mapscr* scr);
bool is_any_dark();
std::array<mapscr, 7> loadscr2(int32_t screen);
void loadscr_old(int32_t destdmap, int32_t screen, int32_t ldir, bool overlay);
void putscr(mapscr* scr, BITMAP* dest, int32_t x, int32_t y);
void putscrdoors(mapscr* scr, BITMAP *dest, int32_t x, int32_t y);
void draw_screen_for_map_view(BITMAP* dest, const screen_handles_t& screen_handles, int x, int y);
bool _walkflag_new(std::array<const mapscr*, 7> screens, zfix_round zx, zfix_round zy, zfix const& switchblockstate, bool is_temp_screens);
bool _walkflag(zfix_round x,zfix_round y,int32_t cnt);
bool _walkflag(zfix_round x,zfix_round y,int32_t cnt,zfix const& switchblockstate);
bool _effectflag(int32_t x,int32_t y,int32_t cnt, int32_t layer = -1, bool notLink = false);
bool _walkflag(zfix_round x,zfix_round y,int32_t cnt, mapscr* m);
bool _walkflag_layer(zfix_round x,zfix_round y, int32_t layer=-1, int32_t cnt=1);
bool _walkflag_layer(zfix_round x,zfix_round y,int32_t cnt, mapscr* m);
bool _walkflag_layer_scrolling(zfix_round zx,zfix_round zy,int32_t cnt, mapscr* m);
bool _effectflag_layer(int32_t x, int32_t y, int32_t layer=-1, int32_t cnt=1, bool notLink = false);
bool water_walkflag(int32_t x,int32_t y,int32_t cnt);
bool water_walkflag(int32_t x,int32_t y);
bool hit_walkflag(int32_t x,int32_t y,int32_t cnt);
bool solpush_walkflag(int32_t x, int32_t y, solid_object const* ign = nullptr);
void map_bkgsfx(bool on);
// Sets a screen's ocean sound, restarting it if the screen is the hero's (the one whose ocean
// sound plays).
void set_screen_ocean_sfx(mapscr* scr, int32_t sfx);
void toggle_switches(dword flags, bool entry);
void toggle_switches(dword flags, bool entry, const screen_handles_t& screen_handles);
void toggle_gswitches(int32_t state, bool entry);
void toggle_gswitches(int32_t state, bool entry, const screen_handles_t& screen_handles);
void toggle_gswitches(bool* states, bool entry, const screen_handles_t& screen_handles);
void toggle_gswitches_load(const screen_handles_t& screen_handles);
void run_gswitch_timers();
void onload_gswitch_timers();

//

/****  View Map  ****/
bool displayOnMap(int32_t x, int32_t y);
void ViewMap();
int32_t onViewMap();

bool is_push(mapscr* m, int32_t pos);

enum class ScreenItemState
{
	None,
	WhenKillEnemies,
	WhenTriggerSecrets,
	MustGiveToEnemy,
	CarriedByEnemy,
};

// Enemy loading for the pSIDES/pSIDESR patterns happens over many frames.
struct side_load_state_t
{
	int32_t clk;
	int32_t cnt;
	int32_t x, y;
	int32_t pattern;
};

struct screen_state_t
{
	ScreenItemState item_state;
	bool loaded_enemies;
	bool did_enemy_secret;
	bool triggered_secrets;
	// The light triggers were completed on an earlier visit, but the secrets weren't restored, so they
	// must be completed again.
	bool redo_light_triggers;
	int open_doors;
	side_load_state_t side_load;
};

std::map<int, screen_state_t>& get_screen_states();
screen_state_t& get_screen_state(int screen);
void clear_screen_states();
void screen_item_set_state(int screen, ScreenItemState state);

void mark_visited(int screen);

int32_t get_conveyor(int32_t x, int32_t y, bool check_rates);
