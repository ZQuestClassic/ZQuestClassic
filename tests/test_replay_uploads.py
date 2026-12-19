# Tests for scripts/replay_uploads.py: how much of an uploaded replay is used
# (its pin), what its baseline is made of, and which baselines a run gets.
# Nothing here reaches a bucket or runs a replay.
#
# To run:
#
#   uv run pytest tests/test_replay_uploads.py

import argparse
import hashlib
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
            ci=None,
            refresh_known_good=False,
            use_pinned_baselines=False,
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
        replay_uploads.init_updated_replay(KEY, None)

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
        self.set_args(update=True)
        replay_uploads.init_updated_replay(KEY, {'length': 3, 'frames': 20})
        _, copied = replay_uploads.read_replay(self.updated_path())
        self.assertEqual(copied, steps[:3])

        with self.assertRaisesRegex(Exception, 'fewer steps'):
            replay_uploads.init_updated_replay(KEY, {'length': 6, 'frames': 50})

    def test_updated_copy_is_only_recreated_when_updating(self):
        steps = ['K 0 1 2', 'D 10 A', 'U 20 A', 'D 30 B', 'U 40 B']
        self.write_original(steps)
        self.set_args(update=True)
        replay_uploads.init_updated_replay(KEY, {'length': 3, 'frames': 20})
        path = self.updated_path()

        # What an update recorded is kept while the pin is the same.
        recorded = path.read_text('utf-8') + '\nC 20 recorded'
        path.write_text(recorded, 'utf-8')
        replay_uploads.init_updated_replay(KEY, {'length': 3, 'frames': 20})
        self.assertEqual(path.read_text('utf-8'), recorded)

        # Asserting never throws it away.
        self.set_args(assertmode=True)
        replay_uploads.init_updated_replay(KEY, None)
        self.assertEqual(path.read_text('utf-8'), recorded)

        self.set_args(update=True)
        replay_uploads.init_updated_replay(KEY, None)
        _, copied = replay_uploads.read_replay(path)
        self.assertEqual(copied, steps)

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

    def prepare_known_good(self, known_good: dict) -> tuple[list[str], list[str]]:
        """Returns the keys that are ready to run, and the baselines downloaded."""
        qst_path = self.work_dir / 'database.qst'
        qst_path.write_bytes(b'a quest')
        db = SimpleNamespace(
            get_qst_keys_by_hash=lambda: {
                QST_IN_DATABASE: ('good', None),
                'CHANGED': ('changed', None),
            },
            download=lambda qst_key: qst_path,
        )
        downloaded = []
        with (
            mock.patch.object(replay_uploads, 'db', db),
            mock.patch.object(
                replay_uploads, 'download_baseline', lambda sha, path: downloaded.append(sha)
            ),
        ):
            keys = replay_uploads.prepare_known_good_replays(list(known_good), known_good)
        return keys, downloaded

    def test_prepare_skips_replays_without_their_quest(self):
        known_good = {
            f'{QST_IN_DATABASE}/1.zplay': {'baseline': 'sha1'},
            # Not in the database, or no longer the file the replay was made with.
            'MISSING/1.zplay': {'baseline': 'sha2'},
            'CHANGED/1.zplay': {'baseline': 'sha3'},
        }
        keys, downloaded = self.prepare_known_good(known_good)
        self.assertEqual(keys, [f'{QST_IN_DATABASE}/1.zplay'])
        self.assertEqual(downloaded, ['sha1'])
        copied_qst_path = self.work_dir / QST_IN_DATABASE / f'{QST_IN_DATABASE}.qst'
        self.assertEqual(copied_qst_path.read_bytes(), b'a quest')

    def test_prepare_downloads_the_pinned_baseline(self):
        key = f'{QST_IN_DATABASE}/1.zplay'
        known_good = {key: {'baseline': hashlib.sha256(b'the baseline').hexdigest()}}
        path = self.updated_path(key)
        path.parent.mkdir(parents=True)

        # Already here.
        path.write_bytes(b'the baseline')
        self.set_args(ci='ubuntu-22.04_x64')
        self.assertEqual(self.prepare_known_good(known_good), ([key], []))

        # A local copy that differs is a local update: only replaced when the
        # run must start from exactly the pinned baseline, or when asked to.
        path.write_bytes(b'a local update')
        for kwargs, expect_download in [
            ({'assertmode': True}, False),
            ({'update': True}, False),
            ({'assertmode': True, 'use_pinned_baselines': True}, True),
            ({'ci': 'ubuntu-22.04_x64'}, True),
            ({'update': True, 'refresh_known_good': True}, True),
        ]:
            with self.subTest(kwargs):
                self.set_args(**kwargs)
                _, downloaded = self.prepare_known_good(known_good)
                self.assertEqual(bool(downloaded), expect_download)

        # Unless that copy is an older baseline (the pin changed since it was
        # downloaded), which is replaced without being asked to.
        self.set_args(assertmode=True)
        with mock.patch.object(replay_uploads, 'was_pinned_baseline', lambda sha: True):
            _, downloaded = self.prepare_known_good(known_good)
        self.assertEqual(downloaded, [known_good[key]['baseline']])

    def test_restore_previous_pin(self):
        steps = ['K 0 1 2', 'D 10 A', 'U 20 A', 'D 30 B']
        self.write_original(steps)
        self.set_args(update=True)
        # The whole replay was tried, and failed to update.
        replay_uploads.init_updated_replay(KEY, None)
        path = self.updated_path()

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
            replay_uploads.init_updated_replay(key, None)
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
