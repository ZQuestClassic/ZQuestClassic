#include "items.h"
#include "zc/guys.h"
#include "core/zdefs.h"
#include "core/qrs.h"
#include "core/combo.h"
#include <fmt/format.h>
#include "core/misctypes.h"
#include "zc/zscriptversion.h"

void mark_save_dirty();
bounded_vec<word, itemdata> itemsbuf = {MAXITEMS};
const itemdata nil_item = itemdata();

int32_t fairy_cnt=0;

item::~item()
{
	if (dummy)
		return;

#ifndef IS_EDITOR
	auto const& itm = get_item_data(id);
	if(itm.type == itype_fairy && itm.misc3 > 0 && misc > 0 && (!get_qr(qr_OLD_FAIRY_LIMIT) || replay_version_check(28)))
		killfairynew(*this);
	FFCore.destroySprite(this);
#endif
}
bool item::hardcoded_sideview_hitbox() const
{
	return get_qr(qr_ITEMS_HARDCODED_SIDEVIEW_HITBOX);
}
bool item::uses_sideview_platforms() const
{
	return !get_qr(qr_ITEMS_IGNORE_SIDEVIEW_PLATFORMS);
}
bool item::animate(int32_t)
{
	update_current_screen();
	
	itemdata const& base_item = get_item_data(id);
#ifndef IS_EDITOR
	int dispid = id;
#endif
	itemdata const* disp_item = &base_item;
	if (base_item.type == itype_progressive_itm)
	{
		int32_t id2 = get_progressive_item(id);
		if(invalid_item_id(id2))
			id2 = id;
		else if (id2 != id)
		{
			disp_item = &itemsbuf.get(id2);
#ifndef IS_EDITOR
			dispid = id2;
#endif
		}
		
		if(id2 != linked_parent) //Update item
		{
			linked_parent = id2;
			load_gfx(*disp_item);
		}
	}
	
#ifndef IS_EDITOR
	if(!screenIsScrolling() && !dummy) // Because subscreen items are items, too. :p
	{
		if(switch_hooked)
		{
			solid_update(false);
			return false;
		}
		if (disp_item->type == itype_enemy_ambush && !(disp_item->flags & item_flag1))
		{
			zfix tx = x, ty = y;
			int scr = current_screen;
			if (force_grab)
			{
				tx = Hero.getX();
				ty = Hero.getY();
				scr = Hero.current_screen;
			}
			if (handle_ambush_item(dispid, scr, tx, ty))
			{
				ignore_delete = 0; // delete regardless of anything
				return true;
			}
		}
		if(fallclk > 0)
		{
			if(fallclk == PITFALL_FALL_FRAMES && fallCombo) sfx(combobuf[fallCombo].c_attributes[8].getTrunc(), pan(x));
			if(!--fallclk) return true;
			
			sprite_data const& spr = sprite_data_buf.get(QMisc.sprites[sprFALL]);
			cs = spr.csets & 0xF;
			int32_t fr = spr.frames ? spr.frames : 1;
			int32_t spd = spr.speed ? spr.speed : 1;
			int32_t animclk = (PITFALL_FALL_FRAMES-fallclk);
			tile = spr.tile + zc_min(animclk / spd, fr-1);
			
			solid_update(false);
			return false;
		}
		if(drownclk > 0)
		{
			//if(drownclk == WATER_DROWN_FRAMES && drownCombo) sfx(combobuf[fallCombo].c_attributes[8].getTrunc(), pan(x));
			//!TODO: Drown SFX
			if(!--drownclk) return true;
			
			bool lava = (drownCombo && combobuf[drownCombo].usrflags&cflag1);
			sprite_data const& spr = sprite_data_buf.get(QMisc.sprites[lava ? sprLAVADROWN : sprDROWN]);
			cs = spr.csets & 0xF;
			int32_t fr = spr.frames ? spr.frames : 1;
			int32_t spd = spr.speed ? spr.speed : 1;
			int32_t animclk = (WATER_DROWN_FRAMES-drownclk);
			tile = spr.tile + zc_min(animclk / spd, fr-1);
			
			solid_update(false);
			return false;
		}
		handle_termv();
		if(isSideViewGravity())
		{
			if((
					(((fall<0 && !get_qr(qr_BROKEN_SIDEVIEW_SPRITE_JUMP)) || can_drop(this)) && !(pickup & ipDUMMY) && !(pickup & ipCHECK))
					||
					(((fall<0 && !get_qr(qr_BROKEN_SIDEVIEW_SPRITE_JUMP)) || can_drop(this)) && ipDUMMY && linked_parent == eeGANON ) //Ganon's dust pile
				) 
				&& 
				( moveflags & move_obeys_grav ) //if the user set item->Gravity = false, let it float. -Z
			)
			{
				if (uses_sideview_platforms() && checkSVLadderPlatform(x + 4, y + (fall / 100)
					+ (hardcoded_sideview_hitbox() ? 16 : hyofs + hit_height) - 1))
				{
					y += fall / 100;
					if (hardcoded_sideview_hitbox())
						y -= int32_t(y) % 16; //Fix to top of ladder
					else
						y -= int32_t(y + hyofs + hit_height) % 16;
					fall = 0;
				}
				else
				{
					y += fall / 100;

					if ((fall / 100) == 0 && fall > 0)
						fall *= (fall > 0 ? 2 : 0.5); // That oughta do something about the floatiness.

					if (fall <= get_terminalv_fall())
						fall += get_grav_fall();
				}
			}
			else if(!can_drop(this) && !(pickup & ipDUMMY) && !(pickup & ipCHECK))
			{
				if(fall!=0)
				{
					y.doFloor();
					if (hardcoded_sideview_hitbox())
						y -= int32_t(y) % 8; // Fix coords
					else
						y -= int32_t(y + hyofs + hit_height) % 8;
					fall = 0;
				}
				//fall = -fall/2; // LA key bounce. //Is this even working? Doesn't appear to be. -V
			}
		}
		else
		{
			if ( moveflags & move_obeys_grav ) //if the user set item->Gravity = false, let it float. -Z
			{
				if (!(moveflags & move_no_fake_z))
				{
					fakez-=fakefall/100;
				
					if(fakez<0)
					{
						fakez = 0;
						fakefall = -fakefall/2;
					}
					else if(fakez <= 1 && abs(fakefall) < get_grav_fall())
					{
						fakez=0;
						fakefall=0;
					}
					else if(fakefall <= get_terminalv_fall())
					{
						fakefall += get_grav_fall();
					}
				}
				if (!(moveflags & move_no_real_z))
				{
					z-=fall/100;
					
					if(z<0)
					{
						z = 0;
						fall = -fall/2;
					}
					else if(z <= 1 && abs(fall) < get_grav_fall())
					{
						z=0;
						fall=0;
					}
					else if(fall <= get_terminalv_fall())
					{
						fall += get_grav_fall();
					}
				}
			}
		}
		handle_termv();
		if (!force_grab && !is_dragged && z <= 0 && fakez <= 0 && !(pickup & ipDUMMY) && !(pickup & ipCHECK) && base_item.type != itype_fairy)
		{
			if (!isSideViewGravity())
				if (moveflags & move_can_pitfall)
					fallCombo = check_pits();
			if (!(isSideViewGravity() && get_qr(qr_OLD_SPRITE_FALL_DROWN)))
				if (moveflags & move_can_waterdrown)
					drownCombo = check_water();
		}
		if(base_item.type == itype_fairy && base_item.misc3)
			movefairynew(x,y,*this);
	}
#endif
	
	if((++clk)>=0x8000)
	{
		clk=0x7000;
	}
	
	if(flash)
	{
		cs = o_cset;
		
		if(global_frame&8)
		{
			cs >>= 4;
		}
		else
		{
			cs &= 15;
		}
	}
	
	if(do_animation && ((get_qr(qr_0AFRAME_ITEMS_IGNORE_AFRAME_CHANGES) ? (anim) : (frames>0)) || disp_item->type==itype_bottle))
	{
		int32_t spd = o_speed;
		
		if(aframe==0)
		{
			spd *= o_delay+1;
		}
		
		if(++aclk >= spd)
		{
			aclk=0;
			
			if(++aframe >= frames)
			{
				aframe=0;
			}
		}
		
		//tile = o_tile + aframe;
		if(extend > 2)
		{
			if(o_tile/TILES_PER_ROW==(o_tile+txsz*aframe)/TILES_PER_ROW)
				tile=o_tile+txsz*aframe;
			else
				tile=o_tile+(txsz*aframe)+((tysz-1)*TILES_PER_ROW)*(((o_tile+txsz*aframe)/TILES_PER_ROW)-(o_tile/TILES_PER_ROW));
		}
		else
			tile = o_tile + aframe;
#ifndef IS_EDITOR
		//Bottles offset based on their slot's fill
		if(disp_item->type == itype_bottle)
		{
			int32_t slot = disp_item->misc1;
			size_t btype = game->get_bottle_slot(slot);
			int32_t offset = (frames ? frames : 1) * btype;
			if(extend > 2)
			{
				if(tile/TILES_PER_ROW==(tile+offset*txsz)/TILES_PER_ROW)
					offset *= txsz;
				else
					offset = (offset*txsz) + ((tysz-1)*TILES_PER_ROW)*(((tile+offset*txsz)/TILES_PER_ROW)-(tile/TILES_PER_ROW));
			}
			tile += offset;
		}
#endif
	}
	
	if ((z > 0 || fakez > 0) && get_qr(qr_ITEMSHADOWS) && !get_qr(qr_CLASSIC_DRAWING_ORDER))
		shadowtile = sprite_data_buf.get(spr_shadow).tile+aframe;
	if (fadeclk==0 && !dummy)
		return true;
	
	if (pickup&ipTIMER)
		if (++clk2 == game->get_item_timeout_dur())
			return true;
	
	return false;
}

