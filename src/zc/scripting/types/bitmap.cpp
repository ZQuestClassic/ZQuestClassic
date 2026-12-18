#include "zc/scripting/types/bitmap.h"

#include "base/check.h"
#include "base/general.h"
#include "components/zasm/defines.h"
#include "core/qrs.h"
#include "core/zdefs.h"
#include "zc/scripting/common.h"
#include "zc/scripting/script_object.h"
#include "zc/scripting/zasm_check.h"

#include <cstdint>
#include <optional>

extern refInfo *ri;
extern int32_t sarg1;
extern int32_t sarg2;
extern int32_t sarg3;

void scripting_log_error_with_context(std::string text);

UserDataContainer<user_bitmap, MAX_USER_BITMAPS> user_bitmaps = {script_object_type::bitmap, "bitmap"};

user_bitmap* checkBitmap(int32_t ref)
{
	return user_bitmaps.check(ref);
}

user_bitmap* checkBitmap(int32_t ref, bool req_valid, bool skipError)
{
	switch (ref - 10)
	{
		case rtSCREEN:
		case rtBMP0:
		case rtBMP1:
		case rtBMP2:
		case rtBMP3:
		case rtBMP4:
		case rtBMP5:
		case rtBMP6:
			zprint2("Internal error: 'checkBitmap()' recieved ref pointing to system bitmap!\n");
			zprint2("Please report this as a bug!\n");

			if(skipError) return NULL;

			scripting_log_error_with_context("Tried to reference a non-existent bitmap with UID = {}", ref);
			return NULL;

		default:
		{
			user_bitmap* b = user_bitmaps.check(ref, skipError);
			if (req_valid && (!b || !b->u_bmp))
			{
				if (skipError) return NULL;

				scripting_log_error_with_context("Tried to reference an invalid user bitmap with UID = {}.", ref);
				Z_scripterrlog("Did you forget to create the bitmap with `new bitmap()` or `->Create()`?.\n");
				return NULL;
			}
			return b;
		}
	}
}

int32_t bitmap_get_register(int32_t reg)
{
	int32_t ret = 0;

	switch (reg)
	{
		case BITMAPHEIGHT:
		{
			if (auto bmp = user_bitmaps.check(GET_REF(bitmapref)); bmp && bmp->u_bmp)
			{
				ret = bmp->height * 10000;
			}
			else
			{
				ret = -10000;
			}
			break;
		}
		case BITMAPWIDTH:
		{
			if (auto bmp = user_bitmaps.check(GET_REF(bitmapref)); bmp && bmp->u_bmp)
			{
				ret = bmp->width * 10000;
			}
			else
			{
				ret = -10000;
			}
			break;
		}
		case CREATEBITMAP:
		{
			ret=FFCore.do_create_bitmap();
			break;
		}

		default:
			ZASM_NOTREACHED();
	}

	return ret;
}

void bitmap_set_register([[maybe_unused]] int32_t reg, [[maybe_unused]] int32_t value)
{
	ZASM_NOTREACHED();
}

std::optional<int32_t> bitmap_run_command(word command)
{
	extern ScriptType curScriptType;
	extern int32_t curScriptIndex;

	ScriptType type = curScriptType;
	int32_t i = curScriptIndex;

	switch (command)
	{
		case ISVALIDBITMAP:
			FFCore.do_isvalidbitmap();
			break;

		case ISALLOCATEDBITMAP:
			FFCore.do_isallocatedbitmap();
			break;

		case GRAPHICSGETPIXEL:
			FFCore.do_graphics_getpixel();
			break;

		case GRAPHICSCOUNTCOLOR:
			FFCore.do_bmpcollision();
			break;

		case BMPRECTR:	
		case BMPCIRCLER:
		case BMPARCR:
		case BMPELLIPSER:
		case BMPLINER:
		case BMPSPLINER:
		case BMPPUTPIXELR:
		case BMPDRAWTILER:
		case BMPDRAWMINITILE:
		case BMPDRAWTILECLOAKEDR:
		case BMPDRAWCOMBOR:
		case BMPDRAWCOMBOCLOAKEDR:
		case BMPFASTTILER:
		case BMPFASTCOMBOR:
		case BMPDRAWCHARR:
		case BMPDRAWINTR:
		case BMPDRAWSTRINGR:
		case BMPQUADR:
		case BMPQUAD3DR:
		case BMPTRIANGLER:
		case BMPTRIANGLE3DR:
		case BMPPOLYGONR:
		case BMPDRAWLAYERR: 
		case BMPDRAWLAYERSOLIDR: 
		case BMPDRAWLAYERCFLAGR: 
		case BMPDRAWLAYERCTYPER: 
		case BMPDRAWLAYERCIFLAGR: 
		case BMPDRAWLAYERSOLIDITYR: 
		case BMPDRAWSCREENR:
		case BMPDRAWSCREENSOLIDR:
		case BMPDRAWSCREENSOLID2R:
		case BMPDRAWSCREENCOMBOFR:
		case BMPDRAWSCREENCOMBOIR:
		case BMPDRAWSCREENCOMBOTR:
		case BMPBLIT:
		case BMPBLITTO:
		case BMPTILEBLIT:
		case BMPCOMBOBLIT:
		case BMPMODE7:
		case WRITEBITMAP:
		case CLEARBITMAP:
		case BITMAPCLEARTOCOLOR:
		case BMPFRAMER:
		case BMPWRITETILE:
		case BMPDITHER:
		case BMPREPLCOLOR:
		case BMPSHIFTCOLOR:
		case BMPMASKDRAW:
		case BMPMASKDRAW2:
		case BMPMASKDRAW3:
		case BMPMASKBLIT:
		case BMPMASKBLIT2:
		case BMPMASKBLIT3:
		case BMPDRAWMAPDATA:
			do_drawing_command(command, false);
			break;

		case READBITMAP:
		{
			uint32_t bitref = SH::read_stack(ri->sp+2);
			SET_D(rEXP2, bitref);
			if(checkBitmap(bitref,false,true))
				do_drawing_command(command, false);
			else //If the pointer isn't allocated, attempt to allocate it first
			{
				bitref = FFCore.get_free_bitmap();
				SET_D(rEXP2, bitref); //Return to ptr
				if(bitref) SH::write_stack(ri->sp+2,bitref); //Write the ref, for the drawing command to read
				else break; //No ref allocated; don't enqueue the drawing command.
				do_drawing_command(command, false);
			}
			break;
		}

		case REGENERATEBITMAP:
		{
			int ref = SH::read_stack(ri->sp+3);
			SET_D(rEXP2, ref);
			if(checkBitmap(ref,false,true))
				do_drawing_command(command, false);
			else //If the pointer isn't allocated
			{
				int32_t w = SH::read_stack(ri->sp) / 10000;
				int32_t h = SH::read_stack(ri->sp+1) / 10000;
				if ( get_qr(qr_OLDCREATEBITMAP_ARGS) )
				{
					//flip height and width
					h = h ^ w;
					w = h ^ w; 
					h = h ^ w;
				}
				
				SET_D(rEXP2, FFCore.create_user_bitmap_ex(h,w)); //Return to ptr
			}
			break;
		}

		case BITMAPFREE:
		{
			FFCore.do_deallocate_bitmap();
			break;
		}

		case BITMAPOWN:
		{
			if(FFCore.isSystemBitref(GET_REF(bitmapref)))
				break; //Don't attempt to own system bitmaps!

			if (auto bitmap = checkBitmap(GET_REF(bitmapref), false))
				own_script_object(bitmap, type, i);
			break;
		}

		default: return std::nullopt;
	}

	return RUNSCRIPT_OK;
}
