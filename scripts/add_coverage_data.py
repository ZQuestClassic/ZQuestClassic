"""
Adds the data behind a coverage report to the folder of its HTML pages, and links to it
from the main page. With these files, a program doesn't need to parse the HTML:

- coverage.json.gz: gcovr's JSON report, with the hit counts of every line, branch and
  function. See https://gcovr.com/en/7.2/output/json.html
- lines.json: only the hit counts of the lines, as {file: {line number: count}}. Lines
  without code are left out.
- commit.json: the commit that the line numbers are for, and when the report was made.

Example:

    uv run python scripts/add_coverage_data.py --json tests/.coverage/coverage.json \
        --report tests/.coverage/report --commit $(git rev-parse HEAD)
"""

import argparse
import gzip
import json

from datetime import datetime, timezone
from pathlib import Path

repo_url = 'https://github.com/ZQuestClassic/ZQuestClassic'


def get_line_counts(coverage: dict) -> dict[str, dict[int, int]]:
    return {
        file['file']: {
            line['line_number']: line['count']
            for line in file['lines']
            if not line.get('gcovr/noncode') and not line.get('gcovr/excluded')
        }
        for file in coverage['files']
    }


def add_links(html: str, commit: str) -> str:
    links = f'''
      <p>
        Commit: <a href="{repo_url}/tree/{commit}">{commit[:10]}</a>
      </p>
      <p>
        Data:
        <a href="coverage.json.gz">coverage.json.gz</a> (everything, in <a href="https://gcovr.com/en/7.2/output/json.html">gcovr's JSON format</a>),
        <a href="lines.json">lines.json</a> (hit count of each line),
        <a href="commit.json">commit.json</a> (commit and date)
      </p>
    '''
    if html.count('</nav>') != 1:
        raise Exception('expected one <nav> in the main page of the report')
    return html.replace('</nav>', f'{links}</nav>')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--json', type=Path, required=True, help='JSON report from gcovr')
    parser.add_argument('--report', type=Path, required=True, help='Folder of the HTML report')
    parser.add_argument('--commit', required=True, help='The commit the report is for')
    args = parser.parse_args()

    raw = args.json.read_bytes()
    line_counts = get_line_counts(json.loads(raw))
    commit_info = {
        'commit': args.commit,
        'date_utc': datetime.now(timezone.utc).strftime('%Y-%m-%d %H:%M:%S'),
    }

    index_path = args.report / 'index.html'
    index_path.write_text(add_links(index_path.read_text('utf-8'), args.commit), 'utf-8')
    (args.report / 'coverage.json.gz').write_bytes(gzip.compress(raw))
    (args.report / 'lines.json').write_text(json.dumps(line_counts, separators=(',', ':')))
    (args.report / 'commit.json').write_text(json.dumps(commit_info, indent=2) + '\n')