void item::draw(BITMAP *dest)
{
	do_primitives(dest, SPLAYER_SPRITE_TARGET_UNDER, getUID());
	ScopeExitHandler exit_handler([&]()
	{
		do_primitives(dest, SPLAYER_SPRITE_TARGET_OVER, getUID());
	});
	
	if((pickup&ipNODRAW) || tile==0 || force_grab)
		return;
	
	if ( (z > 0 || fakez > 0) && get_qr(qr_ITEMSHADOWS) && get_qr(qr_CLASSIC_DRAWING_ORDER))
	{
		shadowtile = sprite_data_buf.get(spr_shadow).tile+aframe;
		sprite::drawshadow(dest,get_qr(qr_TRANSSHADOWS) != 0);
	}
	bool ignore_flicker = fallclk || drownclk;
	if (!ignore_flicker)
	{
		if ((pickup & ipFADE) && fadeclk >= 0 && !(fadeclk & 1))
			return; // flicker for ipFADE
#ifdef IS_PLAYER
		if (clk2 % (game->get_item_flicker_speed() * 2) >= game->get_item_flicker_speed())
		{
			if (clk2 <= game->get_item_spawn_flicker() && get_item_data(id).type != itype_fairy)
				return; // flicker for items spawning in
			if ((pickup & ipTIMER) && clk2 >= (game->get_item_timeout_dur() - game->get_item_timeout_flicker()))
				return; // flicker for timeout items before vanishing
		}
#endif
	}
	sprite::draw(dest);
}

bool item::can_drawshadow() const
{
	if((pickup&ipNODRAW) || tile==0 || force_grab)
		return false;
	return (z > 0 || fakez > 0) && get_qr(qr_ITEMSHADOWS);
}

void item::drawshadow(BITMAP* dest, bool translucent)
{
	if (!can_drawshadow() || get_qr(qr_CLASSIC_DRAWING_ORDER))
		return;
	sprite::drawshadow(dest, translucent);
}

void item::draw_hitbox()
{
	if(dummy) return;
	sprite::draw_hitbox();
}

item::item(zfix X,zfix Y,zfix Z,int32_t i,int32_t p,int32_t c, bool isDummy) : sprite()
{
	x=X;
	y=Y;
	screen_spawned=current_screen=get_screen_for_world_xy(x.getInt(), y.getInt());
	z=Z;
	id=i;
	pickup=p;
	clk=c;
	dummy=isDummy;
	misc=clk2=0;
	aframe=aclk=0;
	anim=flash=twohand=false;
	dummy_int[0]=PriceIndex=-1;
	is_dragged=false;
	force_grab=false;
	noSound=false;
	noHoldSound=false;
	from_dropset = -1;
	pickupexstate = -1;
	
	if (invalid_item_id(id))
		return;
	itemdata const& itm = itemsbuf.get(id);
	
	o_tile = itm.tile;
	tile = itm.tile;
	cs = itm.csets&15;
	o_cset = itm.csets;
	o_speed = itm.speed;
	o_delay = itm.delay;
	frames = itm.frames;
	flip = itm.misc_flags>>2;
	type = itm.type;
	lvl = itm.level;
	pstring = itm.pstring;
	pickup_string_flags = itm.pickup_string_flags;
	linked_parent = type == itype_progressive_itm ? -1 : 0;
	moveflags = itm.moveflags;
	
	//if ( itm.overrideFLAGS&itemdataOVERRIDE_PICKUP ) pickup = itm.pickup;
	switch (itm.pickupflag) 
	{
		case 1:
			pickup = itm.pickup;
			break;
		case 2:
			pickup |= itm.pickup;
			break;
		case 3:
			pickup &= ~itm.pickup;
			break;
		case 4:
			pickup &= itm.pickup;
			break;
		default:
			break;
	}
	
	if(itm.misc_flags&1)
		flash=true;
		
	if(itm.misc_flags&2)
		twohand=true;
		
	anim = itm.frames>0;
	
	if (!get_qr(qr_OLD_ITEM_HITBOXES))
	{
		hxofs = hyofs = 0;
		hit_width = hit_height = 16;
	}
	else if(pickup&ipBIGRANGE)
	{
		hxofs=-8;
		hit_width=17;
		hyofs=-4;
		hit_height=20;
	}
	else if(pickup&ipBIGTRI)
	{
		hxofs=-8;
		hit_width=28;
		hyofs=-4;
		hit_height=20;
	}
	else
	{
		hit_width=1;
		hyofs=4;
		hit_height=12;
	}
	
	if(!dummy && itm.type == itype_fairy && itm.misc3)
	{
		misc = ++fairy_cnt;
#ifndef IS_EDITOR
		if(addfairynew(x, y, itm.misc3, *this))
			sfx(itm.usesound);
#endif
	}

	if ( itm.overrideFLAGS > 0 ) {
		extend = 3; 
		if ( itm.overrideFLAGS&OVERRIDE_TILE_WIDTH ) { txsz = itm.tilew;}
		if ( itm.overrideFLAGS&OVERRIDE_TILE_HEIGHT ){  tysz = itm.tileh;}
		if ( itm.overrideFLAGS&OVERRIDE_HIT_WIDTH ){  hit_width = itm.hxsz;}
		if ( itm.overrideFLAGS&OVERRIDE_HIT_HEIGHT ) {  hit_height = itm.hysz;}
		if ( itm.overrideFLAGS&OVERRIDE_HIT_Z_HEIGHT ) {  hzsz = itm.hzsz;}
		if ( itm.overrideFLAGS&OVERRIDE_HIT_X_OFFSET ) {  hxofs = itm.hxofs;}
		if ( itm.overrideFLAGS&OVERRIDE_HIT_Y_OFFSET ) { hyofs = itm.hyofs;}
		if ( itm.overrideFLAGS&OVERRIDE_DRAW_X_OFFSET ) { xofs = itm.xofs;}
		if ( itm.overrideFLAGS&OVERRIDE_DRAW_Y_OFFSET ) {  yofs = itm.yofs+(get_qr(qr_OLD_DRAWOFFSET)?playing_field_offset:original_playing_field_offset);} 
		/* yofs+playing_field_offset == yofs+56.
		It is needed for the passive subscreen offset.
		*/
	}
	//if ( itm.flags&itemdataOVERRIDE_DRAW_Z_OFFSET ) zofs = itm.zofs;
	scrconfig = itm.sprite_scrconfig;
	
	viewport_suspend_range = itm.viewport_suspend_range;
	viewport_despawn_range = itm.viewport_despawn_range;
}

