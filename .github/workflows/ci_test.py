"""The commands of ci.py that test.yml, coverage.yml and compare.yml run."""

import argparse
import dataclasses
import json
import os
import re
import shlex
import shutil
import subprocess
import sys

from pathlib import Path

import discord

from ci_common import (
    CiContext,
    argument,
    command,
    github_from_env,
    logger,
    root_dir,
    run_cmd,
    run_python_cmd,
    tmp_dir,
    upsert_pr_comment,
)

# -----------------------------------------------------------------------------
# test.yml
# -----------------------------------------------------------------------------


@command("extract-package", help="Unpack build artifact for testing")
@argument("--package", required=True)
@argument("--artifact-name")
def extract_package(ctx: CiContext, args):
    logger.info(f"Extracting package for testing (Config: {ctx.config})...")

    if ctx.config == 'Coverage':
        logger.info("Extracting Coverage tarball...")
        (root_dir / "build").mkdir(exist_ok=True)
        run_cmd(f'tar -xvzf "{Path(args.artifact_name) / "build.tar.gz"}" -C build')
        shutil.copytree(
            root_dir / "build/tmp-src", root_dir / "src", dirs_exist_ok=True
        )

    extract_dir = ctx.build_folder_base
    extract_dir.mkdir(parents=True, exist_ok=True)
    package_path = Path(args.package)

    if ctx.is_windows:
        logger.info("Windows detected. Extracting via 7z.")
        run_cmd(['7z', 'x', package_path.absolute()], cwd=extract_dir)

    elif ctx.is_mac:
        logger.info("macOS detected. Mounting dmg and copying app contents.")
        run_cmd(f"hdiutil attach -mountpoint .tmp/zc-mounted '{package_path}'")
        shutil.copytree(
            ".tmp/zc-mounted/ZQuest Classic.app",
            extract_dir / "ZQuest Classic.app",
            dirs_exist_ok=True,
        )
        if Path(".tmp/zc-mounted/ZQuest Classic.app.dSYM").exists():
            shutil.copytree(
                ".tmp/zc-mounted/ZQuest Classic.app.dSYM",
                extract_dir / "ZQuest Classic.app.dSYM",
                dirs_exist_ok=True,
            )
        else:
            logger.warning("Missing ZQuest Classic.app.dSYM")
        run_cmd("hdiutil unmount .tmp/zc-mounted")

    elif ctx.is_linux:
        logger.info("Linux detected. Extracting tarball.")
        run_cmd(f'tar -xvzf "{package_path}" -C "{extract_dir}"')

    logger.info(f"Package ready. Target binary dir is: {ctx.get_binary_dir()}")


@command("replay-tests", help="Run ZC replay tests")
# Omitted when running locally (e.g. tests/test_ci.py).
@argument("--runs-on")
@argument("--run-id", default="local")
@argument("--shard")
@argument("--extra-args", default="")
@argument("--no-jit", action="store_true")
@argument("--no-optimize-zasm", action="store_true")
def replay_tests(ctx: CiContext, args):
    logger.info("Preparing to run replay tests...")

    binary_dir = ctx.get_binary_dir()
    test_results_dir = tmp_dir / f"test_results/{args.run_id}"
    if args.no_jit:
        test_results_dir = test_results_dir.with_name(f"{test_results_dir.name}-nojit")
    if args.no_optimize_zasm:
        test_results_dir = test_results_dir.with_name(
            f"{test_results_dir.name}-nooptimizezasm"
        )
    # A local run has no run id of its own, so it reuses a folder. Results left
    # by the last one would make run_replay_tests.py stop and ask about them.
    if args.run_id == "local" and test_results_dir.exists():
        shutil.rmtree(test_results_dir)
    test_results_dir.mkdir(parents=True, exist_ok=True)

    base_cmd = [
        'tests/run_replay_tests.py',
        f'--build_folder={binary_dir}',
        f'--build_type={ctx.config}',
        f'--test_results_folder={test_results_dir}',
        '--retries=1',
    ]
    if args.runs_on:
        base_cmd.append(f'--ci={args.runs_on}_{ctx.arch}')

    if args.shard:
        base_cmd.append(f"--shard={args.shard}")

    if args.no_jit:
        logger.info("Running some replays with JIT disabled.")
        base_cmd.extend(
            [
                "--filter=playground",
                "--filter=auto/",
                "--filter=keys.zplay",
                "--filter=yuurand_riviere.zplay",
                "--filter=crucible_quest_short",
                "--no-jit",
                "--no-headless",
            ]
        )

    if args.no_optimize_zasm:
        logger.info("Running some replays with the ZASM optimizer disabled.")
        base_cmd.extend(
            [
                "--filter=playground",
                "--filter=auto/",
                "--filter=keys.zplay",
                "--filter=yuurand_riviere.zplay",
                "--filter=crucible_quest_short",
                "--no-optimize-zasm",
            ]
        )

    if args.extra_args:
        logger.info(f"Applying extra arguments: {args.extra_args}")
        extra_args = shlex.split(args.extra_args)

        # Ignore any extra filter args if a fixed replay subset was selected.
        if args.no_jit or args.no_optimize_zasm:
            while "--filter" in extra_args:
                idx = extra_args.index("--filter")
                del extra_args[idx : idx + 2]

        base_cmd.extend(extra_args)

    run_python_cmd(base_cmd)


