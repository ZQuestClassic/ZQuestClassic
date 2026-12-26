# Compiles every script in tests/scripts and asserts the resulting ZASM is as expected.
#
# To update the ZASM snapshots:
#
#   uv run pytest tests/test_zscript.py --update
#
# or:
#
#   uv run python tests/update_snapshots.py
#
# To add a new script to the tests, simply add it to tests/scripts.

import json
import os
import platform
import re
import subprocess
import sys

from pathlib import Path

from common import ZCTestCase, main, parse_json, skip_unless_ci_platform, submit_all

CI = 'CI' in os.environ

script_dir = Path(os.path.dirname(os.path.realpath(__file__)))
root_dir = script_dir.parent
test_scripts_dir = root_dir / 'tests/scripts'
expected_dir = test_scripts_dir
tmp_dir = root_dir / '.tmp/test_zscript'
tmp_dir.mkdir(exist_ok=True, parents=True)

sys.path.append(str((root_dir / 'scripts').absolute()))
import run_target


def strip_scripts_dir(text: str) -> str:
    """Makes the paths of included test scripts relative, with forward slashes, since they
    differ per machine.

    The folder is matched as written natively, with forward slashes, and escaped as in JSON.
    """
    native = str(test_scripts_dir)
    for folder in {native, test_scripts_dir.as_posix(), json.dumps(native)[1:-1]}:
        pattern = re.escape(folder) + r'(?:\\\\|[\\/])([^\s\'"\]]+)'
        text = re.sub(pattern, lambda m: re.sub(r'\\\\|\\', '/', m.group(1)), text)
    return text


def strip_node_ids(zasm: str) -> str:
    """Drops the node ids from ZASM comments: `if() #390 Test` becomes `if() Test`.

    Each statement type numbers its nodes in parse order across every file the
    compiler reads, so an edit to a shared header renumbers the ids in every
    snapshot that includes it, without changing any ZASM.
    """
    return re.sub(r'\) #\d+', ')', zasm)


def may_fail_to_compile(script_subpath: Path) -> bool:
    """Whether a snapshot of this script may be of a compile error.

    Any other script has to compile. Otherwise a mistake in a test script (a
    missing include, say) gets recorded as its expected output, and the test
    passes without checking any ZASM.
    """
    return 'errors' in script_subpath.parts or 'err' in script_subpath.stem


