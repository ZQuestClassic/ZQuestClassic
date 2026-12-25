# Chooses how much of each known good uploaded replay CI runs, by what code it covers.
# (The known good replays are the ones in the list that scripts/replay_uploads.py
# keeps. Their keys are `<quest>/<id>.zplay`.)
#
# Players upload more than CI can run on every change, and most of it runs code that
# another replay already runs. So each known good replay gets an `assert_frames`: the
# frame CI stops it at, which is 0 for a replay CI skips. An assert checks every frame,
# so the first part of a replay is a test on its own. The baselines are not touched, so
# a different choice re-records nothing.
#
# What a replay covers is measured by scripts/replay_uploads.py, which plays it with a
# build that has a counter for every region of the C++ code - a function body, a branch
# of an `if`, a loop body (cmake -DWANT_REPLAY_COVERAGE=ON). zplayer
# -replay-coverage-dir writes a snapshot of them at set frames (1,000, 2,000, 5,000 ...
# 900,000: see coverage_frames in src/zc/replay.cpp) and at the replay's end. A snapshot
# is one bit per region, set if the region has run by that frame. Those frames are the
# only ones a replay can be stopped at.
#
# CI runs the test suite's own replays (tests/replays) in full on every change, so the
# regions those cover are worth nothing in an uploaded replay. They are measured with the
# same build, and left out before anything is chosen.
#
# select() then chooses, in this order:
#
#   1. A replay that was not measured keeps the assert_frames it had, or runs in full if
#      the previous list did not have it. That comes out of the budget (frame_budget)
#      first.
#   2. Every quest runs one of its replays for up to quest_floor_frames, whether or
#      not that covers anything new: the one that covers the most by then. (Unless the
#      budget is already spent.)
#   3. The rest of the budget goes a step at a time. A step runs one replay on to one
#      of its later snapshots. Steps are ranked by the regions they add that neither
#      the test suite nor anything chosen so far covers, divided by the frames they
#      add. The best step of any replay is taken, over and over, until no step both
#      adds a region and fits in what is left of the budget.
#   4. A replay that no step ran is skipped.
#
# When ranking the steps, a frame that the previous selection also ran counts as only
# kept_frame_cost of a frame (it still uses a whole frame of the budget), so that the
# selection changes little from week to week.
#
# For example, say replay A runs to frame 20,000, and going on to 50,000 would add 300
# regions (0.01 a frame), while replay B runs no frames so far, and its first 1,000
# would add 150 regions (0.15 a frame). B's step is taken. A's is then worth less if B
# covered any of its 300.
#
# Regions are numbered per binary, so snapshots from different builds cannot be
# compared or mixed: every replay is measured again with each build.

import heapq
import re
import zipfile

from pathlib import Path

# How many frames of the known good replays CI runs, in total. This is what sets how
# long the "Replay uploads" jobs take, whatever players upload.
frame_budget = 60_000_000

# How long every quest runs, however little engine code that adds. What a quest's own
# scripts and data do is not counted as coverage, and is much of what these replays
# catch.
quest_floor_frames = 20_000

# A frame that the previous selection also ran counts as this much of a frame when
# ranking steps. Without it the selection would move around from one week to the next
# for gains too small to matter.
kept_frame_cost = 0.5

# What the test suite's replays cover is kept with the coverage of the uploaded ones, under
# keys that start with this.
test_suite_prefix = 'test_suite/'


# The snapshots zplayer wrote to a folder, by replay name (its file's stem): each a
# list of (frame, bits) in frame order, bits as an int. A run that crashed has no
# snapshot from its end, and is left out.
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


# Reads files that write_coverage wrote (one per shard), and puts each snapshot back
# together as everything covered by its frame.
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
# The snapshot from its end goes at `total`, the length of the baseline, even if the
# coverage build ended on another frame. Snapshots at or past `total` are dropped.
def get_cuts(snapshots: list[tuple[int, int]], total: int) -> list[tuple[int, int]]:
    *early, (_, end_bits) = snapshots
    return [(f, bits) for f, bits in early if f < total] + [(total, end_bits)]


