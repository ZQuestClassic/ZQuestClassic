# pytest runs the tests in tests/ (see [tool.pytest.ini_options] in pyproject.toml):
#
#   uv run pytest
#   uv run pytest tests/test_zscript.py --update

import os

import common


def pytest_addoption(parser):
    parser.addoption(
        '--update',
        action='store_true',
        default=False,
        help='Write snapshot tests output as the new expected output, instead of comparing against it',
    )


def pytest_configure(config):
    common.update_snapshots = config.getoption('--update')


def pytest_terminal_summary(terminalreporter):
    if common.updated_snapshots:
        terminalreporter.section('updated snapshots')
        for path in common.updated_snapshots:
            terminalreporter.write_line(os.path.relpath(path))
