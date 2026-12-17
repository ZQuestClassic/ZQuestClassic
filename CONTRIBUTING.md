# Contribute to ZQuest Classic

## Overview

First, learn [how to build](./docs/building.md) the project.

ZQuest Classic uses [Allegro 5](https://github.com/liballeg/allegro5), but it began life with Allegro 4. The code base still uses Allegro 4 APIs, but uses [Allegro-Legacy](https://github.com/NewCreature/Allegro-Legacy) to utilize Allegro 5 as the backend. This allows us to run on modern systems and utilize newer Allegro 5 APIs without abandoning decades of code.

The compiled binaries require a number of resource files to be available at runtime. By default, building the project will copy those files to the correct location. They will only be copied if they do not already exist–so you can modify these files (like the various `.cfg` files) in your build directory to your liking. To completely refresh the resources file, build the `copy_resources` target (ex: `cmake --build build -t copy_resources`).

Logs are written to `allegro.log`.

## Testing

Our tests and scripts use Python and the packages listed in `pyproject.toml`. [Install uv](https://docs.astral.sh/uv/getting-started/installation/), which gets both for you, then run them with `uv run`, like the commands below:

```sh
uv run python tests/run_replay_tests.py --help
```

`uv run` keeps a virtual env (`.venv`) in line with `uv.lock`, installing what's missing before running the command. `uv sync` does just that part. If you'd rather type `python`, activate the virtual env with `source .venv/bin/activate` (and run `uv sync` yourself after `uv.lock` changes).

To add a package, run `uv add --group dev <package>` (or `--group docs` or `--group api-server`). To update the locked versions, run `uv lock --upgrade-package <package>` for one package, or `uv lock --upgrade` for all of them.

### Replays

We have hundreds of replay test files (`tests/replays/**/*.zplay`), which are text files that have recorded inputs of actual gameplay. This accounts for 100+ hours of real user gameplay. To avoid regressions, we play this input back to the game engine, and in CI make sure that every single frame is drawn as expected. See [`./docs/replays.md`](./docs/replays.md) for further detail about the replay system.

```sh
# runs a single replay test:
uv run python tests/run_replay_tests.py --filter tests/replays/classic_1st/classic_1st.zplay
# equivalent to:
uv run python tests/run_replay_tests.py --filter classic_1st.zplay
# or to run all classic_1st replays:
uv run python tests/run_replay_tests.py --filter classic_1st
```

* by default this runs against `build/Release`, but you can configure which folder to use with `--build_folder`
* by default this runs ZC in headless mode and as fast as possible; this can be configured with `--no-headless` and `--throttle_fps` (or `--show` to do both)
* limit how many frames of the replay runs like: `--frame 100`
* use `--help` to see more options

We have a local webserver for running these replays from a browser, and for visualizing how a replay fails with a compare report. See [./tests/replay_runner](./tests/replay_runner/README.md) for more.

### User uploaded replays

Users can opt into uploading replays of the quests they play. Only replays for known quests in the database are uploaded. To download them for local use, run `uv run python scripts/replay_uploads.py` (requires an auth key, ask Connor for one).

### Python test suite

Separate from the replay rests, we have a number of test files written in Python (`./tests/test_*.py`), run with [pytest](https://docs.pytest.org/).

* to run all of them: `uv run pytest`
* to run a single one: `uv run pytest tests/test_zplayer.py`
* to run a single test inside one: `uv run pytest tests/test_zeditor.py -k quick_assign`
* add `-s` to see the tests' output as they run (by default, pytest shows it only for the tests that fail)
* by default, the most recently built build folder is used. Set the `BUILD_FOLDER` environment variable to use a specific folder: `BUILD_FOLDER=build/Debug uv run pytest tests/test_zplayer.py`

Some tests validate against known good output - these are called snapshot tests. The known good output for these tests are kept in `tests/snapshots`. For example, `test_zscript.py` compiles many ZScript scripts and ensures the output of the compiler remains unchanged. If a code change modifies the output of one of these tests, you must update the snapshot results (either specifically with `uv run pytest tests/test_zscript.py --update`, or everything with `uv run python tests/update_snapshots.py`). Be sure to visually confirm the change in output is expected.

### More on testing

See [./tests/scripts/README.md](./tests/scripts/README.md) for more information about replay and ZScript tests.

## Submitting a PR

If you are unfamiliar with the GitHub PR process, read this [guide](https://docs.github.com/en/pull-requests/collaborating-with-pull-requests/proposing-changes-to-your-work-with-pull-requests/creating-a-pull-request).

PRs should be an isolated change.

Make sure the CI (GitHub Actions) continues to pass for all environments.

It's encouraged to engage in a discussion before submitting a PR - drop by [our Discord](https://discord.gg/uStAnHJhPM) or start a discussion in a GitHub issue, and we can guide you towards making an effective contribution.

## AI

Regarding the usage of AI in pull requests, please read [this doc](./docs/ai.md).