// easy way to draw an item

void putitem(BITMAP *dest,int32_t x,int32_t y,int32_t item_id)
{
	item temp((zfix)x,(zfix)y,(zfix)0,item_id,0,0,true);
	temp.yofs=0;
	temp.hide_hitbox = true;
	
	auto const& itm = get_item_data(item_id);
	if ( itm.overrideFLAGS > 0 )
	{
		temp.extend = 3;
		if (itm.overrideFLAGS & OVERRIDE_TILE_WIDTH)    temp.txsz = itm.tilew;
		if (itm.overrideFLAGS & OVERRIDE_TILE_HEIGHT)   temp.tysz = itm.tileh;
		if (itm.overrideFLAGS & OVERRIDE_HIT_WIDTH)     temp.hit_width = itm.hxsz;
		if (itm.overrideFLAGS & OVERRIDE_HIT_HEIGHT)    temp.hit_height = itm.hysz;
		if (itm.overrideFLAGS & OVERRIDE_HIT_Z_HEIGHT)  temp.hzsz = itm.hzsz;
		if (itm.overrideFLAGS & OVERRIDE_HIT_X_OFFSET)  temp.hxofs = itm.hxofs;
		if (itm.overrideFLAGS & OVERRIDE_HIT_Y_OFFSET)  temp.hyofs = itm.hyofs;
		if (itm.overrideFLAGS & OVERRIDE_DRAW_X_OFFSET) temp.xofs = itm.xofs;
		if (itm.overrideFLAGS & OVERRIDE_DRAW_Y_OFFSET) temp.yofs = itm.yofs;
	}

	temp.animate(0);
	temp.draw(dest);
}

void item::load_gfx(itemdata const& itm)
{
	o_tile = itm.tile;
	cs = itm.csets&15;
	o_cset = itm.csets;
	o_speed = itm.speed;
	o_delay = itm.delay;
	frames = itm.frames;
	flip = itm.misc_flags>>2;
	anim = itm.frames>0;
	aframe = aclk = 0;
	if(do_animation && ((get_qr(qr_0AFRAME_ITEMS_IGNORE_AFRAME_CHANGES) ? (anim) : (frames>0))||itm.type==itype_bottle))
	{
		int32_t spd = o_speed;
		
		if(aframe==0)
		{
			spd *= o_delay+1;
		}
		
		if(aclk >= spd)
		{
			aclk=0;
			
			if(++aframe >= frames)
			{
				aframe=0;
			}
		}
		else if(aframe >= frames)
		{
			aframe=0;
		}
		
		//tile = o_tile + aframe;
		if(extend > 2)
		{
			if(o_tile/TILES_PER_ROW==(o_tile+txsz*aframe)/TILES_PER_ROW)
				tile=o_tile+txsz*aframe;
			else
				tile=o_tile+(txsz*aframe)+((tysz-1)*TILES_PER_ROW)*((o_tile+txsz*aframe)/TILES_PER_ROW)-(o_tile/TILES_PER_ROW);
		}
		else
			tile = o_tile + aframe;
#ifndef IS_EDITOR
		//Bottles offset based on their slot's fill
		if(itm.type == itype_bottle)
		{
			int32_t slot = itm.misc1;
			size_t btype = game->get_bottle_slot(slot);
			int32_t offset = (frames ? frames : 1) * btype;
			tile += offset;
		}
#endif
	}
	else tile = o_tile;
}

struct prog_item_data
{
	std::set<int32_t>* visited;
	int32_t last_id = -1;
	int32_t ret_id = -1;
	bool errored = false;
	
	prog_item_data(std::set<int32_t>& s) : visited(&s) {}
	
	prog_item_data make_child()
	{
		return prog_item_data(*visited);
	}
};

static void _get_progressive_item(int32_t itmid, prog_item_data& data);
//checks bundle items
static void _check_itembundle_recursive(int32_t itmid, prog_item_data& data)
{
#ifdef IS_EDITOR
	(void)itmid;
	(void)data;
	return;
#else
	if(invalid_item_id(itmid))
	{
		assert(false); // This should have been validated before the call
		return;
	}
	if(data.visited->contains(itmid))
	{
		data.errored = true;
		return;
	}
	itemdata const& itm = itemsbuf.get(itmid);
	if(itm.type != itype_itmbundle)
	{
		assert(false);
		return;
	}
	data.visited->insert(itmid);
	int32_t arr[] = {itm.misc1, itm.misc2, itm.misc3, itm.misc4, itm.misc5,
		itm.misc6, itm.misc7, itm.misc8, itm.misc9, itm.misc10};
	for(auto id : arr)
	{
		if(invalid_item_id(id))
			continue;
		itemdata const& targItem = itemsbuf.get(id);
		if(targItem.type == itype_itmbundle)
		{
			prog_item_data subdata = data.make_child();
			_check_itembundle_recursive(id, subdata);
			
			if(subdata.errored)
			{
				data.errored = true;
				break;
			}
		}
		else if (targItem.type == itype_progressive_itm)
		{
			prog_item_data subdata = data.make_child();
			_get_progressive_item(id, subdata);
			
			if(subdata.errored)
			{
				data.errored = true;
				break;
			}
		}
	}
	data.visited->erase(itmid);
	return;
#endif
}
//checks progressive items, including error-checking recursive bundles
static void _get_progressive_item(int32_t itmid, prog_item_data& data)
{
#ifdef IS_EDITOR
	(void)itmid;
	(void)data;
	return;
#else
	if(invalid_item_id(itmid))
	{
		assert(false); // This should have been validated before the call
		return;
	}
	if(data.visited->contains(itmid))
	{
		data.errored = true;
		return;
	}
	data.visited->insert(itmid);
	itemdata const& itm = itemsbuf.get(itmid);
	int32_t arr[] = {itm.misc1, itm.misc2, itm.misc3, itm.misc4, itm.misc5,
		itm.misc6, itm.misc7, itm.misc8, itm.misc9, itm.misc10};
	for(auto id : arr)
	{
		if(invalid_item_id(id))
			continue;
		data.last_id = id;
		
		//Skip items that are owned as 'Equipment Item's
		if(game->get_item(id))
			continue;
		itemdata const& targItem = itemsbuf.get(id);
		//Skip items that would increase a counter max by 0, due to 'Not Above...'
		if(targItem.setmax > 0) //Increases a counter
			if(game->get_maxcounter(targItem.count) >= targItem.max) //...but can't
				continue;
		if(targItem.type == itype_heartpiece)
		{
			int32_t hcid = heart_container_id();
			if(invalid_item_id(hcid)) continue;
			itemdata const& hcitem = itemsbuf.get(hcid);
			if(hcitem.setmax > 0)
				if(game->get_maxcounter(hcitem.count) >= hcitem.max)
					continue;
		}
		else if (targItem.type == itype_progressive_itm)
		{
			prog_item_data subdata = data.make_child();
			_get_progressive_item(id, subdata);
			
			if(subdata.errored)
			{
				data.errored = true;
				break;
			}
			
			data.last_id = subdata.last_id;
			if(subdata.ret_id > -1)
			{
				data.ret_id = subdata.ret_id;
				break;
			}
			else continue;
		}
		else if (targItem.type == itype_itmbundle)
		{
			prog_item_data subdata = data.make_child();
			_check_itembundle_recursive(id, subdata);
			if(subdata.errored)
			{
				data.errored = true;
				break;
			}
		}
		
		data.ret_id = id;
		break;
	}
	data.visited->erase(itmid);
	return;
#endif
}

