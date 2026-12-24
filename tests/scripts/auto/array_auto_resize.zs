// Internal functions that write into a script array grow the array when it is
// too small, instead of truncating the result and logging an error. Plain
// out-of-bounds writes still do not resize.
//
// Old quests (qr_OLD_SCRIPTS_TRUNCATE_TO_ARRAY_SIZE) still truncate, except in
// the functions that grew the array even back then.
//
// https://discord.com/channels/876899628556091432/1484109453132562592
// https://github.com/ZQuestClassic/ZQuestClassic/issues/1444

#include "std.zh"
#include "auto/test_runner.zs"

// qr_OLD_SCRIPTS_TRUNCATE_TO_ARRAY_SIZE (not in ffrules.zh)
const int qr_OLD_SCRIPTS_TRUNCATE_TO_ARRAY_SIZE = 492;

generic script array_auto_resize
{
	// Fills [small] via the same call as [big] and checks that it grew to
	// exactly fit the same string.
	void checkGrown(char32[] small, char32[] big, char32[] what)
	{
		Test::AssertEqual(strcmp(small, big), 0, what);
		Test::AssertEqual(SizeOfArray(small), strlen(big) + 1, what);
	}

	void run()
	{
		Test::Init();

		Game->FFRules[qr_OLD_SCRIPTS_TRUNCATE_TO_ARRAY_SIZE] = false;

		itemdata sword = Game->LoadItemData(I_SWORD1);

		// A large enough buffer is left alone (never shrunk).
		char32 name[256];
		sword->GetName(name);
		Test::Assert(strlen(name) > 0, "sword has a name");
		Test::AssertEqual(SizeOfArray(name), 256);

		char32 small_name[1];
		sword->GetName(small_name);
		checkGrown(small_name, name, "itemdata->GetName");

		// Exactly one short: no room for the null terminator.
		char32 short_name[1];
		ResizeArray(short_name, strlen(name));
		sword->GetName(short_name);
		checkGrown(short_name, name, "itemdata->GetName (one short)");

		char32 shown[256];
		sword->GetShownName(shown);
		char32 small_shown[2];
		sword->GetShownName(small_shown);
		checkGrown(small_shown, shown, "itemdata->GetShownName");

		sword->SetDisplayName("A Display Name");
		char32 small_display[3];
		sword->GetDisplayName(small_display);
		Test::AssertEqual(strcmp(small_display, "A Display Name"), 0);
		Test::AssertEqual(SizeOfArray(small_display), 15);

		// dmapdata
		dmapdata dm = Game->LoadDMapData(Test::TestingDmap);
		dm->SetName("Resizing DMap");
		char32 small_dmap[1];
		dm->GetName(small_dmap);
		Test::AssertEqual(strcmp(small_dmap, "Resizing DMap"), 0);
		Test::AssertEqual(SizeOfArray(small_dmap), 14);
		char32 small_dmap2[1];
		Game->GetDMapName(Test::TestingDmap, small_dmap2);
		checkGrown(small_dmap2, small_dmap, "Game->GetDMapName");

		// messages
		messagedata msg = Game->LoadMessageData(1);
		msg->Set("A message that is longer than the buffer");
		char32 msg_big[512];
		msg->Get(msg_big);
		char32 msg_small[1];
		msg->Get(msg_small);
		checkGrown(msg_small, msg_big, "messagedata->Get");
		char32 msg_small2[4];
		Game->GetMessage(1, msg_small2);
		checkGrown(msg_small2, msg_big, "Game->GetMessage");

		// string functions
		char32 cat[3] = "ab";
		strcat(cat, "cdef");
		Test::AssertEqual(strcmp(cat, "abcdef"), 0, "strcat");
		Test::AssertEqual(SizeOfArray(cat), 7, "strcat");

		char32 cpy[1];
		strcpy(cpy, "hello world");
		Test::AssertEqual(strcmp(cpy, "hello world"), 0, "strcpy");
		Test::AssertEqual(SizeOfArray(cpy), 12, "strcpy");

		char32 itoa_big[64];
		itoa(itoa_big, 12345);
		char32 itoa_small[1];
		Test::AssertEqual(itoa(itoa_small, 12345), 5, "itoa");
		checkGrown(itoa_small, itoa_big, "itoa");

		itoacat(itoa_small, 67);
		Test::AssertEqual(strcmp(itoa_small, "1234567"), 0, "itoacat");
		Test::AssertEqual(SizeOfArray(itoa_small), 8, "itoacat");

		char32 xtoa_big[64];
		xtoa(xtoa_big, 48879);
		char32 xtoa_small[1];
		Test::AssertEqual(xtoa(xtoa_small, 48879), strlen(xtoa_big), "xtoa");
		checkGrown(xtoa_small, xtoa_big, "xtoa");

		char32 fmt[1];
		Test::AssertEqual(sprintf(fmt, "%d-%s", 42, "abc"), 6, "sprintf");
		Test::AssertEqual(strcmp(fmt, "42-abc"), 0, "sprintf");
		Test::AssertEqual(SizeOfArray(fmt), 7, "sprintf");

		// Graphics->ConvertFromRGB needs 4 values for CMYK.
		int cmyk[1];
		Graphics->ConvertFromRGB(cmyk, Graphics->CreateRGB(63, 0, 0), CSPACE_CMYK);
		Test::AssertEqual(SizeOfArray(cmyk), 4, "ConvertFromRGB");
		Test::AssertEqual(cmyk[0], 0);
		Test::AssertEqual(cmyk[1], 1);
		Test::AssertEqual(cmyk[2], 1);
		Test::AssertEqual(cmyk[3], 0);

		// A plain out-of-bounds write is an error, and does not resize.
		int plain[2];
		int i = 5;
		plain[i] = 1;
		Test::AssertEqual(SizeOfArray(plain), 2, "plain OOB write");

		checkTruncated();

		Test::End();
	}

	// With the compat rule, a too-small array gets as much as fits (and an error is
	// logged), as before arrays grew. Panoply of Calatia relies on this: its enemy
	// names carry notes past column 16, cut off by a 17-element buffer.
	void checkTruncated()
	{
		Game->FFRules[qr_OLD_SCRIPTS_TRUNCATE_TO_ARRAY_SIZE] = true;

		npcdata nd = Game->LoadNPCData(20);
		char32 npc_big[256];
		nd->GetName(npc_big);
		Test::Assert(strlen(npc_big) > 4, "npc 20 has a long enough name");
		char32 npc_small[5];
		nd->GetName(npc_small);
		Test::AssertEqual(SizeOfArray(npc_small), 5, "compat: npcdata->GetName");
		Test::AssertEqual(strlen(npc_small), 4, "compat: npcdata->GetName");
		for (int i = 0; i < 4; ++i)
			Test::AssertEqual(npc_small[i], npc_big[i], "compat: npcdata->GetName");

		char32 dmap_small[5];
		Game->GetDMapName(Test::TestingDmap, dmap_small);
		Test::AssertEqual(strcmp(dmap_small, "Resi"), 0, "compat: Game->GetDMapName");
		Test::AssertEqual(SizeOfArray(dmap_small), 5, "compat: Game->GetDMapName");

		char32 cat[3] = "ab";
		strcat(cat, "cdef");
		Test::AssertEqual(strcmp(cat, "ab"), 0, "compat: strcat");
		Test::AssertEqual(SizeOfArray(cat), 3, "compat: strcat");

		char32 cpy[4];
		strcpy(cpy, "hello");
		Test::AssertEqual(strcmp(cpy, "hel"), 0, "compat: strcpy");
		Test::AssertEqual(SizeOfArray(cpy), 4, "compat: strcpy");

		char32 num[3];
		Test::Assert(itoa(num, 12345) < 0, "compat: itoa");
		Test::AssertEqual(strcmp(num, "12"), 0, "compat: itoa");

		// A string that exactly fits is written whole, with no null terminator.
		char32 digit[1];
		Test::AssertEqual(itoa(digit, 7), 1, "compat: itoa exact fit");
		Test::AssertEqual(digit[0], '7', "compat: itoa exact fit");
		char32 exact[5];
		strcpy(exact, "Hello");
		Test::AssertEqual(strlen(exact), 5, "compat: strcpy exact fit");
		Test::AssertEqual(exact[4], 'o', "compat: strcpy exact fit");
		char32 joined[4] = "ab";
		strcat(joined, "cd");
		Test::AssertEqual(strlen(joined), 4, "compat: strcat exact fit");

		// The end of the file is noticed by the read that gets its last characters.
		file f;
		Test::Assert(f->Create("array_auto_resize.txt"), "compat: ReadString file");
		f->WriteString("abcdef");
		f->Rewind();
		char32 part[4];
		int reads = 0;
		while (!f->EOF && reads < 5)
		{
			f->ReadString(part);
			printf("read '%s'\n", part);
			++reads;
		}
		Test::AssertEqual(reads, 2, "compat: ReadString until the end of the file");
		Test::AssertEqual(strcmp(part, "def"), 0, "compat: ReadString until the end of the file");
		f->Remove();

		int cmyk[1];
		Graphics->ConvertFromRGB(cmyk, Graphics->CreateRGB(63, 0, 0), CSPACE_CMYK);
		Test::AssertEqual(SizeOfArray(cmyk), 1, "compat: ConvertFromRGB");

		char32 msg_small[4];
		Game->GetMessage(1, msg_small);
		Test::AssertEqual(strcmp(msg_small, "A m"), 0, "compat: Game->GetMessage");
		Test::AssertEqual(SizeOfArray(msg_small), 4, "compat: Game->GetMessage");

		// This grew the array even before every function did.
		char32 fmt[1];
		Test::AssertEqual(sprintf(fmt, "%d-%s", 42, "abc"), 6, "compat: sprintf");
		Test::AssertEqual(SizeOfArray(fmt), 7, "compat: sprintf");

		Game->FFRules[qr_OLD_SCRIPTS_TRUNCATE_TO_ARRAY_SIZE] = false;
	}
}
