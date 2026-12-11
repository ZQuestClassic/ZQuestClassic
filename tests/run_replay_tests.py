# Install python packages:
#   python -m pip install -r requirements.txt

# For more information, see replay.h

# Before this will work, you need to install git-lfs:
#     https://git-lfs.github.com/
# You should also run:
#     git config diff.lfs.textconv cat

# Default usage runs all the replays in assert mode:
#   python tests/run_replay_tests.py
#
# If any fail, a comparison report is generated for you.

# To create a new replay test, run:
#    ./zplayer -record path_to_file.zplay -test path_to_game.qst dmap screen
#
# When done recording, just do Quit from the system menu.

# To run a specific test, run:
#   python tests/run_replay_tests.py --filter classic_1st.zplay
#
# Add `--frame <frame #>` to run the test only up to the specified frame.
# Instead of the command line, you can also use the ZC > Replay menu.

# To run just the tests containing a substring, run:
#   python tests/run_replay_tests.py --filter playground
#
# The auto tests quest isn't checked in: it is generated with the build being tested
# before any replay that uses it runs. See tests/lib/auto_tests_qst.py.
#
# Add `--frame <frame #>` to run the test only up to the specified frame.
# Instead of the command line, you can also use the ZC > Replay menu.

# To update an existing replay test, run:
#   python tests/run_replay_tests.py --filter test.zplay --update
#
# This will accept any new changes and write the new replay file to disk.
# This is mostly likely only needed for when new calls to `replay_step_comment`
# are added. For anything more involved, see the next example.
# IMPORTANT: make sure you closely watch the new replay test. Ensure it still works!

# To update an existing replay test for a single screen, run:
#   python tests/run_replay_tests.py --filter test.zplay --update --frame 123
#
# To determine the frame number, find the `scr=` comment for the portion of the replay
# you want to re-record. Whatever its frame number is (the number after 'C'), add one
# and use that as the frame argument.

import argparse
import atexit
import os
import platform
import random
import shlex
import shutil
import subprocess
import sys
import threading
import time

from argparse import ArgumentTypeError
from pathlib import Path

import cutie

from common import get_recent_release_tag, get_release_platform
from compare_replays import (
    collect_many_test_results_from_ci,
    collect_many_test_results_from_dir,
    create_compare_report,
    start_webserver,
)
from lib import auto_tests_qst
from lib.replay_helpers import read_replay_meta
from replays import (
    Replay,
    ReplayTestResults,
    RunReplayTestsProgress,
    RunResult,
    apply_test_filter,
    configure_estimate_multiplier,
    estimate_fps,
    get_shards,
    group_arg,
    load_replays,
    make_replay_batches,
    run_replay_batches,
    run_replays,
)
from run_test_workflow import (
    collect_baseline_from_test_results,
    get_args_for_collect_baseline_from_test_results,
)

script_dir = Path(os.path.dirname(os.path.realpath(__file__)))
root_dir = script_dir.parent
replays_dir = script_dir / 'replays'
is_ci = 'CI' in os.environ
is_agent = 'CLAUDE' in os.environ or 'AGENT' in os.environ

sys.path.append(str((root_dir / 'scripts').absolute()))
import archives

from github_helpers import GitHub, infer_gha_platform


def dir_path(path):
    if not os.path.isfile(path) and (os.path.isdir(path) or not os.path.exists(path)):
        return Path(path)
    else:
        raise ArgumentTypeError(f'{path} is not a valid directory')


ASSERT_FAILED_EXIT_CODE = 120

if os.name == 'nt':
    sys.stdout.reconfigure(encoding='utf-8')