@command("unit-tests", help="Run Python unit test suite")
def unit_tests(ctx: CiContext, args):
    logger.info("Running Python unit test suite...")

    env = os.environ.copy()
    env['BUILD_FOLDER'] = str(ctx.get_binary_dir())
    # Tests that shell out to run_replay_tests.py need this to pick the right
    # timeouts and duration estimates (the build folder name alone doesn't
    # reveal the config in CI).
    env['BUILD_TYPE'] = ctx.config
    env['CXX'] = ctx.compiler
    # For tests that only some of CI's platforms run (see
    # skip_unless_ci_platform in tests/common.py).
    env['ZC_CI_ARCH'] = ctx.arch

    if ctx.config != 'Coverage':
        logger.info("Updating auto script tests...")
        run_python_cmd(
            "tests/update_auto_script_tests.py",
            env=env,
        )

    logger.info("Discovering and running unittests...")
    # With the durations of the slowest tests, to show where the time goes:
    # the runners differ a lot (the mac one takes several times longer than
    # the rest). Not as `-m unittest discover tests --durations 30`: some test
    # modules parse the command line themselves, and reject that.
    run_python_cmd(
        [
            "-c",
            "import unittest; unittest.main(module=None, argv=['unittest', 'discover', 'tests'], durations=30)",
        ],
        env=env,
    )

    logger.info("Running pytest unit tests...")
    run_python_cmd("-m pytest tests/test_replay_harness.py --durations=10", env=env)


# -----------------------------------------------------------------------------
# The compare baseline of a failing replay job
# -----------------------------------------------------------------------------
#
# A job whose replays fail re-runs them itself with the baseline branch's build
# of its own platform, which is a CI artifact, over the frames that differed.
# Those results leave the job as an artifact beside its own, and the compare
# report is built from the two. Both the test suite's replays and the uploaded
# ones (ci_replay_uploads.py) do this.


def get_run_jobs(gh, run: dict) -> list[dict]:
    return list(gh.paginate(run['jobs_url'], list_item='jobs'))


def get_run_artifacts(gh, run: dict) -> list[dict]:
    return list(gh.paginate(run['artifacts_url'], list_item='artifacts'))


# Whether a job of a CI run is a shard of the test suite's replays on a
# platform. Ex: "test (ubuntu-22.04, x64, clang, 4, RelWithDebInfo) / Replays 1/4".
def is_replays_job_of(job: dict, runs_on: str, arch: str, compiler: str) -> bool:
    platform = ', '.join(re.escape(part) for part in (runs_on, arch, compiler))
    return (
        re.match(rf'test \({platform}[,)]', job['name']) is not None
        and re.search(r'/ Replays \d+/\d+$', job['name']) is not None
    )


