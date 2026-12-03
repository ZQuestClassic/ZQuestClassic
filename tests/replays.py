import dataclasses
import heapq
import json
import logging
import math
import os
import platform
import shutil
import subprocess
import sys
import traceback

from dataclasses import dataclass, field
from datetime import datetime, timezone
from pathlib import Path
from time import sleep
from timeit import default_timer as timer
from typing import Any, Callable, Generator, Literal, Optional

from common import get_release_platform
from lib.replay_helpers import parse_result_txt_file, read_replay_meta
from watchdog.events import FileSystemEventHandler
from watchdog.observers import Observer

script_dir = Path(os.path.dirname(os.path.realpath(__file__)))
root_dir = script_dir.parent
replays_dir = script_dir / 'replays'
is_ci = 'CI' in os.environ


ASSERT_FAILED_EXIT_CODE = 120

estimate_divisor = 1


def configure_estimate_multiplier(build_folder: Path, build_type: str):
    global estimate_divisor
    release_platform = get_release_platform()
    is_ci = 'CI' in os.environ
    is_mac_ci = is_ci and release_platform == 'mac'
    is_web = 'build_emscripten' in str(build_folder)
    is_web_ci = is_web and is_ci
    is_coverage = build_folder.name == 'Coverage' or build_type == 'Coverage'
    is_asan = build_folder.name == 'Asan' or build_type == 'Asan'

    m = 1
    if is_mac_ci:
        m *= 2
    if is_web_ci:
        m *= 30
    elif is_web:
        m *= 11
    if is_coverage:
        m *= 10
    if is_asan:
        m *= 15
    estimate_divisor = m


@dataclass
class Replay:
    name: str
    path: Path
    meta: dict
    frames: int

    frame_arg: Optional[int] = None
    snapshot_arg: Optional[str] = None

    def frames_limited(self):
        if self.frame_arg != None:
            return self.frame_arg
        return self.frames

    def estimated_fps(self):
        return estimate_fps(self)

    def estimated_duration(self):
        return self.frames_limited() / self.estimated_fps()


@dataclass
class RunResult:
    name: str
    directory: str
    path: str
    success: bool = False
    stopped: bool = False
    rng_desync: bool = False
    exit_code: int = None
    duration: float = None
    fps: int = None
    frame: int = None
    num_frames: int = None
    failing_frame: int = None
    unexpected_gfx_frames: list[int] = None
    unexpected_gfx_segments: list[tuple[int, int]] = None
    unexpected_gfx_segments_limited: list[tuple[int, int]] = None
    exceptions: list[str] = field(default_factory=list)
    # Only for compare report. Populated by compare_replays.py from files on
    # disk (stderr.txt, the .roundtrip file), not written during a normal run.
    snapshots: list[Any] = None
    stderr: str = None
    roundtrip: str = None


def read_log_tail(path: Path, num_lines: int) -> bytes:
    """The last `num_lines` lines of a log, or more if needed to fit all of a crash backtrace
    (see src/base/crash_backtrace.cpp), which lists every thread."""
    lines = path.read_bytes().splitlines(keepends=True)
    for i, line in enumerate(lines):
        if line.startswith(b'crashed: '):
            num_lines = max(num_lines, len(lines) - i)
            break
    prefix = b'[...]\n' if len(lines) > num_lines else b''
    return prefix + b''.join(lines[-num_lines:])


