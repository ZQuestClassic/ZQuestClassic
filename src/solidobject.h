#pragma once

#include "base/zfix.h"
#include "zalleg/zalleg.h"

class solid_object;

bool collide_object(solid_object const* obj);
bool collide_object(zfix tx, zfix ty, zfix tw, zfix th, solid_object const* ign = nullptr);
void draw_solid_objects(BITMAP *dest, int32_t x, int32_t y, int32_t col);
void draw_solid_objects_a5(int32_t x, int32_t y, ALLEGRO_COLOR col);
void setCurObject(solid_object* obj);

class solid_object
{
public:
	zfix x, y, vx, vy;
	zfix old_x, old_y, old_x2, old_y2;
	int32_t hit_width=16,hit_height=16;
	int32_t hxofs = 0, hyofs = 0; // hit offset
	int32_t sxofs = 0, syofs = 0, sxsz_ofs = 0, sysz_ofs = 0;
	int32_t solidflags = 0, dir = -1;
	bool switch_hooked = false;
	
	virtual bool setSolid(bool set);
	virtual bool getSolid() const;
	virtual void updateSolid();
	void setTempNonsolid(bool set);
	bool getTempNonsolid() const;
	
	virtual bool collide(solid_object const* other) const;
	virtual bool collide(zfix tx, zfix ty, zfix tw, zfix th) const;
	virtual bool collide_old(zfix tx, zfix ty, zfix tw, zfix th) const;
	
	void draw(BITMAP *dest, int32_t tx, int32_t ty, int32_t col);
	void draw_a5(int32_t tx, int32_t ty, ALLEGRO_COLOR col);
	virtual void solid_update(bool push = true);
	virtual void solid_push(solid_object* pusher);
	//Overload to do damage to Hero on pushing them
	virtual void doContactDamage([[maybe_unused]] int32_t hdir){}
	//Overload to give 'riding sideview platform' behaviors
	virtual bool sideview_mode() const {return false;}
protected:
	bool solid = false;
	bool ignore_solid_temp = false;
	void solid_push_int(solid_object const* obj, zfix& dx, zfix& dy, int32_t& hdir, bool can_platform);
	int32_t push_dir() const;
	
	virtual bool is_unpushable() const {return false;}
};
