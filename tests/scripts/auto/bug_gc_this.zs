// The garbage collector could free an object while one of its own functions was still running, if
// nothing else referred to it. And if a script quit from inside a class function, the object was not
// released.

#include "auto/test_runner.zs"

namespace GCThis
{
	int destruct_count = 0;

	class Tracked
	{
		int value;

		Tracked(int value, bool wait = false)
		{
			this->value = value;
			if (wait)
			{
				Waitframe();
				GC();
				Test::AssertEqual(this->value, value, "value in constructor");
			}
		}

		~Tracked()
		{
			destruct_count += 1;
		}

		int waitThenGetValue()
		{
			Waitframe();
			GC();
			return this->value;
		}

		int callOther(Tracked other)
		{
			other->forgetGlobal();
			return this->value;
		}

		void forgetGlobal()
		{
			global_object = NULL;
			Waitframe();
			GC();
		}

		void quit()
		{
			Quit();
		}
	}

	class QuitsInConstructor
	{
		QuitsInConstructor()
		{
			Quit();
		}

		~QuitsInConstructor()
		{
			destruct_count += 1;
		}
	}

	class QuitsInDestructor
	{
		~QuitsInDestructor()
		{
			Tracked object = new Tracked(6);
			object->quit();
		}
	}

	void dropQuitsInDestructor()
	{
		QuitsInDestructor object = new QuitsInDestructor();
	}

	Tracked global_object;

	void expectDestructs(int amount, char32[] context)
	{
		Test::AssertEqual(destruct_count, amount, context);
		destruct_count = 0;
	}

	void runScript(char32[] name)
	{
		genericdata generic_data = Game->LoadGenericData(Game->GetGenericScript(name));
		generic_data->Running = true;
		Waitframes(4);
		Test::Assert(!generic_data->Running);
	}
}

generic script bug_gc_this_quits
{
	void run()
	{
		(new GCThis::Tracked(1))->quit();
	}
}

generic script bug_gc_this_quits_in_constructor
{
	void run()
	{
		GCThis::QuitsInConstructor object = new GCThis::QuitsInConstructor();
	}
}

generic script bug_gc_this
{
	void run()
	{
		Test::Init();

		// Nothing but the running function refers to the object.
		Test::AssertEqual((new GCThis::Tracked(7))->waitThenGetValue(), 7, "value of temporary object");
		Waitframe();
		GCThis::expectDestructs(1, "temporary object");

		// The function running is another object's, called by a function of the first.
		GCThis::global_object = new GCThis::Tracked(8);
		GCThis::Tracked other = new GCThis::Tracked(9);
		Test::AssertEqual(GCThis::global_object->callOther(other), 8, "value of outer object");
		Waitframe();
		GCThis::expectDestructs(1, "outer object");

		// In a constructor.
		GCThis::Tracked waited = new GCThis::Tracked(5, true);
		Test::AssertEqual(waited->value, 5, "value after constructor");
		Test::AssertEqual(RefCount(waited), 1L, "RefCount(waited)");
		GCThis::expectDestructs(0, "object with waiting constructor");

		GCThis::runScript("bug_gc_this_quits");
		GCThis::expectDestructs(1, "quit in function");
		GCThis::runScript("bug_gc_this_quits_in_constructor");
		GCThis::expectDestructs(1, "quit in constructor");
		GCThis::dropQuitsInDestructor();
		Waitframe();
		GCThis::expectDestructs(1, "quit in destructor");

		Test::End();
	}
}
