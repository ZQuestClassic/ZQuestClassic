#include "zc/scripting/types/text.h"

#include "components/zasm/defines.h"
#include "zc/ffscript.h"
#include "zc/scripting/arrays.h"
#include "zc/scripting/types/messagedata.h"

#include <optional>

extern int32_t sarg1;
extern int32_t sarg2;

///----------------------------------------------------------------------------------------------------//
//Text ptr functions
static void do_fontheight()
{
	int32_t font = get_register(sarg1)/10000;
	SET_D(rEXP1, text_height(get_zc_font(font))*10000);
}

static void do_strwidth()
{
	int32_t strptr = get_register(sarg1);
	int32_t font = get_register(sarg2)/10000;
	string the_string;
	ArrayH::getString(strptr, the_string, 512);
	SET_D(rEXP1, text_length(get_zc_font(font), the_string.c_str())*10000);
}

static void do_charwidth()
{
	char chr = get_register(sarg1)/10000;
	int32_t font = get_register(sarg2)/10000;
	char *cstr = new char[2];
	cstr[0] = chr;
	cstr[1] = '\0';
	SET_D(rEXP1, text_length(get_zc_font(font), cstr)*10000);
	delete[] cstr;
}

std::optional<int32_t> text_run_command(word command)
{
	switch (command)
	{
		//Text ptr functions
		case FONTHEIGHTR:
			do_fontheight();
			break;

		case STRINGWIDTHR:
			do_strwidth();
			break;

		case CHARWIDTHR:
			do_charwidth();
			break;

		case MESSAGEWIDTHR:
			SET_D(rEXP1, 10000* do_msgwidth(get_register(sarg1)/10000));
			break;

		case MESSAGEHEIGHTR:
			SET_D(rEXP1, 10000* do_msgheight(get_register(sarg1)/10000));
			break;

		default: return std::nullopt;
	}

	return RUNSCRIPT_OK;
}
