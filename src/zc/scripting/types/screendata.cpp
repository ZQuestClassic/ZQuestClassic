#include "zc/scripting/types/screendata.h"

#include "base/check.h"
#include "components/zasm/defines.h"
#include "drawing.h"
#include "particles.h"
#include "zc/combo_trigger_log.h"
#include "zc/combos.h"
#include "zc/ffscript.h"
#include "zc/guys.h"
#include "zc/maps.h"
#include "zc/rendertarget.h"
#include "zc/scripting/arrays.h"
#include "zc/scripting/common.h"
#include "zc/scripting/types/musicdata.h"
#include "zc/scripting/zasm_check.h"
#include "zc/zc_sys.h"
#include "zc/zscriptversion.h"
#include "zc/scripting/script_object.h"

#include <optional>

extern refInfo *ri;
extern int32_t sarg1;
extern int32_t sarg2;
extern int32_t sarg3;
extern char *guy_string[];

int32_t screendata_get_register(int32_t reg)
{
	switch (reg)
	{
		case SCREENDATANUMFF:
		{
			int id = GET_D(rINDEX) / 10000;
			if (auto ffc = ResolveFFCWithID(id))
				return ffc->data != 0 ? 10000 : 0;
			return 0;
		}
		case SHOWNMSG:
			return ((msgstr::active || msgstr::on_screen) ? msgstr::active_str : 0) * 10000L;
		case WAVY:
			return wavy*10000;
	}

	int32_t ret = 0;
	mapscr* scr = get_script_screen();

	#define	GET_SCREENDATA_VAR_INT32(member) \
	{ \
		ret = (scr->member *10000); \
	} \

	#define	GET_SCREENDATA_VAR_INT16(member) \
	{ \
		ret = (scr->member *10000); \
	} \

	#define	GET_SCREENDATA_VAR_BYTE(member) \
	{ \
		ret = (scr->member *10000); \
	} \

	#define GET_SCREENDATA_BYTE_INDEX(member, indexbound) \
	{ \
		int32_t indx = GET_D(rINDEX) / 10000; \
		if (BC::checkIndex(indx, 0, indexbound) != SH::_NoError) \
			ret = -10000; \
		else \
			ret = (scr->member[indx] *10000); \
	} \

	//byte
	#define GET_SCREENDATA_LAYER_INDEX(member, indexbound) \
	{ \
		int32_t indx = GET_D(rINDEX) / 10000; \
		if (BC::checkIndex(indx, 1, indexbound) != SH::_NoError) \
		{ \
			ret = -10000; \
		} \
		else \
		{ \
			ret = (scr->member[indx-1] *10000); \
		} \
	} \

	#define GET_SCREENDATA_BOOL_INDEX(member, indexbound) \
	{ \
		int32_t indx = GET_D(rINDEX) / 10000; \
		if (BC::checkIndex(indx, 0, indexbound) != SH::_NoError) \
		{ \
			ret = -10000; \
		} \
		else \
		{ \
			ret = (scr->member[indx]?10000:0); \
		} \
	} \


	#define GET_SCREENDATA_FLAG(member, str, indexbound) \
	{ \
		int32_t flag =  (value/10000);  \
		ret = (scr->member&flag) ? 10000 : 0); \
	} \

	switch (reg)
	{
		case CREATELWPNDX:
		{
			//Z_message("Trying to get Hero->SetExtend().\n");
			int32_t ID = (GET_D(rINDEX) / 10000);
			int32_t itemid = (GET_D(rINDEX2)/10000);
			itemid = vbound(itemid,0,(MAXITEMS-1));

			// TODO: use has_space()
			if ( Lwpns.Count() < 256 )
			{

				(void)Lwpns.add
				(
					new weapon
					(
						(zfix)0, /*X*/
						(zfix)0, /*Y*/
						(zfix)0, /*Z*/
						ID,	 /*id*/
						0,	 /*type*/
						0,	 /*power*/
						0,	 /*dir*/
						-1,	 /*Parentid*/
						Hero.getUID(), /*prntid*/
						false,	 /*isdummy*/
						1,	 /*script_gen*/
						1,  /*islwpn*/
						(ID==wWind?1:0)  /*special*/
					)
				);
				ri->lwpnref() = Lwpns.spr(Lwpns.Count() - 1)->getUID();

				weapon *w = (weapon*)Lwpns.spr(Lwpns.Count()-1); //last created
				//w->LOADGFX(FFCore.getDefWeaponSprite(ID)); //What the fuck Zoria, this broke old quests...
				w->ScriptGenerated = 1;
				w->isLWeapon = 1;
				if(ID == wWind) w->specialinfo = 1;
				//weapon *w = (weapon*)Lwpns.spr(Lwpns.Count()-1); //last created
				//w->LOADGFX(FFCore.getDefWeaponSprite(ID)); //not needed here because this has access to wpn->prent
			}
			else
			{
				Z_scripterrlog("Tried to create too many LWeapons on the screen. The current LWeapon count is: %d\n", Lwpns.Count());
				ri->lwpnref() = 0;
			}

			ret = ri->lwpnref(); 
		}
		break;
		case EWPNCOUNT:
			ret=Ewpns.Count()*10000;
			break;
		case GETRENDERTARGET:
			ret=(zscriptDrawingRenderTarget->GetCurrentRenderTarget())*10000;
			break;
		case LIT:
			ret= get_lights() ? 10000 : 0;
			break;
		case LWPNCOUNT:
			ret=Lwpns.Count()*10000;
			break;
		case NPCCOUNT:
			ret = guys.Count()*10000;
			break;
		case PORTALCOUNT:
		{
			ret = portals.Count()*10000;
			break;
		}
		case PUSHBLOCKCOMBO:
			ret = mblock2.bcombo*10000;
			break;
		case PUSHBLOCKCSET:
			ret = mblock2.cs*10000;
			break;
		case PUSHBLOCKLAYER:
			ret = mblock2.active() ? int32_t(mblock2.blockLayer)*10000 : -10000;
			break;
		case PUSHBLOCKX:
			ret = mblock2.active() ? int32_t(mblock2.x)*10000 : -10000;
			break;
		case PUSHBLOCKY:
			ret = mblock2.active() ? int32_t(mblock2.y)*10000 : -10000;
			break;
		case QUAKE:
			ret = quakeclk*10000;
			break;
		case REGION_NUM_COMBOS:
		{
			ret = region_num_rpos * 10000;
		}
		break;
		case ROOMDATA:
			ret = scr->catchall*10000;
			break;
		case ROOMTYPE:
			ret = scr->room*10000;
			break;
		case SCREENDATABOSSSFX: 		GET_SCREENDATA_VAR_INT16(bosssfx); break;	//B
		case SCREENDATACATCHALL:	 	GET_SCREENDATA_VAR_INT32(catchall); break; //W
		case SCREENDATACOLOUR: 		GET_SCREENDATA_VAR_INT32(color); break;	//w
		case SCREENDATACSENSITIVE: 	GET_SCREENDATA_VAR_BYTE(csensitive); break;	//B
		case SCREENDATADOOR: 		GET_SCREENDATA_BYTE_INDEX(door, 3); break;	//b, 4 of these
		case SCREENDATADOORCOMBOSET: 	GET_SCREENDATA_VAR_INT32(door_combo_set); break;	//w
		case SCREENDATAENEMYFLAGS: 	GET_SCREENDATA_VAR_BYTE(flags11);	break;	//b
		case SCREENDATAENTRYX: 		GET_SCREENDATA_VAR_BYTE(entry_x); break;	//B
		case SCREENDATAENTRYY: 		GET_SCREENDATA_VAR_BYTE(entry_y); break;	//B
		case SCREENDATAEXDOOR:
		{
			ret = 0;
			int mi = mapind(cur_map, GET_REF(screenref));
			if(unsigned(mi) >= MAXSCRSNORMAL) break;
			int dir = SH::read_stack(ri->sp+1) / 10000;
			int ind = SH::read_stack(ri->sp+0) / 10000;
			if(unsigned(dir) > 3)
				Z_scripterrlog("Invalid dir '%d' passed to 'Screen->GetExDoor()'; must be 0-3\n", dir);
			else if(unsigned(ind) > 7)
				Z_scripterrlog("Invalid index '%d' passed to 'Screen->GetExDoor()'; must be 0-7\n", ind);
			else
			{
				int bit = 1<<ind;
				ret = (game->xdoors.get(mi)[dir]&bit) ? 10000 : 0;
			}
			break;
		}
		case SCREENDATAEXITDIR: 		GET_SCREENDATA_VAR_BYTE(exitdir); break;	//b
		case SCREENDATAFFINITIALISED: 	{
			int32_t indx = GET_D(rINDEX) / 10000;
			if (indx < 0 || indx > MAX_FFCID)
			{
				scripting_log_error_with_context("Invalid index: %d", (indx));
				ret = -10000;
			}
			else
			{
				ret = get_script_engine_data(ScriptType::FFC, indx).initialized ? 10000 : 0;
			}
		}
		break;
		case SCREENDATAGUY: 		GET_SCREENDATA_VAR_BYTE(guy); break;		//b
		case SCREENDATAGUYCOUNT:
		{
			int mi = mapind(cur_map, GET_REF(screenref));
			if(unsigned(mi) >= MAXSCRSNORMAL)
				ret = -10000;
			else ret = game->guys.get(mi) * 10000;
			break;
		}
		case SCREENDATAHASITEM: 		GET_SCREENDATA_VAR_BYTE(hasitem); break;	//b
		case SCREENDATAHOLDUPSFX:	 	GET_SCREENDATA_VAR_INT16(holdupsfx); break; //B
		case SCREENDATAITEM:
		{
			if(scr->hasitem)
				ret = (scr->item *10000);
			else ret = -10000;
			break;
		}
		case SCREENDATAITEMX:		GET_SCREENDATA_VAR_BYTE(itemx); break; //itemx
		case SCREENDATAITEMY:		GET_SCREENDATA_VAR_BYTE(itemy); break;	//itemy
		case SCREENDATALENSLAYER:	 	GET_SCREENDATA_VAR_BYTE(lens_layer); break;	//B, OLD QUESTS ONLY?
		case SCREENDATANEXTMAP: 		GET_SCREENDATA_VAR_BYTE(nextmap); break;	//B
		case SCREENDATANEXTSCREEN: 	GET_SCREENDATA_VAR_BYTE(nextscr); break;	//B
		case SCREENDATANOCARRY: 		GET_SCREENDATA_VAR_INT32(nocarry); break;	//W
		case SCREENDATANORESET: 		GET_SCREENDATA_VAR_INT32(noreset); break;	//W
		case SCREENDATAOCEANSFX:	 	GET_SCREENDATA_VAR_INT16(oceansfx); break;	//B
		case SCREENDATAPATTERN: 		GET_SCREENDATA_VAR_BYTE(pattern); break;	//b
		case SCREENDATAROOM: 		GET_SCREENDATA_VAR_BYTE(room);	break;		//b
		case SCREENDATASCREENMIDI:
		{
			ret = screen_music_to_old_midi_id(scr->music) * 10000;
			break;
		}
		case SCREENDATASECRETSFX:	 	GET_SCREENDATA_VAR_INT16(secretsfx); break;	//B
		case SCREENDATASIDEWARPINDEX: 	GET_SCREENDATA_VAR_BYTE(sidewarpindex); break;	//b
		case SCREENDATASTAIRX: 		GET_SCREENDATA_VAR_BYTE(stairx); break;	//b
		case SCREENDATASTAIRY: 		GET_SCREENDATA_VAR_BYTE(stairy); break;	//b
		case SCREENDATASTRING:		GET_SCREENDATA_VAR_INT32(str); break;		//w
		case SCREENDATATIMEDWARPTICS: 	GET_SCREENDATA_VAR_INT32(timedwarptics); break;	//W
		case SCREENDATAVALID:		GET_SCREENDATA_VAR_BYTE(valid); break;		//b
		case SCREENDATAWARPARRIVALX: 	GET_SCREENDATA_VAR_BYTE(warparrivalx); break;	//b
		case SCREENDATAWARPARRIVALY: 	GET_SCREENDATA_VAR_BYTE(warparrivaly); break;	//b
		case SCREENDATAWARPRETURNC: 	GET_SCREENDATA_VAR_INT32(warpreturnc); break;	//w
		case SCREENDATA_GRAVITY_STRENGTH:
		{
			ret = scr->screen_gravity.getZLong();
			break;
		}
		case SCREENDATA_MUSIC:
		{
			if (scr->music < -1 || scr->music > quest_music.size())
				ret = -1;
			else ret = scr->music;
			break;
		}
		case SCREENDATA_TERMINAL_VELOCITY:
		{
			ret = scr->screen_terminal_v.getZLong();
			break;
		}
		case SCREENSCRDATASIZE:
		{
			int index = map_screen_index(cur_map, GET_REF(screenref));
			if (index < 0) break;
			ret = 10000*game->scriptDataSize(index);
			break;
		}
		case SCREENSCRIPT:
			ret=scr->scrconfig.script*10000;
			break;
		case SCREENSECRETSTRIGGERED:
		{
			ret = get_screen_state(GET_REF(screenref)).triggered_secrets ? 10000L : 0L;
			break;
		}
		case SCREEN_DRAW_ORIGIN:
			ret = (int)ri->screen_draw_origin;
			break;
		case SCREEN_DRAW_ORIGIN_TARGET:
			ret = ri->screen_draw_origin_target;
			break;
		case SCREEN_INDEX:
			ret = ri->screenref()*10000;
			break;
		case UNDERCOMBO:
			ret = scr->undercombo*10000;
			break;
		case UNDERCSET:
			ret = scr->undercset*10000;
			break;
		

		default:
			ZASM_NOTREACHED();
	}

	return ret;
}

