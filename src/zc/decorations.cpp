#include "core/qrs.h"
#include "sprite.h"
#include "zc/decorations.h"
#include "hero_tiles.h"
#include "zc/zelda.h"
#include "zc/maps.h"
#include "zalleg/zsys.h"
#include "zc/hero.h"
#include "sprite_data.h"

decoration::decoration(zfix X,zfix Y,int32_t Id,int32_t Clk, int32_t wpnSpr) : sprite()
{
	x=X;
	y=Y;
	screen_spawned=current_screen=get_screen_for_world_xy(x.getInt(), y.getInt());
	id=Id;
	clk=Clk;
	misc = 0;
	yofs = (get_qr(qr_OLD_DRAWOFFSET)?playing_field_offset:original_playing_field_offset);
	if(get_qr(qr_DECO_2_YOFFSET)) yofs -= 2;
	the_deco_sprite = vbound(wpnSpr,0,MAXSPRITES-1);
}

decoration::~decoration() {}

int32_t dGrassClippings::ft[3][4][4];
int32_t dHammerSmack::ft[2][4][3];

// The offset and flip of each piece, for each frame: [piece][frame][x/y/flip].
static constexpr int cut_plant_frames[4][8][3] =
{
	{{6, 6, 0}, {6, 9, 0}, {7, 11, 1}, {7, 13, 0}, {9, 15, 0}, {10, 16, 0}, {11, 18, 0}, {4, 19, 1}},
	{{-4, 3, 0}, {-1, 4, 0}, {0, 5, 0}, {1, 5, 1}, {-2, 5, 1}, {-6, 5, 0}, {-7, 4, 0}, {-9, 2, 1}},
	{{10, 2, 1}, {7, 3, 1}, {4, 5, 1}, {5, 5, 0}, {8, 9, 0}, {9, 9, 0}, {12, 9, 1}, {6, 16, 0}},
	{{4, -4, 0}, {4, -6, 0}, {2, -7, 0}, {1, -8, 3}, {0, -9, 0}, {-1, -11, 0}, {-2, -14, 0}, {-3, -16, 0}},
};

dCutPlant::dCutPlant(zfix X, zfix Y, int32_t Id, int32_t Clk, int32_t wpnSpr, int default_sprite)
	: decoration(X, Y, Id, Clk, wpnSpr), ox(X), oy(Y), default_sprite(default_sprite)
{
}

bool dCutPlant::animate(int32_t)
{
	return (clk++>=24);
}

void dCutPlant::draw(BITMAP *dest)
{
	if(screenscrolling)
	{
		clk=128;
		return;
	}

	auto const& wspr = sprite_data_buf.get(the_deco_sprite ? the_deco_sprite : default_sprite);
	cs = wspr.cs();

	int frame = int(float(clk-1)/3);
	for (int i = 0; i < 4; ++i)
	{
		x = ox + cut_plant_frames[i][frame][0];
		y = oy + cut_plant_frames[i][frame][1];
		flip = cut_plant_frames[i][frame][2];
		tile = wspr.tile*4 + i;
		decoration::draw8(dest);
	}
}

dBushLeaves::dBushLeaves(zfix X, zfix Y, int32_t Id, int32_t Clk, int32_t wpnSpr)
	: dCutPlant(X, Y, Id, Clk, wpnSpr, iwBushLeaves)
{
}

dFlowerClippings::dFlowerClippings(zfix X, zfix Y, int32_t Id, int32_t Clk, int32_t wpnSpr)
	: dCutPlant(X, Y, Id, Clk, wpnSpr, iwFlowerClippings)
{
}


comboSprite::comboSprite(zfix X,zfix Y,int32_t Id,int32_t Clk, int32_t wpnSpr) :
	decoration(X,Y,Id,Clk)
{
	id=Id;
	clk=Clk;
	
	the_deco_sprite = vbound(wpnSpr,0,MAXSPRITES-1);
	auto const& wspr = sprite_data_buf.get(the_deco_sprite);
	tframes = wspr.frames;
	spd = wspr.speed;
}

