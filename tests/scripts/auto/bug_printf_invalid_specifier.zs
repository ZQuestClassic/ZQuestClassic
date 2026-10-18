// An invalid printf/sprintf format specifier (which logs an error) also cut
// off the rest of the plain text up until the next valid specifier.

#include "auto/test_runner.zs"

generic script bug_printf_invalid_specifier
{
	void run()
	{
		Test::Init();

		char32 buf[1];
		sprintf(buf, "%q abc %d", 5);
		Test::AssertEqual(strcmp(buf, " abc 5"), 0);

		Test::End();
	}
}
