# Runs test workflow and downloads replay test artifacts.
# Supports directly defining a test workflow run; and using
# test_results.json files to run just failures from run_replay_tests.py.

import argparse
import json
import os
import re
import shlex
import subprocess

from argparse import ArgumentTypeError
from pathlib import Path
from time import sleep

import intervaltree

from replays import ReplayTestResults

script_dir = Path(os.path.dirname(os.path.realpath(__file__)))
root_dir = script_dir.parent

os.sys.path.append(str((root_dir / 'scripts').absolute()))
from github_helpers import GitHub, GitHubError, extract_tars, get_gha_artifacts


def arg_path(path):
    if os.path.exists(path):
        return Path(path)
    else:
        raise ArgumentTypeError(f'{path} is not a valid path')


def set_action_output(output_name, value):
    if 'GITHUB_OUTPUT' in os.environ:
        with open(os.environ['GITHUB_OUTPUT'], 'a') as f:
            print('{0}={1}'.format(output_name, value), file=f)


# Branches that have their own CI history, and so can serve as a baseline for
# their own failures. Everything else (feature branches, PRs) is measured
# against the branch it targets.
def is_baseline_branch(branch: str) -> bool:
    return branch == 'main' or branch.startswith('releases/')


# The branch whose passing CI runs should serve as the baseline for a failing
# CI run: a PR uses its base branch, a push to main or a release branch is its
# own baseline, and anything else falls back to main.
def find_baseline_branch_for_run(gh: GitHub, repo_str: str, run_id: int) -> str:
    run = get_workflow_run(gh, repo_str, run_id)

    # Checked before the branch name: a PR from a fork's main or release branch
    # has that as its head branch, regardless of what the PR targets.
    if run['event'] in ('pull_request', 'pull_request_target'):
        for pull in find_pulls_for_run(gh, repo_str, run):
            if is_baseline_branch(pull['base']['ref']):
                return pull['base']['ref']
    elif is_baseline_branch(run['head_branch']):
        return run['head_branch']

    print(
        f'no baseline branch found for run {run_id} ({run["head_branch"]}), using main'
    )
    return 'main'


# The PRs a pull_request workflow run was for, best match first.
def find_pulls_for_run(gh: GitHub, repo_str: str, run: dict) -> list:
    # Same-repo PRs are listed on the run.
    pulls = run['pull_requests']
    if pulls:
        return pulls

    # PRs from forks are not, and GitHub doesn't associate a fork's commits
    # with the PRs they belong to either. So find them by the fork's owner and
    # branch name.
    if not run['head_repository']:
        return []
    head = f'{run["head_repository"]["owner"]["login"]}:{run["head_branch"]}'
    try:
        pulls = list(gh.paginate(f'repos/{repo_str}/pulls', state='all', head=head))
    except GitHubError as e:
        print(f'could not look up PRs for {head}: {e}')
        return []

    # A fork's branch name may have been reused for several PRs over time.
    # Prefer the one whose head is this exact commit, then any open one.
    pulls.sort(
        key=lambda p: (p['head']['sha'] != run['head_sha'], p['state'] != 'open')
    )
    return pulls


# For local use: the current branch, if it is one that can serve as a baseline.
def default_baseline_branch() -> str:
    try:
        branch = subprocess.check_output(
            ['git', 'rev-parse', '--abbrev-ref', 'HEAD'], cwd=root_dir, text=True
        ).strip()
    except (subprocess.CalledProcessError, FileNotFoundError):
        return 'main'
    return branch if is_baseline_branch(branch) else 'main'


def get_workflow_run(gh: GitHub, repo_str: str, run_id: int):
    return gh.get(f'repos/{repo_str}/actions/runs/{run_id}')


# Newest first. `params` are more filters of the API's (ex: status='completed').
def get_workflow_runs(gh: GitHub, repo_str: str, workflow: str, branch: str, **params):
    return gh.paginate(
        f'repos/{repo_str}/actions/workflows/{workflow}/runs',
        list_item='workflow_runs',
        branch=branch,
        **params,
    )


# Looks through a branch's runs of a workflow, newest first, for the first one
# that `accept` returns something for. Returns that run and what `accept`
# returned, or (None, None). `limit` bounds how many runs are looked at.
def find_workflow_run(
    gh: GitHub, repo_str: str, workflow: str, branch: str, accept, limit=None, **params
):
    runs = get_workflow_runs(gh, repo_str, workflow, branch, **params)
    for i, run in enumerate(runs):
        if limit is not None and i >= limit:
            break
        result = accept(run)
        if result:
            return run, result
    return None, None