void screendata_set_register(int32_t reg, int32_t value)
{
	// Registers that don't use the screen ref, matching the getter above.
	switch (reg)
	{
		case SCREENDATANUMFF:
		case PUSHBLOCKX:
		case PUSHBLOCKY:
			return; //read-only
		case WAVY:
			wavy = value/10000;
			return;
	}

	mapscr* scr = get_script_screen();

	#define	SET_SCREENDATA_VAR_INT32(member, str) \
	{ \
		scr->member = vbound((value / 10000),-214747,214747); \
	} \

	#define	SET_SCREENDATA_VAR_INT16(member, str) \
	{ \
		scr->member = vbound((value / 10000),0,32767); \
	} \

	#define	SET_SCREENDATA_VAR_BYTE(member, str) \
	{ \
		scr->member = vbound((value / 10000),0,255); \
	} \

	#define SET_SCREENDATA_BYTE_INDEX(member, str, indexbound) \
	{ \
		int32_t indx = GET_D(rINDEX) / 10000; \
		if (BC::checkIndex(indx, 0, indexbound) == SH::_NoError) \
			scr->member[indx] = vbound((value / 10000),0,255); \
	}

	#define SET_SCREENDATA_FLAG(member, str) \
	{ \
		int32_t flag =  (value/10000);  \
		if ( flag != 0 ) \
		{ \
			scr->member|=flag; \
		} \
		else scr->.member|= ~flag; \
	} \

	switch (reg)
	{
		case LIT:
			set_lights(value);
			break;
		case PUSHBLOCKCOMBO:
			mblock2.bcombo=value/10000;
			break;
		case PUSHBLOCKCSET:
			mblock2.cs=value/10000;
			mblock2.oldcset=value/10000;
			break;
		case PUSHBLOCKLAYER:
			mblock2.blockLayer=vbound(value/10000, 0, 6);
			break;
		case QUAKE:
			quakeclk=value/10000;
			break;
		case ROOMDATA:
			scr->catchall=value/10000;
			break;
		case ROOMTYPE:
			scr->room=value/10000; break; //this probably doesn't work too well...
		case SCREENDATABOSSSFX: 		SET_SCREENDATA_VAR_INT16(bosssfx, "BossSFX"); break;	//B
		case SCREENDATACATCHALL:	 	SET_SCREENDATA_VAR_INT32(catchall,	"Catchall"); break; //W
		case SCREENDATACOLOUR: 		SET_SCREENDATA_VAR_INT32(color, "CSet"); break;	//w
		case SCREENDATACSENSITIVE: 	SET_SCREENDATA_VAR_BYTE(csensitive, "CSensitive"); break;	//B
		case SCREENDATADOOR: 		SET_SCREENDATA_BYTE_INDEX(door, "Door", 3); break;	//b, 4 of these
		case SCREENDATADOORCOMBOSET: 	SET_SCREENDATA_VAR_INT32(door_combo_set, "DoorComboSet"); break;	//w
		case SCREENDATAENEMYFLAGS: 	SET_SCREENDATA_VAR_BYTE(flags11, "EnemyFlags");	break;	//b
		case SCREENDATAENTRYX: 		
		{
			int32_t newx = vbound((value/10000),0,255);
			scr->entry_x = newx;
			if ( get_qr(qr_WRITE_ENTRYPOINTS_AFFECTS_HEROCLASS) )
			{
				Hero.respawn_x = (zfix)(newx);
			}
			break;
		}
		case SCREENDATAENTRYY: 		
		{

			int32_t newy = vbound((value/10000),0,175);
			scr->entry_y = newy;
			if ( get_qr(qr_WRITE_ENTRYPOINTS_AFFECTS_HEROCLASS) )
			{
				Hero.respawn_y = (zfix)(newy);
			}
			break;	//B
		}
		case SCREENDATAEXDOOR:
		{
			int mi = mapind(cur_map, GET_REF(screenref));
			if(unsigned(mi) >= MAXSCRSNORMAL) break;
			int dir = SH::read_stack(ri->sp+1) / 10000;
			int ind = SH::read_stack(ri->sp+0) / 10000;
			if(unsigned(dir) > 3)
				Z_scripterrlog("Invalid dir '%d' passed to 'Screen->SetExDoor()'; must be 0-3\n", dir);
			else if(unsigned(ind) > 7)
				Z_scripterrlog("Invalid index '%d' passed to 'Screen->SetExDoor()'; must be 0-7\n", ind);
			else
				set_xdoorstate_mi(mi, dir, ind);
			break;
		}
		case SCREENDATAEXITDIR: 		SET_SCREENDATA_VAR_BYTE(exitdir, "ExitDir"); break;	//b
		case SCREENDATAFFINITIALISED:
		{
			int32_t indx = GET_D(rINDEX) / 10000;
			if (indx < 0 || indx > MAX_FFCID)
			{
				Z_scripterrlog("Invalid Index passed to Screen->%s[]: %d\n", "FFCRunning", (indx));
				break;
			}
			get_script_engine_data(ScriptType::FFC, indx).initialized = (value/10000) ? true : false;
		}
		break;
		case SCREENDATAGUY: 		SET_SCREENDATA_VAR_BYTE(guy, "Guy"); break;		//b
		case SCREENDATAGUYCOUNT:
		{
			int mi = mapind(cur_map, GET_REF(screenref));
			if(unsigned(mi) < MAXSCRSNORMAL)
				game->guys[mi] = vbound(value/10000,10,0);
			break;
		}
		case SCREENDATAHASITEM: 		SET_SCREENDATA_VAR_BYTE(hasitem, "HasItem"); break;	//b
		case SCREENDATAHOLDUPSFX:	 	SET_SCREENDATA_VAR_INT16(holdupsfx,	"ItemSFX"); break; //B
		case SCREENDATAITEM:
		{
			auto v = vbound((value / 10000),-1,MAXITEMS-1);
			if(v > -1)
				scr->item = v;
			scr->hasitem = v > -1;
			break;
		}
		case SCREENDATAITEMX:		SET_SCREENDATA_VAR_BYTE(itemx, "ItemX"); break; //itemx
		case SCREENDATAITEMY:		SET_SCREENDATA_VAR_BYTE(itemy, "ItemY"); break;	//itemy
		case SCREENDATALENSLAYER:	 	SET_SCREENDATA_VAR_BYTE(lens_layer, "LensLayer"); break;	//B, OLD QUESTS ONLY?
		case SCREENDATANEXTMAP: 		SET_SCREENDATA_VAR_BYTE(nextmap, "NextMap"); break;	//B
		case SCREENDATANEXTSCREEN: 	SET_SCREENDATA_VAR_BYTE(nextscr, "NextScreen"); break;	//B
		case SCREENDATANOCARRY: 		SET_SCREENDATA_VAR_INT32(nocarry, "NoCarry"); break;	//W
		case SCREENDATANORESET: 		SET_SCREENDATA_VAR_INT32(noreset, "NoReset"); break;	//W
		case SCREENDATAOCEANSFX:
			set_screen_ocean_sfx(scr, value/10000);
			break;
		case SCREENDATAPATTERN: 		SET_SCREENDATA_VAR_BYTE(pattern, "Pattern"); break;	//b
		case SCREENDATAROOM: 		SET_SCREENDATA_VAR_BYTE(room, "RoomType");	break;		//b
		case SCREENDATASCREENMIDI:
		{
			scr->music = screen_music_from_old_midi_id(value / 10000);
			break;
		}
		case SCREENDATASECRETSFX:	 	SET_SCREENDATA_VAR_INT16(secretsfx, "SecretSFX"); break;	//B
		case SCREENDATASIDEWARPINDEX: 	SET_SCREENDATA_VAR_BYTE(sidewarpindex, "SideWarpIndex"); break;	//b
		case SCREENDATASTAIRX: 		SET_SCREENDATA_VAR_BYTE(stairx, "StairsX"); break;	//b
		case SCREENDATASTAIRY: 		SET_SCREENDATA_VAR_BYTE(stairy, "StairsY"); break;	//b
		case SCREENDATASTRING:		SET_SCREENDATA_VAR_INT32(str, "String"); break;		//w
		case SCREENDATATIMEDWARPTICS: 	SET_SCREENDATA_VAR_INT32(timedwarptics, "TimedWarpTimer"); break;	//W
		case SCREENDATAVALID:
		{
			SET_SCREENDATA_VAR_BYTE(valid, "Valid"); //b
			mark_current_region_handles_dirty();
			break;
		}
		case SCREENDATAWARPARRIVALX: 	SET_SCREENDATA_VAR_BYTE(warparrivalx, "WarpArrivalX"); break;	//b
		case SCREENDATAWARPARRIVALY: 	SET_SCREENDATA_VAR_BYTE(warparrivaly, "WarpArrivalY"); break;	//b
		case SCREENDATAWARPRETURNC: 	SET_SCREENDATA_VAR_INT32(warpreturnc, "WarpReturnC"); break;	//w
		case SCREENDATA_GRAVITY_STRENGTH:
		{
			scr->screen_gravity = zslongToFix(value);
			break;
		}
		case SCREENDATA_MUSIC:
		{
			if (scr->music != value && (value == -1 || value == 0 || checkMusic(value)))
			{
				scr->music = value;
				if (engine_music_active && scr == hero_scr)
					playLevelMusic();
			}
			break;
		}
		case SCREENDATA_TERMINAL_VELOCITY:
		{
			scr->screen_terminal_v = zslongToFix(value);
			break;
		}
		case SCREENSCRDATASIZE:
		{
			int index = map_screen_index(cur_map, GET_REF(screenref));
			if (index < 0) break;

			engine_object_storage_resize(engine_object_storage::screen_data, index, value/10000);
			break;
		}
		case SCREENSCRIPT:
		{
			if (get_qr(qr_CLEARINITDONSCRIPTCHANGE))
				scr->scrconfig.run_args.fill(0);
			scr->scrconfig.inst_init.clear();
			scr->scrconfig.script=vbound(value/10000, 0, NUMSCRIPTSCREEN-1);
			on_reassign_script_engine_data(ScriptType::Screen, ri->screenref());
			break;
		}
		case SCREEN_DRAW_ORIGIN:
			if (BC::checkBounds(value, (int)DrawOrigin::First, (int)DrawOrigin::Last) != SH::_NoError)
				break;

			ri->screen_draw_origin = (DrawOrigin)value;
			break;
		case SCREEN_DRAW_ORIGIN_TARGET:
		{
			if (ResolveBaseSprite(value))
				ri->screen_draw_origin_target = value;

			break;
		}
		case UNDERCOMBO:
		{
			int cid = value/10000;
			if (unsigned(cid) >= MAXCOMBOS)
			{
				scripting_log_error_with_context("Invalid combo: {}", cid);
				break;
			}
			scr->undercombo = cid;
			break;
		}
		case UNDERCSET:
			scr->undercset=value/10000;
			break;
		default:
			ZASM_NOTREACHED();
	}
}

