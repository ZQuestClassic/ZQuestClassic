Be sure to read `CONTRIBUTING.md` first.

All `*.zs` scripts in this folder are compiled and the output of the compiler is saved to `*_expected.txt` files next to each script. If the compiler output no longer matches the expected output, the tests in `test_zscript.py` will fail.

To update the expected output files, you can run `uv run pytest tests/test_zscript.py --update`, or `uv run python tests/update_snapshots.py` (which covers more than just the zscript output). Be sure to have recently compiled everything before running.

# `tests/scripts` folders

- `alucard`: these are scripts from Alucard's quests. We have replays for these quests, and we also have all the scripts. In `test_zscript.py - test_compile_and_quick_assign` these quests are recompiled and the replays are run on the newly saved qst. This prevents regressions in the ZScript compilation process - the ZASM will not be the same, but the behavior will be.
- `auto`: the auto script tests, each a script that runs and checks itself. Their replays are in `tests/replays/auto`. See "Auto script tests" below.
- `compat`: scripts in `alucard` rely on some removed behavior from older versions of `std`. That lives here.
- `errors`: all these scripts fail to compile. The errors emitted by the compiler are checked here.
- `freeform shutters`: a shutter test script
- `misc`: random scripts.
- `newbie_boss`: similar to `alucard`, these scripts are recompiled and the `newbie_boss.zplay` replay is run against the new qst.
- `playground`: these scripts are used to implement all the replays in `tests/replays/playground`. See the next section for more.
- `script_instance_vars`: tests related to `static` / `nonstatic` and script variables
- `tutorial`: the example scripts of the "Learn ZScript" pages of the docs site (`docs-www/source/zscript/learn`). Keep them simple and well commented: they are written for people new to ZScript.
- `z3`: tests related to regions

## Playground

The playground quest (`tests/replays/playground/playground.qst`) is a collection of random screens testing many different aspects of ZC. All the scripts used by `playground.qst` live in `tests/scripts/playground`. The quest file simply compiles `tests/scripts/playground/playground.zs`. There are dozens of replay tests for this quest, they live in `tests/replays/playground`. To run them all, execute this command:

> uv run python tests/run_replay_tests.py --filter playground

### Adding a playground replay test

Do this when you have a replay that requires setting up a non-trivial screen in the editor. Otherwise, an auto script test (below) is simpler.

1. (if the new replay uses zscript) add the script in `tests/scripts/playground`, and include it in `playground.zs`
2. open `playground.qst` in the editor and set up the screen
3. record the replay, move it to `tests/replays/playground`
4. in the `.zplay` file, edit the `M qst` metadata to be just `playground.qst` (not an absolute path)
5. change the version metadata to be `M version latest`
6. confirm it works as expected - `uv run python tests/run_replay_tests.py --filter playground/my_new_test.zplay --show`

## Auto script tests

If you do _not_ need a particular screen setup (or it is trivial to configure via a script), write an "auto" script test: a script that runs and checks itself, whose replay is recorded for you. They live in `tests/scripts/auto`, and their replays in `tests/replays/auto`. To run them all:

> uv run python tests/run_replay_tests.py --filter auto/

Here's an example for how to add a test called `trigger_secrets.zs`:

1. create a new script: `tests/scripts/auto/trigger_secrets.zs`
2. add `#include "auto/test_runner.zs"`
3. add a `generic` script of the same name as the file (in this example, `trigger_secrets`)
4. in the `run` method, first call `Test::Init()`
5. implement all your test logic in this `generic` script. You can go for as many frames as you like, but the script must end
6. run `uv run python tests/update_auto_script_tests.py` - this generates the auto tests quest with your script and creates the `.zplay` file for you
7. confirm it works as expected - `uv run python tests/run_replay_tests.py --filter auto/auto_trigger_secrets.zplay`
8. commit the script and the `.zplay` file (there is no quest to commit: see below)

View the `Test` namespace in `test_runner.zs` for some helper methods for asserting values are as expected. In addition, anything printed to the console will end up in the `.zplay` file, as well as a hash of every game frame. If any of those things change, the replay test will fail.

If you make any modification to the auto tests, or otherwise just want to update their replays, you can run `uv run python tests/update_auto_script_tests.py` again to automatically regenerate the quest and update the replays. Make sure to validate any updates made to the replays!

### The auto tests quest

The auto tests run in `tests/replays/auto/auto_tests.qst`, which is not checked in. It is generated (by `tests/lib/auto_tests_qst.py`) from the classic quest template, as File > New makes a new quest with its default options, with:

- the scripts in `tests/scripts/auto/auto_tests_quest.zs`: every test (through `auto/auto.zs`, also generated), and a global `Init` script that sets up the rest of what the tests need when the game starts. The tests run on DMap 5 (`Test::TestingDmap`), an overworld DMap whose map's screens are all plain floor, and there are three strings (copies of the template's one)

`run_replay_tests.py` generates it before running any auto test replay, using the build it tests. Both generated files are ignored by git. To generate it by hand:

> uv run python tests/lib/auto_tests_qst.py

Don't edit the generated quest: it is overwritten the next time it is generated. If a test needs something else from the quest, set it up in the test itself when you can (so the test says what it depends on), or else in `auto_tests_quest.zs`, then update the replays.
