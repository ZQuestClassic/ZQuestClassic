#pragma once

#include "zalleg/zalleg.h"
#include "base/headers.h"
#include "core/zdefs.h"
#include <set>
#include <map>
#include "solidobject.h"
#include "core/cpos_info.h"
#include "base/containers.h"

struct itemdata;
struct newcombo;
using std::map;

extern bool freeze_holdup, freeze_message, freeze_general, freeze_ffc;
extern int32_t fadeclk;
extern int32_t global_frame;
extern bool BSZ;
extern int32_t conveyclk;
extern byte newconveyorclk;

extern byte sprite_flicker_color;
extern byte sprite_flicker_transp_passes;

//Sprite Offscreen Bits
#define SPRITE_MOVESOFFSCREEN 0x01

// Forward reference
class refInfo;

class sprite : public solid_object
{
public:
	static sprite* getByUID(int32_t uid);
	static void reset_uid_counter();

    //unique sprite ID
    int32_t uid = 0;
    int32_t getUID()
    {
		if (!uid)
			registerUID();
        return uid;
    }
	void registerUID();
	void reassignUid(int32_t new_uid);
	// Unregisters this sprite's uid and returns it, so another sprite can take it over with
	// reassignUid. Returns 0 if it had none.
	int32_t takeUID();

	sprite* parent = nullptr;
	std::vector<sprite*> children;
	bool isolated_freeze_viewport = false;
	void setParent(sprite* s)
	{
		if (parent)
			util::remove_if_exists(parent->children, this);
		parent = s;
		if (parent)
			parent->children.push_back(this);
	}

    uint8_t screen_spawned = -1, current_screen = -1;
    zfix z,fall,fakefall,fakez;
    int32_t tile = 0, shadowtile = 0, cs = 0, flip = 0, c_clk = 0, clk = 0, misc = 0;
    int16_t flickercolor = -1;
	int16_t flickertransp = -1;
	zfix xofs,yofs,zofs;
    zfix shadowxofs,shadowyofs;
    // no hzofs - it's always equal to zofs.
    /*
     * hit z-height
     * Hzsz is how "tall" a sprite is.
     * To jump over a sprite, you must be higher than its z+hzsz.
     * Enemies have hzsz of 0 so that Hero can jump over them (see LA.)
     */
    int32_t hzsz = 1;
	// tile width
    int32_t txsz = 1;
	// tile height
	int32_t tysz = 1;
    // Specific to the sprite subclass. For items, this is the item type. For weapons, it's the weapon type. etc.
    // Not unique. For a unique identifer, use "getUID()".
    // If negative, the sprite will not render.
    int32_t id = -1;
    zfix slopeid;
    byte onplatid = 0;
    bool angular = false;
    // True if sprite is an enemy or an enemy weapon. Only used to freeze these sprites when `freeze_holdup`
    // is true (which is when the player is holding up an item)
    bool can_freeze_from_holdup = false;
    bool is_frozen = false;
    bool is_within_freeze_viewport = true;
    double angle = 0; // TODO: bad for replays
    int32_t lasthit = 0, lasthitclk = 0;
    int32_t dummy_int[10] = {};
    float dummy_float[10] = {};
    bool dummy_bool[10] = {};
    int32_t drawstyle = 0;                                          //0=normal, 1=translucent, 2=cloaked
    int32_t extend = 0;
    // Scripting additions
    int32_t miscellaneous[32] = {};
    int script_no_colldet = 0;
    int32_t wpnsprite = 0; //wpnsprite is new for 2.6 -Z
    dword scriptflag = 0;
	script_config scrconfig;
    int32_t scripttile = -1;
    signed char scriptflip = -1;
    bool do_animation = true;
    int32_t rotation = 0;
    int32_t scale = 0;
    move_flags moveflags = move_none;
    byte drawflags = 0;
	byte knockbackflags = 0;
	byte screenedge = 0;
	int32_t scriptshadowtile = -1;
#define FLAG_NOSLIDE 0x01
#define FLAG_NOSCRIPTKNOCKBACK 0x02
	byte knockbackSpeed = 4;
	int32_t script_knockback_clk = 0;
	int32_t script_knockback_speed = 0;
	int32_t pit_pulldir = -1; // Pitfall pull direction
	int32_t pit_pullclk = 0; // Pitfall pull clk
	int32_t fallclk = 0; // Pitfall fall clk
	int32_t fallCombo = 0; // Pitfall fallen combo
	int32_t o_tile = 0;
	int32_t o_cset = 0; // Storage var for an old cset; used by pitfalls
	int32_t drownclk = 0; // Pitfall fall clk
	int32_t drownCombo = 0; // Pitfall fallen combo
	bool isspawning = false;
	bool can_flicker = true;
	bool hide_hitbox = false;
    bool behind = false;
	int invis_timer = 0;
	
