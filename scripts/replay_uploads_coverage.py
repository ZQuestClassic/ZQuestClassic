# Chooses how much of each known good uploaded replay CI runs, by what code it covers.
#
# Players upload more than CI can run on every change, and most of it runs code that
# another replay already runs. So scripts/replay_uploads.py --update_known_good plays
# each known good replay with a build that counts which regions of the code have run
# (cmake -DWANT_REPLAY_COVERAGE=ON, zplayer -replay-coverage-dir), which writes a
# snapshot at set frames: one bit per region, set if it ran. From those, select() gives
# every replay a `assert_frames`: the frame CI stops it at, 0 for a replay CI skips. The
# baselines are not touched, so a different choice re-records nothing.
#
# The snapshots number the regions as one binary does, so they only compare with others
# of the same build: nothing here can be kept from one build to the next.

import heapq
import re
import zipfile

from pathlib import Path

# How many frames of the known good replays CI runs, in total. This is what sets how
# long the "Replay uploads" jobs take, whatever players upload.
frame_budget = 60_000_000

# Every quest runs for at least this many frames (of whichever of its replays covers
# the most by then), however little engine code that adds. What a quest's own scripts
# and data do is not counted as coverage, and is much of what these replays catch.
quest_floor_frames = 20_000

# A frame that CI ran before the selection was made again counts as this much of a
# frame when weighing what to run. Without it the selection would move around from one
# week to the next for gains too small to matter.
kept_frame_cost = 0.5


# The snapshots zplayer wrote to a folder, by replay name (its file's stem): each a
# list of (frame, bits) in frame order, bits as an int. A replay is left out unless it
# has the snapshot from its end, which is how a run that crashed is told apart.
def read_snapshots(folder: Path) -> dict[str, list[tuple[int, int]]]:
    snapshots = {}
    ended = set()
    for path in folder.glob('*.bits'):
        m = re.fullmatch(r'(.+)\.(\d+)(\.end)?\.bits', path.name)
        if not m:
            continue
        bits = int.from_bytes(path.read_bytes(), 'little')
        snapshots.setdefault(m[1], []).append((int(m[2]), bits))
        if m[3]:
            ended.add(m[1])
    return {name: sorted(snapshots[name]) for name in ended}


# Writes the snapshots of many replays to one file. `coverage` maps each replay's key
# to its snapshots. Each snapshot is stored as only the regions that are new since the
# one before, which compresses to very little.
def write_coverage(coverage: dict[str, list[tuple[int, int]]], path: Path):
    with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED) as z:
        for key, snapshots in sorted(coverage.items()):
            previous = 0
            for frame, bits in snapshots:
                new = bits & ~previous
                size = (new.bit_length() + 7) // 8
                z.writestr(f'{key}/{frame}', new.to_bytes(size, 'little'))
                previous = bits


def read_coverage(paths: list[Path]) -> dict[str, list[tuple[int, int]]]:
    new_by_key = {}
    for path in paths:
        with zipfile.ZipFile(path) as z:
            for name in z.namelist():
                key, frame = name.rsplit('/', 1)
                new = int.from_bytes(z.read(name), 'little')
                new_by_key.setdefault(key, []).append((int(frame), new))
    coverage = {}
    for key, snapshots in new_by_key.items():
        bits = 0
        coverage[key] = []
        for frame, new in sorted(snapshots):
            bits |= new
            coverage[key].append((frame, bits))
    return coverage


# The frames a replay of `total` frames can be stopped at, with what it covers by each.
# The snapshot from its end stands for the whole baseline, whatever frame the build
# that was measured counted there.
def get_cuts(snapshots: list[tuple[int, int]], total: int) -> list[tuple[int, int]]:
    *early, (_, end_bits) = snapshots
    return [(f, bits) for f, bits in early if f < total] + [(total, end_bits)]


