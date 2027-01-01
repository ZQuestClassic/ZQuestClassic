#include "zc/scripting/types/game.h"

#include "core/dmap.h"
#include "base/general.h"
#include "core/handles.h"
#include "core/mapscr.h"
#include "core/misctypes.h"
#include "core/msgstr.h"
#include "core/qrs.h"
#include "base/version.h"
#include "core/zdefs.h"
#include "components/zasm/defines.h"
#include "zc/combos.h"
#include "zc/ffscript.h"
#include "zc/guys.h"
#include "zc/hero.h"
#include "zc/maps.h"
#include "zc/scripting/arrays.h"
#include "zc/scripting/common.h"
#include "zc/scripting/sram.h"
#include "zc/scripting/types/bitmap.h"
#include "zc/scripting/types/mapdata.h"
#include "zc/scripting/types/musicdata.h"
#include "advanced_music.h"
#include "zc/scripting/types/savedportal.h"
#include "zc/scripting/zasm_check.h"
#include "zc/title.h"
#include "zc/zelda.h"
#include "zc/scripting/script_object.h"

#include <optional>

extern refInfo *ri;
extern int32_t sarg1;
extern int32_t sarg2;
extern int32_t sarg3;
extern bool scriptCanSave;
extern uint8_t using_SRAM;

namespace {

// If `index` is currently being used as a layer for the origin screen, return that layer index.
int whichlayer(int map, int screen)
{
	for (int32_t i = 0; i < 6; i++)
	{
		if (map == origin_scr->layermap[i] - 1 && screen == origin_scr->layerscreen[i])
			return i;
	}

	return -1;
}

void do_getsavename()
{
	int32_t arrayptr = get_register(sarg1);
	
	ArrayH::setArray(arrayptr, string(game->get_name()));
}

// Sets the number of subscreens in a list. Adding or removing subscreens moves them in memory, so
// the engine's pointers into the list are found again by their index - or cleared, if their
// subscreen was removed. This keeps an open (or queued) subscreen that isn't the dmap's.
static void resize_subscreen_list(std::vector<ZCSubscreen>& list, byte sub_type, int32_t value)
{
	if (value < 0)
		return;

	size_t sz = vbound(value/10000, 0, 256);
	if (sz == list.size())
		return;

	ZCSubscreen** pointers[] = {&new_subscreen_active, &new_subscreen_passive,
		&new_subscreen_overlay, &new_subscreen_map, &FFCore.queued_subscreen};
	int indices[std::size(pointers)];
	for (size_t i = 0; i < std::size(pointers); ++i)
	{
		indices[i] = -1;
		for (size_t q = 0; q < list.size(); ++q)
		{
			if (*pointers[i] == &list[q])
			{
				indices[i] = q;
				break;
			}
		}
	}

	while (list.size() < sz)
		list.emplace_back().sub_type = sub_type;
	while (list.size() > sz)
		list.pop_back();

	for (size_t i = 0; i < std::size(pointers); ++i)
	{
		if (indices[i] >= 0)
			*pointers[i] = size_t(indices[i]) < sz ? &list[indices[i]] : nullptr;
	}
	if (new_sub_indexes[sub_type] >= int(sz))
		new_sub_indexes[sub_type] = -1;
}

void do_getscreenflags()
{
	int32_t map     = (GET_D(rEXP1) / 10000) - 1;
	int32_t scrn  = GET_D(rINDEX2) / 10000;
	int32_t flagset = GET_D(rINDEX) / 10000;
	
	if(BC::checkMapID(map) != SH::_NoError ||
			BC::checkBounds(scrn, 0, 0x87) != SH::_NoError ||
			BC::checkBounds(flagset, 0, 9) != SH::_NoError)
		return;
		
	set_register(sarg1, get_screenflags(&TheMaps[map_screen_index(map, scrn)], flagset));
}

void do_setsavename()
{
	int32_t arrayptr = get_register(sarg1);
	
	string str;
	ArrayH::getString(arrayptr, str);
	byte j;

	for(j = 0; str[j] != '\0'; j++)
	{
		if(j >= 8)
		{
			Z_scripterrlog("String supplied to 'Game->GetSaveName' too large\n");
			return;
		}
	}

	game->set_name(str);
}

void do_getmessage(const bool v)
{
	int32_t ID = SH::get_arg(sarg1, v) / 10000;
	int32_t arrayptr = get_register(sarg2);
	
	if(BC::checkMessage(ID) != SH::_NoError)
		return;

	auto encoding_type = get_qr(qr_OLD_SCRIPTS_MESSAGE_DATA_BINARY_ENCODING) ?
		MsgStr::EncodingType::Binary :
		MsgStr::EncodingType::Ascii;
	std::string text = MsgStrings[ID].serialize(encoding_type);
	// 3.0 grew the array here even before every function did, but 2.55 truncated.
	ArrayH::setArray(arrayptr, text, QHeader.version_major >= 3);
}

void do_setmessage(const bool v)
{
	int32_t ID = SH::get_arg(sarg1, v) / 10000;
	int32_t arrayptr = get_register(sarg2);
	
	if(BC::checkMessage(ID) != SH::_NoError)
		return;
	
	std::string text;
	ArrayH::getString(arrayptr, text, MSG_NEW_SIZE);

	auto encoding_type = get_qr(qr_OLD_SCRIPTS_MESSAGE_DATA_BINARY_ENCODING) ?
		MsgStr::EncodingType::Binary :
		MsgStr::EncodingType::Ascii;
	MsgStrings[ID].set(text, encoding_type);
}

void do_getdmapname(const bool v)
{
	int32_t ID = SH::get_arg(sarg1, v) / 10000;
	int32_t arrayptr = get_register(sarg2);
	
	if(BC::checkDMapID(ID) != SH::_NoError)
		return;
		
	ArrayH::setArray(arrayptr, string(DMaps[ID].name));
}

void do_setdmapname(const bool v)
{
	int32_t ID = SH::get_arg(sarg1, v) / 10000;
	int32_t arrayptr = get_register(sarg2);

	string filename_str;
	
	if(BC::checkDMapID(ID) != SH::_NoError)
		return;
		
	ArrayH::getString(arrayptr, filename_str, 22);
	strncpy(DMaps[ID].name, filename_str.c_str(), 21);
	DMaps[ID].name[20]='\0';
}

void do_getdmaptitle(const bool v)
{
	int32_t ID = SH::get_arg(sarg1, v) / 10000;
	int32_t arrayptr = get_register(sarg2);
	
	if(BC::checkDMapID(ID) != SH::_NoError)
		return;
		
	ArrayH::setArray(arrayptr, string(DMaps[ID].title), !get_qr(qr_OLD_DMAP_INTRO_STRINGS));
}


void do_setdmaptitle(const bool v)
{
	int32_t ID = SH::get_arg(sarg1, v) / 10000;
	int32_t arrayptr = get_register(sarg2);
	string filename_str;
	
	if(BC::checkDMapID(ID) != SH::_NoError)
		return;
		
	if (get_qr(qr_OLD_DMAP_INTRO_STRINGS))
	{
		char namestr[21];
		ArrayH::getString(arrayptr, filename_str, 21);
		strncpy(namestr, filename_str.c_str(), 20);
		namestr[20] = '\0';
		DMaps[ID].title.assign(namestr);
	}
	else
	{
		ArrayH::getString(arrayptr, filename_str, ArrayH::getSize(arrayptr));
		DMaps[ID].title = filename_str;
	}
}

void do_getdmapintro(const bool v)
{
	int32_t ID = SH::get_arg(sarg1, v) / 10000;
	int32_t arrayptr = get_register(sarg2);
	
	if(BC::checkDMapID(ID) != SH::_NoError)
		return;
		
	ArrayH::setArray(arrayptr, string(DMaps[ID].intro));
}


void do_setdmapintro(const bool v)
{
	int32_t ID = SH::get_arg(sarg1, v) / 10000;
	int32_t arrayptr = get_register(sarg2);
	string filename_str;
	
	if(BC::checkDMapID(ID) != SH::_NoError)
		return;
		
	ArrayH::getString(arrayptr, filename_str, 73);
	strncpy(DMaps[ID].intro, filename_str.c_str(), 72);
	DMaps[ID].intro[72]='\0';
}

} // end namespace

