#include "zc/scripting/types/randgen.h"

#include "components/zasm/defines.h"
#include "zc/ffscript.h"
#include "zc/scripting/script_object.h"

#include <optional>

extern refInfo *ri;
extern int32_t sarg1;
extern int32_t sarg2;

std::optional<int32_t> randgen_run_command(word command)
{
	extern ScriptType curScriptType;
	extern int32_t curScriptIndex;

	ScriptType type = curScriptType;
	int32_t i = curScriptIndex;

	switch (command)
	{
		case LOADRNG: //command
			FFCore.do_loadrng(); break;

		//{ Randgen Stuff
		case RNGRAND1:
			if(user_rng* r = checkRNG(GET_REF(rngref)))
			{
				SET_D(rEXP1, r->rand(214748, -214748)*10000L);
			}
			else SET_D(rEXP1, -10000L);
			break;

		case RNGRAND2:
			if(user_rng* r = checkRNG(GET_REF(rngref)))
			{
				set_register(sarg1,r->rand(get_register(sarg1)/10000L)*10000L);
			}
			else set_register(sarg1,-10000L);
			break;

		case RNGRAND3:
			if(user_rng* r = checkRNG(GET_REF(rngref)))
			{
				set_register(sarg1,r->rand(get_register(sarg1)/10000L, get_register(sarg2)/10000L)* 10000L);
			}
			else set_register(sarg1,-10000L);
			break;

		case RNGLRAND1:
			if(user_rng* r = checkRNG(GET_REF(rngref)))
			{
				SET_D(rEXP1, r->rand());
			}
			else SET_D(rEXP1, -10000L);
			break;

		case RNGLRAND2:
			if(user_rng* r = checkRNG(GET_REF(rngref)))
			{
				SET_D(rEXP1, r->rand(get_register(sarg1)));
			}
			else SET_D(rEXP1, -10000L);
			break;

		case RNGLRAND3:
			if(user_rng* r = checkRNG(GET_REF(rngref)))
			{
				SET_D(rEXP1, r->rand(get_register(sarg1), get_register(sarg2)));
			}
			else SET_D(rEXP1, -10000L);
			break;

		case RNGSEED:
			if(user_rng* r = checkRNG(GET_REF(rngref)))
			{
				r->srand(get_register(sarg1));
			}
			break;

		case RNGRSEED:
			if(user_rng* r = checkRNG(GET_REF(rngref)))
			{
				SET_D(rEXP1, r->srand());
			}
			else SET_D(rEXP1, -10000);
			break;

		case RNGFREE:
			if(user_rng* r = checkRNG(GET_REF(rngref), true))
			{
				free_script_object(r->id);
			}
			break;

		case RNGOWN:
			if(user_rng* r = checkRNG(GET_REF(rngref), false))
			{
				own_script_object(r, type, i);
			}
			break;

		default: return std::nullopt;
	}

	return RUNSCRIPT_OK;
}
