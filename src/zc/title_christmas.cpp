// Christmas easter egg: on December 24th and 25th the title screen becomes a quiet, moonlit
// snowfield, and now and then a sleigh flies past the moon. Setting the launcher's "Title
// Screen" option to Christmas shows it on any other day.

#include "base/zc_math.h"
#include "zalleg/pal_tables.h"
#include "zc/title_scene.h"
#include "zc/zelda.h"
#include <algorithm>
#include <cmath>
#include <ctime>
#include <random>
#include <vector>

namespace {

const int NUM_BULB_COLORS = 4;

// More colors than the row at vc(0) has room for. Any slots below the GUI's (240 and up) will
// do, as the screens that follow this one reload the palette. The snow must stay in order from
// lightest to darkest, as draw_hill counts up through it.
enum
{
	ccSky0 = 192, ccSky1, ccSky2, ccSky3, ccMoon, ccCrater, ccSnow, ccSnowLit, ccSnowMid, ccSnowDark,
	ccFlake, ccShadow, ccCap, ccCapFold, ccGold, ccWindowGlow,
	ccBulb, ccBulbDim = ccBulb + NUM_BULB_COLORS, ccEnd = ccBulbDim + NUM_BULB_COLORS,
	ccCount = ccEnd - ccSky0,
};

static_assert(ccEnd <= 240);

const RGB christmas_colors[] = {
	{0x0c, 0x12, 0x38}, // sky, top
	{0x14, 0x20, 0x56},
	{0x22, 0x34, 0x76},
	{0x38, 0x4e, 0x96}, // sky, horizon
	{0xf8, 0xf0, 0xd4}, // moon
	{0xde, 0xd0, 0xaa}, // moon craters
	{0xe2, 0xea, 0xfa}, // snow, from moonlit...
	{0x78, 0x92, 0xcc},
	{0x46, 0x5e, 0xa2},
	{0x1c, 0x2a, 0x60}, // ...to shaded
	{0xb0, 0xc4, 0xe8}, // distant snowflakes
	{0x08, 0x0a, 0x1e}, // silhouettes
	{0x32, 0x70, 0x48}, // the driver's cap
	{0x20, 0x4e, 0x3a},
	{0xff, 0xce, 0x54}, // cabin window, bell
	{0xc4, 0xa8, 0x80}, // window light on the snow
	{0xe8, 0x54, 0x4c}, // tree lights: red, gold, blue, pink
	{0xff, 0xce, 0x54},
	{0x68, 0xc4, 0xe8},
	{0xee, 0x96, 0xc4},
	{0x68, 0x26, 0x22}, // the same, dimmed
	{0x72, 0x5c, 0x26},
	{0x2e, 0x58, 0x68},
	{0x6b, 0x44, 0x58},
};

static_assert(std::size(christmas_colors) == ccCount);

// '#' is silhouette, 'G' and 'g' the cap, 'Y' the bell.
const char* const sleigh_sprite[] = {
	"...............GGG............",
	"..............GGGGG...........",
	"............GGGGGGGG..........",
	"..........ggGGGGGGGG..........",
	"........gggggGGGGGGGG.........",
	".......ggg..ggGGGGGGG.........",
	".......gg....#######..........",
	"......Y......#######..........",
	"......Y......#######..........",
	"....####......#####...........",
	"...######....########.........",
	"..########..###########.......",
	"..########..#######.#####.....",
	"#.#########.#######........##.",
	"####################......####",
	"#####################....###.#",
	".###########################..",
	".##########################...",
	"..########################....",
	"....####################......",
	"......#............#..........",
	"......#............#.......#..",
	"###########################...",
};

const char* const reindeer_sprite[] = {
	"..........#.#..#.",
	"..........##.##..",
	"...........#.#...",
	"...........###...",
	"...........#####.",
	"..........######.",
	"#........####....",
	".###########.....",
	".##########......",
	".##########......",
	"..##.....##......",
};

const char* const reindeer_legs[2][2] = {
	{
		".##......###.....",
		"#..........##....",
	},
	{
		"..##....##.......",
		"...#...#.........",
	},
};

const int NUM_REINDEER = 3;
const int REINDEER_SPACING = 21;
// The sleigh and the team in front of it, plus a few pixels to start fully off screen.
const int RIG_WIDTH = 99;
const int FLIGHT_FRAMES = 360;
const int STEP_FRAMES = 9;
const int MOON_Y = 50;
const int MOON_RADIUS = 33;
const int LIT_TREE_X = 219;
const int LIT_TREE_HEIGHT = 40;
// Partway through each cycle one color of the tree lights dims, and in the next, another.
const int BULB_CYCLE = 162;

void draw_sprite_map(BITMAP* dest, const char* const* rows, int num_rows, int x, int y)
{
	for (int r = 0; r < num_rows; r++)
	{
		for (int c = 0; rows[r][c]; c++)
		{
			int color;
			switch (rows[r][c])
			{
				case '#': color = ccShadow; break;
				case 'G': color = ccCap; break;
				case 'g': color = ccCapFold; break;
				case 'Y': color = ccGold; break;
				default: continue;
			}
			putpixel(dest, x + c, y + r, color);
		}
	}
}

// Pines look best at a height that is a multiple of their tiers', so that the last is whole.
int pine_half_width(int row, int height)
{
	return (row % std::max(5, height / 4)) * 0.45 + row * 0.2;
}

class ChristmasScene : public TitleScene
{
public:
	ChristmasScene(int w, int h) : w(w), h(h), rng(std::random_device{}())
	{
		for (int i = 0; i < 38; i++)
		{
			Flake f;
			f.x = uniform(0, w);
			f.y = uniform(0, h);
			f.is_near = uniform(0, 1) < 0.25;
			f.speed = f.is_near ? 0.74 : 0.37;
			f.sway = uniform(1.2, 4.2);
			f.phase = uniform(0, 2 * PI);
			flakes.push_back(f);
		}

		// Bulbs draped across the branches.
		int top = lit_tree_base() - LIT_TREE_HEIGHT;
		for (int row = 7; row < LIT_TREE_HEIGHT - 1; row += 4)
		{
			int half = pine_half_width(row, LIT_TREE_HEIGHT);
			for (int x = -half + 1 + (row / 4 % 2) * 2; x < half; x += 4)
			{
				// Each string sags in the middle.
				int sag = std::abs(x) * 2 < half ? 1 : 0;
				bulbs.push_back({LIT_TREE_X + x, top + row + sag, (int)bulbs.size() % NUM_BULB_COLORS});
			}
		}

		backdrop = create_bitmap_ex(8, w, h);
		draw_backdrop();

		// Counted from the end of the logo's intro, so the first flight follows soon after it.
		flight_timer = (int)uniform(60, 180);
	}