@dataclass
class ReplayTestResults:
    runs_on: Literal[
        'windows-2022',
        'windows-11-arm',
        'macos-13',
        'macos-15-intel',
        'ubuntu-22.04',
        'ubuntu-22.04-arm',
    ]
    arch: Literal['x64', 'win32', 'arm64', 'intel', 'aarch64']
    ci: bool
    workflow_run_id: Optional[int]
    git_ref: Optional[str]
    zc_version: str
    time: str
    runs: list[list[RunResult]]
    # Only for compare report.
    label: str = None

    def __post_init__(self):
        if self.runs and isinstance(self.runs[0][0], dict):
            deserialized = []
            for runs in self.runs:
                for run in runs:
                    # Old property, will error when creating dataclass.
                    run.pop('diff', None)
                # New property.
                if 'path' not in run:
                    run['path'] = ''
                if 'rng_desync' not in run:
                    run['rng_desync'] = None
                deserialized.append([RunResult(**run) for run in runs])
            self.runs = deserialized

    def to_json(self, indent=2):
        as_dict = dataclasses.asdict(self)
        return json.dumps(as_dict, indent=indent)

    def print_failures(self, directory: Path):
        print(self.failures_to_string(directory))

    def failures_to_string(self, directory: Path):
        failing_strs = []

        for run in self.runs[-1]:
            if not run.success:
                failing_str = f'({run.name}) failure at frame {run.failing_frame}'
                if run.unexpected_gfx_segments:
                    segments_str = [
                        f'{r[0]}-{r[1]}' for r in run.unexpected_gfx_segments
                    ]
                    failing_str += ': ' + ', '.join(segments_str)
                if run.exceptions:
                    failing_str += '\nExceptions:\n\t' + '\n\t'.join(run.exceptions)
                roundtrip_path = directory / run.directory / f'{run.name}.roundtrip'
                if roundtrip_path.exists():
                    roundtrip = roundtrip_path.read_text()
                    failing_str += 'roundtrip file:\n'
                    failing_str += roundtrip_path.read_text()
                # A crashed replay's backtrace (see src/base/crash_backtrace.cpp) is
                # only in its stderr. No exit code means it never started or timed out.
                stderr_path = directory / run.directory / 'stderr.txt'
                if (
                    run.exit_code not in (0, ASSERT_FAILED_EXIT_CODE)
                    and stderr_path.exists()
                ):
                    # Fits a whole backtrace (up to 64 frames) from a debugger.
                    tail = read_log_tail(stderr_path, 80)
                    if tail:
                        failing_str += '\nstderr:\n'
                        failing_str += tail.decode(
                            'utf-8', errors='backslashreplace'
                        ).rstrip('\n')
                failing_str += '\n'
                failing_strs.append(failing_str)

        return '\n'.join(failing_strs)


class ReplayResultUpdatedHandler(FileSystemEventHandler):

    def __init__(self, path, callback=None):
        self.path = path
        self.callback = callback
        self.result = None
        self.is_result_stale = False
        self.observer = Observer()
        self.observer.schedule(self, path.parent, recursive=False)
        self.observer.start()

    def update_result(self):
        if self.is_result_stale:
            self.parse_result()

    def parse_result(self, final=False):
        if self.result and self.result['stopped']:
            return

        if not self.path.exists():
            return

        try:
            new_result = parse_result_txt_file(self.path)
            if not new_result:
                return
            # The player may still be writing the file.
            if not final and new_result['stopped'] and 'success' not in new_result:
                return
            self.result = new_result
        except:
            logging.warning('could not read result txt file')
            return

        self.is_result_stale = False
        if self.result['stopped']:
            self.observer.stop()

    def on_modified(self, event):
        if not event.is_directory and event.src_path.endswith(self.path.name):
            self.modified_time = timer()
            self.is_result_stale = True
            if self.callback:
                self.callback(self)

    def on_created(self, event):
        if not event.is_directory and event.src_path.endswith(self.path.name):
            self.modified_time = timer()
            self.is_result_stale = True
            if self.callback:
                self.callback(self)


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


def estimate_fps(replay: Replay):
    # Based on speed found on Windows 64-bit in CI. Should be manually updated occasionally.
    # NOTE: this are w/o any concurrency, so real numbers in CI today are expected to be lower. Maybe just remove this?
    fps = 1500
    estimated_fps_overrides = {
        'classic_1st.qst': 3000,
        'demosp253.qst': 1600,
        'dreamy_cambria.qst': 1100,
        'first_quest_layered.qst': 2500,
        'freedom_in_chains.qst': 1300,
        'hell_awaits.qst': 2800,
        'hero_of_dreams.qst': 2400,
        'hollow_forest.qst': 500,
        'lands_of_serenity.qst': 1700,
        'link_to_the_zelda.qst': 2100,
        'nes_remastered.qst': 3000,
        'new2013.qst': 2800,
        'ss_jenny.qst': 1500,
        'stellar_seas_randomizer.qst': 500,
        'yuurand.qst': 650,
    }
    qst = replay.meta['qst']
    if qst in estimated_fps_overrides:
        fps = estimated_fps_overrides[qst]

    return fps / estimate_divisor


