#pragma once

#include <cstddef>
#include <string>
#include <string_view>

// UTF-8 text helpers. Text in quests is UTF-8, but older quests have bytes that aren't (Latin-1
// letters, or font glyphs in 128-255). Each such byte is a character of its own: it decodes to
// U+DC80 + (byte - 0x80), and encoding that value writes the byte back, so a decode/encode round
// trip never changes the bytes.
//
// This matches how text is drawn (the U_UTF8 functions in third_party/allegro_legacy/src/unicode.c,
// which src/zalleg/unicode_test.cpp checks these against). Like them, the sequences of 5 and 6
// bytes from the original UTF-8 are accepted; overlong sequences, encoded surrogates and sequences
// that are cut short are not.
//
// Positions and sizes are in bytes. A position must be at the start of a character, which holds for
// 0, s.size(), and anything these functions return.

namespace utf8
{
	// The most bytes one character takes.
	inline constexpr int MAX_SEQ_LEN = 6;

	// Whether `c` stands for a byte that isn't valid UTF-8 (see above).
	constexpr bool is_escaped(char32_t c) { return c >= 0xDC80 && c <= 0xDCFF; }
	constexpr char32_t escape(unsigned char byte) { return 0xDC00 | byte; }
	constexpr unsigned char unescape(char32_t c) { return c & 0xFF; }

	// Returns how many bytes the character at `pos` takes. A byte that doesn't start a valid
	// sequence takes 1. Returns 0 at the end of the string.
	int seq_len(std::string_view s, size_t pos);

	// Returns the character at `pos`, and how many bytes it takes in `len`. Returns 0 at the end
	// of the string.
	char32_t decode(std::string_view s, size_t pos, int* len = nullptr);

	// Writes `c` to `out`, which must have room for MAX_SEQ_LEN bytes. Returns how many bytes
	// were written. Nothing is added after them.
	int encode(char32_t c, char* out);
	void append(std::string& s, char32_t c);

	// Returns the position of the character after / before the one at `pos`. Stops at the ends
	// of the string.
	size_t next(std::string_view s, size_t pos);
	size_t prev(std::string_view s, size_t pos);

	// Returns how many characters are in `s`.
	size_t count(std::string_view s);

	// The editor's text fields keep a letter from 128-255 as one Latin-1 byte, but the clipboard
	// holds UTF-8. These convert between the two. Valid UTF-8 already in the text is left as it
	// is, and so are characters past U+00FF, which have no Latin-1 byte.
	//
	// from_latin1 makes each byte that isn't valid UTF-8 the Latin-1 letter it stands for.
	// to_latin1 makes each character from U+0080 to U+00FF one byte.
	std::string from_latin1(std::string_view s);
	std::string to_latin1(std::string_view s);
}
