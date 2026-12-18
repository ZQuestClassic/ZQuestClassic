# Groups the crashes the fuzzer found (like triage.py), and opens a GitHub issue for each one
# not seen before, in a private repo (see infra/README.md for why). run_forever.sh runs this
# after each round. See docs/fuzzing.md.
#
#   uv run python scripts/fuzzing/report_issues.py [--dry-run] [--no-issues]
#
# With --no-issues it doesn't use GitHub. Each new crash's details and input are kept in
# .tmp/fuzz/reported/<signature>/ instead, and a crash with a folder there is not new (delete the
# folder to have it reported again).
#
# Each issue carries a signature of the crash (its kind, and the functions and files at the
# top of its stack without line numbers), which later runs look for in the issues labelled
# `fuzz`:
#   - an open issue: nothing to do
#   - closed as completed: the bug is back, so the issue is reopened. Unless it was closed after
#     the build that crashed was made (--built_at), which may not have the fix yet: then the
#     inputs stay where they are, and the next run tries them again
#   - closed any other way (not planned, duplicate): left alone
# Crashes that don't happen again when their input is run alone (left over state from
# earlier inputs), or that only time out or run out of memory then, are listed in the output,
# not filed.
#
# Once a group is dealt with, its inputs move from .tmp/fuzz/artifacts/<target>/ to
# .tmp/fuzz/artifacts-reported/<target>/, so the next run only looks at new crashes. The
# input an issue was filed with is also kept in .tmp/fuzz/reported/<signature>/.

import argparse
import base64
import datetime
import gzip
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys

from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import triage

LABEL = 'fuzz'
TARGETS = ['qst', 'sav', 'zplay', 'music', 'zasm']
# GitHub rejects an issue body or comment over 65536 characters.
MAX_BODY = 60000
MAX_REPORT = 20000
# Inputs up to this size (gzipped and base64 encoded) go in the issue itself.
MAX_INLINE_INPUT = 24000
fuzz_dir = triage.root / '.tmp/fuzz'

parser = argparse.ArgumentParser()
parser.add_argument('--build_folder', default=triage.root / 'build_fuzz', type=Path)
parser.add_argument('--targets', nargs='*', default=TARGETS)
parser.add_argument(
    '--repo', default='ZQuestClassic/fuzzing', help='Where to open issues. Keep it private'
)
parser.add_argument(
    '--max_issues',
    type=int,
    default=10,
    help='Most crashes to report in one run (the rest wait for the next run)',
)
parser.add_argument(
    '--no-issues',
    action='store_true',
    help="Don't use GitHub, and keep the details of each new crash in .tmp/fuzz/reported/ instead",
)
parser.add_argument(
    '--dry-run',
    action='store_true',
    help='Print what would be filed, and file and move nothing',
)
parser.add_argument(
    '--commit',
    help='The commit the build is of, for the issue to say (default: the one checked out)',
)
parser.add_argument(
    '--built_at',
    type=int,
    help='When the build was up to date, in seconds since the epoch. An issue closed after this '
    'is not reopened, as the build may not have its fix (default: reopen any)',
)
parser.add_argument('-j', '--jobs', type=int, default=os.cpu_count())
args: argparse.Namespace


def gh(*cmd: str, input: str | None = None) -> str:
    p = subprocess.run(
        ['gh', *cmd, '--repo', args.repo],
        input=input,
        capture_output=True,
        text=True,
    )
    if p.returncode != 0:
        raise SystemExit(f'gh {" ".join(cmd)} failed:\n{p.stderr}')
    return p.stdout


def signature(target: str, result: triage.CrashResult) -> str:
    # Without line numbers, which unrelated changes move.
    parts = [target, re.sub(r'(:\d+|line \d+)', '', result.kind)]
    for func, loc in result.frames:
        parts.append(func)
        parts.append(re.sub(r'(:\d+)+$', '', loc))
    # One word, so it can't be split when searched for.
    return 'fuzzsig' + hashlib.sha1('\n'.join(parts).encode()).hexdigest()[:16]


def title(target: str, result: triage.CrashResult) -> str:
    kind = result.kind.split(' [')[0]
    where = result.frames[0][0].split('(')[0] if result.frames else 'unknown function'
    return f'Fuzzer ({target}): {kind} in {where}'[:200]


