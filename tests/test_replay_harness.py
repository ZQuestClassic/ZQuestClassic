# uv run pytest tests/test_replay_harness.py

import json
import os
import sys
import tarfile

from pathlib import Path

import pytest

script_dir = Path(os.path.dirname(os.path.realpath(__file__)))
root_dir = script_dir.parent
sys.path.insert(0, str(script_dir))
sys.path.insert(0, str((root_dir / 'scripts').absolute()))

import run_target

from lib import auto_tests_qst
from lib.replay_helpers import (
    parse_result_txt_file,
    read_last_contentful_line,
    read_replay_meta,
)
from replays import (
    Replay,
    ReplayTestResults,
    RunResult,
    _is_known_failure_test,
    apply_test_filter,
    estimate_eta,
    estimate_fps,
    format_eta,
    get_replay_name,
    get_shards,
    group_arg,
    load_replays,
    make_replay_batches,
    read_log_tail,
    time_format,
)

import replays as replays_module
import update_replay_fps

auto_replays_dir = script_dir / 'replays/auto'

# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------


def make_replay(name: str, frames: int = 100, qst: str = 'test.qst') -> Replay:
    return Replay(
        name=name, path=Path(f'/fake/{name}'), meta={'qst': qst}, frames=frames
    )


def make_test_env(tmp_path: Path, names: list[str]):
    """Create fake .zplay files and return (tests, replays_dir)."""
    replays_dir = tmp_path / 'replays'
    replays_dir.mkdir()
    tests = []
    for name in names:
        path = replays_dir / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.touch()
        tests.append(path)
    return tests, replays_dir


# ---------------------------------------------------------------------------
# read_last_contentful_line
# ---------------------------------------------------------------------------


def test_read_last_contentful_line_basic(tmp_path):
    f = tmp_path / 'f.txt'
    f.write_text('line one\nline two\n')
    assert read_last_contentful_line(f) == 'line two\n'


def test_read_last_contentful_line_no_trailing_newline(tmp_path):
    f = tmp_path / 'f.txt'
    f.write_bytes(b'first\nsecond')
    assert read_last_contentful_line(f) == 'second'


def test_read_last_contentful_line_single_line(tmp_path):
    f = tmp_path / 'f.txt'
    f.write_text('only line\n')
    assert read_last_contentful_line(f) == 'only line\n'


# ---------------------------------------------------------------------------
# read_replay_meta
# ---------------------------------------------------------------------------


@pytest.fixture(autouse=True)
def clear_replay_meta_cache():
    read_replay_meta.cache_clear()
    yield
    read_replay_meta.cache_clear()


def test_read_replay_meta_with_frames_field(tmp_path):
    f = tmp_path / 'test.zplay'
    f.write_text(
        'M author TestUser\n' 'M qst classic.qst\n' 'M frames 500\n' 'C 0 something\n'
    )
    meta = read_replay_meta(f)
    assert meta['author'] == 'TestUser'
    assert meta['qst'] == 'classic.qst'
    assert meta['frames'] == 500


def test_read_replay_meta_frames_from_last_line(tmp_path):
    f = tmp_path / 'test.zplay'
    f.write_text('M qst classic.qst\n' 'C 0 step\n' 'C 999 step\n')
    meta = read_replay_meta(f)
    assert meta['frames'] == 999


def test_read_replay_meta_raises_on_empty(tmp_path):
    f = tmp_path / 'empty.zplay'
    f.write_text('C 0 step\n')
    with pytest.raises(Exception, match='invalid replay'):
        read_replay_meta(f)


def test_read_replay_meta_multi_word_value(tmp_path):
    f = tmp_path / 'test.zplay'
    f.write_text('M qst_title My Quest Title\n' 'M qst test.qst\n' 'M frames 10\n')
    meta = read_replay_meta(f)
    assert meta['qst_title'] == 'My Quest Title'


# ---------------------------------------------------------------------------
# parse_result_txt_file
# ---------------------------------------------------------------------------


def write_result(tmp_path: Path, content: str) -> Path:
    p = tmp_path / 'result.txt'
    p.write_text(content)
    return p


def test_parse_result_txt_returns_none_when_no_stopped(tmp_path):
    p = write_result(tmp_path, 'frame: 10\nfps: 60\n')
    assert parse_result_txt_file(p) is None


