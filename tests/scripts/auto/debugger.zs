// Used by debugger_test.cpp, which finds the lines to pause on by their text.

#include "std.zh"
#include "auto/test_runner.zs"

int debugger_shadowed = 1;

// The stack trace of a stack overflow is different with the JIT, so to not be in the replay this is
// only set by the debugger.
bool debugger_overflow_stack = false;

int debugger_destruct_count = 0;

namespace DebuggerTest
{
	int debugger_shadowed = 2;
	const int CONST_ONE = 1;

	class Counter
	{
		int value;

		Counter(int value)
		{
			this->value = value;
		}

		int getValue()
		{
			return value;
		}

		int callGetValue()
		{
			int result = getValue();
			return result; // end of callGetValue
		}

		static int getZero()
		{
			int zero = 0;
			return zero; // end of getZero
		}
	}

	void addToDestructCount(int amount)
	{
		debugger_destruct_count += amount;
	}

	class Destructible
	{
		~Destructible()
		{
			addToDestructCount(1);
			addToDestructCount(100);
		}
	}

	int overloaded(int a)
	{
		return a + 100;
	}

	int overloaded(long a)
	{
		return 200;
	}

	int overloadedConst(const int a)
	{
		return a + 300;
	}

	int overloadedConst(long a)
	{
		return 400;
	}

	int takesChar(char32 c)
	{
		return c + 1;
	}

	int takesInt(int c)
	{
		return c + 1;
	}

	int oneLine(int a) { return a + 5; }

	void namespaceFunction()
	{
		int a = debugger_shadowed;
		Trace(a); // end of namespaceFunction
	}

	void locals()
	{
		int[] arr = {11, 22};
		char32[] str = "hello";
		char32[] str_accent = "é";
		// Functions are only in the debug data if they are used.
		int x = overloaded(1) + overloaded(1L) + overloadedConst(1) + overloadedConst(1L);
		x += takesChar(str[0]) + takesInt(1);
		Trace(x); // end of locals
	}

	void recurseForever(int depth)
	{
		recurseForever(depth + 1);
	}

	// Each call uses enough of the stack that it runs out before reaching the call limit.
	int overflowStack(int a, int b, int c, int d, int e, int f, int g, int h, int i, int j, int k, int l)
	{
		return overflowStack(a, b, c, d, e, f, g, h, i, j, k, l + 1) + 1;
	}

	// Runs out of stack when making room for its variables, which is the first thing a call does.
	int overflowStackLocals()
	{
		int a, b, c, d, e, f, g, h, i, j, k, l;
		return overflowStackLocals() + a + b + c + d + e + f + g + h + i + j + k + l;
	}

	void startScript(int id)
	{
		Game->LoadGenericData(id)->Running = true;
	}
}

using namespace DebuggerTest;

DebuggerTest::Destructible debugger_destructible_1;
DebuggerTest::Destructible debugger_destructible_2;

void quitWithDestructible()
{
	DebuggerTest::Destructible local_destructible = new DebuggerTest::Destructible();
	Quit();
}

DebuggerTest::Counter debugger_last_counter;

void declareInLoop()
{
	for (int i = 0; i < 2; i += 1)
	{
		Trace(i); // before declaration
		DebuggerTest::Counter loop_counter = new DebuggerTest::Counter(i);
		debugger_last_counter = loop_counter;
	}
}

lweapon debugger_weapon_to_remove;

class RemovesWeapon
{
	~RemovesWeapon()
	{
		debugger_weapon_to_remove->Remove();
	}
}

void quitWithRemovesWeapon()
{
	RemovesWeapon local_removes_weapon = new RemovesWeapon();
	Quit();
}

void dropDestructible()
{
	debugger_destructible_1 = NULL;
}

lweapon script debugger_weapon
{
	nonstatic int weapon_var = 5;

	nonstatic int removeSelf()
	{
		this->Remove();
		return weapon_var;
	}

	void run()
	{
		while (weapon_var == 5)
			Waitframe();
		removeSelf();
	}
}

lweapon script debugger_weapon_2
{
	void run()
	{
		while (true) Waitframe();
	}
}

generic script debugger_stack_overflow_locals
{
	void run()
	{
		Trace(overflowStackLocals());
	}
}

generic script debugger_call_limit
{
	void run()
	{
		recurseForever(0);
	}
}

generic script debugger_stack_overflow
{
	void run()
	{
		Trace(overflowStack(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12));
	}
}

generic script debugger
{
	int SCRIPT_GLOBAL = 3;
	nonstatic int instance_var = 7;
	nonstatic DebuggerTest::Counter instance_counter;
	nonstatic DebuggerTest::Counter unset_counter;

	nonstatic int getInstanceVar()
	{
		return instance_var;
	}

	nonstatic int getCountersAfterGC()
	{
		GC();
		return instance_counter->value + (unset_counter ? unset_counter->value : 0);
	}

	nonstatic void setInstanceCounter(int value)
	{
		instance_counter = new DebuggerTest::Counter(value);
	}

	nonstatic bool isRunning()
	{
		return this->Running;
	}

	void run()
	{
		Test::Init();

		instance_var += 1;
		SCRIPT_GLOBAL += 1;
		setInstanceCounter(1);
		Test::AssertEqual(getInstanceVar(), 8);
		Test::Assert(isRunning());
		Test::AssertEqual(getCountersAfterGC(), 1);

		debugger_destructible_1 = new DebuggerTest::Destructible();
		debugger_destructible_2 = new DebuggerTest::Destructible();

		lweapon weapon = Screen->CreateLWeapon(LW_SCRIPT1);
		weapon->X = 128;
		weapon->Y = 88;
		weapon->Script = Game->GetLWeaponScript("debugger_weapon");
		debugger_weapon_to_remove = Screen->CreateLWeapon(LW_SCRIPT1);
		debugger_weapon_to_remove->X = 128;
		debugger_weapon_to_remove->Y = 88;
		debugger_weapon_to_remove->Script = Game->GetLWeaponScript("debugger_weapon_2");
		Waitframes(2);

		namespaceFunction();
		new DebuggerTest::Counter(41)->callGetValue();
		DebuggerTest::Counter::getZero();
		locals();

		declareInLoop();

		Trace(oneLine(1));
		Trace(oneLine(2));

		DebuggerTest::Counter unset_local;
		Trace(1); // before errors
		// Only the debugger makes these true.
		if (unset_local)
			Trace(unset_local->value);
		if (debugger_destruct_count < 0)
			quitWithDestructible();
		if (debugger_destruct_count < 0)
			quitWithRemovesWeapon();

		Game->LoadMessageData(-5);
		int zero = 0;
		Trace(1 / zero);
		int empty[0];
		ArrayPopBack(empty);

		if (debugger_overflow_stack)
		{
			startScript(Game->GetGenericScript("debugger_stack_overflow"));
			startScript(Game->GetGenericScript("debugger_stack_overflow_locals"));
		}
		Waitframes(2);
		startScript(Game->GetGenericScript("debugger_call_limit"));
		Waitframes(2);

		Trace(2); // after errors
		dropDestructible();
		Test::End();
	}
}