def find_baseline(gh: GitHub, repo_str: str, branch: str = 'main'):
    def is_passing_workflow_run(r: dict):
        if r['conclusion'] == 'success':
            return True

        jobs = gh.paginate(r['jobs_url'], list_item='jobs')

        # The uploaded-replay jobs are advisory: their baselines are refreshed
        # separately from the test suite's, so a failure there says nothing
        # about whether this run's suite results can serve as a baseline (that
        # covers their report job too). A skipped job failed nothing.
        def is_ignored_job(name: str) -> bool:
            return name in ('web', 'compare') or 'Replay uploads' in name

        if all(
            job['conclusion'] in ('success', 'skipped')
            for job in jobs
            if not is_ignored_job(job['name'])
        ):
            return True

        return False

    most_recent_ok, _ = find_workflow_run(
        gh, repo_str, 'ci.yml', branch, is_passing_workflow_run
    )
    if not most_recent_ok:
        raise Exception(
            f'could not find recent successful workflow run on {branch} to use as baseline'
        )

    return create_compare_git_ref(
        gh, repo_str, most_recent_ok['head_sha'], fallback_branch=branch
    )


def create_compare_git_ref(
    gh: GitHub, repo_str: str, sha: str, fallback_branch: str = 'main'
):
    # GitHub currently does not support dispatching a workflow run for a specific commit (even if it is on the main branch...)
    # But! It can do refs. So let's make a dummy branch. ugh.
    # See:
    # - https://docs.github.com/en/rest/actions/workflows?apiVersion=2022-11-28#create-a-workflow-dispatch-event
    # - https://github.com/benc-uk/workflow-dispatch/issues/15
    print(f'\nusing baseline sha: {sha}')
    dummy_branch = f'compare-baseline-{sha[:8]}'
    ref = f'refs/heads/{dummy_branch}'
    try:
        gh.post(f'repos/{repo_str}/git/refs', {'ref': ref, 'sha': sha})
    except GitHubError as e:
        # This error happens when running from fork, since lack write permissions.
        if e.data.get('message') == 'Resource not accessible by integration':
            print(e)
            print(f'assuming baseline is head of {fallback_branch} branch ...')
            return fallback_branch
        if e.data.get('message') != 'Reference already exists':
            raise e

    return dummy_branch


def start_test_workflow_run(
    gh: GitHub,
    repo_str: str,
    branch: str,
    runs_on: str,
    arch: str,
    compiler: str,
    extra_args: list[str],
):
    existing_run_ids = [
        w['id'] for w in get_workflow_runs(gh, repo_str, 'test.yml', branch)
    ]
    inputs = {
        'runs-on': runs_on,
        'arch': arch,
        'compiler': compiler,
        # ci.py splits this back up with shlex.
        'extra-args': shlex.join(extra_args),
    }
    print(f'starting run with inputs: {inputs}')
    for key, value in inputs.items():
        print(f'{key}: {value}')

    try:
        gh.post(
            f'repos/{repo_str}/actions/workflows/test.yml/dispatches',
            {'ref': branch, 'inputs': inputs},
        )
    except GitHubError as e:
        print(f'failed to start workflow run: {e}')
        return

    while True:
        for w in get_workflow_runs(gh, repo_str, 'test.yml', branch):
            # TODO this is just a good guess. should do https://stackoverflow.com/a/69500478/2788187
            if w['id'] not in existing_run_ids:
                print(f'run started: {w["id"]}')
                return w['id']

        print('waiting for run to start')
        sleep(5)


def poll_workflow_run(gh: GitHub, repo_str: str, run_id: int):
    retries_left = 2
    while True:
        w = get_workflow_run(gh, repo_str, run_id)
        if w['conclusion'] == None:
            print('waiting for run to finish')
            sleep(20)
            continue

        print(f'[{run_id}] run finished: {w["conclusion"]}')

        if w['conclusion'] != 'success':
            if retries_left == 0:
                raise Exception('failed to run workflow too many times')

            print('re-running workflow')
            retries_left -= 1
            gh.post(f'repos/{repo_str}/actions/runs/{run_id}/rerun')
            # The run keeps its old conclusion for a moment after the rerun is
            # requested, which would otherwise count as another failure.
            while get_workflow_run(gh, repo_str, run_id)['status'] == 'completed':
                sleep(5)

            continue

        break


