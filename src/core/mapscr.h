#pragma once

class ffcdata;
struct ffc_handle_t;

// Not "ffc.h": MSVC also looks for that next to each file that includes
// this one, and finds zc/scripting/types/ffc.h for the files in there.
#include "../ffc.h"
#include <array>
#include <cstddef>
#include <vector>

enum
{
    wtCAVE, wtPASS, wtEXIT, wtSCROLL, wtIWARP, wtIWARPBLK, wtIWARPOPEN,
    wtIWARPZAP, wtIWARPWAVE, wtNOWARP, wtWHISTLE, wtMAX
};

// door codes        meaning: type | shows on subscreen map
//                       bit: 4321    0
#define dWALL           0     // 0000    0
#define dOPEN           1     // 0000    1
#define dLOCKED         2     // 0001    0
#define dUNLOCKED       3     // 0001    1
#define dSHUTTER        4     // 0010    0
#define dBOMB           6     // 0011    0
#define dBOMBED         7     // 0011    1
#define dWALK           8     // 0100    0

#define dBOSS           10    // 0101    0
#define dOPENBOSS       11    // 0101    1

#define dOPENSHUTTER    12    // 0110    0    // special case (don't show on map)
#define d1WAYSHUTTER    14    // 0111    0    // never opens
#define dNONE           16    // 1000    0    // No 'dungeon door' at all

// mapscr "valid" byte
#define mVALID          0x01
#define mVERSION        0x80

//States
#define mDOOR_UP                  0x00000001 // only dungeons use this
#define mDOOR_DOWN                0x00000002 //^
#define mDOOR_LEFT                0x00000004 //^
#define mDOOR_RIGHT               0x00000008 //^

#define mITEM                     0x00000010 // item (main screen)
#define mSPECIALITEM              0x00000020 // special item (underground)
#define mNEVERRET                 0x00000040 // enemy never returns
#define mTMPNORET                 0x00000080 // enemies don't return until you leave the dungeon

#define mLOCKBLOCK                0x00000100 // if the lockblock on the screen has been triggered
#define mBOSSLOCKBLOCK            0x00000200 // if the bosslockblock on the screen has been triggered
#define mCHEST                    0x00000400 // if the unlocked check on this screen has been opened
#define mLOCKEDCHEST              0x00000800 // if the locked chest on this screen has been opened

#define mBOSSCHEST                0x00001000 // if the boss chest on this screen has been opened
#define mSECRET                   0x00002000 // secrets on permanently. only overworld and caves use this
#define mVISITED                  0x00004000 // only overworld uses this
#define mLIGHTBEAM                0x00008000 // light beam triggers completed

#define mNO_ENEMIES_RETURN        0x00010000 // No enemies ever spawn again

#define mALL                      0x0001FFFF
#define mDEF_NORESET              (mTMPNORET|mVISITED)
#define mDEF_NOCARRYOVER          (mTMPNORET|mVISITED|mDOOR_UP|mDOOR_DOWN|mDOOR_LEFT|mDOOR_RIGHT|mNEVERRET|mNO_ENEMIES_RETURN)

#define mMAXIND          17

struct mapscr
{
	byte map;
	// The screen index of the mapscr.
	// If this mapscr is acting as a layer for an active screen, then this is the index of the base
	// screen.
	byte screen;
	byte valid;
	bool is_valid() const { return valid&mVALID; }