	~ChristmasScene() override
	{
		destroy_bitmap(backdrop);
	}

	void update() override
	{
		frame++;

		for (auto& f : flakes)
		{
			f.y += f.speed;
			if (f.y >= h)
			{
				f.y -= h;
				f.x = uniform(0, w);
			}
		}

		if (flight_frame >= 0)
		{
			if (++flight_frame > FLIGHT_FRAMES)
			{
				flight_frame = -1;
				flight_timer = (int)uniform(480, 1200);
			}
		}
		// No sleigh until the logo's intro is over.
		else if (!intro_playing && --flight_timer <= 0)
			flight_frame = 0;

		for (int i = 0; i < ccCount; i++)
		{
			const RGB& c = christmas_colors[i];
			RGB& dest = RAMpal[ccSky0 + i];
			if (c.r != dest.r || c.g != dest.g || c.b != dest.b)
			{
				dest = c;
				refreshpal = true;
			}
		}
	}

	void draw(BITMAP* dest) override
	{
		blit(backdrop, dest, 0, 0, 0, 0, w, h);

		if (flight_frame >= 0)
			draw_sleigh(dest);

		// One color at a time dims for a moment, in order.
		int cycle_frame = frame % BULB_CYCLE;
		int dim_color = cycle_frame >= 45 && cycle_frame < 117 ? frame / BULB_CYCLE % NUM_BULB_COLORS : -1;
		for (auto& b : bulbs)
			putpixel(dest, b.x, b.y, (b.color == dim_color ? ccBulbDim : ccBulb) + b.color);

		for (auto& f : flakes)
		{
			int x = (int)std::floor(f.x + f.sway * std::sin(frame * 0.0194 + f.phase));
			putpixel(dest, (x + w) % w, (int)f.y, f.is_near ? ccSnow : ccFlake);
		}
	}

private:
	struct Flake
	{
		double x, y, speed, sway, phase;
		bool is_near;
	};

	struct Bulb
	{
		int x, y, color;
	};

	int w, h;
	std::mt19937 rng;
	std::vector<Flake> flakes;
	std::vector<Bulb> bulbs;
	BITMAP* backdrop;
	int frame = 0;
	int flight_timer;
	int flight_frame = -1;

	double uniform(double lo, double hi)
	{
		return std::uniform_real_distribution<double>(lo, hi)(rng);
	}

	// How far through its flight the sleigh is, from 0 to 1.
	double flight_progress() const
	{
		return (double)flight_frame / FLIGHT_FRAMES;
	}

	int sleigh_x() const
	{
		return (int)std::floor(-RIG_WIDTH + flight_progress() * (w + RIG_WIDTH + 4));
	}

	// The top of the snow at `x`, for the far (0), middle (1) and near (2) hills. The near one
	// is low enough that "PRESS ANYTHING TO START" sits on its shaded side.
	int hill_y(int hill, int x) const
	{
		auto mound = [&](double center, double top, double curve)
		{
			return h - top + (x - center) * (x - center) * curve;
		};
		double y;
		switch (hill)
		{
			case 0: y = std::min(mound(196, 74, 0.00062), mound(20, 60, 0.0009)); break;
			case 1: y = std::min(mound(70, 48, 0.00055), mound(236, 50, 0.0011)); break;
			default: y = mound(150, 29, 0.00016); break;
		}
		return (int)std::lround(y);
	}

	int lit_tree_base() const
	{
		return hill_y(1, LIT_TREE_X) + 4;
	}