# True if `name` has the form of a test suite replay's name: a relative path
# to a .zplay file with forward slashes, such as "classic_1st/ganon.zplay".
# That is enough for the test runner to read it as nothing but a replay under
# tests/replays.
#
# Whether the file exists isn't checked, because the failing run and its
# baseline may be on a branch that lays out tests/replays differently than this
# checkout.
def is_test_suite_replay_name(name) -> bool:
    if not isinstance(name, str) or not name.endswith('.zplay'):
        return False
    if name.startswith('-') or '\\' in name:
        return False
    if any(ord(c) < 32 or ord(c) == 127 for c in name):
        return False
    # Rules out absolute paths too, which start with an empty part.
    return all(part not in ('', '.', '..') for part in name.split('/'))


# Returns a list of args to give to `run_replay_tests.py`, to collect snapshots of the failing replay
# tests provided by `test_results_paths`
#
# With `test_suite_only`, failing replays whose name isn't that of a test suite
# replay are skipped. Use it when the args are for a CI run, which can only run
# those, and when the test results may come from a pull request.
def get_args_for_collect_baseline_from_test_results(
    test_results_paths: list[Path],
    test_suite_only: bool = False,
) -> list[str]:
    failing_segments_by_replay = {}
    name_to_path = {}
    for path in test_results_paths:
        test_results_json = json.loads(path.read_text('utf-8'))
        test_results = ReplayTestResults(**test_results_json)

        for run in test_results.runs[-1]:
            if run.success:
                continue

            if run.failing_frame == None:
                print(f'{path}: no failing_frame for {run.name!r}, skipping (it probably crashed)')
                continue

            if test_suite_only and not is_test_suite_replay_name(run.name):
                print(f'warning: {path}: {run.name!r} is not a test suite replay, skipping')
                continue

            # Capture the very first frame (this covers non-gfx failures).
            # ...and all unexpected gfx segments (but, the limited variant).
            segments = [[run.failing_frame, run.failing_frame]]
            segments.extend(run.unexpected_gfx_segments_limited or [])
            try:
                segments = [[int(start), int(end)] for start, end in segments]
            except (TypeError, ValueError):
                print(f'warning: {path}: bad frame numbers for {run.name!r}, skipping')
                continue

            name_to_path[run.name] = run.path
            failing_segments_by_replay.setdefault(run.name, []).extend(segments)

    args = []
    last_args = []
    for replay_name, failing_segments in failing_segments_by_replay.items():
        # Replays from the test suite are referred to by name, so they resolve
        # on whatever checkout runs them (the baseline branch may organize
        # tests/replays differently than the checkout this runs on). Replays
        # from elsewhere (e.g. uploaded replays) are passed as paths.
        replay_path = Path(name_to_path[replay_name])
        if test_suite_only or is_test_suite_replay(replay_path, replay_name):
            args.append(f'--filter={replay_name}')
        else:
            last_args.append(name_to_path[replay_name])
        ranges = []
        for start, end in failing_segments:
            # Add some context around these snapshot ranges.
            ranges.append([max(0, start - 60), end + 60])
        tree = intervaltree.IntervalTree.from_tuples(ranges)
        tree.merge_overlaps(strict=False)
        intervals_str = ' '.join(f'{i.begin}-{i.end}' for i in tree.items())
        args.append(f'--snapshot={replay_name}={intervals_str}')
        max_frame = max([segment[1] for segment in ranges])
        args.append(f'--frame={replay_name}={max_frame}')

    # run_replay_tests.py runs only the positional replays when any are given,
    # so the two kinds can't be combined in one invocation.
    if args and last_args and any(a.startswith('--filter=') for a in args):
        raise Exception(
            'cannot collect a baseline for test suite replays and other replays at the same time'
        )
    args.extend(last_args)

    if not args:
        raise Exception('all failing replays were invalid')

    return args


# A replay run's name is its path relative to the replays folder it was found
# in. For the test suite, that folder is tests/replays.
def is_test_suite_replay(replay_path: Path, replay_name: str) -> bool:
    pattern = rf'(^|/)tests/replays/{re.escape(Path(replay_name).as_posix())}$'
    return re.search(pattern, replay_path.as_posix()) is not None


