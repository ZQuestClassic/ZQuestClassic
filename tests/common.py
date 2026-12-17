import concurrent.futures
import difflib
import json
import os
import platform
import subprocess
import sys
import unittest

from pathlib import Path

script_dir = Path(os.path.dirname(os.path.realpath(__file__)))
root_dir = script_dir.parent
releases_dir = root_dir / '.tmp/releases'
test_builds_dir = root_dir / '.tmp/test_builds'


def get_test_concurrency() -> int:
    return max(1, (os.cpu_count() or 1) - 1)


# The platform a CI unit test job runs on, as "<system>-<arch>-<compiler>" (ex:
# "Linux-x64-clang", "Windows-win32-msvc"), or None outside of CI.
def get_ci_platform() -> str | None:
    if 'CI' not in os.environ or 'ZC_CI_ARCH' not in os.environ:
        return None
    return f"{platform.system()}-{os.environ['ZC_CI_ARCH']}-{os.environ.get('CXX', '')}"


def skip_unless_ci_platform(*platforms: str):
    """
    Skips the calling test in CI on every platform but these (see
    get_ci_platform). For slow tests of things that are the same on every
    platform, which cost runner time on each of them for nothing. Everywhere
    else (a developer's machine) the test runs.
    """
    ci_platform = get_ci_platform()
    if ci_platform and ci_platform not in platforms:
        raise unittest.SkipTest(f'in CI, only runs on: {", ".join(platforms)}')


def submit_all(fn, items):
    """
    Submit fn(item) for every item to a thread pool (sized to the machine),
    returning the open executor and a dict mapping each item to its Future.

    The work runs concurrently while the caller consumes results in whatever
    (deterministic) order it likes via future.result(), which re-raises any
    exception from the worker at the point it's consumed. The caller is
    responsible for keeping the executor alive until all results are read,
    e.g. by using it as a context manager.
    """
    executor = concurrent.futures.ThreadPoolExecutor(max_workers=get_test_concurrency())
    futures = {item: executor.submit(fn, item) for item in items}
    return executor, futures


# TODO: this is a duplicated function
def get_release_platform() -> ['mac', 'windows', 'linux']:
    system = platform.system()
    if system == 'Darwin':
        return 'mac'
    elif system == 'Windows':
        return 'windows'
    elif system == 'Linux':
        return 'linux'
    else:
        raise Exception(f'unexpected system: {system}')


def get_recent_release_tag(args: list[str]):
    command = f'git describe --tags --abbrev=0 ' + ' '.join(args)
    return subprocess.check_output(command.split(' '), encoding='utf-8').strip()


def parse_json(json_str: str, context: str):
    try:
        return json.loads(json_str)
    except Exception as e:
        print(f'could not parse json:\n{json_str}\n\n{context}', file=sys.stderr)
        raise e


# Whether snapshot tests write their output as the new expected output instead
# of comparing against it: set by `pytest --update` (see conftest.py).
update_snapshots = False
# The snapshots that --update changed, which conftest.py lists when the tests
# end (pytest hides what a passing test prints).
updated_snapshots: list[Path] = []


def main():
    """Runs the tests of the test file being run directly with pytest, passing
    on the arguments (--update included)."""
    import pytest

    sys.exit(pytest.main(sys.argv))


class ZCTestCase(unittest.TestCase):
    def expect_snapshot(self, expected_path: Path, actual: str):
        expected = None
        if expected_path.exists():
            expected = expected_path.read_text()

        if update_snapshots:
            if expected != actual:
                updated_snapshots.append(expected_path)
                expected_path.parent.mkdir(parents=True, exist_ok=True)
                expected_path.write_text(actual)
        else:
            if expected == None:
                expected_path.parent.mkdir(parents=True, exist_ok=True)
                expected_path.write_text(actual)
            else:
                if expected != actual:
                    lines = list(
                        difflib.context_diff(
                            expected.splitlines(keepends=True),
                            actual.splitlines(keepends=True),
                        )
                    )
                    # Limit to 1000 lines.
                    lines = lines[:1000]
                    self.fail(''.join(lines))
