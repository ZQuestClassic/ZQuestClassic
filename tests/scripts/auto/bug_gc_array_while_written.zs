// Replacing an array element releases the object it held. When that object's destructor dropped the
// last reference to the array and a garbage collection ran, the array was freed while it was still
// being written to.

#include "auto/test_runner.zs"

namespace ArrayWhileWritten
{
	int destruct_count = 0;
	int destruct_count_after_gc = 0;

	class Tracked
	{
		bool drops_array;

		Tracked(bool drops)
		{
			drops_array = drops;
		}

		~Tracked()
		{
			destruct_count += 1;
			if (drops_array)
			{
				tracked_array = NULL;
				GC();
				destruct_count_after_gc = destruct_count;
			}
		}
	}

	Tracked[] tracked_array;

	void start()
	{
		tracked_array = {new Tracked(false), new Tracked(true)};
		// Drains the autorelease pool, so that only the array holds the objects.
		Waitframe();
		destruct_count = 0;
	}

	void finish(char32[] context)
	{
		Test::Assert(!tracked_array, context);
		// The array (so also its other object) must outlive the write.
		Test::AssertEqual(destruct_count_after_gc, 1, context);
		Test::AssertEqual(destruct_count, 2, context);
	}
}

generic script bug_gc_array_while_written
{
	void run()
	{
		Test::Init();

		ArrayWhileWritten::start();
		ArrayWhileWritten::tracked_array[1] = NULL;
		ArrayWhileWritten::finish("assign");

		ArrayWhileWritten::start();
		ResizeArray(ArrayWhileWritten::tracked_array, 1);
		ArrayWhileWritten::finish("resize");

		Test::End();
	}
}