def test_parse_result_txt_bool_values(tmp_path):
    p = write_result(tmp_path, 'stopped: true\nsuccess: false\n')
    result = parse_result_txt_file(p)
    assert result['stopped'] is True
    assert result['success'] is False


def test_parse_result_txt_int_values(tmp_path):
    p = write_result(tmp_path, 'stopped: true\nframe: 42\nfps: 60\n')
    result = parse_result_txt_file(p)
    assert result['frame'] == 42
    assert result['fps'] == 60


def test_parse_result_txt_float_values(tmp_path):
    p = write_result(tmp_path, 'stopped: true\nduration: 3.14\n')
    result = parse_result_txt_file(p)
    assert result['duration'] == pytest.approx(3.14)


def test_parse_result_txt_string_values(tmp_path):
    p = write_result(tmp_path, 'stopped: true\nreplay: /path/to/file.zplay\n')
    result = parse_result_txt_file(p)
    assert result['replay'] == '/path/to/file.zplay'


def test_parse_result_txt_unexpected_gfx_frames(tmp_path):
    p = write_result(tmp_path, 'stopped: true\nunexpected_gfx_frames: 10, 20, 30\n')
    result = parse_result_txt_file(p)
    assert result['unexpected_gfx_frames'] == [10, 20, 30]


def test_parse_result_txt_unexpected_gfx_segments(tmp_path):
    p = write_result(tmp_path, 'stopped: true\nunexpected_gfx_segments: 10-20 30-40\n')
    result = parse_result_txt_file(p)
    assert result['unexpected_gfx_segments'] == [[10, 20], [30, 40]]


def test_parse_result_txt_single_frame_segment(tmp_path):
    p = write_result(tmp_path, 'stopped: true\nunexpected_gfx_segments: 55\n')
    result = parse_result_txt_file(p)
    assert result['unexpected_gfx_segments'] == [[55, 55]]


# ---------------------------------------------------------------------------
# time_format
# ---------------------------------------------------------------------------


def test_time_format_none():
    assert time_format(None) == '-'


def test_time_format_seconds():
    assert time_format(5000) == '5s'
    assert time_format(0) == '0s'


def test_time_format_minutes():
    assert time_format(90000) == '1m 30s'
    assert time_format(120000) == '2m 00s'


# ---------------------------------------------------------------------------
# get_replay_name
# ---------------------------------------------------------------------------


def test_get_replay_name_relative(tmp_path):
    replays_dir = tmp_path / 'replays'
    replay_file = replays_dir / 'subdir' / 'test.zplay'
    assert get_replay_name(replay_file, replays_dir) == 'subdir/test.zplay'


def test_get_replay_name_not_relative(tmp_path):
    replays_dir = tmp_path / 'replays'
    replay_file = Path('/elsewhere/test.zplay')
    assert get_replay_name(replay_file, replays_dir) == 'test.zplay'


# ---------------------------------------------------------------------------
# load_replays
# ---------------------------------------------------------------------------


def _write_replay(path: Path, qst: str = 'test.qst', frames: int = 10):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(f'M qst {qst}\n' f'M frames {frames}\n' 'C 0 step\n')


def test_load_replays_resolves_relative_path(tmp_path, monkeypatch):
    # A relative path must come back absolute, so the cwd it's later used from
    # (the zplayer subprocess runs with cwd=build_folder) doesn't matter.
    replays_dir = tmp_path / 'replays'
    _write_replay(replays_dir / 'a.zplay')
    monkeypatch.chdir(tmp_path)

    replays = load_replays([Path('replays/a.zplay')], Path('replays'))

    assert len(replays) == 1
    assert replays[0].path.is_absolute()
    assert replays[0].path == (replays_dir / 'a.zplay').resolve()


def test_load_replays_name_relative_to_resolved_root(tmp_path, monkeypatch):
    # Run names stay relative to root even when both inputs are relative paths.
    replays_dir = tmp_path / 'replays'
    _write_replay(replays_dir / 'subdir' / 'b.zplay')
    monkeypatch.chdir(tmp_path)

    replays = load_replays([Path('replays/subdir/b.zplay')], Path('replays'))

    assert replays[0].name == 'subdir/b.zplay'


def test_load_replays_missing_file_raises(tmp_path):
    with pytest.raises(Exception, match='file does not exist'):
        load_replays([tmp_path / 'nope.zplay'], tmp_path)


