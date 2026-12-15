// Reads and writes script data arrays and functions that only uploaded
// replays used to reach: paldata colors, Game's bottle, dmap and screen flag
// accessors, the save name, mapdata side warps and layer opacity, the script
// InitD arrays of items, dmaps and screens, dmap disabled items, shop data,
// generic script exit states, Input->ReadKey[] and Audio's settings.

#include "std.zh"
#include "auto/test_runner.zs"

generic script api_data_arrays
{
	void run()
	{
		Test::Init();

		testPaldata();
		testGame();
		testMapdata();
		testInitD();
		testShopdata();
		testMisc();

		Test::End();
	}

	void testPaldata()
	{
		Test::Label("paldata");
		paldata pd = new paldata();
		// A color that was never set is invalid.
		Test::AssertEqual(pd->Color[1], INVALID_COLOR);

		pd->Color[1] = Graphics->CreateRGB(10, 20, 30);
		Test::AssertEqual(pd->Color[1], Graphics->CreateRGB(10, 20, 30));
		Test::AssertEqual(pd->R[1], 10);
		Test::AssertEqual(pd->G[1], 20);
		Test::AssertEqual(pd->B[1], 30);

		pd->R[1] = 40;
		pd->G[1] = 50;
		pd->B[1] = 60;
		Test::AssertEqual(pd->Color[1], Graphics->CreateRGB(40, 50, 60));

		// Out of range values are clamped (and log an error).
		pd->R[1] = 300;
		Test::AssertEqual(pd->R[1], 255);
		pd->G[1] = -5;
		Test::AssertEqual(pd->G[1], 0);

		delete pd;
	}

	void testGame()
	{
		Test::Label("game");
		Game->BottleState[1] = 3;
		Test::AssertEqual(Game->BottleState[1], 3);
		Game->BottleState[1] = 0;
		Test::AssertEqual(Game->BottleState[1], 0);

		dmapdata dm = Game->LoadDMapData(1);
		Game->DMapCompass[1] = 0x45;
		Test::AssertEqual(Game->DMapCompass[1], 0x45);
		Test::AssertEqual(dm->Compass, 0x45);
		Game->DMapContinue[1] = 0x23;
		Test::AssertEqual(Game->DMapContinue[1], 0x23);
		Test::AssertEqual(dm->Continue, 0x23);

		char32 name[16];
		Game->SetSaveName("Tester");
		Game->GetSaveName(name);
		Test::Assert(!strcmp(name, "Tester"), "save name");

		// Game->GetScreenFlags counts maps from 1, and returns the flags as
		// raw bits (like a long), where mapdata->SFlags[] multiplies them by
		// 10000.
		mapdata md = Game->LoadMapData(1, 0x10);
		md->Flag[SFL_INVISIBLE_HERO] = true;
		Test::Assert(Game->GetScreenFlags(1, 0x10, SF_VIEW), "view flag set");
		md->Flag[SFL_INVISIBLE_HERO] = false;
		Test::Assert(!Game->GetScreenFlags(1, 0x10, SF_VIEW), "view flag cleared");

		// mapdata->Flags[] is the raw flag bytes: bit b of Flags[i] is
		// Flag[i * 8 + b].
		Test::AssertEqual(SizeOfArray(md->Flags), 11);
		md->Flags[SFL_INVISIBLE_HERO >> 3] = 1 << (SFL_INVISIBLE_HERO & 7);
		Test::Assert(md->Flag[SFL_INVISIBLE_HERO], "raw byte sets Flag[]");

		// With every flag set, every group has some.
		int saved[11];
		for (int i = 0; i < 11; ++i)
		{
			saved[i] = md->Flags[i];
			md->Flags[i] = 0xFF;
		}
		for (int i = 0; i < SF_LAST; ++i)
		{
			Test::Assert(md->SFlags[i], "group has flags");
			Test::AssertEqual(Game->GetScreenFlags(1, 0x10, i), md->SFlags[i] / 10000);
		}
		for (int i = 0; i < 11; ++i)
			md->Flags[i] = saved[i];
	}

	void testMapdata()
	{
		Test::Label("mapdata");
		mapdata md = Game->LoadMapData(1, 0x11);

		// -1 is no side warp for that direction; 0-3 are side warps A-D.
		for (int i = 0; i < 4; ++i)
			md->SideWarpID[i] = -1;
		md->SideWarpID[DIR_LEFT] = 2;
		Test::AssertEqual(md->SideWarpID[DIR_LEFT], 2);
		Test::AssertEqual(md->SideWarpID[DIR_UP], -1);
		md->SideWarpID[DIR_DOWN] = 3;
		Test::AssertEqual(md->SideWarpID[DIR_DOWN], 3);
		Test::AssertEqual(md->SideWarpID[DIR_LEFT], 2);
		md->SideWarpID[DIR_LEFT] = -1;
		Test::AssertEqual(md->SideWarpID[DIR_LEFT], -1);
		// Clamped to -1 to 3.
		md->SideWarpID[DIR_RIGHT] = 7;
		Test::AssertEqual(md->SideWarpID[DIR_RIGHT], 3);

		// Layers count from 1.
		md->LayerOpacity[1] = 128;
		Test::AssertEqual(md->LayerOpacity[1], 128);
		md->LayerOpacity[6] = 64;
		Test::AssertEqual(md->LayerOpacity[6], 64);
		md->LayerOpacity[1] = 255;
		md->LayerOpacity[6] = 255;
	}

	void testInitD()
	{
		Test::Label("InitD");
		// InitD values are not multiplied by 10000, so fractions survive.
		itemdata id = Game->LoadItemData(1);
		id->InitD[0] = 1.5;
		id->InitD[7] = -3;
		Test::AssertEqual(id->InitD[0], 1.5);
		Test::AssertEqual(id->InitD[7], -3);
		// The quest has qr_SCRIPTS_SHARE_INITD on, so the pickup script's
		// InitD follows.
		Test::AssertEqual(id->PickupInitD[0], 1.5);
		Test::AssertEqual(id->PickupInitD[7], -3);

		dmapdata dm = Game->LoadDMapData(1);
		dm->MapInitD[2] = 4.25;
		Test::AssertEqual(dm->MapInitD[2], 4.25);

		mapdata md = Game->LoadMapData(1, 0x12);
		md->InitD[3] = 9.5;
		Test::AssertEqual(md->InitD[3], 9.5);

		dm->DisabledItems[5] = true;
		Test::Assert(dm->DisabledItems[5], "disabled item set");
		Test::Assert(!dm->DisabledItems[6], "neighbor not disabled");
		dm->DisabledItems[5] = false;
		Test::Assert(!dm->DisabledItems[5], "disabled item cleared");
	}

	void testShopdata()
	{
		Test::Label("shopdata");
		shopdata shop = Game->LoadShopData(0);
		Test::AssertEqual(shop->Type, 1);
		shopdata info = Game->LoadInfoShopData(0);
		Test::AssertEqual(info->Type, 2);

		shop->HasItem[1] = true;
		Test::Assert(shop->HasItem[1], "has item set");
		shop->HasItem[1] = false;
		Test::Assert(!shop->HasItem[1], "has item cleared");
	}

	void testMisc()
	{
		Test::Label("misc");
		genericdata gd = Game->LoadGenericData(1);
		gd->ExitState[GENSCR_ST_CHANGE_DMAP] = true;
		Test::Assert(gd->ExitState[GENSCR_ST_CHANGE_DMAP], "exit state set");
		Test::Assert(!gd->ExitState[GENSCR_ST_CHANGE_SCREEN], "other exit state");
		gd->ExitState[GENSCR_ST_CHANGE_DMAP] = false;
		Test::Assert(!gd->ExitState[GENSCR_ST_CHANGE_DMAP], "exit state cleared");

		// Nothing is pressed during the test.
		Test::Assert(!Input->ReadKey[KEY_A], "ReadKey A");
		Test::Assert(!Input->ReadKey[KEY_ENTER], "ReadKey Enter");

		int oldRefresh = Audio->MusicRefresh;
		Audio->MusicRefresh = MR_NEVER;
		Test::AssertEqual(Audio->MusicRefresh, MR_NEVER);
		Audio->MusicRefresh = oldRefresh;

		int oldPan = Audio->PanStyle;
		Audio->PanStyle = 2;
		Test::AssertEqual(Audio->PanStyle, 2);
		Audio->PanStyle = oldPan;
	}
}