# Collect all the test failures described by the provided test_results.json
# files, and dispatch and wait for a workflow run to finish using a baseline
# branch.
# Returns the workflow run id, after job finishes.
def collect_baseline_from_test_results(
    gh: GitHub, repo: str, baseline_branch: str, test_results_paths: list[Path]
) -> int:
    extra_args = get_args_for_collect_baseline_from_test_results(
        test_results_paths, test_suite_only=True
    )
    if not baseline_branch:
        baseline_branch = find_baseline(gh, repo, default_baseline_branch())

    # For baseline purposes, only need to run on a single platform.
    run_id = start_test_workflow_run(
        gh, repo, baseline_branch, 'ubuntu-22.04', 'x64', 'clang', extra_args
    )
    poll_workflow_run(gh, repo, run_id)
    print('run finished')
    return run_id


def collect_baseline_from_failing_workflow_run(
    gh: GitHub, repo: str, baseline_branch: str, run_id: int
):
    workflow_run_dir = get_gha_artifacts(gh, repo, run_id)
    test_results_paths = list(workflow_run_dir.rglob('test_results.json'))
    return collect_baseline_from_test_results(
        gh, repo, baseline_branch, test_results_paths
    )


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--repo', default='ZQuestClassic/ZQuestClassic')
    parser.add_argument('--token', default=os.environ.get('GITHUB_TOKEN'))

    # Specify workflow parameters.
    parser.add_argument('--commit')
    parser.add_argument('--runs_on', default='ubuntu-22.04')
    parser.add_argument('--arch', default='x64')
    parser.add_argument('--compiler')
    parser.add_argument('--extra_args', default='')

    # Automatically start multiple workflow runs based on test failures.
    parser.add_argument('--test_results', type=arg_path)
    parser.add_argument('--failing_workflow_run', type=int)

    # Which branch's passing CI runs to pick the baseline commit from. Defaults
    # to the branch of --baseline_for_run (a CI run id), then
    # --failing_workflow_run, then the current branch if it is main or a
    # release branch, then main.
    parser.add_argument('--baseline_branch')
    parser.add_argument('--baseline_for_run', type=int)

    args = parser.parse_args()
    if not args.token:
        parser.error('a token is required: set GITHUB_TOKEN or pass --token')
    gh = GitHub(args.token)

    if args.test_results is not None and args.failing_workflow_run is not None:
        raise ArgumentTypeError(
            'can only choose one of --test_results or --failing_workflow_run'
        )

    # This could be a commit sha or a branch.
    if args.commit:
        if len(args.commit) == 40:
            branch = create_compare_git_ref(gh, args.repo, args.commit)
        else:
            branch = args.commit
    else:
        if args.baseline_branch:
            baseline_branch = args.baseline_branch
        elif args.baseline_for_run or args.failing_workflow_run:
            baseline_branch = find_baseline_branch_for_run(
                gh, args.repo, args.baseline_for_run or args.failing_workflow_run
            )
        else:
            baseline_branch = default_baseline_branch()
        print(f'baseline branch: {baseline_branch}')
        branch = find_baseline(gh, args.repo, baseline_branch)

    if args.test_results:
        test_results_paths = []
        if args.test_results.is_dir():
            extract_tars(args.test_results)
            test_results_paths = list(args.test_results.rglob('test_results.json'))
        else:
            test_results_paths = [args.test_results]
        baseline_run_id = collect_baseline_from_test_results(
            gh, args.repo, branch, test_results_paths
        )
        set_action_output('baseline_run_id', baseline_run_id)
    elif args.failing_workflow_run:
        baseline_run_id = collect_baseline_from_failing_workflow_run(
            gh, args.repo, branch, args.failing_workflow_run
        )
        set_action_output('baseline_run_id', baseline_run_id)
    else:
        extra_args = []
        if args.extra_args:
            extra_args = shlex.split(args.extra_args)

        if args.compiler:
            compiler = args.compiler
        elif args.runs_on.startswith('windows'):
            compiler = 'msvc'
        elif args.runs_on.startswith('mac'):
            compiler = 'clang'
        elif args.runs_on.startswith('ubuntu'):
            compiler = 'clang'

        run_id = start_test_workflow_run(
            gh, args.repo, branch, args.runs_on, args.arch, compiler, extra_args
        )
        poll_workflow_run(gh, args.repo, run_id)
