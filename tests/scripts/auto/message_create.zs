// Tests Game->CreateMessage, messagedata->CopyStyle and messagedata->ID.

#include "std.zh"
#include "auto/test_runner.zs"

generic script message_create
{
	void run()
	{
		Test::Init();
		Game->FFRules[qr_ALLOWFASTMSG] = false;
		Game->FFRules[qr_OLD_SCRIPTS_MESSAGE_DATA_BINARY_ENCODING] = false;

		int count = Game->NumMessages;
		messagedata first = Game->LoadMessageData(1);
		Test::AssertEqual(first->ID, 1);

		// A new message gets the next ID, and the editor's defaults.
		messagedata plain = Game->CreateMessage();
		Test::AssertEqual(plain->ID, count + 1);
		Test::AssertEqual(Game->NumMessages, count + 1);
		Test::AssertEqual(Game->LoadMessageData(count + 1)->ID, count + 1);
		Test::AssertEqual(plain->Length, 0);
		Test::AssertEqual(plain->Next, 0);
		Test::AssertEqual(plain->Tile, 0);
		Test::AssertEqual(plain->X, 24);
		Test::AssertEqual(plain->Y, 32);
		Test::AssertEqual(plain->ListPosition, count + 1);

		// Copying takes the style, but not the text or the next message.
		first->Set("first");
		first->Next = plain->ID;
		first->Width = 120;
		first->Margins[DIR_LEFT] = 5;
		first->MoreIconX = 77;
		messagedata copy = Game->CreateMessage();
		Test::AssertEqual(copy->ID, count + 2);
		Test::AssertEqual(Game->NumMessages, count + 2);
		copy->Set("mine");
		copy->Next = 1;
		copy->CopyStyle(first);
		char32 text[8];
		copy->Get(text);
		Test::AssertEqual(strcmp(text, "mine"), 0);
		Test::AssertEqual(copy->Next, 1);
		copy->Set("");
		copy->Next = 0;
		Test::AssertEqual(copy->Length, 0);
		Test::AssertEqual(copy->Next, 0);
		Test::AssertEqual(copy->Tile, first->Tile);
		Test::AssertEqual(copy->Width, 120);
		Test::AssertEqual(copy->Margins[DIR_LEFT], 5);
		Test::AssertEqual(copy->MoreIconX, 77);
		Test::AssertEqual(copy->ListPosition, count + 2);
		first->Next = 0;

		// The copy is its own message.
		copy->Width = 160;
		Test::AssertEqual(first->Width, 120);

		// Copying from an invalid message is an error, and changes nothing.
		messagedata bad = Game->CreateMessage();
		Test::AssertEqual(bad->ID, count + 3);
		bad->CopyStyle(NULL);
		Test::AssertEqual(bad->Tile, 0);

		// A created message can be shown, and chained to.
		copy->Set("created");
		copy->Next = bad->ID;
		bad->Set("next");
		Screen->Message(copy->ID);
		int limit = 60 * 10;
		while (Screen->ShowingMessage && limit > 0)
		{
			limit--;
			WaitTo(SCR_TIMING_POST_DRAW);
			Input->Button[CB_A] = true;
			Waitframe();
		}
		Test::Assert(limit > 0, "message never ended");

		Test::End();
	}
}
