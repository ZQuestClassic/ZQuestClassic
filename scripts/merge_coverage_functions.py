"""
Merges the copies of each function in a gcovr JSON report, so that a function counts once
however many times it was instantiated.

gcov reports every instantiation of a template as a function of its own. Most of ours are
from the GUI builder, and there are several times as many of those as there are functions
in the source: they hide the real percentage, and make the list of functions huge.

Example:

    uv run python scripts/merge_coverage_functions.py coverage.json merged.json
"""

import argparse
import json
import re

from pathlib import Path

operator_pattern = re.compile(r'\boperator\s*(\(\)|\[\]|<=>|<<=?|>>=?|->\*?|<=|>=|<|>)')


def get_base_name(name: str) -> str:
    """The name without what varies between instantiations (and overloads, but those are on
    different lines): template arguments, parameters and the return type."""

    # Name the operators made of brackets, since brackets are dropped next.
    name = operator_pattern.sub(
        lambda m: 'operator_' + '_'.join(str(ord(c)) for c in m.group(1)), name
    )
    name = name.replace('(anonymous namespace)', 'anonymous').replace('->', '')

    result = ''
    depth = 0
    for c in name:
        if c in '<(':
            depth += 1
        elif c in '>)':
            depth -= 1
        elif depth == 0:
            result += c

    # What is left is `return_type name const`.
    result = re.sub(r'(\s|\[abi:\w+\])+(const|volatile|&&?)?(?=\s|$|::)', ' ', result).strip()
    if match := re.search(r'\S*\boperator\b.*', result):
        return match.group()
    return result.replace(' ::', '::').split(' ')[-1]


def get_name(function: dict) -> str:
    return function.get('demangled_name') or function['name']


def merge_functions(functions: list[dict]) -> tuple[list[dict], dict[str, str]]:
    """Returns the merged functions, and for each function the name it was merged into."""

    groups: dict[tuple, list[dict]] = {}
    for function in functions:
        key = (function['lineno'], get_base_name(get_name(function)))
        groups.setdefault(key, []).append(function)

    merged = []
    new_names = {}
    for group in groups.values():
        # Excluded functions have no counts, and aren't part of the totals.
        counted = [f for f in group if not f.get('gcovr/excluded')]
        shown = min(counted or group, key=lambda f: (len(get_name(f)), get_name(f)))
        function = dict(shown)
        if counted:
            for key in ('execution_count', 'returned_count'):
                if key in function:
                    function[key] = sum(f.get(key, 0) for f in counted)
            if 'blocks_percent' in function:
                function['blocks_percent'] = max(f.get('blocks_percent', 0) for f in counted)
        merged.append(function)
        for f in group:
            for key in ('name', 'demangled_name'):
                if key in f:
                    new_names[f[key]] = function.get('name') or function['demangled_name']

    return merged, new_names


def merge_coverage(coverage: dict):
    for file in coverage['files']:
        file['functions'], new_names = merge_functions(file['functions'])
        for line in file['lines']:
            if name := line.get('function_name'):
                line['function_name'] = new_names.get(name, name)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('input', type=Path, help='JSON report from gcovr')
    parser.add_argument('output', type=Path)
    args = parser.parse_args()

    coverage = json.loads(args.input.read_text('utf-8'))
    before = sum(len(f['functions']) for f in coverage['files'])
    merge_coverage(coverage)
    after = sum(len(f['functions']) for f in coverage['files'])
    args.output.write_text(json.dumps(coverage), 'utf-8')
    print(f'merged {before} functions into {after}')