# The latest CI run of a branch that can be a compare baseline, and its build
# artifact. `passed` says whether a run passed the replays in question: the
# run's overall conclusion is not asked for, since one platform's failure says
# nothing about another's replays. The build artifact is the one whose name
# starts with `artifact_prefix`.
def find_baseline_build(gh, repo_str, branch, artifact_prefix, before: str, passed):
    sys.path.append(str(root_dir / 'tests'))
    from run_test_workflow import find_workflow_run

    # The run's build artifact, if the run can be the baseline.
    def accept(run: dict):
        # Only runs that had finished when this one began (`before`, a
        # timestamp as the API gives them, which compare as text). Otherwise
        # the shards of one run, which start minutes apart, could each pick a
        # different baseline as newer runs of the branch finish.
        if run['updated_at'] > before:
            return None

        # A pull request from a fork whose branch has this branch's name is
        # listed here too, and its build is not ours to run.
        if (run.get('head_repository') or {}).get('full_name') != repo_str:
            return None

        if not passed(gh, run):
            return None

        return next(
            (
                a
                for a in get_run_artifacts(gh, run)
                if a['name'].startswith(artifact_prefix) and not a['expired']
            ),
            None,
        )

    return find_workflow_run(
        gh, repo_str, 'ci.yml', branch, accept, limit=40, status='completed'
    )


# One test results file of a failing job to collect baseline results for, into
# `baseline_results_dir`. `extra_args` are the flags its replays ran with that
# the baseline has to run with too.
@dataclasses.dataclass
class BaselinePass:
    test_results_path: Path
    baseline_results_dir: Path
    extra_args: list[str] = dataclasses.field(default_factory=list)


# Re-runs the replays that failed in `passes` with the baseline branch's build
# for this platform, over the frames that differed. Returns what the baseline
# is, for people to read, and None; or None and why there is none.
#
# `passed` chooses the baseline run (see find_baseline_build), and `what` names
# the replays it is about. `root_replays_folder` is where the replays are, when
# they are not the test suite's.
def collect_baseline_results(
    ctx: CiContext,
    passes: list[BaselinePass],
    runs_on: str,
    run_id,
    passed,
    what: str,
    root_replays_folder: Path = None,
) -> tuple:
    sys.path.append(str(root_dir / 'tests'))
    sys.path.append(str(root_dir / 'scripts'))
    from github_helpers import _download_artifact
    from run_test_workflow import (
        find_baseline_branch_for_run,
        get_args_for_collect_baseline_from_test_results,
    )

    # The failing replays, plus the frames to snapshot around each failure.
    # Raises when every failure was a crash or a stop without a frame.
    to_run = []
    for p in passes:
        try:
            replay_args = get_args_for_collect_baseline_from_test_results(
                [p.test_results_path], test_suite_only=root_replays_folder is None
            )
        except Exception as e:
            logger.info(f"{p.test_results_path}: nothing to compare: {e}")
            continue
        to_run.append((p, replay_args))
    if not to_run:
        return (
            None,
            'Nothing to compare: every failure was a crash or a stop without a frame.',
        )

    gh = github_from_env()
    branch = find_baseline_branch_for_run(gh, ctx.repo, int(run_id))
    # Whatever config that run built with: a run of the Test workflow started by
    # hand does not build with the config CI does.
    artifact_name = f'build-{runs_on}-{ctx.arch}-{ctx.compiler}-'
    logger.info(f"Looking for a baseline build on {branch}: {artifact_name}*")
    this_run = gh.get(f'repos/{ctx.repo}/actions/runs/{int(run_id)}')
    run, artifact = find_baseline_build(
        gh,
        ctx.repo,
        branch,
        artifact_name,
        before=this_run['created_at'],
        passed=passed,
    )
    if not run:
        logger.warning(
            f"No recent CI run on {branch} passed {what} and still has a {artifact_name}* build, so there is nothing to compare against."
        )
        return (
            None,
            f'No compare report: no recent run on {branch} passed {what} and still has its build.',
        )

    baseline_label = f"{branch} {run['head_sha'][:10]} (baseline)"
    logger.info(f"Baseline: run {run['id']}, {run['head_sha']}")

    build_dir = tmp_dir / 'replay_baseline_build'
    if build_dir.exists():
        shutil.rmtree(build_dir)
    artifact_dir = build_dir / 'artifact'
    logger.info(f"Downloading {artifact['name']}...")
    _download_artifact(gh, ctx.repo, artifact, artifact_dir)
    package = next(p for p in artifact_dir.iterdir() if p.name != 'build.tar.gz')

    baseline_ctx = dataclasses.replace(ctx, build_folder_base=build_dir / 'zc-extracted')
    extract_package(
        baseline_ctx,
        argparse.Namespace(package=str(package), artifact_name=str(artifact_dir)),
    )

    collected = False
    for p, replay_args in to_run:
        if p.baseline_results_dir.exists():
            shutil.rmtree(p.baseline_results_dir)
        cmd = [
            sys.executable,
            '-Xutf8',
            root_dir / 'tests/run_replay_tests.py',
            '--assert',
            f'--build_folder={baseline_ctx.get_binary_dir()}',
            f'--build_type={ctx.config}',
            f'--test_results_folder={p.baseline_results_dir}',
            f'--ci={runs_on}_{ctx.arch}',
            '--no_report_on_failure',
            # The auto tests quest this job generated (see tests/lib/auto_tests_qst.py),
            # not one compiled by the baseline build: the report compares how the
            # builds play the same replays of the same quests. With a baseline branch
            # that still has auto tests in playground.qst, this is still right: only its
            # build is used, and the replays and quests are this branch's.
            '--reuse_auto_tests_qst',
            *p.extra_args,
        ]
        if root_replays_folder:
            cmd.append(f'--root_replays_folder={root_replays_folder}')
        cmd += replay_args
        logger.info(f"Running: {shlex.join(str(c) for c in cmd)}")
        # A replay that also fails on the baseline build still gets its
        # snapshots, and the report shows it, so the exit code is not checked.
        subprocess.run(cmd)
        results_path = p.baseline_results_dir / 'test_results.json'
        if not results_path.exists():
            logger.error(f"The baseline run produced no test results for {p.test_results_path}")
            continue
        # Both runs happened in this job, so tell them apart in the report.
        relabel_test_results(results_path, run['id'], baseline_label)
        collected = True

    if not collected:
        logger.error("The baseline run produced no test results")
        sys.exit(1)
    return baseline_label, None


