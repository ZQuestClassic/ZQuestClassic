// An enemy that wanders around and shoots fireballs at the Hero.
//
// Setup: assign SimpleEnemy to an NPC slot. In the Enemy Editor, set an
// enemy's Type to "Other" (not "Other (Floating)"), which has no movement of
// its own, and set its script to SimpleEnemy on the Scripts tab. Then place
// that enemy on a screen.

// For the Angle() and Rand(min, max) functions.
#include "std.zh"

// An "npc script" runs on an enemy, for as long as the enemy is alive.
npc script SimpleEnemy
{
	const int WALK_SPEED = 0.5;        // Pixels per frame.
	const int SHOOT_EVERY = 120;       // Frames between fireballs.
	const int FIREBALL_SPEED = 150;    // Hundredths of a pixel per frame.

	void run()
	{
		// Rand(4) gives a random whole number from 0 to 3, which are the
		// values of DIR_UP, DIR_DOWN, DIR_LEFT and DIR_RIGHT.
		int dir = Rand(4);
		int walk_frames = 0;
		int shoot_timer = SHOOT_EVERY;

		// When the enemy dies, the engine ends the script, so the loop
		// doesn't need to check for that.
		while (true)
		{
			// Every so often, or when something is in the way, turn to a
			// new direction. Rand(30, 90) gives a number from 30 to 90.
			if (walk_frames <= 0 || !this->CanMove(dir, WALK_SPEED))
			{
				dir = Rand(4);
				walk_frames = Rand(30, 90);
			}

			// "this" is the enemy. Dir decides which way its graphics face.
			// Move() moves it, unless something solid is in the way.
			this->Dir = dir;
			this->Move(dir, WALK_SPEED);
			walk_frames -= 1;

			shoot_timer -= 1;
			if (shoot_timer <= 0)
			{
				// Only run() can use "this", so it passes the enemy to
				// Shoot().
				Shoot(this);
				shoot_timer = SHOOT_EVERY;
			}

			Waitframe();
		}
	}

	void Shoot(npc enemy)
	{
		// An eweapon is an enemy weapon, which hurts the Hero.
		eweapon fireball = Screen->CreateEWeapon(EW_FIREBALL);
		fireball->X = enemy->X;
		fireball->Y = enemy->Y;

		// WeaponDamage is the "W. Damage" field on the Attack tab of the Enemy
		// Editor, so you can set the damage per enemy in the editor.
		fireball->Damage = enemy->WeaponDamage;

		// An angular weapon flies at an angle instead of in one of the
		// four directions. Angle() gives the angle from the enemy to the
		// Hero, in degrees.
		fireball->Angular = true;
		fireball->DegAngle = Angle(enemy->X, enemy->Y, Hero->X, Hero->Y);
		fireball->Step = FIREBALL_SPEED;
	}
}
