# Given various test run results (either from local filesystem, or
# downloaded from a GitHub Actions workflow run), generates an HTML report
# presenting the snapshots frame-by-frame, and their differences.

import argparse
import bisect
import hashlib
import io
import json
import os
import re
import shlex
import shutil
import subprocess
import sys

from argparse import ArgumentTypeError
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import intervaltree

from PIL import Image
from replays import ReplayTestResults, RunResult

script_dir = Path(os.path.dirname(os.path.realpath(__file__)))
root_dir = script_dir.parent

os.sys.path.append(str((root_dir / 'scripts').absolute()))
from github_helpers import GitHub, extract_tars, get_gha_artifacts_with_retry


def dir_path(path):
    if os.path.isdir(path):
        return Path(path)
    else:
        raise ArgumentTypeError(f'{path} is not a valid directory')


script_dir = os.path.dirname(os.path.realpath(__file__))
default_out_dir = Path(f'{script_dir}/compare-report')
is_ci = 'CI' in os.environ


def hash_image(filename):
    byte_io = io.BytesIO()
    Image.open(filename).save(byte_io, 'bmp')
    return hashlib.md5(byte_io.getvalue()).hexdigest()


# Below this many images, starting worker processes costs more than it saves.
MIN_IMAGES_FOR_WORKERS = 2000


