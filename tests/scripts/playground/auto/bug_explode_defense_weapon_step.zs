#include "std.zh"
#include "auto/test_runner.zs"

// An enemy that explodes when hit (the 'Explode' defense outcomes) leaves a
// bomb blast behind. The blast used to pick up the speed of the enemy's own
// weapon, so for an enemy that shoots (an octorok, say) the blast flew off
// across the screen instead of going off where the enemy stood, and never
// hurt anything.
//
// It also played the sound of the enemy's weapon instead of the bomb blast
// sound. The replay of this test is recorded in debug mode, which records each
// sound played ("sfx Bomb blast"), so it checks that too.
generic script bug_explode_defense_weapon_step
{
	void testExplosion(int defense, int weaponId, char32[] name)
	{
		Test::Label(name);
		Test::clearNPCs();
		Test::clearWeapons();
		Waitframe();

		// Octoroks shoot rocks, which move.
		npc n = Screen->CreateNPC(NPC_OCTOROCK1S);
		n->X = 128;
		n->Y = 64;
		n->HP = 100;
		n->Step = 0;
		n->Haltrate = 0;
		n->Dir = DIR_DOWN;
		n->Defense[NPCD_ARROW] = defense;
		// Wait out the spawn animation, during which enemies can't be hit at all.
		Waitframes(60);
		int x = n->X;
		int y = n->Y;

		lweapon w = Screen->CreateLWeapon(LW_ARROW);
		w->X = n->X - 40;
		w->Y = n->Y;
		w->Dir = DIR_RIGHT;
		w->Step = 300;
		w->Damage = 4;

		eweapon blast;
		for (int i = 0; i < 20 && !blast; i++)
		{
			Waitframe();
			for (int j = Screen->NumEWeapons(); j > 0; j--)
			{
				eweapon e = Screen->LoadEWeapon(j);
				if (e->ID == weaponId)
					blast = e;
			}
		}
		if (w->isValid())
			Remove(w);
		Test::Assert(blast, "makes an explosion");
		if (!blast)
			return;
		Test::AssertEqual(blast->Step, 0, "the explosion has no speed");

		Waitframes(10);
		Test::Assert(blast->isValid(), "the explosion lasts");
		if (blast->isValid())
		{
			printf("%s: blast at %d, %d (enemy was at %d, %d), step %d\n", name, blast->X, blast->Y, x, y, blast->Step);
			Test::AssertEqual(blast->X, x, "the explosion stays put (x)");
			Test::AssertEqual(blast->Y, y, "the explosion stays put (y)");
		}
		Waitframes(60);
		Test::Assert(!blast->isValid(), "the explosion ends");
	}

	void run()
	{
		Test::Init();
		for (int i = 0; i < 176; i++)
		{
			Screen->ComboD[i] = 0;
			Screen->ComboF[i] = 0;
		}
		// Out of reach of the explosions.
		Hero->X = 16;
		Hero->Y = 144;
		Waitframe();

		testExplosion(NPCDT_BOMBEXPLOSION, EW_BOMBBLAST, "bomb explosion");
		testExplosion(NPCDT_SUPERBOMBEXPLOSION, EW_SBOMBBLAST, "superbomb explosion");
		testExplosion(NPCDT_HARMLESSEXPLOSION, EW_SBOMBBLAST, "harmless explosion");

		Test::End();
	}
}
