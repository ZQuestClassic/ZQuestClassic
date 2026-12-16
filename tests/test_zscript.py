# Compiles every script in tests/scripts and asserts the resulting ZASM is as expected.
#
# To update the ZASM snapshots:
#
#   python tests/test_zscript.py --update
#
# To add a new script to the tests, simply add it to tests/scripts.

import argparse
import os
import sys
import unittest

from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument(
    '--update', action='store_true', default=False, help='Update ZASM snapshots'
)
parser.add_argument(
    '--output',
    action='store_true',
    default=False,
    help='Output diff logs to a subfolder',
)
parser.add_argument('unittest_args', nargs='*')
args = parser.parse_args()

script_dir = Path(os.path.dirname(os.path.realpath(__file__)))
root_dir = script_dir.parent
test_scripts_dir = root_dir / 'tests/scripts'
expected_dir = test_scripts_dir
if args.output or args.update:  # Clear old output
    for path in expected_dir.rglob('*_unexpected.txt'):
        os.remove(path)
tmp_dir = root_dir / '.tmp/test_zscript'
tmp_dir.mkdir(exist_ok=True, parents=True)

sys.path.append(str((root_dir / 'scripts').absolute()))
import run_target


def may_fail_to_compile(script_subpath: Path) -> bool:
    """Whether a snapshot of this script may be of a compile error.

    Any other script has to compile. Otherwise a mistake in a test script (a
    missing include, say) gets recorded as its expected output, and the test
    passes without checking any ZASM.
    """
    return 'errors' in script_subpath.parts or 'err' in script_subpath.stem


class TestZScript(unittest.TestCase):
    def setUp(self):
        self.maxDiff = None

    def compile_script(self, script_path):
        # Change include paths to use resources/ directly, instead of possibly-stale stuff inside a build folder.
        include_paths = [
            str(test_scripts_dir),
            str(root_dir / 'resources/include'),
            str(root_dir / 'resources/headers'),
            str(test_scripts_dir / 'playground'),
        ]
        zasm_path = tmp_dir / 'out.zasm'
        zasm_path.unlink(missing_ok=True)
        args = [
            '-input',
            script_path,
            '-zasm',
            str(zasm_path),
            '-commented',
            '-include',
            ';'.join(include_paths),
            '-unlinked',
            '-delay_cassert',
        ]
        p = run_target.run('zscript', args)
        stdout = p.stdout.replace(str(script_path), script_path.name)
        # Normalize: Error P083: Could not find included file 'auto\test_runner.zs'. Please check your include paths!
        stdout = stdout.replace('auto\\', 'auto/')
        if p.returncode:
            return stdout, False

        zasm = zasm_path.read_text()

        # Remove metadata.
        zasm = '\n'.join(
            [l.strip() for l in zasm.splitlines() if not l.startswith('#')]
        ).strip()

        return '\n'.join([stdout, zasm]), True

    def test_zscript_compiler_expected_zasm(self):
        for script_path in test_scripts_dir.rglob('*.zs'):
            if script_path.name in ['auto.zs', 'auto_tests_quest.zs', 'playground.zs']:
                continue

            with self.subTest(msg=f'compile {script_path.name}'):
                zasm, compiled = self.compile_script(script_path)

                script_subpath = script_path.relative_to(test_scripts_dir)
                # Checked before the snapshot, so that --update can't record
                # a compile error as the expected output.
                if not compiled and not may_fail_to_compile(script_subpath):
                    self.fail(
                        f'{script_subpath.as_posix()} failed to compile. If it is'
                        ' meant to, put it in tests/scripts/errors, or put "err"'
                        f' in its name.\n\n{zasm}'
                    )
                expected_path = expected_dir / script_subpath.with_name(
                    f'{script_subpath.stem}_expected.txt'
                )
                unexpected_path = expected_dir / script_subpath.with_name(
                    f'{script_subpath.stem}_unexpected.txt'
                )

                expected_zasm = None
                if expected_path.exists():
                    expected_zasm = expected_path.read_text()

                if args.update:
                    if expected_zasm != zasm:
                        print(f'updating zasm snapshot {expected_path.name}')
                        expected_path.parent.mkdir(parents=True, exist_ok=True)
                        expected_path.write_text(zasm)
                else:
                    if expected_zasm == None:
                        expected_path.parent.mkdir(parents=True, exist_ok=True)
                        expected_path.write_text(zasm)
                    else:
                        if expected_zasm != zasm and args.output:
                            unexpected_path.parent.mkdir(parents=True, exist_ok=True)
                            unexpected_path.write_text(zasm)
                        self.assertEqual(expected_zasm, zasm)


if __name__ == '__main__':
    sys.argv[1:] = args.unittest_args
    unittest.main()
