"""The commands of ci.py for the uploaded replays (see scripts/replay_uploads.py)."""

import argparse
import json
import os
import re
import shlex
import shutil
import subprocess
import sys

from pathlib import Path

from ci_common import (
    CiContext,
    find_pr_comment,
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
from ci_test import extract_package


# A shard of the uploaded replays, by its job name (which ends "Replay uploads
# N/6"; their report job, "Replay uploads report", is not one).
def _is_replay_uploads_shard(job: dict) -> bool:
    return re.search(r'Replay uploads \d+/\d+$', job['name']) is not None


# The latest run of a branch that can be the compare baseline for the uploaded
# replays, and its build artifact. They must have passed there: their baselines
# are refreshed separately from the test suite's, so the run's overall
# conclusion says nothing about them.
def _find_baseline_run_for_replay_uploads(
    gh, repo_str, branch, workflow_file, artifact_name, before: str
):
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
        # listed here too. It runs no uploaded replays, and its build is not
        # ours to run.
        if (run.get('head_repository') or {}).get('full_name') != repo_str:
            return None

        if _replay_uploads_outcome(_get_run_jobs(gh, run)) != 'success':
            return None

        return next(
            (
                a
                for a in _get_run_artifacts(gh, run)
                if a['name'] == artifact_name and not a['expired']
            ),
            None,
        )

    return find_workflow_run(
        gh, repo_str, workflow_file, branch, accept, limit=40, status='completed'
    )


@command(
    "compare-replay-uploads",
    help="Re-run the failing uploaded replays of this job with a passing build of the base branch, for the compare report",
)
@argument("--runs-on", required=True)
@argument("--run-id", required=True, help="Current GitHub Run ID")
@argument("--test-results", default=str(tmp_dir / "replay_uploads_test_results"))
@argument(
    "--tested-ref",
    help="The commit that was tested, when it is not the run's own (a run of replay-uploads-fork.yml, which runs on the base branch)",
)
def compare_replay_uploads(ctx: CiContext, args):
    """Unlike the test suite's compare workflow, which has to dispatch a
    baseline run on the baseline commit, this runs in the failing job itself:
    the uploaded replays and their quests are already on disk, and the baseline
    build is the build artifact of the latest run of the base branch in which
    the uploaded replays passed. The failing replays are re-run with that build
    over the frames that differed, and both results go into the job's test
    results artifact, from which report-replay-uploads builds one compare report for
    every shard of the run.
    """
    import dataclasses

    sys.path.append(str(root_dir / 'tests'))
    sys.path.append(str(root_dir / 'scripts'))
    from github_helpers import _download_artifact
    from run_test_workflow import (
        find_baseline_branch_for_run,
        get_args_for_collect_baseline_from_test_results,
    )

    results_dir = Path(args.test_results).absolute()
    test_results_path = results_dir / 'test_results.json'
    if not test_results_path.exists():
        logger.error(f"No test results at {test_results_path}")
        sys.exit(1)

    # What this shard found, for the pull request comment (report-replay-uploads
    # gathers one of these from every shard; the quest titles are read here,
    # where the replays are on disk). Written now, so a failure of this step
    # still leaves the list of failing replays, and again with the baseline.
    summary_path = tmp_dir / 'replay_uploads_summary/summary.json'
    summary_path.parent.mkdir(parents=True, exist_ok=True)
    summary = {
        'failing': _summarize_failing_uploaded_replays(test_results_path),
        'baseline': None,
        'note': None,
    }

    def write_summary():
        summary_path.write_text(json.dumps(summary, indent=2), 'utf-8')

    write_summary()

    # The failing replays as paths, plus the frames to snapshot around each
    # failure. Raises when every failure was a crash or a stop without a frame:
    # nothing to compare then, which is not an error of this step.
    try:
        replay_args = get_args_for_collect_baseline_from_test_results(
            [test_results_path]
        )
    except Exception as e:
        logger.warning(f"Nothing to compare: {e}")
        summary['note'] = (
            'Nothing to compare: every failure was a crash or a stop without a frame.'
        )
        write_summary()
        return

    baseline_dir = tmp_dir / 'replay_uploads_baseline'
    if baseline_dir.exists():
        shutil.rmtree(baseline_dir)
    baseline_dir.mkdir(parents=True)

    gh = github_from_env()

    branch = find_baseline_branch_for_run(gh, ctx.repo, int(args.run_id))
    artifact_name = f'build-{args.runs_on}-{ctx.arch}-{ctx.compiler}-{ctx.config}'
    logger.info(f"Looking for a baseline build on {branch}: {artifact_name}")
    this_run = gh.get(f'repos/{ctx.repo}/actions/runs/{int(args.run_id)}')
    run, artifact = _find_baseline_run_for_replay_uploads(
        gh,
        ctx.repo,
        branch,
        'ci.yml',
        artifact_name,
        before=this_run['created_at'],
    )
    if not run:
        logger.warning(
            f"No recent CI run on {branch} passed the uploaded replays and still has {artifact_name}, so there is nothing to compare against."
        )
        summary['note'] = (
            f'No compare report: no recent run on {branch} passed the uploaded replays and still has its build.'
        )
        write_summary()
        return

    baseline_run_id = run['id']
    baseline_label = f"{branch} {run['head_sha'][:10]} (baseline)"
    logger.info(f"Baseline: run {run['id']}, {run['head_sha']}")

    artifact_dir = baseline_dir / 'artifact'
    logger.info(f"Downloading {artifact['name']}...")
    _download_artifact(gh, ctx.repo, artifact, artifact_dir)
    package = next(p for p in artifact_dir.iterdir() if p.name != 'build.tar.gz')

    baseline_ctx = dataclasses.replace(
        ctx, build_folder_base=baseline_dir / 'zc-extracted'
    )
    extract_package(
        baseline_ctx,
        argparse.Namespace(package=str(package), artifact_name=str(artifact_dir)),
    )
    baseline_bin = baseline_ctx.get_binary_dir()

    baseline_results = baseline_dir / 'test_results'
    cmd = [
        sys.executable,
        '-Xutf8',
        root_dir / 'tests/run_replay_tests.py',
        '--assert',
        f'--build_folder={baseline_bin}',
        f'--build_type={ctx.config}',
        f'--test_results_folder={baseline_results}',
        f'--root_replays_folder={tmp_dir / "replay_uploads"}',
        f'--ci={args.runs_on}_{ctx.arch}',
        '--no_report_on_failure',
        *replay_args,
    ]
    logger.info(f"Running: {shlex.join(str(c) for c in cmd)}")
    # A replay that also fails on the baseline build still gets its snapshots,
    # and the report shows it, so the exit code is not checked.
    subprocess.run(cmd)
    if not (baseline_results / 'test_results.json').exists():
        logger.error("The baseline run produced no test results")
        sys.exit(1)

    # Both runs happened on this runner, so tell them apart in the report.
    def relabel(path: Path, run_id, git_ref: str):
        test_results = json.loads(path.read_text('utf-8'))
        test_results['ci'] = True
        test_results['workflow_run_id'] = run_id
        test_results['git_ref'] = git_ref
        path.write_text(json.dumps(test_results, indent=2), 'utf-8')

    relabel(baseline_results / 'test_results.json', baseline_run_id, baseline_label)
    # A pull request's own ref is its merge commit (ex: 12/merge).
    current_ref = (
        (args.tested_ref or '')[:10]
        or os.environ.get('GITHUB_HEAD_REF')
        or os.environ.get('GITHUB_REF_NAME')
        or 'current'
    )
    relabel(test_results_path, args.run_id, f'{current_ref} (current)')

    summary['baseline'] = baseline_label
    write_summary()
    logger.info(
        f"Baseline results for the compare report: {baseline_results} ({baseline_label})"
    )


# The known good json's key for a local copy of an uploaded replay
# (.tmp/replay_uploads/<qst hash>/<id>-updated-main.zplay -> <qst hash>/<id>.zplay).
def _uploaded_replay_key(path: Path) -> str:
    parts = path.parts
    if 'replay_uploads' in parts:
        parts = parts[parts.index('replay_uploads') + 1 :]
    key = '/'.join(parts)
    return re.sub(r'-updated-[^./]+\.zplay$', '.zplay', key)


# How a replay failed, from its entry in a test results file.
def _describe_failure(run: dict) -> str:
    frame = run.get('failing_frame')
    if run.get('rng_desync'):
        return f'rng desync at frame {frame}'
    if frame is not None:
        return f'differs at frame {frame}'
    if run.get('exceptions'):
        # Ex: "failed w/ exit code 1", "timed out waiting for replay to start".
        return run['exceptions'][-1].splitlines()[0][:100]
    if run.get('stopped'):
        return 'stopped'
    return f'crashed (exit code {run.get("exit_code")})'


# The name of every quest in the quest database, by the hash of each of its qst
# files, which is what an uploaded replay's key starts with. From the copy of
# the database's manifest that scripts/replay_uploads.py leaves behind; empty
# without one.
def _quest_names_by_qst_hash() -> dict[str, str]:
    manifest_path = tmp_dir / 'database/manifest.json'
    if not manifest_path.exists():
        return {}
    names = {}
    for quest in json.loads(manifest_path.read_text('utf-8')).values():
        for release in quest.get('releases', []):
            for resource_hash in release.get('resourceHashes', []):
                names[resource_hash] = quest.get('name', '')
    return names


# One entry per replay that failed in the last run of a test results file: its
# key in the known good json, its quest's title (when the replay is on disk),
# and how it failed.
def _summarize_failing_uploaded_replays(test_results_path: Path) -> list[dict]:
    sys.path.append(str(root_dir / 'tests/lib'))
    import replay_helpers

    test_results = json.loads(test_results_path.read_text('utf-8'))
    quest_names = _quest_names_by_qst_hash()
    failing = []
    for run in test_results['runs'][-1]:
        if run['success']:
            continue
        path = Path(run['path'])
        key = _uploaded_replay_key(path)
        title = ''
        if path.exists():
            title = replay_helpers.read_replay_meta(path).get('qst_title', '')
        # Not every replay records its quest's title.
        title = title or quest_names.get(key.split('/')[0], '')
        failing.append(
            {
                'key': key,
                'title': title,
                'frame': run.get('failing_frame'),
                'how': _describe_failure(run),
            }
        )
    return failing


def _get_run_jobs(gh, run: dict) -> list[dict]:
    return list(gh.paginate(run['jobs_url'], list_item='jobs'))


def _get_run_artifacts(gh, run: dict) -> list[dict]:
    return list(gh.paginate(run['artifacts_url'], list_item='artifacts'))


# Identifies the one comment a pull request gets, which later runs edit rather
# than piling up a new comment per push.
REPLAY_REPORT_MARKER = '<!-- zc-replay-uploads-report -->'
# In the report comment, between what failed and how to accept it.
REPLAY_REPORT_ACCEPT_MARKER = '<!-- zc-replay-uploads-accept -->'
REPLAY_REPORT_HEADING = '## Replays (uploaded): '
REPLAY_REPORT_BEFORE_HEADING = '### Before: '
REPLAY_REPORT_REFRESHING = '**Refresh started:** '


# Whether a pull request's branch is in another repository (which may be gone).
def _is_from_fork(pr: dict, repo_str: str) -> bool:
    return (pr['head'].get('repo') or {}).get('full_name') != repo_str


# The open pull request of a branch of this repository, if it has one.
def _find_pr_for_branch(gh, repo_str: str, branch: str):
    owner = repo_str.split('/')[0]
    pulls = gh.get(f'repos/{repo_str}/pulls', head=f'{owner}:{branch}', state='open')
    return pulls[0] if pulls else None


# Where a workflow is run by hand, for the people who would rather not use gh.
def _workflow_page(repo_str: str, workflow_file: str) -> str:
    return f'https://github.com/{repo_str}/actions/workflows/{workflow_file}'


# The replay's file name. With the quest's hash in front the key is too wide
# for the table; the whole keys are listed under it.
def _replay_cell(entry: dict) -> str:
    return f"`{entry['key'].rpartition('/')[2]}`"


# A failure text or quest title as a markdown table cell. Either can come from a
# job that ran a fork's code, so nothing in it may act as markdown: no links,
# no mentions, no end of the cell.
def _table_cell(text) -> str:
    text = ' '.join(str(text).split())
    text = re.sub(r'([\\`*_{}\[\]()#+!|>~])', r'\\\1', text.replace('&', '&amp;'))
    # After the escaping, which would break these.
    return text.replace('<', '&lt;').replace('@', '&#64;')


# One compare report for every uploaded replay that failed in a CI run, from
# the shards' replay-uploads-* artifacts (downloaded one directory each, tars
# extracted): each holds the shard's own test results and the baseline build's
# (see compare-replay-uploads), which are sorted into one directory per side so
# that compare_replays.py shows each side as one run. Returns the report's URL
# on surge (None when it could not be published), its directory, and, when
# there is no report, why (None otherwise).
def _build_uploads_compare_report(artifacts_dir: Path, run_id) -> tuple:
    work = tmp_dir / 'replay_report/uploads_compare'
    if work.exists():
        shutil.rmtree(work)
    _sort_uploads_results_by_side(artifacts_dir, work)
    if not (work / 'baseline').exists():
        return None, None, 'No compare report.'

    report_dir = tmp_dir / 'replay_report/uploads_compare_report'
    if report_dir.exists():
        shutil.rmtree(report_dir)
    report_dir.mkdir(parents=True)
    try:
        run_python_cmd(
            [
                'tests/compare_replays.py',
                '--local',
                work / 'baseline',
                '--local',
                work / 'current',
                '--dest',
                report_dir,
            ]
        )
    except SystemExit:
        logger.error("Building the compare report failed")
        return (
            None,
            None,
            "No compare report: building it failed, see the Replay uploads report job's log.",
        )

    report_url = None
    if os.environ.get('SURGE_TOKEN'):
        domain = f"zc-replay-uploads-compare-{run_id}.surge.sh"
        try:
            run_cmd(f"npx surge@0.23.1 {report_dir} {domain}")
            report_url = f"https://{domain}"
        except SystemExit:
            # The workflow still attaches the report to the run as an artifact.
            logger.error("Deploying the report to surge failed")
    return report_url, report_dir, None


# Moves each shard's test results directories under work/<side>/<artifact name>.
def _sort_uploads_results_by_side(artifacts_dir: Path, work: Path):
    for results_path in list(
        artifacts_dir.glob('replay-uploads-*/**/test_results.json')
    ):
        side = (
            'baseline' if 'replay_uploads_baseline' in results_path.parts else 'current'
        )
        artifact_name = results_path.relative_to(artifacts_dir).parts[0]
        dest = work / side / artifact_name
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.move(results_path.parent, dest)


# The conclusions of a CI run's uploaded replay jobs (from _get_run_jobs),
# folded to one of: success (every job), failure (any job), none (no such job,
# or only skipped ones: the platforms that don't run the uploaded replays still
# list the job) or other (cancelled, ...).
def _replay_uploads_outcome(jobs) -> str:
    conclusions = [
        j['conclusion']
        for j in jobs
        if _is_replay_uploads_shard(j) and j['conclusion'] != 'skipped'
    ]
    if not conclusions:
        return 'none'
    if all(c == 'success' for c in conclusions):
        return 'success'
    if any(c == 'failure' for c in conclusions):
        return 'failure'
    return 'other'


@command(
    "report-replay-uploads",
    help="Build one compare report for the uploaded replays that failed in this CI run, and comment on the pull request with it",
)
@argument("--run-id", required=True, help="Current GitHub Run ID")
@argument(
    "--pr",
    type=int,
    default=0,
    help="The pull request to comment on (0: the pull request of the branch for a dispatched run, otherwise none, and the report only goes to the job summary)",
)
@argument(
    "--head-sha",
    help="The commit that was tested, when it is not the run's own (a run of replay-uploads-fork.yml, which runs on the base branch)",
)
@argument(
    "--comment-on-success",
    action="store_true",
    help="Comment when every replay passed even if the pull request has no comment yet",
)
@argument(
    "--artifacts",
    default=str(tmp_dir / "replay_report/artifacts"),
    help="Where the run's replay-uploads-* artifacts were downloaded, one directory each",
)
def report_replay_uploads(ctx: CiContext, args):
    """Runs once the jobs of a CI run are done. When uploaded replays failed,
    it builds one compare report from every shard's results and writes what
    failed, the report's link and how to accept the changes to the job summary
    and, for a pull request, to one comment on it. Later runs edit that
    comment, so a PR has at most one. What it found also goes to
    .tmp/replay_report/summary.json, for the refresh workflow.
    """
    sys.path.append(str(root_dir / 'scripts'))
    from github_helpers import extract_tars

    gh = github_from_env()
    run = gh.get(f'repos/{ctx.repo}/actions/runs/{int(args.run_id)}')
    head_sha = args.head_sha or run['head_sha']
    sha = head_sha[:10]
    if args.pr:
        pr = gh.get(f'repos/{ctx.repo}/pulls/{args.pr}')
    elif run['event'] == 'workflow_dispatch':
        # The run the refresh workflow starts after it pushes to a branch.
        pr = _find_pr_for_branch(gh, ctx.repo, run['head_branch'])
    else:
        pr = None
    # The run of a fork's pull request is not on a branch that can be refreshed.
    from_fork = bool(pr) and _is_from_fork(pr, ctx.repo)

    outcome = _replay_uploads_outcome(_get_run_jobs(gh, run))
    logger.info(f"Uploaded replays: {outcome}")
    if outcome != 'failure':
        if outcome == 'success' and pr:
            # Unless asked for, only an earlier failure's comment is worth
            # updating, and only when nothing was cancelled.
            body = f'{REPLAY_REPORT_HEADING}all pass on {sha}'
            before = _before_refresh_in_report_comment(
                find_pr_comment(gh, pr, REPLAY_REPORT_MARKER), head_sha
            )
            if before:
                body += f'\n\nIts baselines were re-recorded.\n\n{before}'
            upsert_pr_comment(
                gh, pr, REPLAY_REPORT_MARKER, body, create=args.comment_on_success
            )
        return

    artifacts_dir = Path(args.artifacts)
    if artifacts_dir.exists():
        extract_tars(artifacts_dir)
    summaries = [
        json.loads(p.read_text('utf-8'))
        for p in sorted(
            artifacts_dir.glob(
                'replay-uploads-*/**/replay_uploads_summary/summary.json'
            )
        )
    ]
    failing = sorted(
        (entry for s in summaries for entry in s['failing']), key=lambda f: f['key']
    )
    # The summaries can come from jobs that ran a fork's code, and the keys go
    # into the comment as code.
    for entry in failing:
        entry['key'] = re.sub(r'[^0-9A-Za-z/._-]', '?', str(entry['key']))
    report_url = report_dir = report_note = None
    if failing:
        report_url, report_dir, report_note = _build_uploads_compare_report(
            artifacts_dir, run['id']
        )

    lines = [f'{REPLAY_REPORT_HEADING}{len(failing)} failed on {sha}', '']
    if not failing:
        lines.append(
            f'The jobs failed before running any replay, so there is nothing to compare. See [the run]({run["html_url"]}).'
        )
    else:
        lines += ['| Replay | Quest | Failure |', '|---|---|---|']
        for entry in failing:
            lines.append(
                f"| {_replay_cell(entry)} | {_table_cell(entry['title'])} | {_table_cell(entry['how'])} |"
            )
        lines += ['', '<details><summary>Replay keys</summary>', '']
        lines += [f"- `{entry['key']}`" for entry in failing]
        lines += ['', '</details>', '']
        baselines = sorted({s['baseline'] for s in summaries if s['baseline']})
        if report_url:
            report = f'[Compare report]({report_url}).'
        elif report_dir:
            report = f'Compare report: attached to [the run]({run["html_url"]}) as the `replay-uploads-compare-report` artifact.'
        else:
            report = report_note
        if report_dir and baselines:
            report += f" Baseline: {', '.join(baselines)}. It shows the first differing frame of each replay, and the frames around it."
        lines.append(report)
        lines += sorted({s['note'] for s in summaries if s['note']})
        page = _workflow_page(ctx.repo, 'replay-uploads-refresh.yml')
        if from_fork:
            # Which also keeps a later push from being run unseen.
            inputs = f"-f pr={pr['number']} -f sha={head_sha} -f run-id={run['id']}"
            how = (
                f'A maintainer who has reviewed the code at {sha} starts it with the command below, '
                f'or with **Run workflow** on [its page]({page}), giving the same pull request, commit and run id. '
                f'It runs that code with the write key of the baselines bucket.'
            )
        else:
            inputs = f"--ref {run['head_branch']} -f run-id={run['id']}"
            how = (
                f'It commits the new pins to the branch. Start it with the command below, '
                f'or with **Run workflow** on [its page]({page}): choose the branch `{run["head_branch"]}` and give the run id `{run["id"]}`.'
            )
        lines += [
            '',
            REPLAY_REPORT_ACCEPT_MARKER,
            f'If every change is intended, re-record these baselines with the `Refresh uploaded replay baselines` workflow. {how}',
            '```',
            f'gh workflow run replay-uploads-refresh.yml --repo {ctx.repo} {inputs}',
            '```',
        ]

    body = '\n'.join(lines)
    logger.info(body)
    step_summary_path = os.environ.get('GITHUB_STEP_SUMMARY')
    if step_summary_path:
        with open(step_summary_path, 'a', encoding='utf-8') as f:
            f.write(body + '\n')
    if pr:
        upsert_pr_comment(gh, pr, REPLAY_REPORT_MARKER, body)

    summary_path = tmp_dir / 'replay_report/summary.json'
    summary_path.parent.mkdir(parents=True, exist_ok=True)
    summary_path.write_text(
        json.dumps({'run_id': run['id'], 'failing': failing}, indent=2),
        'utf-8',
    )


@command(
    "refresh-replay-uploads",
    help="Re-record the baselines of the known good uploaded replays with the build at --build-folder",
)
@argument(
    "--summary",
    help="Re-record only the replays that failed in a CI run: the summary.json of its replay-report artifact (default: every known good replay)",
)
@argument(
    "--out",
    default=str(tmp_dir / "replay_uploads_refresh/refresh.json"),
    help="Where to write the pins that changed, for apply-replay-uploads-refresh",
)
def refresh_replay_uploads(ctx: CiContext, args):
    """The first half of the refresh workflow. Re-records with
    scripts/replay_uploads.py --refresh_known_good, which uploads the new
    baselines to the bucket and rewrites the known good json in place, and
    writes the pins that changed to --out.

    This is the half that runs the branch's code, which for a fork's pull
    request is not ours. So it gets the bucket's write key and nothing else,
    and what it leaves is only data to apply-replay-uploads-refresh.
    """
    known_good_path = root_dir / 'scripts/replay_uploads_known_good_replays.json'
    cmd = [
        sys.executable,
        '-Xutf8',
        root_dir / 'scripts/replay_uploads.py',
        '--refresh_known_good',
        '--build_folder',
        ctx.get_binary_dir(),
    ]
    before = json.loads(known_good_path.read_text('utf-8'))
    run_script = True
    if args.summary:
        summary = json.loads(Path(args.summary).read_text('utf-8'))
        keys = sorted({entry['key'] for entry in summary['failing']})
        if not keys:
            logger.info(
                f"No uploaded replay failed in run {summary['run_id']}, nothing to refresh"
            )
            run_script = False
        for key in keys:
            cmd += ['--only', key]

    if run_script:
        logger.info(f"Running: {shlex.join(str(c) for c in cmd)}")
        if subprocess.run(cmd).returncode != 0:
            logger.error(
                "Re-recording failed: some replay no longer plays through, which is a bug to look into, not an intended change."
            )
            sys.exit(1)

    after = json.loads(known_good_path.read_text('utf-8'))
    moved = {k: after[k] for k in sorted(after) if after[k] != before.get(k)}
    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps({'moved': moved}, indent=2), 'utf-8')
    logger.info(f"{len(moved)} uploaded replay baselines changed")