# fromfile_prefix_chars lets callers pass "@some/file.txt" (one argument per
# line) instead of spelling every argument out. Necessary when running hundreds
# of replays by path: Windows caps a command line at ~32k characters.
parser = argparse.ArgumentParser(fromfile_prefix_chars='@')
parser.add_argument(
    '--build_folder',
    type=dir_path,
    default='build/Release',
    help='The folder containing the exe files',
    metavar='DIRECTORY',
)
parser.add_argument(
    '--build_type',
    default=os.environ.get('BUILD_TYPE', 'Release'),
    help='How to treat the build, for purposes of timeouts and duration estimates',
)
parser.add_argument(
    '--test_results_folder',
    type=dir_path,
    help='Where to save the replay test artifacts. By default, somewhere in .tmp',
)
parser.add_argument(
    '--filter',
    action='append',
    metavar='FILEPATH',
    help='Specify a file to run, instead of running all. Can be supplied multiple times.',
)
parser.add_argument(
    '--max_duration',
    action='append',
    metavar='SECONDS',
    help='The maximum time, in seconds, the replay will test for.',
)
parser.add_argument(
    '--throttle_fps', action='store_true', help='Supply this to cap the replay\'s FPS'
)
parser.add_argument(
    '--retries',
    type=int,
    default=0,
    help='The number of retries (default 0) to give each replay',
)
parser.add_argument(
    '-c',
    '--concurrency',
    type=int,
    help='How many replays to run concurrently. If not value not provided, will be set based on the number of available CPU cores (unless --show or --no-headless is used, in which case the value will be set to 1).',
)
parser.add_argument(
    '--jit',
    action=argparse.BooleanOptionalAction,
    default=True,
    help='Enables JIT compilation',
)
parser.add_argument(
    '--optimize-zasm',
    action=argparse.BooleanOptionalAction,
    default=True,
    help='Enables the ZASM optimizer',
)
parser.add_argument(
    '--debugger',
    action=argparse.BooleanOptionalAction,
    default=is_ci,
    help='Run in debugger (uses lldb). With --retries, only the retries use it; without, only the re-run of a replay that crashed',
)
parser.add_argument(
    '--headless',
    action=argparse.BooleanOptionalAction,
    default=True,
    help='Run without display or sound',
)
parser.add_argument(
    '--show',
    action=argparse.BooleanOptionalAction,
    default=False,
    help='Alias for --no-headless and --throttle_fps',
)
parser.add_argument('--emoji', action=argparse.BooleanOptionalAction, default=True)
parser.add_argument(
    '--no_console', action='store_true', help='Prevent the debug console from opening'
)
parser.add_argument(
    '--baseline_version',
    help='The ZC version to use for generating the baseline for the compare report',
)
parser.add_argument(
    '--no_report_on_failure',
    action='store_true',
    help='Do not prompt to create compare report',
)
parser.add_argument('--not_interactive', action='store_true', default=is_agent or is_ci)
parser.add_argument('--extra_args')
parser.add_argument(
    '--batch',
    dest='batch',
    action='store_true',
    help='Run replays back-to-back in shared processes (grouped/ordered by --seed) instead '
    'of one process per replay. Surfaces global state not reset between quests/games as '
    'desyncs.',
)
parser.add_argument(
    '--seed',
    type=int,
    default=None,
    help='Seed for --batch shuffling and ordering. Random (and printed) if omitted.',
)
parser.add_argument(
    '--batch-size',
    dest='batch_size',
    type=int,
    default=8,
    help='Max replays per in-process batch (default 8).',
)
parser.add_argument(
    '--replay-batch',
    dest='replay_batch',
    metavar='BATCH',
    help='Run exactly the replays listed in this file (one "<path> [frame]" per line, in '
    'order) as a single in-process batch. Useful for re-running a saved failing batch '
    '(failing_batch_NN.txt).',
)
parser.add_argument(
    '--for_dev_server', action=argparse.BooleanOptionalAction, default=False
)
parser.add_argument(
    '--reuse_auto_tests_qst',
    action='store_true',
    help='Play the existing tests/replays/playground/auto_tests.qst as is, instead of '
    'generating it with this build. For a baseline run with another build, which must '
    'play the same quest as the run it is compared against.',
)


mode_group = parser.add_argument_group('Mode', 'The playback mode')
exclgroup = mode_group.add_mutually_exclusive_group()

exclgroup.add_argument(
    '--replay',
    action='store_true',
    help='Play back the replay, without updating or asserting.',
)
exclgroup.add_argument(
    '--update',
    action='store_true',
    help='Update the replays, accepting any graphical changes (unless --frame is also set, see comment at top of run_replay_tests.py).',
)
exclgroup.add_argument(
    '--assert',
    dest='assertmode',
    action='store_true',
    help='Play back the replays in assert mode. This is the default behavior if no mode is specified.',
)

int_group = parser.add_argument_group(
    'Internal', 'Use these only if you know what they do.'
)

int_group.add_argument('--snapshot', action='append')
int_group.add_argument('--frame', action='append')
int_group.add_argument('--ci', nargs='?', help='Special arg meant for CI behaviors')
int_group.add_argument('--shard')
int_group.add_argument('--print_shards', action='store_true')
int_group.add_argument('--prune_test_results', action='store_true')

parser.add_argument(
    'replays',
    nargs='*',
    help='If provided, will only run these replays rather than those in tests/replays',
)
parser.add_argument(
    '--root_replays_folder',
    type=dir_path,
    help='Run all *.zplay replays found under this folder (recursively), unless `replays` positional args are given. Replay run names are made by taking the relative path to this folder.',
)

args = parser.parse_args()

if args.show:
    args.headless = False
    args.throttle_fps = True


def parse_batch_file(path):
    """Parse a -replay-batch style batch file: one '<path> [frame]' per line, in order;
    '#' comments and blank lines ignored. Returns [(Path, Optional[int])]."""
    entries = []
    for line in Path(path).read_text().splitlines():
        line = line.strip()
        if not line or line.startswith('#'):
            continue
        parts = line.rsplit(' ', 1)
        if len(parts) == 2 and parts[1].isdigit():
            entries.append((Path(parts[0]), int(parts[1])))
        else:
            entries.append((Path(line), None))
    return entries


# Per-replay frame limits, when running an explicit batch file.
batch_file_frames = {}