def apply_test_filter(tests: list[Path], filter: str):
    filter_as_path = Path(filter)

    exact_match = next((t for t in tests if t == filter_as_path.absolute()), None)
    if exact_match:
        return [exact_match]

    exact_match = next((t for t in tests if t == replays_dir / filter_as_path), None)
    if exact_match:
        return [exact_match]

    if filter_as_path.is_relative_to(replays_dir):
        filter_as_path = filter_as_path.relative_to(replays_dir)

    filtered = []
    for test in tests:
        rel = test.relative_to(replays_dir)
        if filter_as_path.as_posix() in rel.as_posix():
            filtered.append(test)
    return filtered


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


def get_replay_name(replay_file: Path, replays_dir: Path):
    if replay_file.is_relative_to(replays_dir):
        return replay_file.relative_to(replays_dir).as_posix()
    else:
        return replay_file.name


def load_replays(replay_paths: list[Path], relative_to: Path) -> list[Replay]:
    # Resolve both sides so run names (derived via path.relative_to below) keep
    # working now that replay paths are made absolute.
    relative_to = relative_to.resolve()
    replays = []
    for path in replay_paths:
        if not path.exists():
            raise Exception(f'file does not exist: {path}')
        if not path.is_file():
            raise Exception(f'is not a file: {path}')

        # Resolve to an absolute path: the path is validated here (cwd = repo
        # root) but later handed to a zplayer subprocess that runs with its cwd
        # set to the build folder. A relative path would resolve differently in
        # the two places, surfacing as "could not open replay file".
        path = path.resolve()

        name = get_replay_name(path, relative_to)
        meta = read_replay_meta(path)
        frames = meta['frames']

        if (
            meta['qst'] in ('playground.qst', 'auto_tests.qst')
            and meta['version'] != 'latest'
        ):
            raise Exception(
                f'all {meta["qst"]} replays must set version to "latest": {path}'
            )
        replay = Replay(
            name=name,
            path=path,
            meta=meta,
            frames=frames,
        )
        replays.append(replay)

    return replays


@dataclass
class RunReplayTestsContext:
    test_results: ReplayTestResults
    mode: str
    arch: str
    replays: list[Replay]
    build_folder: Path
    test_results_dir: Path
    runs_dir: Path
    concurrency: int
    timeout: bool
    debugger: bool
    headless: bool
    jit: bool
    extra_args: list[str]
    # With `debugger`: run plainly, and again under the debugger only after a
    # crash.
    lazy_debugger: bool = False


@dataclass
class StartReplayArgs:
    ctx: RunReplayTestsContext
    replay: Replay
    output_dir: Path