// Screen arrays.

static ArrayRegistrar COMBODD_registrar(COMBODD, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int) { return region_num_rpos; },
		[](int, int index) -> int {
			auto rpos = (rpos_t)index;
			auto rpos_handle = get_rpos_handle(rpos, 0);
			return rpos_handle.data();
		},
		[](int, int index, int value) {
			auto rpos = (rpos_t)index;
			auto rpos_handle = get_rpos_handle(rpos, 0);
			screen_combo_modify_preroutine(rpos_handle);
			rpos_handle.set_data(value);
			screen_combo_modify_postroutine(rpos_handle);
			return true;
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setValueTransform(transforms::validate<MAXCOMBOS>);
	return &impl;
}());

static ArrayRegistrar COMBOCD_registrar(COMBOCD, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int) { return region_num_rpos; },
		[](int, int index) -> int {
			auto rpos = (rpos_t)index;
			auto rpos_handle = get_rpos_handle(rpos, 0);
			return rpos_handle.cset();
		},
		[](int, int index, int value) {
			auto rpos = (rpos_t)index;
			auto rpos_handle = get_rpos_handle(rpos, 0);
			screen_combo_modify_preroutine(rpos_handle);
			rpos_handle.set_cset(value);
			screen_combo_modify_postroutine(rpos_handle);
			return true;
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setValueTransform(transforms::validate<15>);
	return &impl;
}());

static ArrayRegistrar COMBOFD_registrar(COMBOFD, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int) { return region_num_rpos; },
		[](int, int index) -> int {
			auto rpos = (rpos_t)index;
			auto rpos_handle = get_rpos_handle(rpos, 0);
			return rpos_handle.sflag();
		},
		[](int, int index, int value) {
			auto rpos = (rpos_t)index;
			auto rpos_handle = get_rpos_handle(rpos, 0);
			rpos_handle.set_sflag(value);
			return true;
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setValueTransform(transforms::validate<256>);
	return &impl;
}());

static ArrayRegistrar COMBOID_registrar(COMBOID, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int) { return region_num_rpos; },
		[](int, int index) -> int {
			auto rpos = (rpos_t)index;
			auto rpos_handle = get_rpos_handle(rpos, 0);
			return rpos_handle.cflag();
		},
		[](int, int index, int value) {
			auto rpos = (rpos_t)index;
			auto rpos_handle = get_rpos_handle(rpos, 0);
			auto cid = rpos_handle.data();
			screen_combo_modify_pre(cid);
			combobuf[cid].flag = value;
			screen_combo_modify_post(cid);
			return true;
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setValueTransform(transforms::validate<256>);
	return &impl;
}());

static ArrayRegistrar COMBOTD_registrar(COMBOTD, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int) { return region_num_rpos; },
		[](int, int index) -> int {
			auto rpos = (rpos_t)index;
			auto rpos_handle = get_rpos_handle(rpos, 0);
			return rpos_handle.ctype();
		},
		[](int, int index, int value) {
			auto rpos = (rpos_t)index;
			auto rpos_handle = get_rpos_handle(rpos, 0);
			auto cid = rpos_handle.data();
			screen_combo_modify_pre(cid);
			combobuf[cid].type = value;
			screen_combo_modify_post(cid);
			return true;
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setValueTransform(transforms::validate<cMAX>);
	return &impl;
}());

static ArrayRegistrar COMBOED_registrar(COMBOED, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int) { return region_num_rpos; },
		[](int, int index) -> int {
			auto rpos = (rpos_t)index;
			auto rpos_handle = get_rpos_handle(rpos, 0);
			return (rpos_handle.combo().walk & 0xF0) >> 4;
		},
		[](int, int index, int value) {
			auto rpos = (rpos_t)index;
			auto rpos_handle = get_rpos_handle(rpos, 0);
			auto& cmb = rpos_handle.combo();
			cmb.walk &= ~0xF0;
			cmb.walk |= value << 4;
			return true;
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setValueTransform(transforms::validate<16>);
	return &impl;
}());

static ArrayRegistrar COMBOSD_registrar(COMBOSD, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int) { return region_num_rpos; },
		[](int, int index) -> int {
			auto rpos = (rpos_t)index;
			auto rpos_handle = get_rpos_handle(rpos, 0);
			return rpos_handle.combo().walk & 0x0F;
		},
		[](int, int index, int value) {
			auto rpos = (rpos_t)index;
			auto rpos_handle = get_rpos_handle(rpos, 0);
			auto& cmb = rpos_handle.combo();
			cmb.walk &= ~0x0F;
			cmb.walk |= value;
			return true;
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setValueTransform(transforms::validate<16>);
	return &impl;
}());

