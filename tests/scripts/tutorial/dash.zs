// Press Ex2 to dash forward a short way.
//
// Setup: assign HeroDash to the "Active" slot on the Hero tab. The Hero's
// Active script runs for the whole game. The Ex2 button is set in the player's
// controls settings.

// std.zh is the standard library that comes with ZC. This script uses its
// CanWalk() function.
#include "std.zh"

// A "hero script" runs on the Hero.
hero script HeroDash
{
	// Constants make the numbers below easy to find and tweak.
	const int DASH_SPEED = 4;       // Pixels per frame.
	const int DASH_FRAMES = 10;     // How many frames a dash lasts.
	const int COOLDOWN_FRAMES = 30; // Frames to wait before the next dash.

	void run()
	{
		// A local variable keeps its value across Waitframe() calls, because
		// the script is paused there rather than starting over.
		int cooldown = 0;

		while (true)
		{
			if (cooldown > 0)
				cooldown -= 1;

			// Press[] is true only on the frame the button goes down, so
			// holding Ex2 does not dash again and again. Button[] would be
			// true for every frame the button is held.
			//
			// Only dash while the Hero is standing or walking, not while
			// attacking, being knocked back, swimming, and so on.
			bool can_dash = Hero->Action == LA_NONE || Hero->Action == LA_WALKING;
			if (Input->Press[CB_EX2] && cooldown == 0 && can_dash)
			{
				Dash();
				cooldown = COOLDOWN_FRAMES;
			}

			Waitframe();
		}
	}

	// Dash() is an ordinary function. It can call Waitframe() too, and run()
	// continues once it returns.
	void Dash()
	{
		// Hero->Dir is the direction the Hero faces: DIR_UP, DIR_DOWN,
		// DIR_LEFT or DIR_RIGHT.
		int dir = Hero->Dir;

		for (int i = 0; i < DASH_FRAMES; ++i)
		{
			// Move one pixel at a time, so the Hero stops right up against a
			// wall instead of stopping a few pixels short of it.
			for (int step = 0; step < DASH_SPEED; ++step)
			{
				// CanWalk() checks for solid combos one pixel ahead.
				if (!CanWalk(Hero->X, Hero->Y, dir, 1, false))
					break;

				if (dir == DIR_UP)
					Hero->Y -= 1;
				else if (dir == DIR_DOWN)
					Hero->Y += 1;
				else if (dir == DIR_LEFT)
					Hero->X -= 1;
				else if (dir == DIR_RIGHT)
					Hero->X += 1;
			}

			// Writing false to a button "eats" it for this frame. Hero scripts
			// run before the Hero moves, so this stops the Hero from walking
			// or turning during the dash.
			Input->Button[CB_UP] = false;
			Input->Button[CB_DOWN] = false;
			Input->Button[CB_LEFT] = false;
			Input->Button[CB_RIGHT] = false;

			Waitframe();
		}
	}
}
