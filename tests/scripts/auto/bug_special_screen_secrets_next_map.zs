#include "std.zh"
#include "auto/test_runner.zs"

// Special screens (0x80 and up) entered as a cave showed their secrets if a normal screen on the next
// map had its secrets triggered: screen 0x81 looked at the state of screen 0x01.
generic script bug_special_screen_secrets_next_map
{
	const int CMB_DOOR = 3140;
	const int CMB_OPEN_DOOR = 3141;
	const int SCREEN = 0x81;
	const int CMB_CHEST = 3142;
	const int CMB_WARP = 3143;

	combodata setupCombo(int cid, int type)
	{
		combodata cd = Game->LoadComboData(cid);
		cd->Type = type;
		cd->Tile = Game->LoadComboData(12)->Tile;
		cd->Walk = 0;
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

	void run()
	{
		Test::Init();

		int map = Game->LoadDMapData(Test::TestingDmap)->Map;
		int door = pos(8, 8);
		int chest = pos(8, 2);
		setupCombo(CMB_DOOR, CT_NONE);
		setupCombo(CMB_OPEN_DOOR, CT_NONE);
		setupCombo(CMB_CHEST, CT_CHEST);
		setupCombo(CMB_WARP, CT_AWARPA);
		Game->FFRules[qr_DUNGEON_DMAPS_PERM_SECRETS] = true;

		mapdata m = Game->LoadMapData(map, SCREEN);
		m->Valid = 1;
		for (int i = 0; i < 176; i++)
		{
			m->ComboD[i] = 0;
			m->ComboF[i] = 0;
		}
		m->ComboD[door] = CMB_DOOR;
		m->ComboD[chest] = CMB_CHEST;
		m->ComboF[door] = CF_SECRETS01;
		m->SecretCombo[SECCMB_SECRET01] = CMB_OPEN_DOOR;
		// The player leaves the screen right away if they arrive at its edge.
		for (int i = 0; i < 4; i++)
		{
			m->WarpReturnX[i] = 120;
			m->WarpReturnY[i] = 80;
		}

		mapdata next_map = Game->LoadMapData(map + 1, SCREEN - 0x80);
		next_map->State[ST_SECRET] = true;
		next_map->State[ST_CHEST] = true;

		// A passageway always leads to screen 0x81.
		Screen->SetSideWarp(0, 0, Test::TestingDmap, WT_PASSAGE);
		Screen->ComboD[0] = CMB_WARP;
		for (int i = 0; i < 600 && Game->GetCurScreen() != SCREEN; i++)
			Waitframe();
		Waitframes(3);
		Test::AssertEqual(Game->GetCurScreen(), SCREEN, "screen");
		Test::AssertEqual(Screen->ComboD[door], CMB_DOOR, "secrets are not triggered");
		Test::AssertEqual(Screen->ComboD[chest], CMB_CHEST, "chest is not opened");

		// Secrets still work during the visit.
		Screen->TriggerSecrets();
		Waitframes(3);
		Test::AssertEqual(Screen->ComboD[door], CMB_OPEN_DOOR, "secrets are triggered");

		Test::End();
	}
}
