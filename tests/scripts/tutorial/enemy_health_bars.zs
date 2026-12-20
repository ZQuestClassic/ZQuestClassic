// Draws a health bar above every enemy on the screen.
//
// Setup: none, beyond compiling with Smart Assign. A global script named
// "Active" goes into the global Active slot by itself, and runs for the whole
// game.

// The standard library that comes with ZC. Most scripts include it.
#include "std.zh"

// A "global script" is not attached to anything. The Active one starts when
// the game starts, so use it for anything that should always run.
global script Active
{
	const int BAR_HEIGHT = 2;
	const int BAR_LAYER = 6;          // Above the map and the sprites.
	// Colors are palette entries, written in hex as 0xCN: C is the CSet (0-F)
	// and N is the color in it (0-F). In a new quest's palette, 0x52 (CSet 5,
	// color 2) is green and 0x02 is gray. See Quest > Graphics > Palettes.
	const int COLOR_FULL = 0x52;
	const int COLOR_EMPTY = 0x02;

	void run()
	{
		while (true)
		{
			// The global Active script runs before the enemies move each
			// frame. Waitdraw() waits until they have moved, but the frame
			// hasn't been drawn yet, so the bars line up with the enemies.
			Waitdraw();

			// Screen->NPCs is every enemy on the screen. This loop runs
			// once for each of them, with "enemy" set to that enemy.
			for (enemy : Screen->NPCs)
			{
				if (HasHealthBar(enemy))
					DrawHealthBar(enemy);
			}

			Waitframe();
		}
	}

	// A function that returns a value is declared with that type instead of
	// void.
	bool HasHealthBar(npc enemy)
	{
		// Some enemies don't really have health, so skip them. A switch picks
		// a case by value.
		switch (enemy->Type)
		{
			case NPCT_GUY:        // People, like the old man in a cave.
			case NPCT_FAIRY:
			case NPCT_TRAP:
			case NPCT_ROCK:       // Falling rocks.
			case NPCT_PROJECTILE: // Statues that shoot.
			case NPCT_SPINTILE:
			case NPCT_NONE:
				return false;
		}

		return enemy->HP > 0;
	}

	void DrawHealthBar(npc enemy)
	{
		// The npc only knows its current HP. Its max HP is in its npcdata, the
		// same data the Enemy Editor shows.
		npcdata data = Game->LoadNPCData(enemy->ID);
		int max_hp = data->HP;
		if (max_hp <= 0)
			return;

		// The bar is as wide as the enemy, and sits just above it.
		int width = enemy->TileWidth * 16;
		int x = enemy->X;
		int y = enemy->Y - BAR_HEIGHT - 2;
		// Divide first: width * HP could be too big for an int.
		int filled = width * (enemy->HP / max_hp);
		if (filled > width)
			filled = width;

		// Rectangle() takes two corners: (x, y) and (x2, y2).
		Screen->Rectangle(BAR_LAYER, x, y, x + width - 1, y + BAR_HEIGHT - 1, COLOR_EMPTY);
		if (filled >= 1)
			Screen->Rectangle(BAR_LAYER, x, y, x + filled - 1, y + BAR_HEIGHT - 1, COLOR_FULL);
	}
}
