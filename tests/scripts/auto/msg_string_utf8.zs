#include "std.zh"
#include "auto/test_runner.zs"

// Message strings with accented letters. A letter stored as UTF-8 (how text is
// pasted into the string editor) is several bytes but one character, so it
// draws the same as that letter's Latin-1 byte (how older text stores it),
// and counts once for the spacing between characters and for word wrap.
//
// The replay's screen checksums cover what the messages look like too.
//
// See also the MsgStr::iterator unit tests in src/core/msgstr_test.cpp.
generic script msg_string_utf8
{
	const int MSG_X = 24;
	const int MSG_Y = 32;
	const int MSG_W = 96;
	const int MSG_H = 48;

	bitmap screen_bmp;
	bitmap box_bmp;

	messagedata setMessage(char32[] str)
	{
		messagedata msg = Game->LoadMessageData(1);
		msg->Set(str);
		// Link's Awakening, which has the Latin-1 letters.
		msg->Font = FONT_LA;
		msg->X = MSG_X;
		msg->Y = MSG_Y;
		msg->Width = MSG_W;
		msg->Height = MSG_H;
		for (int dir = 0; dir < 4; ++dir)
			msg->Margins[dir] = 8;
		msg->HSpace = 0;
		msg->VSpace = 0;
		msg->Sound = 0;
		msg->Next = 0;
		msg->Flags[MSGFLAG_WRAP] = true;
		msg->Flags[MSGFLAG_NOFREEZE] = true;
		return msg;
	}

	// Shows message 1, and returns a checksum of the pixels in its box once all
	// of it is drawn.
	int Ink()
	{
		Screen->Message(1);
		// Long enough for all of it to be typed out.
		Waitframes(80);

		// Copy what's on screen once the message is drawn over it.
		screen_bmp->Blit(7, box_bmp, MSG_X, MSG_Y, MSG_W, MSG_H, 0, 0, MSG_W, MSG_H, 0, 0, 0, BITDX_NORMAL, 0, false);
		Waitframe();
		int sum = 0;
		for (int y = 0; y < MSG_H; ++y)
			for (int x = 0; x < MSG_W; ++x)
				sum = (sum * 7 + box_bmp->GetPixel(x, y) + 1) % 30011;

		// Hold A until the message is dismissed.
		int limit = 60 * 10;
		while (Screen->ShowingMessage && limit > 0)
		{
			limit--;
			WaitTo(SCR_TIMING_POST_DRAW);
			Input->Button[CB_A] = true;
			Waitframe();
		}
		Test::Assert(limit > 0, "message never ended");
		Waitframes(2);

		return sum;
	}

	void run()
	{
		Test::Init();
		Game->FFRules[qr_ALLOWFASTMSG] = false;
		Game->FFRules[qr_MSGDISAPPEAR] = true;
		// The playground quest defaults this QR to true; the strings below are
		// written in the ascii encoding.
		Game->FFRules[qr_OLD_SCRIPTS_MESSAGE_DATA_BINARY_ENCODING] = false;
		Game->FFRules[qr_LAYER6_STRINGS_OVER_SUBSCREEN] = false;
		Game->FFRules[qr_BROKEN_SCRIPTS_BITMAP_DRAW_ORIGIN] = false;
		screen_bmp = Game->LoadBitmapID(RT_SCREEN);
		box_bmp = new bitmap(MSG_W, MSG_H);

		printf("[Test] plain text\n");
		setMessage("a e");
		int ascii_ink = Ink();
		setMessage("");
		Test::Assert(ascii_ink != Ink(), "could not see the message");

		// UTF-8 letters draw the same as their Latin-1 bytes (the \x escapes).
		printf("[Test] UTF-8 and Latin-1 letters\n");
		setMessage("ä é");
		int utf8_ink = Ink();
		setMessage("\xE4 \xE9");
		Test::AssertEqual(utf8_ink, Ink());
		Test::Assert(utf8_ink != ascii_ink, "the accents are missing");

		// Both in one word.
		printf("[Test] UTF-8 and Latin-1 letters in one word\n");
		setMessage("Générique");
		utf8_ink = Ink();
		setMessage("G\xE9nérique");
		Test::AssertEqual(utf8_ink, Ink());

		// The spacing between characters is added once per letter.
		printf("[Test] character spacing\n");
		setMessage("éä")->HSpace = 5;
		utf8_ink = Ink();
		setMessage("\xE9\xE4")->HSpace = 5;
		Test::AssertEqual(utf8_ink, Ink());

		// Two words that fit on a line only if that spacing is counted once per
		// letter when measuring a word.
		printf("[Test] word wrap\n");
		setMessage("ééé ééé")->HSpace = 6;
		utf8_ink = Ink();
		setMessage("\xE9\xE9\xE9 \xE9\xE9\xE9")->HSpace = 6;
		Test::AssertEqual(utf8_ink, Ink());

		// A lone byte that isn't UTF-8, such as a font's symbol, is a character:
		// it draws the glyph for its own value, just as the UTF-8 letter with
		// that value does.
		printf("[Test] invalid UTF-8\n");
		setMessage("\xC3!\xA9");
		int invalid_ink = Ink();
		setMessage("Ã!©");
		Test::AssertEqual(invalid_ink, Ink());

		Test::End();
	}
}
