#include "base/utf8.h"
#include "test_runner/test_runner.h"
#include "test_runner/assert.h"

#include <cstdint>
#include <cstring>
#include <fmt/format.h>
#include <string>
#include <vector>

// Escaped because MSVC reads source files in the ANSI code page.
#define E_ACUTE "\xC3\xA9" // U+00E9
#define EURO "\xE2\x82\xAC" // U+20AC
#define EMOJI "\xF0\x9F\x98\x80" // U+1F600

static std::vector<uint32_t> decode_all(const std::string& s)
{
	std::vector<uint32_t> result;
	for (size_t pos = 0; pos < s.size(); pos = utf8::next(s, pos))
		result.push_back(utf8::decode(s, pos));
	return result;
}

static std::string encode_all(const std::vector<uint32_t>& chars)
{
	std::string s;
	for (auto c : chars)
		utf8::append(s, c);
	return s;
}

// Text that isn't all valid UTF-8, for the tests that walk a string.
static const std::string mixed_strings[] = {
	"",
	"plain",
	"G" E_ACUTE "n\xE9rique " EURO EMOJI,
	// Latin-1 letters that look like the start of a sequence.
	"\xC3", "\xE2\x82", "\xF0\x9F\x98", "caf\xE9", "\xE9t\xE9", "\xC3\xC3\xA9",
	// Continuation bytes on their own.
	"\x83\x84\xA8", E_ACUTE "\xA9",
	// Overlong encodings and an encoded surrogate.
	"\xC0\x80", "\xE0\x80\xA9", "\xED\xB3\xA9",
	// Bytes that are never used.
	"\xFE\xFF",
};

static void test_decode()
{
	typedef std::vector<uint32_t> v;

	assertEqual(decode_all("aZ"), (v{'a', 'Z'}));
	assertEqual(decode_all(E_ACUTE), (v{0xE9}));
	assertEqual(decode_all(EURO), (v{0x20AC}));
	assertEqual(decode_all(EMOJI), (v{0x1F600}));
	// The largest values of each length.
	assertEqual(decode_all("\x7F"), (v{0x7F}));
	assertEqual(decode_all("\xDF\xBF"), (v{0x7FF}));
	assertEqual(decode_all("\xEF\xBF\xBF"), (v{0xFFFF}));
	assertEqual(decode_all("\xF7\xBF\xBF\xBF"), (v{0x1FFFFF}));
	assertEqual(decode_all("\xFB\xBF\xBF\xBF\xBF"), (v{0x3FFFFFF}));
	assertEqual(decode_all("\xFD\xBF\xBF\xBF\xBF\xBF"), (v{0x7FFFFFFF}));

	// A Latin-1 letter, then ASCII.
	assertEqual(decode_all("G\xE9n"), (v{'G', 0xDCE9, 'n'}));
	// A Latin-1 letter, then a valid sequence.
	assertEqual(decode_all("\xC3" E_ACUTE), (v{0xDCC3, 0xE9}));
	// A lone continuation byte.
	assertEqual(decode_all("\xA8"), (v{0xDCA8}));
	// Sequences cut short, by the end of the string or by another character.
	assertEqual(decode_all("\xC3"), (v{0xDCC3}));
	assertEqual(decode_all("\xE2\x82"), (v{0xDCE2, 0xDC82}));
	assertEqual(decode_all("\xE2\x82z"), (v{0xDCE2, 0xDC82, 'z'}));
	// Overlong encodings and encoded surrogates aren't valid.
	assertEqual(decode_all("\xC0\x80"), (v{0xDCC0, 0xDC80}));
	assertEqual(decode_all("\xE0\x80\xA9"), (v{0xDCE0, 0xDC80, 0xDCA9}));
	assertEqual(decode_all("\xED\xB3\xA9"), (v{0xDCED, 0xDCB3, 0xDCA9}));
	assertEqual(decode_all("\xFE\xFF"), (v{0xDCFE, 0xDCFF}));

	// A string_view can end partway through what follows it in memory.
	std::string s = "a" E_ACUTE;
	assertEqual(decode_all(s.substr(0, 2)), (v{'a', 0xDCC3}));
	assertEqual(utf8::seq_len(std::string_view(s).substr(0, 2), 1), 1);

	int len = -1;
	assertEqual((uint32_t)utf8::decode("a" EURO, 1, &len), (uint32_t)0x20AC);
	assertEqual(len, 3);
	assertEqual((uint32_t)utf8::decode("\xE9t", 0, &len), (uint32_t)0xDCE9);
	assertEqual(len, 1);

	// The end of the string.
	assertEqual((uint32_t)utf8::decode("a", 1, &len), (uint32_t)0);
	assertEqual(len, 0);
	assertEqual(utf8::seq_len("a", 1), 0);
	assertEqual(utf8::seq_len("", 0), 0);

	assertEqual(utf8::seq_len(E_ACUTE, 0), 2);
	assertEqual(utf8::seq_len("x" EMOJI "y", 1), 4);
	assertEqual(utf8::seq_len("\xF0\x9F\x98", 0), 1);
}

