# Finds where two builds playing the same replay start to play differently.
#
# Both builds play the replay with -replay-rng-trace, which prints the state of the default
# random number generator and the hero's position after every frame. The first frame where
# those differ is reported, and with --calls each build plays up to it again printing a stack
# trace for every draw from the generator in that frame, so you can see which code drew
# differently.
#
#   uv run python scripts/replay_rng_diff.py path/to/replay.zplay --a build/Release --b 2.55.20
#   uv run python scripts/replay_rng_diff.py path/to/replay.zplay --a ../ZQuestClassic-2.55/build/Release --b build/Release --calls
#
# --a and --b take a build folder (the folder with zplayer in it) or a release version, which
# is downloaded. A build only supports this if it has -replay-rng-trace: releases from before
# it can't be used, but a local build of that branch with it can.
#
# The builds run one after the other: two zplayer processes running at once share settings
# files, which has made a replay play differently.
#
# A replay that diverges from what was recorded may stop early (ex: an rng desync), so the
# traces can end at different frames.

import argparse
import difflib
import os
import re
import shutil
import subprocess
import sys
import tempfile

from pathlib import Path

import archives
import common

TRACE_FRAME = re.compile(r'^\[rng-trace\] frame (\d+) (\S+) (-?\d+) (-?\d+)$')
TRACE_CALL = re.compile(r'^\[rng-trace\] call (\d+)$')


def resolve_build(build: str) -> Path:
    path = Path(build)
    if path.exists():
        return path.absolute()

    platform = common.get_release_platform()
    build_folder = archives.download(build, platform)
    if platform == 'mac':
        build_folder = next(build_folder.glob('*.app')) / 'Contents/Resources'
    return build_folder


def find_zplayer(build_folder: Path) -> Path:
    # A Linux release has its binaries in bin/, but still runs from the folder above it.
    for name in ['zplayer', 'zplayer.exe', 'bin/zplayer', 'zelda', 'zelda.exe']:
        path = build_folder / name
        if path.exists():
            return path
    raise Exception(f'no zplayer in {build_folder}')


def play(
    build_folder: Path, replay: Path, extra_args: list[str], frame: int = None
) -> list[str]:
    zplayer = find_zplayer(build_folder)
    with tempfile.TemporaryDirectory() as output_dir:
        exe_args = [
            zplayer,
            '-headless',
            '-replay',
            replay.absolute(),
            '-replay-exit-when-done',
            '-replay-output-dir',
            output_dir,
            '-no-jit' if not args.jit else '-jit',
            '-no-optimize-zasm' if not args.jit else '-optimize-zasm',
            *extra_args,
        ]
        frame = frame or args.frame
        if frame:
            exe_args.extend(['-frame', str(frame)])
        env = {**os.environ, 'ZC_DISABLE_LLDB': '1'}
        # Resources are found relative to the working directory.
        p = subprocess.run(
            exe_args,
            cwd=build_folder,
            env=env,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
            encoding='utf-8',
            errors='replace',
        )
    return p.stderr.splitlines()


def read_frames(lines: list[str]) -> list[tuple]:
    frames = []
    for line in lines:
        if m := TRACE_FRAME.match(line):
            frames.append(
                (int(m.group(1)), m.group(2), int(m.group(3)), int(m.group(4)))
            )
    return frames


def read_calls(lines: list[str]) -> list[str]:
    # Each call is its header line followed by its stack trace up to an end line, with
    # addresses dropped so the two builds can be compared.
    calls = []
    current = None
    for line in lines:
        if TRACE_CALL.match(line):
            current = []
            calls.append(current)
        elif line == '[rng-trace] end':
            current = None
        elif current is not None:
            parts = line.split()
            # macOS: "1   zplayer   0x00012345 symbol + 123"; glibc: "zplayer(symbol+0x12) [0x...]"
            if len(parts) >= 4 and parts[0].isdigit():
                current.append(' '.join(parts[3:]).rsplit(' + ', 1)[0])
            elif not line.strip():
                continue
            else:
                current.append(re.sub(r'\+0x[0-9a-f]+\)?.*$', '', line.strip()))
    # Below the game loop, every draw has the same frames, and they differ between branches.
    for i, call in enumerate(calls):
        for j, line in enumerate(call):
            if 'game_loop' in line:
                calls[i] = call[: j + 1]
                break
    return ['\n'.join(c) for c in calls]


