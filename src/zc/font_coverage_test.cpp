// Checks that the fonts with accented letters keep them, so an edit to
// classic_fonts.dat can't drop any without being noticed. This can't tell if
// a glyph is the right letter, only that there is one.
//
// Run with `zplayer -test-zc <tests dir>`.

#include "core/fonts.h"
#include "test_runner/test_runner.h"
#include <fmt/format.h>
#include <string>

namespace
{

// A font's glyphs come in ranges of characters, and a character outside of
// them draws as '^'.
bool in_font_ranges(FONT* f, int c)
{
	for (int range = 0; range < get_font_ranges(f); range++)
		if (c >= get_font_range_begin(f, range) && c <= get_font_range_end(f, range))
			return true;
	return false;
}

// A glyph can be in a range and still be blank.
bool draws_something(FONT* f, BITMAP* bmp, int c)
{
	clear_to_color(bmp, 0);
	f->vtable->render_char(f, c, 1, -1, bmp, 8, 8);
	for (int y = 0; y < bmp->h; y++)
		for (int x = 0; x < bmp->w; x++)
			if (getpixel(bmp, x, y) != 0)
				return true;
	return false;
}

}

TestResults test_font_coverage(bool verbose)
{
	TestResults tr{};

	// -test-zc runs before the window is made, which is what normally sets up the fonts.
	if (!get_zc_font(font_lfont_l))
		initFonts();

	// Each font must have the Latin-1 letters from U+00C0 (À) up to `last`.
	struct { int font; int last; } expectations[] = {
		{ font_lfont_l, 0xFF }, // GUI Font
		{ font_lfont, 0xFF }, // GUI Font Bold
		// Link's Awakening. Its glyphs after U+00EC (ì) are 7 slots late: U+00ED-U+00F3
		// (í-ó) are blank, U+00F4-U+00FF draw í-ø, and ù-ÿ are missing. Extend this to 0xFF
		// when the font is fixed.
		{ font_gblafont, 0xEC },
		{ font_gboraclefont, 0xFF }, // Oracle
		{ font_gboraclepfont, 0xFF }, // Oracle Proportional
		{ font_dsphantomfont, 0xFF }, // Phantom
		{ font_dsphantompfont, 0xFF }, // Phantom Proportional
		{ font_baseallegrofont, 0xFF }, // Allegro
	};

	BITMAP* bmp = create_bitmap_ex(8, 64, 64);

	for (auto& e : expectations)
	{
		FONT* f = get_zc_font(e.font);
		std::string name = get_zc_fontname(e.font);

		tr.total++;
		std::string bad;
		for (int c = 0xC0; c <= e.last; c++)
		{
			if (!in_font_ranges(f, c))
				bad += fmt::format(" U+{:04X}(missing)", c);
			else if (!draws_something(f, bmp, c))
				bad += fmt::format(" U+{:04X}(blank)", c);
		}

		if (!bad.empty())
		{
			tr.failed++;
			fmt::println("failed: font \"{}\" lacks glyphs:{}", name, bad);
		}
		else if (verbose)
			fmt::println("  [PASS] {}", name);
	}

	destroy_bitmap(bmp);
	return tr;
}