bool comboSprite::animate(int32_t)
{
	auto const& wspr = sprite_data_buf.get(the_deco_sprite);
	return (clk++ >= wspr.total_duration());
}

void comboSprite::realdraw(BITMAP *dest, int32_t draw_what)
{
	if(misc!=draw_what || the_deco_sprite < 0)
		return;
	
	auto const& wspr = sprite_data_buf.get(the_deco_sprite);
	int32_t t = wspr.tile;
	int32_t fr = zc_max(1,wspr.frames);
	int32_t spd = zc_max(1,wspr.speed);
	cs = wspr.csets&15;
	flip=0;
	
	tile = t+(((clk-1)/spd)%fr);
	
	decoration::draw(dest);
}

void comboSprite::draw(BITMAP *dest)
{
	realdraw(dest,0);
}

void comboSprite::draw2(BITMAP *dest)
{
	realdraw(dest,1);
}

dGrassClippings::dGrassClippings(zfix X,zfix Y,int32_t Id,int32_t Clk, int32_t wpnSpr) : decoration(X,Y,Id,Clk)
{
	ox=X;
	oy=Y;
	id=Id;
	clk=Clk;
	the_deco_sprite = vbound(wpnSpr,0,MAXSPRITES-1);
	static bool initialized=false;
	if(!initialized)
	{
		initialized=true;
		
		ft[0][0][0]=1;
		ft[0][0][1]=0;
		ft[0][0][2]=1;
		ft[0][0][3]=0;
		ft[0][1][0]=-1;
		ft[0][1][1]=4;
		ft[0][1][2]=1;
		ft[0][1][3]=0;
		ft[0][2][0]=-5;
		ft[0][2][1]=2;
		ft[0][2][2]=0;
		ft[0][2][3]=1;
		ft[0][3][0]=-8;
		ft[0][3][1]=0;
		ft[0][3][2]=0;
		ft[0][3][3]=1;
		
		ft[1][0][0]=3;
		ft[1][0][1]=-4;
		ft[1][0][2]=0;
		ft[1][0][3]=1;
		ft[1][1][0]=8;
		ft[1][1][1]=-5;
		ft[1][1][2]=3;
		ft[1][1][3]=1;
		ft[1][2][0]=8;
		ft[1][2][1]=-5;
		ft[1][2][2]=3;
		ft[1][2][3]=0;
		ft[1][3][0]=8;
		ft[1][3][1]=-5;
		ft[1][3][2]=0;
		ft[1][3][3]=1;
		
		ft[2][0][0]=8;
		ft[2][0][1]=1;
		ft[2][0][2]=0;
		ft[2][0][3]=1;
		ft[2][1][0]=10;
		ft[2][1][1]=4;
		ft[2][1][2]=1;
		ft[2][1][3]=1;
		ft[2][2][0]=15;
		ft[2][2][1]=3;
		ft[2][2][2]=0;
		ft[2][2][3]=0;
		ft[2][3][0]=16;
		ft[2][3][1]=5;
		ft[2][3][2]=0;
		ft[2][3][3]=1;
	}
}

bool dGrassClippings::animate(int32_t)
{
	return (clk++>=12);
}

void dGrassClippings::draw(BITMAP *dest)
{
	if(screenscrolling)
	{
		clk=128;
		return;
	}
	
	int32_t t=0;
	
	auto const& wspr = sprite_data_buf.get(the_deco_sprite ? the_deco_sprite : iwGrassClippings);
	t = wspr.tile;
	cs = wspr.cs();
	
	for(int32_t i=0; i<3; ++i)
	{
		x=ox+ft[i][int32_t(float(clk-1)/3)][0];
		y=oy+ft[i][int32_t(float(clk-1)/3)][1];
		flip=ft[i][int32_t(float(clk-1)/3)][2];
		tile=(t+(ft[i][int32_t(float(clk-1)/3)][3]))*4+i;
		decoration::draw8(dest);
	}
}

