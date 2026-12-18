#include "zc/scripting/types/subscreenpage.h"

#include "base/check.h"
#include "components/zasm/defines.h"
#include "core/zdefs.h"
#include "zc/ffscript.h"
#include "zc/scripting/arrays.h"
#include "zc/scripting/common.h"
#include "zc/scripting/zasm_check.h"

#include <optional>

extern refInfo *ri;
extern int32_t sarg1;
extern int32_t sarg2;
extern int32_t sarg3;

int32_t subscreenpage_get_register(int32_t reg)
{
	int32_t ret = 0;

	switch (reg)
	{
		case SUBPGCURSORPOS: 
		{
			if(SubscrPage* pg = checkSubPage(GET_REF(subscreenpageref)))
				ret = pg->cursor_pos * 10000;
			break;
		}
		case SUBPGINDEX: 
		{
			if(SubscrPage* pg = checkSubPage(GET_REF(subscreenpageref)))
				ret = pg->getIndex() * 10000;
			break;
		}
		case SUBPGNUMWIDG: 
		{
			if(SubscrPage* pg = checkSubPage(GET_REF(subscreenpageref)))
				ret = pg->size() * 10000;
			break;
		}
		case SUBPGSUBDATA:
		{
			if(checkSubPage(GET_REF(subscreenpageref)))
			{
				auto [sub,ty,_pgid,_ind] = from_subref(GET_REF(subscreenpageref));
				ret = get_subref(sub,ty,0,0);
			}
			break;
		}

		default:
			ZASM_NOTREACHED();
	}

	return ret;
}

void subscreenpage_set_register(int32_t reg, int32_t value)
{
	switch (reg)
	{
		case SUBPGCURSORPOS:
		{
			if(SubscrPage* pg = checkSubPage(GET_REF(subscreenpageref)))
				pg->cursor_pos = vbound(value/10000,0,255);
			break;
		}
		case SUBPGINDEX: break; //READ-ONLY
		case SUBPGNUMWIDG: break; //READ-ONLY
		case SUBPGSUBDATA: break; //READ-ONLY

		default:
			ZASM_NOTREACHED();
	}
}

// subscreenpage arrays.

static ArrayRegistrar SUBPGWIDGETS_registrar(SUBPGWIDGETS, []{
	static ScriptingArray_GlobalComputed<int> impl(
		[](int ref){
			if (SubscrPage* pg = checkSubPage(ref))
				return (int)pg->size();
			return 0;
		},
		[](int ref, int index){
			if (checkSubPage(ref))
			{
				auto [sb, ty, pg, _ind] = from_subref(ref);
				return (int)get_subref(sb, ty, pg, index);
			}

			return 0;
		},
		[](int, int, int){ return false; }
	);
	impl.setMul10000(false);
	impl.setReadOnly();
	return &impl;
}());