# Sets which workflow run and commit a test results file says it is from.
def relabel_test_results(path: Path, run_id, git_ref: str):
    test_results = json.loads(path.read_text('utf-8'))
    test_results['ci'] = True
    test_results['workflow_run_id'] = run_id
    test_results['git_ref'] = git_ref
    path.write_text(json.dumps(test_results, indent=2), 'utf-8')


@command(
    "collect-replay-baseline",
    help="Re-run the failing replays of this job with a passing build of the base branch, for the compare report",
)
@argument("--runs-on", required=True)
@argument("--run-id", required=True, help="Current GitHub Run ID")
@argument(
    "--test-results",
    default=str(tmp_dir / "test_results"),
    help="Where the job's replay steps left their results, one directory each",
)
@argument("--out", default=str(tmp_dir / "test_results_baseline"))
def collect_replay_baseline(ctx: CiContext, args):
    """Runs in a Replays job after a replay step failed. The baseline is the
    latest CI run of the base branch in which this platform's replays passed.
    Its results go to --out, a directory per replay step as in --test-results,
    and leave the job as its replay-baselines-* artifact, from which the
    compare workflow builds the report.
    """
    passes = []
    for path in sorted(Path(args.test_results).absolute().glob('*/test_results.json')):
        # The steps that run a few replays without the JIT or the ZASM
        # optimizer (see replay_tests).
        name = path.parent.name
        extra_args = []
        if '-nojit' in name:
            extra_args.append('--no-jit')
        if '-nooptimizezasm' in name:
            extra_args.append('--no-optimize-zasm')
        passes.append(BaselinePass(path, Path(args.out).absolute() / name, extra_args))

    # A run that passed outright needs no look at its jobs.
    def passed(gh, run: dict) -> bool:
        if run['conclusion'] == 'success':
            return True
        jobs = [
            j
            for j in get_run_jobs(gh, run)
            if is_replays_job_of(j, args.runs_on, ctx.arch, ctx.compiler)
        ]
        return bool(jobs) and all(j['conclusion'] == 'success' for j in jobs)

    label, note = collect_baseline_results(
        ctx, passes, args.runs_on, args.run_id, passed, 'the replays'
    )
    logger.info(f"Baseline: {label}" if label else note)


