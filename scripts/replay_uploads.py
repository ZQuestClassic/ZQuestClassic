# Runs the replays that players uploaded via the replay upload service, as extra
# validation on top of the test suite's own replays.
#
# The originals are never modified, only copies of them. The replays known to update and
# assert cleanly are the "known good" replays, which CI asserts.
# scripts/replay_uploads_known_good_replays.json lists them, and pins each one to its
# baseline: the updated copy it was validated with, by sha256. The baselines are in a
# bucket of their own, as `<sha256>.zplay.xz`.
#
# In `.tmp/replay_uploads/<qst hash>/`:
#   <id>.zplay               the original
#   <id>-updated-main.zplay  the pinned baseline of a known good replay. A file here that
#                            isn't the pinned baseline is replaced with it before it is used
#   <id>-local-main.zplay    your own recording, made by --update
#   <id>-work-main.zplay     what --update records into. It replaces your recording only if
#                            the update passes
#
# Credentials go in `~/.aws/credentials` (ask Connor for a personal key):
#   [zc-replays]                 reads the originals. Needed to list them, and for
#                                --debug and any --update without --only_known_good.
#   [zc-replay-baselines]        reads the baselines. Enough for --only_known_good.
#   [zc-replay-baselines-write]  also uploads baselines, for --refresh_known_good and
#                                --update_known_good.
#
# List every uploaded replay, grouped by qst:
#
#   uv run python scripts/replay_uploads.py
#
# Check a change against the known good replays, graphics included. This downloads
# their qst files and any baseline you don't have yet, then asserts them with your
# build:
#
#   uv run python scripts/replay_uploads.py --assert --only_known_good
#
# The baselines are recorded on Linux x64, and a few replays draw slightly differently
# elsewhere. To rule that out, record your own on the commit before your change, then
# build your change and assert against your recordings:
#
#   uv run python scripts/replay_uploads.py --update --only_known_good
#   uv run python scripts/replay_uploads.py --assert --only_known_good --use_local_recordings
#
# Without --use_local_recordings, known good replays are always asserted against their
# pinned baselines. The other replays only have your recordings, so a plain --assert
# uses those, and skips the replays without one.
#
# Just download what an --assert would use, without running anything (ex: for
# scripts/measure_performance.py):
#
#   uv run python scripts/replay_uploads.py --download --only_known_good [--only <key> ...]
#
# Update every uploaded replay, known good or not. Many fail, for reasons nobody has
# looked into. --update accepts any graphical change, and fails only on a change of
# behavior (ex: an rng desync). It starts from the pinned baseline of a known good
# replay, and from the original of any other, so each one is checked against what the
# player recorded:
#
#   uv run python scripts/replay_uploads.py --update
#
# Debug why a replay can't be updated, or watch one. --debug checks that the version
# it was recorded with can update it, then bisects from that version to find the last
# build that can. For a 2.55 replay that only 3.0 plays differently, it prints a
# scripts/replay_rng_diff.py command to compare a 2.55 build against yours instead:
#
#   uv run python scripts/replay_uploads.py --debug <qst hash>/<id>.zplay
#   uv run python tests/run_replay_tests.py $PWD/.tmp/replay_uploads/<qst hash>/<id>-work-main.zplay --show
#
# The exit code is non-zero if any replay fails under --assert, or under --update with
# --only_known_good. A plain --update over every replay expects failures and exits 0.
#
# To re-record baselines after a change that intentionally alters gameplay or
# graphics, dispatch .github/workflows/replay-uploads-refresh.yml on your branch. Give
# it a failing CI run's id to re-record only what failed there (the report comment on a
# pull request has the command). It records on Linux x64 and commits the new pins. The
# local equivalent is below, but it uploads baselines recorded on your platform. Every
# replay must still pass, otherwise nothing is written: one that no longer passes is a
# bug to investigate, not something to drop silently.
#
#   uv run python scripts/replay_uploads.py --refresh_known_good [--only <key> ...]
#
# To rebuild the list from scratch, run the command below and commit the resulting
# json. New and re-uploaded replays are added, and failing ones dropped. A known
# good replay that was not uploaded again is updated from its baseline, not from
# the original, so that its baseline only changes when what it records does. A pin also
# records how much of the replay was validated, so that everyone runs the same thing
# after the player uploads a longer version; a replay whose newly uploaded part fails
# falls back to its previous pin, and keeps its baseline. No more than the first
# million frames of a replay are used (see max_frames), and nothing from where it sits
# idle for half an hour (see max_idle_frames).
#
#   uv run python scripts/replay_uploads.py --update --update_known_good
#
# .github/workflows/replay-uploads-update.yml does that once a week on Linux x64, in
# shards (--shard), and opens a pull request with the result. A shard writes only
# its own part of the list, for the workflow to put together, and runs with just the
# qst of each quest.
#
# Players upload more than can be run on every change, so a pin also says how much of
# its baseline to run: `assert_frames`, the frame an --assert or a --replay stops at,
# which is 0 for a replay that is skipped. (--full_length runs every baseline to its
# end; so does --update.) They are chosen by what code each replay covers that the test
# suite's own replays do not, to fit a set number of frames in total: see
# scripts/replay_uploads_coverage.py. That needs a second build, which counts the code
# that runs (cmake -DWANT_REPLAY_COVERAGE=ON, clang only), and plays both kinds of replay
# with it. Build zeditor and zscript too, which the test suite's auto tests need. Give the
# build to the rebuild above as --coverage_build_folder, or choose again for the list as
# it is:
#
#   uv run python scripts/replay_uploads.py --update_assert_frames --coverage_build_folder <folder>
#
# A shard of the rebuild only writes what it measured, to
# .tmp/replay_uploads_coverage.zip, since choosing takes every shard's.
#
# Two things keep a baseline trustworthy. First, --update records with the JIT and
# ZASM optimizer disabled. When building or refreshing the list, each replay that
# updates is then asserted with both enabled. Those that fail are asserted again with
# both disabled, and listed as likely JIT/optimizer bugs if they pass that way, or as
# replay bugs if not. Either way they are not known good. Second, baselines never
# contain raw key events (keys not bound to a game button, so whatever the player
# typed). They are removed when a copy is made and again before every --update, so a
# replay that needs them fails to update and can't become known good.
#
# CI (the "Replay uploads" jobs in .github/workflows/test.yml, Linux x64 only) runs
# --ci, which downloads just the pinned baselines and their qst files. It has no
# ~/.aws profile: it provides a key for the baselines bucket as AWS_ACCESS_KEY_ID /
# AWS_SECRET_ACCESS_KEY. That key cannot reach the originals, which still have their
# raw key events; that is why the baselines have their own bucket. A pull request
# from a fork gets no key, so its uploaded replays run only when a maintainer runs
# .github/workflows/replay-uploads-fork.yml for it.

import argparse
import csv
import functools
import hashlib
import io
import json
import lzma
import os
import shlex
import shutil
import subprocess
import sys
import traceback

from pathlib import Path

import archives
import boto3
import botocore.exceptions
import common
import database

script_dir = Path(os.path.dirname(os.path.realpath(__file__)))
root_dir = script_dir.parent
# Resolved, so these paths compare equal to the (resolved) paths in test results.
replays_dir = (root_dir / '.tmp/replay_uploads').resolve()

os.sys.path.append(str((root_dir / 'tests/lib').absolute()))
os.sys.path.append(str((root_dir / 'tests').absolute()))
import replay_helpers
import replay_uploads_coverage

from replays import ReplayTestResults, load_measured_quest_fps

channel = 'main'
updated_suffx = f'-updated-{channel}.zplay'
updated_suffix_no_ext = f'-updated-{channel}'
local_suffix = f'-local-{channel}.zplay'
work_suffix = f'-work-{channel}.zplay'
# What code each replay covers, as last measured with --coverage_build_folder.
coverage_file = root_dir / '.tmp/replay_uploads_coverage.zip'
# The test suite's own replays.
test_suite_dir = (root_dir / 'tests/replays').resolve()