def clean_report(output: str) -> str:
    output = re.sub(r'\x1b\[[0-9;]*m', '', output)
    # Absolute paths of this machine.
    output = output.replace(str(triage.root.absolute()) + '/', '')
    output = output.replace(str(Path.home()), '~')
    # From the input being run to the end of the crash report, without libFuzzer's preamble
    # or the game's log.
    if m := re.search(r'^Running: .*\n', output, re.MULTILINE):
        output = output[m.end() :]
    if m := re.search(r'^SUMMARY: .*\n', output, re.MULTILINE):
        output = output[: m.end()]
    if len(output) > MAX_REPORT:
        output = output[:MAX_REPORT] + '\n[...]'
    return output


def repro_steps(target: str, crash: Path) -> str:
    env = f'ZC_FUZZ={target}'
    if target == 'zasm':
        env += ' ZC_FUZZ_ZASM_QST=../tests/replays/playground/playground.qst'
    return '\n'.join(
        [
            '```sh',
            'bash scripts/fuzzing/build_fuzzer.sh',
            'cd build_fuzz',
            f'{env} ./zplayer path/to/{crash.name}',
            '```',
        ]
    )


def input_section(sig: str, crash: Path) -> str:
    data = crash.read_bytes()
    packed = base64.b64encode(gzip.compress(data, mtime=0)).decode()
    if len(packed) <= MAX_INLINE_INPUT:
        wrapped = '\n'.join(packed[i : i + 76] for i in range(0, len(packed), 76))
        return '\n'.join(
            [
                f'<details><summary>{crash.name} ({len(data)} bytes), gzipped and base64 encoded</summary>',
                '',
                '```',
                wrapped,
                '```',
                '',
                '</details>',
                '',
                f'Copy it into a file, then: `base64 -d <file> | gunzip > {crash.name}`',
            ]
        )
    return (
        f'`{crash.name}` ({len(data)} bytes) is too big to include here. It is on the fuzzing '
        f'machine, in `.tmp/fuzz/reported/{sig}/`.'
    )


def details(
    sig: str, target: str, crash: Path, result: triage.CrashResult, count: int
) -> str:
    commit = (
        args.commit
        or subprocess.run(
            ['git', 'rev-parse', '--short=10', 'HEAD'],
            cwd=triage.root,
            capture_output=True,
            text=True,
        ).stdout.strip()
    )
    lines = [
        f'The fuzzer found a crash in the `{target}` fuzz target, at {commit or "an unknown commit"} '
        f'({count} input{"s" if count != 1 else ""} crashed here; this is the smallest).',
        '',
        f'**Kind:** {result.kind}',
        '',
        '```',
        *[f'{func} {loc}' for func, loc in result.frames],
        '```',
        '',
        '<details><summary>Report</summary>',
        '',
        '```',
        clean_report(result.output),
        '```',
        '',
        '</details>',
        '',
        '### Input',
        '',
        input_section(sig, crash),
        '',
        '### Reproducing',
        '',
        repro_steps(target, crash),
        '',
        'The fuzzing build has asserts on, and some of them fire on bad input that a release '
        'build handles. See docs/fuzzing.md.',
    ]
    return '\n'.join(lines)


def body(sig: str, text: str) -> str:
    footer = (
        f'\n\n---\nSignature: `{sig}`. The fuzzer looks for this to find the issue again, so '
        'keep it in the description. It reopens the issue if the crash comes back after it was '
        'closed as completed.'
    )
    if len(text) + len(footer) > MAX_BODY:
        text = text[: MAX_BODY - len(footer) - 10] + '\n[...]'
    return text + footer


def existing_issues() -> dict[str, dict]:
    issues = json.loads(
        gh(
            'issue',
            'list',
            '--label',
            LABEL,
            '--state',
            'all',
            '--limit',
            '2000',
            '--json',
            'number,state,stateReason,closedAt,body,url',
        )
    )
    by_sig = {}
    for issue in issues:
        for sig in re.findall(r'fuzzsig[0-9a-f]{16}', issue['body'] or ''):
            by_sig.setdefault(sig, issue)
    return by_sig


def closed_after_build(issue: dict) -> bool:
    if args.built_at is None or not issue.get('closedAt'):
        return False
    closed_at = datetime.datetime.fromisoformat(issue['closedAt'].replace('Z', '+00:00'))
    return closed_at.timestamp() > args.built_at


def ensure_label():
    gh(
        'label',
        'create',
        LABEL,
        '--force',
        '--color',
        'B60205',
        '--description',
        'Crash found by the fuzzer',
    )


