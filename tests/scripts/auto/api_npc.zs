// Covers npc script API that only uploaded replays used to reach:
// npc->Shield[], Attack(), LinedUp() and ConstantWalk8(), and the "friendly"
// enemy types.

#include "std.zh"
#include "auto/test_runner.zs"

generic script api_npc
{
	void Label(char32[] what)
	{
		printf("== %s\n", what);
	}

	void run()
	{
		Test::Init();

		npc oct = Screen->CreateNPC(NPC_OCTOROCK1S);
		oct->X = 128;
		oct->Y = 80;
		// Wait out the spawn puff.
		Waitframes(64);
		Test::Assert(oct->isValid(), "octorok alive");

		testShield(oct);
		testAttack(oct);
		testLinedUp(oct);
		Remove(oct);

		testConstantWalk8();
		testFriendly();

		Test::End();
	}

	void testShield(npc n)
	{
		Label("Shield");
		for (int i = 0; i < 5; ++i)
			n->Shield[i] = false;
		for (int i = 0; i < 5; ++i)
		{
			n->Shield[i] = true;
			for (int j = 0; j < 5; ++j)
				Test::AssertEqual(n->Shield[j], i == j);
			n->Shield[i] = false;
		}
	}

	void testAttack(npc n)
	{
		Label("Attack");
		n->Weapon = EW_ROCK;
		int count = Screen->NumEWeapons();
		n->Attack();
		Test::AssertEqual(Screen->NumEWeapons(), count + 1);
		eweapon e = Screen->LoadEWeapon(count + 1);
		Test::AssertEqual(e->ID, EW_ROCK);
		Remove(e);
		// Removed weapons are only cleared out at the end of the frame.
		Waitframe();
		count = Screen->NumEWeapons();

		// No weapon, no attack.
		n->Weapon = 0;
		n->Attack();
		Test::AssertEqual(Screen->NumEWeapons(), count);
	}

	void testLinedUp(npc n)
	{
		Label("LinedUp");
		// Nothing moves within the frame, so the positions hold.
		Hero->X = n->X;
		Hero->Y = n->Y + 48;
		Test::AssertEqual(n->LinedUp(0), DIR_DOWN);
		Hero->Y = n->Y - 48;
		Test::AssertEqual(n->LinedUp(0), DIR_UP);
		Hero->X = n->X - 64;
		Hero->Y = n->Y + 4;
		Test::AssertEqual(n->LinedUp(0), -1);
		Test::AssertEqual(n->LinedUp(4), DIR_LEFT);
		Hero->X = n->X + 64;
		Test::AssertEqual(n->LinedUp(4), DIR_RIGHT);
		Hero->X = 32;
		Hero->Y = 32;
		Waitframe();
	}

	void testConstantWalk8()
	{
		Label("ConstantWalk8");
		// A guy with attribute 2 at 0 doesn't move on its own, so any movement
		// is ConstantWalk8's. (The quest template's guys have no type, so set
		// one.)
		npcdata nd = Game->LoadNPCData(NPC_ABEI);
		nd->Family = NPCT_GUY;
		nd->Attributes[1] = 0;
		npc guy = Screen->CreateNPC(NPC_ABEI);
		guy->X = 120;
		guy->Y = 88;
		Waitframes(64);
		Test::Assert(guy->isValid(), "guy alive");
		int x = guy->X;
		int y = guy->Y;
		guy->Step = 100;
		int args[] = {4, 0, 0};
		for (int i = 0; i < 30; ++i)
		{
			guy->ConstantWalk8(args);
			Waitframe();
		}
		Test::Assert(guy->X != x || guy->Y != y, "guy moved");
		Remove(guy);
	}

	void testFriendly()
	{
		Label("friendly");
		// The same weapon hurts a normal enemy, for comparison.
		npc normal = Screen->CreateNPC(NPC_OCTOROCK1S);
		normal->X = 176;
		normal->Y = 96;
		const int ID = NPC_OCTOROCK1F;
		Game->LoadNPCData(ID)->Family = NPCT_FRIENDLY_01;
		npc f = Screen->CreateNPC(ID);
		f->X = 64;
		f->Y = 96;
		Waitframes(80);
		// Nothing is created for a type addenemy doesn't handle, or for the
		// friendly types when qr_SCRIPT_FRIENDLY_ENEMY_TYPES is on.
		Test::Assert(f->isValid(), "friendly created");
		Test::Assert(normal->isValid(), "normal enemy alive");
		normal->HP = 20;
		f->HP = 20;

		Test::Assert(hitWithArrow(normal), "normal enemy hurt");
		// A friendly enemy has no hitbox until a script gives it one.
		Test::Assert(!hitWithArrow(f), "friendly enemy not hurt");
		f->HitYOffset = 0;
		Test::Assert(hitWithArrow(f), "friendly enemy hurt once it has a hitbox");
		Remove(f);
		Remove(normal);
	}

	// Drops an arrow on the npc, and returns whether it lost HP.
	bool hitWithArrow(npc n)
	{
		int hp = n->HP;
		lweapon l = Screen->CreateLWeapon(LW_ARROW);
		l->X = n->X;
		l->Y = n->Y;
		l->Dir = DIR_UP;
		l->Step = 0;
		l->Damage = 1;
		Waitframes(2);
		if (l->isValid())
			Remove(l);
		// Wait out the npc's hit invincibility.
		Waitframes(40);
		return n->HP < hp;
	}
}
