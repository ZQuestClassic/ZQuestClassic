#include "base/zc_math.h"
#include "zc/scripting/common.h"
#include "zc/scripting/string_utils.h"
#include "zc/scripting/types/global.h"

#include "base/check.h"
#include "components/zasm/defines.h"
#include "core/zdefs.h"
#include "zc/ffscript.h"
#include "zc/scripting/zasm_check.h"

#include <optional>

extern refInfo *ri;
extern int32_t sarg1;
extern int32_t sarg2;
extern int32_t sarg3;

int32_t global_get_register(int32_t reg)
{
	int32_t ret = 0;

	switch (reg)
	{
		case DISTANCE: 
		{
			double x1 = zslong_to_double(GET_D(rSFTEMP));
			double y1 = zslong_to_double(GET_D(rINDEX));
			double x2 = zslong_to_double(GET_D(rINDEX2));
			double y2 = zslong_to_double(GET_D(rEXP1));



			int32_t result = FFCore.Distance(x1, y1, x2, y2);
			ret = (result);

			break;
		}
		case DISTANCESCALE: 
		{
			double x1 = zslong_to_double(GET_D(rSFTEMP));
			double y1 = zslong_to_double(GET_D(rINDEX));
			double x2 = zslong_to_double(GET_D(rINDEX2));
			double y2 = zslong_to_double(GET_D(rEXP1));

			int32_t scale = (GET_D(rWHAT_NO_7)/10000);

			if ( !scale ) scale = 10000;
			int32_t result = FFCore.Distance(x1, y1, x2, y2, scale);
			ret = (result);

			break;
		}
		case LONGDISTANCE: 
		{
			double x1 = double(GET_D(rSFTEMP));
			double y1 = double(GET_D(rINDEX));
			double x2 = double(GET_D(rINDEX2));
			double y2 = double(GET_D(rEXP1));



			int32_t result = FFCore.LongDistance(x1, y1, x2, y2);
			ret = (result);

			break;
		}
		case LONGDISTANCESCALE: 
		{
			double x1 = (double)(GET_D(rSFTEMP));
			double y1 = (double)(GET_D(rINDEX));
			double x2 = (double)(GET_D(rINDEX2));
			double y2 = (double)(GET_D(rEXP1));

			int32_t scale = (GET_D(rWHAT_NO_7));

			if ( !scale ) scale = 1;
			int32_t result = FFCore.LongDistance(x1, y1, x2, y2, scale);
			ret = (result);

			break;
		}

		default:
			ZASM_NOTREACHED();
	}

	return ret;
}

void global_set_register([[maybe_unused]] int32_t reg, [[maybe_unused]] int32_t value)
{
	ZASM_NOTREACHED();
}

static void do_copytile(const bool v, const bool v2)
{
	int32_t tile = SH::get_arg(sarg1, v) / 10000;
	int32_t tile2 = SH::get_arg(sarg2, v2) / 10000;
	
	if(BC::checkTile(tile) != SH::_NoError ||
			BC::checkTile(tile2) != SH::_NoError)
		return;
		
	copy_tile(newtilebuf, tile, tile2, false);
}

static void do_swaptile(const bool v, const bool v2)
{
	int32_t tile = SH::get_arg(sarg1, v) / 10000;
	int32_t tile2 = SH::get_arg(sarg2, v2) / 10000;
	
	if(BC::checkTile(tile) != SH::_NoError ||
			BC::checkTile(tile2) != SH::_NoError)
		return;
		
	copy_tile(newtilebuf, tile, tile2, true);
}

static void do_overlaytile(const bool v, const bool v2)
{
	int32_t tile = SH::get_arg(sarg1, v) / 10000;
	int32_t tile2 = SH::get_arg(sarg2, v2) / 10000;
	
	if(BC::checkTile(tile) != SH::_NoError ||
			BC::checkTile(tile2) != SH::_NoError)
		return;
		
	//Could add an arg for the CSet or something instead of just passing 0, currently only 8-bit is supported
	overlay_tile(newtilebuf, tile, tile2, 0, false);
}

static void do_fliprotatetile(const bool v, const bool v2)
{
	int32_t tile = SH::get_arg(sarg1, v) / 10000;
	int32_t tile2 = SH::get_arg(sarg2, v2) / 10000;
	
	if(BC::checkTile(tile) != SH::_NoError ||
			BC::checkTile(tile2) != SH::_NoError)
		return;
		
	//fliprotatetile
}

static void do_shifttile(const bool v, const bool v2)
{
	int32_t tile = SH::get_arg(sarg1, v) / 10000;
	int32_t tile2 = SH::get_arg(sarg2, v2) / 10000;
	
	if(BC::checkTile(tile) != SH::_NoError ||
			BC::checkTile(tile2) != SH::_NoError)
		return;
		
	//shifttile
}

static void do_cleartile(const bool v)
{
	int32_t tile = SH::get_arg(sarg1, v) / 10000;
	
	if(BC::checkTile(tile) != SH::_NoError)
		return;
		
	reset_tile(newtilebuf, tile, newtilebuf[tile].format);
	register_blank_tile(tile);
}