// Warns if a script gives a screen that `map` (from 1) doesn't have. Some quests do this, so it isn't
// rejected. `index` is the index into `TheMaps` of the screen that is used instead.
static void warn_wrong_map_screen(const char* function, int map, int screen, int index)
{
	if (screen >= 0 && screen < MAPSCRS)
		return;

	if (!FFCore.is_first_wrong_screen_use(function, map, screen))
		return;

	current_zasm_context = function;
	scripting_log_error_with_context("Warning: map {} has no screen {}. Using screen {} of map {} instead.",
		map, screen, index % MAPSCRS, index / MAPSCRS + 1);
	current_zasm_context = "";
}

// Warns if a script gives a screen that `dmap` has no D[] for, which uses that of another dmap. Some
// quests do this, so it isn't rejected.
static void warn_wrong_dmap_screen(const char* function, int dmap, int screen)
{
	if (screen >= 0 && screen < MAPSCRSNORMAL)
		return;

	// This is an error already.
	int index = dmap * MAPSCRSNORMAL + screen;
	if (index < 0 || index >= game->screen_d.size())
		return;

	if (!FFCore.is_first_wrong_screen_use(function, dmap, screen))
		return;

	current_zasm_context = function;
	scripting_log_error_with_context("Warning: screen {} of dmap {} has no D[]. Using screen {} of dmap {} instead.",
		screen, dmap, index % MAPSCRSNORMAL, index / MAPSCRSNORMAL);
	current_zasm_context = "";
}

// This is for the deprecated Game->GetComboData functions (and friends).
static int HandleGameScreenGetter(std::function<int(mapscr*, int)> cb, const char* context)
{
	int32_t pos = (GET_D(rINDEX))/10000;
	int32_t screen = (GET_D(rEXP1)/10000);
	int32_t map = (GET_D(rINDEX2)/10000)-1;
	// A negative screen is read from the previous map.
	int32_t index = zc_max(unchecked_map_screen_index(map, screen), 0);
	int32_t layr = whichlayer(map, screen);

	if (pos < 0 || pos >= 176) 
	{
		Z_scripterrlog("Invalid combo position (%d) passed to %s\n", pos, context);
		return -10000;
	}
	else if (screen >= MAPSCRS)
	{
		Z_scripterrlog("Invalid Screen (%d) passed to %s\n", screen, context);
		return -10000;
	}
	else if (map >= map_count) 
	{
		Z_scripterrlog("Invalid Map (%d) passed to %s\n", map, context);
		return -10000;
	}
	else if (map < 0) return 0; // No layer present. [2025 note: weird...]
	else
	{
		warn_wrong_map_screen(context, map + 1, screen, index);

		// Since this is deprecated, we only support looking at the temporary for the origin screen.
		if (map == cur_map && screen == cur_screen)
			return cb(origin_scr, pos);
		else if (layr > -1)
			return cb(get_scr_layer(cur_screen, layr + 1), pos);
		else return cb(&TheMaps[index], pos);
	}
}

// This is for the deprecated SetComboData functions (and friends).
static auto ResolveGameScreens(const char* context)
{
	struct result_t
	{
		rpos_handle_t canonical_rpos_handle;
		rpos_handle_t tmp_rpos_handle;
		rpos_handle_t tmp_layer_rpos_handle;
	};
	result_t result{};

	int32_t pos = (GET_D(rINDEX))/10000;
	int32_t screen = (GET_D(rEXP1)/10000);
	int32_t map = (GET_D(rINDEX2)/10000)-1;
	// A negative screen is read from the previous map.
	int32_t index = zc_max(unchecked_map_screen_index(map, screen), 0);
	int32_t layr = whichlayer(map, screen);

	if (pos < 0 || pos >= 176) 
	{
		Z_scripterrlog("Invalid combo position (%d) passed to %s", pos, context);
		return result;
	}
	if (screen >= MAPSCRS) 
	{
		Z_scripterrlog("Invalid Screen (%d) passed to %s", screen, context);
		return result;
	}
	if (unsigned(map) >= map_count) 
	{
		Z_scripterrlog("Invalid Map (%d) passed to %s", map, context);
		return result;
	}

	warn_wrong_map_screen(context, map + 1, screen, index);

	result.canonical_rpos_handle = {&TheMaps[index], &TheMaps[index], screen, 0, (rpos_t)pos, pos};

	// Since this is deprecated, we only support looking at the temporary for the origin screen.
	if (map == cur_map && screen == cur_screen)
		result.tmp_rpos_handle = {origin_scr, origin_scr, screen, 0, (rpos_t)pos, pos};
	if (layr > -1)
		result.tmp_layer_rpos_handle = {
			get_scr_layer(cur_screen, 0),
			get_scr_layer(cur_screen, layr + 1),
			screen,
			layr + 1,
			(rpos_t)pos,
			pos
		};

	return result;
}

// The index into `game->maps` for the deprecated Game->GetScreenState and Game->SetScreenState, or
// nullopt if there is no such state. Special screens have none.
//
// `index` is map * MAPSCRS + screen, which the bindings compute. So a screen of MAPSCRS or more can't be
// told apart from one of the next map.
static std::optional<screen_state_index_t> get_screen_state_index(int index)
{
	int map = index < 0 ? -1 : index / MAPSCRS;
	if (BC::checkMapID(map) != SH::_NoError)
		return std::nullopt;

	int screen = index % MAPSCRS;
	if (screen >= MAPSCRSNORMAL)
	{
		scripting_log_error_with_context("Invalid screen ({}): special screens have no state", screen);
		return std::nullopt;
	}

	return mapind(map, screen);
}