	// Moonlit along the top, in bands `depth` tall that darken from `color` to `last_color`.
	void draw_hill(int hill, int color, int last_color, int depth)
	{
		for (int x = 0; x < w; x++)
		{
			int top = hill_y(hill, x);
			for (int y = top; y < h; y++)
			{
				int band = (double)(y - top) / depth + 0.25;
				putpixel(backdrop, x, y, std::min(color + band, last_color));
			}
		}
	}

	void draw_pine(int x, int base, int height)
	{
		for (int row = 0; row < height; row++)
		{
			int half = pine_half_width(row, height);
			hline(backdrop, x - half, base - height + row, x + half, ccShadow);
		}
		int trunk = height < 24 ? 0 : 1;
		rectfill(backdrop, x - trunk, base, x + trunk, base + 3, ccShadow);
	}

	void draw_cabin(int x, int base)
	{
		rectfill(backdrop, x - 11, base - 12, x + 11, base, ccShadow);
		for (int row = 0; row <= 10; row++)
		{
			int half = 8 + row * 7 / 10;
			hline(backdrop, x - half, base - 21 + row, x + half, row == 10 ? ccSnowLit : ccSnow);
		}
		rectfill(backdrop, x + 2, base - 24, x + 5, base - 19, ccShadow);
		hline(backdrop, x + 1, base - 25, x + 6, ccSnow);
		rectfill(backdrop, x - 6, base - 8, x, base - 3, ccGold);
		vline(backdrop, x - 3, base - 8, base - 3, ccShadow);
		for (int row = 0; row <= 5; row++)
			hline(backdrop, x - 6 - row * 4 / 5, base + 1 + row, x + row * 4 / 5, ccWindowGlow);
	}

	// Everything that doesn't move.
	void draw_backdrop()
	{
		// The sky: bands of color, with ordered dithering between them. It reaches the last one
		// just below the top of the snow.
		static const int bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
		for (int y = 0; y < h; y++)
		{
			double t = (double)y / (h - 35) * 3;
			int band = std::min(2, (int)t);
			for (int x = 0; x < w; x++)
				putpixel(backdrop, x, y, ccSky0 + band + (bayer[y & 3][x & 3] < (t - band) * 16));
		}

		int moon_x = w / 2;
		for (int i = 0; i < 26;)
		{
			int x = uniform(0, w), y = uniform(0, 92);
			if (std::hypot(x - moon_x, y - MOON_Y) < MOON_RADIUS + 11)
				continue;

			putpixel(backdrop, x, y, i % 4 == 0 ? ccSnow : ccSnowLit);
			i++;
		}

		circlefill(backdrop, moon_x, MOON_Y, MOON_RADIUS, ccMoon);
		circlefill(backdrop, moon_x - 13, MOON_Y - 9, 6, ccCrater);
		circlefill(backdrop, moon_x + 11, MOON_Y + 9, 5, ccCrater);
		circlefill(backdrop, moon_x - 5, MOON_Y + 17, 3, ccCrater);
		circlefill(backdrop, moon_x + 14, MOON_Y - 14, 3, ccCrater);

		draw_hill(0, ccSnow, ccSnowMid, 5);
		draw_pine(14, hill_y(0, 14) + 4, 28);
		draw_pine(30, hill_y(0, 30) + 4, 20);

		draw_hill(1, ccSnowLit, ccSnowDark, 9);
		draw_cabin(186, hill_y(1, 186) + 4);
		draw_pine(LIT_TREE_X, lit_tree_base(), LIT_TREE_HEIGHT);
		draw_pine(242, hill_y(1, 242) + 3, 32);

		draw_hill(2, ccSnowMid, ccSnowDark, 5);
	}

	void draw_sleigh(BITMAP* dest)
	{
		int x = sleigh_x();
		int y = 44 - 12 * std::sin(PI * flight_progress());

		// The reins start from the driver's hand.
		int rein_x = x + 24, rein_y = y + 19;
		for (int i = 0; i < NUM_REINDEER; i++)
		{
			int rx = x + 36 + i * REINDEER_SPACING;
			int ry = y + 9 - i * 3 + (int)std::lround(std::sin(flight_frame * 0.1745 + i * 1.4));
			draw_sprite_map(dest, reindeer_sprite, std::size(reindeer_sprite), rx, ry);
			draw_sprite_map(dest, reindeer_legs[(flight_frame / STEP_FRAMES + i) % 2], 2, rx, ry + std::size(reindeer_sprite));
			line(dest, rein_x, rein_y, rx + 3, ry + 8, ccShadow);
			// The next reindeer's go back to this one's shoulder.
			rein_x = rx + 11;
			rein_y = ry + 7;
		}
		draw_sprite_map(dest, sleigh_sprite, std::size(sleigh_sprite), x, y + 7);
	}
};

}

bool is_christmas_today()
{
	time_t now = time(nullptr);
	tm* t = localtime(&now);
	return t && t->tm_mon == 11 && (t->tm_mday == 24 || t->tm_mday == 25);
}

std::unique_ptr<TitleScene> create_christmas_title_scene(int w, int h)
{
	return std::make_unique<ChristmasScene>(w, h);
}