# ---------------------------------------------------------------------------
# apply_test_filter
# ---------------------------------------------------------------------------


def test_apply_test_filter_exact_absolute(tmp_path):
    tests, replays_dir = make_test_env(tmp_path, ['foo.zplay', 'bar.zplay'])
    result = apply_test_filter(tests, replays_dir, str(tests[0].absolute()))
    assert result == [tests[0]]


def test_apply_test_filter_exact_relative_to_replays_dir(tmp_path):
    tests, replays_dir = make_test_env(tmp_path, ['foo.zplay', 'bar.zplay'])
    result = apply_test_filter(tests, replays_dir, 'foo.zplay')
    assert result == [tests[0]]


def test_apply_test_filter_substring(tmp_path):
    tests, replays_dir = make_test_env(
        tmp_path,
        ['classic/classic_1st.zplay', 'classic/classic_2nd.zplay', 'other.zplay'],
    )
    result = apply_test_filter(tests, replays_dir, 'classic')
    assert set(result) == {tests[0], tests[1]}


def test_apply_test_filter_no_match(tmp_path):
    tests, replays_dir = make_test_env(tmp_path, ['foo.zplay'])
    result = apply_test_filter(tests, replays_dir, 'nonexistent')
    assert result == []


# ---------------------------------------------------------------------------
# group_arg
# ---------------------------------------------------------------------------


def test_group_arg_empty(tmp_path):
    tests, replays_dir = make_test_env(tmp_path, ['a.zplay'])
    assert group_arg([], tests, replays_dir) == ({}, None)


def test_group_arg_default_value(tmp_path):
    tests, replays_dir = make_test_env(tmp_path, ['a.zplay'])
    assert group_arg(['42'], tests, replays_dir) == ({}, '42')


def test_group_arg_two_defaults_raises(tmp_path):
    tests, replays_dir = make_test_env(tmp_path, ['a.zplay'])
    with pytest.raises(Exception):
        group_arg(['1', '2'], tests, replays_dir)


def test_group_arg_replay_value(tmp_path):
    tests, replays_dir = make_test_env(tmp_path, ['a.zplay', 'b.zplay'])
    result, default = group_arg(['a.zplay=10'], tests, replays_dir)
    assert result == {replays_dir / 'a.zplay': '10'}
    assert default is None


def test_group_arg_loose_filename_match(tmp_path):
    tests, replays_dir = make_test_env(tmp_path, ['sub/deep.zplay'])
    # 'deep.zplay' doesn't exist at root, but loose match finds sub/deep.zplay
    result, _ = group_arg(['deep.zplay=5'], tests, replays_dir)
    assert result == {replays_dir / 'sub' / 'deep.zplay': '5'}


def test_group_arg_unknown_replay_raises(tmp_path):
    tests, replays_dir = make_test_env(tmp_path, ['a.zplay'])
    with pytest.raises(Exception, match='unknown test'):
        group_arg(['no_exist.zplay=10'], tests, replays_dir)


def test_group_arg_duplicate_raises(tmp_path):
    tests, replays_dir = make_test_env(tmp_path, ['a.zplay'])
    with pytest.raises(Exception):
        group_arg(['a.zplay=10', 'a.zplay=20'], tests, replays_dir)


def test_group_arg_duplicate_allow_concat(tmp_path):
    tests, replays_dir = make_test_env(tmp_path, ['a.zplay'])
    result, _ = group_arg(
        ['a.zplay=10', 'a.zplay=20'], tests, replays_dir, allow_concat=True
    )
    assert result == {replays_dir / 'a.zplay': '10 20'}


def test_group_arg_default_and_replay(tmp_path):
    tests, replays_dir = make_test_env(tmp_path, ['a.zplay', 'b.zplay'])
    result, default = group_arg(['99', 'a.zplay=10'], tests, replays_dir)
    assert default == '99'
    assert result == {replays_dir / 'a.zplay': '10'}


def test_group_arg_multiple_replays(tmp_path):
    tests, replays_dir = make_test_env(tmp_path, ['a.zplay', 'b.zplay'])
    result, default = group_arg(['3', 'a.zplay=10', 'b.zplay=20'], tests, replays_dir)
    assert default == '3'
    assert result == {
        replays_dir / 'a.zplay': '10',
        replays_dir / 'b.zplay': '20',
    }


# ---------------------------------------------------------------------------
# get_shards
# ---------------------------------------------------------------------------