dHammerSmack::dHammerSmack(zfix X,zfix Y,int32_t Id,int32_t Clk, int32_t wpnSpr) : decoration(X,Y,Id,Clk)
{
	ox=X;
	oy=Y;
	id=Id;
	clk=Clk;
	the_deco_sprite = vbound(wpnSpr,0,MAXSPRITES-1);
	static bool initialized=false;
	if(!initialized)
	{
		initialized=true;
		
		ft[0][0][0]=-5;
		ft[0][0][1]=-4;
		ft[0][0][2]=0;
		ft[0][1][0]=-4;
		ft[0][1][1]=-3;
		ft[0][1][2]=1;
		ft[0][2][0]=-5;
		ft[0][2][1]=-4;
		ft[0][2][2]=1;
		ft[0][3][0]=-8;
		ft[0][3][1]=-7;
		ft[0][3][2]=1;
		
		ft[1][0][0]=3;
		ft[1][0][1]=-4;
		ft[1][0][2]=0;
		ft[1][1][0]=5;
		ft[1][1][1]=-3;
		ft[1][1][2]=1;
		ft[1][2][0]=6;
		ft[1][2][1]=-4;
		ft[1][2][2]=1;
		ft[1][3][0]=9;
		ft[1][3][1]=-7;
		ft[1][3][2]=1;
	}
	
	wpnid = get_item_data(current_item_id(itype_hammer)).wpn_sprites[1];
}

bool dHammerSmack::animate(int32_t)
{
	return (clk++>=12);
}

void dHammerSmack::draw(BITMAP *dest)
{
	if(screenscrolling)
	{
		clk=128;
		return;
	}
	
	auto const& wspr = sprite_data_buf.get(wpnid);
	int32_t t = wspr.tile;
	cs = wspr.cs();
	flip=0;
	
	for(int32_t i=0; i<2; ++i)
	{
		x=ox+ft[i][int32_t(float(clk-1)/3)][0];
		y=oy+ft[i][int32_t(float(clk-1)/3)][1];
		tile=t*4+i+(ft[i][int32_t(float(clk-1)/3)][2]*2);
		decoration::draw8(dest);
	}
}

dTallGrass::dTallGrass(zfix X,zfix Y,int32_t Id,int32_t Clk, int32_t wpnSpr) : decoration(X,Y,Id,Clk,wpnSpr)
{
	id=Id;
	clk=Clk;
}

bool dTallGrass::animate(int32_t)
{
	if(HeroZ()>8 || HeroFakeZ()>8) return true;
	bool g1 = isGrassType(COMBOTYPE(HeroX(),HeroY()+15)), g2 = isGrassType(COMBOTYPE(HeroX()+15,HeroY()+15));
	if(get_qr(qr_BUSHESONLAYERS1AND2))
	{
		g1 = g1 || isGrassType(COMBOTYPEL(1,HeroX(),HeroY()+15)) || isGrassType(COMBOTYPEL(2,HeroX(),HeroY()+15));
		g2 = g2 || isGrassType(COMBOTYPEL(1,HeroX()+15,HeroY()+15)) || isGrassType(COMBOTYPEL(2,HeroX()+15,HeroY()+15));
	}
	return !(g1&&g2);
}

void dTallGrass::draw(BITMAP *dest)
{
	if(HeroIsInvisible())
		return;
		
	int32_t t=0;
	auto const& wspr = sprite_data_buf.get(the_deco_sprite ? the_deco_sprite : iwTallGrass);
	t = wspr.tile*4;
	cs = wspr.cs();
	
	flip=0;
	x=HeroX();
	y=HeroY()+10;
	
//  if (BSZ)
	if(zinit.heroAnimationStyle==las_bszelda)
	{
		tile=t+(anim_3_4(HeroLStep(),7)*2);
	}
	else
	{
		tile=t+((HeroLStep()>=6)?2:0);
	}
	
	decoration::draw8(dest);
	x+=8;
	++tile;
	decoration::draw8(dest);
}

