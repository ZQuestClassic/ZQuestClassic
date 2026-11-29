// The initializer of a global variable ignored its file's #option, and a
// variable declared directly in a namespace ignored the namespace's #option.

#include "auto/test_runner.zs"
#include "std.zh"

// How far apart two numbers can be for `~~` to call them equal. The default
// is 0.01.
#option APPROX_EQUAL_MARGIN 1

const bool OPTION_SCOPE_FILE_CONST = 1 ~~ 1.5;
bool option_scope_file_global = 1 ~~ 1.5;
bool option_scope_file_global_far = 1 ~~ 4;
// Not a constant, so this is compared when the script runs.
int option_scope_one = 1;
bool option_scope_file_global_runtime = option_scope_one ~~ 1.5;

namespace OptionScopeWide
{
	#option APPROX_EQUAL_MARGIN 5

	const bool NAMESPACE_CONST = 1 ~~ 4;
	bool namespace_global = 1 ~~ 4;
	bool namespace_global_runtime = option_scope_one ~~ 4;

	bool inFunction()
	{
		return 1 ~~ 4;
	}
}

generic script bug_option_variable_scope
{
	void run()
	{
		Test::Init();

		Test::Assert(1 ~~ 1.5);
		Test::Assert(OPTION_SCOPE_FILE_CONST);
		Test::Assert(option_scope_file_global);
		Test::Assert(!option_scope_file_global_far);
		Test::Assert(option_scope_file_global_runtime);

		Test::Assert(OptionScopeWide::inFunction());
		Test::Assert(OptionScopeWide::NAMESPACE_CONST);
		Test::Assert(OptionScopeWide::namespace_global);
		Test::Assert(OptionScopeWide::namespace_global_runtime);

		Test::End();
	}
}
