# Runs a script in a new quest, for tests that an auto test can't do: ones that need
# something outside the game (like a server), or their own hero or global scripts.
#
# The test starts as a generic script named `Test`, prints with `printf`, and ends with
# `Game->Exit()`.

import os
import re
import shutil
import subprocess
import unittest

from pathlib import Path

from lib import auto_tests_qst

import run_target

root_dir = Path(__file__).resolve().parents[2]

PRELUDE = """
#include "std.zh"

global script onLaunch
{
    void run()
    {
        Game->LoadGenericData(Game->GetGenericScript("Test"))->Running = true;
    }
}
"""


def run_script(name: str, script: str, timeout=60) -> list[str]:
    """Returns the lines that the script printed, and any script errors."""
    build_folder = Path(run_target.get_build_folder()).absolute()
    if 'emscripten' in str(build_folder):
        raise unittest.SkipTest('skipping test because emscripten')

    work_dir = root_dir / '.tmp/script_quest' / name
    shutil.rmtree(work_dir, ignore_errors=True)
    work_dir.mkdir(parents=True)
    script_path = work_dir / f'{name}.zs'
    script_path.write_text(PRELUDE + script)
    qst_path = work_dir / f'{name}.qst'
    auto_tests_qst.compile_qst(
        qst_path,
        build_folder,
        work_dir,
        new_from=auto_tests_qst.TEMPLATE_PATH,
        script=script_path,
    )

    log_path = work_dir / 'zplayer.log'
    # Not with run_target.run: a timeout there would leave a hung zplayer running.
    subprocess.run(
        [
            auto_tests_qst._binary_path(build_folder, 'zplayer'),
            '-headless',
            *('-test', qst_path, '0', '0'),
        ],
        cwd=build_folder,
        env={**os.environ, 'ALLEGRO_LEGACY_TRACE': str(log_path)},
        stdout=subprocess.DEVNULL,
        timeout=timeout,
        check=True,
    )
    # Script output is prefixed with the script, like "Generic(1, Name): text" or
    # "Player Death(Name): text".
    pattern = re.compile(r'(?:Generic|Global|Player)\b[\w ]*\([^)]*\): (.*)')
    lines = log_path.read_text(errors='backslashreplace').splitlines()
    return [m[1] for m in map(pattern.match, lines) if m]
