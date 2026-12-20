// An item that gives some rupees and a key when picked up.
//
// Setup: assign SupplyCrate to an Item slot. Make a new item in Quest > Items,
// set its Type to an unused one, like zz067, and give it a tile. On its Scripts
// tab, press "Pickup Script Setup" and choose SupplyCrate.

// For the Rand(min, max) function.
#include "std.zh"

// An "itemdata script" runs for an item. As a pickup script, it runs when the
// Hero picks the item up.
itemdata script SupplyCrate
{
	void run()
	{
		// A pickup script runs for one frame only. There is no loop, and it
		// can't wait for later frames.

		// Counters hold the Hero's rupees, bombs, arrows, keys, and so on.
		// Counter[] is the current amount, and MCounter[] is the max.
		// DCounter[] adds to a counter a little at a time, with a sound,
		// like picking up rupees normally does.
		int rupees = Rand(5, 20);
		Game->DCounter[CR_RUPEES] += rupees;

		// Give a key, unless the Hero already has as many as they can carry.
		if (Game->Counter[CR_KEYS] < Game->MCounter[CR_KEYS])
			Game->Counter[CR_KEYS] += 1;

		printf("Supply crate: %d rupees. Keys: %d\n", rupees, Game->Counter[CR_KEYS]);
	}
}