	word spr_shadow = iwShadow, spr_death = iwDeath, spr_spawn = iwSpawn;
	int16_t spr_death_anim_clk = 0, spr_spawn_anim_clk = 0;
	byte spr_death_anim_frm = 0, spr_spawn_anim_frm = 0;
	
	byte glowRad = 0, glowShape = 0;
	int32_t glowOffset = 0;
	
	int32_t ignore_delete = 0;
	// While `defer_delete` is set, a sprite_list that deletes this sprite only removes it from the list
	// and sets `delete_deferred`. See DeferSpriteDelete.
	bool defer_delete = false;
	bool delete_deferred = false;
	
	zfix custom_gravity, custom_terminal_v;

	// How far (in pixels) past the viewport this sprite's engine logic runs before suspending. Disabled if 0.
	int32_t viewport_suspend_range = 0;
	// How far (in pixels) past the viewport this sprite can travel before despawning. Disabled if 0.
	int32_t viewport_despawn_range = 0;

    sprite();
    sprite(sprite const & other);
    // Copies every field, including the uid and parent.
    sprite& operator=(sprite const&) = default;
    sprite(zfix X,zfix Y,int32_t T,int32_t CS,int32_t F,int32_t Clk,int32_t Yofs);
    virtual ~sprite();
	virtual void handle_sprlighting();
    virtual void draw(BITMAP* dest);                        // main layer
    virtual void drawzcboss(BITMAP* dest);                        // main layer
    virtual void draw8(BITMAP* dest);                       // main layer
    virtual void drawcloaked(BITMAP* dest);                 // main layer
	virtual bool can_drawshadow() const;
    virtual void drawshadow(BITMAP* dest, bool translucent);// main layer
    virtual void draw2(BITMAP* dest);                       // top layer for special needs
    virtual void drawcloaked2(BITMAP* dest);                // top layer for special needs
    virtual bool animate(int32_t index);
	virtual void post_animate();
	// Counts down InvisibleTimer and NoCollisionTimer.
	void tick_timers();
	virtual void on_freeze() {}
	virtual void on_unfreeze() {}
	//virtual void solid_push(solid_object* pusher);
	
	virtual bool hardcoded_sideview_hitbox() const;
	virtual bool uses_sideview_platforms() const;
	virtual bool on_sideview_solid() const;
    virtual newcombo const* check_conveyor();
	virtual int32_t get_pit(); //Returns combo ID of pit that sprite WOULD fall into; no side-effects
	virtual int32_t check_pits(); //Returns combo ID of pit fallen into; 0 for not fallen.
	virtual int32_t check_water(); //Returns combo ID of pit fallen into; 0 for not fallen.
    int32_t real_x(zfix fx);
    int32_t real_y(zfix fy);
    int32_t real_ground_y(zfix fy);
    int32_t real_z(zfix fz);
    int32_t fake_z(zfix fz);
	zfix total_z() const;
	zfix center_y() const;
    virtual bool hit();
    virtual bool hit(sprite *s);
    virtual bool hit(int32_t tx,int32_t ty,int32_t tz,int32_t txsz,int32_t tysz,int32_t tzsz);
    virtual bool hit(int32_t tx,int32_t ty,int32_t txsz,int32_t tysz);
    
    virtual int32_t hitdir(int32_t tx,int32_t ty,int32_t txsz,int32_t tysz,int32_t dir);
    virtual void move(zfix dx,zfix dy);
    virtual void move(zfix s);
	virtual bool knockback(int32_t time, int32_t dir, int32_t speed);
	virtual bool runKnockback();
    void explode(int32_t mode);
	bool getCanFlicker();
	void setCanFlicker(bool v);
	
