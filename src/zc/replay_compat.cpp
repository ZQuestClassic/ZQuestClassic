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

// The ladder stayed deployed through a warp. Fixed in 77b0da70e2.
bool replay_compat_ladder_kept_during_warp_bug()
{
	return !replay_version_check(35);
}

// For ~2 years, quests made before 2.55 restored nothing on fairies. Only these quests' replays
// depend on it. Fixed in cb0124c5d0.
// https://discord.com/channels/876899628556091432/1275805052006563861
bool replay_compat_fairy_restored_nothing_bug()
{
	if (replay_version_check(35))
		return false;

	std::string qst = replay_get_meta_str("qst");
	return qst == "first_quest_layered.qst" || qst == "nes_remastered.qst" || qst == "demosp253.qst";
}

// Lift gloves with Button=0 and 'Disable Item Use' set couldn't throw what they picked up.
// Fixed in ad37f7ad8a.
bool replay_compat_lift_only_gloves_no_throw_bug()
{
	return !replay_version_check(38);
}

// The bottom 8 pixels of the screen were always hidden, until qr_HIDE_BOTTOM_8_PIXELS was added
// in 3bec0750ef.
bool replay_compat_hidden_bottom_8_pixels()
{
	return !replay_version_check(39);
}

// The map view drew no overhead FFCs. Fixed in f3da169ea0.
bool replay_compat_map_view_no_overhead_ffcs_bug()
{
	return !replay_version_check(40);
}

// Each string control code (SCC) in a message took a frame to run, until the message string
// rewrite in 71b272aee9.
bool replay_compat_scc_one_frame_delay()
{
	return !replay_version_check(41);
}

// A weapon with 'Stop When Landing' didn't run the landing collision check that 'Break When
// Landing' runs. Added in edb610c735 along with 'No Collision When Still', which turns collision
// off once the weapon stops.
bool replay_compat_stop_when_landing_no_collision_bug()
{
	return !replay_version_check(42);
}

// In a region, the player's current screen was taken from their top-left pixel instead of their
// center. Fixed in e2f856083a.
bool replay_compat_hero_screen_top_left_bug()
{
	return !replay_version_check(43);
}

// Combo and FFC positions were truncated to whole pixels for combo triggers and decorations,
// until c0ba1d0fb6 kept their precision.
bool replay_compat_whole_pixel_combo_coords()
{
	return !replay_version_check(47);
}

// Wizzrobes teleporting in line with the player used the player's region position as if it were
// on one screen, and placed themselves with screen coordinates, so in a region they ended up on
// its top-left screen. Fixed in 80d2c31eb6, and put behind a replay version in da97aa2992.
bool replay_compat_place_on_axis_region_bug()
{
	return !replay_version_check(52);
}

// Some checks looked only for 'New Player Movement', so 'Newer Player Movement' on its own behaved
// differently than both rules on. Fixed in 1c1bd44938, and put behind a replay version in
// da97aa2992.
bool replay_compat_newer_movement_partial_bug()
{
	return !replay_version_check(52);
}

// Solid FFCs pushing the player checked 1 pixel past the player's hitbox, so the push stopped
// too soon. Fixed in f086959228, and put behind a replay version in da97aa2992.
bool replay_compat_ffc_push_stops_early_bug()
{
	return !replay_version_check(52);
}

// A player already drowning in sideview water could start drowning again, which sometimes
// soft-locked them. Fixed in 379a0d4d2d, and put behind a replay version in da97aa2992.
bool replay_compat_sideview_drown_softlock_bug()
{
	return !replay_version_check(52);
}

// Converting a weapon between lweapon and eweapon did nothing when it was the other type, so
// enemy weapons reflected by 4-way mirrors didn't hurt enemies. Fixed in a37ccdfd0c, and put behind
// a replay version in da97aa2992.
bool replay_compat_weapon_convert_type_bug()
{
	return !replay_version_check(52);
}

// The Walk-Through-Walls cheat didn't make the player immune to conveyors. Fixed in f3114fd01d.
bool replay_compat_walk_through_walls_conveyor_bug()
{
	return !replay_version_check(53);
}

// Falling into a pit didn't reset the attack timer or the hookshot, so the player could show the
// attack animation instead of falling. Fixed in a151361fb1.
bool replay_compat_pitfall_attack_timer_bug()
{
	return !replay_version_check(54);
}

// Weapons that set off no combo triggers still set off secret flags. Fixed in a139c83ab0.
bool replay_compat_notrigger_weapon_secret_flags_bug()
{
	return !replay_version_check(56);
}

// A weapon outside the viewport froze even while the enemy that made it was in view, so for
// example a Goriya's boomerang could freeze offscreen and loop its sound forever. Fixed in
// dc15341607.
// https://discord.com/channels/876899628556091432/1497612937714471084
bool replay_compat_weapon_isolated_freeze_bug()
{
	return !replay_version_check(56);
}

// An enemy's death ExState was set when it started dying, instead of when its death finished.
// Changed in a959db9840.
bool replay_compat_death_exstate_early_bug()
{
	return !replay_version_check(60);
}

// A menu SCC at the very end of a string skipped the end-of-string work, so the string didn't go
// away and a 'next string' didn't play. Fixed in 118e26fe6a.
bool replay_compat_menu_scc_end_of_string_bug()
{
	return !replay_version_check(62);
}

// The 'More' icon's animation wasn't reset when a string started or ended, until 17199000f7 added
// message scrolling.
bool replay_compat_message_more_icon_not_reset()
{
	return !replay_version_check(62);
}

// A blank message string never finished, which froze the player. Fixed in 8293f57479.
// https://discord.com/channels/876899628556091432/1530364397191434291
bool replay_compat_blank_string_softlock_bug()
{
	return !replay_version_check(63);
}

// When insta-warping into a region, the check for a cave combo at the return square used
// screen-local coordinates, so cave walk-out animations only played on the region's top-left
// screen. Fixed in 703651114b.
// https://discord.com/channels/876899628556091432/1531725345361887262
bool replay_compat_cave_exit_region_coords_bug()
{
	return !replay_version_check(64);
}

// The gradual loading of 'Sides' enemy patterns kept its progress in one shared state, so screens
// of a region using it corrupted each other's loading. Fixed in 26a1c80ba2.
bool replay_compat_sides_load_shared_state_bug()
{
	return !replay_version_check(65);
}

// Phasing Wizzrobes could only teleport-jump within the area of a region's first screen. Fixed in
// d422c28272.
bool replay_compat_wizzrobe_region_jump_bug()
{
	return !replay_version_check(65);
}

// Moldorms in a region used one screen's bounds to check if they were stuck on the bottom row, so
// they changed direction every 45 frames nearly everywhere. Fixed in 66e9f7a4fc.
bool replay_compat_moldorm_region_bounds_bug()
{
	return !replay_version_check(65);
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