if args.replay_batch:
    tests = []
    for path, frame in parse_batch_file(args.replay_batch):
        tests.append(path)
        if frame is not None:
            batch_file_frames[path.resolve()] = frame
elif args.replays:
    tests = [Path(x) for x in args.replays]
    if args.root_replays_folder:
        replays_dir = args.root_replays_folder
    elif len(tests) > 1:
        replays_dir = Path(os.path.commonpath(tests))
    else:
        replays_dir = tests[0].parent
elif args.root_replays_folder:
    replays_dir = args.root_replays_folder
    tests = list(replays_dir.rglob('*.zplay'))
else:
    tests = list(replays_dir.rglob('*.zplay'))

mode = 'assert'
if args.update:
    mode = 'update'
    if args.frame:
        args.headless = False
elif args.replay:
    mode = 'replay'
else:
    args.assertmode = True  # default true, not handled by argparse

if args.ci and '_' in args.ci:
    runs_on, arch = args.ci.split('_')
else:
    runs_on, arch = infer_gha_platform()


class ReplayTimeoutException(Exception):
    pass


def get_arg_for_replay(replay_file, grouped_arg, is_int=False):
    arg_by_replay, default_arg = grouped_arg
    if replay_file in arg_by_replay:
        result = arg_by_replay[replay_file]
    else:
        result = default_arg

    if is_int and result != None:
        return int(result)
    return result


last_progress_str = None


def print_progress_str(s: str):
    global last_progress_str

    if not sys.stdout.isatty():
        return

    clear_progress_str()
    print(s, end='', flush=True)
    last_progress_str = s


def clear_progress_str():
    global last_progress_str

    if not sys.stdout.isatty():
        return
    if last_progress_str:
        print('\b' * len(last_progress_str), end='', flush=True)
        print(' ' * len(last_progress_str), end='', flush=True)
        print('\b' * len(last_progress_str), end='', flush=True)
        last_progress_str = None


is_mac_ci = args.ci and 'mac' in args.ci
is_linux_ci = args.ci and 'ubuntu' in args.ci
is_web = bool(list(args.build_folder.glob('**/play/index.html')))
if is_web and args.update:
    raise Exception('--update currently not supported for web build')
is_coverage = args.build_folder.name == 'Coverage' or args.build_type == 'Coverage'
is_asan = args.build_folder.name == 'Asan' or args.build_type == 'Asan'
if args.test_results_folder:
    test_results_dir = args.test_results_folder.absolute()
else:
    # Claim the folder with mkdir, so runs started in the same second don't share one.
    timestamp = int(time.time())
    (root_dir / '.tmp/test_results').mkdir(parents=True, exist_ok=True)
    suffix = 0
    while True:
        name = f'{timestamp}-{suffix}' if suffix else str(timestamp)
        test_results_dir = root_dir / '.tmp/test_results' / name
        try:
            test_results_dir.mkdir()
            break
        except FileExistsError:
            suffix += 1
test_results_path = test_results_dir / 'test_results.json'
grouped_max_duration_arg = group_arg(args.max_duration, tests, replays_dir)
grouped_snapshot_arg = group_arg(args.snapshot, tests, replays_dir, allow_concat=True)
grouped_frame_arg = group_arg(args.frame, tests, replays_dir)

if args.concurrency:
    concurrency = args.concurrency
else:
    if not args.headless and not is_ci:
        concurrency = 1
    elif is_ci:
        concurrency = os.cpu_count()
    else:
        concurrency = max(1, os.cpu_count() - 4)
    print(f'found {os.cpu_count()} cpus, setting concurrency to {concurrency}')

# TODO: move to replays.py
if is_web:
    print('starting webserver')
    webserver_p = subprocess.Popen(
        [
            'node',
            root_dir / 'scripts/webserver.mjs',
            args.build_folder / 'packages/web',
        ],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
    )
    while webserver_p.poll() == None:
        if 'Server running' in webserver_p.stdout.readline():
            break
    if webserver_p.poll() is not None:
        raise Exception(f'Could not start webserver: {webserver_p.stderr.read()}')
    print('webserver started')


if args.filter:
    filtered_tests = set()
    for filter in args.filter:
        some_tests = apply_test_filter(tests, replays_dir, filter)
        if not some_tests:
            raise Exception(f'bad filter: {filter}')
        filtered_tests.update(some_tests)
    tests = list(filtered_tests)

skip_tests = [
    # TODO: regression from `30ebe53 fix: passive (non-button) items not respecting "Usable as a Bunny" flag`
    'nargads_trail_crystal_crusades_11_of_24.zplay',
    'nargads_trail_crystal_crusades_19_of_24.zplay',
    'nargads_trail_crystal_crusades_20_of_24.zplay',
    # TODO: fails on Windows. Haven't investigated.
    'terror_of_necromancy_demo6_06_of_54.zplay',
]
if platform.system() == 'Windows' and mode == 'update':
    # See _is_known_failure_test
    skip_tests.append('terror_of_necromancy_demo5_2_of_5.zplay')
    skip_tests.append('the_deep/the_deep_4_of_6.zplay')