def test_get_shards_even_split():
    replays = [make_replay(f'{i}.zplay', frames=100) for i in range(4)]
    durations = {r.name: 100.0 for r in replays}
    shards = get_shards(replays, durations, 2)
    assert len(shards) == 2
    assert len(shards[0]) == 2
    assert len(shards[1]) == 2


def test_get_shards_all_in_one():
    replays = [make_replay(f'{i}.zplay') for i in range(3)]
    durations = {r.name: 10.0 for r in replays}
    shards = get_shards(replays, durations, 1)
    assert len(shards) == 1
    assert len(shards[0]) == 3


def test_get_shards_covers_all_replays():
    replays = [make_replay(f'{i}.zplay', frames=i * 10 + 1) for i in range(6)]
    durations = {r.name: float(r.frames) for r in replays}
    shards = get_shards(replays, durations, 3)
    all_in_shards = [r for shard in shards for r in shard]
    assert set(r.name for r in all_in_shards) == set(r.name for r in replays)


def test_get_shards_balanced():
    # One heavy replay and many light ones — heavy should be alone in its shard.
    heavy = make_replay('heavy.zplay', frames=1000)
    lights = [make_replay(f'light{i}.zplay', frames=100) for i in range(4)]
    replays = [heavy] + lights
    durations = {r.name: float(r.frames) for r in replays}
    shards = get_shards(replays, durations, 2)
    shard_names = [set(r.name for r in s) for s in shards]
    assert {'heavy.zplay'} in shard_names


# ---------------------------------------------------------------------------
# estimate_fps
# ---------------------------------------------------------------------------


def test_estimate_fps_measured_or_median(monkeypatch):
    monkeypatch.setattr(
        replays_module, 'load_measured_fps', lambda: ({'a.zplay': 4000}, 2000)
    )
    monkeypatch.setattr(replays_module, 'estimate_divisor', 1)
    assert estimate_fps(make_replay('a.zplay')) == 4000
    assert estimate_fps(make_replay('never_measured.zplay')) == 2000


# ---------------------------------------------------------------------------
# estimate_eta
# ---------------------------------------------------------------------------


def make_result(name, frame, duration_ms, num_frames=None):
    return RunResult(
        name=name,
        directory='',
        path='',
        frame=frame,
        duration=duration_ms,
        fps=int(frame / duration_ms * 1000) if frame else None,
        num_frames=num_frames if num_frames is not None else frame,
    )


@pytest.fixture
def eta_fps(monkeypatch):
    monkeypatch.setattr(
        replays_module, 'load_measured_fps', lambda: ({'m.zplay': 1000}, 2000)
    )
    monkeypatch.setattr(replays_module, 'estimate_divisor', 1)


def eta(replays, results, active, pending, started=None, finished=None, now=0):
    return estimate_eta(
        {r.name: r for r in replays},
        results,
        active,
        pending,
        1,
        started or {},
        finished or {},
        now,
    )


def test_format_eta():
    assert format_eta(0.5) == 'ETA 5s'
    assert format_eta(21) == 'ETA 25s'
    assert format_eta(56) == 'ETA 1m'
    assert format_eta(60) == 'ETA 1m'
    assert format_eta(83) == 'ETA 1m20s'
    assert format_eta(119) == 'ETA 2m'
    assert format_eta(1000) == 'ETA 17m'


def test_eta_needs_enough_frames(eta_fps):
    a = make_replay('a.zplay', frames=100000)
    assert eta([a], [], [], [a]) == ''
    assert eta([a], [], [make_result('a.zplay', 4000, 1000, 100000)], []) == 'ETA ...'


def test_eta_respects_frame_cap(eta_fps):
    a = make_replay('a.zplay', frames=100000)
    a.frame_arg = 20000
    # 8000 frames left at 100 fps, not the 88000 left in the whole replay.
    active = [make_result('a.zplay', 12000, 120000, num_frames=100000)]
    assert eta([a], [], active, []) == 'ETA 1m20s | 100 fps'


