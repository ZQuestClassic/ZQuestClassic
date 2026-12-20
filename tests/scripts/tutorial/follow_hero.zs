// An FFC that drifts toward the Hero, like a slow ghost.
//
// Setup: assign FollowHero to an FFC slot. Place an FFC on a screen, give it
// a combo (not combo 0) that is easy to see, and set its script to
// FollowHero. Optionally set "Speed" on the Exports tab of the FFC's Script
// Setup.

// The standard library that comes with ZC. Most scripts include it.
#include "std.zh"

ffc script FollowHero
{
	// An exported variable shows up in the editor, on the Exports tab of the
	// FFC's Script Setup, with the name and help text given here. The value
	// after "=" is the default, used when the field is left alone.
	//
	// "nonstatic" makes the variable belong to this one FFC, so two FFCs
	// with this script can have different speeds. Exported variables must be
	// nonstatic.
	@Export("Speed", "How many pixels the FFC moves each frame.")
	nonstatic int speed = 0.5;

	void run()
	{
		while (true)
		{
			// "this" is the FFC that the script is running on. X and Y are
			// its position in pixels, from the top-left corner of the
			// screen. Hero->X and Hero->Y are the Hero's position.
			//
			// ZScript's int holds 4 decimal places, so a speed of 0.5 moves
			// the FFC one pixel every two frames.

			// Move toward the Hero on the x axis, without going past them.
			if (this->X < Hero->X - speed)
				this->X += speed;
			else if (this->X > Hero->X + speed)
				this->X -= speed;
			else
				this->X = Hero->X;

			// Then the same on the y axis.
			if (this->Y < Hero->Y - speed)
				this->Y += speed;
			else if (this->Y > Hero->Y + speed)
				this->Y -= speed;
			else
				this->Y = Hero->Y;

			Waitframe();
		}
	}
}