# TODO: weird failures in CI starting in https://github.com/ZQuestClassic/ZQuestClassic/pull/1137
if is_web:
    skip_tests.append('garbage_collection.zplay')
# When re-running an explicit batch file, run exactly what's listed.
if not args.replay_batch:
    tests = [t for t in tests if t.name not in skip_tests]

if args.shard:
    shard_index, num_shards = (int(s) for s in args.shard.split('/'))
    if shard_index > num_shards or shard_index <= 0 or num_shards <= 0:
        raise ValueError('invalid --shard')


def time_format(ms: int):
    if ms is not None:
        seconds = int(ms / 1000)
        m = seconds // 60
        s = seconds % 60
        if m > 0:
            return '{}m {:02d}s'.format(m, s)
        elif s >= 0:
            return '{}s'.format(s)
    return '-'


estimated_durations = {}
configure_estimate_multiplier(args.build_folder, args.build_type)
replays = load_replays(tests, replays_dir)

# When re-running a saved batch file, honor its per-replay frame limits.
for replay in replays:
    if replay.path in batch_file_frames:
        replay.frame_arg = batch_file_frames[replay.path]

for replay in replays:
    frames = replay.frames_limited()
    frame_arg = get_arg_for_replay(replay.path, grouped_frame_arg, is_int=True)
    if frame_arg and frame_arg < replay.frames:
        frames = replay.frame_arg = frame_arg

    fps = estimate_fps(replay)
    estimated_duration = frames / fps
    max_duration_arg = get_arg_for_replay(
        replay.path, grouped_max_duration_arg, is_int=True
    )
    if max_duration_arg and estimated_duration > max_duration_arg:
        estimated_duration = max_duration_arg
        replay.frame_arg = fps * max_duration_arg
    estimated_durations[replay.name] = estimated_duration

    snapshot_arg = get_arg_for_replay(replay.path, grouped_snapshot_arg)
    if snapshot_arg:
        replay.snapshot_arg = snapshot_arg

# Preserve the batch file's order when re-running an explicit batch; otherwise sort by
# estimated duration for better packing.
if not args.replay_batch:
    replays.sort(key=lambda replay: -estimated_durations[replay.name])


if args.shard and args.print_shards:
    ss = 1
    format_template = "{: <5} {: <10} {: <20}"
    print(format_template.format('shard', 'dur (s)', 'replays'), '\n')
    for shard in get_shards(replays, estimated_durations, num_shards):
        total_duration = sum(estimated_durations[replay.name] for replay in shard)
        row = [
            str(ss),
            str(round(total_duration)),
            ' '.join(test.name for test in shard),
        ]
        print(format_template.format(*row))
        ss += 1

if args.shard:
    replays = get_shards(replays, estimated_durations, num_shards)[shard_index - 1]
    if not replays:
        print('nothing to run for this shard')
        exit(0)


def frames_to_time(frames: int) -> str:
    minutes = frames / 60 / 60
    if minutes <= 60:
        return f'{minutes:.1f} minutes'

    hours = minutes / 60
    if hours <= 100:
        return f'{hours:.1f} hours'

    days = hours / 24
    return f'{days:.2f} days'


total_frames = sum(r.frames for r in replays)
total_frames_gameplay_time = frames_to_time(total_frames)
total_frames_limited = sum(r.frames_limited() for r in replays)
frames_limited_ratio = total_frames_limited / total_frames if total_frames else 0

print(f'\nframes: {total_frames} ({total_frames_gameplay_time})')
if frames_limited_ratio < 1:
    print(f'frames limited: {frames_limited_ratio * 100:.2f}%')

if args.print_shards:
    exit(0)


def prompt_for_gh_auth():
    print('Select the GitHub repo:')
    repos = ['ZQuestClassic/ZQuestClassic', 'connorjclark/ZeldaClassic']
    selected_index = cutie.select(repos)
    print()
    repo = repos[selected_index]

    default_env_var = ['GH_PAT', 'GH_PAT_connorjclark'][selected_index]
    if default_env_var in os.environ:
        token = os.environ[default_env_var]
    else:
        print(f'Default environment variable for token (${default_env_var}) not set')
        print(
            'Note: you can create a token here: https://github.com/settings/personal-access-tokens/new'
        )
        print(
            'Necessary permissions are: Actions (read and write), Contents (read and write), Metadata (read)'
        )
        token = input('Enter a GitHub PAT token: ').strip()
        print()

    return GitHub(token), repo


def upstream_fetched_recently(max_age_hours: float) -> bool:
    try:
        git_dir = Path(
            subprocess.check_output(
                ['git', 'rev-parse', '--git-common-dir'],
                cwd=root_dir,
                encoding='utf-8',
            ).strip()
        )
        if not git_dir.is_absolute():
            git_dir = root_dir / git_dir
        fetch_head = git_dir / 'FETCH_HEAD'
        age_seconds = time.time() - fetch_head.stat().st_mtime
        return age_seconds < max_age_hours * 3600
    except Exception:
        return False