class CLIPlayerInterface:
    p = None

    def start_replay(self, args: StartReplayArgs):
        self.p = None
        ctx = args.ctx
        replay = args.replay
        replay_path = args.replay.path
        output_dir = args.output_dir
        extra_args = args.ctx.extra_args

        # TODO: fix this common-ish error, and whatever else is causing random failures.
        # Assertion failed: (mutex), function al_lock_mutex, file threads.Assertion failed: (mutex), function al_lock_mutex, file threads.c, line 324.
        # Assertion failed: (mutex), function al_lock_mutex, file threads.c, line 324.

        ext = '.exe' if os.name == 'nt' else ''
        candidates = [
            f'zplayer{ext}',
            f'zelda{ext}',
        ]
        exe_path = next(
            (p for c in candidates if (p := ctx.build_folder / c).exists()), None
        )
        if not exe_path:
            print(
                f'could not find executable at: {ctx.build_folder}\nYou may need to set the --build_folder arg (defaults to build/Release)'
            )
            os._exit(1)

        exe_args = [
            exe_path.absolute(),
            f'-{args.ctx.mode}',
            replay_path,
            '-replay-exit-when-done',
            '-replay-output-dir',
            output_dir,
            '-script-runtime-debug-folder',
            str(output_dir / 'zscript-debug'),
            '-optimize-zasm',
            '-optimize-zasm-experimental',
        ]

        if extra_args:
            exe_args.extend(extra_args)

        if ctx.debugger:
            exe_args = [
                sys.executable,
                root_dir / 'scripts/run_target.py',
                exe_path.stem,
            ] + exe_args[1:]

        if replay.snapshot_arg is not None:
            exe_args.extend(['-snapshot', replay.snapshot_arg])

        if replay.frame_arg != None:
            exe_args.extend(['-frame', str(replay.frame_arg)])

        if ctx.jit:
            exe_args.append('-jit')
            exe_args.append('-jit-log')
            exe_args.append('-jit-fatal-compile-errors')
            # Only test the "hot code only" compilation for a few replays. For all others,
            # precompile all scripts on load.
            if not replay.name.startswith('yuurand') and not replay.name.startswith(
                'freedom'
            ):
                exe_args.append('-jit-precompile')
        else:
            exe_args.append('-no-jit')

        if ctx.headless:
            exe_args.append('-headless')

        allegro_log_path = output_dir / 'allegro.log'
        self.p = subprocess.Popen(
            exe_args,
            cwd=ctx.build_folder,
            env={
                **os.environ,
                'ALLEGRO_LEGACY_TRACE': str(allegro_log_path),
                'BUILD_FOLDER': str(ctx.build_folder.absolute()),
                **({'ZC_RUN_TARGET_LAZY_DEBUGGER': '1'} if ctx.lazy_debugger else {}),
            },
            stdout=open(output_dir / 'stdout.txt', 'w'),
            stderr=open(output_dir / 'stderr.txt', 'w'),
            encoding='utf-8',
            text=True,
        )

    def wait_for_finish(self):
        if not self.p:
            return

        self.p.wait()

    def get_exit_code(self):
        if not self.p:
            return -1

        return self.p.returncode

    def poll(self):
        if not self.p:
            return

        return self.p.poll()

    def stop(self):
        if not self.p:
            return

        self.p.terminate()
        self.p.wait()


class WebPlayerInterface:
    p = None

    def start_replay(self, args: StartReplayArgs):
        self.p = None
        ctx = args.ctx
        replay = args.replay
        replay_path = args.replay.path
        output_dir = args.output_dir

        path_no_leading_slash = replay_path.as_posix()
        if path_no_leading_slash.startswith('/'):
            path_no_leading_slash = path_no_leading_slash[1:]
        host_path = f'/host/{path_no_leading_slash}'
        url = f'play/?{ctx.mode}={host_path}'

        extra_args = [
            '-replay-exit-when-done',
            '-show-fps',
            '-optimize-zasm',
            '-optimize-zasm-experimental',
        ]
        if ctx.extra_args:
            extra_args.extend(ctx.extra_args)

        if ctx.headless:
            extra_args.append('-headless')

        if replay.snapshot_arg is not None:
            extra_args.append(f'-snapshot {replay.snapshot_arg}')

        if replay.frame_arg != None:
            extra_args.append(f'-frame {replay.frame_arg}')

        if ctx.jit:
            extra_args.append('-jit')
            extra_args.append('-jit-log')
            extra_args.append('-jit-fatal-compile-errors')
            extra_args.append('-jit-precompile')
        else:
            extra_args.append('-no-jit')

        exe_args = [
            'node',
            root_dir / 'web/tests/run_replay.js',
            'http://localhost:8000',
            output_dir,
            url,
            ' '.join(extra_args),
            output_dir / replay_path.with_suffix('.zplay.result.txt').name,
        ]

        self.p = subprocess.Popen(
            exe_args,
            stdout=open(output_dir / 'stdout.txt', 'w'),
            stderr=open(output_dir / 'stderr.txt', 'w'),
        )

    def wait_for_finish(self):
        if not self.p:
            return

        self.p.wait()

    def get_exit_code(self):
        if not self.p:
            return -1

        return self.p.returncode

    def poll(self):
        if not self.p:
            return

        return self.p.poll()

    def stop(self):
        if not self.p:
            return

        self.p.terminate()
        self.p.wait()