dRipples::dRipples(zfix X,zfix Y,int32_t Id,int32_t Clk, int32_t wpnSpr) : decoration(X,Y,Id,Clk,wpnSpr)
{
	id=Id;
	clk=Clk;
}

bool dRipples::animate(int32_t)
{
	clk++;
	if (get_qr(qr_SHALLOW_SENSITIVE))
	{
		if (HeroZ() == 0 && HeroFakeZ() == 0 && HeroAction() != swimming && HeroAction() != sideswimming && HeroAction() != sideswimhit && HeroAction() != sideswimattacking && HeroAction() != isdiving && HeroAction() != drowning)
		{
			/*
			return !((FFORCOMBOTYPE(HeroX()+11,HeroY()+15)==cSHALLOWWATER || iswater_type(FFORCOMBOTYPE(HeroX()+11,HeroY()+15)))
			&& (FFORCOMBOTYPE(HeroX()+4,HeroY()+15)==cSHALLOWWATER || iswater_type(FFORCOMBOTYPE(HeroX()+4,HeroY()+15)))
			&& (FFORCOMBOTYPE(HeroX()+11,HeroY()+9)==cSHALLOWWATER || iswater_type(FFORCOMBOTYPE(HeroX()+11,HeroY()+9)))
			&& (FFORCOMBOTYPE(HeroX()+4,HeroY()+9)==cSHALLOWWATER || iswater_type(FFORCOMBOTYPE(HeroX()+4,HeroY()+9))));
			*/
			
			return !(iswaterex_z3(FFORCOMBO(HeroX()+11,HeroY()+15), -1, HeroX()+11,HeroY()+15, false, false, true, true)
			&& iswaterex_z3(FFORCOMBO(HeroX()+4,HeroY()+15), -1, HeroX()+4,HeroY()+15, false, false, true, true)
			&& iswaterex_z3(FFORCOMBO(HeroX()+11,HeroY()+9), -1, HeroX()+11,HeroY()+9, false, false, true, true)
			&& iswaterex_z3(FFORCOMBO(HeroX()+4,HeroY()+9), -1, HeroX()+4,HeroY()+9, false, false, true, true));
		}
		return true;
	}
	else
	{
		return ((COMBOTYPE(HeroX(),HeroY()+15)!=cSHALLOWWATER)||
			(COMBOTYPE(HeroX()+15,HeroY()+15)!=cSHALLOWWATER) || HeroZ() != 0 || HeroFakeZ() != 0);
	}
}

void dRipples::draw(BITMAP *dest)
{
	if(HeroIsInvisible())
		return;
	
	int32_t t=0;
	
	auto const& wspr = sprite_data_buf.get(the_deco_sprite ? the_deco_sprite : iwRipples);
	t = wspr.tile*4;
	cs = wspr.cs();
	
	flip=0;
	x=HeroX();
	y=HeroY()+10;
	tile=t+(((clk/8)%3)*2);
	decoration::draw8(dest);
	x+=8;
	++tile;
	decoration::draw8(dest);
}

dHover::dHover(zfix X,zfix Y,int32_t Id,int32_t Clk, [[maybe_unused]] int32_t wpnSpr) : decoration(X,Y,Id,Clk)
{
	id=Id;
	clk=Clk;
	wpnid = get_item_data(current_item_id(itype_hoverboots)).wpn_sprites[0];
}

void dHover::draw(BITMAP *dest)
{
	auto const& wspr = sprite_data_buf.get(wpnid);
	int32_t t = wspr.tile*4;
	cs = wspr.cs();
	flip=0;
	x=HeroX();
	y=HeroY()+10-HeroZ()-HeroFakeZ();
	tile=t+(((clk/8)%3)*2);
	decoration::draw8(dest);
	x+=8;
	++tile;
	decoration::draw8(dest);
}

