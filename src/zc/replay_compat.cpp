#include "zc/replay_compat.h"
#include "base/zc_math.h"
#include "zc/replay.h"

// Returns true if the active replay was created in a build less recent than 2.55.patch.
//
// For bugs also fixed in 2.55, we must also check the ZC version rather than just the replay
// version, since in 2.55 the replay version is frozen at 39.
static bool check_2_55(int patch)
{
	if (!replay_is_active())
		return false;

	auto zc_version_created = replay_get_zc_version_created();
	if (zc_version_created.well_formed)
	{
		if (zc_version_created.major < 2)
			return true; // Replays didn't exist at this point ... but whatever.
		if (zc_version_created.major == 2 && zc_version_created.minor < 55)
			return true; // Replays didn't exist at this point ... but whatever.
		if (zc_version_created.major == 2 && zc_version_created.minor == 55 && zc_version_created.patch < patch)
			return true;
	}

	return false;
}

// Returns true if the active replay was recorded before a fix that shipped in 2.55.patch and,
// on this branch, in replay version `version`.
//
// A replay recorded in 2.55 has a replay version of at most 39, whichever 2.55 release made
// it, so only its ZC version tells whether it was recorded before or after the fix. Checking
// its replay version too would give every 2.55 replay the bug.
static bool has_bug_fixed_in(int patch, int version)
{
	auto zc_version_created = replay_get_zc_version_created();
	bool recorded_in_2_55 = replay_is_active() && zc_version_created.well_formed && zc_version_created.major == 2;
	if (recorded_in_2_55)
		return check_2_55(patch);

	return !replay_version_check(version);
}

bool replay_compat_pitslide_bug()
{
	return has_bug_fixed_in(11, 45);
}

bool replay_compat_held_items_only_held_always_bug()
{
	return has_bug_fixed_in(11, 44);
}

bool replay_compat_hookshot_snap_player_bug()
{
	return has_bug_fixed_in(12, 46);
}

bool replay_compat_old_movement_off_by_one_bug()
{
	return has_bug_fixed_in(12, 48);
}

bool replay_compat_charging_during_scroll_bug()
{
	return has_bug_fixed_in(13, 50);
}

// https://discord.com/channels/876899628556091432/1479336319674220575
bool replay_compat_whistle_stuck_bug()
{
	return has_bug_fixed_in(14, 52);
}

// The hammer weapon's hitbox was positioned in HeroClass::draw(), which runs
// after Lwpns.animate(), so combo trigger and collision scans lagged a frame
// behind the drawn hitbox.
// https://discord.com/channels/876899628556091432/1459317304511955059
bool replay_compat_hammer_trigger_lag_bug()
{
	return has_bug_fixed_in(15, 61);
}

// The bottom edge of the player's water check (for swimming and drowning) is
// 1 pixel less sensitive than the top edge. With 'Newer Player Movement', this
// can let the player cross two water tiles in a row with the ladder without
// drowning.
// https://discord.com/channels/876899628556091432/1479565358686797916
bool replay_compat_ladder_water_sensitivity_bug()
{
	return has_bug_fixed_in(17, 66);
}

// https://discord.com/channels/876899628556091432/1436871556763619501
bool replay_compat_hammer_pound_reach_bug()
{
	return has_bug_fixed_in(17, 67);
}

// Script player move functions (Hero->Move() etc.) advanced pit/drown state
// on every call, so calling them repeatedly made the player fall into pits
// rapidly.
bool replay_compat_script_move_pit_state_bug()
{
	return has_bug_fixed_in(17, 68);
}

// When returning to a recently visited region, a screen whose enemies had not been loaded during
// the previous visit (it never came into view) spawned no enemies, as if they had all been
// killed. The recently visited check was done for the region as a whole, not for each screen.
// https://discord.com/channels/876899628556091432/1552135801352093726
bool replay_compat_region_enemies_first_load_bug()
{
	return !replay_version_check(69);
}