RunReplayTestGenerator = Generator[tuple[int, str, RunResult], None, None]


def _run_replay_test(
    ctx: RunReplayTestsContext, key: int, replay: Replay, output_dir: Path
) -> RunReplayTestGenerator:
    test_results_dir = ctx.test_results_dir
    replay_file = replay.path
    name = replay.name
    directory = output_dir.relative_to(test_results_dir).as_posix()
    result = RunResult(name=name, directory=directory, path=replay_file.as_posix())
    roundtrip_path = output_dir / f'{name}.roundtrip'
    allegro_log_path = output_dir / 'allegro.log'
    result_path = output_dir / replay_file.with_suffix('.zplay.result.txt').name
    do_timeout = ctx.timeout

    timeout = 60
    if replay_file.name == 'yuurand.zplay':
        timeout = 180

    if 'build_emscripten' in str(ctx.build_folder):
        player_interface = WebPlayerInterface()
    else:
        player_interface = CLIPlayerInterface()

    # Defined before the loop: the exception handler below calls it, even when an error
    # happens before a replay starts.
    def on_result_updated(w: ReplayResultUpdatedHandler):
        if not w:
            return

        w.update_result()
        if not w.result:
            return

        result.duration = w.result['duration']
        result.fps = int(w.result['fps'])
        result.frame = int(w.result['frame'])
        result.num_frames = int(w.result['replay_log_frames'])
        result.stopped = w.result['stopped']
        result.success = w.result['stopped'] and w.result.get('success', False)
        result.rng_desync = w.result.get('rng_desync', False)

    max_start_attempts = 5
    for _ in range(0, max_start_attempts):
        watcher = None
        try:
            if result_path.exists():
                result_path.unlink()
            if roundtrip_path.exists():
                roundtrip_path.unlink()
            if allegro_log_path.exists():
                allegro_log_path.unlink()

            watcher = ReplayResultUpdatedHandler(result_path, on_result_updated)

            start = timer()
            player_interface.start_replay(
                StartReplayArgs(
                    ctx=ctx,
                    replay=replay,
                    output_dir=output_dir,
                )
            )

            # Wait for .zplay.result.txt creation.
            while True:
                if do_timeout and timer() - start > timeout:
                    raise ReplayTimeoutException(
                        'timed out waiting for replay to start'
                    )

                watcher.update_result()
                if watcher.result:
                    break

                retcode = player_interface.poll()
                if retcode != None:
                    # The file event for the last write may not have arrived yet.
                    watcher.parse_result()
                    if not watcher.result:
                        raise Exception(
                            f'process finished before replay started, exit code: {retcode}'
                        )

                yield (key, 'status', result)

            if 'zc_version' in watcher.result:
                ctx.test_results.zc_version = watcher.result['zc_version']

            # .zplay.result.txt should be updated every second.
            while watcher.observer.is_alive():
                watcher.update_result()

                if player_interface.poll() != None:
                    break

                # Don't apply timeout until beyond the first frame, since JIT may take a moment for big scripts.
                if watcher.result['frame'] == 0:
                    continue

                if do_timeout and timer() - watcher.modified_time > timeout:
                    last_frame = watcher.result['frame']
                    raise ReplayTimeoutException(
                        f'timed out, replay got stuck around frame {last_frame}'
                    )

                yield (key, 'status', result)

            player_interface.wait_for_finish()
            # The file event for the last write may not have arrived yet.
            watcher.parse_result(final=True)
            on_result_updated(watcher)

            if not result.success:
                result.failing_frame = watcher.result.get('failing_frame', None)
                result.unexpected_gfx_frames = watcher.result.get(
                    'unexpected_gfx_frames', None
                )
                result.unexpected_gfx_segments = watcher.result.get(
                    'unexpected_gfx_segments', None
                )
                result.unexpected_gfx_segments_limited = watcher.result.get(
                    'unexpected_gfx_segments_limited', None
                )
            else:
                result.failing_frame = None
                result.unexpected_gfx_frames = None
                result.unexpected_gfx_segments = None
                result.unexpected_gfx_segments_limited = None
            exit_code = player_interface.get_exit_code()
            result.exit_code = exit_code
            if exit_code != 0 and exit_code != ASSERT_FAILED_EXIT_CODE:
                result.exceptions.append(f'failed w/ exit code {exit_code}')

                stderr_path = output_dir / 'stderr.txt'
                if stderr_path.exists():
                    lines = stderr_path.read_text().splitlines()
                    assert_line = next(
                        (l for l in lines if l.startswith('CHECK failed at')), None
                    )
                    if assert_line:
                        result.exceptions.append(assert_line)

            # .zplay files are updated in-place, but lets also copy over to the test output folder.
            # This makes it easy to upload an archive of updated replays in CI.
            if ctx.mode == 'update' and watcher.result.get('changed'):
                (test_results_dir / 'updated').mkdir(exist_ok=True)
                shutil.copy2(
                    replay_file, test_results_dir / 'updated' / replay_file.name
                )
            break
        except ReplayTimeoutException as e:
            # Will try again.
            result.exceptions.append(str(e))
            player_interface.stop()
        except KeyboardInterrupt:
            exit(1)
        except GeneratorExit:
            return
        except BaseException as e:
            e = ''.join(traceback.TracebackException.from_exception(e).format())
            result.exceptions.append(e)
            on_result_updated(watcher)
            yield (key, 'finish', result)
            return
        finally:
            if watcher:
                watcher.observer.stop()
            if player_interface:
                player_interface.wait_for_finish()

    yield (key, 'finish', result)


