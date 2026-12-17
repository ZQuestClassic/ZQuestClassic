# Writes tests/replay_fps.json: the speed each replay of the test suite ran
# at, which is what splits them into CI shards of equal length (and what
# --max_duration goes by). See estimate_fps in replays.py.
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
#   gh workflow run test.yml -f runs-on=ubuntu-22.04 -f arch=x64 -f compiler=clang -f config=RelWithDebInfo
#
# and when it is done:
#
#   gh run download <run id> --pattern 'replays-*' --dir .tmp/replay_fps
#   uv run python tests/update_replay_fps.py .tmp/replay_fps
#
# Replays that the given results do not cover keep the speed they had.

import argparse
import io
import json
import tarfile

from pathlib import Path

from replays import load_measured_fps, measured_fps_path, replays_dir

# A replay this short says little about its speed, and its estimate comes to
# about nothing whatever speed it is given.
MIN_DURATION_MS = 1000


# Every test_results.json under `path`, including those inside the tar files
# that CI uploads.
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
                    if Path(member.name).name == 'test_results.json':
                        f = tar.extractfile(member)
                        results.append(json.load(io.TextIOWrapper(f, 'utf-8')))
        else:
            results.append(json.loads(file.read_text('utf-8')))
    return results


def measure_fps(test_results: list[dict]) -> dict[str, int]:
    fps_by_name = {}
    for test_result in test_results:
        for runs in test_result['runs']:
            for run in runs:
                if not run['success'] or not run['frame']:
                    continue
                if (run['duration'] or 0) < MIN_DURATION_MS:
                    continue
                fps = round(run['frame'] * 1000 / run['duration'])
                if fps > 0:
                    fps_by_name[run['name']] = fps
    return fps_by_name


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

    data = {'fps': fps_by_name}
    measured_fps_path.write_text(json.dumps(data, indent=2) + '\n', 'utf-8')
    print(
        f'{measured_fps_path.name}: measured {len(measured)} replays, '
        f'{len(fps_by_name)} in all (was {num_before})'
    )


if __name__ == '__main__':
    main()