int32_t game_get_register(int32_t reg)
{
	int32_t ret = 0;

	switch (reg)
	{
		case ZELDAVERSION:
		{
			auto version = getVersion();
			ret = version.major * 10000 + version.minor * 100 + version.patch; //Do *not* multiply by 10,000!
			break;
		}
		case ZELDABUILD:
			ret = (int32_t)VERSION_BUILD*10000;
			break;
		
		case ZSCRIPTVERSION: 
		{
			ret = (quest_format[vLastCompile]) * 10000;
			break;
		}
		
		case ZELDABETATYPE:
		{
			ret = int32_t(getAlphaState()*10000);
			break;
		}
		case ZELDABETA:
		{
			int ver = 120;
			ret = int32_t(ver*10000);
			break;
		}
		case GAMEDEATHS:
			ret=game->get_deaths()*10000;
			break;
			
		case GAMECHEAT:
			ret=cheat*10000;
			break;
			
		case GAMEMAXCHEAT:
			ret=maxcheat*10000;
			break;
		
		case GAME_SAVEMENU_F6:
			ret = QMisc.savemenu_f6 * 10000;
			break;
		
		case GAME_SAVEMENU_GAMEOVER:
			ret = QMisc.savemenu_game_over * 10000;
			break;
			
		case GAMETIME:
			ret=game->get_time();
			break;// Can't multiply by 10000 or the maximum result is too big
		case ACTIVESSSPEED:
			ret=Hero.subscr_speed*10000;
			break;// Can't multiply by 10000 or the maximum result is too big
			
		case GAMETIMEVALID:
			ret=game->get_timevalid()?10000:0;
			break;
			
		case GAMEHASPLAYED:
			ret=game->get_hasplayed()?10000:0;
			break;
		
		case TYPINGMODE:
			ret=FFCore.kb_typing_mode?10000:0;
			break;
		
		case SKIPCREDITS:
			ret=FFCore.skip_ending_credits?10000:0;
			break;
		
		case SKIPF6:
			ret=get_qr(qr_NOCONTINUE)?10000:0;
			break;
			
		case GAMESTANDALONE:
			ret=standalone_mode?10000:0;
			break;
		
		case GAMECONTSCR:
			ret=game->get_continue_scrn()*10000;
			break;
			
		case GAMECONTDMAP:
			ret=game->get_continue_dmap()*10000;
			break;
			
		case GAMEENTRSCR:
			ret=lastentrance*10000;
			break;
			
		case GAMEENTRDMAP:
			ret=lastentrance_dmap*10000;
			break;
		
		case GAMEMOUSECURSOR:
		{
			ret = game_mouse_index*10000;
			break;
		}

		case CURMAP:
			ret=(1+cur_map)*10000;
			break;
			
		case CURSCR:
			ret=cur_screen*10000;
			break;

		case HERO_SCREEN:
			ret=Hero.current_screen*10000;
			break;

		case ALLOCATEBITMAPR:
			ret=FFCore.get_free_bitmap();
			break;
			
		case CURDSCR:
		{
			int32_t di = (get_currscr()-DMaps[get_currdmap()].xoff);
			ret=(DMaps[get_currdmap()].type==dmOVERW ? cur_screen : di)*10000;
		}
		break;
		
		case GAMEMAXMAPS:
			ret = (map_count)*10000;
			break;
		case GAMENUMMESSAGES:
			ret = (msg_count-1) * 10000; 
			break;
		
		case CURDMAP:
			ret=cur_dmap*10000;
			break;
			
		case CURLEVEL:
			ret=DMaps[get_currdmap()].level*10000;
			break;
			
		case GAMECLICKFREEZE:
			ret=disableClickToFreeze?0:10000;
			break;

		case NOACTIVESUBSC:
			ret=Hero.stopSubscreenFalling()?10000:0;
			break;

		case COMBODDM:
		{
			ret = HandleGameScreenGetter([](mapscr* scr, int pos) { return scr->data[pos] * 10000; }, "Game->GetComboData");
		}
		break;
		
		case COMBOCDM:
		{
			ret = HandleGameScreenGetter([](mapscr* scr, int pos) { return scr->cset[pos] * 10000; }, "Game->GetComboCSet");
		}
		break;
		
		case COMBOFDM:
		{
			ret = HandleGameScreenGetter([](mapscr* scr, int pos) { return scr->sflag[pos] * 10000; }, "Game->GetComboFlag");
		}
		break;
		
		case COMBOTDM:
		{
			ret = HandleGameScreenGetter([](mapscr* scr, int pos) { return combobuf[scr->data[pos]].type * 10000; }, "Game->GetComboType");
		}
		break;
		
		case COMBOIDM:
		{
			ret = HandleGameScreenGetter([](mapscr* scr, int pos) { return combobuf[scr->data[pos]].flag * 10000; }, "Game->GetComboInherentFlag");
		}
		break;
		
		case COMBOSDM:
		{
			ret = HandleGameScreenGetter([](mapscr* scr, int pos) { return (combobuf[scr->data[pos]].walk&15) * 10000; }, "Game->GetComboSolid");
		}
		break;

		case SCREENSTATEDD:
		{
			int32_t flag = GET_D(rINDEX2) / 10000;

			if (auto mi = get_screen_state_index(GET_D(rINDEX) / 10000))
				ret=(game->maps.get(*mi) >> flag & 1) ? 10000 : 0;
			else
				ret=0;
				
			break;
		}

		case GAMEASUBOPEN:
		{
			ret = subscreen_open && !map_subscreen_open ? 10000 : 0;
			break;
		}
		case GAMEASUBYOFF:
		{
			ret = active_sub_yoff*10000;
			break;
		}
		case GAMEMSUBOPEN:
		{
			ret = subscreen_open && map_subscreen_open ? 10000 : 0;
			break;
		}
		case GAMENUMASUB:
		{
			ret = subscreens_active.size()*10000;
			break;
		}
		case GAMENUMMSUB:
		{
			ret = subscreens_map.size()*10000;
			break;
		}
		case GAMENUMOSUB:
		{
			ret = subscreens_overlay.size()*10000;
			break;
		}
		case GAMENUMPSUB:
		{
			ret = subscreens_passive.size()*10000;
			break;
		}
		case SCRIPTRAM:
		case GLOBALRAM:
			ret = ArrayH::getElement(GET_D(rINDEX), GET_D(rINDEX2) / 10000);
			break;
		case SCRIPTRAMD:
		case GLOBALRAMD:
			ret = ArrayH::getElement(GET_D(rINDEX), 0);
			break;
		case INCQST:
		{
			int32_t newqst = 0;
			if ( game->get_quest() < 255 )  //255 is a custom quest
			{
				newqst = (game->get_quest()+1);
			}
			else
			{
				newqst = 1;
			}
			if ( newqst < 11 ) 
			{

				ret = newqst * 10000;
				Quit = qINCQST;
				//ending();

			}
			else ret = -10000;
			break;
		}
		case LOADMAPDATA:
			ret=FFScript::loadMapData();
			break;
		case SAVEDPORTALCOUNT:
		{
			ret = game->user_portals.size()*10000;
			break;
		}
		case SDDD:
			warn_wrong_dmap_screen("Game->GetScreenD", get_currdmap(), GET_D(rINDEX) / 10000);
			ret=FFScript::get_screen_d((GET_D(rINDEX))/10000 + ((get_currdmap())<<7), GET_D(rINDEX2) / 10000);
			break;
		case SDDDD:
			warn_wrong_dmap_screen("Game->GetDMapScreenD", GET_D(rINDEX) / 10000, GET_D(rINDEX2) / 10000);
			ret=FFScript::get_screen_d(GET_D(rINDEX2) / 10000 + ((GET_D(rINDEX)/10000)<<7), GET_D(rEXP1) / 10000);
			break;
		case SPRITEMAXLWPN:
		{
			//No bounds check, as this is a universal function and works from NULL pointers!
			ret = Lwpns.getMax() * 10000;
			break;
		}

		default: ZASM_NOTREACHED();
	}

	return ret;
}

