// Regression test for a ZASM optimizer bug in the `stack` pass. Calling a method on
// an object that was just loaded, with an argument that loads another object of the
// same type, compiles to:
//
//   PUSHR REFMSGDATA        keep the object the method is called on
//   LOADMESSAGEDATAR D2     load the argument, which sets REFMSGDATA
//   SETR D3 REFMSGDATA
//   POP REFMSGDATA          restore the first object
//   MESSAGEDATA_COPY_STYLE D3
//
// The pass removed the PUSHR/POP as nothing between them has REFMSGDATA as an
// argument, so the method ran on its own argument.
//
// Passes with -no-optimize-zasm.

#include "std.zh"
#include "auto/test_runner.zs"

generic script bug_opt_object_kept_across_load
{
	void run()
	{
		Test::Init();

		messagedata a = Game->LoadMessageData(1);
		messagedata b = Game->LoadMessageData(2);
		a->Width = 100;
		b->Width = 200;

		Game->LoadMessageData(2)->CopyStyle(Game->LoadMessageData(1));
		Test::AssertEqual(a->Width, 100);
		Test::AssertEqual(b->Width, 100);

		b->Width = 200;
		Game->CreateMessage()->CopyStyle(Game->LoadMessageData(2));
		Test::AssertEqual(Game->LoadMessageData(Game->NumMessages)->Width, 200);
		Test::AssertEqual(a->Width, 100);

		Test::End();
	}
}