# -----------------------------------------------------------------------------
# coverage.yml
# -----------------------------------------------------------------------------


@command("coverage", help="Generate coverage report")
def coverage(ctx: CiContext, args):
    logger.info("Generating coverage report...")
    env = os.environ.copy()
    env['GCOV'] = "llvm-cov-14 gcov"
    run_cmd("bash tests/generate_coverage_report.sh", env=env)


# -----------------------------------------------------------------------------
# compare.yml
# -----------------------------------------------------------------------------


# Says in every test results file under `directory` whether it is a baseline's,
# which is how compare_replays.py knows the two sides apart: `is_baseline` is
# asked with the file's path. This goes by where the results came from rather
# than by what they say: they may be from a job that ran a fork's code.
def mark_baseline_test_results(directory: Path, is_baseline):
    for path in directory.rglob('test_results.json'):
        test_results = json.loads(path.read_text('utf-8'))
        test_results['is_baseline'] = is_baseline(path)
        path.write_text(json.dumps(test_results), 'utf-8')


# Builds a compare report in `report_dir` from the test results under
# `results_dirs` (see mark_baseline_test_results), and publishes it to
# `domain` on surge when there is a token for that. Returns whether the report
# was built, and its URL if it was published; the workflows also attach the
# report to the run, for when it was not.
def build_compare_report(results_dirs: list[Path], report_dir: Path, domain: str):
    if report_dir.exists():
        shutil.rmtree(report_dir)
    report_dir.mkdir(parents=True)
    cmd = [root_dir / 'tests/compare_replays.py', '--dest', report_dir]
    for results_dir in results_dirs:
        cmd += ['--local', results_dir]
    try:
        run_python_cmd(cmd)
    except SystemExit:
        logger.error("Building the compare report failed")
        return False, None

    if not os.environ.get('SURGE_TOKEN'):
        return True, None
    try:
        run_cmd(f"npx surge@0.23.1 {report_dir} {domain}")
    except SystemExit:
        logger.error("Deploying the report to surge failed")
        return True, None
    return True, f"https://{domain}"


# Identifies the comment a pull request gets about the test suite's replays.
# The uploaded replays have one of their own (see ci_replay_uploads.py).
REPLAY_SUITE_REPORT_MARKER = '<!-- zc-replay-suite-report -->'


# Writes the pull request's comment about the test suite's replays, for the
# CI run `run_id`. `make_body` gets that run. Does nothing for a run that was
# not for a pull request, or whose pull request has moved on to another commit
# (that commit's run will write the comment). A run started by hand on a pull
# request's branch counts: the uploaded replays' refresh starts one after it
# pushes.
def _comment_on_replay_suite(ctx: CiContext, run_id, make_body, create: bool = True):
    sys.path.append(str(root_dir / 'tests'))
    from run_test_workflow import find_pulls_for_run

    gh = github_from_env()
    run = gh.get(f'repos/{ctx.repo}/actions/runs/{int(run_id)}')
    if run['event'] not in ('pull_request', 'workflow_dispatch'):
        return
    pulls = find_pulls_for_run(gh, ctx.repo, run)
    if not pulls:
        logger.info("No pull request found for the run, not commenting")
        return
    # The ones listed on a run are abridged.
    pr = gh.get(f'repos/{ctx.repo}/pulls/{pulls[0]["number"]}')
    if pr['head']['sha'] != run['head_sha']:
        logger.info(
            f"#{pr['number']} has moved on from the run's commit, not commenting"
        )
        return
    upsert_pr_comment(gh, pr, REPLAY_SUITE_REPORT_MARKER, make_body(run), create=create)


# How many of the test suite's replays failed, going by the test results of
# every shard and platform under `results_dir`.
def _count_failing_replays(results_dir: Path) -> int:
    failing = set()
    for path in results_dir.rglob('test_results.json'):
        test_results = json.loads(path.read_text('utf-8'))
        for run in test_results['runs'][-1]:
            if not run['success']:
                failing.add(run['name'])
    return len(failing)


@command(
    "compare-replays-passed",
    help="After a CI run that passed: update the pull request's comment about failing replays, if it has one",
)
@argument("--run-id", required=True, help="The CI run's ID")
def compare_replays_passed(ctx: CiContext, args):
    _comment_on_replay_suite(
        ctx,
        args.run_id,
        lambda run: f"## Replays (test suite): all pass on {run['head_sha'][:10]}",
        create=False,
    )