def fetch_upstream_tags(timeout_seconds: float = 10):
    """Refresh local tags from upstream, so the latest nightly is visible.

    Only the local tags are read afterwards, so this is a best-effort freshness
    step: it is skipped when a fetch happened recently, and it gives up quietly
    when offline or slow.
    """
    if upstream_fetched_recently(max_age_hours=6):
        return

    env = dict(os.environ, GIT_TERMINAL_PROMPT='0')
    try:
        subprocess.run(
            ['git', 'fetch', '--quiet', 'upstream'],
            cwd=root_dir,
            env=env,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            timeout=timeout_seconds,
        )
    except (subprocess.TimeoutExpired, OSError):
        pass


def start_fetch_upstream_tags() -> threading.Thread:
    # Runs while the user answers the prompts, so the wait is hidden.
    thread = threading.Thread(target=fetch_upstream_tags, daemon=True)
    thread.start()
    return thread


def start_prefetch_build(tag: str, release_platform: str) -> threading.Thread:
    # Downloads the build the user is most likely to pick while they read the
    # menu. Quiet, so nothing is printed over the menu; the foreground
    # download afterwards reports any error. Daemon is safe because an
    # extraction is only moved into the archives folder once complete.
    def prefetch():
        try:
            archives.download(tag, release_platform, quiet=True)
        except Exception:
            pass

    thread = threading.Thread(target=prefetch, daemon=True)
    thread.start()
    return thread


def prompt_to_create_compare_report(failing_test_results_list: list[ReplayTestResults]):
    # Started before the first prompt, so it's usually done by the time the
    # tags are needed.
    fetch_thread = start_fetch_upstream_tags()

    if not cutie.prompt_yes_or_no(
        'Would you like to generate a compare report?', default_is_yes=True
    ):
        return
    print()

    # TODO: support filtering the failing tests
    # runs = [r for r in test_results.runs[-1] if not r.success]
    # print('Select the tests to generate a report for (to use all, just press Enter)')
    # selected_test_indices = cutie.select_multiple([r.name for r in runs],
    #                                               ticked_indices=list(range(0, len(runs))))
    # runs = [r for r in runs if runs.index(r) in selected_test_indices]
    # print(selected_test_names)

    test_runs = []
    selected_index = None

    if args.baseline_version:
        selected_index = 1
    else:
        print('How should we get the baseline run?')
        selected_index = cutie.select(
            [
                'Collect from disk',
                'Run locally',
                'Run new job in GitHub Actions (requires token)',
                'Collect from finished job in GitHub Actions (requires token)',
            ]
        )
        print()

    local_baseline_dir = root_dir / '.tmp/local-baseline'

    if selected_index == 0:
        gha_cache_dir = root_dir / 'tests/.gha-cache-dir'
        options = []
        if local_baseline_dir.exists():
            options.append(local_baseline_dir)
        options.extend(gha_cache_dir.glob('*'))
        options.sort(key=os.path.getmtime, reverse=True)
        print('Select a folder to use for the baseline:')
        selected_index = cutie.select([p.relative_to(root_dir) for p in options])
        print()
        test_runs.extend(collect_many_test_results_from_dir(options[selected_index]))
    elif selected_index == 1:
        release_platform = get_release_platform()

        if args.baseline_version:
            tag = args.baseline_version
            print(f'using baseline version: {tag}\n')
        else:
            # Wait for the fetch started before the first prompt, so the tag
            # lookups below see the latest nightly.
            fetch_thread.join()

            most_recent_nightly = get_recent_release_tag(
                ['--match', '*.*.*-nightly*', '--match', '*.*.*-prerelease*']
            )
            prefetch_thread = start_prefetch_build(
                most_recent_nightly, release_platform
            )
            try:
                # Only releases are wanted (listing the test builds too would
                # need a network call).
                most_recent_stable = archives.get_revisions(
                    release_platform, '2.55', include_test_builds=False
                )[-1].tag
            except Exception as e:
                print('error finding latest stable version, using 2.55.14 instead')
                print(e)
                most_recent_stable = '2.55.14'

            choices = [
                (f'Most recent nightly ({most_recent_nightly})', most_recent_nightly),
                (f'Most recent stable ({most_recent_stable})', most_recent_stable),
            ]

            # Revisions come back oldest-first, so the release following a given
            # version sits at the next index. Computed lazily and reused.
            release_tags: list[str] | None = None

            def next_release_tag(version: str) -> str:
                nonlocal release_tags
                if release_tags is None:
                    release_tags = [
                        r.tag
                        for r in archives.get_revisions(
                            release_platform, 'main', include_test_builds=False
                        )
                    ]
                if version in release_tags:
                    i = release_tags.index(version)
                    if i + 1 < len(release_tags):
                        return release_tags[i + 1]
                return version

            failed_replay_zc_versions = set()
            for test_result in failing_test_results_list:
                for run in test_result.runs[-1]:
                    if run.success:
                        continue

                    meta = read_replay_meta(Path(run.path))
                    zc_version = meta.get('zc_version_updated') or meta.get(
                        'zc_version_created'
                    )
                    if not zc_version:
                        continue

                    if '.local' in zc_version:
                        # e.g. 3.0.0-prerelease.195+2026-06-18.local: drop the
                        # local suffix, then map to the next official release.
                        zc_version = next_release_tag(zc_version.replace('.local', ''))

                    if zc_version in failed_replay_zc_versions:
                        continue

                    choices.append(
                        (f'Failed replay ZC version ({zc_version})', zc_version)
                    )
                    failed_replay_zc_versions.add(zc_version)

            print('Select a release build to use: ')
            selected_index = cutie.select([c[0] for c in choices])
            print()
            tag = choices[selected_index][1]
            if tag == most_recent_nightly and prefetch_thread.is_alive():
                print(f'waiting for download of {tag}...')
                prefetch_thread.join()

        build_dir = archives.download(tag, release_platform)
        if release_platform == 'mac':
            zc_app_path = next(build_dir.glob('*.app'))
            build_dir = zc_app_path / 'Contents/Resources'

        if local_baseline_dir.exists():
            shutil.rmtree(local_baseline_dir)
        command_args = [
            sys.executable,
            str(root_dir / 'tests/run_replay_tests.py'),
            '--replay',
            '--build_folder',
            str(build_dir),
            '--test_results_folder',
            str(local_baseline_dir),
            '--root_replays_folder',
            str(replays_dir),
            '--retries=2',
            # Play the same auto tests quest as the failing run, not one compiled by
            # the baseline build.
            '--reuse_auto_tests_qst',
            *get_args_for_collect_baseline_from_test_results([test_results_path]),
        ]
        if not args.jit:
            command_args.append('--no-jit')
        if args.no_console:
            command_args.append('--no_console')
        print(f'Collecting baseline locally: {shlex.join(command_args)}')
        subprocess.check_call(command_args)
        test_runs.extend(collect_many_test_results_from_dir(local_baseline_dir))
    elif selected_index == 2:
        gh, repo = prompt_for_gh_auth()
        baseline_run_id = collect_baseline_from_test_results(
            gh, repo, '', [test_results_path]
        )
        print(f'GitHub Actions job is done, the workflow run id is: {baseline_run_id}')
        test_runs.extend(collect_many_test_results_from_ci(gh, repo, baseline_run_id))
        print(
            'Note: now that you\'ve done this, this will be the first ".gha-cache-dir" option listed in the "Collect from disk" option'
        )
    elif selected_index == 3:
        gh, repo = prompt_for_gh_auth()
        baseline_run_id = cutie.get_number(
            'Enter a workflow run id: ', allow_float=False
        )
        test_runs.extend(collect_many_test_results_from_ci(gh, repo, baseline_run_id))

    test_runs.extend(failing_test_results_list)

    create_compare_report(test_runs)
    start_webserver()