// Gets the target item of the specified progressive item, while also checking for safety from infinite loops
int32_t get_progressive_item(int32_t itmid, bool lastOwned)
{
	if(invalid_item_id(itmid))
		return -1; // skip everything
	std::set<int32_t> visited;
	prog_item_data data(visited);
	_get_progressive_item(itmid, data);
	if(data.errored)
	{
		Z_error("Failed to parse progressive item '%d'; infinite loop!\n", itmid);
		return -1;
	}
	if(lastOwned) return data.last_id;
	return data.ret_id;
}
// Checks if the bundle is 'safe', i.e. has no infinite loops
bool itembundle_safe(int32_t itmid, bool skipError)
{
	if(invalid_item_id(itmid))
		return false; // skip everything
	std::set<int32_t> visited;
	prog_item_data data(visited);
	_check_itembundle_recursive(itmid, data);
	if(data.errored)
	{
		if(!skipError)
			Z_error("Failed to parse item bundle '%d'; infinite loop!\n", itmid);
		return false;
	}
	return true;
}

struct LensHintData
{
	int aclk, last_aclk;
	word aframe, last_aframe;
	word csclk, last_csclk;
	int last_frame;
	void get(int& out_aclk, word& out_aframe, word* out_csclk = nullptr) const
	{
		if (global_frame == last_frame)
		{
			out_aclk = last_aclk;
			out_aframe = last_aframe;
			if (out_csclk)
				*out_csclk = last_csclk;
		}
		else
		{
			out_aclk = aclk;
			out_aframe = aframe;
			if (out_csclk)
				*out_csclk = csclk;
		}
	}
	void update(int new_aclk, word new_aframe, word new_csclk = 0)
	{
		if (global_frame != last_frame)
		{
			last_aclk = aclk;
			last_aframe = aframe;
			last_csclk = csclk;
			aclk = new_aclk;
			aframe = new_aframe;
			csclk = new_csclk;
			last_frame = global_frame;
		}
	}
	bool operator==(LensHintData const& other) const = default;
};
struct LensOffsetData
{
	int last_dir, last_x, last_y;
	int dir, x, y;
	int last_frame;
	std::tuple<int, int, int> get() const
	{
		if (global_frame == last_frame)
			return {last_dir, last_x, last_y};
		else
			return {dir, x, y};
	}
	void update(int new_dir, int new_x, int new_y)
	{
		if (global_frame != last_frame)
		{
			last_x = x;
			last_y = y;
			last_dir = dir;
			x = new_x;
			y = new_y;
			dir = new_dir;
			last_frame = global_frame;
		}
	}
	bool needs_update() const
	{
		return global_frame != last_frame;
	}
	bool operator==(LensOffsetData const& other) const = default;
};

bounded_map<dword, LensHintData> lens_hint_item {MAXITEMS, {}};
bounded_map<dword, LensHintData> lens_hint_sprite {MAX_DWORD, {}};
bounded_map<dword, LensOffsetData> lens_hint_weapon_offsets {wMax, {}};
void draw_lens_hint_item(BITMAP *dest, int32_t x, int32_t y, int32_t item_id, int32_t flash)
{
	LensHintData data = lens_hint_item.get(item_id);
	item temp((zfix)x,(zfix)y,(zfix)0,item_id,0,0,true);
	temp.yofs=0;
	data.get(temp.aclk, temp.aframe);
	temp.hide_hitbox = true;
	
	if(flash)
	{
		temp.flash=(flash != 0);
	}
	auto const& itm = get_item_data(item_id);
	if ( itm.overrideFLAGS > 0 )
	{
		temp.extend = 3;
		if (itm.overrideFLAGS & OVERRIDE_TILE_WIDTH)    temp.txsz = itm.tilew;
		if (itm.overrideFLAGS & OVERRIDE_TILE_HEIGHT)   temp.tysz = itm.tileh;
		if (itm.overrideFLAGS & OVERRIDE_HIT_WIDTH)     temp.hit_width = itm.hxsz;
		if (itm.overrideFLAGS & OVERRIDE_HIT_HEIGHT)    temp.hit_height = itm.hysz;
		if (itm.overrideFLAGS & OVERRIDE_HIT_Z_HEIGHT)  temp.hzsz = itm.hzsz;
		if (itm.overrideFLAGS & OVERRIDE_HIT_X_OFFSET)  temp.hxofs = itm.hxofs;
		if (itm.overrideFLAGS & OVERRIDE_HIT_Y_OFFSET)  temp.hyofs = itm.hyofs;
		if (itm.overrideFLAGS & OVERRIDE_DRAW_X_OFFSET) temp.xofs = itm.xofs;
		if (itm.overrideFLAGS & OVERRIDE_DRAW_Y_OFFSET) temp.yofs = itm.yofs;
	}
	
	temp.animate(0);
	if (!(x < 0 && y < 0))
		temp.draw(dest);
	data.update(temp.aclk, temp.aframe);
	
	lens_hint_item[item_id] = data;
}
void update_lens_hint_weapon(int weapon_id)
{
	// Some weapons when drawing their hint sprite would use additional data, but
	// this data was indexed by weapon id rather than sprite id.
	// I've split this data into a *separate* set of data which should only need
	// to exist for the 3 hardcoded weapon types that use this.
	switch (weapon_id) // filter out weapons that don't use this hardcode
	{
		case wMagic:
		case ewMagic:
		case ewFireball:
			break;
		default:
			return;
	}
	auto& offset = lens_hint_weapon_offsets[weapon_id];
	if (!offset.needs_update()) return;
	auto [dir, x, y] = offset.get();
	switch (weapon_id)
	{
		case wMagic:
		{
			--y;
			if(y < -8)
				y = 8;
			break;
		}
		case ewMagic:
		{
			if(dir == up)
				--y;
			else
				++y;
			
			if(y > 8)
				dir = up;
			
			if(y <= 0)
				dir = down;
			break;
		}
		case ewFireball:
		{
			++x;
			
			if(x > 8)
			{
				x = -8;
				y = 8;
			}
			
			if(x > 0)
				++y;
			else
				--y;
			break;
		}
	}
	offset.update(dir, x, y);
}
void draw_lens_hint_sprite(BITMAP *dest, int32_t x, int32_t y, int32_t sprite_id, int type, int dir, int parentid, optional<word> force_spr, int weapon_id)
{
	if (x < 0 && y < 0) return;
#ifdef IS_PLAYER
	dword data_index = (sprite_id & 0xFFFF) | (type << 16);
	LensHintData data = lens_hint_sprite.get(data_index);
	if (weapon_id > -1)
	{
		auto const& offset = lens_hint_weapon_offsets.get(weapon_id);
		auto [ndir, xoff, yoff] = offset.get();
		if (weapon_id == ewMagic)
			dir = ndir;
		x += xoff;
		y += yoff;
	}
	weapon temp((zfix)x,(zfix)y,(zfix)0,sprite_id,type,0,dir,-1,parentid,true,0,0,0,0,force_spr ? *force_spr : -1);
	temp.ignoreHero = true;
	temp.fake_weapon = true;
	temp.yofs = 0;
	data.get(temp.clk2, temp.aframe, &temp.csclk);
	temp.scrconfig.clear(); // ensure no scripts
	if (replay_version_check(0, 56))
		temp.animate(0);
	else if(!get_qr(qr_OLD_WEAPON_DRAW_ANIMATE_TIMING))
		temp.animate_graphics();
	
	if (dest)
		temp.draw(dest);
	data.update(temp.clk2, temp.aframe, temp.csclk);
	
	lens_hint_sprite[data_index] = data;
#else
	(void)dest;
	(void)x;
	(void)y;
	(void)sprite_id;
	(void)type;
	(void)dir;
	(void)parentid;
	(void)force_spr;
	(void)weapon_id;
#endif
}
void reset_lens_hints()
{
	lens_hint_item.clear();
	lens_hint_sprite.clear();
	lens_hint_weapon_offsets.clear();
}
void reset_hint_sprite(int id, int type)
{
	dword data_index = (id & 0xFFFF) | (type << 16);
	lens_hint_sprite.erase(data_index);
}