static ArrayRegistrar COMBODATAD_registrar(COMBODATAD, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int) { return region_num_rpos; },
		[](int, int index) -> int {
			auto rpos = (rpos_t)index;
			auto rpos_handle = get_rpos_handle(rpos, 0);
			return rpos_handle.data();
		},
		[](int, int, int) {
			return false;
		}
	);
	impl.compatSetDefaultValue(-1);
	impl.setMul10000(false);
	impl.setReadOnly();
	return &impl;
}());

static ArrayRegistrar SCRDOORD_registrar(SCRDOORD, []{
	static ScriptingArray_ObjectMemberCArray<screendata, &screendata::door> impl;
	impl.setMul10000(true);
	impl.setSideEffect([](auto scr, int index, int value) {
		putdoor(scr, scrollbuf, index, value, true, true);
	});
	return &impl;
}());

static ArrayRegistrar SCREEN_FLAG_registrar(SCREEN_FLAG, []{
	static ScriptingArray_ObjectComputed<screendata, bool> impl(
		[](screendata*){ return 8 * 11; },
		[](screendata* scr, int index) -> bool {
			return (&scr->flags)[index/8] & (1 << (index%8));
		},
		[](screendata* scr, int index, bool value){
			byte& flag = (&scr->flags)[index/8];
			SETFLAG(flag, 1 << (index%8), value);
		}
	);
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar SCREENDATASWARPRETSQR_registrar(SCREENDATASWARPRETSQR, []{
	static ScriptingArray_ObjectComputed<screendata, int> impl(
		[](screendata*){ return 4; },
		[](screendata* scr, int index){ return (scr->warpreturnc >> (8+(index*2))) & 3; },
		[](screendata* scr, int index, int value){
			scr->warpreturnc = (scr->warpreturnc&~(3<<(8+(index*2)))) | (value<<(8+(index*2)));
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setValueTransform(transforms::vbound<0, 3>);
	return &impl;
}());

static ArrayRegistrar SCREENDATATWARPRETSQR_registrar(SCREENDATATWARPRETSQR, []{
	static ScriptingArray_ObjectComputed<screendata, int> impl(
		[](screendata*){ return 4; },
		[](screendata* scr, int index){ return (scr->warpreturnc >> (index*2)) & 3; },
		[](screendata* scr, int index, int value){
			scr->warpreturnc = (scr->warpreturnc&~(3<<(index*2))) | (value<<(index*2));
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setValueTransform(transforms::vbound<0, 3>);
	return &impl;
}());

static ArrayRegistrar SCREENDATAFLAGS_registrar(SCREENDATAFLAGS, []{
	static ScriptingArray_ObjectComputed<screendata, byte> impl(
		[](screendata*){ return 11; },
		[](screendata* scr, int index){ return (&scr->flags)[index]; },
		[](screendata* scr, int index, byte value){ (&scr->flags)[index] = value; }
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar SCREENEFLAGSD_registrar(SCREENEFLAGSD, []{
	static ScriptingArray_ObjectComputed<screendata, int> impl(
		[](screendata*){ return 3; },
		[](screendata* scr, int index){ return get_screeneflags(scr, index); },
		[](screendata*, int, int){}
	);
	impl.setMul10000(true);
	impl.compatBoundIndex();
	impl.setReadOnly();
	return &impl;
}());

static ArrayRegistrar SCREENFLAGSD_registrar(SCREENFLAGSD, []{
	static ScriptingArray_ObjectComputed<screendata, int> impl(
		[](screendata*){ return 10; },
		[](screendata* scr, int index){ return get_screenflags(scr, index); },
		[](screendata*, int, int){}
	);
	impl.setMul10000(true);
	impl.compatBoundIndex();
	impl.setReadOnly();
	return &impl;
}());

static ArrayRegistrar SCREENDATAENEMY_registrar(SCREENDATAENEMY, []{
	static ScriptingArray_ObjectMemberCArray<screendata, &screendata::enemy> impl;
	impl.setMul10000(true);
	impl.setValueTransform(transforms::validate<MAXGUYS>);
	return &impl;
}());

static ArrayRegistrar SCREENDATANORESETARR_registrar(SCREENDATANORESETARR, []{
	static ScriptingArray_ObjectMemberBitwiseFlags<screendata, &screendata::noreset, mMAXIND> impl;
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar SCREENDATANOCARRYARR_registrar(SCREENDATANOCARRYARR, []{
	static ScriptingArray_ObjectMemberBitwiseFlags<screendata, &screendata::nocarry, mMAXIND> impl;
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar SCREENDATAEXRESET_registrar(SCREENDATAEXRESET, []{
	static ScriptingArray_ObjectMemberBitwiseFlags<screendata, &screendata::exstate_reset, 32> impl;
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar SCREENDATAEXCARRY_registrar(SCREENDATAEXCARRY, []{
	static ScriptingArray_ObjectMemberBitwiseFlags<screendata, &screendata::exstate_carry, 32> impl;
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar SCREENDATALAYERINVIS_registrar(SCREENDATALAYERINVIS, []{
	static ScriptingArray_ObjectMemberBitwiseFlags<screendata, &screendata::hidelayers, 7> impl;
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar SCREENDATASCRIPTDRAWS_registrar(SCREENDATASCRIPTDRAWS, []{
	static ScriptingArray_ObjectMemberBitwiseFlags<screendata, &screendata::hidescriptlayers, 7> impl;
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar SCREENDATASIDEWARPOVFLAGS_registrar(SCREENDATASIDEWARPOVFLAGS, []{
	static ScriptingArray_ObjectMemberBitwiseFlags<screendata, &screendata::sidewarpoverlayflags, 4> impl;
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar SCREENDATATILEWARPOVFLAGS_registrar(SCREENDATATILEWARPOVFLAGS, []{
	static ScriptingArray_ObjectMemberBitwiseFlags<screendata, &screendata::tilewarpoverlayflags, 4> impl;
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar SCREENLENSHIDES_registrar(SCREENLENSHIDES, []{
	static ScriptingArray_ObjectMemberBitwiseFlags<screendata, &screendata::lens_hide, 7> impl;
	impl.setMul10000(true);
	impl.setSideEffect([](auto scr, int index, int value) {
		if (value) scr->lens_show &= ~(1<<index);
	});
	return &impl;
}());

static ArrayRegistrar SCREENLENSSHOWS_registrar(SCREENLENSSHOWS, []{
	static ScriptingArray_ObjectMemberBitwiseFlags<screendata, &screendata::lens_show, 7> impl;
	impl.setMul10000(true);
	impl.setSideEffect([](auto scr, int index, int value) {
		if (value) scr->lens_hide &= ~(1<<index);
	});
	return &impl;
}());

static ArrayRegistrar SCREENDATALAYERMAP_registrar(SCREENDATALAYERMAP, []{
	static ScriptingArray_GlobalComputedOneIndexed impl(
		[](int ref) -> int {
			if (auto scr = checkScreen(ref))
				return comptime_array_size(scr->layermap);
			return 0;
		},
		[](int ref, int index) -> int {
			if (auto scr = checkScreen(ref))
				return scr->layermap[index - 1];

			return -1;
		},
		[](int ref, int index, int value){
			if (auto scr = checkScreen(ref))
			{
				// Loading the screen reads the layer from this map.
				if (value > map_count)
				{
					scripting_log_error_with_context("Invalid map: {} - there are {} maps", value, map_count);
					return false;
				}

				scr->layermap[index - 1] = value;
				mark_current_region_handles_dirty();
				return true;
			}

			return false;
		}
	);
	impl.compatZeroIndexedSetter();
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setValueTransform(transforms::vboundByte);
	return &impl;
}());

static ArrayRegistrar SCREENDATALAYERSCREEN_registrar(SCREENDATALAYERSCREEN, []{
	static ScriptingArray_GlobalComputedOneIndexed impl(
		[](int ref) -> int {
			if (auto scr = checkScreen(ref))
				return comptime_array_size(scr->layerscreen);
			return 0;
		},
		[](int ref, int index) -> int {
			if (auto scr = checkScreen(ref))
				return scr->layerscreen[index - 1];

			return -1;
		},
		[](int ref, int index, int value){
			if (auto scr = checkScreen(ref))
			{
				scr->layerscreen[index - 1] = value;
				mark_current_region_handles_dirty();
				return true;
			}

			return false;
		}
	);
	impl.compatZeroIndexedSetter();
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setValueTransform(transforms::validate<MAPSCRS>);
	return &impl;
}());

static ArrayRegistrar SCREENDATALAYEROPACITY_registrar(SCREENDATALAYEROPACITY, []{
	static ScriptingArray_GlobalComputedOneIndexed impl(
		[](int ref) -> int {
			if (auto scr = checkScreen(ref))
				return comptime_array_size(scr->layeropacity);
			return 0;
		},
		[](int ref, int index) -> int {
			if (auto scr = checkScreen(ref))
				return scr->layeropacity[index - 1];

			return -1;
		},
		[](int ref, int index, int value){
			if (auto scr = checkScreen(ref))
			{
				scr->layeropacity[index - 1] = value;
				return true;
			}

			return false;
		}
	);
	impl.compatZeroIndexedSetter();
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setValueTransform(transforms::vboundByte);
	return &impl;
}());

static ArrayRegistrar SCREENDATAPATH_registrar(SCREENDATAPATH, []{
	static ScriptingArray_ObjectMemberCArray<screendata, &screendata::path> impl;
	impl.setMul10000(true);
	impl.setValueTransform(transforms::vboundByte);
	return &impl;
}());

static ArrayRegistrar SCREENDATASIDEWARPSC_registrar(SCREENDATASIDEWARPSC, []{
	static ScriptingArray_ObjectMemberCArray<screendata, &screendata::sidewarpscr> impl;
	impl.setMul10000(true);
	impl.setValueTransform(transforms::vboundByte);
	return &impl;
}());

static ArrayRegistrar SCREENDATASIDEWARPDMAP_registrar(SCREENDATASIDEWARPDMAP, []{
	static ScriptingArray_ObjectMemberCArray<screendata, &screendata::sidewarpdmap> impl;
	impl.setMul10000(true);
	impl.setValueTransform(transforms::validate<MAXDMAPS>);
	return &impl;
}());

static ArrayRegistrar SCREENDATASECRETCOMBO_registrar(SCREENDATASECRETCOMBO, []{
	static ScriptingArray_ObjectMemberCArray<screendata, &screendata::secretcombo> impl;
	impl.setMul10000(true);
	impl.setValueTransform(transforms::validate<MAXCOMBOS>);
	return &impl;
}());

static ArrayRegistrar SCREENDATASECRETCSET_registrar(SCREENDATASECRETCSET, []{
	static ScriptingArray_ObjectMemberCArray<screendata, &screendata::secretcset> impl;
	impl.setMul10000(true);
	impl.setValueTransform(transforms::vboundByte);
	return &impl;
}());

static ArrayRegistrar SCREENDATASECRETFLAG_registrar(SCREENDATASECRETFLAG, []{
	static ScriptingArray_ObjectMemberCArray<screendata, &screendata::secretflag> impl;
	impl.setMul10000(true);
	impl.setValueTransform(transforms::vboundByte);
	return &impl;
}());

static ArrayRegistrar SCREENDATASIDEWARPTYPE_registrar(SCREENDATASIDEWARPTYPE, []{
	static ScriptingArray_ObjectMemberCArray<screendata, &screendata::sidewarptype> impl;
	impl.setMul10000(true);
	impl.setValueTransform(transforms::vboundByte);
	return &impl;
}());

static ArrayRegistrar SCREENDATATILEWARPSCREEN_registrar(SCREENDATATILEWARPSCREEN, []{
	static ScriptingArray_ObjectMemberCArray<screendata, &screendata::tilewarpscr> impl;
	impl.setMul10000(true);
	impl.setValueTransform(transforms::vboundByte);
	return &impl;
}());

static ArrayRegistrar SCREENDATATILEWARPTYPE_registrar(SCREENDATATILEWARPTYPE, []{
	static ScriptingArray_ObjectMemberCArray<screendata, &screendata::tilewarptype> impl;
	impl.setMul10000(true);
	impl.setValueTransform(transforms::vboundByte);
	return &impl;
}());

static ArrayRegistrar SCREENDATAWARPRETX_registrar(SCREENDATAWARPRETX, []{
	static ScriptingArray_ObjectMemberCArray<screendata, &screendata::warpreturnx> impl;
	impl.setMul10000(true);
	impl.setValueTransform(transforms::vboundByte);
	return &impl;
}());

static ArrayRegistrar SCREENDATAWARPRETY_registrar(SCREENDATAWARPRETY, []{
	static ScriptingArray_ObjectMemberCArray<screendata, &screendata::warpreturny> impl;
	impl.setMul10000(true);
	impl.setValueTransform(transforms::vboundByte);
	return &impl;
}());

static ArrayRegistrar SCREENDATATILEWARPDMAP_registrar(SCREENDATATILEWARPDMAP, []{
	static ScriptingArray_ObjectMemberCArray<screendata, &screendata::tilewarpdmap> impl;
	impl.setMul10000(true);
	impl.setValueTransform(transforms::validate<MAXDMAPS>);
	return &impl;
}());

static ArrayRegistrar SCREENINITD_registrar(SCREENINITD, []{
	static ScriptingArray_ObjectSubMemberContainer<screendata, &screendata::scrconfig, &script_config::run_args> impl;
	impl.setMul10000(false);
	return &impl;
}());

static ArrayRegistrar SCREENSTATED_registrar(SCREENSTATED, []{
	static ScriptingArray_ObjectComputed<screendata, bool> impl(
		[](screendata*){ return mMAXIND; },
		[](screendata* scr, int index) -> bool {
			int mi = mapind(scr);
			if (mi < 0)
				return false;

			return (game->maps.get(mi) >> index) & 1;
		},
		[](screendata* scr, int index, bool value){
			int mi = mapind(scr);
			if (mi < 0)
				return;
			
			if (value)
				setmapflag_mi(mi, 1 << index);
			else
				unsetmapflag_mi(mi, 1 << index);
		}
	);
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar SCREENCOMBOPOSSTATE_registrar(SCREENCOMBOPOSSTATE, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int){ return region_num_rpos; },
		[](int, int index) -> int {
			auto rpos = (rpos_t)index;
			auto rpos_handle = get_rpos_handle(rpos, 0);
			if (!rpos_handle)
				return 0;
			
			int mi = mapind(rpos_handle.base_scr);
			if (mi < 0)
				return 0;

			return game->pos_states.get(mi).get(index % 176);
		},
		[](int, int index, int value){
			auto rpos = (rpos_t)index;
			auto rpos_handle = get_rpos_handle(rpos, 0);
			if (!rpos_handle)
				return false;
			
			int mi = mapind(rpos_handle.base_scr);
			if (mi < 0)
				return false;
			
			game->pos_states[mi][index % 176] = value;
			return true;
		}
	);
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar SCREENEXSTATED_registrar(SCREENEXSTATED, []{
	static ScriptingArray_ObjectComputed<screendata, bool> impl(
		[](screendata*){ return 32; },
		[](screendata* scr, int index) -> bool {
			int mi = mapind(scr);
			if (mi < 0)
				return false;

			return (game->xstates.get(mi) >> index) & 1;
		},
		[](screendata* scr, int index, bool value){
			int mi = mapind(scr);
			if (mi < 0)
				return;
			
			if (value)
				setxmapflag_mi(mi, 1 << index);
			else
				unsetxmapflag_mi(mi, 1 << index);
		}
	);
	impl.setMul10000(true);
	return &impl;
}());

static ArrayRegistrar SCREENSIDEWARPID_registrar(SCREENSIDEWARPID, []{
	static ScriptingArray_ObjectComputed<screendata, int> impl(
		[](screendata*){ return 4; },
		[](screendata* scr, int index) -> int {
			return ((scr->flags2 >> index) & 1)
				? (scr->sidewarpindex >> (2*index)) & 3 //Return which warp is set
				: -1; //Returns -1 if no warp is set
		},
		[](screendata* scr, int index, int value){
			// value: none (-1), A, B, C, D
			if(value == -1)
			{
				scr->flags2 &= ~(1<<index); //Unset the "Enabled" flag for this dir
				scr->sidewarpindex &= ~(3<<(2*index)); //Clear the dir as well.
			}
			else
			{
				scr->flags2 |= 1<<index; //Set the "Enabled" flag for this dir
				scr->sidewarpindex &= ~(3<<(2*index)); //Clear the dir bits
				scr->sidewarpindex |= (value<<(2*index)); //Set the new dir
			}
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setValueTransform(transforms::vbound<-1, 3>);
	return &impl;
}());

static ArrayRegistrar SCREENSCRDATA_registrar(SCREENSCRDATA, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int ref){
			int mapindex = map_screen_index(cur_map, ref);
			if (mapindex < 0) return 0;

			return (int)game->scriptDataSize(mapindex);
		},
		[](int ref, int index){
			int mapindex = map_screen_index(cur_map, ref);
			if (mapindex < 0) return 0;

			return game->screen_data.get(mapindex).get(index);
		},
		[](int ref, int index, int value){
			int mapindex = map_screen_index(cur_map, ref);
			if (mapindex < 0) return false;

			return engine_object_slot_set({engine_object_storage::screen_data, (uint32_t)mapindex, (uint32_t)index}, value);
		}
	);
	impl.setMul10000(false);
	impl.setObjectSlots([](int ref) -> std::optional<IScriptingArray::ObjectSlots> {
		int mapindex = map_screen_index(cur_map, ref);
		if (mapindex < 0) return std::nullopt;

		return IScriptingArray::ObjectSlots{engine_object_storage::screen_data, (uint32_t)mapindex, game->scriptDataSize(mapindex)};
	});
	return &impl;
}());

// The index into game->screen_d of a screen's D[] (`screen` being the screen ref, which is
// the script's screen - not necessarily the current screen, in a scrolling region).
static int32_t screen_d_index(int screen)
{
	return ((get_currdmap())<<7) + screen-(DMaps[get_currdmap()].type==dmOVERW ? 0 : DMaps[get_currdmap()].xoff);
}

static ArrayRegistrar SDD_registrar(SDD, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int ref){
			int32_t di = screen_d_index(ref);
			if (di < 0 || di >= game->screen_d.size())
				return 0;

			return 8;
		},
		[](int ref, int index){
			return FFScript::get_screen_d(screen_d_index(ref), index);
		},
		[](int ref, int index, int value){
			return FFScript::set_screen_d(screen_d_index(ref), index, value);
		}
	);
	impl.setMul10000(false);
	impl.setObjectSlots([](int ref) -> std::optional<IScriptingArray::ObjectSlots> {
		int32_t di = screen_d_index(ref);
		if (di < 0 || di >= game->screen_d.size())
			return std::nullopt;

		return IScriptingArray::ObjectSlots{engine_object_storage::screen_d, (uint32_t)di, 8};
	});
	return &impl;
}());

static ArrayRegistrar SCREEN_NPCS_registrar(SCREEN_NPCS, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int){
			return guys.Count();
		},
		[](int, int index){
			return guys.spr(index)->getUID();
		},
		[](int, int, int){
			return false;
		}
	);
	impl.setMul10000(false);
	impl.setReadOnly();
	return &impl;
}());

static ArrayRegistrar SCREEN_ITEMS_registrar(SCREEN_ITEMS, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int){
			return items.Count();
		},
		[](int, int index){
			return items.spr(index)->getUID();
		},
		[](int, int, int){
			return false;
		}
	);
	impl.setMul10000(false);
	impl.setReadOnly();
	return &impl;
}());

static ArrayRegistrar SCREEN_LWEAPONS_registrar(SCREEN_LWEAPONS, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int){
			return Lwpns.Count();
		},
		[](int, int index){
			return Lwpns.spr(index)->getUID();
		},
		[](int, int, int){
			return false;
		}
	);
	impl.setMul10000(false);
	impl.setReadOnly();
	return &impl;
}());

static ArrayRegistrar SCREEN_EWEAPONS_registrar(SCREEN_EWEAPONS, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int){
			return Ewpns.Count();
		},
		[](int, int index){
			return Ewpns.spr(index)->getUID();
		},
		[](int, int, int){
			return false;
		}
	);
	impl.setMul10000(false);
	impl.setReadOnly();
	return &impl;
}());

static ArrayRegistrar SCREEN_PORTALS_registrar(SCREEN_PORTALS, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int){
			return portals.Count();
		},
		[](int, int index){
			return portals.spr(index)->getUID();
		},
		[](int, int, int){
			return false;
		}
	);
	impl.setMul10000(false);
	impl.setReadOnly();
	return &impl;
}());

static ArrayRegistrar SCREEN_FFCS_registrar(SCREEN_FFCS, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int){
			return MAX_FFCID + 1;
		},
		[](int, int index){
			if (auto ffc = ResolveFFCWithID(index))
			{
				if (ZScriptVersion::ffcRefIsSpriteId())
					return ffc->getUID();

				return index * 10000;
			}

			return 0;
		},
		[](int, int, int){
			return false;
		}
	);
	impl.setMul10000(false);
	impl.setReadOnly();
	return &impl;
}());

void do_issolid()
{
	int32_t x = int32_t(GET_D(rINDEX) / 10000);
	int32_t y = int32_t(GET_D(rINDEX2) / 10000);
	
	set_register(sarg1, (_walkflag(x, y, 1) ? 10000 : 0));
}

void do_issolid_layer()
{
	int32_t x = int32_t(GET_D(rINDEX) / 10000);
	int32_t y = int32_t(GET_D(rINDEX2) / 10000);
	int32_t layer = int32_t(GET_D(rEXP1) / 10000);

	if(BC::checkBounds(layer, 0, 6) != SH::_NoError)
	{
		set_register(sarg1,10000);
	}
	else
	{
		set_register(sarg1, (_walkflag_layer(x, y, layer - 1, 1)) ? 10000 : 0);
	}
}

void do_setsidewarp()
{
	int32_t warp   = SH::read_stack(ri->sp + 3) / 10000;
	int32_t scrn = SH::read_stack(ri->sp + 2) / 10000;
	int32_t dmap   = SH::read_stack(ri->sp + 1) / 10000;
	int32_t type   = SH::read_stack(ri->sp + 0) / 10000;
	
	current_zasm_extra_context = "warp";
	if (BC::checkBounds(warp, 0, 3) != SH::_NoError)
		return;

	current_zasm_extra_context = "screen";
	if (BC::checkBounds(scrn, -1, 0x87) != SH::_NoError)
		return;

	current_zasm_extra_context = "dmap";
	if (BC::checkBounds(dmap, -1, MAXDMAPS - 1) != SH::_NoError)
		return;

	current_zasm_extra_context = "type";
	if (BC::checkBounds(type, -1, wtMAX - 1) != SH::_NoError)
		return;

	current_zasm_extra_context = "";
	
	mapscr* scr = get_script_screen();
		
	if(scrn > -1)
		scr->sidewarpscr[warp] = scrn;
		
	if(dmap > -1)
		scr->sidewarpdmap[warp] = dmap;
		
	if(type > -1)
		scr->sidewarptype[warp] = type;
}

void do_settilewarp()
{
	int32_t warp   = SH::read_stack(ri->sp + 3) / 10000;
	int32_t scrn = SH::read_stack(ri->sp + 2) / 10000;
	int32_t dmap   = SH::read_stack(ri->sp + 1) / 10000;
	int32_t type   = SH::read_stack(ri->sp + 0) / 10000;

	current_zasm_extra_context = "warp";
	if (BC::checkBounds(warp, 0, 3) != SH::_NoError)
		return;

	current_zasm_extra_context = "screen";
	if (BC::checkBounds(scrn, -1, 0x87) != SH::_NoError)
		return;

	current_zasm_extra_context = "dmap";
	if (BC::checkBounds(dmap, -1, MAXDMAPS - 1) != SH::_NoError)
		return;

	current_zasm_extra_context = "type";
	if (BC::checkBounds(type, -1, wtMAX - 1) != SH::_NoError)
		return;

	current_zasm_extra_context = "";

	mapscr* scr = get_script_screen();
		
	if(scrn > -1)
		scr->tilewarpscr[warp] = scrn;
		
	if(dmap > -1)
		scr->tilewarpdmap[warp] = dmap;
		
	if(type > -1)
		scr->tilewarptype[warp] = type;
}

void do_getsidewarpdmap(const bool v)
{
	int32_t warp = SH::get_arg(sarg1, v) / 10000;
	
	if(BC::checkBounds(warp, 0, 3) != SH::_NoError)
	{
		set_register(sarg1, -10000);
		return;
	}
	
	set_register(sarg1, get_script_screen()->sidewarpdmap[warp]*10000);
}

void do_getsidewarpscr(const bool v)
{
	int32_t warp = SH::get_arg(sarg1, v) / 10000;
	
	if(BC::checkBounds(warp, 0, 3) != SH::_NoError)
	{
		set_register(sarg1, -10000);
		return;
	}
	
	set_register(sarg1, get_script_screen()->sidewarpscr[warp]*10000);
}

void do_getsidewarptype(const bool v)
{
	int32_t warp = SH::get_arg(sarg1, v) / 10000;
	
	if(BC::checkBounds(warp, 0, 3) != SH::_NoError)
	{
		set_register(sarg1, -10000);
		return;
	}
	
	set_register(sarg1, get_script_screen()->sidewarptype[warp]*10000);
}

void do_gettilewarpdmap(const bool v)
{
	int32_t warp = SH::get_arg(sarg1, v) / 10000;
	
	if(BC::checkBounds(warp, 0, 3) != SH::_NoError)
	{
		set_register(sarg1, -10000);
		return;
	}
	
	set_register(sarg1, get_script_screen()->tilewarpdmap[warp]*10000);
}

void do_gettilewarpscr(const bool v)
{
	int32_t warp = SH::get_arg(sarg1, v) / 10000;
	
	if(BC::checkBounds(warp, 0, 3) != SH::_NoError)
	{
		set_register(sarg1, -10000);
		return;
	}
	
	set_register(sarg1, get_script_screen()->tilewarpscr[warp]*10000);
}

void do_gettilewarptype(const bool v)
{
	int32_t warp = SH::get_arg(sarg1, v) / 10000;
	
	if(BC::checkBounds(warp, 0, 3) != SH::_NoError)
	{
		set_register(sarg1, -10000);
		return;
	}
	
	set_register(sarg1, get_script_screen()->tilewarptype[warp]*10000);
}

void do_layerscreen()
{
	int32_t layer = (get_register(sarg2) / 10000) - 1;
	mapscr* scr = get_script_screen();
	
	if(BC::checkBounds(layer, 0, 5) != SH::_NoError || scr->layermap[layer] == 0)
		set_register(sarg1, -10000);
	else
		set_register(sarg1, scr->layerscreen[layer] * 10000);
}

void do_layermap()
{
	int32_t layer = (get_register(sarg2) / 10000) - 1;
	mapscr* scr = get_script_screen();
	
	if(BC::checkBounds(layer, 0, 5) != SH::_NoError || scr->layermap[layer] == 0)
		set_register(sarg1, -10000);
	else
		set_register(sarg1, scr->layermap[layer] * 10000);
}

void do_triggersecrets(int screen)
{
	if (!is_in_current_region(screen))
	{
		scripting_log_error_with_context("Must be given a screen in the current region. got: {}", screen);
		return;
	}

	// A region can have a screen that doesn't exist, which has no secrets to trigger.
	if (!get_scr(screen)->is_valid())
		return;

	trigger_secrets_for_screen(TriggerSource::Script, screen, false);
}

void do_clearsprites(const bool v)
{
	int32_t spritelist = SH::get_arg(sarg1, v) / 10000;
	
	if(BC::checkBounds(spritelist, 0, 5) != SH::_NoError)
		return;
		
	switch(spritelist)
	{
		case 0:
			guys.clear();
			break;
			
		case 1:
			items.clear();
			break;
			
		case 2:
			Ewpns.clear();
			break;
			
		case 3:
			Lwpns.clear();
			Hero.reset_hookshot();
			break;
			
		case 4:
			decorations.clear();
			break;
			
		case 5:
			particles.clear();
			break;
	}
}

void do_loadlweapon(const bool v)
{
	int32_t index = SH::get_arg(sarg1, v) / 10000;
	
	if(BC::checkLWeaponIndex(index) != SH::_NoError)
		ri->lwpnref() = 0; //MAX_DWORD; //Now NULL
	else
	{
		ri->lwpnref() = Lwpns.spr(index)->getUID();
		// This is too trivial to log. -L
	}
}

void do_loadeweapon(const bool v)
{
	int32_t index = SH::get_arg(sarg1, v) / 10000;
	
	if(BC::checkEWeaponIndex(index) != SH::_NoError)
		ri->ewpnref() = 0; //MAX_DWORD; //Now NULL
	else
	{
		ri->ewpnref() = Ewpns.spr(index)->getUID();
	}
}

void do_loaditem(const bool v)
{
	int32_t index = SH::get_arg(sarg1, v) / 10000;
	
	if(BC::checkItemIndex(index) != SH::_NoError)
		ri->itemref() = 0; //MAX_DWORD; //Now NULL
	else
	{
		ri->itemref() = items.spr(index)->getUID();
	}
}

void do_loadnpc(const bool v)
{
	int32_t index = SH::get_arg(sarg1, v) / 10000;
	
	if(BC::checkGuyIndex(index) != SH::_NoError)
		ri->npcref() = 0; // MAX_DWORD;
	else
	{
		ri->npcref() = guys.spr(index)->getUID();
	}
}

// The screen a sprite a script creates is spawned on. Scripts can set the screen ref to anything,
// but consumers of screen_spawned need it to be a loaded screen (see SPRITE_SPAWN_SCREEN).
static int script_spawn_screen()
{
	int screen = ri->screenref();
	if (is_in_current_region(screen))
		return screen;

	scripting_log_error_with_context("Invalid screen {}: screen is not in the current region", screen);
	return cur_screen;
}

void do_createlweapon(const bool v)
{
	const int32_t ID = SH::get_arg(sarg1, v) / 10000;
	
	if(BC::checkWeaponID(ID) != SH::_NoError)
		return;
	
	if ( Lwpns.has_space() )
	{
		(void)Lwpns.add
		(
			new weapon
			(
				(zfix)0, /*X*/
				(zfix)0, /*Y*/
				(zfix)0, /*Z*/
				ID,	 /*id*/
				0,	 /*type*/
				0,	 /*power*/
				0,	 /*dir*/
				-1,	 /*Parentid*/
				Hero.getUID(), /*prntid*/
				false,	 /*isdummy*/
				1,	 /*script_gen*/
				1,  /*islwpn*/
				(ID==wWind?1:0)  /*special*/
			)
		);
		weapon *w = (weapon*)Lwpns.spr(Lwpns.Count()-1); //last created
		ri->lwpnref() = w->getUID();
		w->screen_spawned = script_spawn_screen();
		w->ScriptGenerated = 1;
		w->isLWeapon = 1;
		if(ID == wWind) w->specialinfo = 1;
		Z_eventlog("Script created lweapon %d with UID = %u\n", ID, ri->lwpnref());
	}
	else
	{
		ri->lwpnref() = 0; // Now NULL
		Z_scripterrlog("Couldn't create lweapon %d, screen lweapon limit reached\n", ID);
	}
}

void do_createeweapon(const bool v)
{
	int32_t ID = SH::get_arg(sarg1, v) / 10000;
	
	if (ID >= wMax && replay_is_active() && replay_get_meta_str("qst") == "terror_of_necromancy_demo5.qst")
		ID = wScript10;
		
	if(BC::checkWeaponID(ID) != SH::_NoError)
		return;
		
	if ( Ewpns.has_space() )
	{
		addEwpn(0, 0, 0, ID, 0, 0, 0, -1,1); //Param 9 marks it as script-generated.
		if( ID > wEnemyWeapons || ( ID >= wScript1 && ID <= wScript10) )
		{
			weapon *w = (weapon*)Ewpns.spr(Ewpns.Count()-1); //last created
			w->screen_spawned = script_spawn_screen();
			w->ScriptGenerated = 1;
			w->isLWeapon = 0;
			ri->ewpnref() = w->getUID();
			Z_eventlog("Script created eweapon %d with UID = %u\n", ID, ri->ewpnref());
		}
		else
		{
			Z_scripterrlog("Couldn't create eweapon: Invalid ID/Type (%d) specified.\n", ID);
			return;
		}
	}
	else
	{
		ri->ewpnref() = 0;
		Z_scripterrlog("Couldn't create eweapon %d, screen eweapon limit reached\n", ID);
	}
}

void do_createitem(const bool v)
{
	const int32_t ID = SH::get_arg(sarg1, v) / 10000;
	
	if(BC::checkItemID(ID) != SH::_NoError)
		return;

	if ( items.has_space() )
	{
		additem(0, (get_qr(qr_NOITEMOFFSET) ? 1: 0), ID, ipBIGRANGE);
		sprite* item = items.spr(items.Count() - 1);
		item->screen_spawned = script_spawn_screen();
		ri->itemref() = item->getUID();
		Z_eventlog("Script created item \"%s\" with UID = %u\n", itemsbuf.get(ID).name.c_str(), ri->itemref());
	}
	else
	{
		ri->itemref() = 0;
		Z_scripterrlog("Couldn't create item \"%s\", screen item limit reached\n", itemsbuf.get(ID).name.c_str());
	}
}

void do_createnpc(const bool v)
{
	const int32_t ID = SH::get_arg(sarg1, v) / 10000;
	
	if(BC::checkGuyID(ID) != SH::_NoError)
		return;
		
	//If we make a segmented enemy there'll be more than one sprite created
	int spawn_screen = script_spawn_screen();
	word numcreated = addenemy(spawn_screen, 0, 0, ID, -10);
	
	if(numcreated == 0)
	{
		ri->npcref() = 0;
		Z_scripterrlog("Couldn't create NPC \"%s\", screen NPC limit reached\n", guy_string[ID]);
	}
	else
	{
		word index = guys.Count() - numcreated; //Get the main enemy, not a segment
		ri->npcref() = guys.spr(index)->getUID();
		
		for(; index<guys.Count(); index++)
		{
			enemy* e = ((enemy*)guys.spr(index));
			e->script_spawned = true;
			e->screen_spawned = spawn_screen;
		}
			
		Z_eventlog("Script created NPC \"%s\" with UID = %u\n", guy_string[ID], ri->npcref());
	}
}

void do_message(const bool v)
{
	const int32_t ID = SH::get_arg(sarg1, v) / 10000;
	
	if(BC::checkMessage(ID) != SH::_NoError)
		return;
		
	if(ID == 0)
	{
		msgstr::dismiss();
		blockpath = false;
		Hero.finishedmsg();
	}
	else
		msgstr::do_new(get_script_screen(), ID);
}

void do_set_rendertarget(bool)
{
	int32_t target = int32_t(SH::read_stack(ri->sp) / 10000);
	zscriptDrawingRenderTarget->SetCurrentRenderTarget(target);
}

std::optional<int32_t> screendata_run_command(word command)
{
	switch (command)
	{
		case LOAD_FFC:
		{
			if (!ZScriptVersion::ffcRefIsSpriteId())
			{
				set_register(sarg1, get_register(sarg1) - 10000);
				break;
			}

			int ffc_id = get_register(sarg1) / 10000 - 1;
			if (auto ffc = ResolveFFCWithID(ffc_id))
				set_register(sarg1, ffc->getUID());
			else
				set_register(sarg1, 0);
			break;
		}

		case LOAD_FFC_2:
		{
			if (!ZScriptVersion::ffcRefIsSpriteId())
			{
				set_register(sarg1, get_register(sarg2) - 10000);
				break;
			}

			int screen = get_register(sarg1) / 10000;
			int index = get_register(sarg2) / 10000;

			if (!is_in_current_region(screen))
			{
				scripting_log_error_with_context("Must use a screen in the current region. got: {}", screen);
				break;
			}
			if (BC::checkMapdataFFC(index) != SH::_NoError)
				break;

			ffc_id_t ffc_id = get_region_screen_offset(screen)*MAXFFCS + index;
			if (auto ffc = ResolveFFCWithID(ffc_id))
				set_register(sarg1, ffc->getUID());
			else
				set_register(sarg1, 0);

			break;
		}

		case MSGSTRR:
			do_message(false);
			break;

		case MSGSTRV:
			do_message(true);
			break;

		case LOADLWEAPONR:
			do_loadlweapon(false);
			break;

		case LOADLWEAPONV:
			do_loadlweapon(true);
			break;

		case LOADEWEAPONR:
			do_loadeweapon(false);
			break;

		case LOADEWEAPONV:
			do_loadeweapon(true);
			break;

		case LOADITEMR:
			do_loaditem(false);
			break;

		case LOADITEMV:
			do_loaditem(true);
			break;

		case LOADNPCBYSUID:
			FFCore.do_loadnpc_by_script_uid(false);
			break;

		case LOADLWEAPONBYSUID:
			FFCore.do_loadlweapon_by_script_uid(false);
			break;

		case LOADWEAPONCBYSUID:
			FFCore.do_loadeweapon_by_script_uid(false);
			break;

		case LOADNPCR:
			do_loadnpc(false);
			break;

		case LOADNPCV:
			do_loadnpc(true);
			break;

		case CREATELWEAPONR:
			do_createlweapon(false);
			break;

		case CREATELWEAPONV:
			do_createlweapon(true);
			break;

		case CREATEEWEAPONR:
			do_createeweapon(false);
			break;

		case CREATEEWEAPONV:
			do_createeweapon(true);
			break;

		case CREATEITEMR:
			do_createitem(false);
			break;

		case CREATEITEMV:
			do_createitem(true);
			break;

		case CREATENPCR:
			do_createnpc(false);
			break;

		case CREATENPCV:
			do_createnpc(true);
			break;

		case CLEARSPRITESR:
			do_clearsprites(false);
			break;

		case CLEARSPRITESV:
			do_clearsprites(true);
			break;

		case ISSOLID:
			do_issolid();
			break;

		case ISSOLIDLAYER:
			do_issolid_layer();
			break;

		case SETSIDEWARP:
			do_setsidewarp();
			break;

		case SETTILEWARP:
			do_settilewarp();
			break;

		case GETSIDEWARPDMAP:
			do_getsidewarpdmap(false);
			break;

		case GETSIDEWARPSCR:
			do_getsidewarpscr(false);
			break;

		case GETSIDEWARPTYPE:
			do_getsidewarptype(false);
			break;

		case GETTILEWARPDMAP:
			do_gettilewarpdmap(false);
			break;

		case GETTILEWARPSCR:
			do_gettilewarpscr(false);
			break;

		case GETTILEWARPTYPE:
			do_gettilewarptype(false);
			break;

		case LAYERSCREEN:
			do_layerscreen();
			break;

		case LAYERMAP:
			do_layermap();
			break;

		case SECRETS:
			do_triggersecrets(GET_REF(screenref));
			break;

		case REGION_TRIGGER_SECRETS:
		{
			int screen = get_register(sarg1) / 10000;
			if (!is_in_current_region(screen))
			{
				scripting_log_error_with_context("Must use a screen in the current region. got: {}", screen);
				break;
			}

			do_triggersecrets(screen);
			break;
		}

		case DRAWLIGHT_CIRCLE:
		{
			if (get_qr(qr_SCRIPTS_SCREEN_DRAW_LIGHT_NO_OFFSET))
			{
				static const int ARGS = 7;
				zfix cx = zslongToFix(SH::read_stack(ri->sp + (ARGS-1)));
				zfix cy = zslongToFix(SH::read_stack(ri->sp + (ARGS-2)));
				int radius = SH::read_stack(ri->sp + (ARGS-3));
				int transp_rad = SH::read_stack(ri->sp + (ARGS-4));
				int dith_rad = SH::read_stack(ri->sp + (ARGS-5));
				int dith_type = SH::read_stack(ri->sp + (ARGS-6));
				int dith_arg = SH::read_stack(ri->sp + (ARGS-7));
				if(radius >= 0) radius /= 10000;
				else radius = game->get_light_rad();
				if(!radius) break;
				if(transp_rad >= 0) transp_rad /= 10000;
				if(dith_rad >= 0) dith_rad /= 10000;
				if(dith_type >= 0) dith_type /= 10000;
				if(dith_arg >= 0) dith_arg /= 10000;
				
				doDarkroomCircle(cx,cy,radius,darkscr_bmp,nullptr,dith_rad,transp_rad,dith_type,dith_arg);
			}
			else do_drawing_command(command, true);

			break;
		}

		case DRAWLIGHT_SQUARE:
		{
			if (get_qr(qr_SCRIPTS_SCREEN_DRAW_LIGHT_NO_OFFSET))
			{
				static const int ARGS = 7;
				zfix cx = zslongToFix(SH::read_stack(ri->sp + (ARGS-1)));
				zfix cy = zslongToFix(SH::read_stack(ri->sp + (ARGS-2)));
				int radius = SH::read_stack(ri->sp + (ARGS-3));
				int transp_rad = SH::read_stack(ri->sp + (ARGS-4));
				int dith_rad = SH::read_stack(ri->sp + (ARGS-5));
				int dith_type = SH::read_stack(ri->sp + (ARGS-6));
				int dith_arg = SH::read_stack(ri->sp + (ARGS-7));
				if(radius >= 0) radius /= 10000;
				else radius = game->get_light_rad();
				if(!radius) break;
				if(transp_rad >= 0) transp_rad /= 10000;
				if(dith_rad >= 0) dith_rad /= 10000;
				if(dith_type >= 0) dith_type /= 10000;
				if(dith_arg >= 0) dith_arg /= 10000;

				doDarkroomSquare(cx,cy,radius,darkscr_bmp,nullptr,dith_rad,transp_rad,dith_type,dith_arg);
			}
			else do_drawing_command(command, true);

			break;
		}

		case DRAWLIGHT_CONE:
		{
			if (get_qr(qr_SCRIPTS_SCREEN_DRAW_LIGHT_NO_OFFSET))
			{
				static const int ARGS = 8;
				zfix cx = zslongToFix(SH::read_stack(ri->sp + (ARGS-1)));
				zfix cy = zslongToFix(SH::read_stack(ri->sp + (ARGS-2)));
				int dir = SH::read_stack(ri->sp + (ARGS-3)) / 10000;
				int length = SH::read_stack(ri->sp + (ARGS-4));
				int transp_rad = SH::read_stack(ri->sp + (ARGS-5));
				int dith_rad = SH::read_stack(ri->sp + (ARGS-6));
				int dith_type = SH::read_stack(ri->sp + (ARGS-7));
				int dith_arg = SH::read_stack(ri->sp + (ARGS-8));
				if(length >= 0) length /= 10000;
				else length = game->get_light_rad()*2;
				if(!length) break;
				if(dir < 0) break;
				else dir = NORMAL_DIR(dir);
				if(transp_rad >= 0) transp_rad /= 10000;
				if(dith_rad >= 0) dith_rad /= 10000;
				if(dith_type >= 0) dith_type /= 10000;
				if(dith_arg >= 0) dith_arg /= 10000;

				doDarkroomCone(cx,cy,length,dir,darkscr_bmp,nullptr,dith_rad,transp_rad,dith_type,dith_arg);
			}
			else do_drawing_command(command, true);

			break;
		}

		case RECTR:
		case CIRCLER:
		case ARCR:
		case ELLIPSER:
		case LINER:
		case PUTPIXELR:
		case PIXELARRAYR:
		case TILEARRAYR:
		case LINESARRAY:
		case COMBOARRAYR:
		case DRAWTILER:
		case DRAWMINITILE:
		case DRAWTILECLOAKEDR:
		case DRAWCOMBOR:
		case DRAWCOMBOCLOAKEDR:
		case DRAWCHARR:
		case DRAWINTR:
		case QUADR:
		case TRIANGLER:
		case QUAD3DR:
		case TRIANGLE3DR:
		case FASTTILER:
		case FASTCOMBOR:
		case DRAWSTRINGR:
		case DRAWSTRINGR2:
		case BMPDRAWSTRINGR2:
		case SPLINER:
		case BITMAPR:
		case BITMAPEXR:
		case DRAWLAYERR:
		case DRAWSCREENR:
		case POLYGONR:
		case FRAMER:
		case TILEBLIT:
		case COMBOBLIT:
		case DRAWMAPDATA:
			do_drawing_command(command, true);
			break;

		case SETRENDERTARGET:
			do_set_rendertarget(true);
			break;

			//Not Implemented
		case ELLIPSE2:
		case FLOODFILL:
			break;

		//Visual Effects
		case WAVYIN:
			FFScript::do_wavyin();
			break;

		case WAVYOUT:
			FFScript::do_wavyout();
			break;

		case ZAPIN:
			FFScript::do_zapin();
			break;

		case ZAPOUT:
			FFScript::do_zapout();
			break;

		case OPENWIPE:
		{
			FFScript::do_openscreen();
			break;
		}

		case CLOSEWIPE:
		{
			FFScript::do_closescreen();
			break;
		}

		case OPENWIPESHAPE:
		{
			FFScript::do_openscreenshape();
			break;
		}

		case CLOSEWIPESHAPE:
		{
			FFScript::do_closescreenshape();
			break;
		}

		case SCREENDOSPAWN:
		{
			SET_D(rEXP1, scriptloadenemies(get_script_screen()->screen) ? 10000 : 0);
			break;
		}

		case SCRTRIGGERCOMBO:
		{
			int32_t lyr = get_register(sarg1) / 10000;
			int32_t pos = get_register(sarg2) / 10000;
			rpos_t rpos = (rpos_t)pos;
			if (BC::checkLayer(lyr) != SH::_NoError || BC::checkComboRpos(rpos) != SH::_NoError)
			{
				set_register(sarg1, 0);
				break;
			}

			TriggerLogCause log_cause([]{ return std::string("a script"); });
			set_register(sarg1, do_trigger_combo(get_rpos_handle(rpos, lyr), 0) ? 10000 : 0);
			break;
		}

		case SCRTRIGGERCOMBO2:
		{
			int32_t lyr = get_register(sarg1) / 10000;
			int32_t pos = get_register(sarg2) / 10000;
			int32_t idx = get_register(sarg3) / 10000;
			rpos_t rpos = (rpos_t)pos;
			if (BC::checkLayer(lyr) != SH::_NoError || BC::checkComboRpos(rpos) != SH::_NoError)
			{
				set_register(sarg1, 0);
				break;
			}

			TriggerLogCause log_cause([]{ return std::string("a script"); });
			set_register(sarg1, do_trigger_combo(get_rpos_handle(rpos, lyr), idx) ? 10000 : 0);
			break;
		}

		case LOADPORTAL:
		{
			auto val = get_register(sarg1)/10000;
			if(val == -1)
				val = mirror_portal.getUID();
			else
			{
				portal* prt = (portal*)portals.spr(val);
				if(prt)
					val = prt->getUID();
				else
				{
					Z_scripterrlog("Tried to load invalid portal index '%d'\n", val);
					val = 0;
				}
			}
			ri->portalref() = SET_D(rEXP1, val);
			break;
		}

		case CREATEPORTAL:
		{
			portal* p = new portal();
			if(portals.add(p))
			{
				p->screen_spawned = p->current_screen = script_spawn_screen();
				ri->portalref() = SET_D(rEXP1, p->getUID());
			}
			else
			{
				ri->portalref() = SET_D(rEXP1, 0);
				Z_scripterrlog("Unable to create new portal! Limit reached!\n");
			}
			break;
		}

		default: return std::nullopt;
	}

	return RUNSCRIPT_OK;
}