@command(
    "compare-replays",
    help="Compare replays, notify Discord and comment on the pull request",
)
@argument("--run-id", required=True, help="Current GitHub Run ID")
@argument("--ref-name", default="unknown", help="Branch name for discord thread")
@argument("--actor", default="unknown", help="GitHub Actor for discord notification")
def compare_replays(ctx: CiContext, args):
    """Runs in the compare workflow, for a CI run that failed. The run's
    replays-* artifacts are the results of the Replays jobs that failed, and
    its replay-baselines-* artifacts what the same jobs got from the base
    branch's build (see collect-replay-baseline).
    """
    logger.info("Starting replay comparison process...")
    sys.path.append(str(root_dir / 'scripts'))
    from github_helpers import _download_artifact, extract_tars

    discord_webhook = os.environ.get("REPLAY_FAILURE_DISCORD_WEBHOOK")
    gh = github_from_env()

    results_dir = root_dir / "test-results"
    baselines_dir = root_dir / "test-results-baseline"
    logger.info(f"Fetching artifacts for current run: {args.run_id}")
    artifacts = list(
        gh.paginate(
            f'repos/{ctx.repo}/actions/runs/{int(args.run_id)}/artifacts',
            list_item='artifacts',
        )
    )
    for prefix, dest in [('replays-', results_dir), ('replay-baselines-', baselines_dir)]:
        dest.mkdir(exist_ok=True)
        for artifact in artifacts:
            if artifact['name'].startswith(prefix):
                logger.info(f"Downloading {artifact['name']}...")
                _download_artifact(gh, ctx.repo, artifact, dest / artifact['name'])
        extract_tars(dest)

    # The run failed for some other reason (a build, a unit test, or only the
    # uploaded replays, which the run's own Replay uploads report job covers).
    if not any(results_dir.rglob('test_results.json')):
        logger.info("No test suite replay failed in this run, nothing to compare")
        return
    num_failing = _count_failing_replays(results_dir)
    has_baseline = any(baselines_dir.rglob('test_results.json'))

    report_dir = root_dir / "tests/compare-report"
    domain = f"zc-replay-compare-{args.run_id}.surge.sh"
    # Without one the report has just the frames that failed. That is a run
    # whose branch has no baseline step (a pull request from before there was
    # one), or whose jobs found no build of the base branch to run.
    if has_baseline:
        against = "against the base branch's latest build that passed, on each platform"
    else:
        logger.warning("The run's jobs collected no baseline")
        against = 'without a baseline: the failing jobs found none to compare against'
    mark_baseline_test_results(baselines_dir, lambda _: True)
    mark_baseline_test_results(results_dir, lambda _: False)
    results_dirs = [baselines_dir, results_dir] if has_baseline else [results_dir]
    built, report_url = build_compare_report(results_dirs, report_dir, domain)
    if not built:
        sys.exit(1)

    # Comment on the pull request. Not worth failing over: the report exists,
    # and Discord gets it either way.
    def comment_body(run: dict) -> str:
        if report_url:
            report = f'[Compare report]({report_url})'
        else:
            report = (
                'The compare report is the `report` artifact of the compare workflow'
            )
        return (
            f"## Replays (test suite): {num_failing} failed on {run['head_sha'][:10]}\n\n"
            f"{report}, {against}. "
            f"[CI run]({run['html_url']})."
        )

    try:
        _comment_on_replay_suite(ctx, args.run_id, comment_body)
    except Exception as e:
        logger.warning(f"Could not comment on the pull request: {e}")

    # Notify via Discord
    if discord_webhook:
        try:
            webhook = discord.SyncWebhook.from_url(discord_webhook)
            webhook.send(
                f"Report: {report_url or 'No deployment (missing SURGE_TOKEN)'}\nCI: https://github.com/{ctx.repo}/actions/runs/{args.run_id}\nActor: {args.actor}",
                thread_name=f"Replay tests failed for {args.ref_name}",
                wait=True,
            )
        except ImportError:
            logger.error("The 'discord' python package is missing.")