void game_set_register(int32_t reg, int32_t value)
{
	switch (reg)
	{
		case GAMEDEATHS:
			game->set_deaths(value/10000);
			break;
			
		case GAMECHEAT:
			cheat=vbound(value/10000,0,4);
			if(maxcheat < cheat) maxcheat = cheat;
			if(cheat) game->did_cheat(true);
			break;
		
		case GAMEMAXCHEAT:
			maxcheat=vbound(value/10000,0,4);
			game->set_cheat(maxcheat);
			if(cheat > maxcheat) cheat = maxcheat;
			break;
		
		case GAME_SAVEMENU_F6:
			QMisc.savemenu_f6 = vbound(value/10000, 0, NUM_SAVE_MENUS);
			break;
		
		case GAME_SAVEMENU_GAMEOVER:
			QMisc.savemenu_game_over = vbound(value/10000, 0, NUM_SAVE_MENUS);
			break;
			
		case GAMETIME:
			game->set_time(value);
			break; // Can't multiply by 10000 or the maximum result is too big
		
		case ACTIVESSSPEED:
			Hero.subscr_speed = vbound((value/10000),1,85);
			break; // Can't multiply by 10000 or the maximum result is too big
			
		case GAMETIMEVALID:
			game->set_timevalid((value/10000)?1:0);
			break;
			
		case GAMEHASPLAYED:
			game->set_hasplayed((value/10000)?1:0);
			break;
		
		case TYPINGMODE:
			FFCore.kb_typing_mode = ((value/10000)?true:false);
			break;
		
		case SKIPCREDITS:
			FFCore.skip_ending_credits = ((value/10000)?true:false);
			break;
		
		case SKIPF6:
			set_qr(qr_NOCONTINUE,((value/10000)?1:0));
			break;
		case GAMESTANDALONE:
			break; //read-only
		
		case GAMECONTSCR:
			game->set_continue_scrn(value/10000);
			break;
			
		case GAMECONTDMAP:
			if (BC::checkDMapID(value/10000) != SH::_NoError)
				break;
			game->set_continue_dmap(value/10000);
			break;
			
		case GAMEENTRSCR:
			lastentrance=value/10000;
			break;
			
		case GAMEENTRDMAP:
			if (BC::checkDMapID(value/10000) != SH::_NoError)
				break;
			lastentrance_dmap=value/10000;
			break;
		
		case GAMEMOUSECURSOR:
		{
			int v = value/10000;
			if(v < 0 || v >= ZCM_MAX)
				break;
			game_mouse_index = v;
			game_mouse();
			break;
		}

		case GAMECLICKFREEZE:
			disableClickToFreeze=value==0;
			break;

		case NOACTIVESUBSC:
			Hero.stopSubscreenFalling((value/10000)?1:0);
			break;

		case COMBODDM:
		{
			value = vbound(value/10000,0,MAXCOMBOS-1);
			auto result = ResolveGameScreens("Game->SetComboData");
			if (result.canonical_rpos_handle)
				result.canonical_rpos_handle.set_data(value);
			if (result.tmp_rpos_handle)
			{
				screen_combo_modify_preroutine(result.tmp_rpos_handle);
				result.tmp_rpos_handle.set_data(value);
				screen_combo_modify_postroutine(result.tmp_rpos_handle);
				//Start the script for the new combo
				FFCore.reset_script_engine_data(ScriptType::Combo, get_combopos_ref(result.tmp_rpos_handle));
				//Not ure if combodata arrays clean themselves up, or leak. -Z
				//Not sure if this could result in stack corruption. 
			}
			// TODO: shouldn't this be running screen_combo_modify_preroutine/screen_combo_modify_postroutine?
			if (result.tmp_layer_rpos_handle)
				result.tmp_layer_rpos_handle.set_data(value);
		}
		break;
		
		case COMBOCDM:
		{
			value = (value/10000)&15;
			auto result = ResolveGameScreens("Game->SetComboCSet");
			if (result.canonical_rpos_handle)
				result.canonical_rpos_handle.set_cset(value);
			// NOTE: should probably run screen_combo_modify_preroutine/screen_combo_modify_postroutine like other cset setters,
			// but i think it doesn't matter yet b/c those things don't ever look at cset.
			if (result.tmp_rpos_handle)
				result.tmp_rpos_handle.set_cset(value);
			if (result.tmp_layer_rpos_handle)
				result.tmp_layer_rpos_handle.set_cset(value);
		}
		break;
		
		case COMBOFDM:
		{
			value = value / 10000;
			auto result = ResolveGameScreens("Game->SetComboFlag");
			if (result.canonical_rpos_handle)
				result.canonical_rpos_handle.set_sflag(value);
			if (result.tmp_rpos_handle)
				result.tmp_rpos_handle.set_sflag(value);
			if (result.tmp_layer_rpos_handle)
				result.tmp_layer_rpos_handle.set_sflag(value);
		}
		break;
		
		case COMBOTDM:
		{
			int32_t pos = (GET_D(rINDEX))/10000;
			int32_t sc = (GET_D(rEXP1)/10000);
			int32_t m = (GET_D(rINDEX2)/10000)-1;
			int32_t screen = zc_max(unchecked_map_screen_index(m, sc), 0);
						    
			if(pos < 0 || pos >= 176) 
			{
				Z_scripterrlog("Invalid combo position (%d) passed to SetComboType", pos);
				break;
			}
			if(screen < 0) 
			{
				Z_scripterrlog("Invalid Screen ID (%d) passed to SetComboType", screen);
				break;
			}
			if(sc >= MAPSCRS) 
			{
				Z_scripterrlog("Invalid Screen ID (%d) passed to SetComboType", sc);
				break;
			}
			if(unsigned(m) >= map_count) 
			{
				Z_scripterrlog("Invalid Map ID (%d) passed to SetComboType", m);
				break;
			}
				
			if(unsigned(value/10000) >= cMAX)
			{
				Z_scripterrlog("Invalid combo type (%d) passed to SetComboType", value/10000);
				break;
			}

			warn_wrong_map_screen("Game->SetComboType", m + 1, sc, screen);
			int32_t cdata = TheMaps[screen].data[pos];
			screen_combo_modify_pre(cdata);
			combobuf[cdata].type=value/10000;
			screen_combo_modify_post(cdata);
		}
		break;
		
		case COMBOIDM:
		{
			int32_t pos = (GET_D(rINDEX))/10000;
			int32_t sc = (GET_D(rEXP1)/10000);
			int32_t m = (GET_D(rINDEX2)/10000)-1;
			int32_t screen = zc_max(unchecked_map_screen_index(m, sc), 0);
						    
			if(pos < 0 || pos >= 176) 
			{
				Z_scripterrlog("Invalid combo position (%d) passed to GetComboInherentFlag", pos);
				break;
			}
			if(screen < 0) 
			{
				Z_scripterrlog("Invalid Screen ID (%d) passed to GetComboInherentFlag", screen);
				break;
			}
			if(sc >= MAPSCRS) 
			{
				Z_scripterrlog("Invalid Screen ID (%d) passed to GetComboInherentFlag", sc);
				break;
			}
			if(unsigned(m) >= map_count) 
			{
				Z_scripterrlog("Invalid Map ID (%d) passed to GetComboInherentFlag", m);
				break;
			}
			
			warn_wrong_map_screen("Game->SetComboInherentFlag", m + 1, sc, screen);
			int cid = TheMaps[screen].data[pos];
			screen_combo_modify_pre(cid);
			combobuf[cid].flag=value/10000;
			screen_combo_modify_post(cid);
		}
		break;
		
		case COMBOSDM:
		{
			//This is how it was in 2.50.1-2
			int32_t pos = (GET_D(rINDEX))/10000;
			int32_t screen = (GET_D(rINDEX2)/10000)*MAPSCRS+(GET_D(rEXP1)/10000);
			//This (below) us the precise code from 2.50.1 (?)
			//int32_t screen = zc_max((GET_D(rINDEX2)/10000)*MAPSCRS+(GET_D(rEXP1)/10000),0); //Not below 0. 

			//if(pos < 0 || pos >= 176 || scr < 0) break;
			if(pos < 0 || pos >= 176) 
			{
				Z_scripterrlog("Invalid combo position (%d) passed to GetSolid", pos);
				break;
			}
			if(screen < 0 || screen >= TheMaps.size()) 
			{
				Z_scripterrlog("Invalid MapScreen ID (%d) passed to GetSolid", screen);
				break;
			}
			// This counts maps from 0.
			warn_wrong_map_screen("Game->SetComboSolid", GET_D(rINDEX2) / 10000 + 1, GET_D(rEXP1) / 10000, screen);
			auto cid = TheMaps[screen].data[pos];
			auto& cmb = combobuf[cid];
			screen_combo_modify_pre(cid);
			cmb.walk &= ~0x0F;
			cmb.walk |= (value/10000)&15;
			screen_combo_modify_post(cid);
		}
		break;

		case SCREENSTATEDD:
		{
			if (auto mi = get_screen_state_index(GET_D(rINDEX) / 10000))
			{
				if (value)
					setmapflag(*mi, 1<<(GET_D(rINDEX2)/10000));
				else
					unsetmapflag(*mi, 1 << (GET_D(rINDEX2) / 10000), true);
			}
		}
		break;

		case GAMENUMASUB:
			resize_subscreen_list(subscreens_active, sstACTIVE, value);
			break;
		case GAMENUMMSUB:
			resize_subscreen_list(subscreens_map, sstMAP, value);
			break;
		case GAMENUMOSUB:
			resize_subscreen_list(subscreens_overlay, sstOVERLAY, value);
			break;
		case GAMENUMPSUB:
			resize_subscreen_list(subscreens_passive, sstPASSIVE, value);
			break;
		case SCRIPTRAM:
		case GLOBALRAM:
			ArrayH::setElement(GET_D(rINDEX), GET_D(rINDEX2) / 10000, value);
			break;
		case SCRIPTRAMD:
		case GLOBALRAMD:
			ArrayH::setElement(GET_D(rINDEX), 0, value);
			break;
		case SDDD:
		{
			int32_t di = (GET_D(rINDEX))/10000 + ((get_currdmap())<<7);
			warn_wrong_dmap_screen("Game->SetScreenD", get_currdmap(), GET_D(rINDEX) / 10000);
			FFScript::set_screen_d(di, GET_D(rINDEX2)/10000, value);
			break;
		}
		case SDDDD:
		{
			int32_t di = GET_D(rINDEX2)/10000 + ((GET_D(rINDEX)/10000)<<7);
			warn_wrong_dmap_screen("Game->SetDMapScreenD", GET_D(rINDEX) / 10000, GET_D(rINDEX2) / 10000);
			FFScript::set_screen_d(di, GET_D(rEXP1)/10000, value);
			break;
		}
		case SPRITEMAXLWPN:
		{
			//No bounds check, as this is a universal function and works from NULL pointers!
			Lwpns.setMax(vbound((value/10000),1,MAX_LWPN_SPRITES));
			break;
		}

		default: ZASM_NOTREACHED();
	}
}

