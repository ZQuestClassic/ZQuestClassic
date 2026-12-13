#include "std.zh"
#include "auto/test_runner.zs"

class is_valid_object_foo
{
	int X;
}

generic script is_valid_object
{
	void run()
	{
		Test::Init();

		auto foo = new is_valid_object_foo();
		Test::Assert(IsValidObject(foo));
		Test::Assert(!IsValidObject(NULL));
		Test::Assert(!IsValidObject(12345));

		delete foo;
		Test::Assert(!IsValidObject(foo));

		// The freed slot is not used again right away, so the old handle stays invalid
		// instead of pointing at a new object.
		is_valid_object_foo objs[100];
		for (int i = 0; i < 100; ++i)
		{
			objs[i] = new is_valid_object_foo();
			Test::Assert(objs[i] != foo);
			Test::Assert(IsValidObject(objs[i]));
		}
		Test::Assert(!IsValidObject(foo));

		for (int i = 0; i < 100; ++i)
		{
			delete objs[i];
			Test::Assert(!IsValidObject(objs[i]));
		}

		Test::End();
	}
}