std::optional<int32_t> global_run_command(word command)
{
	switch (command)
	{
		case COMBO_AT:
		{
			int32_t x = get_register(sarg1) / 10000;
			int32_t y = get_register(sarg2) / 10000;
			x = std::clamp(x, 0, world_w - 1);
			y = std::clamp(y, 0, world_h - 1);
			set_register(sarg1, (int)COMBOPOS_REGION(x, y) * 10000);
			break;
		}

		case COMBO_ADJUST:
		{
			rpos_t rpos = (rpos_t)(get_register(sarg1) / 10000);
			if (!is_valid_rpos(rpos))
			{
				set_register(sarg1, -1);
				break;
			}

			auto [x, y] = COMBOXY_REGION(rpos);
			x += get_register(sarg2) / 10000;
			y += get_register(sarg3) / 10000;
			x = std::clamp(x, 0, world_w - 1);
			y = std::clamp(y, 0, world_h - 1);
			set_register(sarg1, (int)COMBOPOS_REGION(x, y) * 10000);
			break;
		}

		//String.h functions 2.55 Alpha 23
		case STRINGCOMPARE: FFCore.do_strcmp(); break;

		case STRINGICOMPARE: FFCore.do_stricmp(); break;

		case STRINGCOPY: FFCore.do_strcpy(false,false); break;

		case ARRAYCOPY: FFCore.do_arraycpy(false,false); break;

		case STRINGNCOMPARE: FFCore.do_strncmp(); break;

		case STRINGNICOMPARE: FFCore.do_strnicmp(); break;

		//More string.h functions, 19th May, 2019 
		case XLEN: FFCore.do_xlen(false); break;

		case XTOI: FFCore.do_xtoi(false); break;

		case ILEN: FFCore.do_ilen(false); break;

		case ATOI: FFCore.do_atoi(false); break;

		case ATOL: FFCore.do_atol(false); break;

		case STRCSPN: FFCore.do_strcspn(); break;

		case STRSTR: FFCore.do_strstr(); break;

		case XTOA: FFCore.do_xtoa(); break;

		case ITOA: FFCore.do_itoa(); break;

		case ITOACAT: FFCore.do_itoacat(); break;

		case STRCAT: FFCore.do_strcat(); break;

		case STRSPN: FFCore.do_strspn(); break;

		case STRCHR: FFCore.do_strchr(); break;

		case STRRCHR: FFCore.do_strrchr(); break;

		case XLEN2: FFCore.do_xlen2(); break;

		case XTOI2: FFCore.do_xtoi2(); break;

		case ILEN2: FFCore.do_ilen2(); break;

		case ATOI2: FFCore.do_atoi2(); break;

		case REMCHR2: FFCore.do_remchr2(); break;

		case UPPERTOLOWER: FFCore.do_UpperToLower(false); break;

		case LOWERTOUPPER: FFCore.do_LowerToUpper(false); break;

		case CONVERTCASE: FFCore.do_ConvertCase(false); break;

		case GETRTCTIMER:
			FFCore.getRTC();
			break;

		case TRACER:
			FFCore.do_trace(false);
			break;

		case TRACELR:
			FFCore.do_tracel(false);
			break;

		case TRACEV:
			FFCore.do_trace(true);
			break;

		case TRACE2R:
			FFCore.do_tracebool(false);
			break;

		case TRACE2V:
			FFCore.do_tracebool(true);
			break;

		case TRACE3:
			FFCore.do_tracenl();
			break;

		case TRACE4:
			FFCore.do_cleartrace();
			break;

		case TRACE5:
			FFCore.do_tracetobase();
			break;

		case TRACE6:
			FFCore.do_tracestring();
			break;

		case PRINTFV:
			FFCore.do_printf(true, false);
			break;

		case SPRINTFV:
			do_sprintf(true, false);
			break;

		case PRINTFVARG:
			FFCore.do_printf(true, true);
			break;

		case SPRINTFVARG:
			do_sprintf(true, true);
			break;

		case PRINTFA:
			FFCore.do_printfarr();
			break;

		case SPRINTFA:
			do_sprintfarr();
			break;

		case COPYTILEVV:
			do_copytile(true, true);
			break;

		case COPYTILEVR:
			do_copytile(true, false);
			break;

		case COPYTILERV:
			do_copytile(false, true);
			break;

		case COPYTILERR:
			do_copytile(false, false);
			break;

		case SWAPTILEVV:
			do_swaptile(true, true);
			break;

		case SWAPTILEVR:
			do_swaptile(true, false);
			break;

		case SWAPTILERV:
			do_swaptile(false, true);
			break;

		case SWAPTILERR:
			do_swaptile(false, false);
			break;

		case CLEARTILEV:
			do_cleartile(true);
			break;

		case CLEARTILER:
			do_cleartile(false);
			break;

		case OVERLAYTILEVV:
			do_overlaytile(true, true);
			break;

		case OVERLAYTILEVR:
			do_overlaytile(true, false);
			break;

		case OVERLAYTILERV:
			do_overlaytile(false, true);
			break;

		case OVERLAYTILERR:
			do_overlaytile(false, false);
			break;

		case FLIPROTTILEVV:
			do_fliprotatetile(true, true);
			break;

		case FLIPROTTILEVR:
			do_fliprotatetile(true, false);
			break;

		case FLIPROTTILERV:
			do_fliprotatetile(false, true);
			break;

		case FLIPROTTILERR:
			do_fliprotatetile(false, false);
			break;

		case SHIFTTILEVV:
			do_shifttile(true, true);
			break;

		case SHIFTTILEVR:
			do_shifttile(true, false);
			break;

		case SHIFTTILERV:
			do_shifttile(false, true);
			break;

		case SHIFTTILERR:
			do_shifttile(false, false);
			break;

		default: return std::nullopt;
	}

	return RUNSCRIPT_OK;
}