# Hashes the images (see hash_image) in parallel, in the same order. Decoding
# is most of the time a large report takes. Threads don't help much, as too
# much of it holds the GIL, and a multiprocessing pool would re-import the
# caller's main script in each worker (run_replay_tests.py runs everything at
# import), so the workers are this script in its --hash_images mode instead.
def hash_images(paths: list[Path]) -> list[str]:
    num_workers = min(os.cpu_count() or 1, len(paths) // MIN_IMAGES_FOR_WORKERS)
    if num_workers <= 1:
        return [hash_image(path) for path in paths]

    # Interleaved, so each worker gets a mix of large and small images.
    chunks = [paths[i::num_workers] for i in range(num_workers)]
    workers = [
        subprocess.Popen(
            [sys.executable, __file__, '--hash_images'],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            encoding='utf-8',
            # Or the worker reads its stdin in the locale's encoding (Windows).
            env={**os.environ, 'PYTHONUTF8': '1'},
        )
        for _ in chunks
    ]
    # Each worker's input is written from its own thread, so no worker waits
    # on a full output pipe while its input is still being written.
    with ThreadPoolExecutor(num_workers) as executor:
        outputs = list(
            executor.map(
                lambda worker, chunk: worker.communicate(
                    ''.join(f'{path.absolute()}\n' for path in chunk)
                )[0],
                workers,
                chunks,
            )
        )
    for worker in workers:
        if worker.returncode != 0:
            raise Exception(f'hashing images failed (exit code {worker.returncode})')

    hashes = [None] * len(paths)
    for i, output in enumerate(outputs):
        chunk_hashes = output.split()
        if len(chunk_hashes) != len(chunks[i]):
            raise Exception('hashing images failed: a worker returned too few hashes')
        hashes[i::num_workers] = chunk_hashes
    return hashes


# A `test_results` represents an invocation of run_replay_tests.py, including:
#  - what platform it ran on
#  - if run in CI, the workflow run id and git ref
#  - a list of replays and any snapshots they produced
# It's mostly the same as ReplayTestResults, except only one array of ReplayRuns, and
# with some additional properties: label and snapshots.
# We re-use the ReplayTestResults dataclass for convenience.
def collect_test_results_from_dir(directory: Path) -> ReplayTestResults:
    test_results_json = json.loads((directory / 'test_results.json').read_text('utf-8'))
    test_results = ReplayTestResults(**test_results_json)

    label_parts = [
        test_results.runs_on,
        test_results.arch,
    ]
    if test_results.ci:
        label_parts.extend(
            [
                f'run_id {test_results.workflow_run_id}',
                test_results.git_ref,
            ]
        )
    test_results.label = ' '.join(label_parts)

    # Only process the last run of each replay.
    replay_runs: list[RunResult] = []
    seen_names = set()
    for runs in reversed(test_results.runs):
        for run in runs:
            if run.name in seen_names:
                continue
            seen_names.add(run.name)
            replay_runs.append(run)

    snapshot_paths_by_run = [
        list((directory / run.directory).rglob('*.zplay*.png')) for run in replay_runs
    ]
    all_snapshot_paths = [path for paths in snapshot_paths_by_run for path in paths]
    if not all_snapshot_paths:
        print(f'{directory} has no snapshots')
    hashes = iter(hash_images(all_snapshot_paths))

    for run, snapshot_paths in zip(replay_runs, snapshot_paths_by_run):
        snapshots = [
            {
                'path': s,
                'frame': int(re.match(r'.*\.zplay\.(\d+)', s.name).group(1)),
                'hash': next(hashes),
            }
            for s in snapshot_paths
        ]
        if not snapshots:
            continue

        for snapshot in snapshots:
            if 'unexpected' in snapshot['path'].name:
                snapshot['unexpected'] = True

        snapshots.sort(key=lambda s: s['frame'])
        run.snapshots = snapshots

    # Keep runs that produced snapshots, plus failed runs that produced none.
    # A failure without snapshots isn't a graphics regression (e.g. a
    # non-graphical step/comment assertion, or a crash); the report surfaces
    # these as a note rather than dropping them silently.
    fake_single_run = [
        run for run in replay_runs if run.snapshots or not run.success
    ]
    for run in fake_single_run:
        if run.snapshots is None:
            run.snapshots = []
        run_dir = directory / run.directory
        # Load the run's stderr for display in the report (e.g. an assertion
        # message). Read from disk here rather than embedding it in
        # test_results.json.
        stderr_path = run_dir / 'stderr.txt'
        if stderr_path.exists():
            stderr = stderr_path.read_text('utf-8', errors='replace').strip()
            run.stderr = stderr or None
        # Load and trim the run's roundtrip (re-serialized replay) file. These
        # can be many MB, so trim to the interesting steps around each failure.
        roundtrip_path = run_dir / f'{Path(run.name).name}.roundtrip'
        if roundtrip_path.exists():
            failure_frames = set()
            if run.failing_frame is not None:
                failure_frames.add(run.failing_frame)
            for segment in run.unexpected_gfx_segments or []:
                failure_frames.add(segment[0])
            run.roundtrip = trim_roundtrip(
                roundtrip_path.read_text('utf-8', errors='replace'),
                sorted(failure_frames),
            )
    test_results.runs = [fake_single_run]

    return test_results


# `directory` can include just one test run (a folder with test_results.json);
# or many. For the latter, they will be grouped into a single test run per
# platform (so that sharding does not generate multiple test runs).
def collect_many_test_results_from_dir(directory: Path) -> list[ReplayTestResults]:
    test_runs: list[ReplayTestResults] = []

    extract_tars(directory)
    # Sorted, so the report does not depend on the order the file system lists
    # them in.
    for test_results_path in sorted(directory.rglob('test_results.json')):
        test_run_dir = test_results_path.parent
        test_runs.append(collect_test_results_from_dir(test_run_dir))

    if len(test_runs) == 0:
        raise Exception('found no test runs')

    if len(test_runs) == 1:
        return test_runs

    # A platform's baseline results are a test run of their own.
    runs_by_platform = {}
    for test_results in test_runs:
        key = (test_results.runs_on, test_results.arch, test_results.is_baseline)
        if key not in runs_by_platform:
            runs_by_platform[key] = test_results
            continue

        # A platform can produce more than one test_results.json (e.g. from
        # sharding or a retry pass). Merge them, but skip runs already present
        # so the same replay doesn't show up as duplicate identical tracks.
        existing = runs_by_platform[key].runs[0]
        seen = {(run.name, run.directory) for run in existing}
        for run in test_results.runs[0]:
            if (run.name, run.directory) in seen:
                continue
            seen.add((run.name, run.directory))
            existing.append(run)

    return list(runs_by_platform.values())


# When test runs say which of them are baselines, there can be one per
# platform. Puts each platform's baseline right before its other test runs.
def order_baselines_first(test_runs: list[ReplayTestResults]):
    if not any(t.is_baseline for t in test_runs):
        return test_runs

    # In the order the platforms first appear.
    order = {}
    for t in test_runs:
        order.setdefault((t.runs_on, t.arch), len(order))
    return sorted(
        test_runs, key=lambda t: (order[(t.runs_on, t.arch)], not t.is_baseline)
    )


def collect_many_test_results_from_ci(
    gh: GitHub, repo: str, workflow_run_id: str
) -> list[ReplayTestResults]:
    workflow_dir = get_gha_artifacts_with_retry(gh, repo, workflow_run_id)
    return collect_many_test_results_from_dir(workflow_dir)


def trim_roundtrip(
    content: str, failure_frames: list[int], head: int = 100, context: int = 50
) -> str:
    """Trim a roundtrip replay to keep it small enough for the report.

    Keeps all leading `M` metadata fields, the first `head` steps, and
    `context` steps on either side of each failure frame.
    """
    lines = content.split('\n')
    if lines and lines[-1] == '':
        lines.pop()

    meta = []
    steps = []
    for line in lines:
        if not steps and line.startswith('M '):
            meta.append(line)
        else:
            steps.append(line)

    if not steps:
        return '\n'.join(meta) + '\n'

    # Steps are in frame order; carry the last frame forward for any line
    # without a parseable frame so the list stays sorted for bisect.
    frames = []
    last_frame = 0
    for step in steps:
        parts = step.split()
        if len(parts) >= 2:
            try:
                last_frame = int(parts[1])
            except ValueError:
                pass
        frames.append(last_frame)

    keep = set(range(min(head, len(steps))))
    for frame in failure_frames:
        idx = bisect.bisect_left(frames, frame)
        keep.update(range(max(0, idx - context), min(len(steps), idx + context)))

    out = list(meta)
    prev = -1
    for i in sorted(keep):
        if i != prev + 1:
            out.append(f'...{i - prev - 1} steps elided...')
        out.append(steps[i])
        prev = i
    if prev != len(steps) - 1:
        out.append(f'...{len(steps) - 1 - prev} steps elided...')
    return '\n'.join(out) + '\n'


# A build scripts/replay_rng_diff.py can get: a release it can download, the local build,
# or else a placeholder naming the commit to build.
def rng_diff_build_arg(test_results: ReplayTestResults, is_baseline: bool) -> str:
    is_release = re.fullmatch(
        r'\d+\.\d+\.\d+(-prerelease\.\d+\+\d{4}-\d{2}-\d{2})?', test_results.zc_version or ''
    )
    # A CI build that isn't a release says it is the version it defaults to (ex: 3.0.0).
    if is_release and not test_results.ci:
        return test_results.zc_version
    if not test_results.ci and not is_baseline:
        return 'build/Release'
    if test_results.git_ref:
        return f'<build of {test_results.git_ref}>'
    return '<baseline build>' if is_baseline else '<build>'


# For a failure the snapshots can't show (an rng desync, a comment that differs), the
# command that finds where the run starts to play differently than its baseline.
def add_rng_diff_commands(test_runs: list[ReplayTestResults]):
    baselines = [t for t in test_runs if t.is_baseline] or test_runs[:1]
    for test_results in test_runs:
        if test_results in baselines:
            continue
        baseline = next(
            (b for b in baselines if b.runs_on == test_results.runs_on), baselines[0]
        )
        for run in test_results.runs[0]:
            graphical = run.unexpected_gfx_frames or run.unexpected_gfx_segments
            if run.success or run.failing_frame is None:
                continue
            if graphical and not run.rng_desync:
                continue
            if run.name.endswith(
                ('-updated-main.zplay', '-local-main.zplay', '-work-main.zplay')
            ):
                replay_path = f'.tmp/replay_uploads/{run.name}'
            else:
                replay_path = f'tests/replays/{run.name}'
            a = rng_diff_build_arg(baseline, True)
            b = rng_diff_build_arg(test_results, False)
            run.rng_diff_command = ' '.join(
                [
                    'uv run python scripts/replay_rng_diff.py',
                    shlex.quote(replay_path),
                    '--a',
                    shlex.quote(a) if not a.startswith('<') else a,
                    '--b',
                    shlex.quote(b) if not b.startswith('<') else b,
                    f'--frame {run.failing_frame + 60}',
                    '--calls',
                ]
            )


def create_compare_report(
    test_runs: list[ReplayTestResults], out_dir: Path = default_out_dir
):
    if out_dir.exists():
        shutil.rmtree(out_dir)
    out_dir.mkdir(parents=True)
    test_runs = order_baselines_first(list(test_runs))

    def count_images():
        hashes = set()
        for test_results in test_runs:
            for run in test_results.runs[0]:
                for snapshot in run.snapshots:
                    hashes.add(snapshot['hash'])
        return len(hashes)

    did_prune = False
    if is_ci:
        # Surge has an unknown limit on deployment size. Let's use number of images as a proxy.
        max_image_count = 8500
        init_image_count = count_images()
        if init_image_count > max_image_count:
            print(
                f'found {init_image_count} images, which is too many to upload to surge'
            )

            image_budget = max_image_count
            hashes_to_keep = set()
            # Not only the first test run's: each platform's baseline has
            # just the replays that failed there.
            replay_names = list(
                dict.fromkeys(r.name for t in test_runs for r in t.runs[0])
            )
            print('! num_replays', len(replay_names))

            replay_index = 0
            for replay_name in replay_names:
                # Give each replay a portion of the remaining budget.
                replay_budget = int(image_budget / (len(replay_names) - replay_index))
                replay_index += 1

                print('! replay_name', replay_name)
                print('! replay_budget', replay_budget)
                runs: list[RunResult] = []
                for test_results in test_runs:
                    for run in test_results.runs[0]:
                        if run.name == replay_name:
                            runs.append(run)

                # Get up to 60 frames around the start of every failing gfx segment.
                segments = []
                for run in runs:
                    if run.unexpected_gfx_segments:
                        for begin, _ in run.unexpected_gfx_segments:
                            segments.append([begin - 30, begin + 30])
                if not segments:
                    # No gfx failures, ignore.
                    continue
                tree = intervaltree.IntervalTree.from_tuples(segments)
                tree.merge_overlaps(strict=False)
                segments = [[x.begin, x.end] for x in tree.items()]
                print('! segments', len(segments))

                # Each segment gets part of the image budget.
                segment_budget = int(replay_budget / len(segments))

                # That budget should never be less than 30 frames. If it is,
                # drop some segments.
                while segment_budget < 30 and len(segments) > 1:
                    print('! removed a segment')
                    segments.pop()
                    segment_budget = int(replay_budget / len(segments))

                print('! segment_budget', segment_budget)
                segment_index = 0
                for begin, end in segments:
                    # Again, give each segment a portion of the remaining budget.
                    budget = int(replay_budget / (len(segments) - segment_index))
                    segment_index += 1

                    # Start in the middle of the range (which is the failure point).
                    i = int((begin + end) / 2)
                    l = i
                    r = i + 1
                    frames = [i]
                    while l >= begin and r <= end:
                        if l >= begin:
                            frames.append(l)
                            l -= 1
                        if r <= end:
                            frames.append(r)
                            r += 1

                    for frame in frames:
                        for run in runs:
                            snapshots = (
                                s
                                for s in run.snapshots
                                if s['frame'] == frame
                                and s['hash'] not in hashes_to_keep
                            )
                            for snapshot in snapshots:
                                hashes_to_keep.add(snapshot['hash'])
                                budget -= 1
                                image_budget -= 1
                                replay_budget -= 1
                                if budget == 0:
                                    break
                            if budget == 0:
                                break
                        if budget == 0:
                            break  # lol

            # Finally, apply the filter.
            for test_results in test_runs:
                for run in test_results.runs[0]:
                    run.snapshots = [
                        s for s in run.snapshots if s['hash'] in hashes_to_keep
                    ]

            final_image_count = count_images()
            if init_image_count != final_image_count:
                did_prune = True
                print(f'reduced to {final_image_count} images')

    snapshots_dir = out_dir / 'snapshots'
    snapshots_dir.mkdir()
    # Each image is stored once, by hash, however many snapshots have it.
    to_store: dict[str, Path] = {}
    for test_results in test_runs:
        for run in test_results.runs[0]:
            for snapshot in run.snapshots:
                filename = f"{snapshot['hash']}{snapshot['path'].suffix}"
                to_store.setdefault(filename, snapshot['path'])
                snapshot['path'] = f'snapshots/{filename}'

    # Creating the files is most of the cost, which threads overlap (hard links
    # are no faster, on macOS at least).
    with ThreadPoolExecutor(8) as executor:
        list(
            executor.map(
                lambda item: shutil.copyfile(item[1], snapshots_dir / item[0]),
                to_store.items(),
            )
        )

    index_content = Path(f'{script_dir}/compare-resources/compare.html').read_text(
        'utf-8'
    )
    css = Path(f'{script_dir}/compare-resources/compare.css').read_text('utf-8')
    js = Path(f'{script_dir}/compare-resources/compare.js').read_text('utf-8')
    deps = Path(f'{script_dir}/compare-resources/pixelmatch.js').read_text('utf-8')

    add_rng_diff_commands(test_runs)

    # Remove unneeded data.
    for test_run in test_runs:
        for runs in test_run.runs:
            for run in runs:
                run.unexpected_gfx_frames = None
                run.unexpected_gfx_segments = None
                run.unexpected_gfx_segments_limited = None

    test_runs_as_json = ',\n'.join(test_run.to_json(indent=0) for test_run in test_runs)
    test_runs_as_json = '[\n' + test_runs_as_json + '\n]'
    # Escape '<' so arbitrary embedded text (stderr, roundtrip) can't terminate
    # the inline <script> block, e.g. a stray '</script>' in crash output.
    test_runs_as_json = test_runs_as_json.replace('<', '\\u003c')
    js = '\n'.join(
        [
            f'const __TEST_RUNS__ = {test_runs_as_json};',
            js,
        ]
    )

    if did_prune:
        run_ids = list(dict.fromkeys(t.workflow_run_id for t in test_runs))
        args = ' '.join(f'--workflow_run {id}' for id in run_ids)
        cmd = f'uv run python tests/compare_replays.py {args}'
        msg = f'The full report was too large to upload, so it has been reduced. To see the full report run this command locally:\\n\\t{cmd}'
        js += f'\nconsole.log("{msg}")'

    # Inject the templates first and the JS (which carries the arbitrary
    # embedded stderr/roundtrip text) last, so a later replace can't corrupt
    # that text if it happens to contain '// DEPS' or '/* CSS */'.
    result = index_content.replace('// DEPS', deps)
    result = result.replace('/* CSS */', css)
    result = result.replace('// JAVASCRIPT', js)
    out_path = Path(f'{out_dir}/index.html')
    out_path.write_text(result, 'utf-8')
    print(f'report written to {out_path}')


# TODO use webserver.mjs
def start_webserver():
    from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

    class Serv(BaseHTTPRequestHandler):
        def do_GET(self):
            if self.path == '/':
                self.path = '/index.html'
            path = default_out_dir / self.path[1:]

            file_to_open = None
            try:
                if path.exists():
                    file_to_open = open(path, 'rb')
                    self.send_response(200)
                    self.send_header('Cross-Origin-Embedder-Policy', 'require-corp')
                    self.send_header('Cross-Origin-Opener-Policy', 'same-origin')
            except:
                pass

            if not file_to_open:
                self.send_response(404)

            self.end_headers()
            if file_to_open:
                self.wfile.write(file_to_open.read())
                file_to_open.close()

    port = 8000
    httpd = ThreadingHTTPServer(('localhost', port), Serv)
    print(f'View report at: http://localhost:{port}')
    httpd.serve_forever()


if __name__ == '__main__' and sys.argv[1:] == ['--hash_images']:
    # A worker of hash_images: hashes the images listed on stdin, one per line.
    for line in sys.stdin:
        print(hash_image(line.rstrip('\n')))
elif __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--workflow_run', type=int, action='append')
    parser.add_argument('--local', type=dir_path, action='append')
    parser.add_argument('--dest', type=dir_path, default=default_out_dir)
    parser.add_argument('--repo', default='ZQuestClassic/ZQuestClassic')
    parser.add_argument('--start-server', action=argparse.BooleanOptionalAction)
    parser.add_argument('--token', default=os.environ.get('GITHUB_TOKEN'))
    args = parser.parse_args()

    if not args.workflow_run and not args.local:
        raise ArgumentTypeError('must provide at least one --workflow_run or --local')

    # TODO: push args.* to same array in argparse so that order is preserved.
    # first should always be baseline. For now, assume it is the workflow option.

    all_test_runs = []
    if args.workflow_run:
        print(f'collecting test runs from CI of {args.repo}')
        gh = GitHub(args.token)
        for run_id in args.workflow_run:
            print(f'=== collecting test runs from workflow run {run_id}')
            test_runs = collect_many_test_results_from_ci(gh, args.repo, run_id)

            print('found:')
            for test_results in test_runs:
                print(f' - {test_results.label}')
            all_test_runs.extend(test_runs)
    if args.local:
        for directory in args.local:
            print(f'=== collecting test runs from {directory}')
            test_runs = collect_many_test_results_from_dir(directory)

            print('found:')
            for test_results in test_runs:
                print(f' - {test_results.label}')
            all_test_runs.extend(test_runs)

    create_compare_report(all_test_runs, args.dest)
    if not is_ci and args.start_server:
        start_webserver()
