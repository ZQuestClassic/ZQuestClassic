// Counts the enemies the Hero defeats over the whole game, and pays a bounty
// of rupees for every 10.
//
// Setup: assign EnemyBounty to a Generic slot. Then in Quest > Init Data, on
// the GenScript tab, select EnemyBounty, press Edit, and check "Run from
// Start".

// The standard library that comes with ZC. Most scripts include it.
#include "std.zh"

// A variable declared outside any script is global. Global variables are
// saved in the save file, so the count carries on between play sessions.
int enemies_defeated = 0;

// A "generic script" isn't attached to anything in the quest. It runs in the
// background, from the start of the game if "Run from Start" is checked, or
// when another script starts it.
generic script EnemyBounty
{
	const int BOUNTY_EVERY = 10; // Enemies per bounty.
	const int BOUNTY = 5;        // Rupees per bounty.

	void run()
	{
		// Instead of checking something every frame, a generic script can
		// wait for events. "this" is the script's genericdata, and its
		// EventListen[] array says which events to wait for.
		this->EventListen[GENSCR_EVENT_ENEMY_DEATH] = true;

		while (true)
		{
			// WaitEvent() pauses the script until one of those events
			// happens, and returns which one. The game keeps running in
			// the meantime.
			int event = WaitEvent();
			if (event == GENSCR_EVENT_ENEMY_DEATH)
				OnEnemyDeath();
		}
	}

	void OnEnemyDeath()
	{
		// While an event is happening, Game->EventData[] holds its details.
		// For an enemy death, GENEV_EDEATH_NPC is the enemy that is dying.
		npc enemy = Game->EventData[GENEV_EDEATH_NPC];

		enemies_defeated += 1;
		printf("Defeated enemy %d. Total: %d\n", enemy->ID, enemies_defeated);

		// % is the remainder of a division, so this is true on every 10th
		// enemy.
		if (enemies_defeated % BOUNTY_EVERY == 0)
		{
			Game->DCounter[CR_RUPEES] += BOUNTY;
			printf("Bounty! %d rupees.\n", BOUNTY);
		}
	}
}