@dataclass
class RunReplayTestsProgress:
    all_results: ReplayTestResults
    results: RunResult
    active: list[RunResult]
    pending: list[Replay]
    status: dict[str, str]
    eta: str
    summary: str


# Until this many frames have been played, the speeds seen so far say too little
# to estimate by.
ETA_MIN_FRAMES = 5000
# The time a replay takes beyond playing its frames (starting the process,
# loading the quest), until a replay has finished to measure it by. Locally
# it is about a quarter second.
DEFAULT_REPLAY_OVERHEAD = 1


def format_eta(s: float) -> str:
    if s < 55:
        return f'ETA {max(math.ceil(s / 5) * 5, 5)}s'
    if s < 600:
        m, sec = divmod(int(round(s / 10) * 10), 60)
        return f'ETA {m}m{sec:02}s' if sec else f'ETA {m}m'
    return f'ETA {round(s / 60)}m'


def _quest_key(replay: Replay):
    return replay.meta.get('qst_hash') or replay.meta.get('qst')


def estimate_eta(
    replays_by_name: dict[str, Replay],
    results: list[RunResult],
    active_results: list[RunResult],
    pending_replays: list[Replay],
    concurrency: int,
    started_at: dict[str, float],
    finished_at: dict[str, float],
    now: float,
) -> str:
    """The time left, from how the replays run so far have gone.

    `started_at` / `finished_at` are the timer() values of when each replay's
    process was started and seen to finish.
    """
    if not active_results:
        return ''

    played = [r for r in results + active_results if r.frame and r.duration]
    frames_so_far = sum(r.frame for r in played)
    secs_so_far = sum(r.duration for r in played) / 1000
    if frames_so_far <= ETA_MIN_FRAMES or not secs_so_far:
        return 'ETA ...'
    avg_fps = frames_so_far / secs_so_far

    # How much faster this run is going than the estimates. Scaling the estimates
    # by it keeps the measured speed differences between replays.
    estimated_secs = sum(
        r.frame / replays_by_name[r.name].estimated_fps() for r in played
    )
    speedup = estimated_secs / secs_so_far

    # Replays of the same quest tend to run at a similar speed, which beats the
    # rough per-quest estimates once enough of the quest has been played.
    quest_frames: dict[Any, int] = {}
    quest_secs: dict[Any, float] = {}
    for r in played:
        key = _quest_key(replays_by_name[r.name])
        quest_frames[key] = quest_frames.get(key, 0) + r.frame
        quest_secs[key] = quest_secs.get(key, 0) + r.duration / 1000

    def predicted_fps(replay: Replay):
        key = _quest_key(replay)
        if quest_frames.get(key, 0) > ETA_MIN_FRAMES:
            return quest_frames[key] / quest_secs[key]
        return replay.estimated_fps() * speedup

    overheads = [
        max(finished_at[r.name] - started_at[r.name] - r.duration / 1000, 0)
        for r in results
        if r.duration and r.name in started_at and r.name in finished_at
    ]
    overhead = (
        sum(overheads) / len(overheads) if overheads else DEFAULT_REPLAY_OVERHEAD
    )

    durs = []
    for result in active_results:
        replay = replays_by_name[result.name]
        # A replay ends at the last frame of its input, or the -frame given.
        frames_total = replay.frames_limited()
        if result.num_frames:
            frames_total = min(frames_total, result.num_frames)

        if not (result.frame and result.fps):
            # Still starting up.
            elapsed = now - started_at.get(result.name, now)
            durs.append(
                max(overhead - elapsed, 0) + frames_total / predicted_fps(replay)
            )
            continue

        if result.frame > 10000 or result.frame > frames_total * 0.1:
            # Some replays tend to get much slower as they go on (ex: hero_of_dreams),
            # which results in the estimate crawling up before it comes back down.
            # Maybe a memory leak?
            fps = result.fps
        else:
            fps = predicted_fps(replay)
        durs.append(max(frames_total - result.frame, 0) / fps)

    for replay in pending_replays:
        durs.append(overhead + replay.frames_limited() / predicted_fps(replay))

    # Replays are started in order as slots free up, so this is how they will be
    # spread over the slots. https://stackoverflow.com/a/49721962/2788187
    slots = [0] * concurrency
    for t in durs:
        heapq.heappush(slots, heapq.heappop(slots) + t)

    return f'{format_eta(max(slots))} | {int(avg_fps)} fps'