def demangle(calls: list[str]) -> list[str]:
    if not calls or not shutil.which('c++filt'):
        return calls
    # Each line is one symbol, and c++filt keeps the line count.
    text = '\n'.join(calls)
    out = subprocess.run(
        ['c++filt'], input=text, capture_output=True, encoding='utf-8'
    ).stdout
    lines = out.rstrip('\n').split('\n')
    if len(lines) != text.count('\n') + 1:
        return calls
    result = []
    i = 0
    for call in calls:
        n = call.count('\n') + 1
        result.append('\n'.join(lines[i : i + n]))
        i += n
    return result


def describe(frame: tuple) -> str:
    return f'rng {frame[1]}, hero {frame[2]},{frame[3]}'


parser = argparse.ArgumentParser(
    description='Finds where two builds playing the same replay start to play differently.'
)
parser.add_argument('replay', type=Path)
parser.add_argument('--a', required=True, help='A build folder or release version')
parser.add_argument('--b', required=True, help='A build folder or release version')
parser.add_argument('--frame', type=int, help='Stop playing at this frame')
parser.add_argument(
    '--calls',
    action='store_true',
    help='Print the stack traces of the random number draws in the first frame that differs',
)
parser.add_argument(
    '--jit',
    action=argparse.BooleanOptionalAction,
    default=False,
    help='Play with the JIT and ZASM optimizer (off by default, as for replay updates)',
)
args = parser.parse_args()

build_a = resolve_build(args.a)
build_b = resolve_build(args.b)

print(f'playing with {args.a} ...', flush=True)
frames_a = read_frames(play(build_a, args.replay, ['-replay-rng-trace']))
print(f'playing with {args.b} ...', flush=True)
frames_b = read_frames(play(build_b, args.replay, ['-replay-rng-trace']))

for label, frames in [(args.a, frames_a), (args.b, frames_b)]:
    if not frames:
        print(
            f'{label} printed no trace: it may not support -replay-rng-trace (releases from before December 2026 don\'t; build that version locally and give its build folder instead)'
        )
        sys.exit(1)

first_diff = None
for a, b in zip(frames_a, frames_b):
    if a != b:
        first_diff = (a, b)
        break

if first_diff is None:
    common_frames = min(len(frames_a), len(frames_b))
    if len(frames_a) == len(frames_b):
        print(f'no difference in {common_frames} frames')
    else:
        print(
            f'no difference in the {common_frames} frames both played; {args.a} played {len(frames_a)}, {args.b} played {len(frames_b)}'
        )
    sys.exit(0)

a, b = first_diff
frame = a[0]
print(f'\nfirst difference after frame {frame}:')
print(f'  {args.a}: {describe(a)}')
print(f'  {args.b}: {describe(b)}')
if a[1] == b[1]:
    print(
        '  (the random number generator still agrees: only the hero moved differently)'
    )

if args.calls:
    print(f'\nrandom number draws in frame {frame}:', flush=True)
    calls_args = ['-replay-rng-trace-calls', str(frame)]
    calls_a = demangle(read_calls(play(build_a, args.replay, calls_args, frame + 1)))
    calls_b = demangle(read_calls(play(build_b, args.replay, calls_args, frame + 1)))
    print(f'{args.a} drew {len(calls_a)} times, {args.b} {len(calls_b)} times')

    def show(label: str, call: str):
        print(f'  only {label}:')
        print('\n'.join(f'    {l}' for l in call.splitlines()))

    # Line the draws up, so that one extra draw shows as just that.
    matcher = difflib.SequenceMatcher(a=calls_a, b=calls_b, autojunk=False)
    for tag, a0, a1, b0, b1 in matcher.get_opcodes():
        if tag == 'equal':
            for i in range(a0, a1):
                print(f'\nsame: {calls_a[i].splitlines()[0]}')
            continue
        print()
        for i in range(a0, a1):
            show(args.a, calls_a[i])
        for i in range(b0, b1):
            show(args.b, calls_b[i])
