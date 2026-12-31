#include "zc/scripting/types/portal.h"

#include "base/check.h"
#include "components/zasm/defines.h"
#include "core/zdefs.h"
#include "sprite.h"
#include "zc/ffscript.h"
#include "zc/scripting/common.h"
#include "zc/scripting/types/savedportal.h"
#include "zc/scripting/zasm_check.h"

#include <optional>

extern refInfo *ri;
extern int32_t sarg1;
extern int32_t sarg2;
extern int32_t sarg3;

portal* checkPortal(int32_t ref, bool skiperr)
{
	// What the mirror portal's pointer used to be. Saved script variables may still hold it.
	if(ref == -1)
		return &mirror_portal;

	portal* p = dynamic_cast<portal*>(sprite::getByUID(ref));
	if(!p)
	{
		if(!skiperr)
			scripting_log_error_with_context("Invalid portal pointer: {}", ref);
		return nullptr;
	}
	return p;
}

int32_t portal_get_register(int32_t reg)
{
	int32_t ret = 0;
	portal* p = checkPortal(GET_REF(portalref));

	switch (reg)
	{
		case PORTALACLK:
		{
			ret = -10000;
			if (p)
				ret = p->aclk*10000;
			break;
		}
		case PORTALAFRM:
		{
			ret = -10000;
			if (p)
				ret = p->aframe*10000;
			break;
		}
		case PORTALASPD:
		{
			ret = -10000;
			if (p)
				ret = p->aspd*10000;
			break;
		}
		case PORTALCLOSEDIS:
		{
			ret = 0;
			if (p)
				ret = p->prox_active ? 0 : 10000; //Inverted
			break;
		}
		case PORTALDMAP:
		{
			ret = -10000;
			if (p)
				ret = p->destdmap*10000;
			break;
		}
		case PORTALFRAMES:
		{
			ret = -10000;
			if (p)
				ret = p->frames*10000;
			break;
		}
		case PORTALOTILE:
		{
			ret = -10000;
			if (p)
				ret = p->o_tile*10000;
			break;
		}
		case PORTALSAVED:
		{
			ret = 0;
			if (p)
				ret = p->saved_data;
			break;
		}
		case PORTALSCREEN:
		{
			ret = -10000;
			if (p)
				ret = p->destscr*10000;
			break;
		}
		case PORTALWARPSFX:
		{
			ret = 0;
			if (p)
				ret = p->wsfx * 10000;
			break;
		}
		case PORTALWARPVFX:
		{
			ret = 0;
			if (p)
				ret = p->weffect * 10000;
			break;
		}
		case PORTALX:
		{
			ret = -10000;
			if (p)
				ret = p->x.getZLong();
			break;
		}
		case PORTALY:
		{
			ret = -10000;
			if (p)
				ret = p->y.getZLong();
			break;
		}

		default:
			ZASM_NOTREACHED();
	}

	return ret;
}

void portal_set_register(int32_t reg, int32_t value)
{
	switch (reg)
	{
		case PORTALACLK:
		{
			if(portal* p = checkPortal(GET_REF(portalref)))
				p->aclk = vbound(value/10000, 0, 9999);
			break;
		}
		case PORTALAFRM:
		{
			if(portal* p = checkPortal(GET_REF(portalref)))
				p->aframe = vbound(value/10000, 0, 9999);
			break;
		}
		case PORTALASPD:
		{
			if(portal* p = checkPortal(GET_REF(portalref)))
				p->aspd = vbound(value/10000, 0, 9999);
			break;
		}
		case PORTALCLOSEDIS:
		{
			if(portal* p = checkPortal(GET_REF(portalref)))
				p->prox_active = value==0; //Inverted
			break;
		}
		case PORTALDMAP:
		{
			if(portal* p = checkPortal(GET_REF(portalref)))
				p->destdmap = vbound(value/10000,-1,MAXDMAPS-1);
			break;
		}
		case PORTALFRAMES:
		{
			if(portal* p = checkPortal(GET_REF(portalref)))
				p->frames = vbound(value/10000, 0, 9999);
			break;
		}
		case PORTALOTILE:
		{
			if(portal* p = checkPortal(GET_REF(portalref)))
				p->o_tile = vbound(value/10000, 0, NEWMAXTILES-1);
			break;
		}
		case PORTALSAVED:
		{
			if(value < 0) break;
			if(portal* p = checkPortal(GET_REF(portalref)))
			{
				// The mirror's portal and saved portal only go with each other.
				if(p == &mirror_portal) break;
				if(!value)
					p->saved_data = 0;
				else if(savedportal* sp = checkSavedPortal(value))
					p->saved_data = sp->getUID();
			}
			break;
		}
		case PORTALSCREEN:
		{
			if(portal* p = checkPortal(GET_REF(portalref)))
				p->destscr = vbound(value/10000,0,255);
			break;
		}
		case PORTALWARPSFX:
		{
			if(portal* p = checkPortal(GET_REF(portalref)))
				p->wsfx = vbound(value/10000,0,255);
			break;
		}
		case PORTALWARPVFX:
		{
			if(portal* p = checkPortal(GET_REF(portalref)))
				p->weffect = vbound(value/10000,0,255);
			break;
		}
		case PORTALX:
		{
			if(portal* p = checkPortal(GET_REF(portalref)))
				p->x = zslongToFix(value);
			break;
		}
		case PORTALY:
		{
			if(portal* p = checkPortal(GET_REF(portalref)))
				p->y = zslongToFix(value);
			break;
		}

		default:
			ZASM_NOTREACHED();
	}
}

static void do_portalusesprite()
{
	int32_t ID = get_register(sarg1) / 10000;
	
	if(BC::checkWeaponMiscSprite(ID) != SH::_NoError)
		return;
	
	if(portal* p = checkPortal(GET_REF(portalref)))
		p->LOADGFX(ID);
}

std::optional<int32_t> portal_run_command(word command)
{
	switch (command)
	{
		case PORTALREMOVE:
		{
			if(portal* p = checkPortal(GET_REF(portalref), true))
			{
				if(p == &mirror_portal)
					p->clear();
				else
				{
					auto id = portals.find(p);
					if(id > -1)
						portals.del(id,true);
				}
			}
			break;
		}

		case PORTALUSESPRITE:
			do_portalusesprite();
			break;

		default: return std::nullopt;
	}

	return RUNSCRIPT_OK;
}
