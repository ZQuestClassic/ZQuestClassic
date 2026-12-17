// Covers the light of sprites in a dark room, for each light shape and with several dither,
// transparency and wave settings. The Hero, an enemy and a weapon each emit a light, and are
// each drawn the usual way (through the shared sprite draw).
//
// What is drawn can't be read back by a script, so this is covered by the screen hashes that
// the replay records.

#include "std.zh"
#include "auto/test_runner.zs"

generic script sprite_light_settings
{
	void run()
	{
		Test::Init();

		// Something with detail to light up, so dithering shows.
		Test::setupCombo(100, CT_NONE)->Tile = 65;
		for (int i = 0; i < 176; i++)
		{
			Screen->ComboD[i] = 100;
			Screen->ComboC[i] = 8;
		}
		Game->FFRules[qr_NEW_DARKROOM] = true;
		Screen->Lit = false;

		Hero->X = 40;
		Hero->Y = 48;

		npc enemy = Screen->CreateNPC(NPC_ARMOS);
		enemy->X = 120;
		enemy->Y = 96;
		enemy->Step = 0;

		lweapon weapon = Screen->CreateLWeapon(LW_SCRIPT1);
		weapon->X = 192;
		weapon->Y = 48;
		weapon->Step = 0;

		Waitframes(30);

		for (int s = 0; s < 6; s++)
		{
			setSettings(s);
			for (int shape = LIGHT_CIRCLE; shape <= LIGHT_SQUARE; shape++)
			{
				for (int dir = DIR_UP; dir <= DIR_RIGHT; dir++)
				{
					// Only a cone points somewhere.
					if (shape != LIGHT_CONE && dir != DIR_UP)
						continue;

					light(Hero, shape, dir, 32);
					light(enemy, shape, dir, 24);
					light(weapon, shape, dir, 20);
					printf("[phase] settings %d, shape %d, dir %d\n", s, shape, dir);
					Waitframes(2);
				}
			}
		}

		setSettings(0);
		Test::End();
	}

	void light(sprite spr, int shape, int dir, int radius)
	{
		spr->Dir = dir;
		spr->LightShape = shape;
		spr->LightRadius = radius;
	}

	void setSettings(int s)
	{
		int type = DITH_CHECKER;
		int arg = 0;
		int dither = 0;
		int trans = 0;
		int wave_rate = 0;
		int wave_size = 0;
		switch (s)
		{
			case 1:
				type = DITH_STATIC;
				dither = 50;
				trans = 50;
				break;
			case 2:
				type = DITH_STATIC_INV;
				dither = 50;
				trans = 25;
				break;
			case 3:
				type = DITH_CHECKER;
				arg = 2;
				dither = 30;
				trans = 20;
				break;
			case 4:
				type = DITH_DOTS3_INV;
				arg = 3;
				dither = 60;
				break;
			case 5:
				type = DITH_STATIC2;
				dither = 40;
				trans = 40;
				wave_rate = 8;
				wave_size = 6;
				break;
		}
		Game->Generic[GEN_DITHER_TYPE] = type;
		Game->Generic[GEN_DITHER_ARG] = arg;
		Game->Generic[GEN_DITHER_PERCENT] = dither;
		Game->Generic[GEN_TRANS_PERCENT] = trans;
		Game->Generic[GEN_LIGHT_WAVE_RATE] = wave_rate;
		Game->Generic[GEN_LIGHT_WAVE_SIZE] = wave_size;
	}
}
