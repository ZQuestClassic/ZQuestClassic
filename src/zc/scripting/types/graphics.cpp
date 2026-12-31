#include "zc/scripting/types/graphics.h"

#include "base/check.h"
#include "components/zasm/defines.h"
#include "zc/ffscript.h"
#include "zc/scripting/arrays.h"
#include "zc/scripting/common.h"
#include "zc/scripting/zasm_check.h"

#include <optional>

extern refInfo *ri;
extern int32_t sarg1;
extern int32_t sarg2;
extern int32_t sarg3;

int32_t graphics_get_register(int32_t reg)
{
	int32_t ret = 0;

	switch (reg)
	{
		case MAXDRAWS:
			ret = MAX_SCRIPT_DRAWING_COMMANDS * 10000;
			break;
		case NUMDRAWS:
			ret = script_drawing_commands.Count() * 10000;
			//ret = FFCore.numscriptdraws * 10000; // This isn't updated until end of frame, making it useless!
			break;
		case GRAPHICS_SPRITE_LAYER_TARGET:
		{
			ret = ri->sprite_draw_target_ref;
			break;
		}

		default:
			ZASM_NOTREACHED();
	}

	return ret;
}

void graphics_set_register(int32_t reg, int32_t value)
{
	switch (reg)
	{
		case MAXDRAWS: break;
		case NUMDRAWS: break;
		case GRAPHICS_SPRITE_LAYER_TARGET:
		{
			ri->sprite_draw_target_ref = value;
			break;
		}

		default:
			ZASM_NOTREACHED();
	}
}

// Graphics arrays.

static ArrayRegistrar IS8BITTILE_registrar(IS8BITTILE, []{
	static ScriptingArray_GlobalComputed<bool> impl(
		[](int) { return NEWMAXTILES; },
		[](int, int index) -> bool {
			return FFCore.Is8BitTile(index);
		},
		[](int, int, bool) {
			return false;
		}
	);
	impl.setMul10000(true);
	impl.setReadOnly();
	return &impl;
}());

static ArrayRegistrar ISBLANKTILE_registrar(ISBLANKTILE, []{
	static ScriptingArray_GlobalComputed<bool> impl(
		[](int) { return NEWMAXTILES; },
		[](int, int index) -> bool {
			return FFCore.IsBlankTile(index);
		},
		[](int, int, bool) {
			return false;
		}
	);
	impl.setMul10000(true);
	impl.setReadOnly();
	return &impl;
}());

static void do_settilepixel()
{
	int32_t tile = SH::read_stack(ri->sp + 3) / 10000;
	int32_t x = SH::read_stack(ri->sp + 2) / 10000;
	int32_t y = SH::read_stack(ri->sp + 1) / 10000;
	int32_t val = SH::read_stack(ri->sp + 0) / 10000;
	
	if(BC::checkTile(tile) != SH::_NoError)
		return;
		
	x = vbound(x, 0, 15);
	y = vbound(y, 0, 15);
	unpack_tile(newtilebuf, tile, 0, false);
	if (newtilebuf[tile].format == tf4Bit)
		val &= 0xF;
	unpackbuf[y * 16 + x] = val;
	pack_tile(newtilebuf, unpackbuf, tile);
	// Drawing skips tiles marked blank, so the tile must be checked again.
	register_blank_tile(tile);
}

static void do_gettilepixel()
{
	int32_t tile = SH::read_stack(ri->sp + 3) / 10000;
	int32_t x = SH::read_stack(ri->sp + 2) / 10000;
	int32_t y = SH::read_stack(ri->sp + 1) / 10000;
	int32_t cs = SH::read_stack(ri->sp + 0) / 10000;

	if(BC::checkTile(tile) != SH::_NoError)
		return;
		
	x = vbound(x, 0, 15);
	y = vbound(y, 0, 15);
	unpack_tile(newtilebuf, tile, 0, false);
	int32_t csoffs = newtilebuf[tile].format == tf8Bit ? 0 : cs * 16;
	SET_D(rEXP1, 10000 * (unpackbuf[y * 16 + x] + csoffs));
}

std::optional<int32_t> graphics_run_command(word command)
{
	switch (command)
	{
		//Zap and Wavy Effects
		case FXWAVYR:
			FFCore.do_fx_wavy(false);
			break;

		case FXZAPR:
			FFCore.do_fx_zap(false);
			break;

		//Zap and Wavy Effects
		case FXWAVYV:
			FFCore.do_fx_wavy(true);
			break;

		case FXZAPV:
			FFCore.do_fx_zap(true);
			break;

		case GREYSCALER:
			FFCore.do_greyscale(false);
			break;

		case GREYSCALEV:
			FFCore.do_greyscale(true);
			break;

		case MONOCHROMER:
			FFCore.do_monochromatic(false);
			break;

		case MONOCHROMEV:
			FFCore.do_monochromatic(true);
			break;

		case MIXCLR:
			FFCore.do_mix_clr(); break;

		case CREATERGBHEX:
			FFCore.do_create_rgb_hex(); break;

		case CREATERGB:
			FFCore.do_create_rgb(); break;

		case CONVERTFROMRGB:
			FFCore.do_convert_from_rgb(); break;

		case CONVERTTORGB:
			FFCore.do_convert_to_rgb(); break;

		case GETTILEPIXEL:
			do_gettilepixel();
			break;

		case SETTILEPIXEL:
			do_settilepixel();
			break;

		case TINT:
		{
			FFCore.Tint();
			break;
		}

		case CLEARTINT:
		{
			FFCore.clearTint();
			break;
		}

		case MONOHUE:
		{
			FFCore.gfxmonohue();
			break;
		}

		default: return std::nullopt;
	}

	return RUNSCRIPT_OK;
}
