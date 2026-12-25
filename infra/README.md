# ZQuest Classic infra

This folder holds all the server configuration files for self-hosted services needed for ZC.

Further, this README documents all the various services we maintain (self-hosted and hosted by third-parties).

## Domains

Registrar is Squarespace.

## https://zquestclassic.com

Source: https://github.com/ZQuestClassic/zquestclassic.com
Host: Netlify (free plan)

This is a simple static-site that hosts our news posts, release pages, and a homepage showcasing cool stuff made in ZC. It is automatically deployed on every push to the repo.

The ZC software updater fetches the latest download information from this site. Based on the channel, the following URL is fetched: `https://zquestclassic.com/releases/{channel}.json`. Valid channels are 2.55 and 3. This file is updated on every release: [release.yml](https://github.com/ZQuestClassic/ZQuestClassic/blob/main/.github/workflows/release.yml) initiates a workflow on the zquestclassic.com repo, which runs [update-releases.js](https://github.com/ZQuestClassic/zquestclassic.com/blob/main/scripts/update-releases.js) to fetch the latest versions from GitHub releases. Then the workflow commits the new information, pushes, and Netlify picks it up very soon after.

## https://web.zquestclassic.com

Repo: https://github.com/ZQuestClassic/web.zquestclassic.com
Host: Netlify (free plan)

This is a simple static-site that hosts the web build for ZC. It is automatically deployed on every push to the repo.

This also hosts the ZScript playground: https://web.zquestclassic.com/zscript (source `web/playground/playground.ts`).

Running `scripts/update.sh path/to/ZC/repo` will build the latest version. Commit, push, and Netlify will deploy soon.

## https://docs.zquestclassic.com

Host: DigitalOcean

This is a simple static-site that hosts the docs build for ZC. The deployed site is updated every 10 minutes via a cron (`crontab/zc`, which runs `scripts/update.sh`).

That cron runs code from the repo, so it runs as the unprivileged `zc` user, the same one that runs the api server. `zc` must own the checkout at `/home/zc/ZQuestClassic`, the web root `/var/www/docs.zquestclassic.com` and the log `/var/log/zc-docs-update.log` (`deploy.sh` makes sure of that). Don't run git in the checkout as root (`deploy.sh` uses `sudo -u zc`), or files in it become root's and the cron can no longer update them.

The source code is at `./docs-www/`.

## https://data.zquestclassic.com

Host: DigitalOcean Spaces (S3)

This holds a structured database for all quests scraped into our database. [`manifest.json`](https://data.zquestclassic.com/manifest.json) is the index for all the data available. It includes versioned entries for everything, such that if a quest recieves an update we still have a reference to all older version. It also contains the enhanced music for quests that have it.

This data is utilized by many things:

* The web build uses it to build its quest list and serve quests, music
* `scripts/database.py` downloads a local copy of it for testing purposes
* The replay upload service only accepts replays for quests we have in this database

This [repo](https://github.com/ZQuestClassic/zc-database) handles scraping for new quests and uploading them to the database. It currently must be run manually.

## https://api.zquestclassic.com

Source: `api_server/`
Host: DigitalOcean

This is the production server used by ZC. It's currently only used to facilitate the opt-in replay upload feature.

## Uploaded replays

Host: DigitalOcean Spaces (S3), bucket `zc-replays` (private)

Replays players opt in to upload, via the API server. `scripts/replay_uploads.py` downloads them for local testing - see the top of that script for the workflows.

A second private bucket, `zc-replay-baselines`, holds the baselines of the "known good" uploaded replays as `<sha256>.zplay.xz`. It is separate so that the keys CI holds cannot reach the uploads themselves, which still carry raw key events (the baselines have them removed). `scripts/replay_uploads_known_good_replays.json` pins each known good replay to one of those by hash, so the json is the pointer and the bucket is the store (like the test suite's replays, but without LFS). CI asserts these replays on every run that changes something they depend on ("Replay uploads" jobs in [test.yml](https://github.com/ZQuestClassic/ZQuestClassic/blob/main/.github/workflows/test.yml), Linux x64 only). When any fail, the same job re-runs them with the build artifact of the latest base-branch run that passed them (`ci.py compare-replay-uploads`), as the test suite's jobs do. The "Replay uploads report" job of ci.yml (`ci.py report-replay-uploads`) then builds one compare report from every shard's results, publishes it to surge.sh (and attaches it as an artifact), and lists what failed in its job summary and, on a pull request from a branch of this repository, in one comment that later runs edit. If the changes are intended, dispatch [replay-uploads-refresh.yml](https://github.com/ZQuestClassic/ZQuestClassic/blob/main/.github/workflows/replay-uploads-refresh.yml) on the branch with the failing run's id (the report has the command): it re-records just the replays that failed there with a fresh build of the branch, uploads the new baselines, commits the new pins to the branch and starts a CI run on it. Without a run id it re-records every known good replay. Both workflows only need the quest files, which come from the public quest database. [replays-asan.yml](https://github.com/ZQuestClassic/ZQuestClassic/blob/main/.github/workflows/replays-asan.yml) runs them (and every replay test) once a week against an AddressSanitizer build, when `src/` has changed since its last passing run, to catch memory errors that don't change a replay's outcome.

New uploads get onto the list through [replay-uploads-update.yml](https://github.com/ZQuestClassic/ZQuestClassic/blob/main/.github/workflows/replay-uploads-update.yml), which runs every Saturday on main, and by hand with `gh workflow run replay-uploads-update.yml` or **Run workflow** on its page (on main only: on another branch it does nothing). Six shard jobs each run `scripts/replay_uploads.py --update --update_known_good --shard N/6` over their share of every uploaded replay with a fresh Linux x64 build, and upload the baselines of what passes. A last job puts their parts of the list together and commits what that changes in main's list to the branch `replay-uploads-known-good`, then opens a pull request for it and starts a CI run on the branch. The pull request says which replays were added, changed length (uploaded again with more play), were re-recorded, and were removed:

* A removed replay no longer passes on main, or its quest left the database. The first is worth a look before merging: it may be a regression that CI did not catch.
* The branch belongs to the workflow. Each run replaces what is on it, so if the last pull request is still open it is updated instead of a new one being opened. When a run finds nothing to change, an open pull request is left as it is, with a warning in the run's log.
* The baselines are uploaded before the pull request exists. Closing it without merging leaves unused baselines in the bucket, which is harmless.

CI does not run every known good replay in full: players upload more than fits in a run on every change. Each entry of the list can have an `assert_frames`, the frame CI stops the replay at (0 for one it skips), and the same update workflow chooses them. A second build counts which regions of the code a replay runs (`-DWANT_REPLAY_COVERAGE=ON`), each shard plays its known good replays and its share of the test suite's own replays with it, and the last job spends a set number of frames (`frame_budget` in `scripts/replay_uploads_coverage.py`) on whatever covers the most code per frame that the test suite does not cover already (CI runs all of that anyway), with a minimum for every quest. So the time CI takes is set by that number, not by what gets uploaded. The baselines are whole either way, and the weekly update and the Asan run still play each one to its end (the Asan run with `--full_length`: a playback stops at `assert_frames` too).

* A change that plays a replay differently only past its `assert_frames` is not seen by CI. The next update then either re-records the replay, or drops it if it no longer plays back.
* `uv run python scripts/replay_uploads.py --assert --only_known_good --full_length` runs the whole of every baseline (`--replay` in place of `--assert` plays them back without checking).
* The update's pull request says how many frames CI runs and how much code they cover that the test suite does not, with a table of what other budgets would give.

It is the only workflow that reads the uploads bucket, with the read-only key in the secrets `ZC_REPLAY_UPLOADS_READ_ACCESS_KEY_ID` / `ZC_REPLAY_UPLOADS_READ_SECRET_ACCESS_KEY`; only its shard jobs get that key, and the job that pushes has no bucket key at all. It also needs "Allow GitHub Actions to create and approve pull requests" on in the repository's Actions settings. Without it the branch is still pushed, and the failing job's log has the link to open the pull request by hand.

The other repository secrets are for the baselines bucket only: `ZC_REPLAYS_READ_ACCESS_KEY_ID` / `ZC_REPLAYS_READ_SECRET_ACCESS_KEY` (a read-only key, used by the CI assert) and `ZC_REPLAYS_WRITE_ACCESS_KEY_ID` / `ZC_REPLAYS_WRITE_SECRET_ACCESS_KEY` (a read/write key, used only by the refresh and update workflows). A fork's own runs skip the assert unless the fork has keys of its own.

A pull request from a fork gets no secrets in CI, so CI does not run the uploaded replays for it. A maintainer who has reviewed its code runs them with [replay-uploads-fork.yml](https://github.com/ZQuestClassic/ZQuestClassic/blob/main/.github/workflows/replay-uploads-fork.yml), and re-records what failed with the refresh workflow, giving each the pull request's number and the commit that was reviewed (they refuse to run if the pull request has moved on from it). Both run the pull request's code with a key of the baselines bucket (read, then write): running them is vouching for that code. The refreshed pins cannot be pushed to a fork, so the pull request gets a comment with the command that fetches them. The report comment on a pull request gives the exact command for each step, and the two workflow files say what limits the damage of a mistake.

## Fuzzing crashes

Repo: https://github.com/ZQuestClassic/fuzzing (private)
Host: a spare machine running `scripts/fuzzing/run_forever.sh`

The fuzzer runs all the time on a machine set aside for it (see `docs/fuzzing.md`), and opens an issue in this repo, labelled `fuzz`, for each new crash it finds. The repo holds only these issues.

It is private because each issue has the input that crashes the game and its stack, and quests, saves and replays are files that players pass around. So don't move these issues to the main repo, or paste their inputs there, until the crash is fixed (and the fix is in a release, for one that could be worse than a crash). Every member of the ZQuestClassic org can read it (the org's base permission), so adding someone to the org shows them these issues.

The issues are opened by the GitHub account that `gh` is logged in as on the fuzzing machine. That account needs to be able to open issues and create labels in the repo. GitHub doesn't notify an account of the issues it opens, so to hear about new crashes, log `gh` in as an account of its own and watch the repo with yours. To keep crashes off GitHub altogether, run it with `ISSUES=0`, which keeps each new crash's details on the machine instead.

A commit in the main repo closes an issue here with `Fixes ZQuestClassic/fuzzing#123`. If the crash comes back after that, the fuzzer reopens the issue. Close an issue as "not planned" for an assert that only fires in the fuzzing build, and the fuzzer leaves it closed.

## Archives

Host: DigitalOcean Spaces (S3)

Mostly every version of ZC is kept here, including many test builds for random commit SHAs. On every release, `scripts/upload_releases_to_s3.py` uploads the latest versions to this bucket.

`scripts/archives.py` provides a CLI for downloading and running any version of ZC.

`scripts/bisect_builds.py` uses this to speed up bisects, skipping local builds.

## Compare replay reports

When a replay fails in CI, the failing job re-runs it with the build artifact of the latest run of the base branch in which that platform's replays passed, over the frames that differed (`ci.py collect-replay-baseline`), and uploads those results as a `replay-baselines-*` artifact next to its own `replays-*`. From the two, an HTML compare replay report is generated via [compare.yml](https://github.com/ZQuestClassic/ZQuestClassic/blob/main/.github/workflows/compare.yml), which runs once the CI run is done. The report is uploaded to [surge.sh](https://surge.sh/) for a short amount of time, and linked from a comment on the pull request and a Discord thread. It's also uploaded as an artifact in the GitHub workflow - if downloaded, run a local webserver (eg `python -m http.server`) to view it.

See `tests/compare_replays.py` for how this report is generated.

## Git LFS

We use LFS to host many huge replay/qst files that change frequently. The current provider for this is GitHub.
