#include "std.zh"
#include "auto/test_runner.zs"

// With 'Newer Hero Movement', the Hero could never get into solid water: pushing against it
// with Flippers did nothing. Nor could they hop out of the water onto land. Most cases run under
// all three movement rules: the older two already handle this, so the results should match.
generic script newer_movement_water_hops
{
	const int CMB_LAND = 3300;
	const int CMB_WATER = 3301;
	const int CMB_WALL = 3302;
	const int CMB_SHALLOW = 3303;
	const int CMB_WALKABLE_WATER = 3304;
	const int CMB_HALF_WATER = 3305;
	// Open water from the quest's tileset, to draw the water with.
	const int CMB_WATER_LOOK = 190;

	// Not in ffrules.zh.
	const int qr_BROKEN_NEWER_MOVEMENT_WATER_HOPS = 493;
	const int qr_SLOW_SOLID_WATER_HOPS = 494;

	// How long the Hero pushes before a hop.
	const int PUSH_ANY = 0;
	const int PUSH_FULL = 1; // More than 22 frames.
	const int PUSH_SHORT = 2; // Less than 22 frames.
	const int PUSH_NONE = 3; // No push, and a hop at walking speed: less than 15 frames.

	bool swimming()
	{
		return Hero->Action == LA_SWIMMING || Hero->Action == LA_SIDESWIM;
	}

	bool onLand()
	{
		return Hero->Action == LA_NONE || Hero->Action == LA_WALKING;
	}

	// Holds a direction for one frame.
	void hold(int button)
	{
		// Input is polled right before this timing, so this write is what the player sees.
		WaitTo(SCR_TIMING_POST_POLL_INPUT);
		Input->Button[button] = true;
		Waitframe();
	}

	// Holds a direction until the Hero is in (or out of) the water. Returns how many
	// frames that took, or -1 if it didn't happen within max_frames.
	int holdUntil(int button, bool in_water, int max_frames = 120)
	{
		for (int i = 0; i < max_frames; i++)
		{
			if (in_water ? swimming() : onLand())
				return i;
			hold(button);
		}
		return -1;
	}

	// Holds a direction until the Hero is in (or out of) the water, then lets any hop finish.
	int swimTo(int button, bool in_water)
	{
		int frames = holdUntil(button, in_water);
		Waitframes(20);
		printf("%s after %d frames, at x=%d y=%d action=%d\n", in_water ? "got in" : "got out",
			frames, Hero->X, Hero->Y, Hero->Action);
		Test::Assert(frames >= 0, in_water ? "the Hero gets into the water" : "the Hero gets out of the water");
		Test::Assert(in_water ? swimming() : onLand(), in_water ? "the Hero is swimming" : "the Hero is on land");
		return frames;
	}

	void checkPush(int frames, int push)
	{
		if (push == PUSH_FULL)
			Test::Assert(frames > 22, "the Hero pushes for 22 frames before hopping");
		else if (push == PUSH_SHORT)
			Test::Assert(frames < 22, "the Hero hops right away");
		else if (push == PUSH_NONE)
			Test::Assert(frames < 15, "the Hero hops right away, at walking speed");
	}

	// Stands the Hero on land, facing right.
	void placeHero(int x = 80, int y = 80)
	{
		Hero->X = x;
		Hero->Y = y;
		Hero->Dir = DIR_RIGHT;
		Waitframe();
	}

	// Walks right from (x, y) into the water.
	int hopIn(int x = 80, int y = 80)
	{
		placeHero(x, y);
		int frames = swimTo(CB_RIGHT, true);
		Test::Assert(Hero->X > x + 8, "the Hero is in the water");
		return frames;
	}

	// Swims left out of the water, back to where hopIn() started.
	int getOut(int x = 80)
	{
		int frames = swimTo(CB_LEFT, false);
		Test::Assert(Hero->X <= x, "the Hero is back on land");
		return frames;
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

	// Under each movement rule, walks right from (x, y) into the water and back out.
	void hopInAndOut(int x, int y, int push_in, int push_out)
	{
		for (int mode = 0; mode < 3; mode++)
		{
			useMovement(mode);
			checkPush(hopIn(x, y), push_in);
			checkPush(getOut(x), push_out);
		}
	}

	combodata setupWater(int cid, int walk)
	{
		combodata cd = setupCombo(cid, CT_WATER);
		combodata look = Game->LoadComboData(CMB_WATER_LOOK);
		cd->Tile = look->Tile;
		cd->CSet = look->CSet;
		cd->Frames = look->Frames;
		cd->ASpeed = look->ASpeed;
		cd->Walk = walk;
		return cd;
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

	void fillRect(mapdata scr, int combo, int col1, int row1, int col2, int row2)
	{
		for (int col = col1; col <= col2; col++)
			for (int row = row1; row <= row2; row++)
				scr->ComboD[pos(col, row)] = combo;
	}

	// Holds a direction for a number of frames.
	void holdFor(int button, int frames)
	{
		for (int i = 0; i < frames; i++)
			hold(button);
	}

	// Holds two directions for a number of frames.
	void holdBothFor(int button1, int button2, int frames)
	{
		for (int i = 0; i < frames; i++)
		{
			WaitTo(SCR_TIMING_POST_POLL_INPUT);
			Input->Button[button1] = true;
			Input->Button[button2] = true;
			Waitframe();
		}
	}

	// Checks that the Hero never hopped away from where they should be.
	void checkOnLand(char32[] what, int min_x, int min_y)
	{
		printf("%s: x=%d y=%d action=%d\n", what, Hero->X, Hero->Y, Hero->Action);
		Test::Assert(onLand(), "the Hero is on land, not hopping");
		Test::Assert(Hero->X >= min_x && Hero->Y >= min_y, "the Hero didn't go through the wall");
	}

	// Under each movement rule, hops from (x, y) into the water in a direction.
	void quickHop(int x, int y, int button)
	{
		for (int mode = 0; mode < 3; mode++)
		{
			useMovement(mode);
			placeHero(x, y);
			checkPush(swimTo(button, true), PUSH_NONE);
			Hero->Action = LA_NONE;
		}
	}

	void run()
	{
		Test::Init();

		Game->FFRules[qr_NO_SOLID_SWIM] = false;
		Game->FFRules[qr_DROWN] = false;
		// playground.qst has this on, and it shortens the hop out.
		Game->FFRules[qr_NO_HOPPING] = false;
		Game->FFRules[qr_SLOW_SOLID_WATER_HOPS] = false;
		Hero->Item[I_FLIPPERS] = true;

		setupCombo(CMB_LAND, CT_NONE);
		setupWater(CMB_WATER, 1111b);
		setupWater(CMB_WALKABLE_WATER, 0);
		combodata wall = setupCombo(CMB_WALL, CT_NONE);
		wall->Walk = 1111b;
		setupCombo(CMB_SHALLOW, CT_SHALLOWWATER);

		// A pool, with a one-tile gap in a wall above it for leaving it off-center.
		mapdata scr = Game->LoadTempScreen(0);
		fillScreen(scr, CMB_LAND);
		fillRect(scr, CMB_WATER, 6, 3, 9, 7);
		scr->ComboD[pos(6, 2)] = CMB_WALL;

		Label("compat rule: solid water is a wall");
		useMovement(2);
		Game->FFRules[qr_BROKEN_NEWER_MOVEMENT_WATER_HOPS] = true;
		placeHero();
		Test::AssertEqual(holdUntil(CB_RIGHT, true, 60), -1, "the Hero can't get into the water");
		Test::AssertEqual(Hero->X, 80, "the Hero is still on land");
		Game->FFRules[qr_BROKEN_NEWER_MOVEMENT_WATER_HOPS] = false;

		Label("hop into solid water, and back out");
		hopInAndOut(80, 80, PUSH_FULL, PUSH_FULL);

		Label("a solid FFC blocks the hop in");
		// A solid FFC drawn as water: it counts as water, but it's still solid.
		ffc f = Screen->LoadFFC(1);
		f->Data = CMB_WATER;
		f->X = 96;
		f->Y = 80;
		f->Flags[FFCF_SOLID] = true;
		for (int mode = 0; mode < 3; mode++)
		{
			useMovement(mode);
			placeHero();
			Test::AssertEqual(holdUntil(CB_RIGHT, true, 60), -1, "the Hero can't hop into the FFC");
			Test::Assert(Hero->X <= 80 && onLand(), "the Hero is still on land");
		}
		f->Data = 0;
		f->Flags[FFCF_SOLID] = false;

		Label("hop out through an off-center gap");
		for (int mode = 0; mode < 3; mode++)
		{
			useMovement(mode);
			hopIn();
			// Swim to the top row of the pool, 4 pixels left of the gap above column 7. (Setting
			// Hero->X would stop the Hero swimming.)
			for (int i = 0; i < 60; i++)
				hold(CB_UP);
			while (Hero->X < 108)
				hold(CB_RIGHT);
			Test::Assert(swimming(), "the Hero is swimming at the top of the pool");
			holdUntil(CB_UP, false);
			Waitframes(20);
			printf("got out of the gap at x=%d y=%d\n", Hero->X, Hero->Y);
			Test::Assert(Hero->Y < 40 && onLand(), "the Hero gets out through the gap");
			Test::AssertEqual(Hero->X, 112, "the Hero lines up with the gap, instead of ending up in the wall");
		}

		Label("Disable LA_HOPPING: quick hops");
		Game->FFRules[qr_NO_HOPPING] = true;
		hopInAndOut(80, 80, PUSH_NONE, PUSH_NONE);

		Label("quick hops in each direction, lined up with the water or not");
		// The pool is from (96, 48) to (159, 127).
		for (int offset = 0; offset <= 8; offset += 4)
		{
			quickHop(80, 72 + offset, CB_RIGHT);
			quickHop(160, 72 + offset, CB_LEFT);
			quickHop(112 + offset, 128, CB_UP);
			quickHop(112 + offset, 32, CB_DOWN);
		}

		Label("quick hops: touching water, then turning into a wall");
		// A shore with a wall above it, and water to the left of both.
		fillScreen(scr, CMB_LAND);
		fillRect(scr, CMB_WALL, 5, 0, 9, 4);
		fillRect(scr, CMB_WATER, 4, 0, 4, 7);
		for (int mode = 0; mode < 3; mode++)
		{
			useMovement(mode);
			for (int frames = 8; frames <= 13; frames++)
			{
				placeHero(96, 72);
				holdFor(CB_LEFT, frames);
				holdFor(CB_UP, 60);
				if (!swimming())
					checkOnLand("up into the wall", 80, 72);
				Hero->Action = LA_NONE;
			}
		}

		Label("quick hops: touching water, then walking along the shore");
		fillScreen(scr, CMB_LAND);
		fillRect(scr, CMB_WATER, 0, 3, 7, 4);
		for (int mode = 0; mode < 3; mode++)
		{
			useMovement(mode);
			placeHero(80, 72);
			hold(CB_UP);
			holdFor(CB_RIGHT, 60);
			checkOnLand("right along the shore", 144, 72);
		}

		Label("quick hops: wading into a wall");
		// The left half of the combo is a wall, and the right half is walkable water.
		Game->FFRules[qr_DROWN] = true;
		combodata half = setupWater(CMB_HALF_WATER, 0011b);
		half->Effect = 1100b;
		fillScreen(scr, CMB_LAND);
		fillRect(scr, CMB_WALL, 0, 0, 4, 10);
		fillRect(scr, CMB_HALF_WATER, 5, 0, 5, 10);
		for (int mode = 0; mode < 3; mode++)
		{
			useMovement(mode);
			placeHero(112, 72);
			holdFor(CB_LEFT, 50);
			checkOnLand("left into the wall", 88, 72);
			Hero->Action = LA_NONE;
		}
		Game->FFRules[qr_DROWN] = false;
		fillScreen(scr, CMB_LAND);
		fillRect(scr, CMB_WATER, 6, 3, 9, 7);
		scr->ComboD[pos(6, 2)] = CMB_WALL;

		Label("quick hops follow the walking speed");
		int step = Hero->Step;
		Hero->Step = step * 2;
		for (int mode = 0; mode < 3; mode++)
		{
			useMovement(mode);
			Test::Assert(hopIn() < 9, "the Hero hops in at twice the speed");
			Test::Assert(getOut() < 9, "the Hero hops out at twice the speed");
		}
		Hero->Step = step;

		Label("compat rule: slow hops");
		Game->FFRules[qr_SLOW_SOLID_WATER_HOPS] = true;
		hopInAndOut(80, 80, PUSH_FULL, PUSH_SHORT);
		Game->FFRules[qr_SLOW_SOLID_WATER_HOPS] = false;
		Game->FFRules[qr_NO_HOPPING] = false;

		Label("drowning: hop out sooner");
		Game->FFRules[qr_DROWN] = true;
		hopInAndOut(80, 80, PUSH_FULL, PUSH_SHORT);

		Label("drowning: hop out of walkable water");
		fillRect(scr, CMB_WALKABLE_WATER, 6, 3, 9, 7);
		hopInAndOut(80, 80, PUSH_ANY, PUSH_SHORT);
		Game->FFRules[qr_DROWN] = false;

		Label("swim on into walkable water, hop out");
		fillRect(scr, CMB_WATER, 7, 3, 9, 7);
		hopInAndOut(80, 80, PUSH_FULL, PUSH_FULL);
		fillRect(scr, CMB_WATER, 6, 3, 6, 7);

		Label("shallow liquid next to solid water");
		fillRect(scr, CMB_SHALLOW, 4, 3, 5, 7);
		hopInAndOut(80, 80, PUSH_FULL, PUSH_FULL);
		Test::AssertEqual(Screen->ComboT[ComboAt(Hero->X + 8, Hero->Y + 8)], CT_SHALLOWWATER, "the Hero is in the shallow liquid");
		fillRect(scr, CMB_LAND, 4, 3, 5, 7);

		Label("4-way movement");
		Hero->Diagonal = false;
		hopInAndOut(80, 80, PUSH_ANY, PUSH_ANY);
		Game->FFRules[qr_NO_HOPPING] = true;
		hopInAndOut(80, 80, PUSH_NONE, PUSH_ANY);
		Game->FFRules[qr_NO_HOPPING] = false;
		Hero->Diagonal = true;

		Label("sideview, with sideview swimming");
		dmapdata dm = Game->LoadDMapData(Test::TestingDmap);
		dm->Sideview = true;
		Game->FFRules[qr_SIDESWIM] = true;
		// A floor, with the pool sunk into it.
		fillScreen(scr, CMB_LAND);
		fillRect(scr, CMB_WALL, 0, 8, 15, 8);
		fillRect(scr, CMB_WATER, 6, 4, 9, 7);
		hopInAndOut(80, 112, PUSH_FULL, PUSH_FULL);
		Test::AssertEqual(Hero->Y, 112, "the Hero is standing on the floor");

		Label("sideview: Down on top doesn't sink in");
		for (int mode = 0; mode < 3; mode++)
		{
			useMovement(mode);
			placeHero(112, 48);
			Test::AssertEqual(holdUntil(CB_DOWN, true, 60), -1, "the Hero doesn't get into the water");
			Test::Assert(Hero->Y <= 48 && onLand(), "the Hero is still on top of the water");
		}
		dm->Sideview = false;
		Game->FFRules[qr_SIDESWIM] = false;

		Test::End();
	}
}