# The pins that refresh-replay-uploads wrote. They can come from a job that ran
# a fork's code, so take nothing from the file but pins of the expected form.
def _read_moved_pins(path: Path) -> dict[str, dict]:
    moved = json.loads(path.read_text('utf-8'))['moved']
    for key, pin in moved.items():
        ok = (
            re.fullmatch(r'[0-9A-F]{32}/[0-9a-f-]{36}\.zplay', key)
            and isinstance(pin, dict)
            and set(pin) == {'length', 'frames', 'baseline'}
            and type(pin['length']) is int
            and type(pin['frames']) is int
            and isinstance(pin['baseline'], str)
            and re.fullmatch(r'[0-9a-f]{64}', pin['baseline'])
        )
        if not ok:
            logger.error(f"Not a known good replay pin: {key!r}")
            sys.exit(1)
    return moved


# What failed, with its compare report, from the pull request's report comment:
# everything between the heading's prefix and the instructions to accept. None
# if the comment is not about failures.
def _failures_in_report_comment(comment):
    body = (comment or {}).get('body') or ''
    start = f'{REPLAY_REPORT_MARKER}\n{REPLAY_REPORT_HEADING}'
    if not body.startswith(start) or REPLAY_REPORT_ACCEPT_MARKER not in body:
        return None
    return body[len(start) :].split(REPLAY_REPORT_ACCEPT_MARKER)[0].strip()


