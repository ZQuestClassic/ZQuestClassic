"""
Adds to the main page of a coverage report: the percentage without the GUI, a chart of the
reports so far, and links to the commit and to the data behind the report.

That data is added to the folder of the report. With it, a program doesn't need to parse
the HTML:

- coverage.json.gz: gcovr's JSON report, with the hit counts of every line, branch and
  function. Each instantiation of a template has its own.
  See https://gcovr.com/en/8.9/output/json.html
- lines.json: only the hit counts of the lines, as {file: {line number: count}}. Lines
  without code are left out, and the instantiations of a template are added up.
- commit.json: the commit that the line numbers are for, and when the report was made.

Example:

    uv run python scripts/add_coverage_data.py --json tests/.coverage/coverage.json \
        --summary tests/.coverage/summary.json --report tests/.coverage/report \
        --commit $(git rev-parse HEAD) --history totals.csv
"""

import argparse
import csv
import gzip
import json
import subprocess

from datetime import datetime, timezone
from pathlib import Path

from add_coverage_totals import get_non_gui_lines
from customize_coverage_report import replace

repo_url = 'https://github.com/ZQuestClassic/ZQuestClassic'


def get_line_counts(coverage: dict) -> dict[str, dict[int, int]]:
    result = {}
    for file in coverage['files']:
        counts = result[file['file']] = {}
        for line in file['lines']:
            if not line.get('gcovr/excluded'):
                number = line['line_number']
                counts[number] = counts.get(number, 0) + line['count']
    return result


def read_history(path: Path) -> list[tuple[str, float, float]]:
    with path.open(newline='') as f:
        return [
            (row['date_utc'], float(row['line_pct']), float(row['non_gui_line_pct']))
            for row in csv.DictReader(f)
        ]


def create_non_gui_card(covered: int, total: int) -> str:
    percent = round(100 * covered / total, 1)
    # The thresholds are gcovr's defaults.
    level = 'high' if percent >= 90 else 'medium' if percent >= 75 else 'low'
    circle = 'M18 2.0845 a 15.9155 15.9155 0 0 1 0 31.831 a 15.9155 15.9155 0 0 1 0 -31.831'
    return f'''
  <div class="summary-card" title="Without the editor and the dialogs, which hardly any test drives">
    <div class="summary-card-header">
      <h3>Lines without the GUI</h3>
    </div>
    <div class="summary-card-body">
      <div class="coverage-ring coverage-{level}">
        <svg viewBox="0 0 36 36">
          <path class="ring-bg" d="{circle}"/>
          <path class="ring-fill" stroke-dasharray="{percent}, 100" d="{circle}"/>
        </svg>
        <span class="ring-text">{percent}%</span>
      </div>
      <div class="summary-stats">
        <div class="stat-row">
          <span class="stat-label">Hit</span>
          <span class="stat-value">{covered}</span>
        </div>
        <div class="stat-row">
          <span class="stat-label">Total</span>
          <span class="stat-value">{total}</span>
        </div>
      </div>
    </div>
  </div>'''


def create_details(commit: str, history: list | None) -> str:
    chart = ''
    if history:
        chart = f'''
    <div class="zc-history">
      <div class="zc-chart"></div>
      <script type="application/json" id="zc-history">{json.dumps(history)}</script>
      <p>Line coverage of every report so far, from <a href="{repo_url}/blob/data/coverage/totals.csv">totals.csv</a></p>
    </div>'''
    return f'''
<div class="summary-card zc-details">
  <div class="summary-card-header">
    <h3>History and data</h3>
  </div>
  <div class="summary-card-body">{chart}
    <div class="zc-links">
      <p>Commit: <a href="{repo_url}/tree/{commit}">{commit[:10]}</a></p>
      <p>Data for programs:</p>
      <ul>
        <li><a href="coverage.json.gz">coverage.json.gz</a>: everything, in <a href="https://gcovr.com/en/8.9/output/json.html">gcovr's JSON format</a></li>
        <li><a href="lines.json">lines.json</a>: hit count of each line</li>
        <li><a href="commit.json">commit.json</a>: commit and date</li>
      </ul>
    </div>
  </div>
</div>
'''


def add_to_main_page(html: str, card: str, details: str) -> str:
    legend = '</div>\n\n<div class="coverage-legend">'
    return replace(html, legend, f'{card}\n</div>\n{details}\n<div class="coverage-legend">')


def get_untracked(files) -> list[str]:
    tracked = subprocess.check_output(['git', 'ls-files', 'src'], encoding='utf-8').splitlines()
    return sorted(set(files) - set(tracked))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--json', type=Path, required=True, help='JSON report from gcovr')
    parser.add_argument('--summary', type=Path, required=True, help='JSON summary from gcovr')
    parser.add_argument('--report', type=Path, required=True, help='Folder of the HTML report')
    parser.add_argument('--commit', required=True, help='The commit the report is for')
    parser.add_argument('--history', type=Path, help='CSV file of add_coverage_totals.py')
    args = parser.parse_args()

    raw = args.json.read_bytes()
    line_counts = get_line_counts(json.loads(raw))
    commit_info = {
        'commit': args.commit,
        'date_utc': datetime.now(timezone.utc).strftime('%Y-%m-%d %H:%M:%S'),
    }
    (args.report / 'coverage.json.gz').write_bytes(gzip.compress(raw))
    (args.report / 'lines.json').write_text(json.dumps(line_counts, separators=(',', ':')))
    (args.report / 'commit.json').write_text(json.dumps(commit_info, indent=2) + '\n')

    summary = json.loads(args.summary.read_text('utf-8'))
    card = create_non_gui_card(*get_non_gui_lines(summary['files']))
    details = create_details(args.commit, read_history(args.history) if args.history else None)
    index_path = args.report / 'index.html'
    index_path.write_text(
        add_to_main_page(index_path.read_text('utf-8'), card, details), 'utf-8'
    )

    # For the links to GitHub (custom.js).
    page_info = {'commit': args.commit, 'untracked': get_untracked(line_counts)}
    with (args.report / 'index.js').open('a', encoding='utf-8') as f:
        f.write(f'\nwindow.ZC_COVERAGE = {json.dumps(page_info)};\n')