	byte guy;
	int32_t guytile = -1;
	byte guycs;
	word roomflags;
	word str;
	byte room;
	word item;
	byte hasitem;
	byte tilewarptype[4];
	byte tilewarpoverlayflags;
	word door_combo_set;
	byte warpreturnx[4];
	byte warpreturny[4];
	word warpreturnc;
	byte stairx;
	byte stairy;
	byte itemx;
	byte itemy;
	word color;
	byte door[4] = {dNONE,dNONE,dNONE,dNONE}; //need to add a dmapscreendoor command.
	word tilewarpdmap[4];
	byte tilewarpscr[4];
	byte exitdir;
	word enemy[10]; //GetSetScreenEnemies()
	byte pattern; // Enemy loading pattern.
	byte sidewarptype[4] = { wtSCROLL,wtSCROLL,wtSCROLL,wtSCROLL };
	byte sidewarpoverlayflags;
	byte warparrivalx;
	byte warparrivaly;
	byte path[4];
	byte maze_transition_wipe;
	byte sidewarpscr[4];
	word sidewarpdmap[4];
	byte sidewarpindex;
	word undercombo;
	byte undercset;
	word catchall;
	byte flags;
	byte flags2;
	byte flags3;
	byte flags4;
	byte flags5;
	byte flags6;
	byte flags7;
	byte flags8;
	byte flags9;
	byte flags10;
	byte flags11; // Used to be `enemyflags`.
	// The value of Damage Combo Sensitivity for the screen
	byte csensitive = 1;
	dword noreset = mDEF_NORESET;
	dword nocarry = mDEF_NOCARRYOVER;
	dword exstate_reset, exstate_carry;
	byte layermap[6];
	byte layerscreen[6];
	//  byte layerxsize[6];
	//  byte layerxspeed[6];
	//  byte layerxdelay[6];
	//  byte layerysize[6];
	//  byte layeryspeed[6];
	//  byte layerydelay[6];
	byte layeropacity[6] = {255, 255, 255, 255, 255, 255};
	word timedwarptics;
	byte nextmap;
	byte nextscr;
	word secretcombo[128];
	byte secretcset[128];
	byte secretflag[128];
	
	word data[176];
	byte sflag[176];
	byte cset[176];
	
	byte entry_x, entry_y; //Where Hero entered the screen. Used for pits, and to prevent water walking. -Z

	// This vector never shrinks during gameplay.
	// Starts empty, and is only filled up to fit `ind` as `getFFC(ind)` is called.
	// Max size is MAXFFCS.
	// NOTE: Direct access at index `ind` is only safe to do if:
	// 1) it has just been checked to be less than `numFFC()` or
	// 2) `getFFC(ind)` or `ensureFFC(ind)` was just called
	std::vector<ffcdata> ffcs;
	void shrinkToFitFFCs();
	void resizeFFC(size_t size);
	void ensureFFC(size_t ind);
	ffcdata& getFFC(size_t ind);
	ffc_handle_t getFFCHandle(int index, int screen_index_offset);
	// Like getFFCHandle, but only for reading: an FFC past the end of `ffcs` is not created.
	// Instead the handle points at a shared scratch FFC, in the state `getFFC` would create it.
	ffc_handle_t getFFCHandleForRead(int index, int screen_index_offset);
	word numFFC();
	void ffcCountMarkDirty();
	
	byte ffEffectWidth(size_t ind) const;
	void ffEffectWidth(size_t ind, byte val);
	byte ffEffectHeight(size_t ind) const;
	void ffEffectHeight(size_t ind, byte val);
	byte ffTileWidth(size_t ind) const;
	void ffTileWidth(size_t ind, byte val);
	byte ffTileHeight(size_t ind) const;
	void ffTileHeight(size_t ind, byte val);
	
	word oceansfx;
	word bosssfx;
	word secretsfx = 27;
	word holdupsfx = 20;

	int32_t music = -1;
	byte lens_layer;
	byte lens_show, lens_hide;

	script_config scrconfig;
	byte preloadscript;
	
	byte hidelayers;
	byte hidescriptlayers;
	
	string usr_notes;
	
	zfix screen_gravity, screen_terminal_v;
	
	void zero_memory();

private:
	word num_ffcs;
	bool ffc_count_dirty = true;
};

// Only exists to support `resolveScriptingObject` in src/zc/scripting/arrays.h.
struct screendata : mapscr {};

#define RFL_ALWAYS_GUY 0x0001
#define RFL_GUYFIRES   0x0002

