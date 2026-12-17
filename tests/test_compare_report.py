# Tests for what turns the failing replays of a test run into a compare
# report: the arguments the baseline build is run with
# (tests/run_test_workflow.py), and the report itself
# (tests/compare_replays.py). Nothing here reaches GitHub or runs a replay.
#
# To run:
#
#   uv run pytest tests/test_compare_report.py

import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

from pathlib import Path

from PIL import Image

script_dir = Path(os.path.dirname(os.path.realpath(__file__)))
root_dir = script_dir.parent

sys.path.append(str(script_dir))
import run_test_workflow

import compare_replays

from common import main
from compare_replays import trim_roundtrip
from replays import ReplayTestResults


def make_run(name: str, **kwargs) -> dict:
    return {
        'name': name,
        'directory': name,
        'path': f'/checkout/tests/replays/{name}',
        'success': False,
        **kwargs,
    }


def make_test_results(runs: list[list[dict]], runs_on='ubuntu-22.04', **kwargs) -> dict:
    return {
        'runs_on': runs_on,
        'arch': 'x64',
        'ci': True,
        'workflow_run_id': 1,
        'git_ref': 'ref',
        'zc_version': '',
        'time': '',
        'runs': runs,
        **kwargs,
    }


class TestCompareReport(unittest.TestCase):
    def setUp(self):
        self.maxDiff = None
        self.work_dir = Path(tempfile.mkdtemp(prefix='test_compare_report_'))
        self.addCleanup(shutil.rmtree, self.work_dir)

    def write_test_results(self, directory: Path, test_results: dict) -> Path:
        path = directory / 'test_results.json'
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(test_results), 'utf-8')
        return path

    def get_baseline_args(self, runs: list[list[dict]], **kwargs) -> list[str]:
        path = self.write_test_results(self.work_dir / 'results', make_test_results(runs))
        return run_test_workflow.get_args_for_collect_baseline_from_test_results(
            [path], **kwargs
        )

    def test_baseline_args_cover_the_failing_frames(self):
        runs = [
            make_run('passed.zplay', success=True, failing_frame=5),
            make_run(
                'gfx/a.zplay',
                failing_frame=100,
                unexpected_gfx_segments_limited=[[100, 120], [500, 510]],
            ),
            # No graphics changed: an rng desync, say.
            make_run('b.zplay', failing_frame=20),
        ]
        args = self.get_baseline_args([runs])
        # Each range gets a second of context, and ranges that then touch are
        # one. The replay stops where the last of them does.
        self.assertEqual(args[0], '--filter=gfx/a.zplay')
        snapshot, ranges = args[1].rsplit('=', 1)
        self.assertEqual(snapshot, '--snapshot=gfx/a.zplay')
        self.assertEqual(sorted(ranges.split(' ')), ['40-180', '440-570'])
        self.assertEqual(
            args[2:],
            [
                '--frame=gfx/a.zplay=570',
                '--filter=b.zplay',
                '--snapshot=b.zplay=0-80',
                '--frame=b.zplay=80',
            ],
        )

    def test_baseline_args_use_the_last_attempt(self):
        first = [make_run('a.zplay', failing_frame=100), make_run('b.zplay', failing_frame=5)]
        retry = [make_run('a.zplay', failing_frame=300), make_run('b.zplay', success=True)]
        self.assertEqual(
            self.get_baseline_args([first, retry]),
            ['--filter=a.zplay', '--snapshot=a.zplay=240-360', '--frame=a.zplay=360'],
        )

    def test_baseline_args_skip_what_cannot_be_compared(self):
        crashed = make_run('crashed.zplay')
        bad_frames = make_run(
            'bad.zplay', failing_frame=5, unexpected_gfx_segments_limited=[['x', 6]]
        )
        ok = make_run('ok.zplay', failing_frame=100)
        self.assertEqual(
            self.get_baseline_args([[crashed, bad_frames, ok]]),
            ['--filter=ok.zplay', '--snapshot=ok.zplay=40-160', '--frame=ok.zplay=160'],
        )
        with self.assertRaisesRegex(Exception, 'all failing replays were invalid'):
            self.get_baseline_args([[crashed, bad_frames]])

    # The test results of a pull request are whatever its code wrote, and their
    # replay names end up on a command line.
    def test_baseline_args_reject_names_that_are_not_test_suite_replays(self):
        names = [
            '--extra_args=-crash.zplay',
            '../outside.zplay',
            '/etc/outside.zplay',
            'a/./b.zplay',
            'a//b.zplay',
            'a\\b.zplay',
            'new\nline.zplay',
            'not_a_replay.txt',
        ]
        for name in names:
            self.assertFalse(run_test_workflow.is_test_suite_replay_name(name), name)
        for name in ['a.zplay', 'folder/a b.zplay', 'a-b/c_1.zplay']:
            self.assertTrue(run_test_workflow.is_test_suite_replay_name(name), name)
        self.assertFalse(run_test_workflow.is_test_suite_replay_name(None))

        runs = [make_run(name, failing_frame=100) for name in names]
        with self.assertRaisesRegex(Exception, 'all failing replays were invalid'):
            self.get_baseline_args([runs], test_suite_only=True)
        # Still by name, wherever the results say it is: the path is theirs too.
        runs.append(make_run('ok.zplay', failing_frame=100, path='/elsewhere/ok.zplay'))
        self.assertEqual(
            self.get_baseline_args([runs], test_suite_only=True),
            ['--filter=ok.zplay', '--snapshot=ok.zplay=40-160', '--frame=ok.zplay=160'],
        )

    def test_baseline_args_pass_other_replays_as_paths(self):
        def uploaded(name: str) -> dict:
            path = f'/checkout/.tmp/replay_uploads/{name}'
            return make_run(name, failing_frame=100, path=path)

        runs = [uploaded('HASH/a.zplay'), uploaded('HASH/b.zplay')]
        self.assertEqual(
            self.get_baseline_args([runs]),
            [
                '--snapshot=HASH/a.zplay=40-160',
                '--frame=HASH/a.zplay=160',
                '--snapshot=HASH/b.zplay=40-160',
                '--frame=HASH/b.zplay=160',
                '/checkout/.tmp/replay_uploads/HASH/a.zplay',
                '/checkout/.tmp/replay_uploads/HASH/b.zplay',
            ],
        )
        # One run of the replays can't do both kinds.
        runs.append(make_run('suite.zplay', failing_frame=100))
        with self.assertRaisesRegex(Exception, 'at the same time'):
            self.get_baseline_args([runs])

    def test_rng_diff_build_arg(self):
        def results(**kwargs):
            return ReplayTestResults(**make_test_results([], **kwargs))

        # A local run against a release (--baseline_version) can download it.
        self.assertEqual(
            compare_replays.rng_diff_build_arg(
                results(ci=False, zc_version='3.0.0-prerelease.241+2026-12-05'), True
            ),
            '3.0.0-prerelease.241+2026-12-05',
        )
        self.assertEqual(
            compare_replays.rng_diff_build_arg(results(ci=False, zc_version='2.55.19'), True),
            '2.55.19',
        )
        # The local build being tested.
        self.assertEqual(
            compare_replays.rng_diff_build_arg(
                results(ci=False, zc_version='3.0.0-prerelease.241+2026-12-05.local'), False
            ),
            'build/Release',
        )
        # A CI build isn't a release, whatever version it says.
        self.assertEqual(
            compare_replays.rng_diff_build_arg(
                results(zc_version='3.0.0', git_ref='main abc'), True
            ),
            '<build of main abc>',
        )

    def test_trim_roundtrip(self):
        meta = ['M frames 1000', 'M qst a.qst']
        steps = [f'C {frame} step' for frame in range(1000)]
        content = '\n'.join(meta + steps) + '\n'
        self.assertEqual(
            trim_roundtrip(content, [500], head=2, context=1).split('\n'),
            [
                *meta,
                'C 0 step',
                'C 1 step',
                '...497 steps elided...',
                'C 499 step',
                'C 500 step',
                '...499 steps elided...',
                '',
            ],
        )
        # Small enough to keep whole.
        self.assertEqual(trim_roundtrip(content, [500], head=1000), content)
        self.assertEqual(trim_roundtrip('\n'.join(meta) + '\n', [5]), '\n'.join(meta) + '\n')

    def test_hash_images_in_workers(self):
        """Large reports hash their images in worker processes; the hashes
        must be the ones hashing in this process gives, in the same order."""
        paths = []
        # Some the same image, with a non-ASCII name among them.
        for i in range(9):
            path = self.work_dir / f'snap ü {i}.png'
            Image.new('RGB', (2, 2), [(255, 0, 0), (0, 255, 0), (0, 0, 255)][i % 3]).save(path)
            paths.append(path)

        expected = [compare_replays.hash_image(p) for p in paths]
        self.assertEqual(len(set(expected)), 3)

        original = compare_replays.MIN_IMAGES_FOR_WORKERS
        compare_replays.MIN_IMAGES_FOR_WORKERS = 2
        self.addCleanup(setattr, compare_replays, 'MIN_IMAGES_FOR_WORKERS', original)
        self.assertEqual(compare_replays.hash_images(paths), expected)

    # Writes the snapshots of a replay run, each a 1x1 image of a color.
    def write_snapshots(self, run_dir: Path, name: str, colors_by_file: dict):
        run_dir.mkdir(parents=True, exist_ok=True)
        for file_suffix, color in colors_by_file.items():
            Image.new('RGB', (1, 1), color).save(run_dir / f'{name}.{file_suffix}.png')

    def test_report(self):
        """The whole of compare_replays.py: the results of the failing jobs of
        two platforms and of the baseline build of each, as the compare
        workflow lays them out, into one report."""
        red, green, blue = (255, 0, 0), (0, 255, 0), (0, 0, 255)

        current = [
            make_run('gfx.zplay', failing_frame=100, unexpected_gfx_segments=[[100, 101]]),
            make_run('crash.zplay', exceptions=['failed w/ exit code 1']),
            make_run('passed.zplay', success=True),
            make_run('desync.zplay', failing_frame=50, rng_desync=True),
        ]
        baseline = [
            make_run('gfx.zplay', success=True),
            make_run('crash.zplay', success=True),
            make_run('desync.zplay', success=True),
        ]

        # Two shards of the same platform, and another platform.
        linux_1 = self.work_dir / 'current/replays-linux-1-of-2'
        linux_2 = self.work_dir / 'current/replays-linux-2-of-2'
        windows_1 = self.work_dir / 'current/replays-windows-1-of-1'
        self.write_test_results(linux_1, make_test_results([[current[0]]]))
        self.write_test_results(linux_2, make_test_results([current[1:]]))
        self.write_test_results(
            windows_1, make_test_results([[current[0]]], runs_on='windows-2022')
        )
        self.write_snapshots(
            linux_1 / 'gfx.zplay', 'gfx.zplay', {'100-unexpected': red, '101-unexpected': blue}
        )
        self.write_snapshots(
            windows_1 / 'gfx.zplay', 'gfx.zplay', {'100-unexpected': red}
        )
        (linux_1 / 'gfx.zplay/gfx.zplay.roundtrip').write_text(
            '\n'.join(['M frames 1000'] + [f'C {frame} step' for frame in range(1000)]),
            'utf-8',
        )
        (linux_2 / 'crash.zplay').mkdir()
        stderr = 'Assertion failed: a < b </script><script>'
        (linux_2 / 'crash.zplay/stderr.txt').write_text(stderr, 'utf-8')

        for directory, runs_on in [('linux', 'ubuntu-22.04'), ('windows', 'windows-2022')]:
            results_dir = self.work_dir / f'baselines/replay-baselines-{directory}'
            self.write_test_results(
                results_dir,
                make_test_results(
                    [baseline],
                    runs_on=runs_on,
                    is_baseline=True,
                    git_ref='main 0123456789 (baseline)',
                ),
            )
            # Frame 101 looks the same as in the current build's.
            self.write_snapshots(
                results_dir / 'gfx.zplay', 'gfx.zplay', {'100': green, '101': blue}
            )

        report_dir = self.work_dir / 'report'
        report_dir.mkdir()
        output = subprocess.run(
            [
                sys.executable,
                root_dir / 'tests/compare_replays.py',
                '--local',
                self.work_dir / 'baselines',
                '--local',
                self.work_dir / 'current',
                '--dest',
                report_dir,
            ],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            encoding='utf-8',
        )
        self.assertEqual(output.returncode, 0, output.stdout)

        html = (report_dir / 'index.html').read_text('utf-8')
        marker = 'const __TEST_RUNS__ = '
        test_runs, _ = json.JSONDecoder().raw_decode(html, html.index(marker) + len(marker))

        # Each platform's baseline, then what failed there, with its shards
        # as one test run.
        self.assertEqual(
            [(t['runs_on'], t['is_baseline'], t['label']) for t in test_runs],
            [
                ('ubuntu-22.04', True, 'ubuntu-22.04 x64 run_id 1 main 0123456789 (baseline)'),
                ('ubuntu-22.04', False, 'ubuntu-22.04 x64 run_id 1 ref'),
                ('windows-2022', True, 'windows-2022 x64 run_id 1 main 0123456789 (baseline)'),
                ('windows-2022', False, 'windows-2022 x64 run_id 1 ref'),
            ],
        )

        def snapshots(run: dict) -> list:
            return [(s['frame'], s.get('unexpected', False), s['path']) for s in run['snapshots']]

        def runs_by_name(test_run: dict) -> dict:
            (runs,) = test_run['runs']
            return {run['name']: run for run in runs}

        # A baseline has the replays it has snapshots of. The failing side
        # also keeps a failure with none, and never a replay that passed.
        linux_baseline, linux, windows_baseline, windows = map(runs_by_name, test_runs)
        self.assertEqual(list(linux_baseline), ['gfx.zplay'])
        self.assertEqual(sorted(linux), ['crash.zplay', 'desync.zplay', 'gfx.zplay'])
        self.assertEqual(list(windows), ['gfx.zplay'])

        # A snapshot is stored once, however many test runs have it.
        stored = sorted(f'snapshots/{p.name}' for p in (report_dir / 'snapshots').iterdir())
        (red_path,) = [s for _, _, s in snapshots(windows['gfx.zplay'])]
        (green_path, blue_path) = [s for _, _, s in snapshots(linux_baseline['gfx.zplay'])]
        self.assertEqual(sorted([red_path, green_path, blue_path]), stored)
        self.assertEqual(
            snapshots(linux['gfx.zplay']), [(100, True, red_path), (101, True, blue_path)]
        )
        self.assertEqual(
            snapshots(linux_baseline['gfx.zplay']),
            [(100, False, green_path), (101, False, blue_path)],
        )
        self.assertEqual(
            snapshots(windows_baseline['gfx.zplay']), snapshots(linux_baseline['gfx.zplay'])
        )

        # What the report says about a failure comes from the files next to
        # its results.
        self.assertEqual(linux['gfx.zplay']['failing_frame'], 100)
        # Trimmed to its start and the steps around the failure.
        roundtrip = linux['gfx.zplay']['roundtrip'].split('\n')
        self.assertEqual(roundtrip[0], 'M frames 1000')
        self.assertIn('C 100 step', roundtrip)
        self.assertIn('steps elided', roundtrip[-2])
        self.assertEqual(linux['crash.zplay']['snapshots'], [])
        self.assertEqual(linux['crash.zplay']['stderr'], stderr)
        self.assertEqual(linux['crash.zplay']['exceptions'], ['failed w/ exit code 1'])
        # A failure the frames can't show gets a command to find where it starts to
        # play differently; the builds are placeholders, since neither is a release.
        self.assertEqual(
            linux['desync.zplay']['rng_diff_command'],
            'uv run python scripts/replay_rng_diff.py tests/replays/desync.zplay'
            ' --a <build of main 0123456789 (baseline)> --b <build of ref> --frame 110 --calls',
        )
        self.assertIsNone(linux['gfx.zplay']['rng_diff_command'])
        self.assertIsNone(linux['crash.zplay']['rng_diff_command'])
        # ...and none of it can end the report's script.
        self.assertNotIn('</script><script>', html)


if __name__ == '__main__':
    main()
