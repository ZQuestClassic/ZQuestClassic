// A combo that heals the Hero while they stand on it.
//
// Setup: assign HealingSpring to a Combo slot. In the Combo Editor, set the
// script of a combo to HealingSpring on the Script tab, then place that combo
// on a screen (on layer 0).

// The standard library that comes with ZC. Most scripts include it.
#include "std.zh"

// A "combodata script" runs on every combo on the screen that has it.
combodata script HealingSpring
{
	const int HEAL_EVERY = 16; // Frames between heals.

	void run()
	{
		int timer = 0;

		while (true)
		{
			// In a combo script, this->X and this->Y are where this combo is,
			// measured like Hero->X and Hero->Y. The Hero is standing on it
			// when their positions are less than half a combo (8 pixels) apart.
			bool on_spring = Abs(Hero->X - this->X) < 8 && Abs(Hero->Y - this->Y) < 8;

			if (on_spring && Hero->HP < Hero->MaxHP)
			{
				timer += 1;
				if (timer >= HEAL_EVERY)
				{
					timer = 0;
					Heal();
				}
			}
			else
			{
				timer = 0;
			}

			Waitframe();
		}
	}

	void Heal()
	{
		// HP counts in fractions of a heart. How many make a heart is set
		// per quest (16, unless changed), so look it up instead of assuming.
		int hp_per_heart = Game->Generic[GEN_HP_PER_HEART];

		// Heal a quarter of a heart, but not past the Hero's max HP.
		Hero->HP += hp_per_heart / 4;
		if (Hero->HP > Hero->MaxHP)
			Hero->HP = Hero->MaxHP;

		Audio->PlaySound(SFX_REFILL);
	}
}
