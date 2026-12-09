#include "base/utf8.h"

#include <cstdint>

namespace
{
	// Returns the length of the valid sequence at `pos`, or 0 if there isn't one there.
	int valid_seq_len(std::string_view s, size_t pos, char32_t& value)
	{
		static const uint32_t min_value[] = {0, 0, 0x80, 0x800, 0x10000, 0x200000, 0x4000000};

		uint32_t c = (unsigned char)s[pos];
		if (c < 0x80)
		{
			value = c;
			return 1;
		}

		// 10xxxxxx is a continuation byte, and 1111111x isn't used.
		if (c < 0xC0 || c >= 0xFE)
			return 0;

		int n = 2;
		while (c & (0x80 >> n))
			n++;
		if (pos + n > s.size())
			return 0;

		c &= (1 << (7 - n)) - 1;
		for (int i = 1; i < n; i++)
		{
			uint32_t t = (unsigned char)s[pos + i];
			if ((t & 0xC0) != 0x80)
				return 0;
			c = (c << 6) | (t & 0x3F);
		}

		// Overlong encodings (such as C0 80 for 0) and surrogates aren't valid.
		if (c < min_value[n] || (c >= 0xD800 && c <= 0xDFFF))
			return 0;

		value = c;
		return n;
	}
}

int utf8::seq_len(std::string_view s, size_t pos)
{
	int len;
	decode(s, pos, &len);
	return len;
}

char32_t utf8::decode(std::string_view s, size_t pos, int* len)
{
	char32_t c = 0;
	int n = 0;
	if (pos < s.size())
	{
		n = valid_seq_len(s, pos, c);
		if (!n)
		{
			c = escape(s[pos]);
			n = 1;
		}
	}

	if (len)
		*len = n;
	return c;
}

int utf8::encode(char32_t c, char* out)
{
	if (is_escaped(c))
	{
		out[0] = unescape(c);
		return 1;
	}

	if (c < 0x80)
	{
		out[0] = c;
		return 1;
	}

	int n = c < 0x800 ? 2 : c < 0x10000 ? 3 : c < 0x200000 ? 4 : c < 0x4000000 ? 5 : 6;
	for (int i = n - 1; i > 0; i--)
	{
		out[i] = 0x80 | (c & 0x3F);
		c >>= 6;
	}
	out[0] = ((0xFF00 >> n) & 0xFF) | c;
	return n;
}

void utf8::append(std::string& s, char32_t c)
{
	char buf[MAX_SEQ_LEN];
	s.append(buf, encode(c, buf));
}

size_t utf8::next(std::string_view s, size_t pos)
{
	return pos + seq_len(s, pos);
}

size_t utf8::prev(std::string_view s, size_t pos)
{
	if (pos == 0)
		return 0;

	// The bytes after the first of a valid sequence can't start one themselves, so at most one
	// valid sequence ends at `pos`. Without one, the byte before `pos` is on its own.
	for (int n = 2; n <= MAX_SEQ_LEN && (size_t)n <= pos; n++)
	{
		char32_t c;
		if (valid_seq_len(s, pos - n, c) == n)
			return pos - n;
	}

	return pos - 1;
}

size_t utf8::count(std::string_view s)
{
	size_t n = 0;
	for (size_t pos = 0; pos < s.size(); pos += seq_len(s, pos))
		n++;
	return n;
}

std::string utf8::from_latin1(std::string_view s)
{
	std::string result;
	result.reserve(s.size());
	for (size_t pos = 0; pos < s.size();)
	{
		int len;
		char32_t c = decode(s, pos, &len);
		append(result, is_escaped(c) ? unescape(c) : c);
		pos += len;
	}
	return result;
}

std::string utf8::to_latin1(std::string_view s)
{
	std::string result;
	result.reserve(s.size());
	for (size_t pos = 0; pos < s.size();)
	{
		int len;
		char32_t c = decode(s, pos, &len);
		if (c >= 0x80 && c <= 0xFF)
			result += (char)c;
		else
			result.append(s.substr(pos, len));
		pos += len;
	}
	return result;
}
