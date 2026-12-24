#include "std.zh"
#include "auto/test_runner.zs"

// A warp threw away every draw command queued that frame, including the ones that write to a
// bitmap. A screen with a timed warp of 1 frame warps on the first frame the player is there, so
// a script that drew to a bitmap once on that frame was left with a blank bitmap.
generic script bug_warp_clears_bitmap_draws
{
	// A bitmap per draw layer, and one each to blit through.
	bitmap layer0;
	bitmap layer0_tmp;
	bitmap under_hero;
	bitmap under_hero_tmp;
	bitmap hero_target;
	bitmap hero_target_tmp;
	// What BlitTo copies the screen into, and what a bitmap that is deleted on the warp frame is
	// blitted into.
	bitmap from_screen;
	bitmap from_deleted;
	// Drawn to, and blitted to the screen, more than once a frame.
	bitmap shared;
	int color;

	const int CAVE_COMBO = 1000;
	const int CAVE_X = 112;
	const int CAVE_Y = 80;

	// Queues a draw of 'color' to the top left pixel of 'bmp' on 'layer', then a pair of blits that
	// copy every pixel of 'bmp' one pixel further to the right, so each run of the pair shows.
	void queue_draws(bitmap bmp, bitmap tmp, int layer)
	{
		bmp->Rectangle(layer, 0, 0, 0, 0, color);
		bmp->Blit(layer, tmp, 0, 0, 16, 16, 1, 0, 16, 16);
		tmp->Blit(layer, bmp, 0, 0, 16, 16, 0, 0, 16, 16);
	}

	// The draws of queue_draws must have run, and only once.
	void check_draws(bitmap bmp, char32[] layer)
	{
		printf("  layer %s\n", layer);
		Test::AssertEqual(bmp->GetPixel(0, 0), color, "draw to a bitmap");
		Test::AssertEqual(bmp->GetPixel(1, 0), color, "blit to another bitmap");
		Test::AssertEqual(bmp->GetPixel(2, 0), 0, "draws must run once");
	}

	void clear_bitmaps()
	{
		layer0->Clear(0);
		under_hero->Clear(0);
		hero_target->Clear(0);
		from_screen->ClearToColor(0, 0xEE);
		from_deleted->Clear(0);
		Waitframe();
	}

	// Queues draws to bitmaps, which must each run exactly once even if a warp happens this frame.
	void queue_all_draws()
	{
		++color;
		queue_draws(layer0, layer0_tmp, 0);
		// These special layers run as the Hero is drawn, which a warp's black screen never does.
		queue_draws(under_hero, under_hero_tmp, SPLAYER_UNDER_PLAYER_DRAW);
		queue_draws(hero_target, hero_target_tmp, SPLAYER_SPRITE_TARGET_UNDER);
		// The deprecated render targets are offscreen bitmaps too.
		Screen->SetRenderTarget(RT_BITMAP0);
		Screen->Rectangle(0, 0, 0, 0, 0, color);
		Screen->SetRenderTarget(RT_SCREEN);
		// BlitTo writes to its own bitmap, and reads from the one it is given (here the screen).
		// Unmasked, so even a pixel of color 0 replaces the 0xEE.
		from_screen->BlitTo(0, RT_SCREEN, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0, false);
		// Its last reference goes away now, but it must last until its draws have run.
		bitmap deleted = new bitmap(16, 16);
		deleted->Rectangle(0, 0, 0, 0, 0, color);
		deleted->Blit(0, from_deleted, 0, 0, 1, 1, 0, 0, 1, 1);
		deleted = NULL;
	}

	void check_all_draws(char32[] name, int dest)
	{
		for (int i = 0; i < 300 && Game->CurScreen != dest; ++i)
			Waitframe();
		// A screen keeps the timed warp an earlier check gave it, which would warp away from it
		// again (and back, forever, once both screens have one).
		Screen->TimedWarpTimer = 0;
		Waitframe();

		printf("%s\n", name);
		Test::AssertEqual(Game->CurScreen, dest, "the warp");
		check_draws(layer0, "0");
		check_draws(under_hero, "SPLAYER_UNDER_PLAYER_DRAW");
		check_draws(hero_target, "SPLAYER_SPRITE_TARGET_UNDER");
		Test::AssertEqual(Game->LoadBitmapID(RT_BITMAP0)->GetPixel(0, 0), color, "draw to RT_BITMAP0");
		Test::Assert(from_screen->GetPixel(0, 0) != 0xEE, "BlitTo from the screen");
		Test::AssertEqual(from_deleted->GetPixel(0, 0), color, "blit from a deleted bitmap");
	}

	int other_screen()
	{
		return Game->CurScreen == 0 ? 1 : 0;
	}

	// Warps from a screen with a timed warp of 1 frame, drawing to bitmaps on the frame of the warp.
	void check(WarpType type, char32[] name, int dest = -1)
	{
		clear_bitmaps();
		if (dest == -1)
			dest = other_screen();
		Screen->SideWarpType[0] = type;
		Screen->SideWarpDMap[0] = Test::TestingDmap;
		Screen->SideWarpScreen[0] = dest;
		Screen->TimedWarpTimer = 1;
		queue_all_draws();
		check_all_draws(name, dest);
	}

	// Warps with Hero->WarpEx right after drawing to bitmaps.
	void check_script_warp(WarpEffect effect, char32[] name, bool draws_in_warps)
	{
		clear_bitmaps();
		int dest = other_screen();
		queue_all_draws();
		// Without WARP_FLAG_DONT_RESET_DM_SCRIPT, the test runner would start the test again.
		WarpBitflags flags = WARP_FLAG_DONT_RESET_DM_SCRIPT;
		if (draws_in_warps)
			flags |= WARP_FLAG_SCRIPTDRAW;
		Hero->WarpEx(WT_IWARP, Test::TestingDmap, dest, 120, 80, effect, 0, flags);
		check_all_draws(name, dest);
	}

	// Queues two blits of 'shared' to the screen, drawing to it again between them. If these run on
	// more than one frame, the draws to 'shared' must too, or both blits show the second color.
	void queue_reused_bitmap()
	{
		shared->ClearToColor(7, WarpDraws::LEFT_COLOR);
		shared->Blit(7, RT_SCREEN, 0, 0, 16, 16, WarpDraws::LEFT_X, 80, 16, 16);
		shared->ClearToColor(7, WarpDraws::RIGHT_COLOR);
		shared->Blit(7, RT_SCREEN, 0, 0, 16, 16, WarpDraws::RIGHT_X, 80, 16, 16);
	}

	// Call this before anything else is drawn, so that the last frame is the last one of the effect.
	void check_reused_bitmap(char32[] name)
	{
		WarpDraws::capture = true;
		// The script doesn't run on the frame of the warp.
		for (int i = 0; i < 5 && WarpDraws::capture; ++i)
			Waitframe();
		printf("%s\n", name);
		Test::Assert(!WarpDraws::capture, "the passive subscreen script must run");
		Test::AssertEqual(WarpDraws::left, WarpDraws::LEFT_COLOR, "first blit");
		Test::AssertEqual(WarpDraws::right, WarpDraws::RIGHT_COLOR, "second blit");
		Test::AssertEqual(WarpDraws::hud, WarpDraws::HUD_COLOR, "draw of the passive subscreen script");
	}

	// Draws to the screen must look the same on every frame of a warp effect that draws the queue
	// more than once.
	void check_reused_bitmaps()
	{
		// Fade to black only changes the palette, so the last frame can still be read.
		queue_reused_bitmap();
		Screen->ClosingWipe(4);
		check_reused_bitmap("closing wipe, reused bitmap");
		Waitframe();

		queue_reused_bitmap();
		Hero->WarpEx(WT_IWARP, Test::TestingDmap, other_screen(), 120, 80, WARPEFFECT_OPENWIPE, 0,
			WARP_FLAG_DONT_RESET_DM_SCRIPT | WARP_FLAG_SCRIPTDRAW);
		Waitframe();
		check_reused_bitmap("script warp, open wipe, reused bitmap");

		Game->FFRules[qr_SCRIPTDRAWSINWARPS] = true;
		int dest = other_screen();
		Screen->SideWarpType[0] = WT_IWARPWAVE;
		Screen->SideWarpDMap[0] = Test::TestingDmap;
		Screen->SideWarpScreen[0] = dest;
		Screen->TimedWarpTimer = 1;
		queue_reused_bitmap();
		Waitframe();
		Test::AssertEqual(Game->CurScreen, dest, "the warp");
		Screen->TimedWarpTimer = 0;
		check_reused_bitmap("insta-warp, wave, reused bitmap");
		Waitframe();
		Game->FFRules[qr_SCRIPTDRAWSINWARPS] = false;
	}

	// The draws kept by a warp must run once even if the effect draws the queue many times, and
	// scripts that run during the warp have queued draws to the screen.
	void check_kept_draws_run_once()
	{
		check_script_warp(WARPEFFECT_OPENWIPE, "script warp, open wipe, draws to the screen", false);
		check_script_warp(WARPEFFECT_WAVE, "script warp, wave, draws to the screen", false);

		// Arriving at a cave entrance walks out of it, over many frames.
		int dest = other_screen();
		combodata cave = Game->LoadComboData(CAVE_COMBO);
		int old_type = cave->Type;
		cave->Type = CT_CAVE;
		mapdata m = Game->LoadMapData(Game->LoadDMapData(Test::TestingDmap)->Map, dest);
		int pos = ComboAt(CAVE_X, CAVE_Y);
		int old_combo = m->ComboD[pos];
		m->ComboD[pos] = CAVE_COMBO;
		m->WarpReturnX[0] = CAVE_X;
		m->WarpReturnY[0] = CAVE_Y;
		check(WT_IWARP, "insta-warp to a cave entrance");
		m->ComboD[pos] = old_combo;
		cave->Type = old_type;
	}

	void run()
	{
		Test::Init();

		layer0 = new bitmap(16, 16);
		layer0_tmp = new bitmap(16, 16);
		under_hero = new bitmap(16, 16);
		under_hero_tmp = new bitmap(16, 16);
		hero_target = new bitmap(16, 16);
		hero_target_tmp = new bitmap(16, 16);
		from_screen = new bitmap(16, 16);
		from_deleted = new bitmap(16, 16);
		Graphics->SpriteLayerTarget = Hero;
		shared = new bitmap(16, 16);
		color = 0x20;

		for (int draws_in_warps = 0; draws_in_warps < 2; ++draws_in_warps)
		{
			Game->FFRules[qr_SCRIPTDRAWSINWARPS] = draws_in_warps;
			check(WT_IWARP, "insta-warp");
			check(WT_IWARPBLACKOUT, "insta-warp, blackout");
			check(WT_IWARPOPENWIPE, "insta-warp, open wipe");
			check(WT_IWARPZAP, "insta-warp, zap");
			check(WT_IWARPWAVE, "insta-warp, wave");
			check(WT_SCROLLING, "scrolling warp");
			check_script_warp(WARPEFFECT_NONE, "script warp", draws_in_warps);
			check_script_warp(WARPEFFECT_INSTANT, "script warp, blackout", draws_in_warps);
			check_script_warp(WARPEFFECT_OPENWIPE, "script warp, open wipe", draws_in_warps);
			check_script_warp(WARPEFFECT_ZAP, "script warp, zap", draws_in_warps);
			check_script_warp(WARPEFFECT_WAVE, "script warp, wave", draws_in_warps);
		}

		Game->FFRules[qr_SCRIPTDRAWSINWARPS] = false;
		dmapdata dmap = Game->LoadDMapData(Test::TestingDmap);
		int old_script = dmap->PSubScript;
		dmap->PSubScript = Game->GetDMapScript("bug_warp_clears_bitmap_draws_hud");
		Waitframe();
		check_reused_bitmaps();
		check_kept_draws_run_once();
		dmap->PSubScript = old_script;

		// This leaves the player in a cave screen, so it goes last. The frame of the timed warp is
		// drawn before this warp starts, so this checks that the warp does not run the draws again.
		check(WT_PASSAGE, "passageway", 0x81);

		Test::End();
	}
}

