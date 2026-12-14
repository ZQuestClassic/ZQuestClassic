#include "zc/scripting/types/spritedata.h"

#include "base/check.h"
#include "components/zasm/defines.h"
#include "zc/ffscript.h"
#include "zc/scripting/arrays.h"
#include "zc/scripting/zasm_check.h"

extern refInfo *ri;
extern int32_t sarg1;
extern int32_t sarg2;
extern int32_t sarg3;

int32_t spritedata_get_register(int32_t reg)
{
	int32_t ret = 0;

	#define GET_SPRITEDATA_VAR_INT(member) \
	{ \
		if (auto sd = checkSpriteData(GET_REF(spritedataref))) \
			ret = sd->member * 10000; \
		else \
			ret = -10000; \
	}

	switch (reg)
	{
		case SPRITEDATACSETS:
		{
			if (auto sd = checkSpriteData(GET_REF(spritedataref)); !sd)
				ret = -10000;
			else
				ret = ((sd->csets & 0xF) * 10000);
			break;
		}
		case SPRITEDATAFLCSET:
		{
			if (auto sd = checkSpriteData(GET_REF(spritedataref)); !sd)
				ret = -10000;
			else
				ret = (((sd->csets & 0xF0)>>4) * 10000);
			break;
		}
		case SPRITEDATAFRAMES: GET_SPRITEDATA_VAR_INT(frames) break;
		case SPRITEDATAID:
		{
			if(unsigned(GET_REF(spritedataref)) > (MAXSPRITES-1) )
			{
				ret = -10000;
				Z_scripterrlog("Invalid Sprite ID passed to spritedata->ID: %d\n", GET_REF(spritedataref));
				break;
			}
			ret = ri->spritedataref()*10000;
			break;
		}

		case SPRITEDATAMISC: GET_SPRITEDATA_VAR_INT(misc) break;
		case SPRITEDATASPEED: GET_SPRITEDATA_VAR_INT(speed) break;
		case SPRITEDATATILE: GET_SPRITEDATA_VAR_INT(tile) break;
		case SPRITEDATATYPE: GET_SPRITEDATA_VAR_INT(type) break;

		default:
			ZASM_NOTREACHED();
	}

	return ret;
}

void spritedata_set_register(int32_t reg, int32_t value)
{
	#define	SET_SPRITEDATA_VAR(member, max) \
	{ \
		if (auto sd = checkSpriteData(GET_REF(spritedataref))) \
			sd->member = vbound((value / 10000), 0, max); \
	} \

	switch (reg)
	{
		case SPRITEDATACSETS:
		{
			if (auto sd = checkSpriteData(GET_REF(spritedataref)))
			{
				sd->csets &= 0xF0;
				sd->csets |= vbound((value / 10000),0,15);
			}
			break;
		}
		case SPRITEDATAFLCSET:
		{
			if (auto sd = checkSpriteData(GET_REF(spritedataref)))
			{
				sd->csets &= 0x0F;
				sd->csets |= vbound((value / 10000),0,15)<<4;
			}
			break;
		}
		case SPRITEDATAFRAMES: SET_SPRITEDATA_VAR(frames, 255); break;
		case SPRITEDATAMISC: SET_SPRITEDATA_VAR(misc, 255); break;
		case SPRITEDATASPEED: SET_SPRITEDATA_VAR(speed, 255); break;
		case SPRITEDATATILE: SET_SPRITEDATA_VAR(tile, NEWMAXTILES-1); break;
		case SPRITEDATATYPE: SET_SPRITEDATA_VAR(type, 255); break;

		default:
			ZASM_NOTREACHED();
	}
}

// spritedata arrays.

static ArrayRegistrar SPRITEDATAFLAGS_registrar(SPRITEDATAFLAGS, []{
	// WF_AUTOFLASH through WF_BEHIND.
	static ScriptingArray_ObjectMemberBitwiseFlags<sprite_data, &sprite_data::misc, 5> impl;
	impl.setMul10000(true);
	return &impl;
}());