	// zfix returns in px/frame^2 and px/frame
	// _fall returns modified by *100 and cast to int
	virtual zfix get_gravity(bool skip_custom = false) const;
	virtual zfix get_terminalv(bool skip_custom = false) const;
	virtual int32_t get_grav_fall() const;
	virtual int32_t get_terminalv_fall() const;
	bool handle_termv();
	
	virtual void update_current_screen();
	
	virtual int32_t run_script(int32_t mode);
	
	virtual ALLEGRO_COLOR hitboxColor(byte opacity = 255) const;
	virtual void draw_hitbox();
	
	//Script helper funcs
	virtual optional<ScriptType> get_scrtype() const {return nullopt;}

	bool is_beyond_viewport_suspend_range() const;
	bool is_beyond_viewport_despawn_range() const;
	bool is_beyond_region_despawn_range() const;
};

enum //run_script modes
{
	MODE_NORMAL,
	MODE_WAITDRAW
};

#define SLMAX 255*(511*4)+1

// Use this around code that runs a sprite's logic or script, which can remove that sprite from its
// sprite_list. The sprite is then deleted at the end of this object's scope, instead of right away.
class DeferSpriteDelete
{
public:
	explicit DeferSpriteDelete(sprite* spr) : spr(spr), was_deferred(spr->defer_delete)
	{
		spr->defer_delete = true;
	}
	~DeferSpriteDelete()
	{
		spr->defer_delete = was_deferred;
		if (!was_deferred && spr->delete_deferred)
			delete spr;
	}
	DeferSpriteDelete(const DeferSpriteDelete&) = delete;
	DeferSpriteDelete& operator=(const DeferSpriteDelete&) = delete;

private:
	sprite* spr;
	bool was_deferred;
};

struct SpriteSorter
{
	bool operator()(sprite* s1, sprite* s2) const;
};
class sprite_list
{
    sprite *sprites[SLMAX];
    int32_t count;
	int32_t active_iterator;
	int32_t max_sprites;

	void remove_at(int32_t index);
    
public:
    sprite_list();
    
    void clear(bool force = false);
    sprite *spr(int32_t index);
	int32_t find(sprite *spr);
    bool swap(int32_t a,int32_t b);
    // TODO(crash): add [[nodiscard]] to this.
    bool add(sprite *s);
    // removes pointer from list but doesn't delete it
    bool remove(sprite *s);
    zfix getX(int32_t j);
    zfix getY(int32_t j);
    int32_t getID(int32_t j);
	int32_t getMax() {return max_sprites;}
	void setMax(int32_t max) {max_sprites = (max < SLMAX ? max : SLMAX);}
    bool del(int32_t index, bool force = false);
	bool del(sprite* spr, bool force = false);
    void draw(BITMAP* dest,bool lowfirst);
    void drawshadow(BITMAP* dest,bool translucent, bool lowfirst);
	void draw_smooth_maze(BITMAP* dest);
	void drawshadow_smooth_maze(BITMAP* dest, bool translucent);
    void draw2(BITMAP* dest,bool lowfirst);
    void drawcloaked2(BITMAP* dest,bool lowfirst);
    void animate();
	void solid_push(solid_object* pusher);
    void check_conveyor();
	void run_script(int32_t mode);
    int32_t Count() const;
	bool has_space(int32_t space = 1);
    int32_t hit(sprite *s);
    int32_t hit(int32_t x,int32_t y,int32_t z,int32_t xsize, int32_t ysize, int32_t zsize);
    int32_t hit(int32_t x,int32_t y,int32_t xsize, int32_t ysize);
    // returns the number of sprites with matching id
    int32_t idCount(int32_t id, int32_t mask, int32_t screen);
    // returns index of first sprite with matching id, -1 if none found
    int32_t idFirst(int32_t id, int32_t mask);
    // returns index of nth sprite with matching id, -1 if none found
    int32_t idNth(int32_t id, int32_t n, int32_t mask);
    // returns index of last sprite with matching id, -1 if none found
    int32_t idLast(int32_t id, int32_t mask);
    // returns the number of sprites with matching id
    int32_t idCount(int32_t id);
	// returns the number of sprites with matching id, for given screen
    int32_t idCount(int32_t id, int32_t screen);
	// returns the number of sprites matching any id in the set
	int32_t idCount(std::set<int32_t> const& ids);
    // returns index of first sprite with matching id, -1 if none found
    int32_t idFirst(int32_t id);
    // returns index of nth sprite with matching id, -1 if none found
    int32_t idNth(int32_t id, int32_t n);
    // returns index of last sprite with matching id, -1 if none found
    int32_t idLast(int32_t id);
    
