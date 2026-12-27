// An object in a global variable that was also owned by a script when the game was saved could be
// freed after reloading, while the variable still referred to it: it was still marked as owned, but
// the owner no longer held a reference to release.

#include "auto/test_runner.zs"

namespace SaveOwned
{
	int phase = 0;

	class Tracked
	{
		int value;
	}

	Tracked global_object;
}

generic script bug_save_owned_object_owner
{
	void run()
	{
		if (SaveOwned::phase == 0)
		{
			OwnObject(SaveOwned::global_object);
			SaveOwned::phase = 1;
			Game->Save();
			Game->Reload();
		}
	}
}

generic script bug_save_owned_object
{
	void run()
	{
		Test::Init();

		genericdata owner = Game->LoadGenericData(Game->GetGenericScript("bug_save_owned_object_owner"));
		if (SaveOwned::phase == 0)
		{
			SaveOwned::global_object = new SaveOwned::Tracked();
			SaveOwned::global_object->value = 11;
			owner->RunFrozen();
			// Reloading relaunches this script.
			Waitframe();
			Test::Fail("did not reload");
		}

		Waitframe();
		Test::AssertEqual(RefCount(SaveOwned::global_object), 1L, "RefCount after reloading");
		// When this ends, it releases what it owns: nothing, this time.
		owner->RunFrozen();
		Test::AssertEqual(RefCount(SaveOwned::global_object), 1L, "RefCount after the owner ran");
		Test::AssertEqual(SaveOwned::global_object->value, 11, "value");

		Waitframe();
		Test::End();
	}
}