// Screen flags: X(byte, name, mask), where byte is the mapscr member the flag is in.
// Add new screen flags here, so that everything that lists them (like the names in
// -dump-screen) picks them up.
#define SCREEN_FLAGS(X) \
	X(flags, fSHUTTERS, 0x01) \
	X(flags, fITEM, 0x02) \
	X(flags, fDARK, 0x04) \
	X(flags, fROAR, 0x08)                           /* DEFUNCT */ \
	X(flags, fWHISTLE, 0x10) \
	X(flags, fLADDER, 0x20) \
	X(flags, fMAZE, 0x40) \
	X(flags, fSEA_SFX, 0x80)                        /* DEFUNCT */ \
	\
	X(flags2, wfUP, 0x01)                           /* Side warp */ \
	X(flags2, wfDOWN, 0x02)                         /* Side warp */ \
	X(flags2, wfLEFT, 0x04)                         /* Side warp */ \
	X(flags2, wfRIGHT, 0x08)                        /* Side warp */ \
	X(flags2, fSECRET_SFX, 0x10) \
	X(flags2, fAIRCOMBOS, 0x20) \
	X(flags2, fFLOATTRAPS, 0x40) \
	X(flags2, fCLEARSECRET, 0x80) \
	\
	X(flags3, fHOLDITEM, 0x01) \
	X(flags3, fCYCLEONINIT, 0x02) \
	X(flags3, fINVISROOM, 0x04) \
	X(flags3, fINVISHERO, 0x08) \
	X(flags3, fNOSUBSCR, 0x10) \
	X(flags3, fIWARP_SPRITE_CARRYOVER, 0x20) \
	X(flags3, fNOSUBSCROFFSET, 0x40) \
	X(flags3, fENEMIESRETURN, 0x80) \
	\
	X(flags4, fOVERHEADTEXT, 0x01)                  /* What's this? */ \
	X(flags4, fITEMWARP, 0x02)                      /* What's this? */ \
	X(flags4, fTIMEDDIRECT, 0x04) \
	X(flags4, fDISABLETIME, 0x08) \
	X(flags4, fENEMYSCRTPERM, 0x10) \
	X(flags4, fNOITEMRESET, 0x20)                   /* What's this? */ \
	X(flags4, fSAVEROOM, 0x40) \
	X(flags4, fAUTOSAVE, 0x80) \
	\
	X(flags5, fRANDOMTIMEDWARP, 0x01) \
	X(flags5, fDAMAGEWITHBOOTS, 0x02) \
	X(flags5, fDIRECTAWARP, 0x04) \
	X(flags5, fDIRECTSWARP, 0x08) \
	X(flags5, fTEMPSECRETS, 0x10) \
	/* what is going on with 0x20? */ \
	X(flags5, fTOGGLEDIVING, 0x40) \
	X(flags5, fNOFFCARRYOVER, 0x80) \
	\
	X(flags6, fCAVEROOM, 0x01) \
	X(flags6, fDUNGEONROOM, 0x02) \
	X(flags6, fTRIGGERFPERM, 0x04) \
	X(flags6, fCONTINUEHERE, 0x08) \
	X(flags6, fNOCONTINUEHERE, 0x10) \
	X(flags6, fTRIGGERF1631, 0x20) \
	X(flags6, fTOGGLERINGDAMAGE, 0x40) \
	X(flags6, fWRAPAROUNDFF, 0x80) \
	\
	X(flags7, fLAYER3BG, 0x01) \
	X(flags7, fLAYER2BG, 0x02) \
	X(flags7, fITEMFALLS, 0x04) \
	X(flags7, fSIDEVIEW, 0x08) \
	X(flags7, fNOHEROMARK, 0x10) \
	X(flags7, fSPECITEMMARK, 0x20)                  /* What's this? */ \
	X(flags7, fWHISTLEPAL, 0x40) \
	X(flags7, fWHISTLEWATER, 0x80) \
	\
	X(flags8, fGENERALSCRIPT1, 0x01) \
	X(flags8, fGENERALSCRIPT2, 0x02) \
	X(flags8, fGENERALSCRIPT3, 0x04) \
	X(flags8, fGENERALSCRIPT4, 0x08) \
	X(flags8, fGENERALSCRIPT5, 0x10) \
	X(flags8, fMAZEvSIDEWARP, 0x20) \
	X(flags8, fSECRETITEM, 0x40) \
	X(flags8, fITEMSECRET, 0x80) \
	\
	X(flags9, fITEMSECRETPERM, 0x01) \
	X(flags9, fITEMRETURN, 0x02) \
	X(flags9, fBELOWRETURN, 0x04)                   /* Special Item Always Returns */ \
	X(flags9, fDARK_DITHER, 0x08) \
	X(flags9, fDARK_TRANS, 0x10) \
	X(flags9, fDISABLE_MIRROR, 0x20) \
	X(flags9, fENEMY_WAVES, 0x40) \
	X(flags9, fENEMIES_STAY_DEAD, 0x80) \
	\
	X(flags10, fMAZE_CAN_GET_LOST, 0x01) \
	X(flags10, fMAZE_LOOPY, 0x02) \
	X(flags10, fSCREEN_GRAVITY, 0x04) \
	\
	X(flags11, efZORA, 0x01) \
	X(flags11, efTRAP4, 0x02) \
	X(flags11, efTRAP2, 0x04) \
	X(flags11, efROCKS, 0x08) \
	X(flags11, efFIREBALLS, 0x10) \
	X(flags11, efLEADER, 0x20) \
	X(flags11, efCARRYITEM, 0x40) \
	X(flags11, efBOSS, 0x80)