	void forEach(std::function<bool(sprite&)> proc);
	// Like forEach, but `proc` can remove any sprite from the list, including the one it was called
	// with (which is deleted after `proc` returns). Don't nest calls for the same list.
	void forEachRemovable(std::function<void(sprite*, int32_t index)> proc);
};

class movingblock : public sprite
{
public:
	int32_t bcombo;
	int32_t oldflag;
	int32_t oldcset;
	int32_t endx, endy;
	bool trigger, bhole;
	byte undercset;
	byte blockLayer;
	zfix step;
	bool force_many;
	bool no_icy;
	bool new_block;
	bool grav_falling;
	
	cpos_info blockinfo;
	
	movingblock();
	void clear();
	void handle_sprlighting() override;
	void set(int32_t X, int32_t Y, int32_t combo, int32_t cset, int32_t layer, int32_t placedfl);
	void push(zfix bx,zfix by,int32_t d,int32_t f);
	void push_new(zfix bx,zfix by,int32_t d,int32_t f,zfix spd);
	bool check_hole() const;
	bool check_side_fall(bool antigrav) const;
	bool active() const;
	virtual bool animate(int32_t index) override;
	virtual void draw(BITMAP *dest) override;
	bool draw(BITMAP *dest, int layer);
private:
	void start_push(zfix bx, zfix by, int d2, int f, zfix spd, bool is_new);
};

class portal : public sprite
{
public:
	int32_t destdmap = -1, destscr = 0, weffect = 0, wsfx = 0;
    int32_t aclk = 0, aframe = 0, aspd = 0, frames = 0;
	int32_t saved_data = 0;
	bool prox_active = false;
	portal();
	portal(int32_t dm, int32_t scr, int32_t gfx, int32_t sfx, int32_t spr);
	~portal();
	virtual bool animate(int32_t);
	void LOADGFX(int32_t spr);
	// Makes this a copy of `from`, but for the uid, so that script pointers to this portal stay good.
	void clear(portal const& from = portal());

private:
	void release_owned_objects();
};

// The Magic Mirror's portal. Only the player has one.
extern portal mirror_portal;

class breakable : public sprite
{
public:
    int32_t aclk, aframe, aspd, frames;
	newcombo const& cmb;
	int32_t dropitem, breaktimer, fromdropset;
	int8_t breaksprtype;
	int32_t breaksfx,breakspr;
	
	breakable(zfix X, zfix Y, zfix Z, newcombo const& cmb, int32_t cset);
	breakable(zfix X, zfix Y, zfix Z, newcombo const& cmb, int32_t cset, int32_t dropitem,
		int32_t fromdropset, int32_t breaksfx, int8_t breaksprtype, int32_t breakspr, int32_t breaktimer);
	
	virtual bool animate(int32_t);
};

class tempsprite_shadow : public sprite
{
public:
	tempsprite_shadow(sprite* parent);
	void draw(BITMAP *dest) override;
};

bool insideRotRect(double x, double y, int32_t x1, int32_t y1, int32_t x2, int32_t y2, int32_t x3, int32_t y3, int32_t x4, int32_t y4);
bool lineLineColl(zfix x1, zfix y1, zfix x2, zfix y2, zfix x3, zfix y3, zfix x4, zfix y4);
bool lineBoxCollision(zfix linex1, zfix liney1, zfix linex2, zfix liney2, zfix boxx, zfix boxy, zfix boxwidth, zfix boxheight);
double comparePointLine(double x, double y, double x1, double x2, double y1, double y2);

void for_every_sprite(std::function<void(sprite&)> proc);