void dummyitem_animate(item* dummy, int32_t clk)
{
	int fr = dummy->frames, spd = dummy->o_speed, del = dummy->o_delay;
	if(fr < 1) fr = 1;
	if(spd < 1) spd = 1;
	int clkwid = spd*(fr+del);
	clk %= clkwid;
	
	//To counter needing to call animate, calculate one clk back
	clk = clk ? clk-1 : clkwid-1;
	
	dummy->aframe = clk < (del*spd) ? 0 : (clk-del*spd)/spd;
	dummy->aclk=dummy->aframe ? (clk-del*spd)%spd : clk;
	
	auto item_id = dummy->id;
	auto const& itm = get_item_data(item_id);
	if ( itm.overrideFLAGS > 0 )
	{
		dummy->extend = 3;
		if (itm.overrideFLAGS & OVERRIDE_TILE_WIDTH)    dummy->txsz = itm.tilew;
		if (itm.overrideFLAGS & OVERRIDE_TILE_HEIGHT)   dummy->tysz = itm.tileh;
		if (itm.overrideFLAGS & OVERRIDE_HIT_WIDTH)     dummy->hit_width = itm.hxsz;
		if (itm.overrideFLAGS & OVERRIDE_HIT_HEIGHT)    dummy->hit_height = itm.hysz;
		if (itm.overrideFLAGS & OVERRIDE_HIT_Z_HEIGHT)  dummy->hzsz = itm.hzsz;
		if (itm.overrideFLAGS & OVERRIDE_HIT_X_OFFSET)  dummy->hxofs = itm.hxofs;
		if (itm.overrideFLAGS & OVERRIDE_HIT_Y_OFFSET)  dummy->hyofs = itm.hyofs;
		if (itm.overrideFLAGS & OVERRIDE_DRAW_X_OFFSET) dummy->xofs = itm.xofs;
		if (itm.overrideFLAGS & OVERRIDE_DRAW_Y_OFFSET) dummy->yofs = itm.yofs;
	}
	
	dummy->animate(0);
}
void putitem3(BITMAP *dest,int32_t x,int32_t y,int32_t item_id, int32_t clk)
{
#ifdef IS_PLAYER
	// When drawing to the framebuf, sprite::draw translates from world coordinates to
	// screen coordinates. However, putitem3 expects just screen coordinates. So convert
	// to world coordinates.
	if (dest == framebuf || dest == scrollbuf)
	{
		x += viewport.x;
		y += viewport.y;
	}
#endif

	item temp((zfix)x,(zfix)y,(zfix)0,item_id,0,0,true);
	temp.xofs=temp.yofs=0;
	temp.hide_hitbox = true;
	
	dummyitem_animate(&temp, clk);
	temp.draw(dest);
}

void removeItemsOfFamily(int32_t family)
{
	for(size_t q = 0; q < itemsbuf.capacity(); ++q)
	{
		auto const& itm = itemsbuf.get(q);
		if(itm.type == family)
		{
			game->set_item_no_flush(q, false);
			
			if (game->forced_bwpn == q)
				game->forced_bwpn = -1;
			if (game->forced_awpn == q)
				game->forced_awpn = -1;
			if (game->forced_xwpn == q)
				game->forced_xwpn = -1;
			if (game->forced_ywpn == q)
				game->forced_ywpn = -1;
		}
	}
	flushItemCache();
}

void removeLowerLevelItemsOfFamily(int32_t family, int32_t level)
{
	for(size_t q = 0; q < itemsbuf.capacity(); ++q)
	{
		auto const& itm = itemsbuf.get(q);
		if(itm.type == family && itm.level < level)
		{
			game->set_item_no_flush(q, false);
			
			if (game->forced_bwpn == q)
				game->forced_bwpn = -1;
			if (game->forced_awpn == q)
				game->forced_awpn = -1;
			if (game->forced_xwpn == q)
				game->forced_xwpn = -1;
			if (game->forced_ywpn == q)
				game->forced_ywpn = -1;
		}
	}
	flushItemCache();
}

int32_t getHighestLevelOfFamily(zinitdata *source, int32_t family)
{
	int32_t result = -1;
	int32_t highestlevel = -1;
	
	size_t sz = zc_min(itemsbuf.capacity(), source->items.length());
	for(size_t q = 0; q < sz; ++q)
	{
		auto const& itm = itemsbuf.get(q);
		if(itm.type == family && source->get_item(q))
		{
			if(itm.level >= highestlevel)
			{
				highestlevel = itm.level;
				result = q;
			}
		}
	}
	
	return result;
}

int32_t getHighestLevelOfFamily(gamedata *source, int32_t family)
{
	int32_t result = -1;
	int32_t highestlevel = -1;
	
	size_t sz = zc_min(itemsbuf.capacity(), source->items_owned.length());
	for(size_t q = 0; q < sz; ++q)
	{
		auto const& itm = itemsbuf.get(q);
		if(itm.type == family && source->get_item(q))
		{
			if(itm.level >= highestlevel)
			{
				highestlevel = itm.level;
				result = q;
			}
		}
	}
	
	return result;
}