def test_eta_unmeasured_replay_goes_by_its_quest(eta_fps):
    a = make_replay('a.zplay', frames=10000, qst='q1.qst')
    b = make_replay('b.zplay', frames=40000, qst='q2.qst')
    c = make_replay('c.zplay', frames=40000, qst='q2.qst')
    p = make_replay('p.zplay', frames=60000, qst='q1.qst')
    results = [
        make_result('a.zplay', 10000, 10000),
        make_result('b.zplay', 40000, 10000),
    ]
    active = [make_result('c.zplay', 40000, 10000)]
    times = {'a.zplay': 0, 'b.zplay': 0}
    finished = {'a.zplay': 10, 'b.zplay': 10}
    # q1 ran at 1000 fps, so 60s - not the 20s the run's overall speed would give.
    assert eta([a, b, c, p], results, active, [p], times, finished).startswith(
        'ETA 1m |'
    )


def test_eta_measured_replay_scaled_by_run_speed(eta_fps):
    x = make_replay('x.zplay', frames=20000, qst='q1.qst')
    y = make_replay('y.zplay', frames=20000, qst='q1.qst')
    m = make_replay('m.zplay', frames=100000, qst='q1.qst')
    # Replays have run twice as fast as estimated, so m runs at 2 * 1000 fps.
    results = [make_result('x.zplay', 20000, 5000)]
    active = [make_result('y.zplay', 20000, 5000)]
    out = eta([x, y, m], results, active, [m], {'x.zplay': 0}, {'x.zplay': 5})
    assert out.startswith('ETA 50s |')


def test_eta_measures_overhead(eta_fps):
    x = make_replay('x.zplay', frames=10000)
    y = make_replay('y.zplay', frames=10000)
    z = make_replay('z.zplay', frames=200000)
    results = [make_result('x.zplay', 10000, 5000)]
    active = [make_result('y.zplay', 10000, 5000)]
    # x took 8s for 5s of frames: 3s of overhead, on top of 100s for z's frames.
    out = eta([x, y, z], results, active, [z], {'x.zplay': 0}, {'x.zplay': 8})
    assert out.startswith('ETA 1m40s |')


def test_eta_starting_replay_counts_remaining_overhead(eta_fps):
    x = make_replay('x.zplay', frames=10000)
    z = make_replay('z.zplay', frames=200000)
    active = [make_result('x.zplay', 10000, 5000), make_result('z.zplay', None, None)]
    # z started 0.5s ago: 0.5s of the default 1s overhead left, then 100s of
    # frames.
    out = estimate_eta(
        {'x.zplay': x, 'z.zplay': z},
        [],
        active,
        [],
        2,
        {'z.zplay': 99.5},
        {},
        100,
    )
    assert out.startswith('ETA 1m40s |')


def test_measured_fps_file_is_valid():
    fps_by_name, default = replays_module.load_measured_fps()
    assert default > 0
    for name, fps in fps_by_name.items():
        assert name.endswith('.zplay'), name
        assert isinstance(fps, int) and fps > 0 and fps % 10 == 0, name

    fps_by_quest, default = replays_module.load_measured_quest_fps()
    assert default > 0
    for quest, fps in fps_by_quest.items():
        assert update_replay_fps.get_uploaded_quest(f'{quest}/a.zplay') == quest
        assert isinstance(fps, int) and fps > 0 and fps % 10 == 0, quest


def test_find_test_results_skips_uploads_baseline(tmp_path):
    with tarfile.open(tmp_path / 'replay_uploads_test_results.tar', 'w') as tar:
        for folder in (
            'replay_uploads_test_results',
            'replay_uploads_baseline/test_results',
        ):
            path = tmp_path / 'src' / folder / 'results.json'
            path.parent.mkdir(parents=True)
            path.write_text(json.dumps({'from': folder}))
            tar.add(path, f'{folder}/test_results.json')
    assert update_replay_fps.find_test_results(tmp_path) == [
        {'from': 'replay_uploads_test_results'}
    ]


def test_measure_fps():
    def run(name, frame, duration, success=True):
        return {'name': name, 'frame': frame, 'duration': duration, 'success': success}

    test_results = [
        {
            'runs': [
                [
                    run('a.zplay', 6000, 2000),
                    run('failed.zplay', 100, 5000, success=False),
                    run('retried.zplay', 100, 5000, success=False),
                    run('too_short.zplay', 60, 20),
                ],
                [run('retried.zplay', 9000, 3000)],
            ]
        },
        {'runs': [[run('b.zplay', 1000, 4000)]]},
    ]
    assert update_replay_fps.measure_fps(test_results) == {
        'a.zplay': 3000,
        'retried.zplay': 3000,
        'b.zplay': 250,
    }


