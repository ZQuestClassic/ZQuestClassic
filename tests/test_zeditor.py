# Tests the editor.
#
# To run:
#
#   python tests/test_zeditor.py

import concurrent.futures
import json
import os
import platform
import shutil
import struct
import subprocess
import sys
import unittest

from pathlib import Path

from replays import ReplayTestResults

script_dir = Path(os.path.dirname(os.path.realpath(__file__)))
root_dir = script_dir.parent
tmp_dir = root_dir / '.tmp/test_zeditor'
tmp_dir.mkdir(exist_ok=True, parents=True)

sys.path.append(str((root_dir / 'scripts').absolute()))
import run_target


class TestZEditor(unittest.TestCase):
    def setUp(self):
        self.maxDiff = None

    def test_zeditor(self):
        if 'emscripten' in str(run_target.get_build_folder()):
            return

        run_target.check_run(
            'zeditor',
            ['-test-zc', root_dir / 'tests'],
        )

    def quick_assign(self, qst_path):
        allegro_log_path = tmp_dir / 'allegro.log'
        if allegro_log_path.exists():
            allegro_log_path.unlink()
        args = [
            '-headless',
            '-quick-assign',
            qst_path,
        ]
        try:
            run_target.check_run(
                'zeditor',
                args,
                env={
                    **os.environ,
                    'ALLEGRO_LEGACY_TRACE': str(allegro_log_path),
                    # Record script source paths relative to the repo, not the build folder.
                    'ZC_SCRIPT_SOURCE_ROOT': str(root_dir),
                },
            )
        except Exception as e:
            e.add_note(allegro_log_path.read_text())
            raise e

    def run_replay(self, output_dir, args):
        failures = self.replay_failures(output_dir, args)
        if failures:
            self.fail(failures)

    # Runs replays and returns a description of any failures (empty if they all passed).
    # Doesn't touch the test case, so it can run on a worker thread.
    def replay_failures(self, output_dir, args) -> str:
        args = [
            sys.executable,
            root_dir / 'tests/run_replay_tests.py',
            '--build_folder',
            run_target.get_build_folder(),
            '--test_results',
            output_dir,
            '--no_console',
            *args,
        ]
        shutil.rmtree(output_dir, ignore_errors=True)
        output = subprocess.run(args, stdout=subprocess.PIPE, encoding='utf-8')
        test_results_path = output_dir / 'test_results.json'
        if not test_results_path.exists():
            print(output.stdout)
            raise Exception('could not find test_results.json')

        test_results_json = json.loads(test_results_path.read_text('utf-8'))
        results = ReplayTestResults(**test_results_json)

        failing_strs = []
        for run in results.runs[0]:
            if not run.success:
                failing_str = f'({run.name}) failure at frame {run.failing_frame}'
                if run.unexpected_gfx_segments:
                    segments_str = [
                        f'{r[0]}-{r[1]}' for r in run.unexpected_gfx_segments
                    ]
                    failing_str += ': ' + ', '.join(segments_str)
                if run.exceptions:
                    failing_str += '\nExceptions:\n\t' + '\n\t'.join(run.exceptions)
                failing_strs.append(failing_str)

        failing_str = '\n'.join(failing_strs)
        if failing_str:
            failing_str += '\n\nDetails:\n\n' + results.failures_to_string(
                test_results_path.parent
            )
            return failing_str

        if output.returncode != 0:
            return f'run_replay_tests.py exited with code {output.returncode}'
        return ''

    # Simply open the editor with the new quest template.
    def test_file_new(self):
        run_target.check_run(
            'zeditor',
            [
                '-new',
                '-headless',
                '-s',
                '-q',
            ],
        )

    # Resave some quests and assert their replays still pass, to make sure the loading/saving code is not introducing bugs.
    def test_save(self):
        if 'CI' in os.environ and os.environ.get('CXX') == 'gcc':
            raise unittest.SkipTest('skipping tests because gcc')

        if 'emscripten' in str(run_target.get_build_folder()):
            return

        # TODO: Bad exit code 0xFFFF under windows.
        if platform.system() == 'Windows':
            return

        test_cases = [
            ('classic_1st/classic_1st.zplay', 'classic_1st/classic_1st.qst', []),
            ('ss_jenny/ss_jenny.zplay', 'ss_jenny/ss_jenny.qst', []),
            # Mostly works. See https://discord.com/channels/876899628556091432/1368485306394738718/1368803385289211976
            (
                'freedom_in_chains.zplay',
                'freedom_in_chains.qst',
                ['--replay', '--frame', '90000'],
            ),
        ]

        # Resave each quest, then replay them all at once.
        replay_runs = []
        for zplay_path, qst_path, extra_args in test_cases:
            with self.subTest(msg=zplay_path):
                load_qst_path = (
                    qst_path
                    if qst_path.startswith('quests/')
                    else root_dir / 'tests/replays' / qst_path
                )
                tmp_qst_dir = tmp_dir / f'resave-{Path(zplay_path).stem}'
                tmp_qst_dir.mkdir(exist_ok=True)
                tmp_qst_path = tmp_qst_dir / 'tmp.qst'

                run_target.check_run(
                    'zeditor',
                    [
                        '-headless',
                        '-s',
                        '-copy-qst',
                        load_qst_path,
                        tmp_qst_path,
                    ],
                )

                replay_content = (root_dir / 'tests/replays' / zplay_path).read_text(
                    'utf-8'
                )
                replay_content = replay_content.replace(Path(qst_path).name, 'tmp.qst')
                replay_path = tmp_qst_dir / 'tmp.zplay'
                replay_path.write_text(replay_content)

                output_dir = tmp_dir / 'output' / Path(zplay_path).stem
                replay_runs.append((zplay_path, output_dir, [replay_path, *extra_args]))

        with concurrent.futures.ThreadPoolExecutor(len(replay_runs) or 1) as executor:
            futures = {
                zplay_path: executor.submit(self.replay_failures, output_dir, args)
                for zplay_path, output_dir, args in replay_runs
            }
            for zplay_path, future in futures.items():
                with self.subTest(msg=zplay_path):
                    failures = future.result()
                    if failures:
                        self.fail(failures)

    def test_compile_and_quick_assign(self):
        if 'CI' in os.environ and os.environ.get('CXX') == 'gcc':
            raise unittest.SkipTest('skipping tests because gcc')

        if 'emscripten' in str(run_target.get_build_folder()):
            return

        # TODO: set this via CLI
        include_paths = [
            str(root_dir / 'resources/include'),
            str(root_dir / 'resources/headers'),
            str(root_dir / 'tests/scripts'),
            str(root_dir / 'tests/scripts/playground'),
            str(root_dir / 'tests/scripts/alucard/100_rooms_of_wisdom'),
            str(root_dir / 'tests/scripts/alucard/combo_rotator'),
            str(root_dir / 'tests/scripts/freeform_shutters'),
            str(root_dir / 'tests/scripts/newbie_boss'),
            str(root_dir / 'tests/scripts/compat'),
        ]
        resources_folder = run_target.get_build_folder()
        if resources_folder.name == 'bin':
            resources_folder = resources_folder / '../share/zquestclassic'
        (resources_folder / 'includepaths.txt').write_text(';'.join(include_paths))

        test_cases = [
            (
                root_dir / 'tests/replays/playground/playground.qst',
                list((root_dir / 'tests/replays/playground').glob('*.zplay')),
            ),
            (
                root_dir / 'tests/replays/z3/z3.qst',
                list((root_dir / 'tests/replays/z3').glob('*.zplay')),
            ),
        ]
        for replay_path in (root_dir / 'tests/replays/scripting').glob('*.zplay'):
            # newbie_boss.qst was compiled w/o short-circuit boolean logic, which is
            # no longer supported. So newbie_boss.zplay can't work for a re-compiled
            # version.
            # For now, just use an alternative replay to test the post-compile qst.
            if replay_path.name == 'newbie_boss.zplay':
                qst_path = root_dir / 'tests/replays/scripting/newbie_boss.qst'
                replay_path = root_dir / 'tests/replays_misc/newbie_boss_alt.zplay'
                test_cases.append((qst_path, [replay_path]))
                continue

            test_cases.append((replay_path.with_suffix('.qst'), [replay_path]))

        successful_qsts = []
        for qst_path, _ in test_cases:
            with self.subTest(msg=f'compile and quick assign {qst_path.name}'):
                if not test_cases:
                    raise Exception('where are the replays?')

                tmp_qst_path = tmp_dir / qst_path.name
                shutil.copy(qst_path, tmp_qst_path)

                # Currently there is a flaky crash, seemingly only on ubuntu+clang.
                #
                #   Exception: got error running command: zeditor -headless -quick-assign .tmp/test_zeditor/newbie_boss.qst
                #   do_compile_and_slots at compilezscript.cpp:440:1
                #
                # For now, repeat a few times (CI only).
                attempts = 3 if 'CI' in os.environ else 1
                for i in range(attempts):
                    try:
                        self.quick_assign(tmp_qst_path)
                        break
                    except Exception as e:
                        if i == attempts - 1:
                            raise e
                        print(e)

                successful_qsts.append(qst_path)

        all_replay_paths = []
        for qst_path, replay_paths in test_cases:
            if qst_path in successful_qsts:
                for original_replay_path in replay_paths:
                    replay_path = tmp_dir / original_replay_path.name
                    shutil.copy(original_replay_path, replay_path)
                    all_replay_paths.append(replay_path)

        if not all_replay_paths:
            raise Exception('missing replays')

        with self.subTest(msg='replays still pass'):
            output_dir = tmp_dir / 'replays_output'
            if output_dir.exists():
                shutil.rmtree(output_dir)
            self.run_replay(output_dir, all_replay_paths)

    def test_export_strings(self):
        if 'emscripten' in str(run_target.get_build_folder()):
            return

        tsv_path = tmp_dir / 'strings.tsv'
        if tsv_path.exists():
            tsv_path.unlink()
        args = [
            '-headless',
            '-export-strings',
            root_dir / 'tests/replays/classic_1st/classic_1st.qst',
            tsv_path,
        ]
        run_target.check_run('zeditor', args)
        tsv = tsv_path.read_text().splitlines()
        self.assertEqual(
            tsv[2],
            '  IT\'S DANGEROUS TO GO      ALONE! TAKE THIS.	0	0	0	0	0	24	32	192	24	18	0	18	0	1	0	0	0	8 8 0 8	0	0	0	0	1	1	0	0	6	43	9	0	0	-1	7	0	0	-1	7	0	0	1	1',
        )
        self.assertEqual(len(tsv), 37)

    def run_zeditor(self, args):
        allegro_log_path = tmp_dir / 'allegro.log'
        if allegro_log_path.exists():
            allegro_log_path.unlink()
        try:
            run_target.check_run(
                'zeditor',
                ['-headless', *args],
                env={**os.environ, 'ALLEGRO_LEGACY_TRACE': str(allegro_log_path)},
            )
        except Exception as e:
            if allegro_log_path.exists():
                e.add_note(allegro_log_path.read_text())
            raise e

    def test_roundtrip_strings(self):
        if 'emscripten' in str(run_target.get_build_folder()):
            return

        src_qst = root_dir / 'tests/replays/classic_1st/classic_1st.qst'
        work_qst = tmp_dir / 'strings_work.qst'
        export1 = tmp_dir / 'strings1.tsv'
        export2 = tmp_dir / 'strings2.tsv'

        shutil.copy(root_dir / 'tests/replays/playground/playground.qst', work_qst)
        self.run_zeditor(['-export-strings', src_qst, export1])
        self.run_zeditor(['-import-strings', work_qst, export1])
        self.run_zeditor(['-export-strings', work_qst, export2])

        self.assertEqual(
            export1.read_text(),
            export2.read_text(),
            'strings export after import+save differs from original export',
        )

    def test_roundtrip_tiles(self):
        if 'emscripten' in str(run_target.get_build_folder()):
            return

        src_qst = root_dir / 'tests/replays/classic_1st/classic_1st.qst'
        work_qst = tmp_dir / 'tiles_work.qst'
        export1 = tmp_dir / 'tiles1.ztileset'
        export2 = tmp_dir / 'tiles2.ztileset'

        shutil.copy(root_dir / 'tests/replays/playground/playground.qst', work_qst)
        self.run_zeditor(['-export-tiles', src_qst, export1, '0', '5'])
        self.run_zeditor(['-import-tiles', work_qst, export1, '0'])
        self.run_zeditor(['-export-tiles', work_qst, export2, '0', '5'])

        self.assertEqual(
            export1.read_bytes(),
            export2.read_bytes(),
            'tile export after import+save differs from original export',
        )

    def test_roundtrip_guys(self):
        if 'emscripten' in str(run_target.get_build_folder()):
            return

        src_qst = root_dir / 'tests/replays/classic_1st/classic_1st.qst'
        work_qst = tmp_dir / 'guys_work.qst'
        export1 = tmp_dir / 'guys1.guy'
        export2 = tmp_dir / 'guys2.guy'

        shutil.copy(root_dir / 'tests/replays/playground/playground.qst', work_qst)
        self.run_zeditor(['-export-guys', src_qst, export1])
        self.run_zeditor(['-import-guys', work_qst, export1])
        self.run_zeditor(['-export-guys', work_qst, export2])

        self.assertEqual(
            export1.read_bytes(),
            export2.read_bytes(),
            'guys export after import+save differs from original export',
        )

    def test_roundtrip_npc(self):
        if 'emscripten' in str(run_target.get_build_folder()):
            return

        src_qst = root_dir / 'tests/replays/classic_1st/classic_1st.qst'
        work_qst = tmp_dir / 'npc_work.qst'
        export1 = tmp_dir / 'npc1.znpc'
        export2 = tmp_dir / 'npc2.znpc'
        npc_index = 5

        shutil.copy(root_dir / 'tests/replays/playground/playground.qst', work_qst)
        self.run_zeditor(['-export-npc', src_qst, export1, str(npc_index)])
        self.run_zeditor(['-import-npc', work_qst, export1, str(npc_index)])
        self.run_zeditor(['-export-npc', work_qst, export2, str(npc_index)])

        self.assertEqual(
            export1.read_bytes(),
            export2.read_bytes(),
            'npc export after import+save differs from original export',
        )

    def test_roundtrip_doorset(self):
        if 'emscripten' in str(run_target.get_build_folder()):
            return

        src_qst = root_dir / 'tests/replays/classic_1st/classic_1st.qst'
        work_qst = tmp_dir / 'doorset_work.qst'
        export1 = tmp_dir / 'doorset1.zdoors'
        export2 = tmp_dir / 'doorset2.zdoors'
        doorset_index = 0

        shutil.copy(root_dir / 'tests/replays/playground/playground.qst', work_qst)
        self.run_zeditor(['-export-doorset', src_qst, export1, str(doorset_index)])
        self.run_zeditor(['-import-doorset', work_qst, export1, str(doorset_index)])
        self.run_zeditor(['-export-doorset', work_qst, export2, str(doorset_index)])

        self.assertEqual(
            export1.read_bytes(),
            export2.read_bytes(),
            'doorset export after import+save differs from original export',
        )

    def test_import_npc_rejects_old_format(self):
        if 'emscripten' in str(run_target.get_build_folder()):
            return

        qst = root_dir / 'tests/replays/classic_1st/classic_1st.qst'
        work_qst = tmp_dir / 'npc_reject_work.qst'
        old_format_npc = tmp_dir / 'old_format.znpc'

        # V_GUYS_ZNPC_MIN is 57; write a file with section_version=56 to trigger rejection.
        # Format: int32 zversion, int32 zbuild, uint16 section_version, uint16 cversion
        old_format_npc.write_bytes(struct.pack('<iiHH', 0x0255, 0, 56, 0))

        shutil.copy(qst, work_qst)
        with self.assertRaises(Exception):
            self.run_zeditor(['-import-npc', work_qst, old_format_npc, '5'])

        allegro_log = (tmp_dir / 'allegro.log').read_text()
        self.assertIn(
            'Cannot read .znpc packfile with old format (V_GUYS 56 < 57)',
            allegro_log,
        )

    def test_roundtrip_combo(self):
        if 'emscripten' in str(run_target.get_build_folder()):
            return

        src_qst = root_dir / 'tests/replays/classic_1st/classic_1st.qst'
        work_qst = tmp_dir / 'combo_work.qst'
        export1 = tmp_dir / 'combo1.zcombo'
        export2 = tmp_dir / 'combo2.zcombo'
        start_combo = 0
        count = 10

        shutil.copy(root_dir / 'tests/replays/playground/playground.qst', work_qst)
        self.run_zeditor(['-export-combo', src_qst, export1, str(start_combo), str(count)])
        self.run_zeditor(['-import-combo', work_qst, export1, str(start_combo)])
        self.run_zeditor(['-export-combo', work_qst, export2, str(start_combo), str(count)])

        self.assertEqual(
            export1.read_bytes(),
            export2.read_bytes(),
            'combo export after import+save differs from original export',
        )

    def test_package_export(self):
        if (
            'emscripten' in str(run_target.get_build_folder())
            or platform.system() != 'Windows'
        ):
            raise unittest.SkipTest('unsupported platform')

        run_target.check_run(
            'zeditor',
            [
                '-package',
                root_dir / 'tests/replays/classic_1st/classic_1st.qst',
                'package-test',
            ],
        )

        package_dir = run_target.get_build_folder() / 'packages/package-test'
        args_path: Path = package_dir / 'data/zc_args.txt'
        args_path.write_text(args_path.read_text() + ' -q -headless')
        run_target.check_run(
            'zplayer',
            [
                '-package',
            ],
            package_dir / 'data',
        )


if __name__ == '__main__':
    unittest.main()