if test_results_dir.exists() and next(
    test_results_dir.rglob('test_results.json'), None
):
    test_results_path = next(test_results_dir.rglob('test_results.json'))
    print('found existing test results at provided path')
    if is_ci:
        print('this is unexpected')
        exit(1)
    many_test_results = collect_many_test_results_from_dir(test_results_dir)
    prompt_to_create_compare_report(many_test_results)
    exit(0)


def on_exit():
    import curses

    curses.endwin()


class ProgressDisplay:
    def __init__(self, replays: list[Replay], use_curses: bool, emoji: bool):
        self.use_curses = use_curses
        self.emoji = emoji
        self.replay_log_names = {r.name: self.get_replay_log_name(r) for r in replays}
        self.longest_log_name_len = max(len(n) for n in self.replay_log_names.values())
        if use_curses:
            import curses

            self.curses = curses

            self.scr = curses.initscr()
            curses.start_color()
            curses.use_default_colors()
            curses.init_pair(1, curses.COLOR_RED, -1)
            curses.init_pair(2, curses.COLOR_GREEN, -1)
            curses.init_pair(3, curses.COLOR_YELLOW, -1)
            atexit.register(on_exit)

            self.anim_clock = 0

    def __del__(self):
        if self.use_curses:
            self.scr.clear()
            self.curses.endwin()
            atexit.unregister(on_exit)
        else:
            clear_progress_str()

    def get_replay_log_name(self, replay: Replay):
        name = replay.name
        frames = replay.frames
        frames_limited = replay.frames_limited()
        if frames_limited is not None and frames_limited != frames:
            percent = 100 * frames_limited / frames
            return f'{name} ({percent:4.1f}%)'
        return name

    def get_status_msg(self, result: RunResult, finished: bool):
        if finished:
            if self.emoji:
                symbol = '✅' if result.success else '❌'
            else:
                # Can't figure out how to enable UTF-8 for VS output log.
                if args.emoji:
                    symbol = '✔' if result.success else '𐳼'
                else:
                    # Not even the above check/x work in any Windows terminal, so use plaintext
                    # if explictly opted out of emoji.
                    symbol = 'PASS' if result.success else 'FAIL'
            color = 2 if result.success else 1
        else:
            symbol = '◐◓◑◒'[self.anim_clock % 4] if args.emoji else 'WAIT'
            color = 3

        name = self.replay_log_names[result.name].ljust(
            self.longest_log_name_len + 1, ' '
        )
        parts = [name]

        if result.frame:
            parts.append(time_format(result.duration).rjust(7, ' '))
            if result.fps != None:
                parts.append(f'{result.fps} fps  '.rjust(11, ' '))
            if not finished:
                last_frame = result.frame
                num_frames = result.num_frames
                parts.append(f'{last_frame} / {num_frames}')

        if result.failing_frame != None:
            parts.append(f'failure on frame {result.failing_frame}')

        if result.exceptions:
            parts.append(' | '.join(result.exceptions))

        return (symbol, color, ' '.join(parts))

    def on_update(self, progress: RunReplayTestsProgress):
        if not self.use_curses:
            for name, status in progress.status.items():
                if status == 'finish':
                    result = next(r for r in progress.results if r.name == name)
                    symbol, _, text = self.get_status_msg(result, True)
                    clear_progress_str()
                    print(f'{symbol} {text}')
            print_progress_str(progress.summary)
            return

        import curses

        # Drawn once per update: sleeping here to animate would stall the scheduler,
        # which calls this on every tick.
        scr = self.scr
        rows, cols = curses.LINES, curses.COLS
        lines = []
        for result in progress.active:
            line = self.get_status_msg(result, False)
            lines.append(line)
            if len(lines) > rows - 1:
                break
        for result in progress.results:
            if not result.success:
                line = self.get_status_msg(result, True)
                lines.append(line)
            if len(lines) > rows - 1:
                break
        for result in progress.results:
            if result.success:
                line = self.get_status_msg(result, True)
                lines.append(line)
            if len(lines) > rows - 1:
                break
        for replay in progress.pending:
            lines.append(('…', 3, self.replay_log_names[replay.name]))
            if len(lines) > rows - 1:
                break

        rows, cols = scr.getmaxyx()
        lines = lines[: rows - 1]

        scr.erase()
        if rows >= 1 and rows < 3 and cols < 40 and cols >= 15:
            scr.addstr(0, 0, 'term too small')
        elif rows >= 3 and cols >= 40:
            for i, msg in enumerate(lines):
                symbol, color, text = msg
                scr.addstr(i, 0, symbol, curses.color_pair(color))
                scr.addstr(i, len(symbol), ' ' + text)
            scr.addstr(len(lines), 0, progress.summary[: cols - 1])
        scr.refresh()

        self.anim_clock += 1


