# Writes tests/replay_fps.json: the speed each replay of the test suite ran
# at, which is what splits them into CI shards of equal length (and what
# --max_duration goes by). See estimate_fps in replays.py. Also the speed each
# quest's uploaded replays ran at, which splits those into shards (see
# scripts/replay_uploads.py).
#
# The speeds are a snapshot, and only matter relative to each other, so this
# does not need running often: when the shards of a platform have drifted well
# apart, or after many replays were added. They should come from the Linux
# x64 CI runners, which the other platforms are scaled from (see
# configure_estimate_multiplier in replays.py).
#
# To take a new snapshot, start the Test workflow by hand for that platform
# (only then are the results of passing replays kept):
#
#   gh workflow run test.yml -f runs-on=ubuntu-22.04 -f arch=x64 -f compiler=clang -f config=RelWithDebInfo -f replay-uploads=true
#
# and when it is done:
#
#   gh run download <run id> --pattern 'replays-*' --pattern 'replay-uploads-*' --dir .tmp/replay_fps
#   uv run python tests/update_replay_fps.py .tmp/replay_fps
#
# Replays and quests that the given results do not cover keep the speed they had.

import argparse
import io
import json
import re
import tarfile

from pathlib import Path

from replays import (
    load_measured_fps,
    load_measured_quest_fps,
    measured_fps_path,
    replays_dir,
)

known_good_uploads_path = (
    replays_dir.parent.parent / 'scripts/replay_uploads_known_good_replays.json'
)

# A replay this short says little about its speed, and its estimate comes to
# about nothing whatever speed it is given.
MIN_DURATION_MS = 1000


# Every test_results.json under `path`, including those inside the tar files
# that CI uploads. Leaves out how the build of the base branch did on the uploaded
# replays that failed: that plays only a few frames of each.
def find_test_results(path: Path) -> list[dict]:
    if path.is_file():
        files = [path]
    else:
        files = sorted([*path.rglob('test_results.json'), *path.rglob('*.tar')])

    results = []
    for file in files:
        if file.suffix == '.tar':
            with tarfile.open(file) as tar:
                for member in tar.getmembers():
                    member_path = Path(member.name)
                    if 'replay_uploads_baseline' in member_path.parts:
                        continue
                    if member_path.name == 'test_results.json':
                        f = tar.extractfile(member)
                        results.append(json.load(io.TextIOWrapper(f, 'utf-8')))
        else:
            results.append(json.loads(file.read_text('utf-8')))
    return results


# The quest of an uploaded replay (`<qst hash>/<id>-updated-main.zplay`), or None
# for a replay of the test suite.
def get_uploaded_quest(name: str) -> str | None:
    match = re.match(r'([0-9A-F]{32})/', name)
    return match[1] if match else None


# Speeds are kept to the nearest 10: they vary by far more than that from one
# run to the next. Never 0, which nothing could be divided by.
def round_fps(fps: float) -> int:
    return max(10, round(fps / 10) * 10)


# Every run that says something about how fast its replay is.
def get_measurable_runs(test_results: list[dict]):
    for test_result in test_results:
        for runs in test_result['runs']:
            for run in runs:
                if not run['success'] or not run['frame']:
                    continue
                if (run['duration'] or 0) < MIN_DURATION_MS:
                    continue
                yield run


def measure_fps(test_results: list[dict]) -> dict[str, int]:
    fps_by_name = {}
    for run in get_measurable_runs(test_results):
        if get_uploaded_quest(run['name']):
            continue
        fps_by_name[run['name']] = round_fps(run['frame'] * 1000 / run['duration'])
    return fps_by_name


# All the frames of a quest's uploaded replays over all the time they took. Given
# the results of several CI runs, that evens out how fast their runners were.
def measure_quest_fps(test_results: list[dict]) -> dict[str, int]:
    totals = {}
    for run in get_measurable_runs(test_results):
        quest = get_uploaded_quest(run['name'])
        if quest:
            frames, duration = totals.get(quest, (0, 0))
            totals[quest] = (frames + run['frame'], duration + run['duration'])
    return {
        quest: round_fps(frames * 1000 / duration)
        for quest, (frames, duration) in totals.items()
    }


def main():
    parser = argparse.ArgumentParser(
        description='Updates the measured replay speeds from test results.'
    )
    parser.add_argument(
        'test_results',
        type=Path,
        nargs='+',
        help='test_results.json files, or folders to search for them (and for the tar files of them that CI uploads)',
    )
    args = parser.parse_args()

    test_results = []
    for path in args.test_results:
        test_results.extend(find_test_results(path))
    if not test_results:
        parser.error('found no test_results.json')

    measured = measure_fps(test_results)

    fps_by_name = dict(load_measured_fps()[0])
    num_before = len(fps_by_name)
    fps_by_name.update(measured)
    # Drop replays that are gone.
    fps_by_name = {
        name: fps
        for name, fps in sorted(fps_by_name.items())
        if (replays_dir / name).exists()
    }

    measured_quests = measure_quest_fps(test_results)
    known_good = json.loads(known_good_uploads_path.read_text('utf-8'))
    known_good_quests = {key.split('/')[0] for key in known_good}
    fps_by_quest = {
        quest: fps
        for quest, fps in sorted(
            {**load_measured_quest_fps()[0], **measured_quests}.items()
        )
        if quest in known_good_quests
    }

    data = {'fps': fps_by_name, 'uploads_fps_by_quest': fps_by_quest}
    measured_fps_path.write_text(json.dumps(data, indent=2) + '\n', 'utf-8')
    print(
        f'{measured_fps_path.name}: measured {len(measured)} replays, '
        f'{len(fps_by_name)} in all (was {num_before}), and the uploaded replays of '
        f'{len(measured_quests)} quests, {len(fps_by_quest)} in all'
    )


if __name__ == '__main__':
    main()
