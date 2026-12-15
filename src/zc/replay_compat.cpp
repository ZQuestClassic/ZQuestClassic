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
	if (!zc_version_created.well_formed)
		return false;

	if (zc_version_created.major < 2)
		return true; // Replays didn't exist at this point ... but whatever.
	if (zc_version_created.major == 2 && zc_version_created.minor < 55)
		return true; // Replays didn't exist at this point ... but whatever.
	if (zc_version_created.major == 2 && zc_version_created.minor == 55 && zc_version_created.patch < patch)
		return true;

	return false;
}

bool replay_compat_pitslide_bug()
{
	return check_2_55(11);
}

bool replay_compat_held_items_only_held_always_bug()
{
	return check_2_55(11);
}

bool replay_compat_hookshot_snap_player_bug()
{
	return check_2_55(12);
}

bool replay_compat_old_movement_off_by_one_bug()
{
	return check_2_55(12);
}

bool replay_compat_charging_during_scroll_bug()
{
	return check_2_55(13);
}

// https://discord.com/channels/876899628556091432/1479336319674220575
bool replay_compat_whistle_stuck_bug()
{
	return check_2_55(14);
}

// Dropsets that roll into 'Nothing' (e.g. via the SMARTDROPS_NOTHING qr or when all real
// drops are removed) used to still consume a zc_oldrand() roll before returning nothing.
// The new code early-exits without rolling, so older replays must keep the extra roll.
bool replay_compat_dropset_reroll_rng_bug()
{
	return check_2_55(15);
}

// New respawn points didn't account for damage combos or conveyors when deciding whether a
// spot was "safe". The new code adds those checks, so older replays must keep the old
// (incomplete) safety check to stay valid.
bool replay_compat_respawn_point_missing_dmg_conveyor_bug()
{
	return check_2_55(15);
}

// Shooter/crumble (and other timed) combos used to keep ticking in cpos_update() even while
// the screen was frozen (freeze/freezemsg/freezeff). The new code skips ticking when frozen,
// so older replays must keep ticking to stay valid.
bool replay_compat_frozen_combos_tick_bug()
{
	return check_2_55(15);
}

// The hammer weapon's hitbox was positioned in HeroClass::draw(), which runs
// after Lwpns.animate(), so combo trigger and collision scans lagged a frame
// behind the drawn hitbox.
// https://discord.com/channels/876899628556091432/1459317304511955059
bool replay_compat_hammer_trigger_lag_bug()
{
	return check_2_55(15);
}

// The bottom edge of the player's water check (for swimming and drowning) is
// 1 pixel less sensitive than the top edge. With 'Newer Player Movement', this
// can let the player cross two water tiles in a row with the ladder without
// drowning.
// https://discord.com/channels/876899628556091432/1479565358686797916
bool replay_compat_ladder_water_sensitivity_bug()
{
	return check_2_55(17);
}

// https://discord.com/channels/876899628556091432/1436871556763619501
bool replay_compat_hammer_pound_reach_bug()
{
	return check_2_55(17);
}

// Script player move functions (Hero->Move() etc.) advanced pit/drown state
// on every call, so calling them repeatedly made the player fall into pits
// rapidly. Fixed in replay version 68 on main.
bool replay_compat_script_move_pit_state_bug()
{
	return check_2_55(17);
}

// Loading a save in a new process unequipped the A button (unless a script had forced it),
// because the button items were checked before the quest was loaded - while the quest rules
// were still the defaults, which can't select an A button item. Fixed in 8bd1cdc08f.
bool replay_compat_unequip_a_button_on_load_bug()
{
	return check_2_55(11);
}

// With 'Broken Enemy Sideview Platform Hitbox', enemies checked one point under their feet,
// instead of the two that 2.50 checked. Quests older than that get '2.50 Enemy Sideview Platform
// Hitbox', but replays recorded before the fix keep the one point.
// https://github.com/ZQuestClassic/ZQuestClassic/issues/1454
bool replay_compat_enemy_sideview_one_point_bug()
{
	return check_2_55(20);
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
	// false with no replay, so an inactive session always resolves to New. In
	// 2.55 the replay version is frozen at 39 (never bumped to 59), so which
	// math an active replay uses is keyed off the recording build's ZC version
	// rather than the replay version.
	bool legacy_maths = check_2_55(15);
	if (!legacy_maths)
		zc::math::set_maths_mode(MathsMode::New);
	else if (replay_version_check(21))
		zc::math::set_maths_mode(MathsMode::LegacyReplayV21);
	else if (replay_version_check(4))
		zc::math::set_maths_mode(MathsMode::LegacyReplayV4);
	else
		zc::math::set_maths_mode(MathsMode::LegacyReplayV0);
}