class TestZScript(ZCTestCase):
    def setUp(self):
        self.maxDiff = None

    def test_zscript(self):
        # TODO: set this via CLI
        include_paths = [
            str(test_scripts_dir),
            str(root_dir / 'resources/include'),
            str(root_dir / 'resources/headers'),
            str(test_scripts_dir / 'playground'),
        ]
        resources_folder = run_target.get_build_folder()
        if resources_folder.name == 'bin':
            resources_folder = resources_folder / '../share/zquestclassic'
        (resources_folder / 'includepaths.txt').write_text(';'.join(include_paths))

        run_target.check_run(
            'zscript',
            ['-test-zc', str(root_dir / 'tests')],
        )

    def test_zscript_vscode_extension(self):
        if 'emscripten' in str(run_target.get_build_folder()):
            return
        # Nearly all of this is the extension's own TypeScript, and it is the
        # slowest unit test there is (2-4 minutes on each platform). One Linux
        # and one Windows runner cover what differs: file paths, and how the
        # compiler is launched.
        skip_unless_ci_platform('Linux-x64-clang', 'Windows-x64-msvc')

        exe_name = 'npm.cmd' if platform.system() == 'Windows' else 'npm'
        subprocess.check_call(
            [exe_name, 'install'],
            cwd=root_dir / 'vscode-extension',
        )
        subprocess.check_call(
            [exe_name, 'run', 'compile'],
            cwd=root_dir / 'vscode-extension',
        )
        subprocess.check_call(
            [exe_name, 'run', 'test'],
            cwd=root_dir / 'vscode-extension',
            env={
                **os.environ,
                'ZC_DISABLE_DEBUG': '1',
                'BUILD_FOLDER': str(run_target.get_build_folder()),
            },
        )

    def compile_script(self, script_path):
        # Run the compiler '-metadata' for every script for coverage, but only keep
        # the full results in the stdout for this one script.
        elide_metadata = script_path.name != 'metadata.zs'
        elide_scopes = script_path.name != 'scopes.zs'
        elide_source_lines = (
            script_path.name != 'metadata.zs' and script_path.name != 'scopes.zs'
        )

        # Change include paths to use resources/ directly, instead of possibly-stale stuff inside a build folder.
        include_paths = [
            str(test_scripts_dir),
            str(root_dir / 'resources/include'),
            str(root_dir / 'resources/headers'),
            str(test_scripts_dir / 'playground'),
        ]
        # Use a zasm path unique to this script so parallel runs don't clobber each other.
        slug = script_path.relative_to(test_scripts_dir).as_posix().replace('/', '_')
        zasm_path = tmp_dir / f'{slug}.zasm'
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
            '-json',
            '-metadata',
        ]
        env = {**os.environ, 'TEST_ZSCRIPT': '1', 'ZC_DISABLE_DEBUG': '1'}
        if elide_scopes:
            args.append('-no-emit-inlined-functions')
        p = run_target.run(
            'zscript',
            args,
            env=env,
        )
        stderr = p.stderr.replace(str(script_path), script_path.name).strip()
        stdout = p.stdout.replace(str(script_path), script_path.name)
        stderr = strip_scripts_dir(stderr)
        stdout = strip_scripts_dir(stdout)

        def recursive_len(l):
            if not l:
                return 0
            else:
                c = len(l)
                for child in l:
                    c += recursive_len(child['children'])
                return c

        data = parse_json(stdout, context=f'stderr:\n\n{stderr}')
        metadata = data.get('metadata')
        if metadata:
            if elide_metadata:
                metadata['currentFileSymbols'] = recursive_len(
                    metadata['currentFileSymbols']
                )
                metadata['symbols'] = len(metadata['symbols'])
                metadata['identifiers'] = len(metadata['identifiers'])
                metadata['elided'] = True
            else:
                for symbol in metadata['symbols'].values():
                    symbol['loc']['uri'] = 'URI'
            stdout = json.dumps(data, indent=2)

        if p.returncode:
            return f'stderr:\n\n{stderr}\n\nstdout:\n\n{stdout}\n', False

        zasm = zasm_path.read_text()

        # Remove the scopes and metadata (ex: `#ZASM_VERSION`) from ZASM.
        # This metadata is unrelated to the -metadata switch.
        zasm, debug_data = zasm.split('\nScopes:', 2)
        zasm = '\n'.join(
            [l.strip() for l in zasm.splitlines() if not l.startswith('#')]
        ).strip()
        zasm = strip_node_ids(zasm)

        if elide_source_lines:
            lines = zasm.splitlines()
            lines = [l[: l.rindex('|')].strip() if '|' in l else l for l in lines]
            zasm = '\n'.join(lines)
        else:
            zasm = zasm.replace('../', '')

        result = f'stderr:\n\n{stderr}\n\nstdout:\n\n{stdout}\n\nzasm:\n\n{zasm}\n'

        if not elide_scopes:
            debug_data = debug_data.replace('../', '')
            result += f'\ndebug data:\n\n{debug_data}\n'

        return result, True

    def test_metadata_orig_path_not_canonical(self):
        """The VS Code extension compiles a copy of the open file, and ignores imports
        of the original. That has to work however the original's path is written, or a
        file that imports the open file back makes the compiler recurse forever.
        """
        folder = tmp_dir / 'metadata_orig_path'
        folder.mkdir(exist_ok=True)
        opened = folder / 'opened.zs'
        opened.write_text('#include "other.zs"\nint opened_var = 1;\n')
        (folder / 'other.zs').write_text(
            f'#include "{opened.as_posix()}"\nint other_var = opened_var;\n'
        )
        opened_copy = folder / 'opened_copy.zs'
        opened_copy.write_text(opened.read_text())
        entry = folder / 'entry.zs'
        entry.write_text(f'#include "{opened_copy.as_posix()}"\n')

        if platform.system() == 'Windows':
            orig_path = folder / 'OPENED.zs'
        else:
            link = tmp_dir / 'metadata_orig_path_link'
            link.unlink(missing_ok=True)
            link.symlink_to(folder, target_is_directory=True)
            orig_path = link / 'opened.zs'

        run_target.check_run(
            'zscript',
            [
                '-input',
                str(entry),
                '-include',
                ';'.join([str(folder), str(root_dir / 'resources/include')]),
                '-unlinked',
                '-delay_cassert',
                '-force_ignore',
                str(orig_path),
                '-metadata',
                '-metadata-tmp-path',
                str(opened_copy),
                '-metadata-orig-path',
                str(orig_path),
                '-json',
                '-no-codegen',
            ],
        )

    def test_zscript_compiler_expected_zasm(self):
        script_paths = list(test_scripts_dir.rglob('*.zs'))
        script_paths += list((test_scripts_dir / 'newbie_boss').rglob('*.z'))
        script_paths = [
            script_path
            for script_path in script_paths
            if script_path.name
            not in ['auto.zs', 'auto_tests_quest.zs', 'playground.zs', 'z3.zs']
        ]

        executor, futures = submit_all(self.compile_script, script_paths)
        with executor:
            for script_path in script_paths:
                with self.subTest(msg=f'compile {script_path.name}'):
                    output, compiled = futures[script_path].result()
                    script_subpath = script_path.relative_to(test_scripts_dir)
                    # Checked before the snapshot, so that --update can't record
                    # a compile error as the expected output.
                    if not compiled and not may_fail_to_compile(script_subpath):
                        self.fail(
                            f'{script_subpath.as_posix()} failed to compile. If it is'
                            ' meant to, put it in tests/scripts/errors, or put "err"'
                            f' in its name.\n\n{output}'
                        )
                    expected_path = expected_dir / script_subpath.with_name(
                        f'{script_subpath.stem}_expected.txt'
                    )
                    self.expect_snapshot(expected_path, output)

    # The lint compares against the tip of releases/2.55, and some of what it finds is only
    # the two branches being out of step (say, a quest rule picked to 2.55 but not pushed
    # there yet). It reports those as warnings (exit code 2), which only warn here.
    def test_zscript_version_docs(self):
        # The same on every platform, and runs once so a warning shows up once.
        skip_unless_ci_platform('Linux-x64-clang')

        p = subprocess.run(
            [sys.executable, root_dir / 'scripts/lint_zscript_versions.py'],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            encoding='utf-8',
        )
        if p.returncode == 0:
            return
        if p.returncode != 2:
            self.fail(f'lint_zscript_versions.py failed:\n{p.stdout}')

        message = f'lint_zscript_versions.py has warnings:\n{p.stdout}'
        print(f'\nWARNING: {message}', file=sys.stderr)
        if 'GITHUB_ACTIONS' in os.environ:
            # A workflow command, which the Actions UI shows in the run's summary. It is one
            # line, so the newlines are escaped.
            escaped = message.replace('%', '%25').replace('\r', '%0D').replace('\n', '%0A')
            print(f'::warning title=ZScript version docs::{escaped}', flush=True)


if __name__ == '__main__':
    main()
