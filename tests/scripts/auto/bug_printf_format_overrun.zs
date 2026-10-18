// printf/sprintf read past the end of the format string or of an internal
// buffer:
// - A '%' at the very end of a format string skipped past the string's null
//   terminator, reading whatever memory came after it as more format string.
// - A 4-digit minimum digits value filled the digits buffer with no room for
//   its null terminator, so parsing it read past the buffer.
// - A 4-digit minimum digits value at the very end of a format string skipped
//   past the string's null terminator, like a lone '%'.

#include "auto/test_runner.zs"

generic script bug_printf_format_overrun
{
	void run()
	{
		Test::Init();

		char32 buf[1];
		// With no arguments left, the format string may be copied as it is.
		Test::AssertEqual(sprintf(buf, "abcdefghijklmnopqrstuvwxyz0123456789%", 5), 36);
		Test::AssertEqual(strcmp(buf, "abcdefghijklmnopqrstuvwxyz0123456789"), 0);

		char32 buf2[1];
		sprintf(buf2, "[%01234d]", 5); // capped to 10 digits
		Test::AssertEqual(strcmp(buf2, "[0000000005]"), 0);

		char32 buf3[1];
		Test::AssertEqual(sprintf(buf3, "abc%1234", 5), 3);
		Test::AssertEqual(strcmp(buf3, "abc"), 0);

		Test::End();
	}
}
