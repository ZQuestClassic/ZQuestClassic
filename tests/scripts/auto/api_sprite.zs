// Covers the variables of the sprite class on the types of sprite where they need special
// handling.
//
// What is drawn can't be read back by a script, so the drawing is covered by the screen hashes
// that the replay records. Each `phase` is held for a few frames. Phases given the same letter
// are meant to look identical, which was checked by comparing their hashes when this was recorded.

#include "std.zh"
#include "auto/test_runner.zs"

generic script api_sprite
{
	void run()
	{
		Test::Init();

		// Keep the Hero out of the way.
		Hero->X = 32;
		Hero->Y = 32;

		// One label for every case, so that phases of different cases can look identical.
		Test::Label("sprite variables");

		testFFC();
		testLightAndInvisibility();

		Test::End();
	}

	void setDark(bool dark)
	{
		Game->FFRules[qr_NEW_DARKROOM] = true;
		if (Screen->Lit == dark)
			Screen->Lit = !dark;
	}

	void phase(char32[] name)
	{
		printf("[phase] %s\n", name);
		Waitframes(3);
	}

	ffc makeFFC()
	{
		Test::setupCombo(100, CT_NONE);
		ffc f = Screen->LoadFFC(1);
		f->Data = 100;
		f->CSet = 2;
		f->X = 96;
		f->Y = 64;
		return f;
	}

	void testFFC()
	{
		phase("ffc: none (a)");

		ffc f = makeFFC();
		Test::AssertEqual(f->DrawXOffset, 0, "DrawXOffset default");
		Test::AssertEqual(f->DrawYOffset, 0, "DrawYOffset default");
		Test::AssertEqual(f->InvisibleTimer, 0, "InvisibleTimer default");
		Test::AssertEqual(f->DrawStyle, DS_NORMAL, "DrawStyle default");
		phase("ffc: plain (b)");

		// The draw offset moves where it is drawn, and nothing else.
		f->DrawXOffset = 16;
		f->DrawYOffset = -8;
		Test::AssertEqual(f->DrawXOffset, 16, "DrawXOffset");
		Test::AssertEqual(f->DrawYOffset, -8, "DrawYOffset");
		phase("ffc: draw offset (c)");
		Test::AssertEqual(f->X, 96, "X kept");
		Test::AssertEqual(f->Y, 64, "Y kept");
		f->DrawXOffset = 0;
		f->DrawYOffset = 0;
		f->X = 112;
		f->Y = 56;
		phase("ffc: moved instead (c)");
		f->X = 96;
		f->Y = 64;

		// Invisible for a number of frames.
		f->InvisibleTimer = 3;
		Waitframe();
		Test::AssertEqual(f->InvisibleTimer, 2, "InvisibleTimer counts down");
		Waitframes(2);
		Test::AssertEqual(f->InvisibleTimer, 0, "InvisibleTimer runs out");
		f->NoCollisionTimer = 2;
		Waitframes(2);
		Test::AssertEqual(f->NoCollisionTimer, 0, "NoCollisionTimer runs out");

		// Negative timers do not run out.
		f->InvisibleTimer = -2;
		phase("ffc: invisible (a)");
		Test::AssertEqual(f->InvisibleTimer, -2, "InvisibleTimer negative");
		f->InvisibleTimer = 0;

		// A stationary ffc still counts down.
		f->Flags[FFCF_STATIONARY] = true;
		f->InvisibleTimer = 2;
		Waitframes(2);
		Test::AssertEqual(f->InvisibleTimer, 0, "InvisibleTimer when stationary");
		f->Flags[FFCF_STATIONARY] = false;

		// Translucent by draw style is the same as by flag.
		f->DrawStyle = DS_PHANTOM;
		phase("ffc: draw style translucent (d)");
		f->DrawStyle = DS_NORMAL;
		f->Flags[FFCF_TRANS] = true;
		phase("ffc: flag translucent (d)");
		f->Flags[FFCF_TRANS] = false;

		// Light, which needs a dark room. The screen is empty, so the Hero is what the light shows.
		Hero->X = 120;
		Hero->Y = 64;
		setDark(true);
		phase("ffc: dark (e)");
		f->LightRadius = 40;
		f->LightShape = LIGHT_CIRCLE;
		Test::AssertEqual(f->LightRadius, 40, "LightRadius");
		phase("ffc: light (f)");
		// An invisible sprite still emits light.
		f->InvisibleTimer = -2;
		phase("ffc: light when invisible (g)");
		// A ffc on layer 7 is drawn after the darkness is, and still lights it, in either order of
		// drawing the layers.
		bool old_layer_order = Game->FFRules[qr_OLD_LAYER_DRAW_ORDER];
		f->Layer = 7;
		Game->FFRules[qr_OLD_LAYER_DRAW_ORDER] = false;
		phase("ffc: light on layer 7 (g)");
		Game->FFRules[qr_OLD_LAYER_DRAW_ORDER] = true;
		phase("ffc: light on layer 7, old layer order (g)");
		Game->FFRules[qr_OLD_LAYER_DRAW_ORDER] = old_layer_order;
		f->Layer = 1;
		f->InvisibleTimer = 0;
		f->LightRadius = 0;
		phase("ffc: light off (e)");
		setDark(false);

		Hero->X = 32;
		Hero->Y = 32;
		f->Data = 0;
	}

	// A sprite emits its light, and can be made invisible, however its type draws it. In the dark,
	// a ffc next to the sprite is what the light shows.
	void testLightAndInvisibility()
	{
		ffc lit = makeFFC();
		lit->X = 120;

		// The Hero is not drawn while invisible.
		Hero->X = 96;
		Hero->Y = 64;
		setDark(true);
		phase("hero: dark (e)");
		Hero->LightRadius = 40;
		phase("hero: light (h)");
		Hero->InvisibleTimer = -2;
		phase("hero: light when invisible (i)");
		Hero->InvisibleTimer = 0;
		Hero->LightRadius = 0;
		Hero->X = 32;
		Hero->Y = 32;
		setDark(false);
		phase("ffc alone (j)");

		// A bomb blast draws itself.
		lweapon blast = makeBlast();
		phase("blast: plain");
		blast->Remove();
		blast = makeBlast();
		blast->InvisibleTimer = -2;
		phase("blast: invisible (j)");
		blast->Remove();
		setDark(true);
		blast = makeBlast();
		blast->LightRadius = 40;
		phase("blast: light");
		blast->Remove();
		blast = makeBlast();
		blast->LightRadius = 40;
		blast->InvisibleTimer = -2;
		phase("blast: light when invisible (i)");
		blast->Remove();
		setDark(false);

		// So does a cloaked enemy. Cloaked is a distortion of what is under it, so it needs
		// something with detail there to show.
		Test::setupCombo(101, CT_NONE)->Tile = 65; // fire
		Screen->ComboD[Test::pos(6, 4)] = 101;
		Screen->ComboC[Test::pos(6, 4)] = 8;
		phase("combo under the enemy (k)");
		npc enemy = Screen->CreateNPC(NPC_ARMOS);
		enemy->X = 96;
		enemy->Y = 64;
		enemy->Step = 0;
		enemy->BFlags[15] = true; // drawn cloaked
		Waitframes(60);
		phase("npc: cloaked");
		enemy->InvisibleTimer = -2;
		phase("npc: cloaked and invisible (k)");
		setDark(true);
		enemy->LightRadius = 40;
		phase("npc: cloaked and invisible light (l)");
		enemy->InvisibleTimer = 0;
		phase("npc: cloaked light");
		enemy->Remove();
		enemy = Screen->CreateNPC(NPC_ARMOS);
		enemy->X = 96;
		enemy->Y = 64;
		enemy->Step = 0;
		enemy->LightRadius = 40;
		enemy->BFlags[0] = true; // never drawn
		Waitframes(60);
		phase("npc: never drawn light (l)");
		enemy->Remove();
		setDark(false);
		Screen->ComboD[Test::pos(6, 4)] = 0;

		lit->Data = 0;
	}

	lweapon makeBlast()
	{
		lweapon blast = Screen->CreateLWeapon(LW_BOMBBLAST);
		blast->X = 96;
		blast->Y = 64;
		return blast;
	}
}
