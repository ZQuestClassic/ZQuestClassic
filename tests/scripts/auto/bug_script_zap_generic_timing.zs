#include "auto/test_runner.zs"
#include "std.zh"

// Screen->ZapOut(), ZapIn(), WavyOut() and WavyIn() run the generic scripts that are due up to the
// end of the frame. That included the script that called the command, so it called the command again
// from inside itself, until the player crashed.

enum bug_script_zap_generic_timing_mode
{
	BUG_SZGT_PASSIVE,
	BUG_SZGT_EVENT,
	BUG_SZGT_LATE,
	BUG_SZGT_MID_FRAME_EVENT,
};

int bug_script_zap_generic_timing_starts;
int bug_script_zap_generic_timing_done;
int bug_script_zap_generic_timing_helper_runs;
int bug_script_zap_generic_timing_late_runs;

void bug_script_zap_generic_timing_effect(int index)
{
	switch (index)
	{
		case 0: Screen->ZapOut(); break;
		case 1: Screen->ZapIn(); break;
		case 2: Screen->WavyOut(); break;
		case 3: Screen->WavyIn(); break;
	}
}

void bug_script_zap_generic_timing_effects()
{
	int local = 1234;
	Screen->ZapOut();
	bug_script_zap_generic_timing_done += 1;
	Screen->ZapIn();
	bug_script_zap_generic_timing_done += 1;
	Screen->WavyOut();
	bug_script_zap_generic_timing_done += 1;
	Screen->WavyIn();
	bug_script_zap_generic_timing_done += 1;
	Test::AssertEqual(local, 1234, "local after the effects");
}

// Runs one of the ways a generic script can be running.
generic script bug_script_zap_generic_timing_caller
{
	void run(int mode)
	{
		bug_script_zap_generic_timing_starts += 1;

		if (mode == BUG_SZGT_EVENT)
		{
			this->EventListen[GENSCR_EVENT_CHANGE_SCREEN] = true;
			WaitEvent();
			bug_script_zap_generic_timing_effects();
		}
		else if (mode == BUG_SZGT_LATE)
		{
			// Waits for the same time after each effect. That has to be once per frame of the game.
			for (int i = 0; i < 5; ++i)
			{
				WaitTo(SCR_TIMING_POST_PUSHBLOCK);
				bug_script_zap_generic_timing_late_runs += 1;
				Screen->ZapOut();
			}
		}
		else if (mode == BUG_SZGT_MID_FRAME_EVENT)
		{
			this->EventListen[GENSCR_EVENT_ENEMY_DEATH] = true;
			for (int i = 0; i < 4; ++i)
			{
				WaitEvent();
				bug_script_zap_generic_timing_effect(i);
				bug_script_zap_generic_timing_done += 1;
			}
		}
		else
		{
			Waitframe();
			bug_script_zap_generic_timing_effects();
		}
	}
}

// The other generic scripts still have to run during the effects.
generic script bug_script_zap_generic_timing_helper
{
	void run()
	{
		while (true)
		{
			bug_script_zap_generic_timing_helper_runs += 1;
			WaitTo(SCR_TIMING_END_FRAME);
			WaitTo(SCR_TIMING_START_FRAME);
		}
	}
}

