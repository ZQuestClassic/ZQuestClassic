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

bool replay_compat_pitslide_bug()
{
	if (check_2_55(11))
		return true;

	return !replay_version_check(45);
}

bool replay_compat_held_items_only_held_always_bug()
{
	if (check_2_55(11))
		return true;

	return !replay_version_check(44);
}

bool replay_compat_hookshot_snap_player_bug()
{
	if (check_2_55(12))
		return true;

	return !replay_version_check(46);
}

bool replay_compat_old_movement_off_by_one_bug()
{
	if (check_2_55(12))
		return true;

	return !replay_version_check(48);
}

bool replay_compat_charging_during_scroll_bug()
{
	if (check_2_55(13))
		return true;

	return !replay_version_check(50);
}

// https://discord.com/channels/876899628556091432/1479336319674220575
bool replay_compat_whistle_stuck_bug()
{
	if (check_2_55(14))
		return true;

	return !replay_version_check(52);
}

// The hammer weapon's hitbox was positioned in HeroClass::draw(), which runs
// after Lwpns.animate(), so combo trigger and collision scans lagged a frame
// behind the drawn hitbox.
// https://discord.com/channels/876899628556091432/1459317304511955059
bool replay_compat_hammer_trigger_lag_bug()
{
	if (check_2_55(15))
		return true;

	return !replay_version_check(61);
}

// The bottom edge of the player's water check (for swimming and drowning) is
// 1 pixel less sensitive than the top edge. With 'Newer Player Movement', this
// can let the player cross two water tiles in a row with the ladder without
// drowning.
// https://discord.com/channels/876899628556091432/1479565358686797916
bool replay_compat_ladder_water_sensitivity_bug()
{
	if (check_2_55(17))
		return true;

	return !replay_version_check(66);
}

// https://discord.com/channels/876899628556091432/1436871556763619501
bool replay_compat_hammer_pound_reach_bug()
{
	if (check_2_55(17))
		return true;

	return !replay_version_check(67);
}

// Script player move functions (Hero->Move() etc.) advanced pit/drown state
// on every call, so calling them repeatedly made the player fall into pits
// rapidly.
bool replay_compat_script_move_pit_state_bug()
{
	if (check_2_55(17))
		return true;

	return !replay_version_check(68);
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
	if (check_2_55(11))
		return true;

	return !replay_version_check(43);
}

// Trig, inverse trig, and log/pow switched from libm (and the replay-only Q15
// trig) to the deterministic tables in zc_math.cpp in replay version 59 /
// ZC 2.55.15. This owns the entire mode policy so zc_math.cpp needs no
// knowledge of the replay system.
// https://discord.com/channels/876899628556091432/1509803675605008384
void replay_compat_setup_zc_maths()
{
	using zc::math::MathsMode;

	// legacy_maths can only be true when a replay is active: check_2_55 returns
	// false with no replay, and replay_version_check(59) returns true with no
	// replay, so an inactive session always resolves to New.
	bool legacy_maths = check_2_55(15) || !replay_version_check(59);
	if (!legacy_maths)
		zc::math::set_maths_mode(MathsMode::New);
	else if (replay_version_check(21))
		zc::math::set_maths_mode(MathsMode::LegacyReplayV21);
	else if (replay_version_check(4))
		zc::math::set_maths_mode(MathsMode::LegacyReplayV4);
	else
		zc::math::set_maths_mode(MathsMode::LegacyReplayV0);
}
