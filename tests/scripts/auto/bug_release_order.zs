// Assigning over (or otherwise releasing) the last reference to an object runs its destructor. That
// happened before the new value was stored, so:
// - a destructor that wrote to the same place had its write lost, and leaked an object
// - a destructor that deleted the object being written to crashed the player
// - a garbage collection in the destructor freed the object being assigned

#include "auto/test_runner.zs"

namespace ReleaseOrder
{
	enum Mode
	{
		MODE_NONE,
		MODE_GC,
		MODE_WRITE_GLOBAL,
		MODE_WRITE_ARRAY,
		MODE_WRITE_MEMBER,
		MODE_PUSH_ARRAY,
		MODE_CLEAR_ARRAY,
		MODE_DELETE_HOLDER
	};

	Mode mode = MODE_NONE;
	int destruct_count = 0;

	class Tracked
	{
		~Tracked()
		{
			destruct_count += 1;
			Mode current_mode = mode;
			// Only garbage collect each time. The rest happen once.
			if (current_mode != MODE_GC)
				mode = MODE_NONE;

			switch (current_mode)
			{
				case MODE_GC:
					GC();
					break;
				case MODE_WRITE_GLOBAL:
					global_object = spare;
					break;
				case MODE_WRITE_ARRAY:
					global_array[0] = spare;
					break;
				case MODE_WRITE_MEMBER:
					global_holder->object = spare;
					break;
				case MODE_PUSH_ARRAY:
					ArrayPushBack(global_array, spare);
					break;
				case MODE_CLEAR_ARRAY:
					ResizeArray(global_array, 0);
					break;
				case MODE_DELETE_HOLDER:
					global_holder = NULL;
					break;
			}
		}
	}

	class Holder
	{
		int number;
		Tracked object;
	}

	Tracked global_object;
	Tracked spare;
	Tracked[] global_array;
	Holder global_holder;

	// Drains the autorelease pool, so that only variables hold references.
	void start(Mode new_mode)
	{
		Waitframe();
		destruct_count = 0;
		mode = new_mode;
	}

	void finish(int expected_destructs, char32[] context)
	{
		mode = MODE_NONE;
		Test::AssertEqual(destruct_count, expected_destructs, context);
	}

	void testGarbageCollectionWhenAssigning()
	{
		Tracked local_object = new Tracked();
		start(MODE_GC);
		local_object = new Tracked();
		finish(1, "local");
		Test::AssertEqual(RefCount(local_object), 1L, "RefCount(local_object)");

		global_object = new Tracked();
		start(MODE_GC);
		global_object = new Tracked();
		finish(1, "global");
		Test::AssertEqual(RefCount(global_object), 1L, "RefCount(global_object)");

		global_array = {new Tracked()};
		start(MODE_GC);
		global_array[0] = new Tracked();
		finish(1, "array");
		Test::AssertEqual(RefCount(global_array[0]), 1L, "RefCount(global_array[0])");

		global_holder = new Holder();
		global_holder->object = new Tracked();
		start(MODE_GC);
		global_holder->object = new Tracked();
		finish(1, "member");
		Test::AssertEqual(RefCount(global_holder->object), 1L, "RefCount(global_holder->object)");
	}

	void testWriteToSamePlace()
	{
		spare = new Tracked();

		global_object = new Tracked();
		start(MODE_WRITE_GLOBAL);
		global_object = NULL;
		finish(1, "write global");
		Test::Assert(global_object == spare, "global_object == spare");
		Test::AssertEqual(RefCount(spare), 2L, "RefCount(spare) global");
		global_object = NULL;

		global_array = {new Tracked(), NULL};
		start(MODE_WRITE_ARRAY);
		global_array[0] = NULL;
		finish(1, "write array");
		Test::Assert(global_array[0] == spare, "global_array[0] == spare");
		Test::AssertEqual(RefCount(spare), 2L, "RefCount(spare) array");

		global_holder = new Holder();
		global_holder->object = new Tracked();
		global_array = NULL;
		start(MODE_WRITE_MEMBER);
		global_holder->object = NULL;
		finish(1, "write member");
		Test::Assert(global_holder->object == spare, "global_holder->object == spare");
		Test::AssertEqual(RefCount(spare), 2L, "RefCount(spare) member");
		global_holder = NULL;

		global_array = {NULL, new Tracked()};
		start(MODE_PUSH_ARRAY);
		ResizeArray(global_array, 1);
		finish(1, "push array");
		Test::AssertEqual(SizeOfArray(global_array), 2, "size after push");
		Test::Assert(global_array[1] == spare, "global_array[1] == spare");
		global_array = NULL;

		Test::AssertEqual(RefCount(spare), 1L, "RefCount(spare) end");
	}

	void testDeleteContainer()
	{
		global_array = {NULL, NULL, NULL, new Tracked()};
		start(MODE_CLEAR_ARRAY);
		global_array[3] = NULL;
		finish(1, "clear array");
		Test::AssertEqual(SizeOfArray(global_array), 0, "size after clear");

		global_holder = new Holder();
		global_holder->object = new Tracked();
		start(MODE_DELETE_HOLDER);
		global_holder->object = NULL;
		finish(1, "delete holder");
		Test::Assert(global_holder == NULL, "global_holder == NULL");
	}
}

generic script bug_release_order
{
	nonstatic ReleaseOrder::Tracked instance_object;

	void run()
	{
		Test::Init();

		ReleaseOrder::testGarbageCollectionWhenAssigning();
		instance_object = new ReleaseOrder::Tracked();
		ReleaseOrder::start(ReleaseOrder::MODE_GC);
		instance_object = new ReleaseOrder::Tracked();
		ReleaseOrder::finish(1, "instance");
		Test::AssertEqual(RefCount(instance_object), 1L, "RefCount(instance_object)");

		ReleaseOrder::testWriteToSamePlace();
		ReleaseOrder::testDeleteContainer();

		Test::End();
	}
}
