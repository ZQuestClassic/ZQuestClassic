#pragma once

// Bugs that are fixed but not put behind a QR are often preserved in order to keep replays valid.
// These functions all return true when the bug (or the old behavior) should be present.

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
bool replay_compat_ladder_kept_during_warp_bug();
bool replay_compat_fairy_restored_nothing_bug();
bool replay_compat_lift_only_gloves_no_throw_bug();
bool replay_compat_hidden_bottom_8_pixels();
bool replay_compat_map_view_no_overhead_ffcs_bug();
bool replay_compat_scc_one_frame_delay();
bool replay_compat_stop_when_landing_no_collision_bug();
bool replay_compat_hero_screen_top_left_bug();
bool replay_compat_whole_pixel_combo_coords();
bool replay_compat_place_on_axis_region_bug();
bool replay_compat_newer_movement_partial_bug();
bool replay_compat_ffc_push_stops_early_bug();
bool replay_compat_sideview_drown_softlock_bug();
bool replay_compat_weapon_convert_type_bug();
bool replay_compat_walk_through_walls_conveyor_bug();
bool replay_compat_pitfall_attack_timer_bug();
bool replay_compat_notrigger_weapon_secret_flags_bug();
bool replay_compat_weapon_isolated_freeze_bug();
bool replay_compat_death_exstate_early_bug();
bool replay_compat_menu_scc_end_of_string_bug();
bool replay_compat_message_more_icon_not_reset();
bool replay_compat_blank_string_softlock_bug();
bool replay_compat_cave_exit_region_coords_bug();
bool replay_compat_sides_load_shared_state_bug();
bool replay_compat_wizzrobe_region_jump_bug();
bool replay_compat_moldorm_region_bounds_bug();

// Selects the zc::math mode for the current session, based on what math the
// active replay (if any) was created with. Called from replay_start,
// replay_continue, and replay_stop, so the mode tracks every replay state
// transition.
void replay_compat_setup_zc_maths();
