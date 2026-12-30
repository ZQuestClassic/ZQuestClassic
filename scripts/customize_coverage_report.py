"""
Changes gcovr's HTML report to load fast, and adds scripts/coverage_report/custom.{css,js}.

gcovr has templates that can be overridden, but only as whole files, and ours would have to
be kept up to date with gcovr's. This makes small edits to the output instead, and fails if
something it edits is not there (after an update of gcovr).

Example:

    uv run python scripts/customize_coverage_report.py tests/.coverage/report
"""

import argparse
import re

from pathlib import Path

custom_dir = Path(__file__).parent / 'coverage_report'


def replace(text: str, old: str, new: str, count=1) -> str:
    if text.count(old) != count:
        raise Exception(f'expected {count} of this in the report, found {text.count(old)}: {old}')
    return text.replace(old, new)


def customize_js(js: str) -> str:
    # This sorts the uncovered lines by comparing their positions in the page, which takes
    # seconds in the largest files. querySelectorAll already returns them in order.
    js = replace(
        js,
        "document.querySelectorAll('tr.uncoveredLine.show_uncoveredLine')",
        "document.querySelectorAll('tr.uncoveredLine.show_uncoveredLine, tr.partialCoveredLine.show_partialCoveredLine')",
    )
    js = replace(
        js, "document.querySelectorAll('tr.partialCoveredLine.show_partialCoveredLine')", '[]'
    )
    js, count = re.subn(r'merged\.sort\(function\(a, b\) \{.*?\n      \}\);', '', js, flags=re.S)
    if count != 1:
        raise Exception('expected one sort of the uncovered lines')

    # Fills the TLA column, which custom.css hides. Just as slow.
    js = replace(js, '    initTlaNavigation();\n', '')

    return js + (custom_dir / 'custom.js').read_text('utf-8')


def customize_css(css: str) -> str:
    # As a page loads, the browser checks :has(.source-container) again for each new element.
    # Source pages get a class instead.
    css = replace(css, '.main-content:has(.source-container)', '.main-content.source-page', 3)

    # Fonts that gcovr doesn't copy to the report.
    css, count = re.subn(r'@font-face \{.*?\n\}\n', '', css, flags=re.S)
    if count != 2:
        raise Exception(f'expected 2 fonts in the stylesheet, found {count}')

    return css + (custom_dir / 'custom.css').read_text('utf-8')


def customize_page(html: str) -> str:
    if '<div class="source-container">' in html:
        html = replace(html, '<main class="main-content">', '<main class="main-content source-page">')
    return html


def edit(path: Path, change):
    path.write_text(change(path.read_text('utf-8')), 'utf-8')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('report', type=Path, help='Folder of the HTML report')
    args = parser.parse_args()

    edit(args.report / 'index.js', customize_js)
    edit(args.report / 'index.css', customize_css)
    for path in args.report.glob('*.html'):
        edit(path, customize_page)