def test_round_fps():
    assert [update_replay_fps.round_fps(fps) for fps in (3, 53, 1459, 3200)] == [
        10,
        50,
        1460,
        3200,
    ]


def test_measure_quest_fps():
    def run(name, frame, duration, success=True):
        return {'name': name, 'frame': frame, 'duration': duration, 'success': success}

    a, b = 'A' * 32, 'B' * 32
    test_results = [
        {
            'runs': [
                [
                    run(f'{a}/1-updated-main.zplay', 6000, 2000),
                    run(f'{a}/2-updated-main.zplay', 1000, 5000),
                    run(f'{b}/1-updated-main.zplay', 100, 5000, success=False),
                    run('suite.zplay', 8000, 2000),
                ]
            ]
        },
        # Another run of the same replay, on a slower runner.
        {'runs': [[run(f'{a}/1-updated-main.zplay', 6000, 3000)]]},
    ]
    assert update_replay_fps.measure_quest_fps(test_results) == {a: 1300}
    assert update_replay_fps.measure_fps(test_results) == {'suite.zplay': 4000}


# ---------------------------------------------------------------------------
# _is_known_failure_test
# ---------------------------------------------------------------------------


def test_is_known_failure_success_always_false():
    run = RunResult(name='anything.zplay', directory='', path='', success=True)
    assert _is_known_failure_test(run, 'x64') is False


def test_is_known_failure_unrecognized_failure():
    run = RunResult(
        name='some_other.zplay',
        directory='',
        path='',
        success=False,
        failing_frame=100,
    )
    assert not _is_known_failure_test(run, 'x64')


# ---------------------------------------------------------------------------
# ReplayTestResults deserialization
# ---------------------------------------------------------------------------


def test_replay_test_results_deserializes_dicts():
    raw = {
        'runs_on': 'ubuntu-22.04',
        'arch': 'x64',
        'ci': False,
        'workflow_run_id': None,
        'git_ref': None,
        'zc_version': '3.0.0',
        'time': '2026-01-01T00:00:00+00:00',
        'runs': [
            [
                {
                    'name': 'test.zplay',
                    'directory': '0/test',
                    'path': '/path/test.zplay',
                    'success': True,
                    'stopped': True,
                    'rng_desync': False,
                    'exit_code': 0,
                    'duration': None,
                    'fps': None,
                    'frame': None,
                    'num_frames': None,
                    'failing_frame': None,
                    'unexpected_gfx_frames': None,
                    'unexpected_gfx_segments': None,
                    'unexpected_gfx_segments_limited': None,
                    'exceptions': [],
                    'snapshots': None,
                }
            ]
        ],
    }
    results = ReplayTestResults(**raw)
    assert len(results.runs) == 1
    assert isinstance(results.runs[0][0], RunResult)
    assert results.runs[0][0].name == 'test.zplay'
    assert results.runs[0][0].success is True


def test_replay_test_results_strips_old_diff_field():
    raw = {
        'runs_on': 'ubuntu-22.04',
        'arch': 'x64',
        'ci': False,
        'workflow_run_id': None,
        'git_ref': None,
        'zc_version': '3.0.0',
        'time': '2026-01-01T00:00:00+00:00',
        'runs': [
            [
                {
                    'name': 'test.zplay',
                    'directory': '0/test',
                    'path': '',
                    'success': False,
                    'stopped': True,
                    'rng_desync': None,
                    'exit_code': None,
                    'duration': None,
                    'fps': None,
                    'frame': None,
                    'num_frames': None,
                    'failing_frame': None,
                    'unexpected_gfx_frames': None,
                    'unexpected_gfx_segments': None,
                    'unexpected_gfx_segments_limited': None,
                    'exceptions': [],
                    'snapshots': None,
                    'diff': 'old field that should be removed',
                }
            ]
        ],
    }
    results = ReplayTestResults(**raw)
    assert isinstance(results.runs[0][0], RunResult)


