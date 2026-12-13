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

		// Other kinds of objects are not user objects.
		int arr[3];
		Test::Assert(!IsValidObject(arr));
		bitmap bmp = Game->CreateBitmap(16, 16);
		Test::Assert(!IsValidObject(bmp));

		// A variable typed as a class keeps its object alive, so delete does nothing.
		delete foo;
		Test::Assert(IsValidObject(foo));

		// An int does not keep the object alive.
		int id = make_object();
		Waitframe();
		Test::Assert(!IsValidObject(id));

		Test::End();
	}

	int make_object()
	{
		auto foo = new is_valid_object_foo();
		Test::Assert(IsValidObject(foo));
		return <int>foo;
	}
}