static void do_showsavescreen()
{
	bool didsaved = save_game(false, 0);
	set_register(sarg1, didsaved ? 10000 : 0);
}

static void do_loaditemdata(const bool v)
{
	int32_t ID = SH::get_arg(sarg1, v) / 10000;
	
	//I *think* this is the right check ~Joe
	if(BC::checkItemID(ID) != SH::_NoError)
	{
		ri->itemdataref() = -1; //new null value
		return;
	}
	ri->itemdataref() = ID;
}

static void do_loadtmpscrforcombopos(const bool v)
{
	int32_t layer = SH::get_arg(sarg1, v) / 10000;
	rpos_t rpos = (rpos_t)(SH::get_arg(sarg2, v) / 10000);

	if (BC::checkBoundsRpos(rpos, (rpos_t)0, region_max_rpos) != SH::_NoError)
	{
		ri->mapdataref() = 0;
		set_register(sarg1, ri->mapdataref());
		return;
	}
	if (BC::checkBounds(layer, 0, 6) != SH::_NoError)
	{
		ri->mapdataref() = 0;
		set_register(sarg1, ri->mapdataref());
		return;
	}

	set_register(sarg1, create_mapdata_temp_ref(mapdata_type::TemporaryCurrentScreen, get_screen_for_rpos(rpos), layer));
}

static void do_get_enh_music_filename(const bool v)
{
	int32_t ID = SH::get_arg(sarg1, v) / 10000;
	int32_t arrayptr = get_register(sarg2);
	
	if(BC::checkDMapID(ID) != SH::_NoError)
		return;
	string path;
	if (auto* amus = checkMusic(find_or_make_dmap_music(ID)))
		path = amus->enhanced.path;
		
	ArrayH::setArray(arrayptr, path);
}

static void do_get_enh_music_track(const bool v)
{
	int32_t ID = SH::get_arg(sarg1, v) / 10000;
	
	if(BC::checkDMapID(ID) != SH::_NoError)
		return;
	
	if (auto* amus = checkMusic(find_or_make_dmap_music(ID)))
		set_register(sarg1, (amus->enhanced.track+1)*10000);
	else
		set_register(sarg1, 0);
}

static void do_set_dmap_enh_music([[maybe_unused]] const bool v)
{
	int32_t ID   = SH::read_stack(ri->sp + 2) / 10000;
	int32_t arrayptr = SH::read_stack(ri->sp + 1);
	int32_t track = (SH::read_stack(ri->sp + 0) / 10000)-1;
	string filename_str;
	
	if(BC::checkDMapID(ID) != SH::_NoError)
		return;
		
	ArrayH::getString(arrayptr, filename_str, 256);
	if (auto* amus = checkMusic(find_or_make_dmap_music(ID)))
	{
		amus->enhanced.path = filename_str;
		amus->enhanced.track = track;
	}
}

static void do_combotile(const bool v)
{
	int32_t combo = SH::get_arg(sarg2, v) / 10000;
	
	if(BC::checkCombo(combo) != SH::_NoError)
		return;
		
	set_register(sarg1, combobuf[combo].tile * 10000);
}

