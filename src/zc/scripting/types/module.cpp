#include "zc/scripting/types/module.h"

#include "components/zasm/defines.h"
#include "zc/ffscript.h"
#include "zc/scripting/common.h"
#include "zinfo.h"

#include <optional>

extern int32_t sarg1;
extern int32_t sarg2;

std::optional<int32_t> module_run_command(word command)
{
	switch (command)
	{
		//Module
		case MODULEGETIC:
		{
			int32_t buf_pointer = SH::get_arg(sarg1, false);
			int32_t element = SH::get_arg(sarg2, false) / 10000;
			
			if ( ((unsigned)element) > 511 )
			{
				Z_scripterrlog("Illegal itemclass supplied to ZInfo->GetItemClass().\nLegal values are 1 to 511.\n");
			}
			else
			{
				char buffer[256] = {0};
				strcpy(buffer,ZI.getItemClassName(element));
				buffer[255] = '\0';
				ArrayH::setArray(buf_pointer, buffer);
			}
		
			break;
		}

		default: return std::nullopt;
	}

	return RUNSCRIPT_OK;
}