std::optional<int32_t> subscreenpage_run_command(word command)
{
	switch (command)
	{
		case SUBPAGE_SWAP_WIDG:
		{
			ri->subscreenpageref() = SH::read_stack(ri->sp+2);
			if(SubscrPage* pg = checkSubPage(GET_REF(subscreenpageref)))
			{
				int p1 = SH::read_stack(ri->sp+1) / 10000;
				int p2 = SH::read_stack(ri->sp+0) / 10000;
				if(unsigned(p1) >= pg->size())
					Z_scripterrlog("Invalid first widget index '%d' passed to subscreenpage->SwapWidgets()\n", p1);
				else if(unsigned(p2) >= pg->size())
					Z_scripterrlog("Invalid second widget index '%d' passed to subscreenpage->SwapWidgets()\n", p2);
				else pg->swap_widg(p1,p2);
			}
			break;
		}

		case SUBPAGE_FIND_WIDGET:
		{
			SET_D(rEXP1, 0);

			ri->subscreenpageref() = SH::read_stack(ri->sp+1);
			if(SubscrPage* pg = checkSubPage(GET_REF(subscreenpageref), {sstACTIVE, sstMAP}))
			{
				int cursorpos = SH::read_stack(ri->sp+0) / 10000;
				if(auto* widg = pg->get_widg_pos(cursorpos,false))
				{
					auto q = pg->widget_index(widg);
					if(q > -1)
					{
						auto [sub,ty,pgid,_ind] = from_subref(GET_REF(subscreenpageref));
						SET_D(rEXP1, get_subref(sub,ty,pgid,q));
					}
				}
			}
			break;
		}

		case SUBPAGE_FIND_WIDGET_BY_LABEL:
		{
			SET_D(rEXP1, 0);

			ri->subscreenpageref() = SH::read_stack(ri->sp+1);
			if(SubscrPage* pg = checkSubPage(GET_REF(subscreenpageref)))
			{
				int aptr = SH::read_stack(ri->sp+0);
				std::string lbl;
				ArrayH::getString(aptr, lbl);
				if(lbl.size())
				{
					auto q = pg->find_label_index(lbl);
					if(q > -1)
					{
						auto [sub,ty,pgid,_ind] = from_subref(GET_REF(subscreenpageref));
						SET_D(rEXP1, get_subref(sub,ty,pgid,q));
					}
				}
			}
			break;
		}

		case SUBPAGE_MOVE_SEL:
		{
			#define SUBSEL_FLAG_NO_NONEQUIP 0x01
			#define SUBSEL_FLAG_NEED_ITEM 0x02

			SET_D(rEXP1, 0);

			ri->subscreenpageref() = SH::read_stack(ri->sp+3);
			if(SubscrPage* pg = checkSubPage(GET_REF(subscreenpageref)))
			{
				int flags = SH::read_stack(ri->sp+0) / 10000;
				int dir = SH::read_stack(ri->sp+1) / 10000;
				int pos = SH::read_stack(ri->sp+2) / 10000;
				switch(dir)
				{
					case up:
						dir = SEL_UP;
						break;
					case down:
						dir = SEL_DOWN;
						break;
					case left:
						dir = SEL_LEFT;
						break;
					case right: default:
						dir = SEL_RIGHT;
						break;
				}
				
				auto newpos = pg->movepos_legacy(dir, (pos<<8)|pg->getIndex(),
					255, 255, 255, flags&SUBSEL_FLAG_NO_NONEQUIP,
					flags&SUBSEL_FLAG_NEED_ITEM, true) >> 8;
				SET_D(rEXP1, 10000*newpos);
			}
			break;
		}

		case SUBPAGE_NEW_WIDG:
		{
			SET_D(rEXP1, 0);

			ri->subscreenpageref() = SH::read_stack(ri->sp+1);
			if(SubscrPage* pg = checkSubPage(GET_REF(subscreenpageref)))
			{
				if(pg->size() == 0x2000)
					break; //Page is full!
				int ty = SH::read_stack(ri->sp+0) / 10000;
				if(auto* widg = SubscrWidget::newType(ty))
				{
					widg->posflags = sspUP | sspDOWN | sspSCROLLING;
					widg->w = 1;
					widg->h = 1;
					pg->push_back(widg);
					auto [sub,ty,pgid,_ind] = from_subref(GET_REF(subscreenpageref));
					SET_D(rEXP1, get_subref(sub,ty,pgid,pg->size()-1));
				}
				else Z_scripterrlog("Invalid type %d passed to subscreenpage->CreateWidget()\n",ty);
			}
			break;
		}

		case SUBPAGE_DELETE:
		{
			if(SubscrPage* pg = checkSubPage(GET_REF(subscreenpageref)))
			{
				auto [sub,_ty] = load_subdata(GET_REF(subscreenpageref));
				sub->delete_page(pg->getIndex());
			}
			break;
		}

		default: return std::nullopt;
	}

	return RUNSCRIPT_OK;
}
