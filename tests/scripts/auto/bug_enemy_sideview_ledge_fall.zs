#include "std.zh"
#include "auto/test_runner.zs"

// With 'Broken Enemy Sideview Platform Hitbox', an enemy in sideview checked only one point under
// its feet, near its left edge, so it fell off a ledge to its right while it was still mostly
// over the ledge. In 2.50 it checked a second point 8 pixels to the right, so it kept standing:
// "The Forbidden City" has a puzzle where an enemy has to fall straight down past a ledge onto a
// switch. Quests from before that changed get '2.50 Enemy Sideview Platform Hitbox'.
// https://github.com/ZQuestClassic/ZQuestClassic/issues/1454
generic script bug_enemy_sideview_ledge_fall
{
	const int CMB_AIR = 3300;
	const int CMB_SOLID = 3301;

	// Not in ffrules.zh.
	const int qr_OLD_250_ENEMY_SIDEVIEW_PLATFORM_HITBOX = 495;
	const int qr_BROKEN_ENEMY_SIDEVIEW_PLATFORM_HITBOX = 584;

	// Stands an enemy on top of the ledge at x, and returns whether it fell off.
	bool falls(int x)
	{
		npc n = Screen->CreateNPC(NPC_DARKNUT1);
		n->X = x;
		n->Y = 80;
		// Stunned, so it doesn't walk (on spawning, it would line up with the grid).
		n->Stun = 1000;
		n->MoveFlags[NPCMV_OBEYS_GRAVITY] = true;
		Waitframes(60);
		bool fell = n->Y > 80;
		printf("enemy at x=%d: %s (y=%d)\n", x, fell ? "fell" : "stayed", n->Y);
		n->Remove();
		Waitframe();
		return fell;
	}

	void useRules(bool broken, bool old_250)
	{
		Game->FFRules[qr_BROKEN_ENEMY_SIDEVIEW_PLATFORM_HITBOX] = broken;
		Game->FFRules[qr_OLD_250_ENEMY_SIDEVIEW_PLATFORM_HITBOX] = old_250;
		if (!broken)
			printf("new hitbox:\n");
		else if (old_250)
			printf("broken hitbox, 2.50:\n");
		else
			printf("broken hitbox:\n");
	}

	// Turns a combo into a blank one of the given type, with a visible tile.
	combodata setupCombo(int cid, int type)
	{
		combodata cd = Game->LoadComboData(cid);
		cd->Type = type;
		cd->Tile = Game->LoadComboData(12)->Tile;
		cd->Walk = 0;
		cd->Effect = 1111b;
		for (int i = 0; i < 16; i++)
			cd->Flags[i] = false;
		for (int i = 0; i < 4; i++)
			cd->Attributes[i] = 0;
		for (int i = 0; i < 8; i++)
			cd->Attribytes[i] = 0;
		return cd;
	}

	int pos(int col, int row)
	{
		return col + row * 16;
	}

	void Label(char32[] what)
	{
		printf("== %s\n", what);
	}

	void run()
	{
		Test::Init();

		setupCombo(CMB_AIR, CT_NONE);
		combodata solid = setupCombo(CMB_SOLID, CT_NONE);
		solid->Walk = 1111b;

		dmapdata dm = Game->LoadDMapData(Test::TestingDmap);
		dm->Sideview = true;

		// A ledge from x=128 rightward, with its top at y=96, over a floor at y=144.
		mapdata scr = Game->LoadTempScreen(0);
		for (int i = 0; i < 176; i++)
			scr->ComboD[i] = CMB_AIR;
		for (int col = 0; col < 16; col++)
			scr->ComboD[pos(col, 9)] = CMB_SOLID;
		for (int col = 8; col < 16; col++)
			scr->ComboD[pos(col, 6)] = CMB_SOLID;
		Hero->X = 16;
		Hero->Y = 128;
		Waitframe();

		Label("half over the edge: x+4 is past it, x+12 isn't");
		useRules(false, false);
		Test::Assert(!falls(120), "the enemy stands on the ledge");
		useRules(true, false);
		Test::Assert(falls(120), "the enemy falls off the ledge");
		useRules(true, true);
		Test::Assert(!falls(120), "the enemy stands on the ledge, as in 2.50");

		Label("over the gap: x+4 and x+12 are past the edge");
		useRules(false, false);
		Test::Assert(falls(114), "the enemy falls off the ledge");
		useRules(true, false);
		Test::Assert(falls(114), "the enemy falls off the ledge");
		useRules(true, true);
		Test::Assert(falls(114), "the enemy falls off the ledge, as in 2.50");

		dm->Sideview = false;
		Test::End();
	}
}