def should_consider_failure(run: RunResult):
    if not run.success:
        return True

    # Currently there are failing exit codes when otherwise everything succeeded.
    # Maybe bad code in program termination? For now, ignore (unless under Asan where
    # we specifically care about the exit code).
    if is_asan and run.exit_code != 0:
        return True

    return False


extra_args = [
    *(args.extra_args.split(' ') if args.extra_args else []),
    '-v1' if args.throttle_fps else '-v0',
]
if args.no_console:
    extra_args.append('-no_console')
# Allegro seems to be using free'd memory when shutting down the sound system.
# For now, just disable sound in CI or when using Asan/Coverage.
if args.headless and (is_asan or is_coverage or is_ci or mode == 'assert'):
    extra_args.append('-s')
# CI has issues with `install_sound`.
elif not args.headless and (is_mac_ci or is_linux_ci):
    extra_args.append('-s')

interactive = not args.not_interactive
print_emoji = args.emoji
use_curses = False
if sys.stdout.isatty() and not is_ci and interactive:
    try:
        import curses

        use_curses = True
        # TODO: I can't figured out how to use emoji w/ curses.
        print_emoji = False
    except:
        # TODO add to requirements.txt
        if platform.system() == 'Windows':
            print(
                'for a better experience, install the "windows-curses" package via pip'
            )
# Cap the duration in CI, in case it somehow never ends.
# Only now, so --print_shards and re-opening old results don't need zeditor.
if any(auto_tests_qst.uses_quest(r.path, r.meta['qst']) for r in replays):
    try:
        auto_tests_qst.ensure(args.build_folder, reuse=args.reuse_auto_tests_qst)
    except:
        if is_web:
            webserver_p.kill()
        raise

timeout = is_ci
# ...but not for Coverage/Asan, which is unpredictably slow.
if is_coverage or is_asan:
    timeout = False

# in-process batch mode covers both seeded batching and re-running an explicit batch file.
batch_mode = args.batch or bool(args.replay_batch)