// Shared by the test and its passive subscreen script.
namespace WarpDraws
{
	const int LEFT_X = 80;
	const int RIGHT_X = 144;
	const int LEFT_COLOR = 0x21;
	const int RIGHT_COLOR = 0x57;
	const int HUD_X = 200;
	const int HUD_Y = 8;
	const int HUD_COLOR = 0x0F;

	// Set to have the passive subscreen script read the colors of the last frame that was drawn.
	bool capture;
	int left;
	int right;
	int hud;
}

// Draws to the screen every frame, also during warps.
dmapdata script bug_warp_clears_bitmap_draws_hud
{
	using namespace WarpDraws;

	void run()
	{
		bitmap screen = Game->LoadBitmapID(RT_SCREEN);
		bitmap last_frame = new bitmap(256, 176);
		while (true)
		{
			if (capture)
			{
				// ZapOut runs the queued draws to bitmaps before it draws anything, so this copies the
				// last frame. A generic script can't use ZapOut, as that runs generic scripts.
				screen->Blit(7, last_frame, 0, 0, 256, 176, 0, 0, 256, 176);
				Screen->ZapOut();
				left = last_frame->GetPixel(LEFT_X + 8, 88);
				right = last_frame->GetPixel(RIGHT_X + 8, 88);
				hud = last_frame->GetPixel(HUD_X, HUD_Y);
				capture = false;
			}
			Screen->PutPixel(7, HUD_X, HUD_Y, HUD_COLOR, 0, 0, 0, OP_OPAQUE);
			Waitframe();
		}
	}
}
