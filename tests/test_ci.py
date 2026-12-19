import json
import os
import platform
import shutil
import subprocess
import sys
import tempfile
import unittest
import unittest.mock
import zipfile

from pathlib import Path

from common import main

script_dir = Path(os.path.dirname(os.path.realpath(__file__)))
root_dir = script_dir.parent
tmp_dir = root_dir / '.tmp/test_ci'

sys.path.append(str((root_dir / 'scripts').absolute()))
import run_target

CI = 'CI' in os.environ
is_mac = platform.system() == 'Darwin'
is_windows = platform.system() == 'Windows'
is_linux = platform.system() == 'Linux'


class TestCi(unittest.TestCase):
    def setUp(self):
        self.maxDiff = None
        self.build_folder = run_target.get_build_folder()
        self.ci_script = root_dir / '.github' / 'workflows' / 'ci.py'

        if tmp_dir.exists():
            shutil.rmtree(tmp_dir)
        tmp_dir.mkdir(parents=True)

    def run_ci(self, args: list, env=None):
        cmd = [sys.executable, str(self.ci_script)] + args
        print(f"Running: {' '.join(cmd)}")
        return subprocess.check_call(cmd, env=env)

    def test_ci(self):
        if 'CI' in os.environ:
            self.skipTest('this test is only for local development')

        packages_dir = tmp_dir / 'packages'
        extracted_dir = tmp_dir / 'extracted-package'

        self.run_ci(
            ['package', '--repo', 'dummy/repo', '--packages-dir', str(packages_dir)],
        )

        package = next(packages_dir.glob('*.*'))
        print(f'extracting package: {package}')

        self.run_ci(
            [
                'extract-package',
                '--repo',
                'dummy/repo',
                '--package',
                str(package),
                '--build-folder',
                str(extracted_dir),
            ],
        )

        print('running replay tests')

        self.run_ci(
            [
                'replay-tests',
                '--repo',
                'dummy/repo',
                '--build-folder',
                str(extracted_dir),
                '--extra-args=--filter=circle.zplay',
            ],
        )

        # TODO: add a test for the compare command


