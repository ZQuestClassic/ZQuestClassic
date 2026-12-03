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
    argument,
    command,
    logger,
    root_dir,
    run_cmd,
    run_python_cmd,
    tmp_dir,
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
        # listed here too. Its uploaded replay jobs pass without running a
        # replay (a fork has no key), and its build is not ours to run.
        if (run.get('head_repository') or {}).get('full_name') != repo_str:
            return None

        # The platforms that don't run the uploaded replays still list the job,
        # skipped.
        uploads_jobs = [
            job
            for job in _get_run_jobs(gh, run)
            if _is_replay_uploads_shard(job) and job['conclusion'] != 'skipped'
        ]
        if not uploads_jobs or any(
            job['conclusion'] != 'success' for job in uploads_jobs
        ):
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
@argument("--shard", default="", help="Names this shard's summary (ex: 2/6)")
@argument("--test-results", default=str(tmp_dir / "replay_uploads_test_results"))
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
    shard_slug = re.sub(r'[^0-9]+', '-', args.shard).strip('-') or 'x'
    summary_dir = tmp_dir / 'replay_uploads_summary'
    summary_dir.mkdir(parents=True, exist_ok=True)
    summary = {
        'shard': args.shard,
        'run_id': args.run_id,
        'failing': _summarize_failing_uploaded_replays(test_results_path),
        'baseline': None,
        'note': None,
    }

    def write_summary():
        (summary_dir / f'shard-{shard_slug}.json').write_text(
            json.dumps(summary, indent=2), 'utf-8'
        )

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

    gh = _github_from_env()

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
    current_ref = (
        os.environ.get('GITHUB_REF_NAME') or os.environ.get('GITHUB_REF') or 'current'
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


# The GitHub API client (scripts/github_helpers.py). Its results are the parsed
# JSON of the REST API: workflow runs, jobs, artifacts and pull requests are
# dicts here.
def _github_from_env():
    sys.path.append(str(root_dir / 'scripts'))
    from github_helpers import GitHub

    token = os.environ.get('GITHUB_TOKEN')
    if not token:
        logger.error("GITHUB_TOKEN environment variable is required.")
        sys.exit(1)
    return GitHub(token)


def _get_run_jobs(gh, run: dict) -> list[dict]:
    return list(gh.paginate(run['jobs_url'], list_item='jobs'))


def _get_run_artifacts(gh, run: dict) -> list[dict]:
    return list(gh.paginate(run['artifacts_url'], list_item='artifacts'))


# Identifies the one comment a pull request gets, which later runs edit rather
# than piling up a new comment per push.
REPLAY_REPORT_MARKER = '<!-- zc-replay-uploads-report -->'


def _upsert_pr_comment(gh, pr: dict, marker: str, body: str, create: bool = True):
    body = f'{marker}\n{body}'
    # A pull request's comments are its issue's.
    comments_url = pr['comments_url']
    for comment in gh.paginate(comments_url):
        # Only a comment of ours: anyone can write one that starts with the
        # marker, and the token cannot edit theirs.
        is_ours = (comment.get('user') or {}).get('type') == 'Bot'
        if is_ours and comment['body'] and comment['body'].startswith(marker):
            return gh.request('PATCH', comment['url'], json={'body': body}).json()
    if create:
        return gh.post(comments_url, {'body': body}).json()
    return None


def _replay_cell(entry: dict) -> str:
    qst_hash, _, name = entry['key'].partition('/')
    return f'`{qst_hash[:8]}…/{name[:8]}…`'


# A failure text or quest title as a markdown table cell: a | would end it.
def _table_cell(text) -> str:
    return str(text).replace('|', '\\|')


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
    surge_token = os.environ.get('SURGE_TOKEN')
    if surge_token:
        domain = f"zc-replay-uploads-compare-{run_id}.surge.sh"
        env = os.environ.copy()
        env['SURGE_TOKEN'] = surge_token
        try:
            run_cmd(f"npx surge@0.23.1 {report_dir} {domain}", env=env)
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
    help="The pull request to comment on (0: none, the report only goes to the job summary)",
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

    gh = _github_from_env()
    run = gh.get(f'repos/{ctx.repo}/actions/runs/{int(args.run_id)}')
    sha = run['head_sha'][:10]
    pr = gh.get(f'repos/{ctx.repo}/pulls/{args.pr}') if args.pr else None

    outcome = _replay_uploads_outcome(_get_run_jobs(gh, run))
    logger.info(f"Uploaded replays: {outcome}")
    if outcome != 'failure':
        if outcome == 'success' and pr:
            # Only an earlier failure's comment is worth updating, and only
            # when nothing was cancelled.
            _upsert_pr_comment(
                gh,
                pr,
                REPLAY_REPORT_MARKER,
                f'## Uploaded replays: all pass on {sha}\n\n'
                f'An earlier commit failed some of them (see this comment\'s edit history).',
                create=False,
            )
        return

    artifacts_dir = Path(args.artifacts)
    if artifacts_dir.exists():
        extract_tars(artifacts_dir)
    summaries = [
        json.loads(p.read_text('utf-8'))
        for p in sorted(
            artifacts_dir.glob('replay-uploads-*/**/replay_uploads_summary/*.json')
        )
    ]
    failing = sorted(
        (entry for s in summaries for entry in s['failing']), key=lambda f: f['key']
    )
    report_url = report_dir = report_note = None
    if failing:
        report_url, report_dir, report_note = _build_uploads_compare_report(
            artifacts_dir, run['id']
        )

    lines = [f'## Uploaded replays: {len(failing)} failed on {sha}', '']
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
        lines += [
            '',
            'If every change is intended, re-record these baselines with the `Refresh uploaded replay baselines` workflow, '
            'which commits the new pins to the branch it runs on:',
            '```',
            f"gh workflow run replay-uploads-refresh.yml --ref {run['head_branch']} -f run-id={run['id']}",
            '```',
        ]

    body = '\n'.join(lines)
    logger.info(body)
    step_summary_path = os.environ.get('GITHUB_STEP_SUMMARY')
    if step_summary_path:
        with open(step_summary_path, 'a', encoding='utf-8') as f:
            f.write(body + '\n')
    if pr:
        _upsert_pr_comment(gh, pr, REPLAY_REPORT_MARKER, body)

    summary_path = tmp_dir / 'replay_report/summary.json'
    summary_path.parent.mkdir(parents=True, exist_ok=True)
    summary_path.write_text(
        json.dumps(
            {'run_id': run['id'], 'failing': failing, 'report_url': report_url},
            indent=2,
        ),
        'utf-8',
    )


@command(
    "refresh-replay-uploads",
    help="Re-record the baselines of the known good uploaded replays with the build at --build-folder, and commit the new pins",
)
@argument(
    "--summary",
    help="Re-record only the replays that failed in a CI run: the summary.json of its replay-report artifact (default: every known good replay)",
)
@argument(
    "--no-commit", action="store_true", help="Leave the refreshed json uncommitted"
)
def refresh_replay_uploads(ctx: CiContext, args):
    """Run by the refresh workflow, on the branch to commit to. Re-records with
    scripts/replay_uploads.py --refresh_known_good, which uploads the new
    baselines to the bucket and rewrites the known good json; that json is then
    committed and pushed to the branch.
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
    if args.summary:
        summary = json.loads(Path(args.summary).read_text('utf-8'))
        keys = sorted({entry['key'] for entry in summary['failing']})
        # The summary comes from another run's artifact: take from it only the
        # names of replays this branch knows.
        unknown = [key for key in keys if key not in before]
        if unknown:
            logger.error(f"Not known good replays on this branch: {unknown}")
            sys.exit(1)
        if not keys:
            logger.info(
                f"No uploaded replay failed in run {summary['run_id']}, nothing to refresh"
            )
            return
        for key in keys:
            cmd += ['--only', key]

    logger.info(f"Running: {shlex.join(str(c) for c in cmd)}")
    if subprocess.run(cmd).returncode != 0:
        logger.error(
            "Re-recording failed: some replay no longer plays through, which is a bug to look into, not an intended change."
        )
        sys.exit(1)

    after = json.loads(known_good_path.read_text('utf-8'))
    moved = sorted(k for k in after if after[k] != before.get(k))
    if not moved:
        logger.info("Every replay re-recorded to the same baseline, nothing to commit")
        return
    what = f'{len(moved)} uploaded replay baseline{"s" if len(moved) != 1 else ""}'
    if args.no_commit:
        logger.info(f"Refreshed {what}, left uncommitted")
        return

    branch = os.environ.get('GITHUB_REF_NAME')
    if not branch:
        logger.error("No branch to commit to (GITHUB_REF_NAME is not set)")
        sys.exit(1)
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
    run_cmd(['git', 'add', str(known_good_path)])
    run_cmd(['git', 'commit', '-F', str(message_path)])
    run_cmd(['git', 'push', 'origin', f'HEAD:refs/heads/{branch}'])
    logger.info(f"Refreshed {what}, committed on {branch}")
