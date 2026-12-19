"""The commands of ci.py for the uploaded replays (see scripts/replay_uploads.py)."""

import json
import os
import re
import shlex
import subprocess
import sys
import urllib.request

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
    tmp_dir,
    upsert_pr_comment,
)
sys.path.append(str(root_dir / 'scripts'))
import replay_uploads_coverage

from ci_test import (
    BaselinePass,
    build_compare_report,
    collect_baseline_results,
    get_run_jobs,
    mark_baseline_test_results,
    relabel_test_results,
)


KNOWN_GOOD_REL = 'scripts/replay_uploads_known_good_replays.json'


# A shard of the uploaded replays, by its job name (which ends "Replay uploads
# N/M"; their report job, "Replay uploads report", is not one).
def _is_replay_uploads_shard(job: dict) -> bool:
    return re.search(r'Replay uploads \d+/\d+$', job['name']) is not None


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
    """The baseline is the latest run of the base branch in which the uploaded
    replays passed (see collect_baseline_results in ci_test.py). Both results
    go into the job's test results artifact, from which report-replay-uploads
    builds one compare report for every shard of the run.
    """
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

    # Their baselines are refreshed separately from the test suite's, so the
    # baseline run must have passed them, whatever its overall conclusion.
    def passed(gh, run: dict) -> bool:
        return _replay_uploads_outcome(get_run_jobs(gh, run)) == 'success'

    baseline_results = tmp_dir / 'replay_uploads_baseline/test_results'
    summary['baseline'], summary['note'] = collect_baseline_results(
        ctx,
        [BaselinePass(test_results_path, baseline_results)],
        args.runs_on,
        args.run_id,
        passed,
        'the uploaded replays',
        root_replays_folder=tmp_dir / 'replay_uploads',
    )
    write_summary()
    if not summary['baseline']:
        return

    # A pull request's own ref is its merge commit (ex: 12/merge).
    current_ref = (
        (args.tested_ref or '')[:10]
        or os.environ.get('GITHUB_HEAD_REF')
        or os.environ.get('GITHUB_REF_NAME')
        or 'current'
    )
    relabel_test_results(test_results_path, args.run_id, f'{current_ref} (current)')
    logger.info(
        f"Baseline results for the compare report: {baseline_results} ({summary['baseline']})"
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


# Identifies the one comment a pull request gets, which later runs edit rather
# than piling up a new comment per push.
REPLAY_REPORT_MARKER = '<!-- zc-replay-uploads-report -->'
# In the report comment, between what failed and how to accept it.
REPLAY_REPORT_ACCEPT_MARKER = '<!-- zc-replay-uploads-accept -->'
REPLAY_REPORT_HEADING = '## Replays (uploaded): '
REPLAY_REPORT_BEFORE_HEADING = '### Before: '
REPLAY_REPORT_REFRESHING = '**Refresh started:** '
# In a passing run's comment, once a refresh's commit has passed.
REPLAY_REPORT_RERECORDED = 'Baselines were re-recorded in '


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
# (see compare-replay-uploads). Returns the report's URL on surge (None when
# it could not be published), its directory, and, when there is no report, why
# (None otherwise).
def _build_uploads_compare_report(artifacts_dir: Path, run_id) -> tuple:
    def is_baseline(test_results_path: Path) -> bool:
        return 'replay_uploads_baseline' in test_results_path.parts

    results_paths = list(artifacts_dir.rglob('test_results.json'))
    if not any(is_baseline(path) for path in results_paths):
        return None, None, 'No compare report.'
    mark_baseline_test_results(artifacts_dir, is_baseline)

    report_dir = tmp_dir / 'replay_report/uploads_compare_report'
    built, report_url = build_compare_report(
        [artifacts_dir], report_dir, f"zc-replay-uploads-compare-{run_id}.surge.sh"
    )
    if not built:
        return (
            None,
            None,
            "No compare report: building it failed, see the Replay uploads report job's log.",
        )
    return report_url, report_dir, None


# The conclusions of a CI run's uploaded replay jobs (from get_run_jobs),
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

    outcome = _replay_uploads_outcome(get_run_jobs(gh, run))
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
                body += f'\n\n{before}'
            upsert_pr_comment(
                gh, pr, REPLAY_REPORT_MARKER, body, create=args.comment_on_success
            )
        return

    artifacts_dir = Path(args.artifacts)
    if artifacts_dir.exists():
        extract_tars(artifacts_dir)
    summaries = [
        json.loads(p.read_text('utf-8'))
        # Anywhere under it: several artifacts are downloaded to a directory
        # each, but a single one (only one shard failed) straight into it.
        for p in sorted(artifacts_dir.rglob('replay_uploads_summary/summary.json'))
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
    known_good_path = root_dir / KNOWN_GOOD_REL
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
    return _check_pins(json.loads(path.read_text('utf-8'))['moved'])


def _check_pins(pins: dict[str, dict]) -> dict[str, dict]:
    for key, pin in pins.items():
        ok = (
            re.fullmatch(r'[0-9A-F]{32}/[0-9a-f-]{36}\.zplay', key)
            and isinstance(pin, dict)
            and set(pin) - {'assert_frames'} == {'length', 'frames', 'baseline'}
            and type(pin['length']) is int
            and type(pin['frames']) is int
            and type(pin.get('assert_frames', 0)) is int
            and 0 <= pin.get('assert_frames', 0) < pin['frames']
            and isinstance(pin['baseline'], str)
            and re.fullmatch(r'[0-9a-f]{64}', pin['baseline'])
        )
        if not ok:
            logger.error(f"Not a known good replay pin: {key!r}")
            sys.exit(1)
    return pins


# The known good replays at the head of a branch, with the checkout moved
# there. The checkout may not be the branch's head: a pull request's job runs
# on its merge commit, and the branch may have moved since the workflow began.
# The files are not touched, so what gets committed is only what is added.
def _known_good_at_head(branch: str) -> dict[str, dict]:
    run_cmd(['git', 'fetch', '--depth=1', 'origin', f'refs/heads/{branch}'])
    run_cmd(['git', 'reset', '--quiet', 'FETCH_HEAD'])
    return json.loads(
        subprocess.check_output(
            ['git', 'show', f'FETCH_HEAD:{KNOWN_GOOD_REL}'], cwd=root_dir, text=True
        )
    )


# Commits the given known good replays on top of the checkout's commit and
# pushes that to the branch. Returns the commit, or None if they are what is
# there already.
def _commit_known_good(known_good: dict, message: str, branch: str, force=False):
    (root_dir / KNOWN_GOOD_REL).write_text(
        json.dumps(dict(sorted(known_good.items())), indent=2)
    )
    run_cmd(['git', 'add', KNOWN_GOOD_REL])
    if (
        subprocess.run(['git', 'diff', '--cached', '--quiet'], cwd=root_dir).returncode
        == 0
    ):
        return None
    run_cmd(
        [
            'git',
            '-c',
            'user.name=github-actions[bot]',
            '-c',
            'user.email=41898282+github-actions[bot]@users.noreply.github.com',
            'commit',
            '-m',
            message,
        ]
    )
    push = ['git', 'push', *(['--force'] if force else [])]
    run_cmd([*push, 'origin', f'HEAD:refs/heads/{branch}'])
    return subprocess.check_output(
        ['git', 'rev-parse', 'HEAD'], cwd=root_dir, text=True
    ).strip()


# Starts a CI run on a branch (a push by a workflow starts none). Not worth
# failing over, with the push already done.
def _start_ci(gh, repo_str: str, branch: str) -> bool:
    try:
        gh.post(
            f'repos/{repo_str}/actions/workflows/ci.yml/dispatches', {'ref': branch}
        )
        logger.info(f"Started a CI run on {branch}")
        return True
    except Exception as e:
        logger.warning(f"Could not start a CI run on {branch}: {e}")
        return False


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


# What a passing run's comment keeps of a refresh: which commit re-recorded the
# baselines and what failed before it, heading included. From the comment the
# refresh left when it committed `head_sha`, or from an earlier passing run's
# comment that kept them (more than one run can pass on a pull request after a
# refresh: the one the refresh starts, the pull request's own, later pushes).
# None for any other comment.
def _before_refresh_in_report_comment(comment, head_sha: str):
    body = (comment or {}).get('body') or ''
    start = f'{REPLAY_REPORT_MARKER}\n{REPLAY_REPORT_HEADING}'
    if not body.startswith(start):
        return None
    heading, _, rest = body[len(start) :].partition('\n\n')
    before_at = f'\n\n{rest}'.find(f'\n\n{REPLAY_REPORT_BEFORE_HEADING}')
    if before_at < 0:
        return None
    if heading.startswith('all pass on '):
        return rest
    if not heading.startswith('re-recorded ') or head_sha not in rest[:before_at]:
        return None
    before = rest[before_at:].lstrip('\n')
    return f'{REPLAY_REPORT_RERECORDED}{head_sha[:10]}.\n\n{before}'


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

    if pr and _is_from_fork(pr, ctx.repo):
        comment(
            f'The new baselines are uploaded, but this pull request\'s branch is in a fork, so the pins that point at them are not committed. '
            f'On the branch, replace `{KNOWN_GOOD_REL}` with the refreshed one, commit and push:\n'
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

    known_good = _known_good_at_head(branch)
    known_good.update(moved)
    message = '\n'.join(
        [
            f'test!: refresh {what}',
            '',
            "Re-recorded with this branch's build.",
            '',
            *moved,
        ]
    )
    sha = _commit_known_good(known_good, message, branch)
    if not sha:
        logger.info(f"{branch} already has these pins, nothing to commit")
        return
    logger.info(f"Refreshed {what}, committed on {branch} as {sha}")

    if _start_ci(gh, ctx.repo, branch):
        ci = 'and CI is running on it'
    else:
        ci = 'but starting a CI run on it failed'
    comment(f'Committed to `{branch}` as {sha}, {ci}.')


# The branch that the weekly update of the known good list is pushed to, for
# its pull request. Each update replaces what an earlier one left there.
REPLAY_UPLOADS_UPDATE_BRANCH = 'replay-uploads-known-good'


# A pin without how much of its baseline CI runs, which is chosen anew for
# the whole list with every update.
def _baseline_pin(pin: dict | None) -> dict | None:
    return pin and {k: v for k, v in pin.items() if k != 'assert_frames'}


# How an update changes a known good list, for the pull request: what no
# longer passes, what is added (and whether CI runs it), what now covers more
# (or less) of its replay, what was only re-recorded, and what only runs a
# different part of its baseline in CI. Each section is a sorted list of keys,
# so a quest's replays are listed together.
def _describe_replay_uploads_update(before: dict, after: dict) -> dict[str, list]:
    get_assert_frames = replay_uploads_coverage.get_assert_frames
    added = [k for k in after if k not in before]
    both = [k for k in after if k in before]
    changed = [k for k in both if _baseline_pin(after[k]) != _baseline_pin(before[k])]
    sections = {
        'Removed (no longer passes)': [k for k in before if k not in after],
        'Added, run by CI': [k for k in added if get_assert_frames(after[k])],
        'Added, skipped by CI': [k for k in added if not get_assert_frames(after[k])],
        'Different length': [
            k for k in changed if after[k]['frames'] != before[k]['frames']
        ],
        'Re-recorded': [k for k in changed if after[k]['frames'] == before[k]['frames']],
        'Runs a different part in CI': [
            k
            for k in both
            if k not in changed
            and get_assert_frames(after[k]) != get_assert_frames(before[k])
        ],
    }
    return {name: sorted(keys) for name, keys in sections.items() if keys}


# How much of a replay of `frames` frames CI runs, for the pull request.
def _ci_frames_text(assert_frames: int, frames: int) -> str:
    if not assert_frames:
        return 'none'
    if assert_frames >= frames:
        return 'all'
    return f'{assert_frames:,}'


# One line of a section of the pull request, under the line of its quest: the
# replay's file, and what the update changes about it.
def _replay_uploads_update_line(key: str, before: dict, after: dict) -> str:
    get_assert_frames = replay_uploads_coverage.get_assert_frames

    def ci(pin):
        return _ci_frames_text(get_assert_frames(pin), pin['frames'])

    old, new = before.get(key), after.get(key)
    if not new:
        text = f'{old["frames"]:,} frames, CI ran {ci(old)}'
    elif not old:
        text = f'{new["frames"]:,} frames, CI runs {ci(new)}'
    else:

        def change(a, b):
            return b if a == b else f'{a} -> {b}'

        frames = change(f'{old["frames"]:,}', f'{new["frames"]:,}')
        text = f'{frames} frames, CI runs {change(ci(old), ci(new))}'
    return f'  {key.split("/")[1]}  {text}'


# The URL of the quest database's manifest, which names the quest of each .qst
# hash (see scripts/database.py).
QUEST_MANIFEST_URL = 'https://zc-data.nyc3.digitaloceanspaces.com/manifest.json'


# The name of the quest of every .qst hash in the quest database, to head each
# quest's replays in the pull request. Empty if the manifest can't be read: the
# pull request then gives only the hashes.
def _quest_names_by_qst_hash() -> dict[str, str]:
    try:
        with urllib.request.urlopen(QUEST_MANIFEST_URL, timeout=60) as response:
            manifest = json.loads(response.read())
    except Exception as e:
        logger.warning(f"Could not read the quest names from {QUEST_MANIFEST_URL}: {e}")
        return {}
    names = {}
    for entry in manifest.values():
        if entry.get('type') != 'quests':
            continue
        for release in entry['releases']:
            for resource, qst_hash in zip(release['resources'], release['resourceHashes']):
                if resource.lower().endswith('.qst'):
                    names.setdefault(qst_hash, entry['name'])
    return names


# The pull request's body. Each section lists its replays by quest, in order of
# name: a line with the quest's name and hash (the first part of each key), then
# a line for each of its replays.
def _replay_uploads_update_body(
    sections: dict,
    before: dict,
    after: dict,
    run_url: str,
    run_summary: str,
    quest_names: dict[str, str],
) -> str:
    get_assert_frames = replay_uploads_coverage.get_assert_frames
    intro = (
        f'The known good uploaded replays, rebuilt from every uploaded replay by [this run]({run_url}). '
        f'Their baselines are already in the bucket.'
    )
    removed = sections.get('Removed (no longer passes)')
    if removed:
        intro += (
            f' **{len(removed)} replay{"s" if len(removed) != 1 else ""} stopped passing on the base branch**, '
            f'which is worth a look before merging.'
        )
    lines = [
        intro,
        '',
        run_summary,
        '',
        'This branch belongs to the workflow: the next update replaces it.',
    ]
    # A pull request's body has a size limit (65,536 characters).
    max_listed = 100
    max_length = 60_000
    for name, keys in sections.items():
        ci_before = sum(get_assert_frames(before[k]) for k in keys if k in before)
        ci_after = sum(get_assert_frames(after[k]) for k in keys if k in after)
        if not any(k in after for k in keys):
            ci = f'CI ran {ci_before:,} frames of them'
        elif ci_before == ci_after or not any(k in before for k in keys):
            ci = f'CI runs {ci_after:,} frames of them'
        else:
            ci = f'CI runs {ci_before:,} -> {ci_after:,} frames of them'
        # Leave room for the rest of each section.
        length = len('\n'.join(lines)) + 200 * len(sections)
        # By quest name, so the releases of a quest are listed together.
        def by_quest(key):
            qst_hash = key.split('/')[0]
            return (quest_names.get(qst_hash, qst_hash).casefold(), key)

        listed = []
        num_listed = 0
        quest = None
        for key in sorted(keys, key=by_quest)[:max_listed]:
            new_lines = []
            qst_hash = key.split('/')[0]
            if qst_hash != quest:
                quest_name = quest_names.get(qst_hash)
                new_lines.append(f'{quest_name} ({qst_hash})' if quest_name else qst_hash)
            new_lines.append(_replay_uploads_update_line(key, before, after))
            length += sum(len(line) + 1 for line in new_lines)
            if length > max_length:
                break
            listed += new_lines
            num_listed += 1
            quest = qst_hash
        lines += [
            '',
            f'<details><summary><b>{name}</b>: {len(keys)}{f" ({ci})" if ci_before or ci_after else ""}</summary>',
            '',
            '```',
            *listed,
        ]
        if len(keys) > num_listed:
            lines.append(f'... and {len(keys) - num_listed} more')
        lines += ['```', '', '</details>']
    return '\n'.join(lines)


@command(
    "apply-replay-uploads-update",
    help="Open a pull request with the known good uploaded replays that the shards of the update workflow rebuilt",
)
@argument(
    "--shards",
    default=str(tmp_dir / "replay_uploads_update"),
    help="A folder with each shard's part of the known good json (in any subfolder)",
)
@argument(
    "--branch",
    default=os.environ.get('GITHUB_REF_NAME'),
    help="The branch to open the pull request against (default: the one the workflow runs on)",
)
@argument("--run-id", required=True, help="Current GitHub Run ID")
def apply_replay_uploads_update(ctx: CiContext, args):
    """The last job of the weekly update workflow, which has the token that
    can push and open a pull request, and runs no replay.

    The shards' parts together are the rebuilt list. What that changes in the
    list they started from goes into the base branch's (which may have moved
    since), onto a branch of its own, with a pull request and a CI run.
    """
    base = args.branch
    if not base:
        logger.error("No branch to open a pull request against (pass --branch)")
        sys.exit(1)

    coverage = replay_uploads_coverage.read_coverage(
        sorted(Path(args.shards).rglob('*.zip'))
    )
    after = {}
    for path in sorted(Path(args.shards).rglob('*.json')):
        pins = _check_pins(json.loads(path.read_text('utf-8')))
        # Each shard lists the uploads for itself, so one changing in between
        # could put a quest in two of them.
        twice = sorted(set(pins) & set(after))
        if twice:
            logger.error(f"In more than one shard: {', '.join(twice)}")
            sys.exit(1)
        after.update(pins)
    # The checkout is still the commit that the shards ran on.
    before = json.loads((root_dir / KNOWN_GOOD_REL).read_text('utf-8'))

    gh = github_from_env()
    head = REPLAY_UPLOADS_UPDATE_BRANCH
    pr = _find_pr_for_branch(gh, ctx.repo, head)

    base_known_good = _known_good_at_head(base)
    known_good = {
        k: pin for k, pin in base_known_good.items() if k in after or k not in before
    }
    known_good.update(
        {k: pin for k, pin in after.items() if pin != _baseline_pin(before.get(k))}
    )

    # How much of each replay CI runs is chosen for the list as a whole, from
    # what the shards measured their replays to cover. A replay that was not
    # measured (it is only in the base branch's list, or no shard measured
    # anything) keeps what it had.
    known_good, run_summary = replay_uploads_coverage.choose_assert_frames(
        known_good, coverage, base_known_good
    )
    logger.info(run_summary)

    sections = _describe_replay_uploads_update(base_known_good, known_good)
    message = '\n'.join(
        [
            'test!: update the known good uploaded replays',
            '',
            f'Rebuilt from every uploaded replay, with the build of {base}.',
            '',
            *(f'{name}: {len(keys)}' for name, keys in sections.items()),
        ]
    )
    if not sections or not _commit_known_good(known_good, message, head, force=True):
        logger.info(f"The known good replays of {base} are up to date")
        if pr:
            logger.warning(f"{pr['html_url']} is still open, and out of date")
        return
    for name, keys in sections.items():
        logger.info(f"{name}: {len(keys)}")

    run_url = f'https://github.com/{ctx.repo}/actions/runs/{int(args.run_id)}'
    body = _replay_uploads_update_body(
        sections,
        base_known_good,
        known_good,
        run_url,
        run_summary,
        _quest_names_by_qst_hash(),
    )
    if pr:
        gh.request('PATCH', pr['url'], json={'body': body})
    else:
        try:
            pr = gh.post(
                f'repos/{ctx.repo}/pulls',
                {
                    'title': 'test!: update the known good uploaded replays',
                    'head': head,
                    'base': base,
                    'body': body,
                },
            ).json()
        except Exception as e:
            logger.error(
                f"Pushed {head}, but could not open its pull request: {e}\n"
                f"Is \"Allow GitHub Actions to create and approve pull requests\" on, in the repository's Actions settings? "
                f"Otherwise open it by hand: https://github.com/{ctx.repo}/compare/{base}...{head}"
            )
            sys.exit(1)
    logger.info(f"Pull request: {pr['html_url']}")
    _start_ci(gh, ctx.repo, head)