parser = argparse.ArgumentParser(formatter_class=argparse.ArgumentDefaultsHelpFormatter)
parser.add_argument(
    '--update', action='store_true', help='Record all the replays with your build'
)
parser.add_argument(
    '--assert',
    action='store_true',
    help='Assert the known good replays against their pinned baselines, and the others against your own recordings',
    dest='assertmode',
)
parser.add_argument(
    '--download',
    action='store_true',
    help='Only download what an --assert would use, without running anything',
)
parser.add_argument(
    '--only_known_good',
    action='store_true',
    help='Filter out all replays that are not known to be good / update-able',
)
parser.add_argument(
    '--update_known_good',
    action='store_true',
    help='Rebuild the checked-in file for which replays are update-able from whatever passes',
)
parser.add_argument(
    '--refresh_known_good',
    action='store_true',
    help='Re-record the baselines of the known good replays. Fails if any no longer pass',
)
parser.add_argument(
    '--update_assert_frames',
    action='store_true',
    help='Choose again how much of each known good replay an --assert runs (its assert_frames), from the code each one covers. Needs --coverage_build_folder',
)
parser.add_argument(
    '--coverage_build_folder',
    help='The folder containing a zplayer built with WANT_REPLAY_COVERAGE. With --update_known_good, also choose the assert_frames of the rebuilt list',
)
parser.add_argument(
    '--full_length',
    action='store_true',
    help='Run every known good replay to the end of its baseline, whatever its assert_frames',
)
parser.add_argument(
    '--only',
    action='append',
    metavar='KEY',
    help='Only this replay (ex: <qst hash>/<id>.zplay); repeat for several. With --refresh_known_good, the other known good replays keep their pins',
)
parser.add_argument(
    '--use_local_recordings',
    action='store_true',
    help='Use your own recording (made by --update) of each known good replay that has one, instead of its pinned baseline',
)
parser.add_argument(
    '--known_good_file',
    type=Path,
    default=script_dir / 'replay_uploads_known_good_replays.json',
    help='The known good replays file to read and write',
)
parser.add_argument(
    '--test_results_folder',
    type=Path,
    default=root_dir / '.tmp/replay_uploads_test_results',
    help='Where to write the test results',
)
parser.add_argument(
    '--jit',
    action=argparse.BooleanOptionalAction,
    help='Enables JIT compilation. Defaults to off for --update, on for --assert',
)
parser.add_argument(
    '--optimize-zasm',
    action=argparse.BooleanOptionalAction,
    help='Enables the ZASM optimizer. Defaults to off for --update, on for --assert',
)
parser.add_argument(
    '--build_folder', help='The folder containing the zplayer executable to run'
)
parser.add_argument(
    '--ci',
    metavar='PLATFORM',
    help='Assert the known good replays the way CI does: download only their pinned baselines and qst files (never the originals, never the rest of a quest release), and fail if any does not pass. The value is passed on to run_replay_tests.py --ci (ex: ubuntu-22.04_x64)',
)
parser.add_argument(
    '--replay',
    action='store_true',
    help='Only play the replays back, without asserting what they record. A replay then fails only if it crashes or does not finish',
)
parser.add_argument(
    '--shard',
    help='Run only this part of the replays, ex: 2/4. Shards hold whole quests, and are balanced by how long they should take (by file size when not --only_known_good)',
)
parser.add_argument(
    '--extra_args',
    help='Passed on to run_replay_tests.py --extra_args: extra flags for zplayer (ex: "-replay-debug-corrupt-frame 300")',
)
parser.add_argument('--debug', help='Debug why the given replay cannot be updated')
parser.add_argument(
    '--coverage',
    action='store_true',
    help='Save CSV of replay coverage across all database quests, using uploaded replays and test replays',
)

# Both set by main().
args = None
db = None

# The bucket players' replays are uploaded to.
bucket = None

# The bucket of the known good baselines (see the header).
baselines_bucket_name = 'zc-replay-baselines'


def connect_bucket():
    global bucket

    bucket_name = 'zc-replays'
    boto3.setup_default_session(profile_name='zc-replays')
    s3 = boto3.resource(
        's3',
        region_name='nyc3',
        endpoint_url='https://nyc3.digitaloceanspaces.com',
    )
    bucket = s3.Bucket(bucket_name)


def prepare_and_get_replay_keys():
    connect_bucket()

    get_qst_keys_by_hash = db.get_qst_keys_by_hash()
    sizes_by_key = {obj.key: obj.size for obj in bucket.objects.all()}
    # Note: currently no plans to actual upload updated replays back to bucket.
    original_keys = [key for key in sizes_by_key if updated_suffx not in key]
    num_uploaded = len(original_keys)

    # The upload service only takes replays of quests in the database, but a
    # quest can leave it later.
    for qst_hash in sorted({key.split('/')[0] for key in original_keys}):
        if qst_hash not in get_qst_keys_by_hash:
            print(f'warning: no quest {qst_hash} in the database, skipping its replays')
    original_keys = [
        k for k in original_keys if k.split('/')[0] in get_qst_keys_by_hash
    ]

    # Shard first, so each shard downloads only what it runs.
    if args.shard:
        costs = {key: sizes_by_key[key] for key in original_keys}
        original_keys = get_shard(original_keys, costs, args.shard)
    wanted_keys = set(original_keys)
    sizes_by_key = {
        key: size
        for key, size in sizes_by_key.items()
        if key.replace(updated_suffx, '.zplay') in wanted_keys
    }

    print('All replays downloaded from the upload bucket\n')
    print(f'Directory: {replays_dir}')
    print(f'Total: {num_uploaded}')
    if args.shard:
        print(f'In shard {args.shard}: {len(original_keys)}')

    # Download everything. A replay can be re-uploaded with more frames appended
    # (same key), so also re-download any local copy whose size doesn't match.
    for key, size in sizes_by_key.items():
        # Don't clobber local update results with whatever is in the bucket.
        if updated_suffx in key:
            size = None
        download_replay(key, size)

    # Group replays by qst_hash.
    keys_by_qst_hash = {}
    for key in original_keys:
        qst_hash = key.split('/')[0]
        if qst_hash not in keys_by_qst_hash:
            keys_by_qst_hash[qst_hash] = []
        keys_by_qst_hash[qst_hash].append(key)

    # Copy qst files.
    for qst_hash in keys_by_qst_hash.keys():
        qst_key, qst_release = get_qst_keys_by_hash[qst_hash]
        # The rest of a release (music etc) is for watching a replay. A shard
        # is a CI job, which like the assert there runs with the qst alone.
        if not args.shard:
            db.download_release(qst_release)
        qst_path = db.download(qst_key)

        qst_replays_dir = replays_dir / qst_hash
        copied_qst_path = qst_replays_dir / f'{qst_hash}.qst'
        if not copied_qst_path.exists():
            shutil.copyfile(qst_path, copied_qst_path)

    return original_keys


def get_replay_path(key: str) -> Path:
    return replays_dir / key


def download_replay(key: str, size: int | None):
    path = get_replay_path(key)
    if path.exists():
        local_size = path.stat().st_size
        if size is None or local_size == size:
            return

        print(f'updating: {key} (re-uploaded, {local_size} -> {size} bytes)')
    else:
        print(f'downloading: {key}')

    path.parent.mkdir(exist_ok=True, parents=True)
    bucket.download_file(key, path)


def parse_meta_line(line: str) -> tuple[str, str]:
    # Not stripped: a meta line may have an empty value ("M qst_title ").
    _, meta_key, value = line.split(' ', 2)
    return meta_key, value


# Note: these avoid replay_helpers.read_replay_meta, which caches by path - but the
# files here change during a run.
def read_replay_meta(path: Path) -> dict[str, str]:
    """Reads just the leading meta lines, without loading the rest of the replay."""
    meta = {}
    with path.open(encoding='utf-8') as f:
        for line in f:
            if not line.startswith('M'):
                break
            meta_key, value = parse_meta_line(line.rstrip('\n'))
            meta[meta_key] = value
    return meta


