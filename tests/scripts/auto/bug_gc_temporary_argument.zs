// If evaluating an argument of a function call took more than a frame (it called Waitframe), then the
// objects created for the arguments before it were freed before the call.

#include "auto/test_runner.zs"

namespace GCTemporary
{
	int destruct_count = 0;

	class Tracked
	{
		int value;

		Tracked(int value)
		{
			this->value = value;
		}

		~Tracked()
		{
			destruct_count += 1;
		}

		int add(Tracked other, int amount)
		{
			return this->value + other->value + amount;
		}
	}

	int wait(int value)
	{
		Waitframe();
		GC();
		Waitframes(2);
		return value;
	}

	int waitThenQuit(bool quit)
	{
		Waitframe();
		if (quit)
			Quit();
		return 0;
	}

	int waitWithVariable(int value)
	{
		int variable = value;
		Waitframe();
		return variable;
	}

	int runFrozen(genericdata data)
	{
		data->RunFrozen();
		return 1;
	}

	int add(Tracked object, int amount)
	{
		return object->value + amount;
	}

	int addMany(Tracked a, Tracked b, Tracked c, Tracked d, Tracked e, Tracked f, int amount)
	{
		return a->value + b->value + c->value + d->value + e->value + f->value + amount;
	}

	int length(char32[] string, int amount)
	{
		return strlen(string) + amount;
	}

	void expectDestructs(int amount, char32[] context)
	{
		Test::AssertEqual(destruct_count, amount, context);
		destruct_count = 0;
	}
}

// Collects garbage while the test's script is waiting.
generic script bug_gc_temporary_argument_collector
{
	void run()
	{
		while (true)
		{
			GC();
			Waitframe();
		}
	}
}

generic script bug_gc_temporary_argument_quits
{
	void run()
	{
		GCTemporary::add(new GCTemporary::Tracked(1), GCTemporary::waitThenQuit(true));
	}
}

generic script bug_gc_temporary_argument_frozen
{
	void run(bool wait)
	{
		if (wait)
			Waitframe();
	}
}

generic script bug_gc_temporary_argument
{
	void run()
	{
		Test::Init();

		genericdata collector = Game->LoadGenericData(Game->GetGenericScript("bug_gc_temporary_argument_collector"));
		collector->Running = true;

		int result = GCTemporary::add(new GCTemporary::Tracked(7), GCTemporary::wait(1));
		Test::AssertEqual(result, 8, "function");
		GCTemporary::expectDestructs(1, "function");

		// The inner call waits too, while the outer call's argument is on the stack.
		result = GCTemporary::add(new GCTemporary::Tracked(10), GCTemporary::add(new GCTemporary::Tracked(20), GCTemporary::wait(3)));
		Test::AssertEqual(result, 33, "nested");
		GCTemporary::expectDestructs(2, "nested");

		result = (new GCTemporary::Tracked(1))->add(new GCTemporary::Tracked(2), GCTemporary::wait(3));
		Test::AssertEqual(result, 6, "class function");
		GCTemporary::expectDestructs(2, "class function");

		result = GCTemporary::length("four", GCTemporary::wait(1));
		Test::AssertEqual(result, 5, "string");
		printf("internal function: %d\n", GCTemporary::wait(1));
		printf("variable arguments: %s %d\n", "string", GCTemporary::wait(1));

		// A number in a variable can look like a position on the stack (5120 long). Try each one near
		// the arguments.
		for (int i = 0.5080; i <= 0.5120; i += 0.0001)
		{
			result = GCTemporary::addMany(new GCTemporary::Tracked(1), new GCTemporary::Tracked(2), new GCTemporary::Tracked(3),
				new GCTemporary::Tracked(4), new GCTemporary::Tracked(5), new GCTemporary::Tracked(6), GCTemporary::waitWithVariable(i));
			Test::AssertEqual(result, 21 + i, "number like a stack position");
			GCTemporary::expectDestructs(6, "number like a stack position");
		}

		// Running another script while evaluating an argument.
		genericdata frozen = Game->LoadGenericData(Game->GetGenericScript("bug_gc_temporary_argument_frozen"));
		for (int i = 0; i < 2; i++)
		{
			frozen->InitD[0] = i;
			result = GCTemporary::add(new GCTemporary::Tracked(7), GCTemporary::runFrozen(frozen));
			Test::AssertEqual(result, 8, "frozen script");
			GCTemporary::expectDestructs(1, "frozen script");
		}

		// If the call never happens, the argument is still released.
		genericdata quits = Game->LoadGenericData(Game->GetGenericScript("bug_gc_temporary_argument_quits"));
		quits->Running = true;
		Waitframes(4);
		Test::Assert(!quits->Running);
		GCTemporary::expectDestructs(1, "quit");

		Test::End();
	}
}
