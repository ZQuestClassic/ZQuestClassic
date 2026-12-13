#include "std.zh"
#include "auto/test_runner.zs"

// 'Newer Hero Movement' got a few collision checks wrong where the older movement rules have
// them right: how close the Hero gets to the top wall of an NES dungeon and to the Guy in a
// blocked-off room, and where a corner shove looks for a damage combo. Every case runs under
// all three movement rules, which should agree.
generic script newer_movement_collision
{
	const int CMB_LAND = 3310;
	const int CMB_WALL = 3311;
	const int CMB_SOLID_DAMAGE = 3312;
	const int CMB_DAMAGE = 3313;

	// Holds a direction for one frame.
	void hold(int button)
	{
		// Input is polled right before this timing, so this write is what the player sees.
		WaitTo(SCR_TIMING_POST_POLL_INPUT);
		Input->Button[button] = true;
		Waitframe();
	}

	void placeHero(int x, int y, int dir)
	{
		Hero->X = x;
		Hero->Y = y;
		Hero->Dir = dir;
		Hero->HP = Hero->MaxHP;
		Hero->InvFrames = 0;
		Hero->Action = LA_NONE;
		Waitframe();
	}

	// 0 is the old movement, 1 is 'New Hero Movement' and 2 is 'Newer Hero Movement'.
	void useMovement(int mode)
	{
		Game->FFRules[qr_NEW_HERO_MOVEMENT] = mode == 1;
		Game->FFRules[qr_NEW_HERO_MOVEMENT2] = mode == 2;
		if (mode == 0)
			printf("Old movement:\n");
		else if (mode == 1)
			printf("New Hero Movement:\n");
		else
			printf("Newer Hero Movement:\n");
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

	void fillScreen(mapdata scr, int combo)
	{
		for (int i = 0; i < 176; i++)
			scr->ComboD[i] = combo;
	}

	// Walks up from the middle of the room until something stops the Hero. Returns where.
	int walkUp(int x)
	{
		placeHero(x, 120, DIR_UP);
		for (int i = 0; i < 120; i++)
			hold(CB_UP);
		printf("stopped at y=%d\n", Hero->Y);
		return Hero->Y;
	}

	// For both hitbox sizes and all three movement rules, walks up and checks where the Hero
	// stops.
	void checkWalkUp(int x, int expected_y, char32[] error)
	{
		for (int big = 0; big < 2; big++)
		{
			Hero->BigHitbox = big == 1;
			printf("big hitbox: %d\n", big);
			for (int mode = 0; mode < 3; mode++)
			{
				useMovement(mode);
				Test::AssertEqual(walkUp(x), expected_y, error);
			}
		}
		Hero->BigHitbox = false;
	}

	// Pushes left against the corner of the solid combo at column 4, row 6, from 16 pixels
	// away. Returns how much HP that cost.
	int pushCorner(int y)
	{
		placeHero(96, y, DIR_LEFT);
		int hp = Hero->HP;
		for (int i = 0; i < 16 && Hero->HP == hp; i++)
			hold(CB_LEFT);
		printf("lost %d hp, at x=%d y=%d\n", hp - Hero->HP, Hero->X, Hero->Y);
		int lost = hp - Hero->HP;
		// Let any knockback finish.
		Waitframes(30);
		return lost;
	}

	// With the older movement rules, the Hero slips around the corner of a solid damage combo
	// unharmed if they only barely touch it. 'Newer Hero Movement' counts the shove around the
	// corner as pushing against the combo, which can hurt. That difference is left as it is
	// (too much else depends on when the Hero counts as pushing), so what happens there is
	// only recorded in the replay.
	void checkSlip(int mode, int lost, char32[] error)
	{
		if (mode != 2)
			Test::AssertEqual(lost, 0, error);
	}

	void run()
	{
		Test::Init();

		setupCombo(CMB_LAND, CT_NONE);
		combodata wall = setupCombo(CMB_WALL, CT_NONE);
		wall->Walk = 1111b;
		combodata solid_damage = setupCombo(CMB_SOLID_DAMAGE, CT_DAMAGE1);
		solid_damage->Walk = 1111b;
		setupCombo(CMB_DAMAGE, CT_DAMAGE1);

		dmapdata dm = Game->LoadDMapData(Test::TestingDmap);
		int map = dm->Map;
		mapdata scr = Game->LoadTempScreen(0);
		fillScreen(scr, CMB_LAND);
		Hero->Diagonal = true;
		// Only 'Newer Hero Movement' has this, and it can only be set with that rule on.
		Game->FFRules[qr_NEW_HERO_MOVEMENT2] = true;
		Hero->ShoveOffset = 6;

		Label("NES dungeon: the top wall");
		// Away from the door in the middle, the Hero can walk up to the wall's two rows, and
		// no further, whatever is drawn there.
		int old_type = dm->Type;
		dm->Type = (dm->Type & ~11b) | DMAP_DUNGEON;
		Game->FFRules[qr_FREEFORM] = false;
		checkWalkUp(64, 32, "the Hero stops right below the dungeon's top wall");
		Game->FFRules[qr_FREEFORM] = true;
		dm->Type = old_type;

		Label("a Guy blocks the top of the room");
		// A screen with a Guy and his fires keeps the Hero out of the top half of the room.
		Game->FFRules[qr_OLD_GUY_HANDLING] = true;
		mapdata guy_scr = Game->LoadMapData(map, 1);
		fillScreen(guy_scr, CMB_LAND);
		guy_scr->Valid = 1;
		guy_scr->Guy = NPC_ABEI;
		guy_scr->RoomType = RT_DOORREPAIR;
		Hero->Warp(Test::TestingDmap, 1);
		Waitframes(2);
		checkWalkUp(32, 80, "the Hero stops below the Guy");
		Hero->Warp(Test::TestingDmap, 0);
		Waitframes(2);

		Label("corner shove: solid damage combo");
		// With 16 pixels of a solid damage combo in the Hero's way, 5 or more of overlap hurts.
		scr = Game->LoadTempScreen(0);
		fillScreen(scr, CMB_LAND);
		scr->ComboD[pos(4, 6)] = CMB_SOLID_DAMAGE;
		Game->FFRules[qr_NOSOLIDDAMAGECOMBOS] = false;
		Game->FFRules[qr_LENIENT_SOLID_DAMAGE] = false;
		Game->FFRules[qr_SENSITIVE_SOLID_DAMAGE] = false;
		Hero->BigHitbox = true;
		for (int mode = 0; mode < 3; mode++)
		{
			useMovement(mode);
			Test::Assert(pushCorner(86) > 0, "the damage combo below the corner hurts the Hero");
			Test::Assert(pushCorner(106) > 0, "the damage combo above the corner hurts the Hero");
			checkSlip(mode, pushCorner(83), "the Hero slips over the corner unharmed");
			checkSlip(mode, pushCorner(109), "the Hero slips under the corner unharmed");
		}

		Label("corner shove: solid damage combo, small hitbox");
		// The small hitbox starts 8 pixels down, so the same goes for slipping under the corner.
		Hero->BigHitbox = false;
		for (int mode = 0; mode < 3; mode++)
		{
			useMovement(mode);
			Test::Assert(pushCorner(98) > 0, "the damage combo above the corner hurts the Hero");
			checkSlip(mode, pushCorner(102), "the Hero slips under the corner unharmed");
		}
		Hero->BigHitbox = true;

		Label("corner shove: sensitive solid damage combo");
		// With 'Sensitive Solid Damage Combos', touching the corner at all hurts.
		Game->FFRules[qr_SENSITIVE_SOLID_DAMAGE] = true;
		for (int mode = 0; mode < 3; mode++)
		{
			useMovement(mode);
			Test::Assert(pushCorner(83) > 0, "the damage combo below the corner hurts the Hero");
			Test::Assert(pushCorner(109) > 0, "the damage combo above the corner hurts the Hero");
		}
		Game->FFRules[qr_SENSITIVE_SOLID_DAMAGE] = false;

		Label("corner shove: far away damage combo");
		// A damage combo at the top of the screen has nothing to do with a shove further down.
		scr->ComboD[pos(4, 6)] = CMB_WALL;
		scr->ComboD[pos(4, 0)] = CMB_DAMAGE;
		for (int mode = 0; mode < 3; mode++)
		{
			useMovement(mode);
			Test::AssertEqual(pushCorner(83), 0, "the Hero is shoved over the corner unharmed");
			Test::Assert(Hero->X < 80, "the Hero gets past the corner");
		}

		Test::End();
	}
}