static void test_encode()
{
	typedef std::vector<uint32_t> v;

	assertEqual(encode_all(v{'a'}), std::string("a"));
	assertEqual(encode_all(v{0xE9}), std::string(E_ACUTE));
	assertEqual(encode_all(v{0x20AC}), std::string(EURO));
	assertEqual(encode_all(v{0x1F600}), std::string(EMOJI));
	assertEqual(encode_all(v{0x80}), std::string("\xC2\x80"));
	assertEqual(encode_all(v{0x7FF, 0x800}), std::string("\xDF\xBF\xE0\xA0\x80"));
	assertEqual(encode_all(v{0xFFFF, 0x10000}), std::string("\xEF\xBF\xBF\xF0\x90\x80\x80"));
	assertEqual(encode_all(v{0x7FFFFFFF}), std::string("\xFD\xBF\xBF\xBF\xBF\xBF"));

	// A byte that wasn't valid UTF-8 is written back as it was, not as the
	// two bytes of U+00E9.
	assertEqual(encode_all(v{0xDCE9}), std::string("\xE9"));
	assertEqual(encode_all(v{0xDC80, 0xDCFF}), std::string("\x80\xFF"));

	assertTrue(utf8::is_escaped(0xDC80));
	assertTrue(utf8::is_escaped(0xDCFF));
	assertTrue(!utf8::is_escaped(0xDC7F));
	assertTrue(!utf8::is_escaped(0xDD00));
	assertTrue(!utf8::is_escaped(0xE9));
	assertEqual((uint32_t)utf8::escape(0xE9), (uint32_t)0xDCE9);
	assertEqual((int)utf8::unescape(0xDCE9), 0xE9);

	// encode() adds nothing after the character.
	char buf[utf8::MAX_SEQ_LEN + 1];
	memset(buf, 'x', sizeof(buf));
	assertEqual(utf8::encode(0xE9, buf), 2);
	assertEqual(buf[2], 'x');

	for (auto& s : mixed_strings)
		assertEqual(encode_all(decode_all(s)), s);
}

static void test_next_prev()
{
	std::string s = "a" E_ACUTE "\xE9" EURO;
	assertEqual(utf8::next(s, 0), (size_t)1);
	assertEqual(utf8::next(s, 1), (size_t)3);
	assertEqual(utf8::next(s, 3), (size_t)4);
	assertEqual(utf8::next(s, 4), (size_t)7);
	assertEqual(utf8::next(s, 7), (size_t)7);

	assertEqual(utf8::prev(s, 7), (size_t)4);
	assertEqual(utf8::prev(s, 4), (size_t)3);
	assertEqual(utf8::prev(s, 3), (size_t)1);
	assertEqual(utf8::prev(s, 1), (size_t)0);
	assertEqual(utf8::prev(s, 0), (size_t)0);
	assertEqual(utf8::prev("", 0), (size_t)0);

	// Stepping back visits the same positions as stepping forward.
	for (auto& s : mixed_strings)
	{
		std::vector<size_t> forward, backward;
		for (size_t pos = 0; pos < s.size(); pos = utf8::next(s, pos))
			forward.push_back(pos);
		for (size_t pos = s.size(); pos > 0;)
		{
			pos = utf8::prev(s, pos);
			backward.insert(backward.begin(), pos);
		}
		assertEqual(backward, forward);
	}
}

static void test_count()
{
	assertEqual(utf8::count(""), (size_t)0);
	assertEqual(utf8::count("abc"), (size_t)3);
	assertEqual(utf8::count("G" E_ACUTE "n\xE9rique"), (size_t)9);
	assertEqual(utf8::count(EURO EMOJI), (size_t)2);
	assertEqual(utf8::count("\xE2\x82"), (size_t)2);

	for (auto& s : mixed_strings)
		assertEqual(utf8::count(s), decode_all(s).size());
}

static void test_latin1()
{
	// Typed letters are Latin-1 bytes; pasted ones may already be UTF-8.
	assertEqual(utf8::from_latin1("caf\xE9"), std::string("caf" E_ACUTE));
	assertEqual(utf8::from_latin1("caf" E_ACUTE), std::string("caf" E_ACUTE));
	assertEqual(utf8::from_latin1("\xE9t" E_ACUTE " " EURO), std::string(E_ACUTE "t" E_ACUTE " " EURO));
	assertEqual(utf8::from_latin1("\xFE\xFF"), std::string("\xC3\xBE\xC3\xBF"));

	assertEqual(utf8::to_latin1("caf" E_ACUTE), std::string("caf\xE9"));
	assertEqual(utf8::to_latin1("\xC2\x80\xC3\xBF"), std::string("\x80\xFF"));
	// No Latin-1 byte for these, so they stay UTF-8.
	assertEqual(utf8::to_latin1(EURO EMOJI), std::string(EURO EMOJI));
	assertEqual(utf8::to_latin1("caf\xE9"), std::string("caf\xE9"));

	// Copying and pasting back gives the same text.
	for (auto& s : mixed_strings)
		assertEqual(utf8::from_latin1(utf8::to_latin1(utf8::from_latin1(s))), utf8::from_latin1(s));
	assertEqual(utf8::to_latin1(utf8::from_latin1("caf\xE9 \xFE\xFF")), std::string("caf\xE9 \xFE\xFF"));
}

TestResults test_utf8(bool verbose)
{
	TestResults tr{};
	struct { const char* name; void (*fn)(); } tests[] = {
		{ "decode", test_decode },
		{ "encode", test_encode },
		{ "next_prev", test_next_prev },
		{ "count", test_count },
		{ "latin1", test_latin1 },
	};

	for (auto& test : tests)
	{
		++tr.total;
		try
		{
			test.fn();
			if (verbose)
				fmt::println("  [PASS] {}", test.name);
		}
		catch (const std::exception& e)
		{
			++tr.failed;
			fmt::println("  [FAIL] {}\n{}", test.name, e.what());
		}
	}

	return tr;
}