bool dHover::animate(int32_t)
{
	clk++;
	return HeroHoverClk()<=0;
}

dDivineProtectionShield::dDivineProtectionShield(zfix X,zfix Y,int32_t Id,int32_t Clk) : decoration(X,Y,Id,Clk)
{
	id=Id;
	clk=Clk;
}

bool dDivineProtectionShield::animate(int32_t)
{
	clk++;
	return HeroDivineProtectionShieldClk()<=0;
}

void dDivineProtectionShield::realdraw(BITMAP *dest, int32_t draw_what)
{
	if(misc!=draw_what)
	{
		return;
	}
	
	auto const& divine_prot = get_item_data(current_item_id(itype_divineprotection));
	int32_t fb;
	if (misc == 0)
	{
		if (auto v = divine_prot.wpn_sprites[4])
			fb = v;
		else fb = iwDivineProtectionShieldFront;
	}
	else if (auto v = divine_prot.wpn_sprites[9])
		fb = v;
	else fb = iwDivineProtectionShieldBack;
	auto const& wspr = sprite_data_buf.get(fb);
	int32_t t = wspr.tile;
	int32_t fr = wspr.frames;
	int32_t spd = wspr.speed;
	cs = wspr.cs();
	flip=0;
	bool flickering = (divine_prot.flags & item_flag4) != 0;
	bool translucent = (divine_prot.flags & item_flag3) != 0;
	
	if(((HeroDivineProtectionShieldClk()&0x20)||(HeroDivineProtectionShieldClk()&0xF00))&&(!flickering ||((misc==1)?(global_frame&1):(!(global_frame&1)))))
	{
		drawstyle=translucent?1:0;
		x=HeroX()-8;
		y=HeroY()-8-HeroZ()-HeroFakeZ();
		tile=t;
		
		if(fr>0&&spd>0)
		{
			tile+=((clk/spd)%fr);
		}
		
		decoration::draw(dest);
		x+=16;
		tile+=fr;
		decoration::draw(dest);
		x-=16;
		y+=16;
		tile+=fr;
		decoration::draw(dest);
		x+=16;
		tile+=fr;
		decoration::draw(dest);
	}
}

void dDivineProtectionShield::draw(BITMAP *dest)
{
	realdraw(dest,0);
}

void dDivineProtectionShield::draw2(BITMAP *dest)
{
	realdraw(dest,1);
}

//

customWalkSprite::customWalkSprite(zfix X,zfix Y,int32_t Id,int32_t Clk, int32_t wpnSpr) :
	comboSprite(X,Y,Id,Clk,wpnSpr), bits(0)
{}

bool customWalkSprite::animate(int32_t)
{
	if(bits&0b01)
		bits &= ~0b01;
	else return true;
	if(!(bits & 0b10))
		return false;
	auto const& wspr = sprite_data_buf.get(the_deco_sprite);
	clk = (clk+1) % wspr.total_duration();
	return false;
}

void customWalkSprite::realdraw(BITMAP *dest, int32_t draw_what)
{
	if(misc!=draw_what || the_deco_sprite < 0)
		return;
	bits |= 0b10;
	
	auto const& wspr = sprite_data_buf.get(the_deco_sprite);
	int32_t t=wspr.tile;
	int32_t fr=zc_max(1,wspr.frames);
	int32_t spd=zc_max(1,wspr.speed);
	cs=wspr.csets&15;
	flip=0;
	x=HeroX();
	y=HeroY()+2;
	
	tile = t+((clk/spd)%fr);
	
	decoration::draw(dest);
}

void customWalkSprite::run_sprite(int32_t newSprite)
{
	bits |= 0b01; //ready to animate once more
	if(newSprite != the_deco_sprite)
	{
		clk = 0;
		bits &= ~0b10; //has not drawn first frame of new sprite yet
		the_deco_sprite = newSprite;
	}
}

