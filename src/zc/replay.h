#pragma once

#include "base/random.h"
#include "zc/cheats.h"
#include <filesystem>
#include <map>
#include <string>

// Records the button input state, RNG seeds, and interesting events to a .zplay file,
// and play it back while optionally asserting that everything happens the same way
// on every frame.
//
// See docs/replays.md for an overview.
//
// See tests/run_replay_tests.py for the test runner, and instructions for the CLI.

const std::string REPLAY_EXTENSION = ".zplay";

enum ReplayMode
{
    Off,
    Replay,
    Record,
    Assert,
    Update,
};

std::string replay_mode_to_string(ReplayMode mode);
std::map<std::string, std::string> replay_load_meta(std::filesystem::path path);
#ifdef ZC_FUZZ
// Parses a whole replay file, then throws the result away.
void replay_fuzz_load(std::filesystem::path path);
#endif
// Returns false if a replay file could not be loaded (missing/unreadable/malformed),
// in which case replay mode is left Off.
bool replay_start(ReplayMode mode_, std::filesystem::path path, int frame);
void replay_continue(std::filesystem::path path);
void replay_poll();
bool replay_add_snapshot_frame(std::string frames_shorthand);
void replay_peek_quit();
// True when playback should end the current session itself. See handle_session_seam.
bool replay_should_end_session();
void replay_on_init_game();
bool replay_init_game_in_new_process();
// Playback turns a quit to the desktop into a reload; this notes that the reloaded game was
// loaded in a new process when it was recorded.
void replay_on_program_exit();
void replay_on_game_saved();
void replay_peek_input();
void replay_apply_input();
void replay_do_cheats();
void replay_do_qrs(bool frame_start);
bool replay_is_assert_done();
void replay_forget_input();
void replay_stop(bool aborted = false);
void replay_quit();
void replay_save();
void replay_save(std::filesystem::path path);
// Called when the program is about to abort. Records the crash and saves the recording.
void replay_save_crash(std::string reason);

void replay_step_comment(std::string comment);
void replay_step_comment_loadscr(int screen);
// Records a request for music, if the replay has the "music_comments" meta. Records what was
// asked for rather than what plays, which depends on whether the music files are present.
// Only a change from the last request is recorded.
void replay_step_music(std::string request);
void replay_step_gfx(uint32_t gfx_hash);
void replay_step_quit(int quit_state);
void replay_step_cheat(Cheat cheat, int arg1, int arg2, std::string arg3);
void replay_step_qr(int qr, bool value);
void replay_step_meta(std::string key, std::string value);

void replay_set_meta(std::string key, std::string value);
void replay_set_meta(std::string key, int value);
void replay_set_meta_bool(std::string key, bool value);
void replay_delete_meta(std::string key);
std::string replay_get_meta_str(std::string key);
std::string replay_get_meta_str(std::string key, std::string defaultValue);
int replay_get_meta_int(std::string key);
int replay_get_meta_int(std::string key, int defaultValue);
bool replay_get_meta_bool(std::string key);
bool replay_has_meta(std::string key);

ReplayMode replay_get_mode();
int replay_get_version();
struct ZCVersionCreated
{
	bool well_formed;
	int major, minor, patch;
};
ZCVersionCreated replay_get_zc_version_created();
// Return true if replay mode is active, and the current version is between [min/max) (inclusive/exclusive).
// If `max` is -1, returns true for all versions greater than or equal to min; and when replay mode is not active.
bool replay_version_check(int min, int max = -1);
int replay_get_frame();
void replay_set_output_dir(std::filesystem::path dir);
std::filesystem::path replay_get_replay_path();
// Where to write which code regions the replay has run so far, at set frames and when it
// ends. Only a build with WANT_REPLAY_COVERAGE counts them; returns false in any other.
bool replay_set_coverage_dir(std::filesystem::path dir);
std::string replay_get_buttons_string();
bool replay_is_active();
void replay_set_debug(bool enable_debug);
bool replay_is_debug();
void replay_set_snapshot_all_frames(bool snapshot_all_frames);
bool replay_is_snapshot_all_frames();
void replay_set_sync_rng(bool enable);
bool replay_is_replaying();
bool replay_is_recording();
void replay_enable_exit_when_done();
bool replay_is_exit_when_done();
// Batch mode: when a replay finishes, instead of exiting the process, ask the host
// (via replay_batch_load_next) to load the next replay in the batch. The process only
// exits once the batch is exhausted. Used to run many replays back-to-back in one
// process, to catch global state that isn't reset between quests/games.
void replay_enable_batch_when_done();
bool replay_batch_any_failed();
// Record that a batch replay failed without producing a normal result (e.g. it could not
// be loaded), and exit the process with the batch's aggregate status.
void replay_batch_note_failure();
void replay_batch_exit();

size_t replay_register_rng(zc_randgen *rng);
void replay_set_rng_seed(zc_randgen *rng, int seed);
void replay_sync_rng();

int replay_get_mouse(int index);
void replay_set_mouse(int index, int value);

enum ReplayStateType
{
	MusicPosition = 1,
	SfxPosition,
};

int replay_get_state(ReplayStateType state_type, int fn());
