# Replays

Replays are `.zplay` text files that ZC can create and play back to replay a game session. All button inputs and RNG seeds are recorded so that ZC can recreate the same playthrough frame-by-frame. [Here is a demo](https://www.youtube.com/watch?v=47sbYAa9RJk&ab_channel=ConnorClark).

This system was created primarily as a way to create automated tests. For more on that, see `tests/run_replay_tests.py`.

A new save file can be recorded by selecting the `ZC > Replay > Enable recording new saves` menu option. This will make any new save file also be recorded. You'll see an alert box telling you where the file will be saved. You can save and continue whenever without harming the recording process.

At any time, you can playback a replay in the `ZC > Replay` menu to watch it again, and can even take manual control whenever you want. This will not modify any exiting saved games. Note that you currently aren't be able to persist a save file when replaying a `.zplay` from this menu.

Later work on this system may introduce more user-facing features, such as savestates or rewinding.

## Help out development by playing quests

**A great way to contribute to ZC development** is to enable the recording feature for new games, and provide us your `.zplay` files. This process can be automated by checking the `ZC > Replay > Auto upload replays` menu option.

You don't have to finish the quest, any amount of playthroughs could be helpful. The more we have, the better coverage our testing system will have, and the fewer regressions/compatability bugs there will be!

## Technical details

Replays are implemented in `replay.cpp`.

The player emits `.zplay.result.txt` files when the replay system is active. This allows for external programs (our python test scripts) to poll the results as the program runs.

The replays tests run in CI live in `tests/replays`, and can be run like this: `uv run python tests/run_replay_tests.py --filter tests/replays/classic_1st/classic_1st.zplay`. The results are summarized in `.tmp/default/test_results.json`.

A local web app makes common usages simpler. To start, run: `uv run python tests/replay_runner/server.py`.

The `run_test_workflow.py` script can be used to run replays in CI. It can take the results of `run_replay_tests.py` to run just the set of replays that are currently failing.

The `compare_replays.py` script creates an HTML report of a baseline replay tests run and failing replay tests runs.

In CI, when replays fail, the replays are ran on a working baseline commit (the latest passing CI run of the branch the failure belongs to - `main`, a `releases/*` branch, or a PR's base branch) to collect snapshots of the frames in question. An HTML report is generated and uploaded to surge.sh, which is then pinged over to Discord.

To check that this pipeline works end to end, `tests/run_compare_selftest.py` runs one replay in CI with the `-replay-debug-corrupt-frame` zplayer flag (which makes it fail on a chosen frame) and builds a compare report for it.

### Finding where two builds play a replay differently

`scripts/replay_rng_diff.py` plays a replay with two builds (build folders or release versions) and reports the first frame where they differ, using the `-replay-rng-trace` zplayer flag: it prints the state of the default random number generator and the hero's position after every frame. With `--calls`, it then prints a stack trace for every draw from the generator in that frame (`-replay-rng-trace-calls <first>-<last>`), lined up between the two builds, which usually points right at the code that played differently:

```sh
uv run python scripts/replay_rng_diff.py path/to/replay.zplay --a ../ZQuestClassic-2.55/build/Release --b build/Release --calls
```

A random number drawn differently shows up in the very frame it happens, long before the replay fails on a screen change, a graphical difference or an rng desync.

### Music comments

Replays don't play audio, and the player normally skips music entirely when headless. A replay with the meta line `M music_comments true` instead records each change to the music the engine or a script asks for, as comments like `C 80 music stop` or `C 6521 music enhanced "file.nsf" track 0 or midi 19`. Asserting the replay then checks those requests, so a change to what music plays where (for example, from how an older quest's music settings are loaded) fails the replay.

What is recorded is the request, not what plays, since that depends on whether the music files are present. New recordings set `music_comments`. Updating a replay keeps its setting, so to cover an existing replay, add the meta line by hand and update it.

### Deferred bulk update

Some cleanups would change nearly every replay, so they wait for a change that has to update the whole corpus anyway. Every update rewrites the replays' Git LFS files and needs the uploaded replays (`scripts/replay_uploads.py`) re-baselined, so doing these on their own isn't worth it. When such an update happens, do these with it. They are marked `TODO(replays)` in the code (`grep -rn "TODO(replays)" src`):

- Comment text only:
  - `sfx_replay_comment` (zcsfx.cpp): drop the old "Player is hit" / "Player dies" sound names.
  - `trigger_secrets_for_screen_internal` (maps.cpp): remove `do_replay_comment`, and log `screen`.
- Visual only (remove the compat code):
  - `gamedata::should_show_time`: game time hidden for replay versions below 33.
  - Two draw offsets in zc_sprite.cpp, for replay versions below 37.
  - `currscr_for_passive_subscr = 0x81` for passageway warps (hero.cpp).
  - Darkroom bitmaps not cleared after scrolling during replays (hero.cpp, end of scrolling).
- Visible to scripts, so check by hand: the `crucible_quest_compat` special case for `Game->Scrolling` data (hero.cpp).
- Add `M music_comments true` to every replay (see above).

None of this needs bumping a replay's version. That would turn on every behavior change since that version, not just the one being cleaned up. Delete the code and update instead: replays keep their version and only the affected output is re-recorded.

`--update` only refuses a change when the frames that screens load on move. Any other changed comment is accepted silently. So make each item its own commit, and check it on its own by updating a scratch copy of the replays (`--root_replays_folder`): the changes should be only `g` lines for a visual item, or only the expected comments for a comment item. Then update the real replays once, from a commit where every replay passes, and commit them together.

TODO: there's a lot more to say about how it actually works. replay versions, zplay format, assert mode, snapshots, etc...

## Test coverage

- `cmake -S . -B build -G 'Ninja Multi-Config'` (can skip if already configured a ninja multi-config build)
- `cmake --build build --config Coverage -t zplayer zeditor zscript` (the auto test replays need the editor and compiler, to generate their quest)
- `uv run python tests/run_replay_tests.py --build_folder build/Coverage --replay --ci`
- `uv run bash tests/generate_coverage_report.sh`
- `open tests/.coverage/report/index.html`

The weekly report (`.github/workflows/coverage.yml`) also plays back the known good uploaded replays, each for the frames CI asserts.

Coverage reports are hosted at https://zquestclassic.github.io/ZQuestClassic/coverage and are updated automatically. The totals of every report since 2022 are in `totals.csv` in the [`data/coverage`](https://github.com/ZQuestClassic/ZQuestClassic/tree/data/coverage) branch.

The data behind the latest report is hosted next to it, for programs to use (`scripts/add_coverage_data.py` makes these, and the chart on the main page):

- [`coverage.json.gz`](https://zquestclassic.github.io/ZQuestClassic/coverage/coverage.json.gz): the hit counts of every line, branch and function (each instantiation of a template apart), in [gcovr's JSON format](https://gcovr.com/en/8.9/output/json.html)
- [`lines.json`](https://zquestclassic.github.io/ZQuestClassic/coverage/lines.json): only the hit counts of the lines, as `{file: {line number: count}}`
- [`commit.json`](https://zquestclassic.github.io/ZQuestClassic/coverage/commit.json): the commit that the line numbers are for. The generated parser files (`y.tab.cpp`, `lex.yy.cpp`) aren't in the repo, so their lines only match the build that was measured

The report is gcovr's, with changes to it in `scripts/customize_coverage_report.py` and `scripts/coverage_report/`. A function counts once in the report, but once for each instantiation of a template in `totals.csv`, as it always has.

### Which code a replay runs

A build configured with `-DWANT_REPLAY_COVERAGE=ON` (clang only, any config) can write which regions of the code a replay has run so far, at set frames and at its end: `zplayer -replay-coverage-dir <folder>` writes `<replay>.<frame>.bits` files, one bit per region. Unlike the Coverage config it keeps the build optimized, so a replay runs at about half speed. The bits are numbered as that one binary has them, so they compare only with others from the same build. This is what chooses how much of each uploaded replay CI runs - see `scripts/replay_uploads_coverage.py`.
