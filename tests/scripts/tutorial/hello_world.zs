// The first script of the "Learn ZScript" pages. It shows a message on the
// screen, and prints a line to the console.
//
// Setup: assign HelloWorld to an FFC slot, then place an FFC on a screen, give
// it any combo except combo 0, and set its script to HelloWorld.

// The standard library that comes with ZC. Most scripts include it.
#include "std.zh"

// An "ffc script" runs on an FFC (a freeform combo) placed on a screen.
ffc script HelloWorld
{
	// Every script has a run() function. The engine calls it when the script
	// starts. For an FFC script, that's when the Hero enters the FFC's screen.
	void run()
	{
		// printf writes a line to the console. In the player, open it with
		// "ZC > Show Console". %d is replaced by the next argument.
		printf("Hello, world! The Hero is at %d, %d\n", Hero->X, Hero->Y);

		// Without a loop, run() would return here and the script would end.
		// This loop keeps it going for as long as the Hero is on the screen.
		while (true)
		{
			// Draws text, centered at x=128 and y=24 (the screen is 256
			// pixels wide). Drawings only last one frame, so draw again every
			// frame to keep the text on screen.
			//
			// The arguments are: layer, x, y, font, text color, background
			// color (-1 for none), alignment, and the text.
			Screen->DrawString(6, 128, 24, FONT_Z1, 0x01, -1, TF_CENTERED, "Hello, world!");

			// Waits until the next frame. A loop that never waits would freeze
			// the game, so every loop that runs over time needs a Waitframe().
			Waitframe();
		}
	}
}
