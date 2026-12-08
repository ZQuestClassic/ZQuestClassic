// This runs just the tests defined in cpp files.
// For all other tests, see the `tests` folder.
//
// Build: cmake --build build --config Release -t base_test_runner
// Run: ./build/Release/base_test_runner

#include "zalleg/zalleg.h"
#include "test_runner/test_runner.h"
#include <allegro5/allegro.h>

#include <cstdint>

int32_t main(int32_t argc, char* argv[])
{
	bool success = false;
	bool verbose = argc >= 2 && (strcmp(argv[1], "-verbose") == 0 || strcmp(argv[1], "-v") == 0);

	extern TestResults test_scc(bool);
	extern TestResults test_msgstr(bool);
	extern TestResults test_zc_math(bool);
	extern TestResults test_zfix(bool);
	extern TestResults test_containers(bool);
	extern TestResults test_utf8(bool);
	extern TestResults test_util(bool);
	extern TestResults test_wasm_structurer(bool);
	extern TestResults test_lzss(bool);
	extern TestResults test_unicode(bool);
	extern TestResults test_process_management(bool);
	extern TestResults test_win_encoding(bool);

	success = run_tests(test_scc, "test_scc", verbose);
	success &= run_tests(test_msgstr, "test_msgstr", verbose);
	success &= run_tests(test_zc_math, "test_zc_math", verbose);
	success &= run_tests(test_zfix, "test_zfix", verbose);
	success &= run_tests(test_containers, "test_containers", verbose);
	success &= run_tests(test_utf8, "test_utf8", verbose);
	success &= run_tests(test_util, "test_util", verbose);
	success &= run_tests(test_wasm_structurer, "test_wasm_structurer", verbose);
	success &= run_tests(test_lzss, "test_lzss", verbose);
	success &= run_tests(test_unicode, "test_unicode", verbose);
	success &= run_tests(test_process_management, "test_process_management", verbose);
	success &= run_tests(test_win_encoding, "test_win_encoding", verbose);

	return success ? 0 : 1;
}
END_OF_MAIN()

// TODO: make this not needed to compile...
void zprint2(const char * const format,...)
{
	char buf[8192];
	
	va_list ap;
	va_start(ap, format);
	vsnprintf(buf, 8192, format, ap);
	va_end(ap);

	printf("%s", buf);
}
