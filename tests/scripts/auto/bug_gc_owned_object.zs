// The garbage collector freed objects owned by a script or a sprite (OwnObject, bitmap->Own, etc.),
// if no variable referred to them. They should live until their owner is done.

#include "auto/test_runner.zs"

namespace GCOwned
{
	int destruct_count = 0;

	// Not references: an object's id in an int doesn't keep it alive.
	int script_object_id;
	int sprite_object_id;

	class Tracked
	{
		~Tracked()
		{
			destruct_count += 1;
		}
	}

	class OwnsInDestructor
	{
		~OwnsInDestructor()
		{
			Tracked object = new Tracked();
			OwnObject(object);
		}
	}

	OwnsInDestructor owns_in_destructor;

	void giveToSprite(lweapon weapon)
	{
		Tracked object = new Tracked();
		weapon->OwnObject(object);
		sprite_object_id = <int>object;
	}
}

generic script bug_gc_owned_object_owner
{
	void makeObject()
	{
		GCOwned::Tracked object = new GCOwned::Tracked();
		OwnObject(object);
		GCOwned::script_object_id = <int>object;
	}

	void run()
	{
		makeObject();
		Waitframes(4);
	}
}

generic script bug_gc_owned_object_ended_owner
{
	void run()
	{
		GCOwned::owns_in_destructor = new GCOwned::OwnsInDestructor();
	}
}

generic script bug_gc_owned_object
{
	void run()
	{
		Test::Init();

		genericdata owner = Game->LoadGenericData(Game->GetGenericScript("bug_gc_owned_object_owner"));
		owner->Running = true;
		lweapon weapon = Screen->CreateLWeapon(LW_SCRIPT1);
		weapon->X = 128;
		weapon->Y = 88;
		GCOwned::giveToSprite(weapon);
		Waitframes(2);

		GC();
		Test::AssertEqual(GCOwned::destruct_count, 0, "after GC");
		Test::AssertEqual(RefCount(<GCOwned::Tracked>GCOwned::script_object_id), 1L, "owned by script");
		Test::AssertEqual(RefCount(<GCOwned::Tracked>GCOwned::sprite_object_id), 1L, "owned by sprite");

		weapon->Remove();
		Waitframe();
		Test::AssertEqual(GCOwned::destruct_count, 1, "sprite removed");

		Waitframes(6);
		Test::Assert(!owner->Running);
		Test::AssertEqual(GCOwned::destruct_count, 2, "script ended");

		// The destructor runs as the script that made the object, which has ended.
		genericdata ended_owner = Game->LoadGenericData(Game->GetGenericScript("bug_gc_owned_object_ended_owner"));
		ended_owner->Running = true;
		Waitframes(2);
		Test::Assert(!ended_owner->Running);
		GCOwned::owns_in_destructor = NULL;
		Waitframe();
		Test::AssertEqual(GCOwned::destruct_count, 3, "owner had already ended");

		Test::End();
	}
}
