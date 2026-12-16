// Covers the portal script API: its own variables, what it has from being a
// sprite, the portal lists on Screen, the Magic Mirror's portal, the link to a
// savedportal, and warping the Hero.

#include "std.zh"
#include "auto/test_runner.zs"

int api_portal_trackers_destroyed = 0;

class ApiPortalTracker
{
	ApiPortalTracker() {}

	~ApiPortalTracker()
	{
		api_portal_trackers_destroyed++;
	}
}

generic script api_portal
{
	void run()
	{
		Test::Init();

		// Keep the Hero away from the portals until the warp test.
		Hero->X = 32;
		Hero->Y = 32;

		testDefaults();
		testVariables();
		testPosition();
		testUseSprite();
		testAnimation();
		testSprite();
		testSpriteDrawing();
		testOwnedObjects();
		testLists();
		testMirrorPortal();
		testSavedPortal();
		testRemoved();
		testWarp();

		Test::End();
	}

	void testDefaults()
	{
		Test::Label("Defaults");
		portal p = Screen->CreatePortal();
		Test::Assert(p, "created");
		Test::AssertEqual(p->X, 0, "X");
		Test::AssertEqual(p->Y, 0, "Y");
		Test::AssertEqual(p->DMap, -1, "DMap");
		Test::AssertEqual(p->Screen, 0, "Screen");
		Test::AssertEqual(p->AClk, 0, "AClk");
		Test::AssertEqual(p->AFrame, 0, "AFrame");
		Test::AssertEqual(p->OriginalTile, 0, "OriginalTile");
		Test::AssertEqual(p->ASpeed, 0, "ASpeed");
		Test::AssertEqual(p->Frames, 0, "Frames");
		Test::Assert(!p->SavedPortal, "SavedPortal");
		Test::AssertEqual(p->CloseDisabled, true, "CloseDisabled");
		Test::AssertEqual(p->WarpSFX, 0, "WarpSFX");
		Test::AssertEqual(p->WarpEffect, 0, "WarpEffect");
		p->Remove();
	}

	void testVariables()
	{
		Test::Label("Variables");
		portal p = Screen->CreatePortal();

		p->DMap = 3;
		Test::AssertEqual(p->DMap, 3, "DMap");
		p->DMap = -5;
		Test::AssertEqual(p->DMap, -1, "DMap low bound");
		p->DMap = 100000;
		Test::AssertEqual(p->DMap, MAX_DMAPS - 1, "DMap high bound");

		p->Screen = 0x45;
		Test::AssertEqual(p->Screen, 0x45, "Screen");
		p->Screen = -1;
		Test::AssertEqual(p->Screen, 0, "Screen low bound");
		p->Screen = 300;
		Test::AssertEqual(p->Screen, 255, "Screen high bound");

		p->OriginalTile = 1234;
		Test::AssertEqual(p->OriginalTile, 1234, "OriginalTile");
		p->OriginalTile = -1;
		Test::AssertEqual(p->OriginalTile, 0, "OriginalTile low bound");

		p->ASpeed = 7;
		Test::AssertEqual(p->ASpeed, 7, "ASpeed");
		p->ASpeed = 10000;
		Test::AssertEqual(p->ASpeed, 9999, "ASpeed high bound");
		p->ASpeed = -1;
		Test::AssertEqual(p->ASpeed, 0, "ASpeed low bound");

		p->Frames = 4;
		Test::AssertEqual(p->Frames, 4, "Frames");
		p->Frames = 10000;
		Test::AssertEqual(p->Frames, 9999, "Frames high bound");

		p->AClk = 3;
		Test::AssertEqual(p->AClk, 3, "AClk");
		p->AClk = 10000;
		Test::AssertEqual(p->AClk, 9999, "AClk high bound");

		p->AFrame = 2;
		Test::AssertEqual(p->AFrame, 2, "AFrame");
		p->AFrame = 10000;
		Test::AssertEqual(p->AFrame, 9999, "AFrame high bound");

		p->CloseDisabled = false;
		Test::AssertEqual(p->CloseDisabled, false, "CloseDisabled false");
		p->CloseDisabled = true;
		Test::AssertEqual(p->CloseDisabled, true, "CloseDisabled true");

		p->WarpSFX = 5;
		Test::AssertEqual(p->WarpSFX, 5, "WarpSFX");
		p->WarpSFX = 300;
		Test::AssertEqual(p->WarpSFX, 255, "WarpSFX high bound");
		p->WarpEffect = 2;
		Test::AssertEqual(p->WarpEffect, 2, "WarpEffect");
		p->WarpEffect = -1;
		Test::AssertEqual(p->WarpEffect, 0, "WarpEffect low bound");

		p->Remove();
	}

	void testPosition()
	{
		Test::Label("Position");
		portal p = Screen->CreatePortal();

		p->X = 120;
		p->Y = 88;
		Test::AssertEqual(p->X, 120, "X");
		Test::AssertEqual(p->Y, 88, "Y");

		// A portal keeps the fraction of its position, whatever the quest rules say.
		p->X = 40.5;
		p->Y = 60.25;
		Test::AssertEqual(p->X, 40.5, "X fraction");
		Test::AssertEqual(p->Y, 60.25, "Y fraction");

		p->X = -16.5;
		p->Y = -8;
		Test::AssertEqual(p->X, -16.5, "X negative");
		Test::AssertEqual(p->Y, -8, "Y negative");

		p->X += 1.5;
		Test::AssertEqual(p->X, -15, "X compound");

		p->Remove();
	}

	void testUseSprite()
	{
		Test::Label("UseSprite");
		portal p = Screen->CreatePortal();
		for (int id = 0; id < 40; ++id)
		{
			spritedata sd = Game->LoadSpriteData(id);
			p->AClk = 1;
			p->AFrame = 1;
			p->UseSprite(id);
			Test::AssertEqual(p->OriginalTile, sd->Tile, "OriginalTile");
			Test::AssertEqual(p->Tile, sd->Tile, "Tile");
			Test::AssertEqual(p->CSet, sd->CSet & 0xF, "CSet");
			Test::AssertEqual(p->ASpeed, sd->Speed ? sd->Speed : 1, "ASpeed");
			Test::AssertEqual(p->Frames, sd->Frames ? sd->Frames : 1, "Frames");
			Test::AssertEqual(p->AClk, 0, "AClk");
			Test::AssertEqual(p->AFrame, 0, "AFrame");
		}
		p->Remove();
	}

	void testAnimation()
	{
		Test::Label("Animation");
		portal p = Screen->CreatePortal();
		p->X = 128;
		p->Y = 80;
		p->OriginalTile = 100;
		p->ASpeed = 3;
		p->Frames = 2;
		p->AClk = 0;
		p->AFrame = 0;

		// The clock counts up to the speed, then moves on to the next frame,
		// wrapping at the frame count.
		int clk = 0;
		int frame = 0;
		for (int i = 0; i < 14; ++i)
		{
			Waitframe();
			if (++clk >= 3)
			{
				clk = 0;
				if (++frame >= 2)
					frame = 0;
			}
			Test::AssertEqual(p->AClk, clk, "AClk");
			Test::AssertEqual(p->AFrame, frame, "AFrame");
			Test::AssertEqual(p->Tile, 100 + frame, "Tile");
		}
		p->Remove();
	}

	void testSprite()
	{
		Test::Label("Sprite");
		portal p = Screen->CreatePortal();

		// A portal can be used wherever a sprite can.
		sprite s = p;
		Test::Assert(s == p, "same pointer");
		s->X = 41.75;
		Test::AssertEqual(p->X, 41.75, "X written as a sprite");
		p->Y = 60.25;
		Test::AssertEqual(spriteY(p), 60.25, "Y read as a sprite");

		Test::AssertEqual(p->SpawnScreen, Game->CurScreen, "SpawnScreen");
		Waitframe();
		Test::AssertEqual(p->CurrentScreen, Game->CurScreen, "CurrentScreen");

		for (int i = 0; i < 32; ++i)
			Test::AssertEqual(p->Misc[i], 0, "Misc default");
		for (int i = 0; i < 32; ++i)
			p->Misc[i] = i + 0.5;
		for (int i = 0; i < 32; ++i)
			Test::AssertEqual(s->Misc[i], i + 0.5, "Misc");

		// Another portal has its own.
		portal q = Screen->CreatePortal();
		Test::AssertEqual(q->Misc[5], 0, "Misc of another portal");
		Test::AssertEqual(q->X, 0, "X of another portal");
		q->Remove();

		p->Remove();
	}

	int spriteY(sprite s)
	{
		return s->Y;
	}

	void testSpriteDrawing()
	{
		Test::Label("Sprite drawing");
		portal p = Screen->CreatePortal();
		p->X = 128;
		p->Y = 80;

		p->OriginalTile = 100;
		p->ASpeed = 1;
		p->Frames = 4;
		p->AClk = 0;
		p->AFrame = 0;
		Test::AssertEqual(p->Animation, true, "Animation default");
		Waitframe();

		// Without the engine animation, the tile is the script's to set.
		p->Animation = false;
		p->Tile = 200;
		int frame = p->AFrame;
		Waitframes(3);
		Test::AssertEqual(p->Tile, 200, "Tile kept");
		Test::AssertEqual(p->AFrame, frame, "AFrame kept");
		p->Animation = true;
		Waitframe();
		Test::AssertEqual(p->Tile, 100 + (frame + 1) % 4, "Tile animates again");

		Test::AssertEqual(p->ScriptTile, -1, "ScriptTile default");
		p->ScriptTile = 300;
		Test::AssertEqual(p->ScriptTile, 300, "ScriptTile");
		p->CSet = 7;
		Test::AssertEqual(p->CSet, 7, "CSet");
		p->Extend = EXT_NORMAL;
		p->TileWidth = 2;
		p->TileHeight = 3;
		Test::AssertEqual(p->Extend, EXT_NORMAL, "Extend");
		Test::AssertEqual(p->TileWidth, 2, "TileWidth");
		Test::AssertEqual(p->TileHeight, 3, "TileHeight");
		p->Scale = 1.5;
		Test::AssertEqual(p->Scale, 1.5, "Scale");
		p->Rotation = 45;
		Test::AssertEqual(p->Rotation, 45, "Rotation");
		p->Flip = FLIP_HORIZONTAL;
		Test::AssertEqual(p->Flip, FLIP_HORIZONTAL, "Flip");
		p->DrawStyle = DS_PHANTOM;
		Test::AssertEqual(p->DrawStyle, DS_PHANTOM, "DrawStyle");
		p->DrawXOffset = 4;
		p->DrawYOffset = -6;
		Test::AssertEqual(p->DrawXOffset, 4, "DrawXOffset");
		Test::AssertEqual(p->DrawYOffset, -6, "DrawYOffset");
		p->LightRadius = 40;
		Test::AssertEqual(p->LightRadius, 40, "LightRadius");
		// Draw a few frames like this.
		Waitframes(3);

		// The portal's own variables are untouched by all that.
		Test::AssertEqual(p->OriginalTile, 100, "OriginalTile");
		Test::AssertEqual(p->Frames, 4, "Frames");

		// Invisibility runs out.
		p->InvisibleTimer = 3;
		Test::AssertEqual(p->InvisibleTimer, 3, "InvisibleTimer");
		Waitframe();
		Test::AssertEqual(p->InvisibleTimer, 2, "InvisibleTimer counts down");
		Waitframes(3);
		Test::AssertEqual(p->InvisibleTimer, 0, "InvisibleTimer done");
		// Unless it is negative.
		p->InvisibleTimer = -2;
		Waitframes(2);
		Test::AssertEqual(p->InvisibleTimer, -2, "InvisibleTimer negative");

		p->Remove();
	}

	void ownTracker(sprite s)
	{
		s->OwnObject(new ApiPortalTracker());
	}

	void testOwnedObjects()
	{
		Test::Label("Owned objects");
		api_portal_trackers_destroyed = 0;

		// What a portal owns goes when the portal does.
		portal p = Screen->CreatePortal();
		ownTracker(p);
		ownTracker(p);
		Waitframe();
		Test::AssertEqual(api_portal_trackers_destroyed, 0, "kept while the portal exists");
		p->Remove();
		Waitframe();
		Test::AssertEqual(api_portal_trackers_destroyed, 2, "released on Remove");

		// The same goes for the Magic Mirror's portal.
		portal m = Screen->LoadPortal(-1);
		ownTracker(m);
		Waitframe();
		Test::AssertEqual(api_portal_trackers_destroyed, 2, "kept by the mirror portal");
		m->Remove();
		Waitframe();
		Test::AssertEqual(api_portal_trackers_destroyed, 3, "released by the mirror portal");
	}

	void testLists()
	{
		Test::Label("Lists");
		Test::AssertEqual(Screen->NumPortals, 0, "none to start");
		Test::AssertEqual(SizeOfArray(Screen->Portals), 0, "Portals[] empty");

		portal a = Screen->CreatePortal();
		portal b = Screen->CreatePortal();
		portal c = Screen->CreatePortal();
		a->Screen = 1;
		b->Screen = 2;
		c->Screen = 3;
		Test::Assert(a != b && b != c && a != c, "distinct");
		Test::AssertEqual(Screen->NumPortals, 3, "NumPortals");
		Test::AssertEqual(SizeOfArray(Screen->Portals), 3, "Portals[] size");
		Test::Assert(Screen->Portals[0] == a, "Portals[0]");
		Test::Assert(Screen->Portals[1] == b, "Portals[1]");
		Test::Assert(Screen->Portals[2] == c, "Portals[2]");

		// LoadPortal counts from 0.
		Test::Assert(Screen->LoadPortal(0) == a, "LoadPortal(0)");
		Test::Assert(Screen->LoadPortal(1) == b, "LoadPortal(1)");
		Test::Assert(Screen->LoadPortal(2) == c, "LoadPortal(2)");
		Test::AssertEqual(Screen->LoadPortal(1)->Screen, 2, "loaded Screen");

		for (int i = 0; i < 3; ++i)
			Test::AssertEqual(Screen->Portals[i]->Screen, i + 1, "iteration");

		b->Remove();
		Test::AssertEqual(Screen->NumPortals, 2, "NumPortals after Remove");
		Test::Assert(Screen->Portals[0] == a, "Portals[0] after Remove");
		Test::Assert(Screen->Portals[1] == c, "Portals[1] after Remove");

		a->Remove();
		c->Remove();
		Test::AssertEqual(Screen->NumPortals, 0, "none left");
	}

	void testMirrorPortal()
	{
		Test::Label("Mirror portal");
		portal m = Screen->LoadPortal(-1);
		Test::Assert(m, "loaded");
		Test::Assert(Screen->LoadPortal(-1) == m, "same pointer each time");
		// Not counted among the screen's portals.
		Test::AssertEqual(Screen->NumPortals, 0, "NumPortals");
		// Does nothing until it has a destination.
		Test::AssertEqual(m->DMap, -1, "DMap");

		m->X = 200.5;
		m->Y = 120;
		m->Screen = 7;
		m->WarpSFX = 9;
		m->OriginalTile = 50;
		m->CloseDisabled = false;
		m->Misc[3] = 42;
		m->Scale = 2;
		// It is a sprite like any other portal.
		sprite s = m;
		Test::Assert(s == m, "same pointer as a sprite");
		Test::AssertEqual(s->X, 200.5, "X");
		Test::AssertEqual(m->Y, 120, "Y");
		Test::AssertEqual(s->Misc[3], 42, "Misc");
		Test::AssertEqual(m->Screen, 7, "Screen");
		Test::AssertEqual(m->WarpSFX, 9, "WarpSFX");
		Test::AssertEqual(m->OriginalTile, 50, "OriginalTile");
		Test::AssertEqual(m->CloseDisabled, false, "CloseDisabled");

		// A second pointer sees the same portal.
		portal m2 = Screen->LoadPortal(-1);
		Test::AssertEqual(m2->X, 200.5, "X via second pointer");

		// So does the mirror's saved portal.
		savedportal saved = Game->LoadSavedPortal(-1);
		Test::Assert(saved->Portal == m, "savedportal->Portal");
		Test::Assert(saved->Generate() == m, "savedportal->Generate");
		Test::AssertEqual(Screen->NumPortals, 0, "NumPortals after Generate");

		// The mirror's portal and saved portal only go with each other.
		savedportal other = Game->CreateSavedPortal();
		portal p = Screen->CreatePortal();
		m->SavedPortal = other;
		Test::Assert(!other->Portal, "mirror portal can't take a saved portal");
		other->Portal = m;
		Test::Assert(!other->Portal, "saved portal can't take the mirror portal");
		saved->Portal = p;
		Test::Assert(saved->Portal == m, "mirror saved portal can't take a portal");
		Test::Assert(!p->SavedPortal, "portal untouched");
		p->Remove();
		other->Remove();

		Waitframe();
		Test::AssertEqual(m->Screen, 7, "Screen after a frame");
		Test::AssertEqual(m->Misc[3], 42, "Misc after a frame");
		Test::AssertEqual(m->Scale, 2, "Scale after a frame");

		// Removing the mirror portal resets it, and the pointer stays good.
		m->Remove();
		Test::Assert(Screen->LoadPortal(-1) == m, "same pointer after Remove");
		Test::AssertEqual(m->Misc[3], 0, "Misc after Remove");
		Test::AssertEqual(m->Scale, 0, "Scale after Remove");
		Test::AssertEqual(m->X, 0, "X after Remove");
		Test::AssertEqual(m->Y, 0, "Y after Remove");
		Test::AssertEqual(m->Screen, 0, "Screen after Remove");
		Test::AssertEqual(m->DMap, -1, "DMap after Remove");
		Test::AssertEqual(m->WarpSFX, 0, "WarpSFX after Remove");
		Test::AssertEqual(m->CloseDisabled, true, "CloseDisabled after Remove");
		m->Screen = 4;
		Test::AssertEqual(Screen->LoadPortal(-1)->Screen, 4, "usable after Remove");
		m->Remove();
	}

	void testSavedPortal()
	{
		Test::Label("Saved portal");
		int count = Game->NumSavedPortals;
		savedportal sp = Game->CreateSavedPortal();
		Test::Assert(sp, "created");
		Test::AssertEqual(Game->NumSavedPortals, count + 1, "NumSavedPortals");
		Test::Assert(!sp->Portal, "no portal yet");

		sp->SrcDMap = Game->CurDMap;
		sp->SrcScreen = Game->CurScreen;
		sp->DestDMap = 2;
		sp->DestScreen = 0x12;
		sp->X = 96.5;
		sp->Y = 64;
		sp->WarpSFX = 6;
		sp->WarpEffect = 1;
		sp->Sprite = 3;

		portal p = sp->Generate();
		Test::Assert(p, "generated");
		Test::AssertEqual(Screen->NumPortals, 1, "NumPortals");
		Test::Assert(sp->Portal == p, "savedportal->Portal");
		Test::Assert(p->SavedPortal == sp, "portal->SavedPortal");
		Test::Assert(sp->Generate() == p, "Generate again gives the same portal");
		Test::AssertEqual(Screen->NumPortals, 1, "NumPortals after second Generate");

		Test::AssertEqual(p->X, 96.5, "X");
		Test::AssertEqual(p->Y, 64, "Y");
		Test::AssertEqual(p->DMap, 2, "DMap");
		Test::AssertEqual(p->Screen, 0x12, "Screen");
		Test::AssertEqual(p->WarpSFX, 6, "WarpSFX");
		Test::AssertEqual(p->WarpEffect, 1, "WarpEffect");
		Test::AssertEqual(p->OriginalTile, Game->LoadSpriteData(3)->Tile, "OriginalTile");
		Test::AssertEqual(p->SpawnScreen, Game->CurScreen, "SpawnScreen");

		// Unlink, then link a different portal.
		p->SavedPortal = NULL;
		Test::Assert(!p->SavedPortal, "unlinked");
		Test::Assert(!sp->Portal, "savedportal sees the unlink");

		portal q = Screen->CreatePortal();
		q->SavedPortal = sp;
		Test::Assert(sp->Portal == q, "linked from the portal");
		sp->Portal = p;
		Test::Assert(sp->Portal == p, "linked from the savedportal");
		Test::Assert(p->SavedPortal == sp, "new portal linked");
		Test::Assert(!q->SavedPortal, "old portal unlinked");

		p->Remove();
		q->Remove();
		sp->Remove();
		Test::AssertEqual(Game->NumSavedPortals, count, "saved portal removed");
		Test::AssertEqual(Screen->NumPortals, 0, "portals removed");
	}

	void testRemoved()
	{
		Test::Label("Removed");
		portal p = Screen->CreatePortal();
		p->X = 50;
		p->DMap = 2;
		p->Remove();
		// Reading a removed portal logs an error and gives these values.
		Test::AssertEqual(p->X, 0, "X");
		Test::AssertEqual(p->Y, 0, "Y");
		Test::AssertEqual(p->DMap, -1, "DMap");
		Test::AssertEqual(p->Screen, -1, "Screen");
		Test::AssertEqual(p->WarpSFX, 0, "WarpSFX");
		Test::AssertEqual(p->CloseDisabled, false, "CloseDisabled");
		// Writing and removing again do nothing.
		p->X = 10;
		p->Remove();
		Test::AssertEqual(Screen->NumPortals, 0, "NumPortals");
	}

	void testWarp()
	{
		Test::Label("Warp");
		portal p = Screen->CreatePortal();
		p->UseSprite(0);
		p->DMap = Test::TestingDmap;
		p->Screen = 2;
		p->X = 120;
		p->Y = 80;
		Waitframe();
		Test::AssertEqual(Game->CurScreen, 0, "no warp from afar");
		// Once the Hero has been away from the portal, it is ready to warp.
		Test::AssertEqual(p->CloseDisabled, false, "ready");

		// A portal the Hero is on top of doesn't warp until the Hero steps off...
		p->CloseDisabled = true;
		Hero->X = 124;
		Hero->Y = 84;
		Waitframes(3);
		Test::AssertEqual(Game->CurScreen, 0, "no warp while disabled");
		Test::AssertEqual(p->CloseDisabled, true, "still disabled");

		// ...unless a script says otherwise.
		p->CloseDisabled = false;
		for (int i = 0; i < 300 && Game->CurScreen != 2; ++i)
			Waitframe();
		Test::AssertEqual(Game->CurScreen, 2, "warped screen");
		Test::AssertEqual(Game->CurDMap, Test::TestingDmap, "warped dmap");
		// The Hero arrives where the portal was.
		Test::AssertEqual(Hero->X, 120, "Hero X");
		Test::AssertEqual(Hero->Y, 80, "Hero Y");
		Test::AssertEqual(Screen->NumPortals, 0, "portals gone after warp");
	}
}