# The report comment's text with a line saying that a refresh was started,
# above the instructions to accept (and in place of an earlier refresh's line).
# None if the comment is not about failures.
def _with_refresh_started(body: str, run_url: str):
    head, marker, how = body.partition(REPLAY_REPORT_ACCEPT_MARKER + '\n')
    if not marker:
        return None
    if how.startswith(REPLAY_REPORT_REFRESHING):
        how = how.partition('\n\n')[2]
    note = f'{REPLAY_REPORT_REFRESHING}[this run]({run_url}) is re-recording them.'
    return f'{head}{marker}{note}\n\n{how}'


@command(
    "note-replay-uploads-refresh",
    help="Say in the pull request's report comment that a refresh of its uploaded replays was started",
)
@argument(
    "--branch",
    default=os.environ.get('GITHUB_REF_NAME'),
    help="The branch being refreshed (default: the one the workflow runs on)",
)
@argument(
    "--pr",
    type=int,
    default=0,
    help="The fork's pull request being refreshed for (0: the branch itself, whose pull request is looked up)",
)
@argument("--run-id", required=True, help="Current GitHub Run ID")
def note_replay_uploads_refresh(ctx: CiContext, args):
    """Runs as the refresh workflow begins: re-recording takes a while, and
    until it is done nothing else on the pull request shows that it is going.
    """
    gh = github_from_env()
    if args.pr:
        pr = gh.get(f'repos/{ctx.repo}/pulls/{args.pr}')
    else:
        pr = _find_pr_for_branch(gh, ctx.repo, args.branch) if args.branch else None
    comment = find_pr_comment(gh, pr, REPLAY_REPORT_MARKER) if pr else None
    run_url = f'https://github.com/{ctx.repo}/actions/runs/{int(args.run_id)}'
    body = _with_refresh_started(comment['body'], run_url) if comment else None
    if not body:
        logger.info("No report comment about failing uploaded replays to add to")
        return
    gh.request('PATCH', comment['url'], json={'body': body})