def read_replay(path: Path) -> tuple[dict[str, str], list[str]]:
    """Returns tuple: meta, steps"""
    lines = path.read_text('utf-8').splitlines()
    meta = {}
    num_meta = 0
    while num_meta < len(lines) and lines[num_meta].startswith('M'):
        meta_key, value = parse_meta_line(lines[num_meta])
        meta[meta_key] = value
        num_meta += 1
    return meta, [l for l in lines[num_meta:] if l]


# A replay that sits idle for longer than this at its end (ex: the player paused and
# walked away for hours before closing the program) is cut off at its last step before
# the idling. Playback ends at the last step, so the idle frames are never run.
max_idle_tail_frames = 60 * 60 * 5

# A replay with this long between two of its steps (the player walked away, and
# came back) is cut off at the first such gap. Not as short as for the tail:
# this drops whatever was played after, and nothing can be dropped from the
# middle of a replay.
max_idle_frames = 60 * 60 * 30

# No more than this much of a replay is used (4.6 hours of play): a few of the
# hundreds of uploaded replays are several times longer, and took half of the
# time it takes to run all of them.
max_frames = 1_000_000


def get_step_frame(step: str) -> int:
    return int(step.split(' ', 2)[1])


# A key bound to a game button is recorded as that button, so a raw key step is an
# unbound key: a typed name, a cheat, a system key - or anything typed into the
# wrong window. None of it belongs in a baseline.
def is_raw_key_step(step: str) -> bool:
    # Some key names have spaces ("2 PAD"), so don't count the parts.
    parts = step.split(' ')
    return parts[0] in ('D', 'U') and len(parts) >= 4 and parts[2] == 'k'


def strip_raw_key_steps(steps: list[str]) -> list[str]:
    return [s for s in steps if not is_raw_key_step(s)]


# Rewrites the replay without its raw key steps. Returns how many were removed.
def strip_raw_key_steps_from_file(path: Path) -> int:
    meta, steps = read_replay(path)
    stripped = strip_raw_key_steps(steps)
    if len(stripped) == len(steps):
        return 0
    meta['length'] = len(stripped)
    lines = [f'M {k} {v}' for k, v in meta.items()] + stripped
    path.write_text('\n'.join(lines), 'utf-8')
    return len(steps) - len(stripped)


# The index of the last step up to `index` that isn't a quit, or -1.
def last_play_step(steps: list[str], index: int) -> int:
    while index >= 0 and steps[index].startswith('Q'):
        index -= 1
    return index


def get_replay_pin(key: str) -> dict:
    """The length (number of steps) and frames of the local copy of an uploaded replay."""
    meta, steps = read_replay(get_replay_path(key))
    # The api server only accepts a replay whose length meta matches its steps.
    pin = {'length': int(meta['length']), 'frames': int(meta['frames'])}

    last_index = last_play_step(steps, len(steps) - 1)
    if last_index < 0:
        return pin

    # End before the first long gap, or the limit.
    end_index = last_index
    for index in range(1, last_index + 1):
        frame = get_step_frame(steps[index])
        previous_frame = get_step_frame(steps[index - 1])
        if frame > max_frames or frame - previous_frame > max_idle_frames:
            end_index = last_play_step(steps, index - 1)
            break
    if end_index < 0:
        end_index = last_index

    end_frame = get_step_frame(steps[end_index])
    if end_index < last_index or pin['frames'] - end_frame > max_idle_tail_frames:
        pin = {'length': end_index + 1, 'frames': end_frame}

    return pin


def get_updated_key(key: str):
    return key.replace('.zplay', updated_suffx)


def get_updated_path(key: str) -> Path:
    return get_replay_path(get_updated_key(key))


def get_local_path(key: str) -> Path:
    return get_replay_path(key.replace('.zplay', local_suffix))


def get_work_path(key: str) -> Path:
    return get_replay_path(key.replace('.zplay', work_suffix))


# For scripts that use a few of these replays, to say how to get one that is missing.
def get_download_hint(path: Path) -> str | None:
    """How to get this file, or None if it is not one of an uploaded replay."""
    path = path.resolve()
    if not path.is_relative_to(replays_dir):
        return None

    command = 'uv run python scripts/replay_uploads.py'
    name = path.relative_to(replays_dir).as_posix()
    if name.endswith(updated_suffx):
        key = name.replace(updated_suffx, '.zplay')
        command += f' --download --only_known_good --only {key}'
    return f'to download it, run: {command}'


def read_updated_replay_pin(path: Path) -> dict | None:
    meta = read_replay_meta(path)
    if 'replay_upload_length' not in meta:
        return None
    return {
        'length': int(meta['replay_upload_length']),
        'frames': int(meta['replay_upload_frames']),
    }


