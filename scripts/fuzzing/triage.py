# Re-runs every crash in .tmp/fuzz/artifacts/<target>/ and groups them by where they crashed,
# so each distinct bug shows up once. See docs/fuzzing.md.
#
#   uv run python scripts/fuzzing/triage.py <target> [--show]

import argparse
import os
import re
import shutil
import subprocess

from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from pathlib import Path

root = Path(__file__).parent.parent.parent
artifacts_dir = root / '.tmp/fuzz/artifacts'
NO_CRASH = 'no crash (fixed, or flaky)'
# What libFuzzer reports when running an input again goes over its time or memory limits. Not
# a crash, so not reported (like the slow and out of memory inputs found while fuzzing).
NOT_A_CRASH = ('timeout', 'out-of-memory')

# Frames from these are the sanitizer/libFuzzer/abort machinery, not where the bug is.
ignored_frame = re.compile(
    r'^(__asan|__sanitizer|__interceptor|fuzzer::|_sigtramp|abort|__assert|CheckFailed|'
    r'LogMessage|std::|unsigned long std::|terminate|wrap_|strlen|memcpy|memmove|_Zn|malloc|'
    r'raise|gsignal|__pthread_kill|pthread_kill)'
)
ignored_location = re.compile(r'(libsystem|libc\+\+abi|c\+\+/v1/|libclang_rt|libc\.so)')
frame_re = re.compile(r'^\s+#\d+ 0x[0-9a-f]+ in (.+?) (/\S+|\(\S+)')
# glibc's assert writes "<prog>: <file>:<line>: <function>: Assertion `<expr>' failed."
assert_re = re.compile(
    r"(CHECK failed[^\n]*|Assertion failed[^\n]*|[^\n]*Assertion `[^\n]*' failed\.?)"
)


@dataclass
class CrashResult:
    # What went wrong: the ASan or libFuzzer error, or 'assert', plus the failed CHECK or
    # assert's message, if any. NO_CRASH if the input ran clean, or one of NOT_A_CRASH.
    kind: str
    # The first frames of the crashing stack, as (function, location), skipping the
    # sanitizer/libFuzzer/abort machinery.
    frames: list[tuple[str, str]]
    output: str

    @property
    def reproduced(self) -> bool:
        return self.kind != NO_CRASH and self.kind not in NOT_A_CRASH

    @property
    def key(self) -> str:
        return self.kind + '\n    ' + '\n    '.join(f'{f} {l}' for f, l in self.frames)


def fuzz_env(target: str) -> dict[str, str]:
    env = {
        **os.environ,
        'ZC_FUZZ': target,
        'ZC_FUZZ_ZASM_QST': str(root / 'tests/replays/playground/playground.qst'),
        'ASAN_OPTIONS': 'detect_leaks=0:allocator_may_return_null=1:symbolize=1',
        # As in common.sh: zplayer's log isn't needed, and many processes writing it at once
        # (see group_crashes) is slow enough to make inputs time out.
        'ALLEGRO_LEGACY_TRACE': os.environ.get('ALLEGRO_LEGACY_TRACE', os.devnull),
    }
    for symbolizer in [
        '/opt/homebrew/opt/llvm/bin/llvm-symbolizer',
        '/usr/local/opt/llvm/bin/llvm-symbolizer',
        shutil.which('llvm-symbolizer'),
    ]:
        if (
            'ASAN_SYMBOLIZER_PATH' not in env
            and symbolizer
            and Path(symbolizer).exists()
        ):
            env['ASAN_SYMBOLIZER_PATH'] = symbolizer
    return env


def run_crash(
    build_folder: Path, target: str, crash: Path, num_frames=3
) -> CrashResult:
    p = subprocess.run(
        [
            './zplayer',
            '-timeout=30',
            '-rss_limit_mb=4096',
            '-malloc_limit_mb=2048',
            crash.absolute(),
        ],
        cwd=build_folder,
        env=fuzz_env(target),
        capture_output=True,
        text=True,
        errors='replace',
    )
    return parse_output(p.stderr + p.stdout, num_frames)


def parse_output(out: str, num_frames=3) -> CrashResult:
    """Makes sense of what zplayer printed when running one input."""
    kind = NO_CRASH
    if m := re.search(r'ERROR: AddressSanitizer: ([\w-]+)', out):
        kind = m.group(1)
    elif m := re.search(r'ERROR: libFuzzer: ([\w -]+)', out):
        kind = m.group(1).strip().replace(' ', '-')
        # "timeout after 30 seconds"
        if kind.startswith('timeout'):
            kind = 'timeout'
    elif 'CHECK failed' in out or ('Assertion' in out and assert_re.search(out)):
        kind = 'assert'
    if m := assert_re.search(out):
        # libFuzzer reports a failed assert as the signal it raises.
        if kind == 'deadly-signal':
            kind = 'assert'
        message = re.sub(r'/\S*/(src|third_party|_deps)/', r'\1/', m.group(1).strip())
        kind += f' [{message[:120]}]'

    frames = []
    for line in out.splitlines():
        # Only the crashing stack, not where the thread was created or memory was allocated.
        if frames and not line.strip():
            break
        if m := frame_re.match(line):
            func, loc = m.groups()
            if ignored_frame.search(func) or ignored_location.search(loc):
                continue
            loc = re.sub(r'^.*/(src|third_party|_deps)/', r'\1/', loc)
            frames.append((func[:80], loc))
            if len(frames) >= num_frames:
                break
    return CrashResult(kind, frames, out)


def find_crashes(target: str, prefix='') -> list[Path]:
    return [
        c
        for c in sorted((artifacts_dir / target).glob(f'{prefix}*'))
        if c.is_file() and not c.name.startswith('.')
    ]


def group_crashes(
    build_folder: Path, target: str, crashes: list[Path], jobs: int, num_frames=3
) -> dict[str, list[tuple[Path, CrashResult]]]:
    """Runs each crash, and groups them by CrashResult.key. Most common first."""
    groups: dict[str, list[tuple[Path, CrashResult]]] = {}
    with ThreadPoolExecutor(jobs) as pool:
        results = pool.map(
            lambda c: run_crash(build_folder, target, c, num_frames), crashes
        )
        for crash, result in zip(crashes, results):
            groups.setdefault(result.key, []).append((crash, result))
    return dict(sorted(groups.items(), key=lambda kv: -len(kv[1])))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('target')
    parser.add_argument('--build_folder', default=root / 'build_fuzz', type=Path)
    parser.add_argument(
        '--show',
        action='store_true',
        help='Print the full report of one crash per group',
    )
    parser.add_argument(
        '--frames',
        type=int,
        default=3,
        help='Number of stack frames that identify a group',
    )
    parser.add_argument('-j', '--jobs', type=int, default=max(1, os.cpu_count() // 2))
    args = parser.parse_args()

    crashes = find_crashes(args.target)
    groups = group_crashes(
        args.build_folder, args.target, crashes, args.jobs, args.frames
    )
    for key, crashes in groups.items():
        smallest = min(crashes, key=lambda c: c[0].stat().st_size)
        print(f'=== {len(crashes)}x {key}')
        print(f'    smallest: {smallest[0]} ({smallest[0].stat().st_size} bytes)')
        if args.show:
            report = smallest[1].output
            start = report.find('==ERROR')
            if start == -1:
                start = max(0, report.find('CHECK failed') - 200)
            print(report[start : start + 6000])
        print()


if __name__ == '__main__':
    main()
