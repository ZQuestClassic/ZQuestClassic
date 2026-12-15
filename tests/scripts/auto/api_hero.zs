// Covers Hero script API that only uploaded replays used to reach:
// Hero->Immortal, BunnyClk, LadderX/LadderY and Diagonal.

#include "std.zh"
#include "auto/test_runner.zs"

generic script api_hero
{
	void Label(char32[] what)
	{
		printf("== %s\n", what);
	}

	void run()
	{
		Test::Init();

		Label("Immortal");
		// An immortal Hero survives 0 HP, and Immortal counts down.
		Hero->Immortal = 30;
		Test::AssertEqual(Hero->Immortal, 30);
		Hero->HP = 0;
		Waitframes(10);
		Test::AssertEqual(Hero->HP, 0);
		Test::Assert(Hero->Immortal > 0 && Hero->Immortal < 30, "Immortal counts down");
		Hero->HP = Hero->MaxHP;
		Hero->Immortal = 0;
		Waitframes(2);
		Test::AssertEqual(Hero->HP, Hero->MaxHP);

		Label("BunnyClk");
		// -1 is the dmap's bunny effect, which the engine clears on a dmap
		// without the bunny flag.
		Hero->BunnyClk = -1;
		Waitframes(2);
		Test::AssertEqual(Hero->BunnyClk, 0);
		// Any other negative value lasts until a script changes it (scripts
		// are meant to use below -100).
		Hero->BunnyClk = -150;
		Waitframes(5);
		Test::AssertEqual(Hero->BunnyClk, -150);
		// A positive clock ticks down.
		Hero->BunnyClk = 20;
		Waitframes(5);
		Test::Assert(Hero->BunnyClk > 0 && Hero->BunnyClk < 20, "BunnyClk ticks down");
		Hero->BunnyClk = 0;
		Waitframe();
		Test::AssertEqual(Hero->BunnyClk, 0);

		Label("Ladder");
		// No ladder is out.
		Test::AssertEqual(Hero->LadderX, 0);
		Test::AssertEqual(Hero->LadderY, 0);

		Label("Diagonal");
		bool diag = Hero->Diagonal;
		Hero->Diagonal = !diag;
		Test::AssertEqual(Hero->Diagonal, !diag);
		Hero->Diagonal = diag;
		Test::AssertEqual(Hero->Diagonal, diag);

		Test::End();
	}
}
