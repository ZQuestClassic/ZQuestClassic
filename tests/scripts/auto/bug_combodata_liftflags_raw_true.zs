// Setting combodata->LiftFlags[] to a raw true (stored as 1) cleared the flag.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_combodata_liftflags_raw_true
{
	void run()
	{
		Test::Init();

		combodata cd = Game->LoadComboData(1);
		int x = 5;
		cd->LiftFlags[LF_LIFTABLE] = false;
		cd->LiftFlags[LF_LIFTABLE] = x > 0;
		Test::AssertEqual(cd->LiftFlags[LF_LIFTABLE], true);
		cd->LiftFlags[LF_LIFTABLE] = x < 0;
		Test::AssertEqual(cd->LiftFlags[LF_LIFTABLE], false);

		// Scripts compiled with the old BOOL_TRUE_RETURN_DECIMAL option
		// store a true comparison as a raw 1.
		untyped raw_true = 1L;
		cd->LiftFlags[LF_NOUCSET] = false;
		cd->LiftFlags[LF_NOUCSET] = raw_true;
		Test::AssertEqual(cd->LiftFlags[LF_NOUCSET], true);
		untyped value = cd->LiftFlags[LF_NOUCSET];
		Test::AssertEqual(value, 1);
		cd->LiftFlags[LF_NOUCSET] = false;

		Test::End();
	}
}