def done_with(target: str, crashes: list[Path]):
    """Moves crash inputs out of the way, so the next run doesn't look at them again."""
    if args.dry_run:
        return
    dest = fuzz_dir / 'artifacts-reported' / target
    dest.mkdir(parents=True, exist_ok=True)
    for crash in crashes:
        shutil.move(crash, dest / crash.name)


def main():
    global args
    args = parser.parse_args()

    known = {} if args.no_issues else existing_issues()
    summary = []
    filed = 0
    label_ready = False

    for target in args.targets:
        # Only crashes: timeouts, slow inputs and running out of memory are not reported yet.
        crashes = triage.find_crashes(target, 'crash-')
        if not crashes:
            summary.append(f'{target}: no new crashes')
            continue

        groups = triage.group_crashes(args.build_folder, target, crashes, args.jobs)
        summary.append(f'{target}: {len(crashes)} new crashes, {len(groups)} groups')
        for key, group in groups.items():
            crash, result = min(group, key=lambda c: c[0].stat().st_size)
            heading = key.replace('\n    ', ' | ')
            inputs = [c for c, _ in group]
            if not result.reproduced:
                what = (
                    'did not crash'
                    if result.kind == triage.NO_CRASH
                    else f'did not crash ({result.kind})'
                )
                summary.append(
                    f'  {len(group)}x {what} when run alone (their reports are in the '
                    f'-asan folders in .tmp/fuzz/logs/{target}/): '
                    f'{", ".join(c.name for c in inputs[:3])}'
                )
                done_with(target, inputs)
                continue

            sig = signature(target, result)
            kept = fuzz_dir / 'reported' / sig
            issue = known.get(sig)
            if args.no_issues and kept.exists():
                summary.append(f'  {len(group)}x {heading}: seen before, in {kept}')
                done_with(target, inputs)
                continue
            if issue and issue['state'] == 'OPEN':
                summary.append(
                    f'  {len(group)}x {heading}: already open, {issue["url"]}'
                )
                done_with(target, inputs)
                continue
            if issue and issue['stateReason'] != 'COMPLETED':
                summary.append(
                    f'  {len(group)}x {heading}: closed as {issue["stateReason"].lower()}, '
                    f'{issue["url"]}'
                )
                done_with(target, inputs)
                continue
            if issue and closed_after_build(issue):
                summary.append(
                    f'  {len(group)}x {heading}: closed after this build was made, so trying '
                    f'again next run, {issue["url"]}'
                )
                continue
            if filed >= args.max_issues:
                summary.append(
                    f'  {len(group)}x {heading}: waiting for the next run (over the limit of '
                    f'{args.max_issues} a run)'
                )
                continue

            text = details(sig, target, crash, result, len(group))
            filed += 1
            if args.dry_run:
                if args.no_issues:
                    action = f'would keep it in {kept}'
                elif issue:
                    action = f'would reopen {issue["url"]}'
                else:
                    action = 'would open an issue'
                print(f'=== {action}: {title(target, result)}\n{body(sig, text)}\n')
                summary.append(f'  {len(group)}x {heading}: {action}')
                continue

            kept.mkdir(parents=True, exist_ok=True)
            shutil.copy(crash, kept / crash.name)
            if args.no_issues:
                (kept / 'details.md').write_text(f'# {title(target, result)}\n\n{text}\n')
                summary.append(f'  {len(group)}x {heading}: new, kept in {kept}')
                done_with(target, inputs)
                continue
            if not label_ready:
                ensure_label()
                label_ready = True
            if issue:
                gh('issue', 'reopen', str(issue['number']))
                gh(
                    'issue',
                    'comment',
                    str(issue['number']),
                    '--body-file',
                    '-',
                    input=body(sig, 'This crash is back.\n\n' + text),
                )
                url = issue['url']
                action = 'reopened'
            else:
                url = gh(
                    'issue',
                    'create',
                    '--title',
                    title(target, result),
                    '--label',
                    LABEL,
                    '--body-file',
                    '-',
                    input=body(sig, text),
                ).strip()
                action = 'opened'
            summary.append(f'  {len(group)}x {heading}: {action} {url}')
            known[sig] = {'state': 'OPEN', 'url': url}
            done_with(target, inputs)

    print('\n'.join(summary))


if __name__ == '__main__':
    main()