def test_replay_test_results_missing_path_defaults_empty():
    raw = {
        'runs_on': 'ubuntu-22.04',
        'arch': 'x64',
        'ci': False,
        'workflow_run_id': None,
        'git_ref': None,
        'zc_version': '3.0.0',
        'time': '2026-01-01T00:00:00+00:00',
        'runs': [
            [
                {
                    'name': 'test.zplay',
                    'directory': '0/test',
                    'success': False,
                    'stopped': True,
                    'rng_desync': None,
                    'exit_code': None,
                    'duration': None,
                    'fps': None,
                    'frame': None,
                    'num_frames': None,
                    'failing_frame': None,
                    'unexpected_gfx_frames': None,
                    'unexpected_gfx_segments': None,
                    'unexpected_gfx_segments_limited': None,
                    'exceptions': [],
                    'snapshots': None,
                }
            ]
        ],
    }
    results = ReplayTestResults(**raw)
    assert results.runs[0][0].path == ''


# ---------------------------------------------------------------------------
# make_replay_batches (seeded batching for --batch)
# ---------------------------------------------------------------------------


def _batch_replays(n: int, prefix='r') -> list[Replay]:
    return [make_replay(f'{prefix}{i}.zplay') for i in range(n)]


def _batch_names(batches):
    return [[r.name for r in g] for g in batches]


def test_make_replay_batches_is_deterministic_for_same_seed():
    replays = _batch_replays(20)
    a = make_replay_batches(replays, seed=42, batch_size=5)
    b = make_replay_batches(replays, seed=42, batch_size=5)
    assert _batch_names(a) == _batch_names(b)


def test_make_replay_batches_different_seed_changes_order():
    replays = _batch_replays(20)
    a = make_replay_batches(replays, seed=1, batch_size=5)
    b = make_replay_batches(replays, seed=2, batch_size=5)
    # Two distinct seeds producing an identical order over 20 replays is astronomically
    # unlikely; this guards against the seed being ignored.
    assert _batch_names(a) != _batch_names(b)


def test_make_replay_batches_respects_size_and_covers_all():
    replays = _batch_replays(23)
    batches = make_replay_batches(replays, seed=7, batch_size=5)
    assert all(len(g) <= 5 for g in batches)
    got = sorted(r.name for g in batches for r in g)
    assert got == sorted(r.name for r in replays)


def test_make_replay_batches_unique_basenames_per_batch():
    # Batched replays share an output dir and .result.txt files are keyed by filename, so
    # two replays with the same basename must never land in the same batch.
    replays = [
        make_replay('a/dup.zplay'),
        make_replay('b/dup.zplay'),
        make_replay('c/other.zplay'),
    ]
    batches = make_replay_batches(replays, seed=3, batch_size=8)
    for g in batches:
        basenames = [r.path.name for r in g]
        assert len(basenames) == len(set(basenames))


# ---------------------------------------------------------------------------
# -replay-batch engine integration (requires a build)
# ---------------------------------------------------------------------------

ASSERT_FAILED_EXIT_CODE = 120

# Small auto test replays (66 frames each) used as known-good batch members.
GOOD_REPLAYS = [
    'auto_init_scripts',
    'auto_bug_convert_rgb',
    'auto_bug_empty_constructor',
]


@pytest.fixture(scope='session')
def build_folder():
    try:
        build_folder = run_target.get_build_folder()
    except Exception as e:
        pytest.skip(f'no build available: {e}')
    # The tests below play auto test replays.
    auto_tests_qst.ensure(build_folder)
    return build_folder


def _write_batch_file(path: Path, entries):
    """entries: a path, or a (path, frame) tuple for a per-replay frame limit."""
    lines = []
    for entry in entries:
        if isinstance(entry, tuple):
            lines.append(f'{entry[0]} {entry[1]}')
        else:
            lines.append(str(entry))
    path.write_text('\n'.join(lines) + '\n')


def _run_batch(batch_file: Path, output_dir: Path, build_folder, extra=None):
    args = [
        '-replay-batch',
        str(batch_file),
        '-replay-output-dir',
        str(output_dir),
        '-headless',
        '-s',
        '-v0',
    ]
    if extra:
        args += extra
    # The timeout turns a regression that hangs the batch (e.g. a modal dialog) into a
    # failed test rather than a hung run.
    return run_target.run('zplayer', args, build_folder=build_folder, timeout=180)


def _batch_result(output_dir: Path, name: str):
    return parse_result_txt_file(output_dir / f'{name}.zplay.result.txt')