int32_t getHighestLevelEvenUnowned(int32_t family)
{
	int32_t result = -1;
	int32_t highestlevel = -1;
	
	for(size_t q = 0; q < itemsbuf.capacity(); ++q)
	{
		auto const& itm = itemsbuf.get(q);
		if(itm.type == family)
		{
			if(itm.level >= highestlevel)
			{
				highestlevel = itm.level;
				result = q;
			}
		}
	}
	
	return result;
}

int32_t getItemID(int32_t family, int32_t level)
{
	if(level < 0)
		return getCanonicalItemID(family);
	
	for(size_t q = 0; q < itemsbuf.capacity(); ++q)
	{
		auto const& itm = itemsbuf.get(q);
		if(itm.type == family && itm.level == level)
			return q;
	}
	
	return -1;
}

int32_t getItemIDPower(int32_t family, int32_t power)
{
	for(size_t q = 0; q < itemsbuf.capacity(); ++q)
	{
		auto const& itm = itemsbuf.get(q);
		if(itm.type == family && itm.power == power)
			return q;
	}
	
	return -1;
}

/* Retrieves the canonical item of a given item family, the item with least non-0 level */
int32_t getCanonicalItemID(int32_t family)
{
	int32_t lowestid = -1;
	int32_t lowestlevel = -1;
	
	for(size_t q = 0; q < itemsbuf.capacity(); ++q)
	{
		auto const& itm = itemsbuf.get(q);
		if(itm.type == family && (itm.level < lowestlevel || lowestlevel < 0))
		{
			lowestlevel = itm.level;
			lowestid = q;
		}
	}
	
	return lowestid;
}

void addOldStyleFamily(zinitdata *dest, int32_t family, char levels)
{
	for(int32_t i=0; i<8; i++)
	{
		if(levels & (1<<i))
		{
			int32_t id = getItemID(family, i+1);
			
			if(id != -1)
				dest->set_item(id, true);
		}
	}
}

const char *old_item_string[iLast] =
{
	"Rupee (1)", "Rupee (5)", "Heart", "Bomb (Normal)", "Clock",
	"Sword 1 (Wooden)", "Sword 2 (White)", "Sword 3 (Magic)", "Shield 2 (Magic)", "Key (Normal)",
	"Candle 1 (Blue)", "Candle 2 (Red)", "Letter", "Arrow 1 (Wooden)", "Arrow 2 (Silver)",
	"Bow 1 (Short)", "Bait", "Ring 1 (Blue)", "Ring 2 (Red)", "Bracelet 2",
	"Triforce (Fragment)", "Map", "Compass", "Boomerang 1 (Wooden)", "Boomerang 2 (Magic)",
	"Wand", "Raft", "Ladder 1", "Heart Container", "Potion 1 (Blue)",
	"Potion 2 (Red)", "Whistle", "Magic Book", "Key (Magic)", "Fairy (Moving)",
	"Boomerang 3 (Fire)", "Sword 4 (Master)", "Shield 3 (Mirror)", "Rupee (20)", "Rupee (50)",
	"Rupee (200)", "Wallet 1 (500)", "Wallet 2 (999)", "Dust Pile",
	"Triforce (Whole)", "Selection (1)", "Misc 1", "Misc 2", "Bomb (Super)","Heart Container Piece",
	"Amulet 1", "Flippers", "Hookshot 1 (Short)", "Lens of Truth", "Hammer", "Boots",
	"Bracelet 3", "Arrow 3 (Golden)", "Magic Container", "Magic Jar 1 (Small)",
	"Magic Jar 2 (Large)", "Ring 3 (Golden)", "Kill All Enemies", "Amulet 2",
	"Divine Fire", "Divine Escape", "Divine Protection", "Key (Boss)", "Bow 2 (Long)", "Fairy (Stationary)",
	"Arrow Ammunition (1)", "Arrow Ammunition (5)", "Arrow Ammunition (10)", "Arrow Ammunition (30)",
	"Quiver 1 (Small)", "Quiver 2 (Medium)", "Quiver 3 (Large)", "Bomb Ammunition (1)", "Bomb Ammunition (4)", "Bomb Ammunition (8)", "Bomb Ammunition (30)",
	"Bomb Bag 1 (Small)", "Bomb Bag 2 (Medium)", "Bomb Bag 3 (Large)", "Key (Level Specific)", "Selection (2)", "Rupee (10)", "Rupee (100)", "Cane of Byrna",
	"Hookshot 2 (Long)", "Letter (used)", "Roc's Feather", "Hover Boots","Shield 1 (Small)","Scroll: Spin Attack", "Scroll: Cross Beams", "Scroll: Quake Hammer",
	"Scroll: Super Quake", "Scroll: Hurricane Spin", "Whisp Ring 1", "Whisp Ring 2", "Charge Ring 1", "Charge Ring 2", "Scroll: Peril Beam", "Wallet 3 (Magic)",
	"Quiver 4 (Magic)", "Bomb Bag 4 (Magic)", "Bracelet 1 (Worn-out Glove)", "Ladder 2 (Four-Way)", "Wealth Medal 1 (75%)", "Wealth Medal 2 (50%)",
	"Wealth Medal 3 (25%)", "Heart Ring 1 (Slow)", "Heart Ring 2", "Heart Ring 3 (Fast)", "Magic Ring 1 (Slow)", "Magic Ring 2", "Magic Ring 3 (Fast)",
	"Magic Ring 4 (Light Force)", "Stone of Agony", "Stomp Boots", "Peril Ring", "Whimsical Ring",
	"Custom Item 01", "Custom Item 02", "Custom Item 03", "Custom Item 04", "Custom Item 05",
	"Custom Item 06", "Custom Item 07", "Custom Item 08", "Custom Item 09", "Custom Item 10",
	"Custom Item 11", "Custom Item 12", "Custom Item 13", "Custom Item 14", "Custom Item 15",
	"Custom Item 16", "Custom Item 17", "Custom Item 18", "Custom Item 19", "Custom Item 20"
};