#define SCREEN_FLAG_CONSTANT(byte, name, mask) constexpr int name = mask;
SCREEN_FLAGS(SCREEN_FLAG_CONSTANT)
#undef SCREEN_FLAG_CONSTANT

//lens layer effects
#define llNORMAL        0
#define llLENSHIDES     8
#define llLENSSHOWS     16

// room types
enum
{
	rNONE, rSP_ITEM, rINFO, rMONEY, rGAMBLE, rREPAIR, rRP_HC, rGRUMBLE,
	rTRIFORCE, rP_SHOP, rSHOP, rBOMBS, rSWINDLE, r10RUPIES, rWARP,
	rGANON, rZELDA, rITEMPOND, rMUPGRADE, rLEARNSLASH, rARROWS, rTAKEONE,
	rBOTTLESHOP,
	rMAX
};

struct region_data
{
	int origin_screen;
	int width;
	int height;
};

typedef std::array<byte, MAPSCRSNORMAL> region_ids_t;

// Region data for an entire map.
struct regions_data
{
	// [8 rows][half byte for each screen in a row]
	// Covers an entire map.
	// Currently the only valid nibble values are 0-9.
	// 0 indicates that screen is not a scrolling region.
	// Positive values indicate a contiguous scrolling region.
	// Currently, scrolling regions MUST be rectangles and have no holes.
	// IDs can be repeated - they currently don't hold any special meaning.
	byte region_ids[8][8];

	byte get_region_id(int screen_x, int screen_y) const;
	byte get_region_id(int screen) const;
	void set_region_id(int screen, byte value);
	bool is_same_region(int screen_1, int screen_2) const;
	void for_each_screen(int screen, const std::function<void(int)>& fn) const;
	region_ids_t get_all_region_ids() const;
};

void determine_region_size(const region_ids_t& region_ids, int input_screen, int& origin_scr_x, int& origin_scr_y, int& end_scr_x, int& end_scr_y);

struct region_description {
	int region_id;
	int screen;
	int w, h;
};
bool get_all_region_descriptions(std::vector<region_description>& result, const region_ids_t& region_ids);

extern std::array<regions_data, MAXMAPS> Regions;
// Every map screen (136 per map).
extern std::vector<mapscr> TheMaps;
extern word map_count;

// The index into `TheMaps` (and `game->screen_data`) of a screen. `map` counts from 0, and `screen`
// must be one the map has: a larger one would be a screen of the next map. Check values that come
// from a script or a quest file with `is_valid_map_screen` first.
//
// Not for the saved state of a screen (`game->maps`, ...), which has fewer screens per map. See
// `mapind`.
int map_screen_index(int map, int screen);
// If `screen` is one that a map has, including the special screens (0x80 to 0x87). `map` counts from
// 0, and must exist.
bool is_valid_map_screen(int map, int screen);
// The index for a screen picked by a script or by the quest data, which may not be one that the map
// has. A screen past the last one of its map is on the next map. The index may be outside of
// `TheMaps`.
int unchecked_map_screen_index(int map, int screen);
int screen_index_direction(int screen, direction dir);
const mapscr* get_canonical_scr(int map, int screen);
int map_scr_xy_to_index(int x, int y);

struct map_info // misc data for entire maps
{
	word autolayers[6];
	word autopalette;

	bool operator==(map_info const& other) const = default;
};
extern std::vector<map_info> map_infos;