def baseline_sha(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


# Whether any commit of the known good file (on any branch, so that this holds
# with an older commit checked out too) pinned a replay to this baseline, which
# tells a stale local copy from one recorded locally.
def was_pinned_baseline(sha: str) -> bool:
    try:
        return bool(
            subprocess.check_output(
                ['git', 'log', '--all', '--format=%h', '-1', f'-S{sha}', '--', args.known_good_file],
                cwd=root_dir,
                stderr=subprocess.DEVNULL,
            ).strip()
        )
    except (subprocess.CalledProcessError, OSError):
        return False


def baseline_bucket_key(sha: str) -> str:
    return f'{sha}.zplay.xz'


# Connects to the baselines bucket with the first of these that exists: a
# profile in ~/.aws/credentials (the write profile reads too), or the key in
# the environment, which is how CI provides it.
@functools.cache
def get_baselines_bucket(write: bool = False):
    profile_names = ['zc-replay-baselines-write']
    if not write:
        profile_names.insert(0, 'zc-replay-baselines')
    available = boto3.session.Session().available_profiles
    profile_name = next((n for n in profile_names if n in available), None)
    if profile_name:
        session = boto3.session.Session(profile_name=profile_name)
    elif os.environ.get('AWS_ACCESS_KEY_ID'):
        session = boto3.session.Session()
    else:
        raise Exception(
            f'no [{profile_names[0]}] profile in ~/.aws/credentials (see the top of this script), and no AWS_ACCESS_KEY_ID in the environment'
        )
    s3 = session.resource(
        's3',
        region_name='nyc3',
        endpoint_url='https://nyc3.digitaloceanspaces.com',
    )
    return s3.Bucket(baselines_bucket_name)


# Uploads the baseline of each replay to the bucket (unless it is already there),
# and returns each replay's baseline sha. Objects are named by content, so a
# baseline is never overwritten and every version of the known good file keeps
# pointing at exactly what it was validated with.
def upload_baselines(paths: list[Path]) -> dict[Path, str]:
    writable_bucket = get_baselines_bucket(write=True)
    existing_keys = {obj.key for obj in writable_bucket.objects.all()}
    shas = {}
    num_uploaded = 0
    for path in paths:
        sha = baseline_sha(path)
        shas[path] = sha
        key = baseline_bucket_key(sha)
        if key in existing_keys:
            continue

        # xz makes these about 40% smaller than gzip does, and every CI run
        # downloads all of them.
        try:
            writable_bucket.put_object(Key=key, Body=lzma.compress(path.read_bytes()))
        except botocore.exceptions.ClientError as e:
            if e.response['Error']['Code'] == 'AccessDenied':
                raise Exception(
                    'the bucket key cannot write (see the top of this script for the [zc-replay-baselines-write] profile)'
                ) from e
            raise
        num_uploaded += 1

    print(
        f'Uploaded {num_uploaded} baselines ({len(paths) - num_uploaded} were already in the bucket)'
    )
    return shas


def download_baseline(sha: str, path: Path):
    buf = io.BytesIO()
    try:
        get_baselines_bucket().download_fileobj(baseline_bucket_key(sha), buf)
    except botocore.exceptions.ClientError as e:
        if e.response['Error']['Code'] == '404':
            raise Exception(
                f'baseline {sha} for {path.name} is not in the bucket (it is written by --refresh_known_good / --update_known_good)'
            )
        raise
    data = lzma.decompress(buf.getvalue())
    if hashlib.sha256(data).hexdigest() != sha:
        raise Exception(f'baseline {sha} is corrupt in the bucket')
    path.parent.mkdir(exist_ok=True, parents=True)
    path.write_bytes(data)


# Makes a copy of an uploaded replay from the original, to update.
#
# If `pin` is given, only that much of the uploaded replay is used. Replays are
# append-only (the api server rejects any re-upload that changes existing steps),
# so a pin always recreates exactly the replay that was previously validated, no
# matter how much has been uploaded since. Without a pin, the whole replay is used.
def init_updated_replay(key: str, pin: dict | None, updated_replay_path: Path):
    original_replay_path = get_replay_path(key)
    if not pin:
        pin = get_replay_pin(key)

    meta, steps = read_replay(original_replay_path)
    if len(steps) < pin['length']:
        raise Exception(f'{key} has fewer steps than its pin: {pin}')

    qst_hash = key.split('/')[0]
    meta['debug'] = 'true'  # Not all uploaded replays are in debug mode.
    meta['qst'] = f'{qst_hash}.qst'
    meta['replay_upload_key'] = key
    meta['replay_upload_length'] = pin['length']
    meta['replay_upload_frames'] = pin['frames']
    # The pin counts the original's steps; the copy has fewer once the raw key
    # steps are gone.
    steps = strip_raw_key_steps(steps[: pin['length']])
    meta['length'] = len(steps)
    meta['frames'] = pin['frames']

    new_lines = []
    for meta_key, value in meta.items():
        new_lines.append(f'M {meta_key} {value}')
    new_lines.extend(steps)

    updated_replay_path.write_text('\n'.join(new_lines), 'utf-8')


# Whether the file is just what init_updated_replay makes: a copy of the original that
# no update has recorded anything into.
def is_unrecorded_copy(key: str, path: Path) -> bool:
    original_path = get_replay_path(key)
    pin = read_updated_replay_pin(path)
    if not pin or not original_path.exists():
        return False
    _, steps = read_replay(path)
    _, original_steps = read_replay(original_path)
    return strip_raw_key_steps(steps) == strip_raw_key_steps(
        original_steps[: pin['length']]
    )


# --update used to record into the file that is now only for the pinned baseline. Moves
# such a recording to where they go now, unless there is a newer one there.
def move_old_local_recording(key: str):
    path = get_updated_path(key)
    local_path = get_local_path(key)
    if not path.exists() or local_path.exists():
        return
    if is_unrecorded_copy(key, path) or was_pinned_baseline(baseline_sha(path)):
        return
    path.rename(local_path)
    print(
        f'{path.relative_to(replays_dir)} is not a pinned baseline, so it was moved to {local_path.name} (use it with --use_local_recordings)'
    )


def ensure_pinned_baseline(key: str, pin: dict):
    path = get_updated_path(key)
    if path.exists():
        if baseline_sha(path) == pin['baseline']:
            return
        move_old_local_recording(key)
    print(f'downloading baseline: {key}')
    download_baseline(pin['baseline'], path)


# Gets the file to run for each replay (see the header for what the files are). A
# replay with nothing to assert against is left out.
def prepare_replay_paths(keys: list[str], known_good: dict) -> dict[str, Path]:
    paths = {}
    for key in keys:
        pin = known_good.get(key)

        if args.update_known_good or args.refresh_known_good:
            # These make the baselines, so they record right into them. Made anew from
            # the original, a replay would differ from its baseline in when and with
            # what version it was updated, if in nothing else, and so get a new baseline
            # with every update of the list. So that is only for a new replay, or one
            # that more was uploaded of.
            if pin and (
                args.only_known_good
                or get_replay_pin(key)
                == {'length': pin['length'], 'frames': pin['frames']}
            ):
                ensure_pinned_baseline(key, pin)
            else:
                move_old_local_recording(key)
                init_updated_replay(key, None, get_updated_path(key))
            paths[key] = get_updated_path(key)
            continue

        if pin:
            ensure_pinned_baseline(key, pin)
        else:
            move_old_local_recording(key)

        if args.update:
            # Never from an earlier recording: that would check the replay against
            # whatever build made it, which may have played it differently than the
            # player did.
            paths[key] = get_work_path(key)
            if pin:
                shutil.copyfile(get_updated_path(key), paths[key])
            else:
                init_updated_replay(key, None, paths[key])
        elif pin and not args.use_local_recordings:
            paths[key] = get_updated_path(key)
        elif get_local_path(key).exists():
            paths[key] = get_local_path(key)
        elif pin:
            paths[key] = get_updated_path(key)
        elif args.replay:
            # Nothing is asserted, so a copy of the original will do.
            paths[key] = get_work_path(key)
            init_updated_replay(key, None, paths[key])

    return paths


# Puts back the copy of a known good replay that was validated before, after the
# rest of what was uploaded failed to update. That is its pinned baseline, not a
# new copy of that much of the original: a new copy differs from the baseline in
# when and with what version it was updated, so the replay would get a new
# baseline each time the list is rebuilt though nothing it records changed.
def restore_previous_pin(key: str, pin: dict, updated_replay_path: Path):
    if pin.get('baseline'):
        print(f'downloading baseline: {key}')
        download_baseline(pin['baseline'], updated_replay_path)
    else:
        init_updated_replay(
            key,
            {'length': pin['length'], 'frames': pin['frames']},
            updated_replay_path,
        )


def run_replays_process(
    run_args: list, test_results_folder: Path = None, root_replays_folder: Path = None
):
    if test_results_folder is None:
        test_results_folder = args.test_results_folder
    if test_results_folder.exists():
        shutil.rmtree(test_results_folder)
    test_results_folder.parent.mkdir(parents=True, exist_ok=True)
    # There can be hundreds of replay paths here, which blows past Windows'
    # ~32k command line limit, so pass them in a response file instead.
    args_path = test_results_folder.parent / f'{test_results_folder.name}_args.txt'
    # argparse reads the response file as utf-8.
    args_path.write_text('\n'.join(str(arg) for arg in run_args), encoding='utf-8')
    # The exit code is not checked: a failing replay is reported through
    # test_results.json, and the caller decides what to do about it.
    subprocess.run(
        [
            sys.executable,
            root_dir / 'tests/run_replay_tests.py',
            '--test_results_folder',
            test_results_folder,
            '--root_replays_folder',
            root_replays_folder or replays_dir,
            f'@{args_path}',
        ]
    )
    test_results_json = json.loads(
        (test_results_folder / 'test_results.json').read_text('utf-8')
    )
    test_results = ReplayTestResults(**test_results_json)
    return test_results


def run_replays_process_with_version(zc_version, args):
    release_platform = common.get_release_platform()
    build_folder = archives.download(zc_version, release_platform)
    if release_platform == 'mac':
        zc_app_path = next(build_folder.glob('*.app'))
        build_folder = zc_app_path / 'Contents/Resources'
    return run_replays_process([*args, '--build_folder', build_folder])


# Maps each known good replay to its pin: how much of the replay was validated
# (see init_updated_replay).
def get_known_good_replays() -> dict[str, dict]:
    return json.loads(args.known_good_file.read_text())


# Asserts replays with the build that counts the code that runs. Returns the snapshots of
# what each one covers at set frames (see scripts/replay_uploads_coverage.py), by path, and
# the paths of those with none: a replay that does not pass with that build is left out,
# since what it covered is then not what CI runs.
def play_with_coverage(
    run_args: list, name: str, root_replays_folder: Path = None
) -> tuple[dict[Path, list], list[Path]]:
    folder = args.test_results_folder.with_name(f'{args.test_results_folder.name}_{name}')
    snapshots_dir = folder.with_name(f'{folder.name}_snapshots')
    if snapshots_dir.exists():
        shutil.rmtree(snapshots_dir)
    snapshots_dir.mkdir(parents=True)
    # run_replay_tests.py splits --extra_args on spaces.
    if ' ' in str(snapshots_dir):
        raise Exception(f'needs a path without spaces: {snapshots_dir}')

    test_results = run_replays_process(
        [
            '--assert',
            '--no_report_on_failure',
            '--build_folder',
            args.coverage_build_folder,
            f'--extra_args=-replay-coverage-dir {snapshots_dir}',
            *run_args,
        ],
        folder,
        root_replays_folder,
    )
    by_name = replay_uploads_coverage.read_snapshots(snapshots_dir)
    shutil.rmtree(snapshots_dir)
    snapshots = {}
    missing = []
    for path, passed in get_run_outcomes(test_results).items():
        if passed and path.stem in by_name:
            snapshots[path] = by_name[path.stem]
        else:
            missing.append(path)
    return snapshots, missing


# Measures what the given updated copies cover, and what the test suite's replays do (for
# a shard, its share of them), which is how much of the uploaded ones is worth running.
# Writes it all to `coverage_file`, and returns it by replay key.
def measure_coverage(original_keys: list[str], updated_paths: list[Path]) -> dict:
    coverage = {}
    # With no paths, run_replay_tests.py would run every replay in replays_dir instead.
    if updated_paths:
        snapshots, _ = play_with_coverage(updated_paths, 'coverage')
        for key, path in zip(original_keys, updated_paths):
            if path in snapshots:
                coverage[key] = snapshots[path]
        print_failing_replays(
            'These replays did not pass with the coverage build, so what they cover is not known:',
            [p for k, p in zip(original_keys, updated_paths) if k not in coverage],
        )

    # Without these the choice only runs more than it has to.
    try:
        snapshots, missing = play_with_coverage(
            ['--shard', args.shard] if args.shard else [],
            'coverage_test_suite',
            test_suite_dir,
        )
    except Exception:
        print('warning: could not measure what the test suite covers:')
        traceback.print_exc()
    else:
        for path, s in snapshots.items():
            name = path.relative_to(test_suite_dir).as_posix()
            # Only what it covers by its end matters: CI runs it in full.
            coverage[f'{replay_uploads_coverage.test_suite_prefix}{name}'] = s[-1:]
        if missing:
            print(
                'These replays of the test suite did not pass with the coverage build, so what they cover is not counted:'
            )
            for path in missing:
                print(f'  {path.relative_to(test_suite_dir)}')

    coverage_file.parent.mkdir(parents=True, exist_ok=True)
    replay_uploads_coverage.write_coverage(coverage, coverage_file)
    print(f'Wrote what {len(coverage)} replays cover to {coverage_file}')
    return coverage


# Chooses the assert_frames of every known good replay in the list, given what each one
# covers, and writes the list back. `previous` is the list the choice was last made
# for, which it stays close to.
def write_assert_frames(coverage: dict, previous: dict[str, dict]):
    known_good, summary = replay_uploads_coverage.choose_assert_frames(
        get_known_good_replays(), coverage, previous
    )
    args.known_good_file.write_text(json.dumps(known_good, indent=2))
    print(summary)


def run_replays():
    if args.update:
        mode = 'update'
    elif args.replay:
        mode = 'replay'
    else:
        mode = 'assert'

    known_good = get_known_good_replays()
    assert_frames = {}
    if args.only_known_good and args.only:
        unknown = [k for k in args.only if k not in known_good]
        if unknown:
            print(f'Not known good replays: {", ".join(unknown)}')
            sys.exit(1)
    if args.only_known_good:
        # Only the pinned baselines and their qst files are needed (not the
        # originals, nor whole quest releases), which is what lets a refresh
        # run in CI.
        wanted_keys = args.only or list(known_good)
        # An assert or a playback runs only as much of each replay as its pin
        # says, and so none of some (unless asked for by name).
        if mode != 'update' and not args.full_length and not args.update_assert_frames:
            assert_frames = {key: replay_uploads_coverage.get_assert_frames(known_good[key]) for key in wanted_keys}
            if not args.only:
                wanted_keys = [key for key in wanted_keys if assert_frames[key]]
        # Shard first, so each shard downloads only what it runs.
        if args.shard:
            costs = {
                key: estimate_seconds(
                    key, assert_frames.get(key, known_good[key]['frames'])
                )
                for key in wanted_keys
            }
            wanted_keys = get_shard(wanted_keys, costs, args.shard)
        original_keys = prepare_known_good_replays(wanted_keys)
        # A known good replay whose quest went missing from the database would
        # otherwise drop out of CI, or of a refresh, without anyone noticing.
        if (args.ci or args.refresh_known_good) and len(original_keys) < len(
            wanted_keys
        ):
            print(
                f'{len(wanted_keys) - len(original_keys)} known good replays could not be prepared (see the warnings above)'
            )
            sys.exit(1)
    else:
        original_keys = prepare_and_get_replay_keys()
        exclude_keys = [
            # This replay has an RNG desync even when played in the same release it was made in.
            # Warrants further investigation.
            'DFA6082440977B8C2C0BD323D17068C4/f064251f-0507-44ef-8cc3-42c0c71dd979.zplay'
        ]
        original_keys = [key for key in original_keys if key not in exclude_keys]
        if args.only:
            original_keys = [k for k in original_keys if k in args.only]

    num_wanted = len(original_keys)
    paths_by_key = prepare_replay_paths(original_keys, known_good)
    original_keys = list(paths_by_key)
    updated_paths = list(paths_by_key.values())
    summary = None
    if mode != 'update':
        num_local = sum(1 for p in updated_paths if p.name.endswith(local_suffix))
        num_pinned = sum(1 for p in updated_paths if p.name.endswith(updated_suffx))
        summary = f'Using {num_pinned} pinned baselines and {num_local} local recordings'
        num_skipped = num_wanted - len(original_keys)
        if num_skipped:
            summary += f' (skipped {num_skipped} replays that have neither)'
        print(summary, flush=True)

    if args.download:
        for path in updated_paths:
            print(path)
        if not updated_paths:
            sys.exit(1)
        return

    if args.update_assert_frames:
        write_assert_frames(measure_coverage(original_keys, updated_paths), known_good)
        return

    # Baselines are recorded with the plain interpreter, so a JIT or optimizer bug can't
    # end up in them.
    use_jit = args.jit if args.jit is not None else mode != 'update'
    use_optimize_zasm = (
        args.optimize_zasm if args.optimize_zasm is not None else mode != 'update'
    )
    build_args = ['--build_folder', args.build_folder] if args.build_folder else []

    run_args = [f'--{mode}', *build_args]
    if args.ci:
        run_args += ['--ci', args.ci, '--retries=1', '--prune_test_results']
    if not use_jit:
        run_args.append('--no-jit')
    if not use_optimize_zasm:
        run_args.append('--no-optimize-zasm')
    if args.extra_args:
        run_args.append(f'--extra_args={args.extra_args}')
    # No effect on a replay that runs in full.
    for key, path in paths_by_key.items():
        if assert_frames.get(key):
            name = path.relative_to(replays_dir).as_posix()
            run_args.append(f'--frame={name}={assert_frames[key]}')
    # With no paths, run_replay_tests.py would run every replay in replays_dir instead.
    if not updated_paths:
        print('No replays to run')
        sys.exit(1)

    if args.update:
        num_stripped = [strip_raw_key_steps_from_file(p) for p in updated_paths]
        num_files = sum(1 for n in num_stripped if n)
        if num_files:
            print(
                f'Removed {sum(num_stripped)} raw key steps from {num_files} replays before updating',
                flush=True,
            )

    test_results = run_replays_process([*run_args, *updated_paths])
    outcomes = get_run_outcomes(test_results)

    if args.update_known_good:
        # A known good replay may fail only in what was uploaded since it was pinned
        # (ex: a later play session that doesn't play back). Rather than drop it, fall
        # back to the part that was validated before.
        previous_known_good = get_known_good_replays()
        retry_paths = []
        for key, path in zip(original_keys, updated_paths):
            pin = previous_known_good.get(key)
            # Without the original (the set was prepared from its baselines
            # alone) there is nothing to cut a shorter copy from.
            if outcomes.get(path) or not pin or not get_replay_path(key).exists():
                continue
            previous_pin = {'length': pin['length'], 'frames': pin['frames']}
            if previous_pin != read_updated_replay_pin(path):
                restore_previous_pin(key, pin, path)
                retry_paths.append(path)
        if retry_paths:
            retry_test_results = run_replays_process(
                [*run_args, *retry_paths],
                args.test_results_folder.with_name(
                    f'{args.test_results_folder.name}_previous_pin'
                ),
            )
            retry_outcomes = get_run_outcomes(retry_test_results)
            outcomes.update(retry_outcomes)
            print_failing_replays(
                'These replays failed to update in full, so they keep their previous known good length:',
                [p for p in retry_paths if retry_outcomes.get(p)],
            )

    # A replay that did not run at all is a failure too.
    failing_paths = [p for p in updated_paths if not outcomes.get(p)]
    if args.update and not (args.update_known_good or args.refresh_known_good):
        num_recorded = 0
        for key, path in paths_by_key.items():
            if outcomes.get(path):
                path.replace(get_local_path(key))
                num_recorded += 1
        print(
            f'Saved {num_recorded} local recordings (to assert against them, use `--assert --use_local_recordings`)'
        )
    print_failing_replays(
        'These replays failed (to debug, use `--debug replay/path.zplay`):',
        failing_paths,
    )
    # Again, as the output of the run is long.
    if summary:
        print(summary)

    if args.update_known_good or args.refresh_known_good:
        passed_paths = [p for p in updated_paths if outcomes.get(p)]
        jit_passed = assert_with_jit(passed_paths, build_args)

        if args.refresh_known_good:
            dropped_paths = [p for p in updated_paths if p not in jit_passed]
            if dropped_paths:
                print_failing_replays(
                    'These known good replays no longer pass, so the known good replays were not refreshed (investigate, or drop them with `--update --update_known_good`):',
                    dropped_paths,
                )
                sys.exit(1)

        write_known_good(original_keys, updated_paths, jit_passed)

        if args.update_known_good and args.coverage_build_folder:
            good = [
                (k, p) for k, p in zip(original_keys, updated_paths) if p in jit_passed
            ]
            # The list is rebuilt either way. Replays with nothing measured keep the
            # assert_frames they had, and new ones run in full.
            try:
                coverage = measure_coverage([k for k, _ in good], [p for _, p in good])
            except Exception:
                print('warning: could not measure what the replays cover:')
                traceback.print_exc()
                coverage = {}
            if not args.shard:
                write_assert_frames(coverage, previous_known_good)
    elif failing_paths:
        # Plain --update over every uploaded replay is expected to have failures
        # (the ones that are not known good), so that is not an error.
        if mode == 'assert' or args.only_known_good:
            sys.exit(1)
    else:
        print('All replays passed')


# Asserts the given (freshly updated) replays with the JIT and ZASM optimizer
# enabled, and returns the ones that pass. Only those can be trusted as known good.
def assert_with_jit(updated_ok_paths: list[Path], build_args: list[str]) -> set[Path]:
    jit_passed = set()
    # Flags that change what the game does must apply to the check as well as
    # to the recording.
    if args.extra_args:
        build_args = [*build_args, f'--extra_args={args.extra_args}']
    # With no paths, run_replay_tests.py would run every test replay instead.
    if updated_ok_paths:
        jit_test_results = run_replays_process(
            ['--assert', '--no_report_on_failure', *build_args, *updated_ok_paths],
            args.test_results_folder.with_name(f'{args.test_results_folder.name}_jit'),
        )
        jit_passed = get_passed_paths(jit_test_results)
    jit_failing_paths = [p for p in updated_ok_paths if p not in jit_passed]

    # Assert those again without the JIT and optimizer, to tell apart JIT or
    # optimizer bugs from replays that just don't assert right after updating.
    nojit_passed = set()
    if jit_failing_paths:
        nojit_test_results = run_replays_process(
            [
                '--assert',
                '--no_report_on_failure',
                *build_args,
                '--no-jit',
                '--no-optimize-zasm',
                *jit_failing_paths,
            ],
            args.test_results_folder.with_name(
                f'{args.test_results_folder.name}_nojit'
            ),
        )
        nojit_passed = get_passed_paths(nojit_test_results)
    print_failing_replays(
        'These replays updated, but then failed with the JIT and ZASM optimizer enabled, and passed without them (likely a JIT or optimizer bug):',
        [p for p in jit_failing_paths if p in nojit_passed],
    )
    print_failing_replays(
        'These replays updated, but then failed to assert even without the JIT and ZASM optimizer (likely a replay bug):',
        [p for p in jit_failing_paths if p not in nojit_passed],
    )
    return jit_passed


def write_known_good(
    original_keys: list[str], updated_paths: list[Path], good_paths: set[Path]
):
    good_paths = [p for p in updated_paths if p in good_paths]
    # Nothing passing means something is broken (ex: the build), not that every
    # replay is bad - so keep the existing list.
    if not good_paths:
        print('No replays passed, so not updating the known good replays')
        sys.exit(1)

    # Before the file is written, so it never points at a missing baseline.
    shas = upload_baselines(good_paths)

    # A refresh of some replays (--only) leaves the others' pins as they are;
    # --update_known_good rebuilds the list from what ran (for a shard, that
    # is only its part of the list).
    known_good = get_known_good_replays() if args.refresh_known_good else {}
    for index, path in enumerate(updated_paths):
        if path in shas:
            key = original_keys[index]
            pin = {**read_updated_replay_pin(path), 'baseline': shas[path]}
            # A refreshed baseline is as long as the one it replaces, so how much of
            # it to run holds. A rebuilt list has that chosen for it afterwards.
            previous = known_good.get(key, {})
            if 'assert_frames' in previous and previous['frames'] == pin['frames']:
                pin['assert_frames'] = previous['assert_frames']
            known_good[key] = pin
    known_good = dict(sorted(known_good.items()))
    args.known_good_file.write_text(json.dumps(known_good, indent=2))
    print(f'Wrote {len(known_good)} known good replays to {args.known_good_file}')


# The success of every replay that ran, by path.
def get_run_outcomes(test_results: ReplayTestResults) -> dict[Path, bool]:
    # A replay may have been retried; its last run is the one that counts.
    success_by_path = {}
    for runs in test_results.runs:
        for run in runs:
            success_by_path[Path(run.path).resolve()] = run.success
    return success_by_path


def get_passed_paths(test_results: ReplayTestResults) -> set[Path]:
    return {p for p, success in get_run_outcomes(test_results).items() if success}


# Gets the qst of each of these known good replays. Unlike prepare_and_get_replay_keys,
# this never lists or downloads the originals (there is nothing to assert in them),
# and takes only the qst from the quest's release (not its music etc). Returns the
# keys of the replays that have their qst.
def prepare_known_good_replays(wanted_keys: list[str]) -> list[str]:
    qst_keys_by_hash = db.get_qst_keys_by_hash()

    keys = []
    unavailable_qst_hashes = set()
    for key in wanted_keys:
        qst_hash = key.split('/')[0]
        if qst_hash in unavailable_qst_hashes:
            continue
        copied_qst_path = replays_dir / qst_hash / f'{qst_hash}.qst'
        if not copied_qst_path.exists():
            if qst_hash not in qst_keys_by_hash:
                print(f'warning: no quest {qst_hash} in the database, skipping {key}')
                unavailable_qst_hashes.add(qst_hash)
                continue
            qst_key, _ = qst_keys_by_hash[qst_hash]
            qst_path = db.download(qst_key)
            # The hash is the qst's md5, so this catches a changed release too.
            if hashlib.md5(qst_path.read_bytes()).hexdigest().upper() != qst_hash:
                print(f'warning: {qst_key} does not hash to {qst_hash}, skipping {key}')
                unavailable_qst_hashes.add(qst_hash)
                continue
            copied_qst_path.parent.mkdir(exist_ok=True, parents=True)
            shutil.copyfile(qst_path, copied_qst_path)

        keys.append(key)

    return keys


# How long CI takes to run this many frames of a known good replay, going by how
# fast its quest ran there before (tests/replay_fps.json). Quests differ too much
# to go by frames alone: some run at 5000 fps, others at under 1000. A quest that
# was never measured gets the median.
def estimate_seconds(key: str, frames: int) -> float:
    fps_by_quest, default = load_measured_quest_fps()
    return frames / fps_by_quest.get(key.split('/')[0], default)


# Splits the replays into `count` shards that take about as long as each
# other, going by each replay's cost, and returns the one at `index`
# (1-based). Same greedy packing as
# the test suite uses, largest first and each into the lightest shard so far,
# but of whole quests: a quest's replays stay together, so that only one shard
# has to download its qst.
#
# The cost of a known good replay is how long it should take (estimate_seconds).
def get_shard(keys: list[str], costs: dict[str, float], shard: str) -> list[str]:
    index, count = (int(s) for s in shard.split('/'))
    if index > count or index <= 0 or count <= 0:
        raise ValueError('invalid --shard')

    keys_by_qst = {}
    for key in keys:
        keys_by_qst.setdefault(key.split('/')[0], []).append(key)
    qst_costs = {qst: sum(costs[k] for k in ks) for qst, ks in keys_by_qst.items()}

    shards = [[] for _ in range(count)]
    loads = [0] * count
    # Ties broken by name, so that every shard works out the same split.
    for qst in sorted(keys_by_qst, key=lambda q: (-qst_costs[q], q)):
        i = loads.index(min(loads))
        shards[i] += keys_by_qst[qst]
        loads[i] += qst_costs[qst]
    return shards[index - 1]


def print_failing_replays(header: str, paths: list[Path]):
    if not paths:
        return

    print(f'{header}\n')
    for path in paths:
        meta = replay_helpers.read_replay_meta(path)
        title = meta.get('qst_title', meta['qst'])
        print(path.relative_to(replays_dir))
        print(title)
        print()


# https://docs.google.com/spreadsheets/d/1BD0wsO2fDpvZDMgI9-wwgcLKNqCc7j8e8ZLJlfNdTz8/edit?gid=0#gid=0&fvid=2018909849
def make_coverage_csv():
    known_good = get_known_good_replays()
    original_keys = prepare_and_get_replay_keys()

    replays_by_qst_hash = {}
    for key in original_keys:
        path = get_replay_path(key)
        meta = replay_helpers.read_replay_meta(path)

        qst_hash = meta['qst_hash']
        if qst_hash not in replays_by_qst_hash:
            replays_by_qst_hash[qst_hash] = []
        replays_by_qst_hash[qst_hash].append(path)

    quests = db.quests
    quests.sort(
        key=lambda x: x.rating_score if x.rating_score != None else -1, reverse=True
    )

    test_replay_datas = []
    for path in (root_dir / 'tests/replays').rglob('*.zplay'):
        if 'playground' in str(path):
            continue
        if path.parent.name == 'auto':
            continue
        if 'z3' in str(path):
            continue
        if 'misc' in str(path):
            continue

        meta = replay_helpers.read_replay_meta(path)
        qst_hash = meta.get('qst_hash')
        title = meta.get('qst_title')

        if 'nargads_trail_crystal_crusades' in str(path):
            title = "Nargad's Trail: Crystal Crusades"
        if 'demosp' in str(path):
            title = 'Demo Quest SP'
        if 'new2013' in str(path):
            title = 'New Quest 2013'

        d = next(
            (
                d
                for d in test_replay_datas
                if (title and d['title'] == title)
                or (qst_hash and d['hash'] == qst_hash)
            ),
            None,
        )
        if not d:
            d = {'title': title, 'hash': qst_hash, 'paths': []}
            test_replay_datas.append(d)
        d['paths'].append(path)

    rows = []
    for quest in quests:
        replay_paths = []
        hashes = []

        for rls in quest.releases:
            if not rls.resource_hashes:
                continue

            for i, r in enumerate(rls.resources):
                if r.lower().endswith('.qst'):
                    h = rls.resource_hashes[i]
                    paths = replays_by_qst_hash.get(h, [])
                    replay_paths.extend(paths)
                    hashes.append(h)

        replay_paths = set(replay_paths)

        frames = 0
        frames_good = 0
        for path in replay_paths:
            meta = replay_helpers.read_replay_meta(path)
            frames += meta['frames']
            if str(path.relative_to(replays_dir)) in known_good:
                frames_good += meta['frames']

        test_replay_data = next(
            (
                d
                for d in test_replay_datas
                if d['title'] == quest.name or d['hash'] in hashes
            ),
            None,
        )
        if test_replay_data:
            for path in test_replay_data['paths']:
                meta = replay_helpers.read_replay_meta(path)
                frames += meta['frames']
                frames_good += meta['frames']
            test_replay_datas.remove(test_replay_data)

        version = quest.data.get('zcVersion', '')
        if version.startswith('1.92'):
            version = '1.92'
        elif version.startswith('2.50'):
            version = '2.50'

        url = quest.data.get('projectUrl', '')
        frames_minutes = '{0:.1f}'.format(frames / 60 / 60)
        frames_good_minutes = '{0:.1f}'.format(frames_good / 60 / 60)
        rows.append(
            [
                quest.name,
                url,
                version,
                len(replay_paths),
                frames_minutes,
                frames_good_minutes,
            ]
        )

    if test_replay_datas:
        print('warning: unused test replays')
        for d in test_replay_datas:
            print(d)

    path = root_dir / '.tmp/replay_coverage.csv'
    with open(path, 'w', newline='') as csvfile:
        w = csv.writer(csvfile, quoting=csv.QUOTE_MINIMAL)
        w.writerow(
            [
                'Quest',
                'URL',
                'ZC Version',
                '# Replays',
                'Minutes (total)',
                'Minutes (good)',
            ]
        )
        w.writerows(rows)
        print(f'saved: {path}')


def print_info():
    original_keys = prepare_and_get_replay_keys()

    replays_by_qst_hash = {}
    frames = 0
    for key in original_keys:
        path = get_replay_path(key)
        meta = replay_helpers.read_replay_meta(path)
        frames += meta['frames']

        qst_hash = meta['qst_hash']
        if qst_hash not in replays_by_qst_hash:
            replays_by_qst_hash[qst_hash] = []
        replays_by_qst_hash[qst_hash].append(path)

    print(f'Frames: {frames}')
    print('Hours: {0:.1f}'.format(frames / 60 / 60 / 60))
    print()

    for qst_hash, paths in replays_by_qst_hash.items():
        paths.sort(key=lambda p: -replay_helpers.read_replay_meta(p)['frames'])

        title = replay_helpers.read_replay_meta(paths[0]).get('qst_title', qst_hash)
        print(f'{title.strip()} ({len(paths)})')
        for path in paths:
            meta = replay_helpers.read_replay_meta(path)
            frames = meta['frames']
            print(f'\t{path.relative_to(replays_dir)} ({frames} frames)')
        print()


# Finds the most recent ZC version that can update the replay, does that update, and prints a
# command to run to see a compare report against the current local build.
def debug_replay(replay_path: Path):
    # Accepts the key of the original or of its local copy, or a path to either.
    if replay_path.is_absolute() or replay_path.exists():
        try:
            replay_path = replay_path.resolve().relative_to(replays_dir)
        except ValueError:
            print(f'{replay_path} is not in {replays_dir}')
            sys.exit(1)
    key = replay_path.as_posix()
    for suffix in (updated_suffx, local_suffix, work_suffix):
        key = key.replace(suffix, '.zplay')
    original_path = get_replay_path(key)
    if not original_path.exists():
        print(
            f'{key} is not downloaded: run `uv run python scripts/replay_uploads.py --update --only {key}` first'
        )
        sys.exit(1)

    meta = replay_helpers.read_replay_meta(original_path)
    title = meta.get('qst_title', meta['qst'])
    # The version the player recorded it with, not whichever build last updated the local copy.
    zc_version_created = meta.get('zc_version_created') or meta['zc_version_updated']
    print(f'title: {title}')
    print(f'recorded with: {zc_version_created}')

    updated_path = get_replay_path(get_updated_key(key))
    tmp_path = updated_path.with_stem(f'{updated_path.stem}-tmp')

    def reset_tmp():
        # Made from the original, as an update is (see init_updated_replay).
        init_updated_replay(key, None, tmp_path)

    # Same as --update: the baseline is made without the JIT or optimizer.
    update_args = ['--update', '--no-jit', '--no-optimize-zasm']

    # Validate that this replay can even be updated in the version that created it.
    reset_tmp()
    test_results = run_replays_process_with_version(
        zc_version_created, [tmp_path, *update_args]
    )
    if not test_results.runs[-1][0].success:
        print('cannot update the replay even in the same ZC version it was created in')
        tmp_path.unlink()
        sys.exit(1)

    reset_tmp()
    test_results = run_replays_process([tmp_path, *update_args])
    if test_results.runs[-1][0].success:
        print(test_results.runs[-1][0])
        print(
            'was able to update the replay with the current build - nothing to debug.'
        )
        tmp_path.unlink()
        sys.exit()

    # Reduce the replay to just the part that is failing.
    stopped_frame = test_results.runs[-1][0].frame
    reset_tmp()
    lines = tmp_path.read_text().splitlines()
    for i, line in enumerate(lines):
        type, frame, _ = line.split(' ', 2)
        if type == 'M':
            continue

        frame = int(frame)
        # Go 1s beyond where it fails.
        if frame > stopped_frame + 60:
            lines = lines[: i + 1]
            break

    tmp_trimmed_path = updated_path.with_stem(f'{updated_path.stem}-tmp-trimmed')
    tmp_trimmed_path.write_text('\n'.join(lines))
    shutil.copyfile(tmp_trimmed_path, tmp_path)

    def can_update(version: str) -> bool:
        shutil.copyfile(tmp_trimmed_path, tmp_path)
        return run_replays_process_with_version(
            version, [tmp_path, *update_args]
        ).runs[-1][0].success

    def cleanup():
        tmp_path.unlink(missing_ok=True)
        tmp_trimmed_path.unlink(missing_ok=True)

    platform = common.get_release_platform()
    def rng_diff_command(path: Path, build: str):
        return f'uv run python scripts/replay_rng_diff.py {path} --a <build of {build} with -replay-rng-trace> --b build/Release --calls'

    # Bisect from the version it was recorded with (known good, from above) to the newest
    # build of the same branch. For a 2.55 replay, if the newest 2.55 release still plays it,
    # the difference is in 3.0, and 3.0 may never have played it like 2.55 does (ex: a 2.55 fix
    # that 3.0 got wrong for 2.55 replays), so there may be no good 3.0 build to bisect from.
    good_version = zc_version_created
    if zc_version_created.startswith('2.'):
        channel = '2.55'
        bad_version = archives.get_revisions(platform, channel)[-1].tag
        if can_update(bad_version):
            print(
                f'The newest 2.55 release ({bad_version}) can update the replay, so it plays differently only in 3.0.'
            )
            # 3.0 builds known to play replays recorded in these versions.
            known_good_3_0 = {
                '2.55.7': '3.0.0-prerelease.76+2024-10-19',
                '2.55.8': '3.0.0-prerelease.85+2025-01-10',
                '2.55.9': '3.0.0-prerelease.95+2025-03-25',
            }
            good_version = known_good_3_0.get(zc_version_created)
            if not good_version or not can_update(good_version):
                print(
                    'No 3.0 build is known to play it like 2.55 does. To find where 3.0 starts to play it'
                )
                print(
                    'differently, compare it with a 2.55 build (which needs -replay-rng-trace, so build'
                )
                print('releases/2.55 locally if its releases don\'t have it):')
                print(f'  {rng_diff_command(tmp_trimmed_path, "releases/2.55")}')
                tmp_path.unlink()
                sys.exit(1)
            channel = 'main'
            bad_version = archives.get_revisions(platform, channel)[-1].tag
    else:
        channel = 'main'
        bad_version = archives.get_revisions(platform, channel)[-1].tag
    print(f'bisecting {channel}: good {good_version}, bad {bad_version}')

    print('Running bisect...')
    output = subprocess.check_output(
        [
            sys.executable,
            root_dir / 'scripts/bisect_builds.py',
            '--channel',
            channel,
            '--good',
            good_version,
            '--bad',
            bad_version,
            '--check_return_code',
            '--',
            'bash',
            '-c',
            # Quoted, since paths can have spaces (ex: the mac app bundle "ZQuest Classic.app").
            f'cp {shlex.quote(str(tmp_trimmed_path))} {shlex.quote(str(tmp_path))} && "%zc" -v0 -headless -replay-exit-when-done -no-jit -no-optimize-zasm -update {shlex.quote(str(tmp_path))}',
        ],
        encoding='utf-8',
        stderr=subprocess.STDOUT,
    )

    bisect_done = False
    last_good_version = None
    for line in output.splitlines():
        print(line)
        if bisect_done:
            if line.startswith('GOOD'):
                last_good_version = line[4:].strip()
        elif line.strip() == 'bisect finished!':
            bisect_done = True

    print('\nBisect done.')
    print(f'Last version that can update replay: {last_good_version}')

    if not can_update(last_good_version):
        print(
            f'was unable to update the replay with the calculated "last good" version: {last_good_version}.'
        )
        cleanup()
        sys.exit(1)

    debug_replay_path = updated_path.with_stem(f'{updated_path.stem}-debug')
    shutil.copyfile(tmp_path, debug_replay_path)
    print(f'Replayed updated at: {debug_replay_path}')

    print('\nTo see a compare report, run:')
    print(
        f'  uv run python tests/run_replay_tests.py --baseline_version {last_good_version} {debug_replay_path}'
    )
    print('\nTo find where the two start to play differently, run:')
    print(f'  {rng_diff_command(debug_replay_path, last_good_version)}')

    cleanup()


def main():
    global args, db

    args = parser.parse_args()
    if args.refresh_known_good:
        args.update = True
        args.only_known_good = True
    if args.ci:
        args.only_known_good = True
    if args.update_assert_frames:
        args.assertmode = True
        args.only_known_good = True
    if args.update_assert_frames and (not args.coverage_build_folder or args.shard):
        parser.error('--update_assert_frames needs --coverage_build_folder, and no --shard')
    if args.coverage_build_folder and not (
        args.update_assert_frames or args.update_known_good
    ):
        parser.error(
            '--coverage_build_folder goes with --update_assert_frames or --update_known_good'
        )
    if args.use_local_recordings and (
        args.update or args.ci or args.update_assert_frames
    ):
        parser.error('--use_local_recordings goes with --assert or --replay')
    if args.download and (
        args.update
        or args.assertmode
        or args.replay
        or args.ci
        or args.update_known_good
    ):
        parser.error('--download does not run any replays, so it goes without the other modes')
    db = database.Database()

    if args.coverage:
        make_coverage_csv()
    elif args.update or args.assertmode or args.replay or args.ci or args.download:
        run_replays()
    elif args.debug:
        debug_replay(Path(args.debug))
    else:
        print_info()
        print('exiting (use --assert or --update to run replays)')


if __name__ == '__main__':
    main()
