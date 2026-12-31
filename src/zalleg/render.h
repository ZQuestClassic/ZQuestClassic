#pragma once

#include "allegro5/color.h"
#include "allegro5/shader.h"
#include "zalleg/zalleg.h"
#include "base/headers.h"
#include <vector>
#include <string>
#include <functional>

extern unsigned char info_opacity;

struct Transform
{
	bool operator==(const Transform&) const = default;

	// Fractional positions matter: an item animated at sub-(parent-)pixel speed - the title
	// logo crawl - otherwise moves in whole-pixel steps of uneven cadence, and each parent
	// pixel is several output pixels once scaled to the window.
	float x = 0, y = 0;
	float xscale = 1;
	float yscale = 1;
};

// Row-major 3x3. In practice only translation and scale ever occur (see Transform).
struct Matrix
{
	static Matrix Identity()
	{
		return {.d {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
	}
	static Matrix Translate(float x, float y)
	{
		return {.d {{1, 0, x}, {0, 1, y}, {0, 0, 1}}};
	}
	static Matrix Scale(float w, float h)
	{
		return {.d {{w, 0, 0}, {0, h, 0}, {0, 0, 1}}};
	}

	float d[3][3];

	std::pair<int, int> apply(int x, int y) const
	{
		return {
			d[0][0] * x + d[0][1] * y + d[0][2],
			d[1][0] * x + d[1][1] * y + d[1][2]
		};
	}

	// Like apply, but keeps the fractional result - used when drawing, so sub-pixel
	// positions survive to the draw call instead of snapping to whole pixels.
	std::pair<float, float> apply_f(float x, float y) const
	{
		return {
			d[0][0] * x + d[0][1] * y + d[0][2],
			d[1][0] * x + d[1][1] * y + d[1][2]
		};
	}

	Matrix mul(const Matrix& other) const
	{
		Matrix r;
		auto& a = this->d;
		auto& b = other.d;

		r.d[0][0] = a[0][0]*b[0][0]+a[0][1]*b[1][0]+a[0][2]*b[2][0];
		r.d[0][1] = a[0][0]*b[0][1]+a[0][1]*b[1][1]+a[0][2]*b[2][1];
		r.d[0][2] = a[0][0]*b[0][2]+a[0][1]*b[1][2]+a[0][2]*b[2][2];

		r.d[1][0] = a[1][0]*b[0][0]+a[1][1]*b[1][0]+a[1][2]*b[2][0];
		r.d[1][1] = a[1][0]*b[0][1]+a[1][1]*b[1][1]+a[1][2]*b[2][1];
		r.d[1][2] = a[1][0]*b[0][2]+a[1][1]*b[1][2]+a[1][2]*b[2][2];

		r.d[2][0] = a[2][0]*b[0][0]+a[2][1]*b[1][0]+a[2][2]*b[2][0];
		r.d[2][1] = a[2][0]*b[0][1]+a[2][1]*b[1][1]+a[2][2]*b[2][1];
		r.d[2][2] = a[2][0]*b[0][2]+a[2][1]*b[1][2]+a[2][2]*b[2][2];

		return r;
	}

	Matrix inverse() const
	{
		Matrix r;
		double det = d[0][0] * (d[1][1] * d[2][2] - d[2][1] * d[1][2]) -
					d[0][1] * (d[1][0] * d[2][2] - d[1][2] * d[2][0]) +
					d[0][2] * (d[1][0] * d[2][1] - d[1][1] * d[2][0]);
		double invdet = 1 / det;
		r.d[0][0] = (d[1][1] * d[2][2] - d[2][1] * d[1][2]) * invdet;
		r.d[0][1] = (d[0][2] * d[2][1] - d[0][1] * d[2][2]) * invdet;
		r.d[0][2] = (d[0][1] * d[1][2] - d[0][2] * d[1][1]) * invdet;
		r.d[1][0] = (d[1][2] * d[2][0] - d[1][0] * d[2][2]) * invdet;
		r.d[1][1] = (d[0][0] * d[2][2] - d[0][2] * d[2][0]) * invdet;
		r.d[1][2] = (d[1][0] * d[0][2] - d[0][0] * d[1][2]) * invdet;
		r.d[2][0] = (d[1][0] * d[2][1] - d[2][0] * d[1][1]) * invdet;
		r.d[2][1] = (d[2][0] * d[0][1] - d[0][0] * d[2][1]) * invdet;
		r.d[2][2] = (d[0][0] * d[1][1] - d[1][0] * d[0][1]) * invdet;
		return r;
	}
};

// What a layer on the dialog stack (rti_dialogs) is. The player's renderer uses it to
// center dialogs and to hide popup menus under an open dialog.
enum class RenderTreeItemType
{
	none,
	dialog_a4,
	dialog_a5,
	popup_menu,
};
class RenderTreeItem
{
public:
	string name;
	RenderTreeItemType type = RenderTreeItemType::none;
	bool visible = true;
	// -1 for no transparency.
	int transparency_index = -1;
	ALLEGRO_BITMAP* bitmap = nullptr;
	int bitmap_flags = -1;
	ALLEGRO_COLOR* tint = nullptr;
	bool owned = false, owned_tint = false;
	// When true, a4_bitmap -> bitmap will not happen, and neither will render() (and so
	// render_cb) be called. `bitmap` will still be drawn to the screen.
	bool freeze = false;
	bool dirty = true;
	bool skip_tint = false;
	// Optional shader applied when drawing `bitmap` to the screen. Requires the display to have
	// been created with ALLEGRO_PROGRAMMABLE_PIPELINE.
	ALLEGRO_SHADER* shader = nullptr;
	// Called while `shader` is active, just before drawing, to set its uniforms.
	// (out_w, out_h) is the on-screen size of the destination rect.
	std::function<void(RenderTreeItem* rti, int out_w, int out_h)> shader_prepare;
	// Children of a shader-drawn item are normally baked into its bitmap, at its resolution.
	// A child with `fullres_overlay` set is instead drawn as its own pass over the parent's
	// full output rect, through the parent's `overlay_shader` - keeping the child at its
	// bitmap's full resolution (the title logo under the CRT filter). The overlay shader
	// must handle mapping the child's rect within the parent; `overlay_prepare` is called
	// while it is active to set that up. Falls back to baking when overlay_shader is null.
	// Three caveats, for children of a shader-drawn item only: the child's own `tint` is not
	// consulted (baking ignores tints, and the overlay pass applies the parent's tint - the
	// zc renderer assigns children the parent's tint anyway); overlay children always
	// composite above baked siblings, whatever the child order; and children are only ever
	// *drawn* (baked or composited) - neither path runs their render()/bitmap-create
	// lifecycle (prepare still runs), so a child needs an externally managed `bitmap` or it
	// silently won't draw while its parent has a shader.
	bool fullres_overlay = false;
	ALLEGRO_SHADER* overlay_shader = nullptr;
	std::function<void(RenderTreeItem* rti, RenderTreeItem* child, int out_w, int out_h)> overlay_prepare;
	// Optional non-affine warp appended to world_to_local, in normalized [0,1] local space.
	// Lets mouse coordinates track a shader that spatially distorts this item (e.g. CRT curvature).
	std::function<std::pair<double, double>(double u, double v)> uv_warp;
	// Confine this child to its parent's on-screen rect. The shader paths (baking, overlay)
	// already do this by construction, but a plain child is drawn straight to the screen and
	// can spill past its parent - the title logo painting over the letterbox borders.
	bool clip_to_parent = false;

	RenderTreeItem(std::string name, RenderTreeItem* parent = nullptr);
	virtual ~RenderTreeItem();

	void remove();
	void add_child(RenderTreeItem* child);
	void add_child_before(RenderTreeItem* child, RenderTreeItem* before_child);
	void remove_child(RenderTreeItem* child);
	void remove_children();
	std::vector<RenderTreeItem*>& get_children();
	std::vector<RenderTreeItem*> const& get_children() const;
	bool has_children() const;
	bool has_parent() const;
	void set_size(int width, int height);
	void set_transform(Transform new_transform);
	const Transform& get_transform() const;
	const Matrix& get_transform_matrix();
	std::pair<int, int> world_to_local(int x, int y);
	std::pair<int, int> local_to_world(int x, int y);
	std::pair<int, int> pos();
	std::pair<int, int> rel_mouse();

	// Every frame, each visible render item will call prepare on itself and all its direct children.
	// This function should be used to update any properties of this render item (including visibility).
	virtual void prepare();
	// Whether this item renders in the legacy-conversion pass that precedes the on-screen
	// pass (see render_tree_draw_item), rather than in the on-screen pass itself.
	virtual bool wants_a4_pass() const { return false; }
	// Every frame, each visible, sized (see `width`) render item w/ `freeze` false and `dirty` on will
	// call this function. The `bitmap` will be created (or recreated) to match the `width` and `height`.
	// It will be set as the target bitmap and cleared before `render` is called, so all draw calls made
	// within `render` will draw to `bitmap`.
	virtual void render(bool bitmap_resized);
	// Alternative to subclassing: the default render() invokes this, so owners of a plain item
	// (e.g. from add_dlg_layer) can draw its content by setting a callback and marking `dirty`
	// when their source data changes. Prefer this over drawing into `bitmap` imperatively -
	// content drawn here needs no render_mark_dirty/zc_set_target_bitmap bookkeeping, since
	// the framework itself schedules and observes the redraw.
	std::function<void(RenderTreeItem* rti, bool bitmap_resized)> render_cb;

	// The size of the bitmap the framework creates and renders into (see render). Left at 0
	// for a display-only item - one handed a `bitmap` from outside that is merely drawn, like
	// the title logo: the framework never resizes, recreates, or renders into such a bitmap,
	// whether or not the item is frozen.
	int width = 0;
	int height = 0;

private:
	Transform transform;
	Matrix transform_matrix;
	bool transform_dirty = true;
	Matrix transform_matrix_inverse;
	bool transform_inverse_dirty = true;
	RenderTreeItem* parent = nullptr;
	std::vector<RenderTreeItem*> children;

	void handle_dirty_transform();
	void mark_transform_dirty();
};

class LegacyBitmapRTI : public RenderTreeItem
{
public:
	LegacyBitmapRTI(std::string name, RenderTreeItem* parent = nullptr);
	~LegacyBitmapRTI();

	BITMAP* a4_bitmap = nullptr;
	bool a4_bitmap_rendered_once = false;

	bool wants_a4_pass() const override { return true; }

protected:
	void prepare() override;
	void render(bool) override;

private:
	// Signature of the inputs (pixels, palette, transparency) of the last a4->a5
	// conversion, used to skip re-converting when the result would be identical.
	uint64_t a4_content_hash = 0;
	// The bitmap that signature describes.
	ALLEGRO_BITMAP* a4_content_dest = nullptr;
};

enum class TextJustify {
	left,
	right,
};
enum class TextAlignment {
	top,
	bottom,
};
void render_text(ALLEGRO_BITMAP* bitmap, ALLEGRO_FONT* font, const std::string& text, int x, int y, int scale, ALLEGRO_COLOR color = al_map_rgb_f(1,1,1), ALLEGRO_COLOR bgcolor = al_map_rgba_f(0, 0, 0, 0));
void render_text_lines(ALLEGRO_BITMAP* bitmap, ALLEGRO_FONT* font, const std::vector<std::string>& lines, TextJustify justify, TextAlignment align, int scale);

namespace MouseSprite
{
	#define MAX_MOUSESPRITE 35
	void assign(int index, BITMAP* spr, int xf = 1, int yf = 1);
	bool set(int index);
	void clear(int index);
	// Shows the OS pointer ("link") cursor while hovering a clickable
	// element; passing false restores the active mouse sprite.
	void set_link_hover(bool hover);
};

extern RenderTreeItem rti_dialogs;
extern ALLEGRO_COLOR AL5_INVIS,AL5_BLACK,AL5_WHITE,AL5_YELLOW,
	AL5_PINK,AL5_DGRAY,AL5_LGRAY,AL5_BLUE,AL5_LRED,AL5_DRED,
	AL5_LGREEN,AL5_LAQUA;
int get_bitmap_create_flags(bool preserve_texture);
void set_bitmap_create_flags(bool preserve_texture);
void clear_a5_bmp(ALLEGRO_BITMAP* bmp = nullptr);
void clear_a5_bmp(ALLEGRO_COLOR col, ALLEGRO_BITMAP* bmp = nullptr);
ALLEGRO_BITMAP* create_a5_bitmap(int w, int h);
void render_tree_draw(RenderTreeItem* rti);
// Renders the tree to the backbuffer and flips the display - unless nothing has changed
// since the last presented frame, in which case both are skipped. Returns whether a new
// frame was presented. Assumes it is the only thing presenting to the display, and that
// the same tree is passed every frame - anything drawn to the backbuffer outside the tree
// is invisible to the signature and would be skipped along with everything else.
bool render_tree_draw_and_flip(RenderTreeItem* rti, ALLEGRO_COLOR clear_color = al_map_rgb_f(0, 0, 0));
// Notes that something the render tree can't observe has drawn into one of its bitmaps
// (e.g. direct a5 drawing into the active dialog layer), so the next
// render_tree_draw_and_flip must present a new frame.
void render_mark_dirty();
// Sets the target bitmap like al_set_target_bitmap, and conservatively assumes the new
// target is about to be drawn into (see render_mark_dirty). Use this instead of
// al_set_target_bitmap everywhere outside the render framework itself, so direct a5
// drawing into a render-tree bitmap can never be missed by the changed-frame detection.
// A mark for a bitmap that isn't part of the tree just costs one redundant frame.
void zc_set_target_bitmap(ALLEGRO_BITMAP* bitmap);
void render_tree_draw_debug(RenderTreeItem* rti);
void render_set_debug(bool debug);
bool render_get_debug();

// The scale that fits a w x h item into a resx x resy output. With keep_aspect the
// smaller of the two axis scales is used on both, leaving letterbox borders along the
// other axis; with force_integer each scale is floored to a whole number (never below
// 1), so every source pixel covers the same whole number of output pixels.
std::pair<float, float> fit_scale(int resx, int resy, int w, int h, bool keep_aspect, bool force_integer);
// The transform that centers a w x h item drawn at the given scale in a resx x resy
// output.
Transform letterbox_transform(int resx, int resy, int w, int h, float xscale, float yscale);

// One frame of an app's render tree - the common work shared by all apps. Swaps
// the real `screen` back in while a dialog has it repointed, runs `configure` (the app's
// per-frame tree setup), then composites and presents the tree: through the debug
// overlay when that is enabled, otherwise via render_tree_draw_and_flip so unchanged
// frames are skipped.
void render_tree_present(RenderTreeItem* root, ALLEGRO_COLOR clear_color, const std::function<void()>& configure);
// Draws one frame of an app's render tree (set up the same way as render_tree_present)
// into a new display-sized bitmap, which the caller destroys. Use this to capture what is
// on screen - the backbuffer can't be read back for that, since its contents are undefined
// after a flip and an unchanged frame is never drawn to it at all.
ALLEGRO_BITMAP* render_tree_capture(RenderTreeItem* root, ALLEGRO_COLOR clear_color, const std::function<void()>& configure);

void _init_render(int fmt);
uint32_t get_backend_a5_col(RGB const& c);
uint32_t repl_a5_backend_alpha(uint32_t back_col, unsigned char a);
void load_palette(uint32_t* backpal, ALLEGRO_COLOR* backcols, PALETTE pal, int start = 0, int end = 255);
void zc_set_palette(PALETTE pal);
void zc_set_palette_range(PALETTE pal, int start, int end, bool=false);
void render_a4_a5(BITMAP* src,int sx,int sy,int dx,int dy,int w,int h,int maskind = 0,uint32_t* backpal = nullptr);

extern BITMAP* zqdialog_bg_bmp;
extern ALLEGRO_COLOR* override_dlg_tint;
void zqdialog_set_skiptint(bool skipTint);
void zqdialog_name(string const& name);
void zqdialog_freeze(bool frozen);
void get_zqdialog_xy(int& x, int& y);
void on_zqdialog_close(std::function<void()>&& proc);
void popup_zqdialog_start(string name, RenderTreeItemType type, int x = 0, int y = 0, int w = -1, int h = -1, int transp = 0xFF);
void popup_zqdialog_start(int x = 0, int y = 0, int w = -1, int h = -1, int transp = 0xFF);
void popup_zqdialog_end();
void popup_zqdialog_start_a5();
void popup_zqdialog_end_a5();
RenderTreeItem* add_dlg_layer(int x = 0, int y = 0, int w = -1, int h = -1);
void remove_dlg_layer(RenderTreeItem* rti);
void reload_dialog_tint();
RenderTreeItem* get_dlg_tint_rti();
ALLEGRO_COLOR& get_dlg_tint();
void pause_dlg_tint(bool pause);
bool dlg_tint_paused();

bool render_timer_start(int freq = 60);
void render_timer_wait();
bool render_fake_vsync_check();

//

void clear_tooltip();

std::pair<int, int> zc_get_mouse();

RenderTreeItem& gui_mouse_target();
int window_mouse_x();
int window_mouse_y();

// Implemented by each app.
bool use_linear_bitmaps();