def _run_replays(
    ctx: RunReplayTestsContext, on_update: Callable[[], RunReplayTestsProgress]
) -> RunResult:
    replays = ctx.replays
    concurrency = ctx.concurrency
    runs_dir = ctx.runs_dir

    results: list[RunResult] = []
    pending_replays = [*replays]
    active_tests: list[RunReplayTestGenerator] = []
    active_results = []
    replays_by_name = {r.name: r for r in replays}
    started_at: dict[str, float] = {}
    finished_at: dict[str, float] = {}

    def get_eta():
        return estimate_eta(
            replays_by_name,
            results,
            active_results,
            pending_replays,
            concurrency,
            started_at,
            finished_at,
            timer(),
        )

    def get_summary_msg(eta: str):
        num_failing = len([r for r in results if not r.success])
        return ' | '.join(
            [
                f'{len(results)}/{len(replays)}',
                f'{num_failing} failing' if num_failing else 'OK',
                eta,
            ]
        )

    while pending_replays or active_tests:
        while pending_replays and len(active_tests) < concurrency:
            replay = pending_replays.pop(0)
            test_index = replays.index(replay)
            # Named after the replay's path, not just its file name: two replays in different
            # folders can share a file name, and must not write to the same folder.
            run_dir = runs_dir / Path(replay.name).with_suffix('')
            run_dir.mkdir(parents=True, exist_ok=True)
            started_at[replay.name] = timer()
            active_tests.append(_run_replay_test(ctx, test_index, replay, run_dir))

        next_active_tests = []
        active_results = []
        has_updated = False
        status = {}
        for active_test in active_tests:
            test_index, type, result = next(active_test, None)

            if type == 'status':
                has_updated = True
                next_active_tests.append(active_test)
                active_results.append(result)
                status[result.name] = 'status'
            elif type == 'finish':
                has_updated = True
                if _is_known_failure_test(result, ctx.arch):
                    result.success = True
                results.append(result)
                finished_at[result.name] = timer()
                status[result.name] = 'finish'
        active_tests = next_active_tests

        if has_updated:
            eta = get_eta()
            summary = get_summary_msg(eta)
            on_update(
                RunReplayTestsProgress(
                    ctx.test_results,
                    results,
                    active_results,
                    pending_replays,
                    status,
                    eta,
                    summary,
                )
            )
        sleep(1)

    return [r for r in results if r]


