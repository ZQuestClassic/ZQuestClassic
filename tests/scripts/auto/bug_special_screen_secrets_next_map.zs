#include "std.zh"
#include "auto/test_runner.zs"

// Special screens (0x80 and up) showed their secrets if a normal screen on the next map had its
// secrets triggered: screen 0x81 looked at the state of screen 0x01.
generic script bug_special_screen_secrets_next_map
{
	const int CMB_DOOR = 3140;
	const int CMB_OPEN_DOOR = 3141;
	const int SCREEN = 0x81;

	void run()
	{
		Test::Init();

		int map = Game->LoadDMapData(Test::TestingDmap)->Map;
		int door = Test::pos(8, 8);
		Test::setupCombo(CMB_DOOR, CT_NONE);
		Test::setupCombo(CMB_OPEN_DOOR, CT_NONE);
		Game->FFRules[qr_DUNGEON_DMAPS_PERM_SECRETS] = true;

		mapdata m = Game->LoadMapData(map, SCREEN);
		m->Valid = 1;
		for (int i = 0; i < 176; i++)
		{
			m->ComboD[i] = 0;
			m->ComboF[i] = 0;
		}
		m->ComboD[door] = CMB_DOOR;
		m->ComboF[door] = CF_SECRETS01;
		m->SecretCombo[SECCMB_SECRET01] = CMB_OPEN_DOOR;
		// The player leaves the screen right away if they arrive at its edge.
		for (int i = 0; i < 4; i++)
		{
			m->WarpReturnX[i] = 120;
			m->WarpReturnY[i] = 80;
		}

		Game->LoadMapData(map + 1, SCREEN - 0x80)->State[ST_SECRET] = true;

		Player->Warp(Test::TestingDmap, SCREEN);
		Waitframes(3);
		Test::AssertEqual(Game->CurScreen, SCREEN, "screen");
		Test::AssertEqual(Screen->ComboD[door], CMB_DOOR, "secrets are not triggered");

		// Secrets still work during the visit.
		Screen->TriggerSecrets();
		Waitframes(3);
		Test::AssertEqual(Screen->ComboD[door], CMB_OPEN_DOOR, "secrets are triggered");

		Test::End();
	}
}
