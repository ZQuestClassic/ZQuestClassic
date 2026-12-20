// Press Ex1 to stab with a sword. ZC already has swords, so this one is
// simple. It shows how a script can create a weapon that hurts enemies.
//
// Setup: assign HeroSwordStab to the "Active" slot on the Hero tab. The Hero
// has only one Active script. To use this together with another Hero script,
// such as the dash, combine both into one script.

// The standard library that comes with ZC. Most scripts include it.
#include "std.zh"

hero script HeroSwordStab
{
	const int STAB_FRAMES = 12; // How many frames the sword stays out.
	const int DAMAGE = 2;       // Damage per hit. Enemy HP uses the same units.
	const int SWORD_SPRITE = 0; // Weapon sprite 0 is the Wooden Sword.

	void run()
	{
		while (true)
		{
			bool can_stab = Hero->Action == LA_NONE || Hero->Action == LA_WALKING;
			if (Input->Press[CB_EX1] && can_stab)
				Stab();

			Waitframe();
		}
	}

	void Stab()
	{
		// An lweapon is a weapon that belongs to the Hero ("L" was for Link):
		// it hurts enemies, not the Hero. eweapons belong to enemies.
		//
		// LW_SCRIPT1 is a weapon type with no built-in behavior, so it does
		// exactly what this script tells it to.
		lweapon sword = Screen->CreateLWeapon(LW_SCRIPT1);

		// UseSprite() sets the weapon's graphics from the "Sprite Data" list in
		// the editor.
		sword->UseSprite(SWORD_SPRITE);
		sword->Damage = DAMAGE;

		// Enemies take damage from this weapon as if it were a sword. They
		// use their sword defense, and it can cut bushes.
		sword->Weapon = LW_SWORD;

		// Weapons move forward by Step every frame. This one stays put.
		sword->Step = 0;

		// A scripted weapon disappears when it hits an enemy, like an arrow.
		// 0 lets it hit any number of enemies, like a sword.
		sword->PierceCount = 0;

		int dir = Hero->Dir;
		sword->Dir = dir;

		// The sword sprite points up. Its next tile is the same sword
		// pointing right. Flip mirrors a tile.
		if (dir == DIR_DOWN)
		{
			sword->Flip = FLIP_VERTICAL;
		}
		else if (dir == DIR_LEFT)
		{
			sword->Tile = sword->OriginalTile + 1;
			sword->Flip = FLIP_HORIZONTAL;
		}
		else if (dir == DIR_RIGHT)
		{
			sword->Tile = sword->OriginalTile + 1;
		}

		for (int i = 0; i < STAB_FRAMES; ++i)
		{
			// A weapon can be removed by the engine (for example, by
			// leaving the screen), after which the pointer is no longer
			// valid. Always check before using a pointer saved from an
			// earlier frame.
			if (!sword->isValid())
				return;

			// Keep the sword in front of the Hero. The Hero and the sword are
			// 16x16 pixels, and X and Y are their top-left corners.
			if (dir == DIR_UP)
			{
				sword->X = Hero->X;
				sword->Y = Hero->Y - 12;
			}
			else if (dir == DIR_DOWN)
			{
				sword->X = Hero->X;
				sword->Y = Hero->Y + 12;
			}
			else if (dir == DIR_LEFT)
			{
				sword->X = Hero->X - 12;
				sword->Y = Hero->Y;
			}
			else if (dir == DIR_RIGHT)
			{
				sword->X = Hero->X + 12;
				sword->Y = Hero->Y;
			}

			// Stop the Hero from walking, turning, or using items while
			// stabbing.
			Input->Button[CB_UP] = false;
			Input->Button[CB_DOWN] = false;
			Input->Button[CB_LEFT] = false;
			Input->Button[CB_RIGHT] = false;
			Input->Button[CB_A] = false;
			Input->Button[CB_B] = false;

			Waitframe();
		}

		if (sword->isValid())
			sword->Remove();
	}
}
