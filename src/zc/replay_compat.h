#pragma once

// Bugs that are fixed but not put behind a QR are often preserved in order to keep replays valid.
// These function all return true when the bug should be present.

bool replay_compat_pitslide_bug();
bool replay_compat_held_items_only_held_always_bug();
bool replay_compat_hookshot_snap_player_bug();
bool replay_compat_old_movement_off_by_one_bug();
bool replay_compat_charging_during_scroll_bug();
bool replay_compat_whistle_stuck_bug();
bool replay_compat_hammer_trigger_lag_bug();
bool replay_compat_ladder_water_sensitivity_bug();
bool replay_compat_hammer_pound_reach_bug();
bool replay_compat_script_move_pit_state_bug();
bool replay_compat_region_enemies_first_load_bug();
bool replay_compat_itemless_lit_bomb_fuse_bug();
bool replay_compat_unequip_a_button_on_load_bug();
bool replay_compat_derived_enemy_weapon_step_bug();
bool replay_compat_dropset_reroll_rng_bug();
bool replay_compat_respawn_point_missing_dmg_conveyor_bug();
bool replay_compat_frozen_combos_tick_bug();
bool replay_compat_enemy_sideview_one_point_bug();
bool replay_compat_sideswim_exit_bottom_bug();

// Selects the zc::math mode for the current session, based on what math the
// active replay (if any) was created with. Called from replay_start,
// replay_continue, and replay_stop, so the mode tracks every replay state
// transition.
void replay_compat_setup_zc_maths();