def _make_corrupt_copy(name: str, dst: Path) -> Path:
    """Copy an auto test replay, repoint its quest to an absolute path (so it loads from any
    directory) and append a bogus trailing step. The extra step makes the replay log longer
    than what the engine records, a deterministic assert failure."""
    lines = (auto_replays_dir / f'{name}.zplay').read_text().splitlines()
    out_lines = []
    last_frame = 0
    for line in lines:
        if line.startswith('M qst '):
            line = f'M qst {auto_tests_qst.QST_PATH}'
        out_lines.append(line)
        parts = line.split(' ')
        if (
            len(parts) > 1
            and parts[0] in 'CRKDUSVQXY'
            and parts[1].lstrip('-').isdigit()
        ):
            last_frame = max(last_frame, int(parts[1]))
    out_lines.append(f'C {last_frame + 1} bogus_step')
    dst.write_text('\n'.join(out_lines) + '\n')
    return dst


def test_batch_runs_all_replays_in_one_process(tmp_path, build_folder):
    out = tmp_path / 'out'
    out.mkdir()
    batch_file = tmp_path / 'list.txt'
    _write_batch_file(batch_file, [auto_replays_dir / f'{n}.zplay' for n in GOOD_REPLAYS])

    p = _run_batch(batch_file, out, build_folder)

    assert p.returncode == 0, p.stdout + p.stderr
    for name in GOOD_REPLAYS:
        result = _batch_result(out, name)
        assert result['stopped'], name
        assert result['success'], name


def test_batch_continues_and_reports_after_a_failure(tmp_path, build_folder):
    bad = _make_corrupt_copy('auto_bug_convert_rgb', tmp_path / 'bad.zplay')
    out = tmp_path / 'out'
    out.mkdir()
    batch_file = tmp_path / 'list.txt'
    _write_batch_file(
        batch_file,
        [
            auto_replays_dir / 'auto_init_scripts.zplay',
            bad,
            auto_replays_dir / 'auto_bug_empty_constructor.zplay',
        ],
    )

    p = _run_batch(batch_file, out, build_folder)

    # The batch had a failure, so it exits with the assert-failed code...
    assert p.returncode == ASSERT_FAILED_EXIT_CODE, p.stdout + p.stderr
    # ...but the replays before and after the bad one still ran and passed.
    assert _batch_result(out, 'auto_init_scripts')['success']
    assert _batch_result(out, 'auto_bug_empty_constructor')['success']
    assert _batch_result(out, 'bad')['success'] is False


def test_batch_skips_missing_replay_without_hanging(tmp_path, build_folder):
    out = tmp_path / 'out'
    out.mkdir()
    batch_file = tmp_path / 'list.txt'
    _write_batch_file(
        batch_file,
        [
            auto_replays_dir / 'auto_init_scripts.zplay',
            tmp_path / 'does_not_exist.zplay',
            auto_replays_dir / 'auto_bug_empty_constructor.zplay',
        ],
    )

    p = _run_batch(batch_file, out, build_folder)

    assert p.returncode == ASSERT_FAILED_EXIT_CODE, p.stdout + p.stderr
    # The missing entry produces no result file, but the others still ran.
    assert not (out / 'does_not_exist.zplay.result.txt').exists()
    assert _batch_result(out, 'auto_init_scripts')['success']
    assert _batch_result(out, 'auto_bug_empty_constructor')['success']


def test_batch_honors_per_replay_frame_limit(tmp_path, build_folder):
    out = tmp_path / 'out'
    out.mkdir()
    batch_file = tmp_path / 'list.txt'
    # auto_init_scripts is 66 frames; cap it at 20.
    _write_batch_file(batch_file, [(auto_replays_dir / 'auto_init_scripts.zplay', 20)])

    p = _run_batch(batch_file, out, build_folder)

    assert p.returncode == 0, p.stdout + p.stderr
    result = _batch_result(out, 'auto_init_scripts')
    assert result['success']
    assert result['frame'] <= 20


def test_read_log_tail(tmp_path):
    log = tmp_path / 'stderr.txt'
    log.write_bytes(b'1\n2\n3\n')
    assert read_log_tail(log, 3) == b'1\n2\n3\n'
    assert read_log_tail(log, 2) == b'[...]\n2\n3\n'
    # All of a crash backtrace, however long.
    log.write_bytes(b'1\n2\ncrashed: x\n#0\n#1\n')
    assert read_log_tail(log, 1) == b'[...]\ncrashed: x\n#0\n#1\n'
    assert read_log_tail(log, 4) == b'[...]\n2\ncrashed: x\n#0\n#1\n'