class TestReplayReport(unittest.TestCase):
    """The helpers behind `ci.py report-replay-uploads`, on hand-made jobs and
    test results."""

    @classmethod
    def setUpClass(cls):
        sys.path.append(str((root_dir / '.github/workflows').absolute()))
        import ci_replay_uploads
        import ci_test

        cls.ci = ci_replay_uploads
        cls.ci_test = ci_test

    def setUp(self):
        self.maxDiff = None
        self.work_dir = Path(tempfile.mkdtemp(prefix='test_ci_replays_'))

    def tearDown(self):
        shutil.rmtree(self.work_dir)

    def test_replay_uploads_outcome(self):
        def Job(name, conclusion):
            return {'name': name, 'conclusion': conclusion}

        linux = 'test (ubuntu-22.04, x64, clang, 4, RelWithDebInfo, true) / '
        windows = 'test (windows-2022, x64, msvc, 5, Release) / '
        jobs = [
            Job(linux + 'Replays 1/4', 'failure'),
            Job(linux + 'Replay uploads 1/4', 'success'),
            Job(linux + 'Replay uploads 2/4', 'success'),
            # The platforms without uploaded replays list the job skipped,
            # with its matrix name unexpanded.
            Job(windows + 'Replay uploads ${{ matrix.shard_index }}/${{ matrix.num_shards }}', 'skipped'),
            # The job asking, still running.
            Job('Replay uploads report', None),
            Job('web', 'failure'),
        ]
        outcome = self.ci._replay_uploads_outcome
        self.assertEqual(outcome(jobs), 'success')

        jobs[1]['conclusion'] = 'cancelled'
        self.assertEqual(outcome(jobs), 'other')

        jobs[2]['conclusion'] = 'failure'
        self.assertEqual(outcome(jobs), 'failure')

        self.assertEqual(outcome([jobs[0], jobs[3]]), 'none')
        self.assertEqual(outcome([]), 'none')

    def test_is_replays_job_of(self):
        def is_job(name, platform=('ubuntu-22.04', 'x64', 'clang')):
            return self.ci_test.is_replays_job_of({'name': name}, *platform)

        self.assertTrue(
            is_job('test (ubuntu-22.04, x64, clang, 4, RelWithDebInfo) / Replays 1/4')
        )
        # A release branch's matrix has no shard count.
        self.assertTrue(
            is_job('test (ubuntu-22.04, x64, clang, RelWithDebInfo) / Replays 6/6')
        )
        self.assertTrue(is_job('test (ubuntu-22.04, x64, clang) / Replays 1/1'))
        # Other platforms, other jobs of the platform, and the same job when
        # its build failed (its matrix name is left unexpanded).
        for name in [
            'test (ubuntu-22.04, x64, gcc, 1, RelWithDebInfo) / Replays 1/1',
            'test (ubuntu-22.04-arm, aarch64, clang, 4, RelWithDebInfo) / Replays 1/4',
            'test (ubuntu-22.04, x64, clang, 4, RelWithDebInfo) / Unit tests',
            'test (ubuntu-22.04, x64, clang, 4, RelWithDebInfo) / Replay uploads 1/6',
            'test (ubuntu-22.04, x64, clang, 4, RelWithDebInfo) / Replays ${{ matrix.shard_index }}/${{ matrix.num_shards }}',
            'web',
        ]:
            self.assertFalse(is_job(name), name)

    def test_find_baseline_build(self):
        repo = 'owner/repo'

        def Run(id, updated_at, artifacts, full_name=repo):
            return {
                'id': id,
                'updated_at': updated_at,
                'head_repository': {'full_name': full_name},
                'artifacts_url': f'artifacts/{id}',
                '_artifacts': [{'name': n, 'expired': e} for n, e in artifacts],
            }

        prefix = 'build-ubuntu-22.04-x64-clang-'
        build = prefix + 'RelWithDebInfo'
        runs = [
            # Newest first, as the API lists them. Finished after this run began.
            Run(6, '2026-01-06T00:00:00Z', [(build, False)]),
            # A fork's pull request from a branch of the same name.
            Run(5, '2026-01-05T00:00:00Z', [(build, False)], 'fork/repo'),
            # Did not pass.
            Run(4, '2026-01-04T00:00:00Z', [(build, False)]),
            # Its build is gone, or was never made.
            Run(3, '2026-01-03T00:00:00Z', [(build, True)]),
            Run(2, '2026-01-02T00:00:00Z', [('build-other', False)]),
            Run(1, '2026-01-01T00:00:00Z', [(build, False)]),
        ]

        class FakeGitHub:
            def paginate(self, path, list_item=None, **params):
                if path.startswith('artifacts/'):
                    run_id = int(path.split('/')[1])
                    return iter(next(r for r in runs if r['id'] == run_id)['_artifacts'])
                return iter(runs)

        asked = []

        def passed(gh, run):
            asked.append(run['id'])
            return run['id'] != 4

        run, artifact = self.ci_test.find_baseline_build(
            FakeGitHub(), repo, 'main', prefix, '2026-01-05T12:00:00Z', passed
        )
        self.assertEqual(run['id'], 1)
        self.assertEqual(artifact['name'], build)
        self.assertEqual(asked, [4, 3, 2, 1])

        run, artifact = self.ci_test.find_baseline_build(
            FakeGitHub(), repo, 'main', prefix, '2026-01-05T12:00:00Z', lambda gh, run: False
        )
        self.assertEqual((run, artifact), (None, None))

    # How the two sides of a compare report are told apart. The report itself
    # is covered by test_compare_report.py.
    def test_compare_report_sides(self):
        sys.path.append(str(script_dir))
        import compare_replays

        def write(path: Path, runs_on):
            path.parent.mkdir(parents=True)
            path.write_text(
                json.dumps(
                    {
                        'runs_on': runs_on,
                        'arch': 'x64',
                        'ci': True,
                        'workflow_run_id': 1,
                        'git_ref': 'ref',
                        'zc_version': '',
                        'time': '',
                        'runs': [[{'name': 'a', 'directory': 'a', 'path': 'a'}]],
                    }
                ),
                'utf-8',
            )

        def collect(directory):
            test_runs = compare_replays.collect_many_test_results_from_dir(directory)
            return [
                (t.runs_on, t.is_baseline)
                for t in compare_replays.order_baselines_first(test_runs)
            ]

        # Both sides in one directory, told apart by path, as the uploaded
        # replays' artifacts have them.
        both = self.work_dir / 'both'
        write(both / 'replay_uploads_test_results/test_results.json', 'ubuntu-22.04')
        write(
            both / 'replay_uploads_baseline/test_results/test_results.json',
            'ubuntu-22.04',
        )
        self.ci_test.mark_baseline_test_results(
            both, lambda path: 'replay_uploads_baseline' in path.parts
        )
        self.assertEqual(
            collect(both), [('ubuntu-22.04', True), ('ubuntu-22.04', False)]
        )

        # Without marked baselines the order is left alone: the first is it.
        neither = self.work_dir / 'neither'
        write(neither / '1/test_results.json', 'windows-2022')
        write(neither / '2/test_results.json', 'ubuntu-22.04')
        self.ci_test.mark_baseline_test_results(neither, lambda _: False)
        self.assertEqual(
            collect(neither), [('windows-2022', False), ('ubuntu-22.04', False)]
        )

    def test_read_moved_pins(self):
        key = '00DB859E3DE649356F33ABF6C6B4F5E9/82d4e8f7-37d0-4724-88f6-f79d361e162c.zplay'
        pin = {'length': 10, 'frames': 9, 'baseline': 'ab' * 32}
        path = self.work_dir / 'refresh.json'

        def read(moved):
            path.write_text(json.dumps({'moved': moved}), 'utf-8')
            return self.ci._read_moved_pins(path)

        self.assertEqual(read({}), {})
        self.assertEqual(read({key: pin}), {key: pin})
        # The file can come from a job that ran a fork's code.
        for bad_key, bad_pin in [
            ('../' + key, pin),
            (key, {**pin, 'baseline': 'not a sha'}),
            (key, {**pin, 'frames': '9'}),
            (key, {**pin, 'extra': 1}),
            (key, 'pin'),
        ]:
            with self.assertRaises(SystemExit), self.assertLogs(level='ERROR') as logs:
                read({bad_key: bad_pin})
            self.assertIn('Not a known good replay pin', logs.output[0])

    def test_replay_uploads_update(self):
        def Key(n):
            return f'{n:032X}/82d4e8f7-37d0-4724-88f6-f79d361e162c.zplay'

        def Pin(frames, baseline):
            return {'length': frames + 1, 'frames': frames, 'baseline': baseline * 32}

        before = {Key(1): Pin(10, 'aa'), Key(2): Pin(10, 'bb'), Key(3): Pin(10, 'cc')}
        after = {
            # Uploaded again with more play, re-recorded, and new. Key(3) no
            # longer passes.
            Key(1): Pin(20, 'ee'),
            Key(2): Pin(10, 'ff'),
            Key(4): Pin(5, 'dd'),
        }
        sections = self.ci._describe_replay_uploads_update(before, after)
        self.assertEqual(
            sections,
            {
                'Removed (no longer passes)': [Key(3)],
                'Added, run by CI': [Key(4)],
                'Different length': [Key(1)],
                'Re-recorded': [Key(2)],
            },
        )
        body = self.ci._replay_uploads_update_body(
            sections, before, after, 'https://run', 'CI runs some', {f'{1:032X}': 'Quest 1'}
        )
        self.assertIn('CI runs some', body)
        self.assertIn('1 replay stopped passing', body)
        self.assertIn('<b>Added, run by CI</b>: 1 (CI runs 5 frames of them)', body)
        # Each replay is under a line for its quest: its name, if known, and
        # its hash.
        replay = '82d4e8f7-37d0-4724-88f6-f79d361e162c.zplay'
        self.assertIn(f'{3:032X}\n  {replay}  10 frames, CI ran all', body)
        self.assertIn(f'Quest 1 ({1:032X})\n  {replay}  10 -> 20 frames, CI runs all', body)
        self.assertIn(f'{4:032X}\n  {replay}  5 frames, CI runs all', body)

        self.assertEqual(self.ci._describe_replay_uploads_update(before, before), {})

        # How much of a replay CI runs is not a change to the replay, but is
        # listed.
        shorter = {k: {**pin, 'assert_frames': 3} for k, pin in before.items()}
        shorter[Key(3)] = before[Key(3)]
        shorter[Key(5)] = {**Pin(4, 'aa'), 'assert_frames': 0}
        sections = self.ci._describe_replay_uploads_update(before, shorter)
        self.assertEqual(
            sections,
            {
                'Added, skipped by CI': [Key(5)],
                'Runs a different part in CI': [Key(1), Key(2)],
            },
        )
        body = self.ci._replay_uploads_update_body(
            sections, before, shorter, 'https://run', 'CI runs some', {}
        )
        self.assertNotIn('stopped passing', body)
        self.assertIn(f'{1:032X}\n  {replay}  10 frames, CI runs all -> 3', body)
        self.assertIn(f'{5:032X}\n  {replay}  4 frames, CI runs none', body)
        self.assertIn('(CI runs 20 -> 6 frames of them)', body)
        del shorter[Key(5)]
        self.ci._check_pins(shorter)

    def test_count_failing_replays(self):
        def Run(name, success):
            return {'name': name, 'success': success}

        # Two platforms; only the last attempt of each counts.
        for shard, runs in [
            (
                'linux',
                [[Run('a', False), Run('b', False)], [Run('a', True), Run('b', False)]],
            ),
            ('windows', [[Run('b', False), Run('c', False), Run('d', True)]]),
        ]:
            path = self.work_dir / shard / 'test_results.json'
            path.parent.mkdir()
            path.write_text(json.dumps({'runs': runs}), 'utf-8')
        self.assertEqual(self.ci_test._count_failing_replays(self.work_dir), 2)

    def test_comment_on_replay_suite(self):
        marker = self.ci_test.REPLAY_SUITE_REPORT_MARKER

        class FakeGitHub:
            def __init__(self):
                self.run = {
                    'event': 'pull_request',
                    'head_sha': 'a' * 40,
                    'pull_requests': [{'number': 7}],
                }
                self.pr = {
                    'number': 7,
                    'head': {'sha': 'a' * 40},
                    'comments_url': 'comments',
                }
                self.comments = []
                self.writes = []

            def get(self, path, **params):
                return self.run if '/actions/runs/' in path else self.pr

            def paginate(self, path, **params):
                return iter(self.comments)

            def post(self, path, body=None):
                self.writes.append(('POST', body['body']))
                return unittest.mock.Mock()

            def request(self, method, path, **kwargs):
                self.writes.append((method, kwargs['json']['body']))
                return unittest.mock.Mock()

        gh = FakeGitHub()
        ctx = unittest.mock.Mock(repo='owner/repo')

        def comment(create=True):
            with unittest.mock.patch.object(
                self.ci_test, 'github_from_env', lambda: gh
            ):
                self.ci_test._comment_on_replay_suite(
                    ctx, 1, lambda run: 'body', create=create
                )
            writes, gh.writes = gh.writes, []
            return writes

        # A passing run leaves a pull request without a comment alone.
        self.assertEqual(comment(create=False), [])
        self.assertEqual(comment(), [('POST', f'{marker}\nbody')])

        # Only the bot's own comment is edited.
        gh.comments = [
            {'user': {'type': 'User'}, 'body': f'{marker}\nfake', 'url': 'c1'}
        ]
        self.assertEqual(comment(create=False), [])
        gh.comments.append(
            {'user': {'type': 'Bot'}, 'body': f'{marker}\nold', 'url': 'c2'}
        )
        self.assertEqual(comment(create=False), [('PATCH', f'{marker}\nbody')])

        # Not for a push, nor once the pull request has moved on.
        gh.pr['head']['sha'] = 'b' * 40
        with self.assertLogs(level='INFO') as logs:
            self.assertEqual(comment(), [])
        self.assertIn('#7 has moved on', logs.output[0])
        gh.pr['head']['sha'] = 'a' * 40
        gh.run['event'] = 'push'
        self.assertEqual(comment(), [])
        # A run started by hand on the pull request's branch counts.
        gh.run['event'] = 'workflow_dispatch'
        self.assertEqual(comment(create=False), [('PATCH', f'{marker}\nbody')])

    def test_failures_in_report_comment(self):
        before = self.ci._failures_in_report_comment
        marker = self.ci.REPLAY_REPORT_MARKER
        accept = self.ci.REPLAY_REPORT_ACCEPT_MARKER
        failed = f'{marker}\n## Replays (uploaded): 2 failed on abc\n\ntable\n\n[Compare report](url).'
        self.assertEqual(
            before({'body': f'{failed}\n\n{accept}\nIf every change is intended'}),
            '2 failed on abc\n\ntable\n\n[Compare report](url).',
        )
        # A comment that is not about failures has nothing to keep.
        self.assertIsNone(
            before({'body': f'{marker}\n## Replays (uploaded): all pass'})
        )
        self.assertIsNone(before({'body': failed}))
        self.assertIsNone(before(None))

        # While a refresh runs, the comment links to it, once.
        started = self.ci._with_refresh_started
        body = f'{failed}\n\n{accept}\nIf every change is intended'
        noted = started(body, 'run1')
        self.assertEqual(
            noted,
            f'{failed}\n\n{accept}\n**Refresh started:** [this run](run1) is re-recording them.'
            '\n\nIf every change is intended',
        )
        self.assertEqual(started(noted, 'run2'), noted.replace('run1', 'run2'))
        self.assertIsNone(started(failed, 'run1'))
        self.assertEqual(
            self.ci._failures_in_report_comment({'body': noted}),
            self.ci._failures_in_report_comment({'body': body}),
        )

        # And once the refreshed commit passes.
        before = self.ci._before_refresh_in_report_comment
        sha = 'a' * 40
        refreshed = (
            f'{marker}\n## Replays (uploaded): re-recorded 2 uploaded replay baselines\n\n'
            f'Committed to `b` as {sha}, and CI is running on it.'
        )
        kept = '### Before: 2 failed on abc\n\ntable'
        passed = f'Baselines were re-recorded in {sha[:10]}.\n\n{kept}'
        self.assertEqual(before({'body': f'{refreshed}\n\n{kept}'}, sha), passed)
        self.assertIsNone(before({'body': f'{refreshed}\n\n{kept}'}, 'b' * 40))
        self.assertIsNone(before({'body': refreshed}, sha))
        self.assertIsNone(before({'body': failed}, sha))
        self.assertIsNone(before(None, sha))

        # A later passing run (the pull request's own, a later push) keeps
        # what the first one kept.
        all_pass = f'{marker}\n## Replays (uploaded): all pass on {sha[:10]}'
        self.assertEqual(before({'body': f'{all_pass}\n\n{passed}'}, sha), passed)
        self.assertEqual(
            before({'body': f'{all_pass}\n\n{passed}'}, 'b' * 40), passed
        )
        self.assertIsNone(before({'body': all_pass}, sha))

    def test_table_cell(self):
        self.assertEqual(
            self.ci._table_cell('CHECK failed at x.cpp:1 f: a || b'),
            'CHECK failed at x.cpp:1 f: a \\|\\| b',
        )
        # A title can come from a job that ran a fork's code.
        self.assertEqual(
            self.ci._table_cell('[x](http://e) @all\n<b>'),
            '\\[x\\]\\(http://e\\) &#64;all &lt;b\\>',
        )


if __name__ == '__main__':
    main()