std::optional<int32_t> game_run_command(word command)
{
	extern ScriptType curScriptType;
	extern word curScriptNum;
	extern int32_t curScriptIndex;

	switch (command)
	{
		case LOADSTACK:
			FFCore.do_loadstack(); break;
		case LOADDROPSETR:
			FFCore.do_loaddropset(false); break;
		case LOADBOTTLETYPE:
			FFCore.do_loadbottle(false); break;
		case LOADBSHOPDATA:
			FFCore.do_loadbottleshop(false); break;
		case LOADDMAPDATAR:
			FFScript::do_loaddmapdata(false); break;
		case LOADDMAPDATAV:
			FFScript::do_loaddmapdata(true); break;
		case LOADSUBDATARV:
			FFScript::do_load_subscreendata(false, true); break;

		case SWAPSUBSCREENV:
		{
			auto ty = sarg1/10000;
			std::vector<ZCSubscreen>* vec = nullptr;
			switch(ty)
			{
				case sstACTIVE:
					vec = &subscreens_active;
					break;
				case sstPASSIVE:
					vec = &subscreens_passive;
					break;
				case sstOVERLAY:
					vec = &subscreens_overlay;
					break;
				case sstMAP:
					vec = &subscreens_map;
					break;
				default:
					scripting_log_error_with_context("Invalid Subscreen Type '{}'", ty);
					break;
			}
			if(vec)
			{
				auto& v = *vec;
				int p1 = SH::read_stack(ri->sp+1) / 10000;
				int p2 = SH::read_stack(ri->sp+0) / 10000;
				if(unsigned(p1) >= v.size())
					scripting_log_error_with_context("Invalid susbcr index '{}'", p1);
				else if(unsigned(p2) >= v.size())
					scripting_log_error_with_context("Invalid susbcr index '{}'", p2);
				else zc_swap(v[p1],v[p2]);
			}
			break;
		}

		case GETSCREENFLAGS:
			do_getscreenflags();
			break;

		case GETSAVENAME:
			do_getsavename();
			break;
		case SETSAVENAME:
			do_setsavename();
			break;
		case GETMESSAGE:
			do_getmessage(false);
			break;
		case SETMESSAGE:
			do_setmessage(false);
			break;
			
		case GETDMAPNAME:
			do_getdmapname(false);
			break;
			
		case GETDMAPTITLE:
			do_getdmaptitle(false);
			break;
			
		case GETDMAPINTRO:
			do_getdmapintro(false);
			break;
			
		case SETDMAPNAME:
			do_setdmapname(false);
			break;

		case SETDMAPTITLE:
			do_setdmaptitle(false);
			break;
		
		case SETDMAPINTRO:
			do_setdmapintro(false);
			break;

		case SAVEGAMESTRUCTS:
			using_SRAM = 1;
			do_savegamestructs(false,false);
			using_SRAM = 0;
			break;

		case READGAMESTRUCTS:
			using_SRAM = 1;
			do_loadgamestructs(false,false);
			using_SRAM = 0;
			break;

		case GETFFCSCRIPT:
			do_getffcscript();
			break;

		case GETITEMSCRIPT:
			do_getitemscript();
			break;

		case GETNPCSCRIPT:	FFCore.do_getnpcscript(); break;

		case GETCOMBOSCRIPT:	FFCore.do_getcomboscript(); break;

		case GETLWEAPONSCRIPT:	FFCore.do_getlweaponscript(); break;

		case GETEWEAPONSCRIPT:	FFCore.do_geteweaponscript(); break;

		case GETHEROSCRIPT:	FFCore.do_getheroscript(); break;

		case GETGENERICSCRIPT:	FFCore.do_getgenericscript(); break;

		case GETGLOBALSCRIPT:	FFCore.do_getglobalscript(); break;

		case GETDMAPSCRIPT:	FFCore.do_getdmapscript(); break;

		case GETSCREENSCRIPT:	FFCore.do_getscreenscript(); break;

		case GETSPRITESCRIPT:	FFCore.do_getitemspritescript(); break;

		case GETUNTYPEDSCRIPT:	FFCore.do_getuntypedscript(); break;

		case GETSUBSCREENSCRIPT:FFCore.do_getsubscreenscript(); break;

		case GETNPCBYNAME:	FFCore.do_getnpcbyname(); break;

		case GETITEMBYNAME:	FFCore.do_getitembyname(); break;

		case GETCOMBOBYNAME:	FFCore.do_getcombobyname(); break;

		case GETDMAPBYNAME:	FFCore.do_getdmapbyname(); break;

		case GETMUSICFILE:
			do_get_enh_music_filename(false);
			break;

		case GETMUSICTRACK:
			do_get_enh_music_track(false);
			break;

		case SETDMAPENHMUSIC:
			do_set_dmap_enh_music(false);
			break;
		
		case LOADITEMDATAR:
			do_loaditemdata(false);
			break;

		//New Datatypes
		case LOADSHOPR:
			FFScript::do_loadshopdata(false);
			break;

		case LOADSHOPV:
			FFScript::do_loadshopdata(true);
			break;

		case LOADINFOSHOPR:
			FFScript::do_loadinfoshopdata(false);
			break;

		case LOADINFOSHOPV:
			FFScript::do_loadinfoshopdata(true);
			break;

		case LOADNPCDATAR:
			FFScript::do_loadnpcdata(false);
			break;

		case LOADNPCDATAV:
			FFScript::do_loadnpcdata(true);
			break;

		case LOADCOMBODATAR:
			FFScript::do_loadcombodata(false);
			break;

		case LOADCOMBODATAV:
			FFScript::do_loadcombodata(true);
			break;

		case LOADTMPSCR:
			FFScript::do_loadmapdata_tempscr(false);
			break;

		case LOADTMPSCR2:
			FFScript::do_loadmapdata_tempscr2(false);
			break;

		case REGION_LOAD_TMPSCR_FOR_LAYER_COMBO_POS:
			do_loadtmpscrforcombopos(false);
			break;

		case LOADSCROLLSCR:
			FFScript::do_loadmapdata_scrollscr(false);
			break;

		case LOADSCROLLSCR2:
			FFScript::do_loadmapdata_scrollscr2(false);
			break;

		case LOADSPRITEDATAR:
			FFScript::do_loadspritedata(false);
			break;

		case LOADSPRITEDATAV:
			FFScript::do_loadspritedata(true);
			break;

		case LOADBITMAPDATAR:
			FFScript::do_loadbitmapid(false);
			break;

		case LOADBITMAPDATAV:
			FFScript::do_loadbitmapid(true);
			break;

		case GAME_CREATE_MESSAGE:
			FFScript::do_createmessagedata();
			break;

		case LOADMESSAGEDATAR: //COMMAND
			FFScript::do_loadmessagedata(false);
			break;

		case LOADMESSAGEDATAV: //COMMAND
			FFScript::do_loadmessagedata(false);
			break;

		case LOADITEMDATAV:
			do_loaditemdata(true);
			break;

		case COMBOTILE:
			do_combotile(false);
			break;

		case GAMESETCUSTOMCURSOR:
		{
			int32_t bmpptr = SH::read_stack(ri->sp + 4);
			int fx = SH::read_stack(ri->sp + 3) / 10000;
			int fy = SH::read_stack(ri->sp + 2) / 10000;
			bool recolor = SH::read_stack(ri->sp + 1)!=0;
			bool scale = SH::read_stack(ri->sp + 0)!=0;
			if(user_bitmap* b = checkBitmap(bmpptr,true))
			{
				custom_mouse(b->u_bmp,fx,fy,recolor,scale);
			}
			break;
		}

		case CURRENTITEMID:
		{
			int ity = SH::read_stack(ri->sp + 1) / 10000;
			int flags = SH::read_stack(ri->sp + 0) / 10000;
			bool checkcost = flags&0x01;
			bool checkjinx = flags&0x02;
			bool check_bunny = flags&0x04;
			SET_D(rEXP1, current_item_id(ity,checkcost,checkjinx,check_bunny) * 10000);
			break;
		}

		case SAVE:
			if ( using_SRAM )
			{
				Z_scripterrlog("Cannot Save Game while reading or writing to SRAM. Aborting Save.\n");
				break;
			}
			if(scriptCanSave)
			{
				save_game();
				scriptCanSave=false;
			}
			break;

		case SAVESCREEN:
			do_showsavescreen();
			break;

		case SHOWF6SCREEN:
			onTryQuit();
			break;

		case SAVEQUITSCREEN:
			save_game(false, 1);
			break;

		case LOADSAVPORTAL:
		{
			auto val = get_register(sarg1)/10000;
			if(val == -1)
				val = game->saved_mirror_portal.getUID();
			savedportal* prt = checkSavedPortal(val);
			ri->savportalref() = SET_D(rEXP1, prt ? val : 0);
			break;
		}

		case CREATESAVPORTAL:
		{
			if(game->user_portals.size() >= MAX_SAVED_PORTALS)
			{
				ri->savportalref() = SET_D(rEXP1, 0);
				Z_scripterrlog("Cannot create any more Saved Portals! Remove some first!\n");
				break;
			}
			savedportal& ref = game->user_portals.emplace_back();
			ri->savportalref() = SET_D(rEXP1, ref.getUID());
			break;
		}

		//Game over Screen
		case SETCONTINUESCREEN: FFScript::FFChangeSubscreenText(); break;

		case SETCONTINUESTRING: FFScript::FFSetSaveScreenSetting(); break;

		//}
		case LOADSAVEMENU:
		{
			auto val = get_register(sarg1)/10000;
			if (unsigned(val-1) >= NUM_SAVE_MENUS)
			{
				Z_scripterrlog("Tried to load invalid save_menu index '%d'\n", val);
			}
			ri->savemenuref() = SET_D(rEXP1, val);
			break;
		}

		case LOADGENERICDATA:
			FFCore.do_loadgenericdata(false); break;

		default: return std::nullopt;
	}

	return RUNSCRIPT_OK;
}

