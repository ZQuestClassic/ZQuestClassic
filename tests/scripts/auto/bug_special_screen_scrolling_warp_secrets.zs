#include "std.zh"
#include "auto/test_runner.zs"

// A special screen (0x80 and up) that is warped to directly remembers its secrets. It didn't if the warp
// was a scrolling one, because it was mistaken for a cave.
generic script bug_special_screen_scrolling_warp_secrets
{
	const int CMB_DOOR = 3144;
	const int CMB_OPEN_DOOR = 3145;
	const int SCREEN = 0x81;
	const int DOOR_POS = 136;

	void setupScreen()
	{
		for (int cid = CMB_DOOR; cid <= CMB_OPEN_DOOR; cid++)
		{
			combodata cd = Game->LoadComboData(cid);
			cd->Type = CT_NONE;
			cd->Tile = Game->LoadComboData(12)->Tile;
			cd->Walk = 0;
		}
		Game->FFRules[qr_DUNGEON_DMAPS_PERM_SECRETS] = true;

		mapdata m = Game->LoadMapData(Game->LoadDMapData(Test::TestingDmap)->Map, SCREEN);
		m->Valid = 1;
		for (int i = 0; i < 176; i++)
		{
			m->ComboD[i] = 0;
			m->ComboF[i] = 0;
		}
		m->ComboD[DOOR_POS] = CMB_DOOR;
		m->ComboF[DOOR_POS] = CF_SECRETS01;
		m->SecretCombo[SECCMB_SECRET01] = CMB_OPEN_DOOR;
		// The player leaves the screen right away if they arrive at its edge.
		for (int i = 0; i < 4; i++)
		{
			m->WarpReturnX[i] = 120;
			m->WarpReturnY[i] = 80;
		}
	}

	void scrollToScreen()
	{
		int warp[] = {WT_SCROLLING, Test::TestingDmap, SCREEN, 120, 80, 0, 0, 0, DIR_LEFT};
		Player->WarpEx(warp);
		Waitframes(100);
	}

	void run()
	{
		// A scrolling warp starts the DMap script, and so this test, again. This counts the warps.
		int warps = Game->Counter[CR_SCRIPT1];
		Game->MCounter[CR_SCRIPT1] = 10;
		Game->Counter[CR_SCRIPT1] = warps + 1;

		if (warps == 0)
		{
			Test::Init();
			setupScreen();
			scrollToScreen();
		}
		else if (warps == 1)
		{
			Waitframes(5);
			Test::AssertEqual(Game->GetCurScreen(), SCREEN, "screen");
			Test::AssertEqual(Screen->ComboD[DOOR_POS], CMB_DOOR, "secrets are not triggered yet");
			Screen->TriggerSecrets();
			Screen->State[ST_SECRET] = true;
			Waitframes(3);
			Test::AssertEqual(Screen->ComboD[DOOR_POS], CMB_OPEN_DOOR, "secrets are triggered");

			Player->Warp(Test::TestingDmap, 0);
			Waitframes(60);
			scrollToScreen();
		}
		else
		{
			Waitframes(5);
			Test::AssertEqual(Game->GetCurScreen(), SCREEN, "screen on second visit");
			Test::AssertEqual(Screen->ComboD[DOOR_POS], CMB_OPEN_DOOR, "secrets are still triggered");
			Test::End();
		}
	}
}