# Returns the assert_frames of every replay in `frames`, which maps each one's key to
# how many frames its baseline has. How they are chosen is described at the top of
# this file. `coverage` has the snapshots of the replays that were measured, and
# `previous` the assert_frames each replay had before. `budget` is frame_budget unless
# given. `already_covered` has the regions that CI covers without any of these replays.
def select(
    frames: dict[str, int],
    coverage: dict[str, list[tuple[int, int]]],
    previous: dict[str, int],
    budget: int = None,
    already_covered: int = 0,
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

    covered = already_covered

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

    # The rest goes to one step at a time. Taking a step can only lower the rank of
    # every other replay's best step (more is covered, less budget is left), so a rank
    # on the heap is the highest it can be now. The first replay is popped and its
    # best step worked out again: if that still ranks at least as high as the next
    # entry it is the best step of all, and otherwise it goes back with its new rank.
    def best_step(key: str):
        best = None
        for frame, bits in cuts[key]:
            if assert_frames[key] < frame <= assert_frames[key] + budget:
                gain = (bits & ~covered).bit_count()
                rank = gain / cost(key, frame)
                if gain and (best is None or rank > best[0]):
                    best = (rank, frame, bits)
        return best

    heap = []

    def push(key: str):
        step = best_step(key)
        if step:
            heapq.heappush(heap, (-step[0], key))

    for key in sorted(cuts):
        push(key)
    while heap:
        _, key = heapq.heappop(heap)
        step = best_step(key)
        if not step:
            continue
        rank, frame, bits = step
        if heap and -rank > heap[0][0]:
            heapq.heappush(heap, (-rank, key))
            continue
        run_to(key, frame, bits)
        push(key)

    return assert_frames


# How many frames of a known good replay an assert runs: all of its baseline, unless
# its pin says otherwise.
def get_assert_frames(pin: dict) -> int:
    return min(pin.get('assert_frames', pin['frames']), pin['frames'])


# Chooses the assert_frames of every replay of a known good list, from what each one
# covers. `coverage` also has what the test suite's replays cover, if that was measured
# (see test_suite_prefix). `previous` is the known good list of the last choice, which
# this one stays close to (see kept_frame_cost). Returns the list with them, and a
# summary of the choice in markdown. A pin that runs in full has no assert_frames.
def choose_assert_frames(
    known_good: dict[str, dict],
    coverage: dict[str, list[tuple[int, int]]],
    previous: dict[str, dict],
) -> tuple[dict[str, dict], str]:
    frames = {key: pin['frames'] for key, pin in known_good.items()}
    test_suite = {k: s for k, s in coverage.items() if k.startswith(test_suite_prefix)}
    already_covered = 0
    for snapshots in test_suite.values():
        already_covered |= snapshots[-1][1]
    coverage = {key: s for key, s in coverage.items() if key in frames}
    previous_assert_frames = {
        key: get_assert_frames(pin) for key, pin in previous.items()
    }
    assert_frames = select(
        frames, coverage, previous_assert_frames, already_covered=already_covered
    )

    chosen = {}
    for key, pin in known_good.items():
        chosen[key] = {k: v for k, v in pin.items() if k != 'assert_frames'}
        if assert_frames[key] != pin['frames']:
            chosen[key]['assert_frames'] = assert_frames[key]

    covered, everything = coverage_of(frames, assert_frames, coverage, already_covered)
    summary = (
        f'CI runs {sum(assert_frames.values()):,} of their {sum(frames.values()):,} frames, '
        f'in {sum(1 for f in assert_frames.values() if f)} of {len(frames)} replays '
        f'(before: {sum(previous_assert_frames.values()):,} of {sum(pin["frames"] for pin in previous.values()):,} frames, '
        f'in {sum(1 for f in previous_assert_frames.values() if f)} of {len(previous)} replays). '
        f'That covers {covered:,} of the {everything:,} code regions that the {len(coverage)} measured replays cover in full'
    )
    if test_suite:
        summary += (
            f', leaving out the {already_covered.bit_count():,} regions that '
            f'{len(test_suite)} replays of the test suite cover already.'
        )
    else:
        summary += (
            '. What the test suite covers was not measured, so some of that may be '
            'covered twice.'
        )
    if coverage:
        summary += (
            '\n\nWhat other frame budgets would run and cover '
            '(`frame_budget` in `scripts/replay_uploads_coverage.py`):\n\n'
            + budget_table(frames, coverage, previous_assert_frames, already_covered)
        )
    return chosen, summary


# What other budgets would give, as a markdown table: for a pull request that updates
# the list, to show what the budget in use costs and buys. The row of that budget is
# in bold.
def budget_table(
    frames: dict[str, int],
    coverage: dict[str, list[tuple[int, int]]],
    previous: dict[str, int],
    already_covered: int = 0,
) -> str:
    millions = [10, 20, 30, 40, 60, 80, 100]
    budgets = sorted({frame_budget, *(m * 1_000_000 for m in millions)})
    lines = [
        '| Frame budget | Frames run | Replays run | Code regions covered |',
        '|---|---|---|---|',
    ]
    for budget in budgets:
        assert_frames = select(frames, coverage, previous, budget, already_covered)
        covered, everything = coverage_of(
            frames, assert_frames, coverage, already_covered
        )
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
# in full), for reporting. Neither counts the regions in `already_covered`.
def coverage_of(
    frames: dict[str, int],
    assert_frames: dict[str, int],
    coverage: dict[str, list[tuple[int, int]]],
    already_covered: int = 0,
) -> tuple[int, int]:
    covered = 0
    everything = 0
    for key, snapshots in coverage.items():
        everything |= snapshots[-1][1]
        for frame, bits in get_cuts(snapshots, frames[key]):
            if frame <= assert_frames.get(key, 0):
                covered |= bits
    return (
        (covered & ~already_covered).bit_count(),
        (everything & ~already_covered).bit_count(),
    )