// Game arrays.

static ArrayRegistrar GAMEBOTTLEST_registrar(GAMEBOTTLEST, []{
	static ScriptingArray_ObjectMemberCArray<gamedata, &gamedata::bottleSlots> impl;
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar GAMECOUNTERD_registrar(GAMECOUNTERD, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int) { return MAX_COUNTERS; },
		[](int, int index) -> int {
			return game->get_counter(index);
		},
		[](int, int index, int value) {
			game->set_counter(value, index);
			return true;
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar GAMEDCOUNTERD_registrar(GAMEDCOUNTERD, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int) { return MAX_COUNTERS; },
		[](int, int index) -> int {
			return game->get_dcounter(index);
		},
		[](int, int index, int value) {
			game->set_dcounter(value, index);
			return true;
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar GAMEEVENTDATA_registrar(GAMEEVENTDATA, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int) { return FFCore.eventData.size(); },
		[](int, int index) -> int {
			return FFCore.eventData[index];
		},
		[](int, int index, int value) {
			FFCore.eventData[index] = value;
			return true;
		}
	);
	impl.setMul10000(false);
	return &impl;
}());

static ArrayRegistrar GAMEGENERICD_registrar(GAMEGENERICD, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int) { return genMAX; },
		[](int, int index) {
			switch (index)
			{
				case genCONTHP:
				{
					if(!get_qr(qr_SCRIPT_CONTHP_IS_HEARTS) || game->get_cont_percent())
						return game->get_generic(index);
					else
						return (game->get_generic(index)/game->get_hp_per_heart());
				}
				default:
					return game->get_generic(index);
			}
		},
		[](int, int index, int value) {
			switch (index)
			{
				case genCONTHP:
				{
					if (!get_qr(qr_SCRIPT_CONTHP_IS_HEARTS) || game->get_cont_percent())
						game->set_generic(value, index);
					else
						game->set_generic(value*game->get_hp_per_heart(), index);
					break;
				}
				default:
					game->set_generic(value, index);
					break;
			}

			return true;
		}
	);
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar GAMEGSWITCH_registrar(GAMEGSWITCH, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int) { return NUM_GSWITCHES; },
		[](int, int index) -> int {
			return game->gswitch_timers.get(index);
		},
		[](int, int index, int value) {
			bool old = game->gswitch_timers.get(index);
			game->gswitch_timers[index] = value;
			if (old != bool(value) && !get_qr(qr_OLD_SCRIPT_LEVEL_GLOBAL_STATES))
				toggle_gswitches(index, false);
			return true;
		}
	);
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar GAMEGUYCOUNT_registrar(GAMEGUYCOUNT, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int) { return MAPSCRSNORMAL; },
		[](int, int index) -> int { // index is screen number for current map
			auto mi = mapind(cur_map, index);
			return game->guys.get(mi);
		},
		[](int, int index, int value) {
			auto mi = mapind(cur_map, index);
			game->guys[mi] = value;
			return true;
		}
	);
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar GAMELITEMSD_registrar(GAMELITEMSD, []{
	static ScriptingArray_ObjectMemberContainer<gamedata, &gamedata::lvlitems> impl;
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar GAMELKEYSD_registrar(GAMELKEYSD, []{
	static ScriptingArray_ObjectMemberContainer<gamedata, &gamedata::lvlkeys> impl;
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar GAMELSWITCH_registrar(GAMELSWITCH, []{
	static ScriptingArray_GlobalComputed<dword> impl(
		[](int) { return game->lvlswitches.size(); },
		[](int, int index) -> dword {
			return game->lvlswitches.get(index);
		},
		[](int, int index, dword value) {
			auto old = game->lvlswitches.get(index);
			game->lvlswitches[index] = value;
			if (index == dlevel && !get_qr(qr_OLD_SCRIPT_LEVEL_GLOBAL_STATES))
				toggle_switches(old ^ value, false);
			return true;
		}
	);
	impl.setMul10000(false);
	return &impl;
}());

static ArrayRegistrar GAMEOVERRIDEITEMS_registrar(GAMEOVERRIDEITEMS, []{
	static ScriptingArray_ObjectMemberContainer<gamedata, &gamedata::OverrideItems> impl;
	impl.compatSetDefaultValue(-20000);
	impl.setMul10000(true);
	impl.setValueTransform([](int value){ return value < -1 || value >= MAXITEMS ? -2 : value; });
	return &impl;
}());

static ArrayRegistrar GAMEMCOUNTERD_registrar(GAMEMCOUNTERD, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int) { return MAX_COUNTERS; },
		[](int, int index) -> int {
			return game->get_maxcounter(index);
		},
		[](int, int index, int value) {
			game->set_maxcounter(value, index);
			return true;
		}
	);
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar GAMEMISC_registrar(GAMEMISC, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int) { return comptime_array_size(QMisc.questmisc); },
		[](int, int index) -> int {
			return QMisc.questmisc[index] * (get_qr(qr_OLDQUESTMISC) ? 10000 : 1);
		},
		[](int, int index, int value) {
			QMisc.questmisc[index] = value / (get_qr(qr_OLDQUESTMISC) ? 10000 : 1);
			return true;
		}
	);
	impl.setMul10000(false);
	return &impl;
}());

