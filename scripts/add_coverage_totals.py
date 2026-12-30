"""
Adds the totals of a coverage report to a CSV file, as one row.

The weekly coverage workflow uses this to keep the history of the code coverage
in the `data/coverage` branch.

Example:

    uv run python scripts/add_coverage_totals.py \
        --summary tests/.coverage/summary.json --csv totals.csv --commit $(git rev-parse HEAD)
"""

import argparse
import csv
import json

from datetime import datetime, timezone
from pathlib import Path

# The editor and the dialogs. Hardly any test drives these, and they are about a third of
# the lines, so the rest also gets a percentage of its own.
gui_folders = ('src/zq/', 'src/gui/', 'src/dialog/', 'src/zc/dialog/', 'src/launcher/')


def get_non_gui_lines(files: list[dict]) -> tuple[int, int]:
    """Returns how many lines are covered, and the total."""

    files = [f for f in files if not f['filename'].startswith(gui_folders)]
    return sum(f['line_covered'] for f in files), sum(f['line_total'] for f in files)


def create_row(summary: dict, commit: str, date: datetime) -> dict:
    def percent(kind: str):
        return round(100 * summary[f'{kind}_covered'] / summary[f'{kind}_total'], 2)

    non_gui_covered, non_gui_total = get_non_gui_lines(summary['files'])
    return {
        'date_utc': date.strftime('%Y-%m-%d %H:%M:%S'),
        'commit': commit,
        'files': len(summary['files']),
        'lines_covered': summary['line_covered'],
        'lines_total': summary['line_total'],
        'functions_covered': summary['function_covered'],
        'functions_total': summary['function_total'],
        'branches_covered': summary['branch_covered'],
        'branches_total': summary['branch_total'],
        'line_pct': percent('line'),
        'function_pct': percent('function'),
        'branch_pct': percent('branch'),
        'non_gui_line_pct': round(100 * non_gui_covered / non_gui_total, 2),
    }


def add_row(csv_path: Path, row: dict):
    with csv_path.open(newline='') as f:
        header = next(csv.reader(f))
    if header != list(row):
        raise Exception(f'unexpected columns in {csv_path}: {header}')

    with csv_path.open('a', newline='') as f:
        csv.DictWriter(f, header, lineterminator='\n').writerow(row)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--summary', type=Path, required=True, help='JSON summary from gcovr')
    parser.add_argument('--csv', type=Path, required=True, help='CSV file to add the row to')
    parser.add_argument('--commit', required=True, help='The commit the report is for')
    args = parser.parse_args()

    summary = json.loads(args.summary.read_text())
    row = create_row(summary, args.commit, datetime.now(timezone.utc))
    add_row(args.csv, row)
    print(row)
