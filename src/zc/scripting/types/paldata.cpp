#include "zc/scripting/types/paldata.h"

#include "components/zasm/defines.h"
#include "zc/ffscript.h"
#include "zc/scripting/arrays.h"
#include "zc/scripting/script_object.h"

#include <optional>

extern refInfo *ri;

// paldata arrays.

static std::optional<int> value_transform_rgb(int value)
{
	if (value < 0 || value > scripting_max_color_val)
	{
		scripting_log_error_with_context("RGB value ({}) is out of range. RGB values range from 0 - {}.", value, scripting_max_color_val);
		return vbound(value, 0, scripting_max_color_val);
	}

	return value;
}

static ArrayRegistrar PALDATAR_registrar(PALDATAR, []{
	static ScriptingArray_ObjectComputed<user_paldata, int> impl(
		[](user_paldata*){ return PALDATA_NUM_COLORS; },
		[](user_paldata* pd, int index) -> int {
			return FFCore.do_paldata_getrgb(pd, index, 0);
		},
		[](user_paldata* pd, int index, int value){
			FFCore.do_paldata_setrgb(pd, index, value, 0);
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setValueTransform(value_transform_rgb);
	return &impl;
}());

static ArrayRegistrar PALDATAG_registrar(PALDATAG, []{
	static ScriptingArray_ObjectComputed<user_paldata, int> impl(
		[](user_paldata*){ return PALDATA_NUM_COLORS; },
		[](user_paldata* pd, int index) -> int {
			return FFCore.do_paldata_getrgb(pd, index, 1);
		},
		[](user_paldata* pd, int index, int value){
			FFCore.do_paldata_setrgb(pd, index, value, 1);
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setValueTransform(value_transform_rgb);
	return &impl;
}());

static ArrayRegistrar PALDATAB_registrar(PALDATAB, []{
	static ScriptingArray_ObjectComputed<user_paldata, int> impl(
		[](user_paldata*){ return PALDATA_NUM_COLORS; },
		[](user_paldata* pd, int index) -> int {
			return FFCore.do_paldata_getrgb(pd, index, 2);
		},
		[](user_paldata* pd, int index, int value){
			FFCore.do_paldata_setrgb(pd, index, value, 2);
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setValueTransform(value_transform_rgb);
	return &impl;
}());

static ArrayRegistrar PALDATACOLOR_registrar(PALDATACOLOR, []{
	static ScriptingArray_ObjectComputed<user_paldata, int> impl(
		[](user_paldata*){ return PALDATA_NUM_COLORS; },
		[](user_paldata* pd, int index) -> int {
			if (get_bit(pd->colors_used, index))
			{
				RGB c = pd->colors[index];
				return (c.r << 16) | (c.g << 8) | c.b;
			}
			else
			{
				return -10000; // INVALID_COLOR
			}
		},
		[](user_paldata* pd, int index, int value){
			int32_t clri = value;
			RGB c = _RGB((clri >> 16) & 0xFF, (clri >> 8) & 0xFF, clri & 0xFF);
			pd->set_color(index, c);
		}
	);
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(false);
	return &impl;
}());

std::optional<int32_t> paldata_run_command(word command)
{
	extern ScriptType curScriptType;
	extern int32_t curScriptIndex;

	ScriptType type = curScriptType;
	int32_t i = curScriptIndex;

	switch (command)
	{
		//functions
		case CREATEPALDATA:
			FFCore.do_create_paldata(); break;

		case CREATEPALDATACLR:
			FFCore.do_create_paldata_clr(); break;

		case PALDATALOADLEVEL:
			FFCore.do_paldata_load_level(); break;

		case PALDATALOADSPRITE:
			FFCore.do_paldata_load_sprite(); break;

		case PALDATALOADMAIN:
			FFCore.do_paldata_load_main(); break;

		case PALDATALOADCYCLE:
			FFCore.do_paldata_load_cycle(); break;

		case PALDATALOADBITMAP:
			FFCore.do_paldata_load_bitmap(); break;

		case PALDATAWRITELEVEL:
			FFCore.do_paldata_write_level(); break;

		case PALDATAWRITELEVELCS:
			FFCore.do_paldata_write_levelcset(); break;

		case PALDATAWRITESPRITE:
			FFCore.do_paldata_write_sprite(); break;

		case PALDATAWRITESPRITECS:
			FFCore.do_paldata_write_spritecset(); break;

		case PALDATAWRITEMAIN:
			FFCore.do_paldata_write_main(); break;

		case PALDATAWRITEMAINCS:
			FFCore.do_paldata_write_maincset(); break;

		case PALDATAWRITECYCLE:
			FFCore.do_paldata_write_cycle(); break;

		case PALDATAWRITECYCLECS:
			FFCore.do_paldata_write_cyclecset(); break;

		case PALDATAVALIDCLR:
			FFCore.do_paldata_colorvalid(); break;

		case PALDATACLEARCLR:
			FFCore.do_paldata_clearcolor(); break;

		case PALDATACLEARCSET:
			FFCore.do_paldata_clearcset(); break;

		case PALDATAMIX:
			FFCore.do_paldata_mix(); break;

		case PALDATAMIXCS:
			FFCore.do_paldata_mixcset(); break;

		case PALDATACOPY:
			FFCore.do_paldata_copy(); break;

		case PALDATACOPYCSET:
			FFCore.do_paldata_copycset(); break;

		case PALDATAFREE:
			if (user_paldata* pd = checkPalData(GET_REF(paldataref), true))
			{
				free_script_object(pd->id);
			}
			break;

		case PALDATAOWN:
			if (user_paldata* pd = checkPalData(GET_REF(paldataref), false))
			{
				own_script_object(pd, type, i);
			}
			break;

		default: return std::nullopt;
	}

	return RUNSCRIPT_OK;
}