def run_replays(
    replays: list[Replay],
    mode: str,
    runs_on: str,
    arch: str,
    test_results_dir: Path,
    build_folder: Path,
    extra_args: list[str],
    debugger=False,
    headless=True,
    jit=True,
    concurrency: Optional[int | bool] = True,
    prune_test_results=False,
    timeout=True,
    retries=0,
    on_update=Callable[[], RunReplayTestsProgress],
) -> ReplayTestResults:
    test_results = ReplayTestResults(
        runs_on=runs_on,
        arch=arch,
        ci=is_ci,
        git_ref=os.environ.get('GITHUB_REF') if is_ci else None,
        workflow_run_id=os.environ.get('GITHUB_RUN_ID') if is_ci else None,
        zc_version='unknown',
        time=datetime.now(timezone.utc).isoformat(),
        runs=[],
    )
    if type(concurrency) == bool and concurrency:
        concurrency = os.cpu_count() - 4
    if concurrency < 1:
        concurrency = 1

    if test_results_dir.exists():
        shutil.rmtree(test_results_dir)
    test_results_dir.mkdir(parents=True)

    replays_remaining = replays

    print(f'running {len(replays)} replays\n')
    for i in range(retries + 1):
        if i != 0:
            last_runs = test_results.runs[-1]
            failures = [r.name for r in last_runs if not r.success]
            replays_remaining = [r for r in replays_remaining if r.name in failures]
        if not replays_remaining:
            break
        if i != 0:
            print('\nretrying failures...\n')

        # Launching under lldb is slow (~30s per replay on CI's mac runners), so the
        # first attempt runs plainly. With retries they use the debugger: a crash
        # that reproduces still gets a backtrace. Without, a replay that crashes is
        # run again under it right away (see run_target.py).
        use_debugger = debugger and (i > 0 or retries == 0)
        lazy_debugger = use_debugger and i == 0

        runs_dir = test_results_dir / str(i)
        results = _run_replays(
            RunReplayTestsContext(
                test_results,
                mode,
                arch,
                replays_remaining,
                build_folder,
                test_results_dir,
                runs_dir,
                concurrency,
                timeout,
                use_debugger,
                headless,
                jit,
                extra_args,
                lazy_debugger,
            ),
            on_update,
        )
        test_results.runs.append(results)

    if prune_test_results:
        # Only keep the last run of each replay.
        replay_runs: list[RunResult] = []
        for runs in reversed(test_results.runs):
            for run in runs:
                if any(r for r in replay_runs if r.name == run.name):
                    continue
                replay_runs.append(run)

        for runs in test_results.runs:
            for run in runs:
                if run not in replay_runs:
                    shutil.rmtree(test_results_dir / run.directory)

        test_results.runs = [replay_runs]

    (test_results_dir / 'test_results.json').write_text(test_results.to_json())
    return test_results


def _is_known_failure_test(run: RunResult, arch: str):
    if run.success:
        return False

    is_windows = platform.system() == 'Windows'
    name = Path(run.name).name
    ignore = False

    if (
        is_windows
        and name == 'the_deep_4_of_6.zplay'
        and run.unexpected_gfx_segments == [[40853, 40971]]
    ):
        ignore = True

    if (
        is_windows
        and name == 'terror_of_necromancy_demo5_2_of_5.zplay'
        and run.failing_frame == 87672
    ):
        ignore = 'dithered lighting rendering is slightly different on windows'

    if ignore:
        print(f'!!! [{run.name}] filtering out known replay test failure !!!')
        if isinstance(ignore, str):
            print(f'reason: {ignore}')
    return ignore