# Resolve the seed and print the batch-mode intro BEFORE creating the ProgressDisplay:
# curses.initscr() puts the terminal in raw mode, where later print()s render staircased.
batch_seed = None
explicit_batches = None
if args.replay_batch:
    explicit_batches = [replays]
    print(f'replay batch: {args.replay_batch} ' f'({len(replays)} replays, in order)')
elif args.batch:
    batch_seed = args.seed if args.seed is not None else random.randrange(1_000_000)
    num_batches = len(make_replay_batches(replays, batch_seed, args.batch_size))
    print(f'in-process batch mode: seed={batch_seed}')
    print(
        f'running {len(replays)} replays in {num_batches} batches '
        f'(batch size {args.batch_size}, concurrency {concurrency})'
    )
    print(
        f'(reproduce with: --batch --seed {batch_seed} --batch-size {args.batch_size})'
    )

display = ProgressDisplay(replays, use_curses, print_emoji)


def on_update(progress: RunReplayTestsProgress):
    if args.for_dev_server:
        test_results = progress.all_results
        pending_results = [
            RunResult(
                str(t.path.relative_to(replays_dir)),
                '',
                str(t),
                qst_title=t.qst_title(),
            )
            for t in progress.pending
        ]
        test_results.runs.append(progress.active + pending_results + progress.results)
        test_results_path.write_text(test_results.to_json())
        test_results.runs.pop()

    display.on_update(progress)


if batch_mode:
    test_results = run_replay_batches(
        replays,
        mode=mode,
        runs_on=runs_on,
        arch=arch,
        build_folder=args.build_folder,
        test_results_dir=test_results_dir,
        extra_args=extra_args,
        seed=batch_seed if batch_seed is not None else 0,
        batch_size=args.batch_size,
        headless=args.headless,
        jit=args.jit,
        optimize_zasm=args.optimize_zasm,
        concurrency=concurrency,
        timeout=timeout,
        on_update=on_update,
        explicit_batches=explicit_batches,
    )
else:
    test_results = run_replays(
        replays,
        mode=mode,
        runs_on=runs_on,
        arch=arch,
        build_folder=args.build_folder,
        test_results_dir=test_results_dir,
        extra_args=extra_args,
        debugger=args.debugger,
        headless=args.headless,
        jit=args.jit,
        optimize_zasm=args.optimize_zasm,
        concurrency=concurrency,
        prune_test_results=args.prune_test_results,
        timeout=timeout,
        retries=args.retries,
        on_update=on_update,
    )
del display

print(f'test results: {test_results_dir}')

for result in test_results.runs[-1]:
    run_dir = test_results_dir / result.directory

    # Only print on failure and last attempt.
    if not result.success or result.exceptions:
        print(f'failure: {result.path}')

        if result.exceptions:
            title = 'EXCEPTIONS'
            length = len(title) * 2
            print()
            print('=' * length)
            print(title.center(length, '='))
            print('=' * length)
            print()
            for exception in result.exceptions:
                print(exception)

        def print_nicely(title: str, path: Path):
            if not path.exists():
                return

            title = f' {title} '
            length = len(title) * 2
            print()
            print('=' * length)
            print(title.center(length, '='))
            print('=' * length)
            print()
            # Print just the last few lines.
            num_lines = 50
            lines = path.read_bytes().splitlines(keepends=True)
            if len(lines) > num_lines:
                sys.stdout.buffer.write(b'[...]\n')
            sys.stdout.buffer.write(b''.join(lines[-num_lines:]))

        print_nicely('STDERR', run_dir / 'stderr.txt')
        print_nicely('STDOUT', run_dir / 'stdout.txt')
        print_nicely('ALLEGRO LOG', run_dir / 'allegro.log')
        print()

if is_web:
    webserver_p.kill()

# In batch mode, each failing batch's exact batch file was saved; print commands to re-run
# just those batches on their own.
if batch_mode:
    failing_batch_files = sorted(test_results_dir.glob('failing_batch_*.txt'))
    if failing_batch_files:
        print('\nre-run a failing batch on its own with:')
        for f in failing_batch_files:
            print(f'  python tests/run_replay_tests.py --replay-batch {f}')

failing_replays = [r.name for r in test_results.runs[-1] if should_consider_failure(r)]
if mode == 'assert':
    if not failing_replays:
        print('all replay tests passed')
    else:
        print(f'{len(failing_replays)} replay tests failed')
        if (
            not is_ci
            and not args.no_report_on_failure
            and interactive
            and sys.stdout.isatty()
        ):
            prompt_to_create_compare_report(
                collect_many_test_results_from_dir(test_results_dir)
            )
        exit(2)
else:
    # We should still return a failing exit code if any replay failed to run, or had an
    # rng desync, or a bad exit code. Graphical differences won't count as failure
    # here - this is good for non-Release builds (coverage, asan). Don't want to fail if some
    # visual-only floating point drawing produces different visual results, but we do want to
    # fail if the replay does not finish.
    if not failing_replays:
        print('all replays ran successfully')
    else:
        print(f'{len(failing_replays)} replays did not finish')
        exit(2)
