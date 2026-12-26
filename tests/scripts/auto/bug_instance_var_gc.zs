// Objects held by nonstatic script variables could be freed by the garbage collector while still in
// use, and were not released when the script ended.

#include "std.zh"
#include "auto/test_runner.zs"

namespace InstanceVarGC
{
	int destruct_count = 0;
	int checks_done = 0;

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
	}

	void expectDestructs(int amount)
	{
		Test::AssertEqual(destruct_count, amount);
		destruct_count = 0;
	}

	void expectChecks(int amount)
	{
		Test::AssertEqual(checks_done, amount);
		checks_done = 0;
	}
}

using namespace InstanceVarGC;

lweapon script bug_instance_var_gc_weapon
{
	nonstatic InstanceVarGC::Tracked object;
	nonstatic InstanceVarGC::Tracked[] objects;

	void run(int frames)
	{
		object = new InstanceVarGC::Tracked(1);
		objects = {new InstanceVarGC::Tracked(2)};
		Waitframes(frames);
		GC();
		Test::AssertEqual(object->value + objects[0]->value, 3);
		checks_done += 1;
	}
}

ffc script bug_instance_var_gc_ffc
{
	nonstatic InstanceVarGC::Tracked object;

	nonstatic void quitWhileHoldingLocal()
	{
		InstanceVarGC::Tracked local_object = new InstanceVarGC::Tracked(5);
		Waitframe();
		GC();
		Test::AssertEqual(object->value + local_object->value, 9);
		checks_done += 1;
		Quit();
	}

	void run()
	{
		object = new InstanceVarGC::Tracked(4);
		quitWhileHoldingLocal();
	}
}

generic script bug_instance_var_gc_generic
{
	nonstatic InstanceVarGC::Tracked object;

	void run()
	{
		// Each run starts with its own variables.
		Test::Assert(!object);
		object = new InstanceVarGC::Tracked(6);
		Waitframe();
		GC();
		Test::AssertEqual(object->value, 6);
		checks_done += 1;
	}
}

generic script bug_instance_var_gc
{
	nonstatic InstanceVarGC::Tracked object;
	nonstatic InstanceVarGC::Tracked other_object = NULL;
	nonstatic int[] numbers;
	nonstatic bitmap canvas;

	lweapon createWeapon(int frames)
	{
		lweapon weapon = Screen->CreateLWeapon(LW_SCRIPT1);
		weapon->X = 128;
		weapon->Y = 88;
		weapon->Script = Game->GetLWeaponScript("bug_instance_var_gc_weapon");
		weapon->InitD[0] = frames;
		return weapon;
	}

	void run()
	{
		Test::Init();

		object = new InstanceVarGC::Tracked(1);
		other_object = new InstanceVarGC::Tracked(2);
		numbers = {3, 4};
		canvas = new bitmap(8, 8);
		Waitframe();
		GC();
		Test::AssertEqual(object->value + other_object->value, 3);
		Test::AssertEqual(numbers[0] + numbers[1], 7);
		Test::Assert(canvas->isValid());
		expectDestructs(0);

		// Assigning releases the previous object.
		object = other_object;
		expectDestructs(1);
		other_object = NULL;
		expectDestructs(0);
		object = NULL;
		expectDestructs(1);

		// The script finishes.
		lweapon weapon = createWeapon(1);
		Waitframes(4);
		expectChecks(1);
		expectDestructs(2);
		weapon->Remove();

		// The object running the script is removed first.
		weapon = createWeapon(100);
		Waitframes(4);
		expectDestructs(0);
		weapon->Remove();
		Waitframe();
		expectChecks(0);
		expectDestructs(2);

		// The script quits from within a function.
		ffc f = Screen->LoadFFC(1);
		f->Data = 1;
		f->Script = Game->GetFFCScript("bug_instance_var_gc_ffc");
		Waitframes(4);
		expectChecks(1);
		expectDestructs(2);

		// The script runs more than once.
		genericdata generic_data = Game->LoadGenericData(Game->GetGenericScript("bug_instance_var_gc_generic"));
		for (int i = 0; i < 2; ++i)
		{
			generic_data->Running = true;
			Waitframes(4);
			expectChecks(1);
			expectDestructs(1);
		}

		Test::End();
	}
}