// A lit bomb that comes from no item (ex: one a script creates) used a fixed fuse of 50 frames
// instead of the fuse of the quest's bomb item. Unlike most of these, older replays do not have
// the bug: it came with b43e006d74, whose first release (3.0.0-prerelease.120) wrote version 42.
bool replay_compat_itemless_lit_bomb_fuse_bug()
{
	return replay_version_check(42, 70);
}

// An enemy from a quest made before enemy weapon speeds were stored gave every weapon it fired
// the usual speed of its own weapon: a weapon a script made it fire (npc->Weapon) moved at the
// wrong speed, or not at all if the enemy had no weapon. It came with 36f92c7bfc, whose first
// release (3.0.0-prerelease.67) wrote version 35. 2.55 never had it.
bool replay_compat_derived_enemy_weapon_step_bug()
{
	auto zc_version_created = replay_get_zc_version_created();
	if (zc_version_created.well_formed && zc_version_created.major == 2)
		return false;

	return replay_version_check(35, 71);
}

// Loading a save in a new process unequipped the A button (unless a script had forced it),
// because the button items were checked before the quest was loaded - while the quest rules
// were still the defaults, which can't select an A button item. Fixed in 9806fb8abd.
bool replay_compat_unequip_a_button_on_load_bug()
{
	return has_bug_fixed_in(11, 43);
}

// Dropsets that roll into 'Nothing' (e.g. via the SMARTDROPS_NOTHING qr or when all real
// drops are removed) used to still consume a zc_oldrand() roll before returning nothing.
bool replay_compat_dropset_reroll_rng_bug()
{
	return has_bug_fixed_in(15, 55);
}

// New respawn points didn't account for damage combos or conveyors when deciding whether a
// spot was "safe".
bool replay_compat_respawn_point_missing_dmg_conveyor_bug()
{
	return has_bug_fixed_in(15, 54);
}

// Shooter/crumble (and other timed) combos kept ticking in cpos_update() even while the screen
// was frozen.
bool replay_compat_frozen_combos_tick_bug()
{
	return has_bug_fixed_in(15, 58);
}

// With 'Broken Enemy Sideview Platform Hitbox', enemies checked one point under their feet,
// instead of the two that 2.50 checked. Quests older than that get '2.50 Enemy Sideview Platform
// Hitbox', but replays recorded before the fix keep the one point.
// https://github.com/ZQuestClassic/ZQuestClassic/issues/1454
bool replay_compat_enemy_sideview_one_point_bug()
{
	return has_bug_fixed_in(20, 72);
}

// The check that ends sideview swimming looked at the player's y+15, 1 pixel lower than the
// water check (see replay_compat_ladder_water_sensitivity_bug), so at the bottom edge of water the
// player stopped swimming and started again every frame, and couldn't swim out.
bool replay_compat_sideswim_exit_bottom_bug()
{
	return has_bug_fixed_in(20, 73);
}

// Trig, inverse trig, and log/pow switched from libm (and the replay-only Q15
// trig) to the deterministic tables in zc_math.cpp in replay version 59 /
// ZC 2.55.15. This owns the entire mode policy so zc_math.cpp needs no
// knowledge of the replay system.
// https://discord.com/channels/876899628556091432/1509803675605008384
void replay_compat_setup_zc_maths()
{
	using zc::math::MathsMode;

	// legacy_maths can only be true when a replay is active, so an inactive
	// session always resolves to New.
	bool legacy_maths = has_bug_fixed_in(15, 59);
	if (!legacy_maths)
		zc::math::set_maths_mode(MathsMode::New);
	else if (replay_version_check(21))
		zc::math::set_maths_mode(MathsMode::LegacyReplayV21);
	else if (replay_version_check(4))
		zc::math::set_maths_mode(MathsMode::LegacyReplayV4);
	else
		zc::math::set_maths_mode(MathsMode::LegacyReplayV0);
}