const char *old_weapon_string[wLast] =
{
	"Sword 1 (Wooden)", "Sword 2 (White)", "Sword 3 (Magic)", "Sword 4 (Master)",
	"Boomerang 1 (Wooden)", "Boomerang 2 (Magic)", "Boomerang 3 (Fire)", "Bomb (Normal)",
	"Bomb (Super)", "Explosion (Normal)", "Arrow 1 (Wooden)", "Arrow 2 (Silver)", "Flame", "Whirlwind",
	"Bait", "Wand", "Magic (Normal)", "Fireball", "Rock", "Arrow (Enemy)", "Sword (Enemy)",
	"Magic (Enemy)", "MISC: Spawn", "MISC: Death", "MISC: <unused>", "Hammer",
	"Hookshot 1 (Short) Head", "Hookshot 1 (Short) Chain (Horizontal)", "Hookshot 1 (Short) Handle", "MISC: Arrow 2 (Silver) Sparkle",
	"MISC: Arrow 3 (Golden) Sparkle", "MISC: Boomerang 2 (Magic) Sparkle", "MISC: Boomerang 3 (Fire) Sparkle",
	"MISC: Hammer Impact", "Arrow 3 (Golden)", "Fire (Enemy)", "Whirlwind (Enemy)", "MISC: Magic Meter",
	"Divine Fire (Rising)", "Divine Fire (Falling)","Divine Fire Trail (Rising)", "Divine Fire Trail (Falling)", "Hookshot 1 (Short) Chain (Vertical)", "MISC: More...",
	"MISC: <unused>", "MISC: <unused>", "Sword 1 (Wooden) Slash",
	"Sword 2 (White) Slash", "Sword 3 (Magic) Slash", "Sword 4 (Master) Slash", "MISC: Shadow (Small)",
	"MISC: Shadow (Large)", "MISC: Bush Leaves", "MISC: Flower Clippings",
	"MISC: Grass Clippings", "MISC: Tall Grass", "MISC: Ripples", "MISC: <unused>",
	"Divine Protection (Left)", "Divine Protection (Left, Returning)","Divine Protection Trail (Left)", "Divine Protection Trail (Left, Returning)",
	"Divine Protection (Right)", "Divine Protection (Right, Returning)","Divine Protection Trail (Right)", "Divine Protection Trail (Right, Returning)",
	"Divine Protection Shield (Front)", "Divine Protection Shield (Back)", "MISC: Subscreen Vine", "Cane of Byrna", "Cane of Byrna (Slash)",
	"Hookshot 2 (Long) Head", "Hookshot 2 (Long) Chain (Horizontal)", "Hookshot 2 (Long) Handle", "Hookshot 2 (Long) Chain (Vertical)",
	"Explosion (Super)", "Bomb (Enemy, Normal)", "Bomb (Enemy, Super)", "Explosion (Enemy, Normal)",  "Explosion (Enemy, Super)",
	"Fire Trail (Enemy)", "Fire 2 (Enemy)", "Fire 2 Trail (Enemy) <Unused>", "Ice Magic (Enemy) <Unused>", "MISC: Hover Boots Glow", "Magic (Fire)", "MISC: Quarter Hearts", "Cane of Byrna (Beam)" /*, "MISC: Sideview Ladder", "MISC: Sideview Raft"*/
};

ALLEGRO_COLOR item::hitboxColor(byte opacity) const
{
	return al_map_rgba(0,255,255,opacity);
}

std::string itemdata::get_name(bool init, bool plain) const
{
	std::string ret;
	if(display_name[0])
	{
		ret = display_name;
		size_t repl_pos = ret.find("%s");
		if(repl_pos != std::string::npos)
		{
			std::string arg;
			switch(type)
			{
				case itype_bottle:
					if(init)
					{
						if(unsigned(misc1) < 256)
							arg = fmt::format("Slot {}",misc1);
						else arg = "Invalid Slot";
					}
					else
					{
#ifndef IS_EDITOR
						arg = bottle_slot_name(misc1,"Empty");
#else
						arg = "Empty";
#endif
					}
					break;
			}
			ret.replace(repl_pos,2,arg);
			//Anything with 2 args?
			//repl_pos = ret.find("%s");
			util::replstr(ret,"%s",""); //Clear any spare '%s'
		}
	}
	else
	{
		ret = name;
		if(!plain)
		{
			std::string overname;
			switch(type)
			{
				case itype_arrow:
				{
					auto bowid = current_item_id(itype_bow,false);
					int id = -1;
					for (int q = 0; q < itemsbuf.capacity(); ++q)
					{
						if(&itemsbuf.get(q) == this)
						{
							id = q;
							break;
						}
					}
					if(valid_item_id(bowid) && checkmagiccost(id))
						overname = get_item_data(bowid).get_name() + " & " + name;
					break;
				}
				case itype_bottle:
#ifndef IS_EDITOR
					overname = bottle_slot_name(misc1,"");
#endif
					break;
			}
			if(!overname.empty())
				return overname;
		}
	}
	return ret;
}

void itemdata::clear()
{
	*this = itemdata();
}
void itemdata::advpaste(itemdata const& other, bitstring const& pasteflags)
{
	if(pasteflags.get(ITM_ADVP_NAME))
		name = other.name;
	if(pasteflags.get(ITM_ADVP_DISP_NAME))
		display_name = other.display_name;
	if(pasteflags.get(ITM_ADVP_ITMCLASS))
		type = other.type;
	if(pasteflags.get(ITM_ADVP_EQUIPMENTITM))
		CPYFLAG(flags, item_gamedata, other.flags);
	if(pasteflags.get(ITM_ADVP_ATTRIBS))
	{
		level = other.level;
		power = other.power;
		misc1 = other.misc1;
		misc2 = other.misc2;
		misc3 = other.misc3;
		misc4 = other.misc4;
		misc5 = other.misc5;
		misc6 = other.misc6;
		misc7 = other.misc7;
		misc8 = other.misc8;
		misc9 = other.misc9;
		misc10 = other.misc10;
	}
	if(pasteflags.get(ITM_ADVP_GENFLAGS))
	{
		CPYFLAG(flags, item_edible|item_sideswim_disabled
			|item_bunny_enabled|item_jinx_immune|item_flip_jinx, other.flags);
	}
	if(pasteflags.get(ITM_ADVP_TYPEFLAGS))
	{
		CPYFLAG(flags, item_flag1|item_flag2|item_flag3|item_flag4
			|item_flag5|item_flag6|item_flag7|item_flag8
			|item_flag9|item_flag10|item_flag11|item_flag12
			|item_flag13|item_flag14|item_flag15, other.flags);
	}
	if(pasteflags.get(ITM_ADVP_USECOSTS))
	{
		for(int q = 0; q < 2; ++q)
		{
			cost_amount[q] = other.cost_amount[q];
			cost_counter[q] = other.cost_counter[q];
			magiccosttimer[q] = other.magiccosttimer[q];
		}
		CPYFLAG(flags, item_validate_only|item_validate_only_2|item_downgrade, other.flags);
	}
	if(pasteflags.get(ITM_ADVP_USESFX))
	{
		usesound = other.usesound;
		usesound2 = other.usesound2;
	}
	if(pasteflags.get(ITM_ADVP_PICKUP))
	{
		count = other.count;
		amount = other.amount;
		setmax = other.setmax;
		max = other.max;
		playsound = other.playsound;
		pickup_hearts = other.pickup_hearts;
		CPYFLAG(flags, item_keep_old|item_gain_old|item_combine, other.flags);
	}
	if(pasteflags.get(ITM_ADVP_PICKUPSTRS))
	{
		pstring = other.pstring;
		pickup_string_flags = other.pickup_string_flags;
	}
	if(pasteflags.get(ITM_ADVP_PICKUPFLAGS))
	{
		pickup = other.pickup;
		pickupflag = other.pickupflag;
	}
	if(pasteflags.get(ITM_ADVP_WEAPONDATA))
	{
		weap_data = other.weap_data;
		weaprange = other.weaprange;
		weapduration = other.weapduration;
		for(int q = 0; q < ITEM_MOVEMENT_PATTERNS; ++q)
			weap_pattern[q] = other.weap_pattern[q];
	}
	if(pasteflags.get(ITM_ADVP_GRAPHICS))
	{
		tile = other.tile;
		csets = other.csets;
		frames = other.frames;
		speed = other.speed;
		delay = other.delay;
		misc_flags = other.misc_flags;
	}
	if(pasteflags.get(ITM_ADVP_TILEMOD))
		ltm = other.ltm;
	if(pasteflags.get(ITM_ADVP_SPRITES))
	{
		for (int q = 0; q < 10; ++q)
			wpn_sprites[q] = other.wpn_sprites[q];
		CPYFLAG(weap_data.wflags, WFLAG_UPDATE_IGNITE_SPRITE, other.weap_data.wflags);
		CPYFLAG(weap_data.flags, wdata_glow_rad, other.weap_data.flags);
		for(int q = 0; q < WPNSPR_MAX; ++q)
		{
			weap_data.burnsprs[q] = other.weap_data.burnsprs[q];
			weap_data.light_rads[q] = other.weap_data.light_rads[q];
			weap_data.light_offsets[q] = other.weap_data.light_offsets[q];
		}
	}
	if(pasteflags.get(ITM_ADVP_ITEMSIZE))
	{
		overrideFLAGS = other.overrideFLAGS;
		hxofs = other.hxofs;
		hyofs = other.hyofs;
		hxsz = other.hxsz;
		hysz = other.hysz;
		hzsz = other.hzsz;
		xofs = other.xofs;
		yofs = other.yofs;
		tilew = other.tilew;
		tileh = other.tileh;
	}
	if(pasteflags.get(ITM_ADVP_WEAPONSIZE))
	{
		weap_data.override_flags = other.weap_data.override_flags;
		weap_data.hxofs = other.weap_data.hxofs;
		weap_data.hyofs = other.weap_data.hyofs;
		weap_data.hxsz = other.weap_data.hxsz;
		weap_data.hysz = other.weap_data.hysz;
		weap_data.hzsz = other.weap_data.hzsz;
		weap_data.xofs = other.weap_data.xofs;
		weap_data.yofs = other.weap_data.yofs;
		weap_data.tilew = other.weap_data.tilew;
		weap_data.tileh = other.weap_data.tileh;
	}
	if(pasteflags.get(ITM_ADVP_ITEMSCRIPTS))
	{
		scrconfig = other.scrconfig;
		collect_scrconfig = other.collect_scrconfig;
		sprite_scrconfig = other.sprite_scrconfig;
		CPYFLAG(flags, item_passive_script, other.flags);
	}
	if(pasteflags.get(ITM_ADVP_WEAPONSCRIPT))
	{
		weap_data.scrconfig = other.weap_data.scrconfig;
	}
}

