// file->ReadChars used a 16-bit index, so a position past 65535 wrapped
// around and wrote the characters to the wrong part of the buffer.

#include "auto/test_runner.zs"

generic script bug_file_readchars_large_pos
{
	void run()
	{
		Test::Init();

		file f;
		Test::Assert(f->Create("bug_file_readchars_large_pos.txt"));
		f->WriteString("abc");
		f->Rewind();

		char32 buf[70010];
		Test::AssertEqual(f->ReadChars(buf, -1, 70000), 3);
		Test::AssertEqual(buf[70000], 'a');
		Test::AssertEqual(buf[70002], 'c');
		Test::AssertEqual(buf[70003], 0);
		Test::AssertEqual(buf[4464], 0);
		f->Remove();

		Test::End();
	}
}
