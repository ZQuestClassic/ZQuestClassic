# Tests for scripts/replay_uploads.py: how much of an uploaded replay is used
# (its pin), what its baseline is made of, and which baselines a run gets.
# Nothing here reaches a bucket or runs a replay.
#
# To run:
#
#   uv run pytest tests/test_replay_uploads.py

import argparse
import contextlib
import hashlib
import io
import json
import os
import shutil
import sys
import tempfile
import unittest

from pathlib import Path
from types import SimpleNamespace
from unittest import mock

from common import main

script_dir = Path(os.path.dirname(os.path.realpath(__file__)))
root_dir = script_dir.parent

sys.path.append(str((root_dir / 'scripts').absolute()))
import replay_uploads
import replay_uploads_coverage

# In frames.
MINUTE = 60 * 60
QST = 'A' * 32
KEY = f'{QST}/replay.zplay'
# The quest the fake database has, by the hash of its file.
QST_IN_DATABASE = hashlib.md5(b'a quest').hexdigest().upper()


class TestReplayUploads(unittest.TestCase):
    def setUp(self):
        self.maxDiff = None
        self.work_dir = Path(tempfile.mkdtemp(prefix='test_replay_uploads_'))
        self.set_args()
        patcher = mock.patch.object(replay_uploads, 'replays_dir', self.work_dir)
        patcher.start()
        self.addCleanup(patcher.stop)
        self.addCleanup(shutil.rmtree, self.work_dir)

    def set_args(self, **kwargs):
        args = argparse.Namespace(
            update=False,
            assertmode=False,
            download=False,
            replay=False,
            ci=None,
            only=None,
            only_known_good=False,
            refresh_known_good=False,
            update_known_good=False,
            update_assert_frames=False,
            use_local_recordings=False,
            known_good_file=self.work_dir / 'known_good.json',
        )
        vars(args).update(kwargs)
        patcher = mock.patch.object(replay_uploads, 'args', args)
        patcher.start()
        self.addCleanup(patcher.stop)

    # Writes an uploaded replay as the api server stores it. `frames` is the
    # frame it ends on (default: that of its last step).
    def write_original(self, steps: list[str], frames: int = None, key: str = KEY):
        if frames is None:
            frames = replay_uploads.get_step_frame(steps[-1])
        path = replay_uploads.get_replay_path(key)
        path.parent.mkdir(parents=True, exist_ok=True)
        meta = [f'M frames {frames}', f'M length {len(steps)}', 'M qst_title ']
        path.write_text('\n'.join(meta + steps), 'utf-8')

    def get_pin(self, steps: list[str], frames: int = None) -> dict:
        self.write_original(steps, frames)
        return replay_uploads.get_replay_pin(KEY)

    def updated_path(self, key: str = KEY) -> Path:
        return replay_uploads.get_replay_path(replay_uploads.get_updated_key(key))

    def test_pin_is_whole_replay(self):
        steps = ['K 0 1 2', 'D 10 A', 'U 20 A', 'Q 30']
        self.assertEqual(self.get_pin(steps), {'length': 4, 'frames': 30})
        # Idle at the end, but not for long.
        frames = 20 + 5 * MINUTE
        self.assertEqual(self.get_pin(steps, frames), {'length': 4, 'frames': frames})

    def test_pin_drops_idle_tail(self):
        steps = ['K 0 1 2', 'D 10 A', 'U 20 A']
        frames = 20 + 5 * MINUTE + 1
        self.assertEqual(self.get_pin(steps, frames), {'length': 3, 'frames': 20})
        # The quit that ended the session is not what the player last did.
        self.assertEqual(
            self.get_pin(steps + [f'Q {frames}'], frames), {'length': 3, 'frames': 20}
        )

    def test_pin_stops_at_long_idle(self):
        gap = 30 * MINUTE
        steps = ['K 0 1 2', 'D 10 A', 'U 20 A', f'D {20 + gap} B', f'U {30 + gap} B']
        self.assertEqual(self.get_pin(steps), {'length': 5, 'frames': 30 + gap})

        steps = ['K 0 1 2', 'D 10 A', 'U 20 A', f'D {21 + gap} B', f'U {30 + gap} B']
        self.assertEqual(self.get_pin(steps), {'length': 3, 'frames': 20})

        # Only the first long idle counts, and a quit right before it goes too.
        steps = [
            'K 0 1 2',
            'D 10 A',
            'Q 20',
            f'D {21 + gap} B',
            f'D {22 + 2 * gap} B',
        ]
        self.assertEqual(self.get_pin(steps), {'length': 2, 'frames': 10})

    def test_pin_stops_at_max_frames(self):
        max_frames = replay_uploads.max_frames
        # Steps often enough that it never counts as idle.
        within = [f'D {frame} A' for frame in range(0, max_frames, 10 * MINUTE)]
        over = f'D {max_frames + 1} A'
        self.assertEqual(
            self.get_pin(within + [over]),
            {
                'length': len(within),
                'frames': replay_uploads.get_step_frame(within[-1]),
            },
        )

        # Exactly at the limit is within it.
        at_limit = within + [f'D {max_frames} A']
        self.assertEqual(
            self.get_pin(at_limit + [over]),
            {'length': len(at_limit), 'frames': max_frames},
        )

    def test_pin_of_replay_without_play(self):
        self.assertEqual(self.get_pin(['Q 5']), {'length': 1, 'frames': 5})

    def test_raw_key_steps(self):
        raw = ['D 5 k A', 'U 6 k A', 'D 7 k 2 PAD']
        kept = ['K 0 1 2', 'D 5 A', 'U 6 Ex1', 'C 7 scr=5', 'R 8 0 1 2', 'Q 9']
        for step in raw:
            self.assertTrue(replay_uploads.is_raw_key_step(step), step)
        for step in kept:
            self.assertFalse(replay_uploads.is_raw_key_step(step), step)
        self.assertEqual(replay_uploads.strip_raw_key_steps(raw + kept), kept)

        path = self.work_dir / 'file.zplay'
        path.write_text('\n'.join(['M length 9', 'M qst_title '] + raw + kept), 'utf-8')
        self.assertEqual(replay_uploads.strip_raw_key_steps_from_file(path), 3)
        meta, steps = replay_uploads.read_replay(path)
        self.assertEqual(meta, {'length': '6', 'qst_title': ''})
        self.assertEqual(steps, kept)
        self.assertEqual(replay_uploads.strip_raw_key_steps_from_file(path), 0)

    def test_updated_copy_is_cut_to_its_pin(self):
        gap = 30 * MINUTE
        steps = [
            'K 0 1 2',
            'D 10 A',
            'D 15 k A',
            'U 20 A',
            f'D {21 + gap} B',
        ]
        self.write_original(steps)
        replay_uploads.init_updated_replay(KEY, None, self.updated_path())

        meta, copied = replay_uploads.read_replay(self.updated_path())
        self.assertEqual(copied, ['K 0 1 2', 'D 10 A', 'U 20 A'])
        self.assertEqual(
            meta,
            {
                'frames': '20',
                # Of the copy, which has no raw keys.
                'length': '3',
                'qst_title': '',
                'debug': 'true',
                'qst': f'{QST}.qst',
                'replay_upload_key': KEY,
                # The pin, which counts the original's steps.
                'replay_upload_length': '4',
                'replay_upload_frames': '20',
            },
        )

    def test_updated_copy_follows_a_given_pin(self):
        steps = ['K 0 1 2', 'D 10 A', 'U 20 A', 'D 30 B', 'U 40 B']
        self.write_original(steps)
        path = self.updated_path()
        replay_uploads.init_updated_replay(KEY, {'length': 3, 'frames': 20}, path)
        _, copied = replay_uploads.read_replay(path)
        self.assertEqual(copied, steps[:3])

        with self.assertRaisesRegex(Exception, 'fewer steps'):
            replay_uploads.init_updated_replay(KEY, {'length': 6, 'frames': 50}, path)

    def test_get_shard(self):
        costs = {
            'A/1.zplay': 500,
            'A/2.zplay': 500,
            'B/1.zplay': 900,
            'C/1.zplay': 300,
            'D/1.zplay': 200,
        }
        keys = list(costs)
        shards = [replay_uploads.get_shard(keys, costs, f'{i}/2') for i in (1, 2)]
        # A quest's replays stay together, largest quest first into the
        # lightest shard.
        self.assertEqual(
            shards,
            [['A/1.zplay', 'A/2.zplay', 'D/1.zplay'], ['B/1.zplay', 'C/1.zplay']],
        )
        # However the keys are listed, every shard works out the same split.
        self.assertEqual(
            [replay_uploads.get_shard(keys[::-1], costs, f'{i}/2') for i in (1, 2)],
            [['A/2.zplay', 'A/1.zplay', 'D/1.zplay'], ['B/1.zplay', 'C/1.zplay']],
        )
        self.assertEqual(replay_uploads.get_shard(keys, costs, '1/1'), keys)
        for shard in ('0/2', '3/2'):
            with self.assertRaises(ValueError):
                replay_uploads.get_shard(keys, costs, shard)

    def test_estimate_seconds(self):
        with mock.patch.object(
            replay_uploads, 'load_measured_quest_fps', lambda: ({'A': 500}, 2000)
        ):
            self.assertEqual(replay_uploads.estimate_seconds('A/1.zplay', 1000), 2)
            # Never measured.
            self.assertEqual(replay_uploads.estimate_seconds('B/1.zplay', 1000), 0.5)

    def test_prepare_skips_replays_without_their_quest(self):
        qst_path = self.work_dir / 'database.qst'
        qst_path.write_bytes(b'a quest')
        db = SimpleNamespace(
            get_qst_keys_by_hash=lambda: {
                QST_IN_DATABASE: ('good', None),
                'CHANGED': ('changed', None),
            },
            download=lambda qst_key: qst_path,
        )
        wanted_keys = [
            f'{QST_IN_DATABASE}/1.zplay',
            # Not in the database, or no longer the file the replay was made with.
            'MISSING/1.zplay',
            'CHANGED/1.zplay',
        ]
        with mock.patch.object(replay_uploads, 'db', db):
            keys = replay_uploads.prepare_known_good_replays(wanted_keys)
        self.assertEqual(keys, [f'{QST_IN_DATABASE}/1.zplay'])
        copied_qst_path = self.work_dir / QST_IN_DATABASE / f'{QST_IN_DATABASE}.qst'
        self.assertEqual(copied_qst_path.read_bytes(), b'a quest')

    # What the bucket has for the known good replay KEY in the tests below, which has
    # STEPS as its original.
    BASELINE = 'the baseline'
    KNOWN_GOOD = {
        KEY: {
            'length': 4,
            'frames': 30,
            'baseline': hashlib.sha256(BASELINE.encode()).hexdigest(),
        }
    }
    STEPS = ['K 0 1 2', 'D 10 A', 'D 15 k A', 'U 30 A']

    # Returns the name of the file each replay gets, and the replays whose baseline was
    # downloaded.
    def prepare_paths(self, keys=(KEY,), old_pins=(), **kwargs):
        self.set_args(**kwargs)
        downloaded = []

        def download_baseline(sha, path):
            self.assertEqual(sha, self.KNOWN_GOOD[KEY]['baseline'])
            downloaded.append(path.name)
            path.write_text(self.BASELINE)

        with (
            mock.patch.object(replay_uploads, 'download_baseline', download_baseline),
            mock.patch.object(
                replay_uploads, 'was_pinned_baseline', lambda sha: sha in old_pins
            ),
        ):
            paths = replay_uploads.prepare_replay_paths(list(keys), self.KNOWN_GOOD)
        return {k: p.name for k, p in paths.items()}, downloaded

    def write_recording(self, path: Path, step: str) -> str:
        replay_uploads.init_updated_replay(KEY, None, path)
        path.write_text(path.read_text('utf-8') + f'\n{step}', 'utf-8')
        return path.read_text('utf-8')

    def test_known_good_replays_use_their_pinned_baseline(self):
        self.write_original(self.STEPS)
        path = self.updated_path()
        local_path = replay_uploads.get_local_path(KEY)
        old_baseline_sha = hashlib.sha256(b'an old baseline').hexdigest()
        modes = [
            {'assertmode': True},
            {'assertmode': True, 'only_known_good': True},
            {'assertmode': True, 'use_local_recordings': True},
            {'assertmode': True, 'only_known_good': True, 'update_assert_frames': True},
            {'replay': True},
            {'ci': 'ubuntu-22.04_x64', 'only_known_good': True},
            {'update': True, 'only_known_good': True, 'refresh_known_good': True},
            {'update': True, 'update_known_good': True},
        ]
        for kwargs in modes:
            with self.subTest(kwargs):
                expected = {KEY: path.name}
                path.unlink(missing_ok=True)
                self.assertEqual(self.prepare_paths(**kwargs), (expected, [path.name]))
                # Already here.
                self.assertEqual(self.prepare_paths(**kwargs), (expected, []))

                # A copy made before the replay was known good, or an older baseline.
                replay_uploads.init_updated_replay(KEY, None, path)
                self.assertEqual(self.prepare_paths(**kwargs), (expected, [path.name]))
                path.write_text('an old baseline')
                self.assertEqual(
                    self.prepare_paths(old_pins=[old_baseline_sha], **kwargs),
                    (expected, [path.name]),
                )
                self.assertEqual(path.read_text(), self.BASELINE)
                self.assertFalse(local_path.exists())

    def test_local_recordings_are_used_when_asked_for(self):
        self.write_original(self.STEPS)
        path = self.updated_path()
        local_path = replay_uploads.get_local_path(KEY)
        recording = self.write_recording(local_path, 'C 30 recorded')

        names, _ = self.prepare_paths(assertmode=True)
        self.assertEqual(names, {KEY: path.name})
        names, _ = self.prepare_paths(assertmode=True, use_local_recordings=True)
        self.assertEqual(names, {KEY: local_path.name})
        self.assertEqual(local_path.read_text('utf-8'), recording)

    def test_replays_that_are_not_known_good(self):
        key = f'{QST}/other.zplay'
        self.write_original(self.STEPS, key=key)
        local_path = replay_uploads.get_local_path(key)
        work_path = replay_uploads.get_work_path(key)

        # There is nothing to assert against without a recording.
        self.assertEqual(self.prepare_paths([key], assertmode=True), ({}, []))
        self.assertEqual(list(local_path.parent.glob('other-*')), [])
        self.assertEqual(
            self.prepare_paths([key], replay=True), ({key: work_path.name}, [])
        )
        local_path.write_text('recorded')
        self.assertEqual(
            self.prepare_paths([key], assertmode=True), ({key: local_path.name}, [])
        )

    def test_update_records_into_a_work_file(self):
        self.write_original(self.STEPS)
        path = self.updated_path()
        local_path = replay_uploads.get_local_path(KEY)
        work_path = replay_uploads.get_work_path(KEY)
        recording = self.write_recording(local_path, 'C 30 recorded')

        # It starts from the pinned baseline, not from the earlier recording.
        names, _ = self.prepare_paths(update=True)
        self.assertEqual(names, {KEY: work_path.name})
        self.assertEqual(work_path.read_text(), self.BASELINE)
        self.assertEqual(path.read_text(), self.BASELINE)
        self.assertEqual(local_path.read_text('utf-8'), recording)

    def test_update_known_good_never_starts_from_a_recording(self):
        self.write_original(self.STEPS)
        path = self.updated_path()
        self.write_recording(path, 'C 30 recorded')
        self.prepare_paths(update=True, update_known_good=True)
        self.assertEqual(path.read_text(), self.BASELINE)

        # More of it was uploaded, so it is made anew.
        steps = [*self.STEPS, 'D 40 B']
        self.write_original(steps)
        self.write_recording(path, 'C 40 recorded')
        _, downloaded = self.prepare_paths(update=True, update_known_good=True)
        self.assertEqual(downloaded, [])
        _, copied = replay_uploads.read_replay(path)
        self.assertEqual(copied, replay_uploads.strip_raw_key_steps(steps))

    def test_old_local_recording_is_moved(self):
        self.write_original(self.STEPS)
        path = self.updated_path()
        local_path = replay_uploads.get_local_path(KEY)
        recording = self.write_recording(path, 'C 30 recorded')
        names, _ = self.prepare_paths(assertmode=True)
        self.assertEqual(names, {KEY: path.name})
        self.assertEqual(path.read_text(), self.BASELINE)
        self.assertEqual(local_path.read_text('utf-8'), recording)

        # Without the original there is no telling, so it is kept too.
        local_path.unlink()
        replay_uploads.init_updated_replay(KEY, None, path)
        replay_uploads.get_replay_path(KEY).unlink()
        self.prepare_paths(assertmode=True, only_known_good=True)
        self.assertTrue(local_path.exists())

    def test_run_replays(self):
        good, bad = KEY, f'{QST}/bad.zplay'
        for key in (good, bad):
            self.write_original(self.STEPS, key=key)
        replay_uploads.args.known_good_file.write_text('{}')
        good_local, bad_local = (replay_uploads.get_local_path(k) for k in (good, bad))
        bad_local.write_text('recorded before')

        def run(run_args, *_):
            paths = [a for a in run_args if isinstance(a, Path)]
            runs = [
                SimpleNamespace(path=str(p), success=not p.name.startswith('bad'))
                for p in paths
            ]
            return SimpleNamespace(runs=[runs])

        self.set_args(
            update=True,
            jit=None,
            optimize_zasm=None,
            build_folder=None,
            extra_args=None,
            shard=None,
        )
        output = io.StringIO()
        with (
            mock.patch.object(
                replay_uploads, 'replays_dir', self.work_dir.resolve()
            ),
            mock.patch.object(
                replay_uploads, 'prepare_and_get_replay_keys', lambda: [good, bad]
            ),
            mock.patch.object(replay_uploads, 'run_replays_process', run),
            mock.patch.object(
                replay_uploads, 'print_failing_replays', lambda header, paths: None
            ),
            contextlib.redirect_stdout(output),
        ):
            replay_uploads.run_replays()
            # Only an update that passes replaces a recording.
            self.assertEqual(
                replay_uploads.read_replay(good_local)[1], ['K 0 1 2', 'D 10 A', 'U 30 A']
            )
            self.assertFalse(replay_uploads.get_work_path(good).exists())
            self.assertEqual(bad_local.read_text(), 'recorded before')

            # What was asserted against is said again after the run.
            vars(replay_uploads.args).update(update=False, assertmode=True)
            with self.assertRaises(SystemExit):
                replay_uploads.run_replays()
        self.assertEqual(
            output.getvalue().count('Using 0 pinned baselines and 2 local recordings'), 2
        )

    def test_download_runs_nothing(self):
        replay_uploads.args.known_good_file.write_text(json.dumps(self.KNOWN_GOOD))

        def download_baseline(sha, path):
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(self.BASELINE)

        self.set_args(
            download=True, only_known_good=True, only=[KEY], full_length=False, shard=None
        )
        output = io.StringIO()
        with (
            mock.patch.object(
                replay_uploads, 'prepare_known_good_replays', lambda keys: keys
            ),
            mock.patch.object(replay_uploads, 'download_baseline', download_baseline),
            mock.patch.object(replay_uploads, 'run_replays_process') as run,
            contextlib.redirect_stdout(output),
        ):
            replay_uploads.run_replays()
        run.assert_not_called()
        self.assertEqual(self.updated_path().read_text(), self.BASELINE)
        self.assertIn(str(self.updated_path()), output.getvalue())

    def test_download_hint(self):
        hint = replay_uploads.get_download_hint
        replays_dir = self.work_dir.resolve()
        with mock.patch.object(replay_uploads, 'replays_dir', replays_dir):
            self.assertIn(
                f'--download --only_known_good --only {KEY}',
                hint(replays_dir / replay_uploads.get_updated_key(KEY)),
            )
            # An original comes with the listing.
            self.assertTrue(hint(replays_dir / KEY).endswith('replay_uploads.py'))
            self.assertIsNone(hint(replay_uploads.root_dir / 'tests/replays/a.zplay'))

    def test_restore_previous_pin(self):
        steps = ['K 0 1 2', 'D 10 A', 'U 20 A', 'D 30 B']
        self.write_original(steps)
        self.set_args(update=True)
        # The whole replay was tried, and failed to update.
        path = self.updated_path()
        replay_uploads.init_updated_replay(KEY, None, path)

        def download_baseline(sha, path):
            path.write_text(f'baseline {sha}')

        # The baseline that was validated comes back as it was, so that its
        # pin does not change.
        pin = {'length': 3, 'frames': 20, 'baseline': 'sha1'}
        with mock.patch.object(replay_uploads, 'download_baseline', download_baseline):
            replay_uploads.restore_previous_pin(KEY, pin, path)
        self.assertEqual(path.read_text(), 'baseline sha1')

        # A pin from before there were baselines is cut from the original.
        replay_uploads.restore_previous_pin(KEY, {'length': 3, 'frames': 20}, path)
        self.assertEqual(
            replay_uploads.read_updated_replay_pin(path), {'length': 3, 'frames': 20}
        )

    # Writes the known good file over `previous`, after a run of `keys` in
    # which `good_keys` passed. Returns what the file then has.
    def write_known_good(
        self, previous: dict, keys: list[str], good_keys: list[str]
    ) -> dict:
        replay_uploads.args.known_good_file.write_text(json.dumps(previous))
        paths = []
        for key in keys:
            self.write_original(['K 0 1 2', 'D 10 A'], key=key)
            replay_uploads.init_updated_replay(key, None, self.updated_path(key))
            paths.append(self.updated_path(key))
        good_paths = {self.updated_path(key) for key in good_keys}

        with mock.patch.object(
            replay_uploads, 'upload_baselines', lambda paths: {p: f'sha of {p.name}' for p in paths}
        ):
            replay_uploads.write_known_good(keys, paths, good_paths)
        return json.loads(replay_uploads.args.known_good_file.read_text())

    def test_write_known_good(self):
        other_pin = {'length': 9, 'frames': 99, 'baseline': 'other'}
        previous = {
            f'{QST}/other.zplay': other_pin,
            f'{QST}/b.zplay': {'length': 9, 'frames': 99, 'baseline': 'stale'},
        }
        keys = [f'{QST}/b.zplay', f'{QST}/a.zplay']
        pin = {'length': 2, 'frames': 10}

        # A rebuild of the list has just what passed.
        self.set_args(update=True)
        known_good = self.write_known_good(previous, keys, [f'{QST}/a.zplay'])
        self.assertEqual(
            known_good, {f'{QST}/a.zplay': {**pin, 'baseline': 'sha of a-updated-main.zplay'}}
        )

        # A refresh leaves the replays it did not run as they were.
        self.set_args(update=True, refresh_known_good=True)
        known_good = self.write_known_good(previous, keys, keys)
        self.assertEqual(
            known_good,
            {
                f'{QST}/a.zplay': {**pin, 'baseline': 'sha of a-updated-main.zplay'},
                f'{QST}/b.zplay': {**pin, 'baseline': 'sha of b-updated-main.zplay'},
                f'{QST}/other.zplay': other_pin,
            },
        )
        self.assertEqual(list(known_good), sorted(known_good))

        # Nothing passing is a broken run, not an empty list.
        with self.assertRaises(SystemExit):
            self.write_known_good(previous, keys, [])
        self.assertEqual(
            json.loads(replay_uploads.args.known_good_file.read_text()), previous
        )

        # A refresh keeps how much of the replay an assert runs.
        previous[f'{QST}/b.zplay'] = {'length': 9, 'frames': 10, 'baseline': 'stale', 'assert_frames': 4}
        known_good = self.write_known_good(previous, keys, keys)
        self.assertEqual(
            known_good[f'{QST}/b.zplay'],
            {**pin, 'baseline': 'sha of b-updated-main.zplay', 'assert_frames': 4},
        )

    def test_get_assert_frames(self):
        get_assert_frames = replay_uploads_coverage.get_assert_frames
        self.assertEqual(get_assert_frames({'frames': 10}), 10)
        self.assertEqual(get_assert_frames({'frames': 10, 'assert_frames': 4}), 4)
        self.assertEqual(get_assert_frames({'frames': 10, 'assert_frames': 0}), 0)

        # Choosing for a list: nothing was measured, so what ran before still runs,
        # and a new replay runs in full.
        A, B = f'{QST}/a.zplay', f'{QST}/b.zplay'
        pin = {'length': 2, 'frames': 10, 'baseline': 'x'}
        known_good, summary = replay_uploads_coverage.choose_assert_frames(
            {A: {**pin, 'assert_frames': 9}, B: pin}, {}, {A: {**pin, 'assert_frames': 4}}
        )
        self.assertEqual(known_good, {A: {**pin, 'assert_frames': 4}, B: pin})
        self.assertIn(
            'CI runs 14 of their 20 frames, in 2 of 2 replays (before: 4 of 10 frames, in 1 of 1 replays)',
            summary,
        )
        self.assertIn('What the test suite covers was not measured', summary)

        # What the test suite covers is worth nothing in an uploaded replay. It is not in
        # the list, or in the counts.
        coverage = {A: [(5, 0b011), (10, 0b111)], B: [(5, 0b001), (10, 0b011)]}
        with mock.patch.object(replay_uploads_coverage, 'quest_floor_frames', 0):
            choose = replay_uploads_coverage.choose_assert_frames
            known_good, summary = choose({A: pin, B: pin}, coverage, {})
            self.assertEqual(known_good, {A: pin, B: {**pin, 'assert_frames': 0}})
            self.assertIn('covers 3 of the 3 code regions', summary)

            coverage['test_suite/a.zplay'] = [(9, 0b0100)]
            coverage['test_suite/auto/b.zplay'] = [(9, 0b1000)]
            known_good, summary = choose({A: pin, B: pin}, coverage, {})
            self.assertEqual(
                known_good, {A: {**pin, 'assert_frames': 5}, B: {**pin, 'assert_frames': 0}}
            )
            self.assertIn('covers 2 of the 2 code regions', summary)
            self.assertIn(
                'leaving out the 2 regions that 2 replays of the test suite cover already',
                summary,
            )
            self.assertIn('| **60M** | **0.0M** | **1** | **2 (100.00%)** |', summary)

    # Both the uploaded replays and the test suite's are measured, and a replay that
    # fails is left out.
    def test_measure_coverage(self):
        suite = self.work_dir / 'suite'
        self.set_args(
            coverage_build_folder='build',
            test_results_folder=self.work_dir / 'results',
            shard='2/3',
        )
        path = self.updated_path()
        calls = []

        def run(run_args, folder, root_replays_folder=None):
            calls.append((run_args, root_replays_folder))
            extra = next(a for a in run_args if str(a).startswith('--extra_args='))
            snapshots_dir = Path(extra.split(' ', 1)[1])
            paths = [path] if path in run_args else [suite / 'auto/x.zplay', suite / 'y.zplay']
            for p in paths:
                (snapshots_dir / f'{p.stem}.1.bits').write_bytes(b'\1')
                (snapshots_dir / f'{p.stem}.2.end.bits').write_bytes(b'\3')
            runs = [SimpleNamespace(path=str(p), success=p.stem != 'y') for p in paths]
            return SimpleNamespace(runs=[runs])

        def measure():
            with (
                mock.patch.object(replay_uploads, 'run_replays_process', run),
                mock.patch.object(replay_uploads, 'test_suite_dir', suite.resolve()),
                mock.patch.object(replay_uploads, 'coverage_file', self.work_dir / 'c.zip'),
                contextlib.redirect_stdout(io.StringIO()) as out,
                contextlib.redirect_stderr(io.StringIO()),
            ):
                return replay_uploads.measure_coverage([KEY], [path]), out.getvalue()

        path = path.resolve()
        coverage, out = measure()
        self.assertEqual(
            coverage, {KEY: [(1, 1), (2, 3)], 'test_suite/auto/x.zplay': [(2, 3)]}
        )
        self.assertIn('y.zplay', out)
        self.assertEqual(
            replay_uploads_coverage.read_coverage([self.work_dir / 'c.zip']), coverage
        )
        self.assertNotIn('--shard', calls[0][0])
        self.assertEqual(calls[1][0][-2:], ['--shard', '2/3'])
        self.assertEqual(calls[1][1], suite.resolve())

        # The uploaded ones are still measured if the test suite can't be.
        works = run

        def run(run_args, folder, root_replays_folder=None):
            if root_replays_folder:
                raise Exception('no zeditor')
            return works(run_args, folder)

        coverage, out = measure()
        self.assertEqual(list(coverage), [KEY])
        self.assertIn('could not measure what the test suite covers', out)

    def test_coverage_snapshots(self):
        folder = self.work_dir / 'snapshots'
        folder.mkdir()

        def write(name, bits):
            (folder / name).write_bytes(bits.to_bytes(4, 'little'))

        write('a-updated-main.1000.bits', 0b0011)
        write('a-updated-main.2000.bits', 0b0111)
        write('a-updated-main.2500.end.bits', 0b1111)
        # Never got to its end.
        write('b-updated-main.1000.bits', 0b1)
        snapshots = replay_uploads_coverage.read_snapshots(folder)
        self.assertEqual(
            snapshots, {'a-updated-main': [(1000, 0b0011), (2000, 0b0111), (2500, 0b1111)]}
        )

        coverage = {f'{QST}/a.zplay': snapshots['a-updated-main'], f'{QST}/c.zplay': [(7, 0)]}
        path = self.work_dir / 'coverage.zip'
        replay_uploads_coverage.write_coverage(coverage, path)
        self.assertEqual(replay_uploads_coverage.read_coverage([path]), coverage)

    def test_select_assert_frames(self):
        select = replay_uploads_coverage.select
        A, B, C = (f'{q * 32}/r.zplay' for q in 'ABC')
        frames = {A: 100_000, B: 100_000, C: 50_000}
        coverage = {
            # Covers a lot early, and a little more by its end.
            A: [(1000, 0b0000_1111), (50_000, 0b0000_1111), (100_001, 0b0001_1111)],
            # Nothing that A does not cover, until late.
            B: [(1000, 0b0000_0011), (50_000, 0b0000_0011), (100_000, 0b1100_0011)],
        }

        # Every quest runs up to its floor. The budget then goes to whatever covers
        # the most new code per frame, which is the rest of B. The rest of A no
        # longer fits.
        with mock.patch.object(replay_uploads_coverage, 'quest_floor_frames', 1000):
            self.assertEqual(
                select(frames, coverage, {}, budget=160_000),
                # C was not measured and is new, so it runs in full.
                {A: 1000, B: 100_000, C: 50_000},
            )
            # With room for everything, everything that covers something runs.
            self.assertEqual(
                select(frames, coverage, {}, budget=10**9),
                {A: 100_000, B: 100_000, C: 50_000},
            )
            # Not measured, but it had a length before.
            self.assertEqual(select(frames, coverage, {C: 0}, budget=10**9)[C], 0)

            # A replay that covers nothing new is not run at all.
            same = {A: coverage[A], B: [(1000, 0b1), (100_000, 0b11)]}
            self.assertEqual(
                select(frames, same, {C: 0}, budget=10**9), {A: 100_000, B: 1000, C: 0}
            )
            with mock.patch.object(replay_uploads_coverage, 'quest_floor_frames', 0):
                self.assertEqual(select(frames, same, {C: 0}, budget=10**9)[B], 0)

            # What ran before is cheaper to keep than something else is to start.
            # The rest of B covers more per frame than A up to 50,000 does, unless
            # A ran that far before.
            close = {
                A: [(1000, 0b01), (50_000, 0b11), (100_000, 0b11)],
                B: [(1000, 0b01), (50_000, 0b01), (100_000, 0b11101)],
            }
            self.assertEqual(
                select(frames, close, {C: 0}, budget=101_000),
                {A: 1000, B: 100_000, C: 0},
            )
            self.assertEqual(
                select(frames, close, {A: 50_000, C: 0}, budget=101_000),
                {A: 50_000, B: 1000, C: 0},
            )

        table = replay_uploads_coverage.budget_table(frames, coverage, {}).split('\n')
        self.assertEqual(len(table), 2 + 7)
        self.assertEqual(table[2], '| 10M | 0.2M | 3 | 7 (100.00%) |')
        self.assertIn('| **60M** |', table[6])

        covered, everything = replay_uploads_coverage.coverage_of(
            frames, {A: 1000, B: 100_000}, coverage
        )
        self.assertEqual((covered, everything), (6, 7))


if __name__ == '__main__':
    main()