static void apply_cooldown_ring(cooldown_data& data)
{
	auto cooldown_ring_id = current_item_id(itype_cooldown_ring, true);
	if (invalid_item_id(cooldown_ring_id))
		return;
	if (!checkmagiccost(cooldown_ring_id) || !checkbunny(cooldown_ring_id))
		return;
	itemdata const& cdring = itemsbuf.get(cooldown_ring_id);
	if (!data.max_cooldown && !(cdring.flags & item_flag1))
		return; // don't affect items already at 0 cooldown unless flag is set
	zfix max_cd = data.max_cooldown;
	max_cd += cdring.misc1;
	max_cd *= cdring.misc2;
	if (cdring.misc3) // a Divide of 0 is treated as 1 (see item editor)
		max_cd /= cdring.misc3;
	max_cd.doMax(0); // no negatives
	max_cd += cdring.misc4;
	
	int new_cd = max_cd.doMax(0).getCeil(); // no negatives
	if (data.max_cooldown == new_cd) // didn't change at all
		return;
	if (cdring.flags & item_flag2) // strictly decrease
		if (new_cd >= data.max_cooldown)
			return;
	if (cdring.flags & item_flag3) // strictly increase
		if (new_cd <= data.max_cooldown)
			return;
	
	data.max_cooldown = new_cd;
	data.cooldown_ring_id = cooldown_ring_id; // store the ID to maybe pay magic cost later
}
cooldown_data calc_item_cooldown(int item_id)
{
	if (invalid_item_id(item_id))
		return {};
	cooldown_data data;
	
	data.max_cooldown = data.base_cooldown = get_item_data(item_id).cooldown;
	apply_cooldown_ring(data);
	
#ifdef IS_PLAYER
	data.cooldown = Hero.item_cooldown.get(item_id);
#else
	data.cooldown = data.max_cooldown - (subscr_item_clk % (data.max_cooldown+1));
#endif
	return data;
}

int ButtonItemData::get_family() const
{
	if (invalid_item_id(id))
		return -1;
	return get_item_data(id).type;
}

// returns an `itemdata` from `itemsbuf`
// If an invalid ID is given, a reference to a blank `itemdata` is given instead.
itemdata const& get_item_data(int id)
{
	if (invalid_item_id(id))
		return nil_item;
	return itemsbuf.get(id);
}


void run_first_script_of_type([[maybe_unused]] int itype)
{
#ifdef IS_PLAYER
	for (int32_t q = 0; q < itemsbuf.capacity(); ++q)
	{
		auto const& itm = itemsbuf.get(q);
		if (itm.type == itype)
		{
			if (itm.scrconfig.script && !(FFCore.doscript(ScriptType::Item, q) && get_qr(qr_ITEMSCRIPTSKEEPRUNNING)) ) 
			{
				FFCore.reset_script_engine_data(ScriptType::Item, q);
				ZScriptVersion::RunScript(ScriptType::Item, itm.scrconfig.script, q);
				// If it's still running, itemScriptEngine continues it, and releases this when it ends.
				if (!(FFCore.doscript(ScriptType::Item, q) && get_qr(qr_ITEMSCRIPTSKEEPRUNNING)))
					FFCore.deallocateAllScriptOwned(ScriptType::Item, q);
			}
			break;
		}
	}
#endif
}


// For deleting / moving quest items, updating references to affected items
static void update_quest_items(std::map<size_t, size_t> changes)
{
	// TODO: This will take a lot of work, and won't help any hardcoded item IDs.
	// For now just going to warn that Items won't be updated;
	// can come back to this later when more Item hardcodes have been removed.
	// -Em
	
	for (auto it = changes.begin(); it != changes.end();) // trim non-changes
	{
		if (it->first == it->second)
			it = changes.erase(it);
		else ++it;
	}
	if (changes.empty())
		return;
	
	mark_save_dirty();
}
void delete_quest_items(std::function<bool(itemdata const&)> proc)
{
	size_t del_count = 0;
	std::map<size_t, size_t> changes;
	auto& cont = itemsbuf.mut_inner();
	size_t sz = cont.size();
	auto it = cont.begin();
	for (size_t q = 0; q < sz; ++q)
	{
		if (proc(*it))
		{
			it = cont.erase(it);
			changes[q] = -1;
			++del_count;
		}
		else
		{
			++it;
			if (del_count)
				changes[q] = q - del_count;
		}
	}
	update_quest_items(changes);
}
void delete_quest_items(size_t idx)
{
	if (unsigned(idx) >= itemsbuf.capacity()) return;
	std::map<size_t, size_t> changes;
	auto& cont = itemsbuf.mut_inner();
	size_t sz = cont.size();
	auto it = cont.begin();
	for (size_t q = 0; q < sz; ++q)
	{
		if (q == idx)
		{
			it = cont.erase(it);
			changes[q] = -1;
		}
		else
		{
			++it;
			if (q > idx)
				changes[q] = q - 1;
		}
	}
	update_quest_items(changes);
}
void swap_quest_items(size_t idx1, size_t idx2)
{
	if (invalid_item_id(idx1) ||
		invalid_item_id(idx2) ||
		idx1 == idx2) return;
	zc_swap_mv(itemsbuf[idx1], itemsbuf[idx2]);
	update_quest_items({{idx1, idx2},{idx2, idx1}});
}

