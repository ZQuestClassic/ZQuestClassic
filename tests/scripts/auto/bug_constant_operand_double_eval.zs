// Multiplying a constant by an expression (`2 * f()`), or raising a constant
// to the power of one (`2 ^^^ f()`), evaluated the expression twice. Any side
// effects in it (like a function call) ran twice.

#include "auto/test_runner.zs"
#include "std.zh"

int double_eval_calls;

int double_eval_three()
{
	double_eval_calls++;
	return 3;
}

long double_eval_three_long()
{
	double_eval_calls++;
	return 3L;
}

generic script bug_constant_operand_double_eval
{
	void run()
	{
		Test::Init();

		double_eval_calls = 0;
		Test::AssertEqual(2 * double_eval_three(), 6);
		Test::AssertEqual(double_eval_calls, 1);

		double_eval_calls = 0;
		Test::AssertEqual(double_eval_three() * 2, 6);
		Test::AssertEqual(double_eval_calls, 1);

		double_eval_calls = 0;
		Test::AssertEqual(double_eval_three() * double_eval_three(), 9);
		Test::AssertEqual(double_eval_calls, 2);

		double_eval_calls = 0;
		Test::AssertEqual(2 ^^^ double_eval_three(), 8);
		Test::AssertEqual(double_eval_calls, 1);

		double_eval_calls = 0;
		Test::AssertEqual(double_eval_three() ^^^ 2, 9);
		Test::AssertEqual(double_eval_calls, 1);

		double_eval_calls = 0;
		Test::AssertEqual(2L ^^^ double_eval_three_long(), 8L);
		Test::AssertEqual(double_eval_calls, 1);

		double_eval_calls = 0;
		Test::AssertEqual(double_eval_three_long() ^^^ 2L, 9L);
		Test::AssertEqual(double_eval_calls, 1);

		// The other operators already evaluated each side once.
		double_eval_calls = 0;
		Test::AssertEqual(2 + double_eval_three(), 5);
		Test::AssertEqual(10 - double_eval_three(), 7);
		Test::AssertEqual(12 / double_eval_three(), 4);
		Test::AssertEqual(10 % double_eval_three(), 1);
		Test::AssertEqual(double_eval_calls, 4);

		Test::End();
	}
}