# Returns the assert_frames of every replay in `frames` (which maps each one's key to how
# many frames its baseline has).
#
# `coverage` has the snapshots of the replays that were measured. `previous` has the
# assert_frames each replay had before. A replay that was not measured keeps what it had,
# or runs in full if it is new, and that comes out of the budget first.
#
# The rest of the budget is spent a step at a time, each step running one replay up to
# one of its later snapshots: whichever step adds the most regions that nothing chosen
# so far covers, per frame it costs. A replay whose every region is covered by the
# others is never run.
def select(
    frames: dict[str, int],
    coverage: dict[str, list[tuple[int, int]]],
    previous: dict[str, int],
    budget: int = None,
) -> dict[str, int]:
    if budget is None:
        budget = frame_budget

    assert_frames = {}
    cuts = {}
    for key, total in frames.items():
        if key not in coverage:
            assert_frames[key] = min(previous.get(key, total), total)
            continue
        assert_frames[key] = 0
        cuts[key] = get_cuts(coverage[key], total)
    budget -= sum(assert_frames.values())

    covered = 0

    def cost(key: str, frame: int) -> float:
        start = assert_frames[key]
        kept = max(0, min(frame, previous.get(key, 0)) - start)
        return (frame - start) - kept * (1 - kept_frame_cost)

    def run_to(key: str, frame: int, bits: int):
        nonlocal covered, budget
        budget -= frame - assert_frames[key]
        assert_frames[key] = frame
        covered |= bits

    # Every quest's floor, of the replay that covers the most by then.
    by_quest = {}
    for key in cuts:
        by_quest.setdefault(key.split('/')[0], []).append(key)
    for quest in sorted(by_quest):
        best = None
        for key in sorted(by_quest[quest]):
            at_floor = [c for c in cuts[key] if c[0] <= quest_floor_frames]
            if not at_floor:
                continue
            frame, bits = at_floor[-1]
            count = bits.bit_count()
            if best is None or count > best[0]:
                best = (count, key, frame, bits)
        if best is None:
            continue
        _, key, frame, bits = best
        if frame - assert_frames[key] <= budget:
            run_to(key, frame, bits)

    # The gain of a step only shrinks as more gets covered, so a step whose gain was
    # worked out earlier and still ranks first after working it out again is the best
    # one (the others could only have got worse). `version` marks the steps of a replay
    # that has moved on since they were ranked.
    version = {key: 0 for key in cuts}
    heap = []

    def push_steps(key: str):
        for frame, bits in cuts[key]:
            if frame > assert_frames[key]:
                gain = (bits & ~covered).bit_count()
                if gain:
                    rank = -gain / cost(key, frame)
                    heapq.heappush(heap, (rank, key, frame, version[key]))

    for key in sorted(cuts):
        push_steps(key)
    bits_at = {key: dict(c) for key, c in cuts.items()}
    while heap:
        rank, key, frame, v = heapq.heappop(heap)
        if v != version[key] or frame - assert_frames[key] > budget:
            continue
        bits = bits_at[key][frame]
        gain = (bits & ~covered).bit_count()
        if not gain:
            continue
        new_rank = -gain / cost(key, frame)
        if heap and new_rank > heap[0][0]:
            heapq.heappush(heap, (new_rank, key, frame, v))
            continue
        run_to(key, frame, bits)
        version[key] += 1
        push_steps(key)

    return assert_frames


# What other budgets would give, as a markdown table: for a pull request that updates
# the list, to show what the budget in use costs and buys. The row of that budget is
# in bold.
def budget_table(
    frames: dict[str, int],
    coverage: dict[str, list[tuple[int, int]]],
    previous: dict[str, int],
) -> str:
    millions = [10, 20, 30, 40, 60, 80, 100]
    budgets = sorted({frame_budget, *(m * 1_000_000 for m in millions)})
    lines = [
        '| Frame budget | Frames run | Replays run | Code regions covered |',
        '|---|---|---|---|',
    ]
    for budget in budgets:
        assert_frames = select(frames, coverage, previous, budget)
        covered, everything = coverage_of(frames, assert_frames, coverage)
        cells = [
            f'{budget / 1_000_000:g}M',
            f'{sum(assert_frames.values()) / 1_000_000:.1f}M',
            str(sum(1 for f in assert_frames.values() if f)),
            f'{covered:,} ({covered / max(everything, 1):.2%})',
        ]
        if budget == frame_budget:
            cells = [f'**{cell}**' for cell in cells]
        lines.append(f'| {" | ".join(cells)} |')
    return '\n'.join(lines)


# What a selection covers, as (regions it covers, regions the replays cover when run
# in full), for reporting.
def coverage_of(
    frames: dict[str, int],
    assert_frames: dict[str, int],
    coverage: dict[str, list[tuple[int, int]]],
) -> tuple[int, int]:
    covered = 0
    everything = 0
    for key, snapshots in coverage.items():
        everything |= snapshots[-1][1]
        for frame, bits in get_cuts(snapshots, frames[key]):
            if frame <= assert_frames.get(key, 0):
                covered |= bits
    return covered.bit_count(), everything.bit_count()