static ArrayRegistrar GAMEMISCSFX_registrar(GAMEMISCSFX, []{
	static ScriptingArray_GlobalCArray impl(QMisc.miscsfx, comptime_array_size(QMisc.miscsfx));
	impl.compatSetDefaultValue(-10000);
	impl.setValueTransform(transforms::vboundWord);
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar GAMEMISCSPR_registrar(GAMEMISCSPR, []{
	static ScriptingArray_GlobalCArray impl(QMisc.sprites, comptime_array_size(QMisc.sprites));
	impl.compatSetDefaultValue(-10000);
	impl.setValueTransform(transforms::vbound<0, MAXSPRITES-1>);
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar GAMESCROLLING_registrar(GAMESCROLLING, []{
	static ScriptingArray_GlobalCArray impl(FFCore.ScrollingData, comptime_array_size(FFCore.ScrollingData));
	impl.setMul10000(true);
	impl.setReadOnly();
	return &impl;
}());

static ArrayRegistrar GAMESUSPEND_registrar(GAMESUSPEND, []{
	static ScriptingArray_GlobalCArray impl(FFCore.system_suspend, comptime_array_size(FFCore.system_suspend));
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar GAMETRIGGROUPS_registrar(GAMETRIGGROUPS, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int) { return 256; },
		[](int, int index) {
			return cpos_trig_group_count(index);
		},
		[](int, int, int) { return false; }
	);
	impl.setMul10000(true);
	impl.setReadOnly();
	return &impl;
}());

static ArrayRegistrar DMAPMAP_registrar(DMAPMAP, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int){ return MAXDMAPS; },
		[](int, int index) -> int {
			return DMaps[index].map + 1;
		},
		[](int, int, int){
			return false;
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setReadOnly();
	return &impl;
}());

static ArrayRegistrar DMAPOFFSET_registrar(DMAPOFFSET, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int){ return MAXDMAPS; },
		[](int, int index) -> int {
			return DMaps[index].xoff;
		},
		[](int, int, int){
			return false;
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setReadOnly();
	return &impl;
}());

static ArrayRegistrar DMAPFLAGSD_registrar(DMAPFLAGSD, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int){ return MAXDMAPS; },
		[](int, int index) -> int {
			return DMaps[index].flags;
		},
		[](int, int index, int value){
			DMaps[index].flags = value;
			return true;
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar DMAPLEVELD_registrar(DMAPLEVELD, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int){ return MAXDMAPS; },
		[](int, int index) -> int {
			return DMaps[index].level;
		},
		[](int, int index, int value){
			DMaps[index].level = value;
			return true;
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setValueTransform(transforms::validate<MAXLEVELS>);
	return &impl;
}());

static ArrayRegistrar DMAPCOMPASSD_registrar(DMAPCOMPASSD, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int){ return MAXDMAPS; },
		[](int, int index) -> int {
			return DMaps[index].compass;
		},
		[](int, int index, int value){
			DMaps[index].compass = value;
			return true;
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar DMAPCONTINUED_registrar(DMAPCONTINUED, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int){ return MAXDMAPS; },
		[](int, int index) -> int {
			return DMaps[index].cont;
		},
		[](int, int index, int value){
			DMaps[index].cont = value;
			return true;
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar DMAPLEVELPAL_registrar(DMAPLEVELPAL, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int){ return MAXDMAPS; },
		[](int, int index) -> int {
			return DMaps[index].color;
		},
		[](int, int index, int value){
			DMaps[index].color = value;
			if (index == cur_dmap)
			{
				loadlvlpal(value);
				currcset = value;
			}
			return true;
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setValueTransform(transforms::vbound<0, 0x1FF>);
	return &impl;
}());

static ArrayRegistrar DISABLEDITEM_registrar(DISABLEDITEM, []{
	static ScriptingArray_GlobalComputed<bool> impl(
		[](int){ return MAXITEMS; },
		[](int, int index) -> bool {
			return game->items_off.get(index);
		},
		[](int, int index, bool value){
			game->items_off.set(index, value);
			removeFromItemCache(itemsbuf.get(index).type);
			return true;
		}
	);
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar DMAPMIDID_registrar(DMAPMIDID, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int){ return MAXDMAPS; },
		[](int, int index) -> int {
			int midi = 0;
			if (auto* amus = checkMusic(DMaps[index].music, true))
				midi = amus->midi;

			// Convert from the old dmap midi id (see convert_to_old_midi_id) to what this
			// array has always used.
			switch (int old_midi = convert_to_old_midi_id(midi))
			{
				case -1: return -6; // Dungeon
				case 0: return -3; // Level 9
				case -3: return 0; // None
				default: return old_midi; // Overworld (-2) and MIDI numbers are the same
			}
		},
		[](int, int index, int value){
			int old_midi;
			switch (value)
			{
				case -6: old_midi = -1; break; // Dungeon
				case -3: old_midi = 0; break; // Level 9
				case 0: old_midi = -3; break; // None
				default: old_midi = value; break; // Overworld (-2) and MIDI numbers are the same
			}

			if (auto* amus = checkMusic(find_or_make_dmap_music(index)))
				amus->midi = convert_from_old_midi_id(old_midi);
			return true;
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar SETGAMEOVERELEMENT_registrar(SETGAMEOVERELEMENT, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int){ return SAVESC_LAST; },
		[](int, int) -> int {
			if (!script_is_within_debugger_vm)
				scripting_log_error_with_context("This array is write-only");
			return 0;
		},
		[](int, int index, int value){
			SetSaveScreenSetting(index, value);
			return true;
		}
	);
	impl.setMul10000(true);
	impl.compatBoundIndex();
	return &impl;
}());

static ArrayRegistrar SETGAMEOVERSTRING_registrar(SETGAMEOVERSTRING, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int){ return SAVESC_LAST; },
		[](int, int) -> int {
			if (!script_is_within_debugger_vm)
				scripting_log_error_with_context("This array is write-only");
			return 0;
		},
		[](int, int index, int value){
			string filename_str;
			ArrayH::getString(value, filename_str, 73);
			ChangeSubscreenText(index, filename_str.c_str());
			return true;
		}
	);
	impl.setMul10000(true);
	impl.compatBoundIndex();
	return &impl;
}());

static ArrayRegistrar FFRULE_registrar(FFRULE, []{
	static ScriptingArray_GlobalComputed<bool> impl(
		[](int) { return qr_MAX; },
		[](int, int index) {
			return get_qr(index);
		},
		[](int, int index, bool value) {
			set_qr(index, value);
			apply_qr_rule(index);
			return true;
		}
	);
	impl.setMul10000(true);
	impl.compatBoundIndex();
	return &impl;
}());

static ArrayRegistrar GAMEGRAVITY_registrar(GAMEGRAVITY, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int) { return 4; },
		[](int, int index) {
			switch (index)
			{
				case 0: //Gravity Strength
					return zinit.gravity;
				case 1: //Terminal Velocity
					return zinit.terminalv * 100;
				case 2: //Sprite Layer Threshold
					return zinit.jump_hero_layer_threshold * 10000;
				case 3: //Air Drag
					return zinit.air_drag.getZLong();
				default: ZASM_NOTREACHED();
			}
		},
		[](int, int index, int value) {
			switch (index)
			{
				case 0: //Gravity Strength
					zinit.gravity = value;
					break;
				case 1: //Terminal Velocity
					zinit.terminalv = value / 100;
					break;
				case 2: //Sprite Layer Threshold
					zinit.jump_hero_layer_threshold = value / 10000;
					break;
				case 3: //Air Drag
					zinit.air_drag = zslongToFix(value);
					break;
				default: ZASM_NOTREACHED();
			}

			return true;
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(false);
	return &impl;
}());

static ArrayRegistrar GAMELAYERZTHRESHOLDS_registrar(GAMELAYERZTHRESHOLDS, []{
	static ScriptingArray_GlobalCArray impl(zinit.sprite_z_thresholds, comptime_array_size(zinit.sprite_z_thresholds));
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar GAME_SAVED_PORTALS_registrar(GAME_SAVED_PORTALS, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int){ return game->user_portals.size(); },
		[](int, int index) -> int {
			return game->user_portals[index].getUID();
		},
		[](int, int, int){
			return false;
		}
	);
	impl.setMul10000(false);
	impl.setReadOnly();
	return &impl;
}());