# The same, from the comment the refresh left when it committed `head_sha`:
# what failed before it, heading included. None for any other comment.
def _before_refresh_in_report_comment(comment, head_sha: str):
    body = (comment or {}).get('body') or ''
    start = f'{REPLAY_REPORT_MARKER}\n{REPLAY_REPORT_HEADING}re-recorded '
    note, heading, before = body.partition(f'\n\n{REPLAY_REPORT_BEFORE_HEADING}')
    if not note.startswith(start) or head_sha not in note or not before:
        return None
    return REPLAY_REPORT_BEFORE_HEADING + before


@command(
    "apply-replay-uploads-refresh",
    help="Commit the pins that refresh-replay-uploads re-recorded to the branch, or for a fork's pull request, say how to",
)
@argument(
    "--refresh",
    default=str(tmp_dir / "replay_uploads_refresh/refresh.json"),
    help="The pins that changed, from refresh-replay-uploads",
)
@argument(
    "--branch",
    default=os.environ.get('GITHUB_REF_NAME'),
    help="The branch to commit to (default: the one the workflow runs on)",
)
@argument(
    "--pr",
    type=int,
    default=0,
    help="The fork's pull request that was refreshed for (0: the branch itself, whose pull request is looked up)",
)
@argument("--run-id", required=True, help="Current GitHub Run ID")
def apply_replay_uploads_refresh(ctx: CiContext, args):
    """The second half of the refresh workflow, which has the token that can
    push and comment, and runs none of the code that was re-recorded with.

    Commits the changed pins to the branch and starts a CI run on it (a push by
    a workflow starts none). A fork's branch is not ours to push to: its pull
    request gets a comment with the command that fetches the refreshed json.
    Either way the pull request's report comment says what happened.
    """
    moved = _read_moved_pins(Path(args.refresh))
    what = f'{len(moved)} uploaded replay baseline{"s" if len(moved) != 1 else ""}'
    if not moved:
        logger.info("Every replay re-recorded to the same baseline, nothing to commit")
        return

    gh = github_from_env()
    if args.pr:
        pr = gh.get(f'repos/{ctx.repo}/pulls/{args.pr}')
    else:
        pr = _find_pr_for_branch(gh, ctx.repo, args.branch) if args.branch else None

    def comment(text: str):
        if not pr:
            return
        # Not worth failing a refresh that is already done.
        try:
            body = f'{REPLAY_REPORT_HEADING}re-recorded {what}\n\n{text}'
            before = _failures_in_report_comment(
                find_pr_comment(gh, pr, REPLAY_REPORT_MARKER)
            )
            if before:
                body += f'\n\n{REPLAY_REPORT_BEFORE_HEADING}{before}'
            upsert_pr_comment(gh, pr, REPLAY_REPORT_MARKER, body)
        except Exception as e:
            logger.warning(f"Could not update the pull request's comment: {e}")

    known_good_rel = 'scripts/replay_uploads_known_good_replays.json'
    if pr and _is_from_fork(pr, ctx.repo):
        comment(
            f'The new baselines are uploaded, but this pull request\'s branch is in a fork, so the pins that point at them are not committed. '
            f'On the branch, replace `{known_good_rel}` with the refreshed one, commit and push:\n'
            f'```\n'
            f'gh run download {int(args.run_id)} --repo {ctx.repo} --name replay-uploads-known-good --dir scripts\n'
            f'```\n'
            f'Then a maintainer checks them, once they have reviewed that commit, with the command below '
            f'or with **Run workflow** on [its page]({_workflow_page(ctx.repo, "replay-uploads-fork.yml")}):\n'
            f'```\n'
            f'gh workflow run replay-uploads-fork.yml --repo {ctx.repo} -f pr={pr["number"]} -f sha=<the new commit>\n'
            f'```'
        )
        logger.info(f"Refreshed {what}; the pull request's branch is in a fork")
        return

    branch = args.branch
    if not branch:
        logger.error("No branch to commit to (pass --branch)")
        sys.exit(1)

    # The checkout may not be the branch's head: a pull request's job runs on
    # its merge commit, and the branch may have moved since the workflow began.
    # So move to the head without touching the files, and bring only the pins
    # that changed into its copy of the json.
    known_good_path = root_dir / known_good_rel
    run_cmd(['git', 'fetch', '--depth=1', 'origin', f'refs/heads/{branch}'])
    run_cmd(['git', 'reset', '--quiet', 'FETCH_HEAD'])
    head_known_good = json.loads(
        subprocess.check_output(
            ['git', 'show', f'FETCH_HEAD:{known_good_rel}'], cwd=root_dir, text=True
        )
    )
    head_known_good.update(moved)
    known_good_path.write_text(
        json.dumps(dict(sorted(head_known_good.items())), indent=2)
    )

    message_path = tmp_dir / 'replay_uploads_refresh_commit.txt'
    message_path.write_text(
        '\n'.join(
            [
                f'test!: refresh {what}',
                '',
                "Re-recorded with this branch's build.",
                '',
                *moved,
            ]
        )
        + '\n',
        'utf-8',
    )
    run_cmd(['git', 'config', 'user.name', 'github-actions[bot]'])
    run_cmd(
        [
            'git',
            'config',
            'user.email',
            '41898282+github-actions[bot]@users.noreply.github.com',
        ]
    )
    run_cmd(['git', 'add', known_good_rel])
    if (
        subprocess.run(['git', 'diff', '--cached', '--quiet'], cwd=root_dir).returncode
        == 0
    ):
        logger.info(f"{branch} already has these pins, nothing to commit")
        return
    run_cmd(['git', 'commit', '-F', str(message_path)])
    run_cmd(['git', 'push', 'origin', f'HEAD:refs/heads/{branch}'])
    sha = subprocess.check_output(
        ['git', 'rev-parse', 'HEAD'], cwd=root_dir, text=True
    ).strip()
    logger.info(f"Refreshed {what}, committed on {branch} as {sha}")

    # Not worth failing a refresh that is already pushed.
    ci = 'and CI is running on it'
    try:
        gh.post(
            f'repos/{ctx.repo}/actions/workflows/ci.yml/dispatches', {'ref': branch}
        )
        logger.info(f"Started a CI run on {branch}")
    except Exception as e:
        logger.warning(f"Could not start a CI run on {branch}: {e}")
        ci = 'but starting a CI run on it failed'
    comment(f'Committed to `{branch}` as {sha}, {ci}.')
