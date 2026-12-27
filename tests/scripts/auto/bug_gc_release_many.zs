// When many objects were released at once (a script quitting, a stack being cleared, etc.), a garbage
// collection in the destructor of one of them freed the others too soon. Releasing those then logged
// an "Invalid object pointer" error, which this test's replay would show.

#include "auto/test_runner.zs"

namespace ReleaseMany
{
	bool gc_in_destructor = false;
	int destruct_count = 0;

	class Tracked
	{
		~Tracked()
		{
			destruct_count += 1;
			if (gc_in_destructor)
				GC();
		}
	}

	// Drains the autorelease pool, so that nothing else holds a reference to the objects.
	void start()
	{
		Waitframe();
		destruct_count = 0;
		gc_in_destructor = true;
	}

	void finish(int expected_destructs, char32[] context)
	{
		gc_in_destructor = false;
		Test::AssertEqual(destruct_count, expected_destructs, context);
	}

	void holdObjectsThenQuit()
	{
		Tracked a = new Tracked();
		Tracked b = new Tracked();
		Tracked c = new Tracked();
		start();
		Quit();
	}
}

generic script bug_gc_release_many_quits
{
	void run()
	{
		ReleaseMany::holdObjectsThenQuit();
	}
}

generic script bug_gc_release_many
{
	void run()
	{
		Test::Init();

		stack objects = new stack();
		for (int i = 0; i < 3; i++)
			objects->PushBack(new ReleaseMany::Tracked());
		ReleaseMany::start();
		objects->Clear();
		ReleaseMany::finish(3, "stack");

		ReleaseMany::Tracked[] array = {new ReleaseMany::Tracked(), new ReleaseMany::Tracked(), new ReleaseMany::Tracked()};
		ReleaseMany::start();
		ResizeArray(array, 0);
		ReleaseMany::finish(3, "resize");

		lweapon weapon = Screen->CreateLWeapon(LW_SCRIPT1);
		for (int i = 0; i < 3; i++)
			weapon->OwnObject(new ReleaseMany::Tracked());
		ReleaseMany::start();
		weapon->Remove();
		Waitframe();
		ReleaseMany::finish(3, "sprite");

		// Objects never assigned to anything are released at the end of the frame.
		ReleaseMany::start();
		for (int i = 0; i < 3; i++)
			new ReleaseMany::Tracked();
		Waitframe();
		ReleaseMany::finish(3, "temporary");

		genericdata quits = Game->LoadGenericData(Game->GetGenericScript("bug_gc_release_many_quits"));
		quits->Running = true;
		Waitframes(4);
		ReleaseMany::finish(3, "quit");

		Test::End();
	}
}
