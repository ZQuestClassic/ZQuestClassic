# Updates the expected output of the snapshot tests:
#
#   uv run python tests/update_snapshots.py

import os
import subprocess
import sys

from pathlib import Path

script_dir = Path(os.path.dirname(os.path.realpath(__file__)))

tests = [
    # 'test_jit.py',
    'test_optimize_zasm.py',
    'test_optimize_zasm_unit.py',
    'test_zscript.py::TestZScript::test_zscript_compiler_expected_zasm',
    'test_zscript_database.py',
]
subprocess.check_call(
    [sys.executable, '-m', 'pytest', '--update', *(str(script_dir / t) for t in tests)]
)