generic script bug_script_zap_generic_timing
{
	genericdata start(int mode)
	{
		bug_script_zap_generic_timing_starts = 0;
		bug_script_zap_generic_timing_done = 0;
		genericdata gd = Game->LoadGenericData(Game->GetGenericScript("bug_script_zap_generic_timing_caller"));
		gd->InitD[0] = mode;
		gd->Running = true;
		return gd;
	}

	// The effects run frames too, so how many waits they take isn't obvious.
	void wait_for_effects()
	{
		for (int i = 0; i < 20 && bug_script_zap_generic_timing_done < 4; ++i)
			Waitframe();
	}

	void run_ffc(bool use_event)
	{
		bug_script_zap_generic_timing_ffc_done = false;
		RunFFCScriptOrQuit(Game->GetFFCScript("bug_script_zap_generic_timing_ffc"), {use_event});
		for (int i = 0; i < 20 && !bug_script_zap_generic_timing_ffc_done; ++i)
			Waitframe();
		Test::Assert(bug_script_zap_generic_timing_ffc_done, "ffc script finished");
	}

	void run()
	{
		Test::Init();

		Game->LoadGenericData(Game->GetGenericScript("bug_script_zap_generic_timing_helper"))->Running = true;
		Waitframe();

		start(BUG_SZGT_PASSIVE);
		int helper_runs = bug_script_zap_generic_timing_helper_runs;
		wait_for_effects();
		Test::AssertEqual(bug_script_zap_generic_timing_starts, 1, "started once");
		Test::AssertEqual(bug_script_zap_generic_timing_done, 4, "all effects done");
		printf("helper runs: %d\n", bug_script_zap_generic_timing_helper_runs - helper_runs);
		Test::Assert(bug_script_zap_generic_timing_helper_runs - helper_runs >= 4, "helper ran during the effects");

		start(BUG_SZGT_EVENT);
		Waitframes(2);
		Test::AssertEqual(bug_script_zap_generic_timing_done, 0, "waiting for the event");
		Hero->Warp(Game->CurDMap, Game->CurDMapScreen + 1);
		wait_for_effects();
		Test::AssertEqual(bug_script_zap_generic_timing_starts, 1, "started once (event)");
		Test::AssertEqual(bug_script_zap_generic_timing_done, 4, "all effects done (event)");

		start(BUG_SZGT_LATE);
		for (int i = 1; i <= 5; ++i)
		{
			Waitframe();
			printf("late runs: %d\n", bug_script_zap_generic_timing_late_runs);
		}
		Test::AssertEqual(bug_script_zap_generic_timing_late_runs, 5, "one effect per frame");

		// This script itself is run by the engine too.
		Screen->ZapOut();
		Screen->ZapIn();

		// When another type of script called one of these, the engine then ran the generic scripts for
		// the start of the frame again.
		Game->LoadGenericData(Game->GetGenericScript("bug_script_zap_generic_timing_counter"))->Running = true;
		Waitframe();
		run_ffc(false);

		// So did a generic script that an event ran in the middle of a frame.
		start(BUG_SZGT_MID_FRAME_EVENT);
		Waitframe();
		run_ffc(true);
		Test::AssertEqual(bug_script_zap_generic_timing_done, 4, "all effects done (mid-frame event)");

		Test::End();
	}
}

int bug_script_zap_generic_timing_frames;
bool bug_script_zap_generic_timing_ffc_done;

// Counts how many times the start of a frame ran.
generic script bug_script_zap_generic_timing_counter
{
	void run()
	{
		while (true)
		{
			bug_script_zap_generic_timing_frames += 1;
			Waitframe();
		}
	}
}

// Runs each effect, or kills an enemy so that the generic script waiting for that does.
ffc script bug_script_zap_generic_timing_ffc
{
	void run(bool use_event)
	{
		for (int i = 0; i < 4; ++i)
		{
			int frames = bug_script_zap_generic_timing_frames;
			if (use_event)
			{
				npc enemy = Screen->CreateNPC(NPC_OCTOROCK1S);
				enemy->HP = 0;
			}
			else
				bug_script_zap_generic_timing_effect(i);
			Waitframe();
			printf("ffc effect %d: %d\n", i, bug_script_zap_generic_timing_frames - frames);
			// ZapIn() is compiled to its command twice. For a generic script, each one ends a frame.
			int expected = use_event && i == 1 ? 2 : 1;
			Test::AssertEqual(bug_script_zap_generic_timing_frames - frames, expected, "one start of frame per frame");
		}
		bug_script_zap_generic_timing_ffc_done = true;
	}
}
