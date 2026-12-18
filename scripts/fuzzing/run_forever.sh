#!/bin/bash
# Fuzzes every target in turn, for good, on a machine set aside for it. Each round pulls the
# latest commits, rebuilds, fuzzes, and then files an issue for each new crash (see
# report_issues.py). See docs/fuzzing.md.
#
#   bash scripts/fuzzing/run_forever.sh
#
# Settings, from the environment:
#   ROUND_MINUTES  How long one round fuzzes for, split between the targets (default 360)
#   TARGETS        Which targets (default "qst zasm sav zplay music")
#   JOBS           Parallel fuzzing processes (default: one per core, less one)
#   PULL           0 to fuzz what is checked out, rather than pulling first (default 1)
#   REPORT         0 to file nothing, dry to print what would be filed (default 1)
#   ISSUES_REPO    Where to open issues; keep it private (default ZQuestClassic/fuzzing)
#   MINIMIZE_DAYS  How often to shrink the corpora (default 7)
#   ONCE           1 to stop after one round

set -u

ROOT=$( cd -- "$( dirname -- "${BASH_SOURCE[0]}" )/../.." &> /dev/null && pwd )
BUILD=${BUILD_FOLDER:-$ROOT/build_fuzz}
FUZZ=$ROOT/.tmp/fuzz
ROUND_MINUTES=${ROUND_MINUTES:-360}
TARGETS=${TARGETS:-qst zasm sav zplay music}
JOBS=${JOBS:-$(( $(getconf _NPROCESSORS_ONLN) - 1 ))}
PULL=${PULL:-1}
REPORT=${REPORT:-1}
# Private, as an issue shows how to crash the game with a file (see infra/README.md).
ISSUES_REPO=${ISSUES_REPO:-ZQuestClassic/fuzzing}
MINIMIZE_DAYS=${MINIMIZE_DAYS:-7}
ONCE=${ONCE:-0}

# launchd starts this with a bare PATH.
export PATH="/opt/homebrew/bin:/usr/local/bin:$PATH"

mkdir -p "$FUZZ/logs"
LOG=$FUZZ/logs/run_forever.log
cd "$ROOT"

log() {
    echo "[$(date '+%Y-%m-%d %H:%M:%S')] $*" | tee -a "$LOG"
}

# The bigger and slower targets get more of each round.
weight() {
    case $1 in
        qst|zasm) echo 3 ;;
        *) echo 1 ;;
    esac
}

# Keep the machine awake for as long as this runs.
if command -v caffeinate > /dev/null; then
    caffeinate -i -s -w $$ &
fi

log "Starting: rounds of ${ROUND_MINUTES} minutes over: $TARGETS, $JOBS jobs"
while true; do
    # Each round's build output goes in the log too, so start a new one now and then.
    if [ "$(wc -c < "$LOG")" -gt 50000000 ]; then
        mv "$LOG" "$LOG.old"
    fi

    # When the checkout was last known to have every commit of the remote. Unknown without a pull.
    pulled_at=
    if [ "$PULL" = 1 ]; then
        now=$(date +%s)
        if git pull --ff-only >> "$LOG" 2>&1; then
            pulled_at=$now
        else
            log "git pull failed, so fuzzing what is checked out"
        fi
    fi
    log "Building $(git rev-parse --short=10 HEAD)"
    built=1
    if ! bash scripts/fuzzing/build_fuzzer.sh >> "$LOG" 2>&1; then
        # A dependency that is patched after download (ex: gme) has local changes, which stop
        # CMake from moving it to a new version. Download the dependencies again and retry.
        log "Build failed, so retrying with freshly downloaded dependencies"
        rm -rf "$BUILD"/_deps/*-src "$BUILD"/_deps/*-subbuild
        bash scripts/fuzzing/build_fuzzer.sh >> "$LOG" 2>&1 || built=0
    fi
    if [ "$built" = 1 ]; then
        # Which commit the build is of, and when it had every commit of the remote. The report
        # needs both, and after a failed build they are not HEAD and now.
        echo "$(git rev-parse --short=10 HEAD) $pulled_at" > "$FUZZ/last-build"
    elif [ -x "$BUILD/zplayer" ]; then
        log "Build failed (see above), so fuzzing the last build"
    else
        log "Build failed (see above), trying again in an hour"
        sleep 3600
        continue
    fi

    uv run python scripts/fuzzing/create_corpus.py >> "$LOG" 2>&1 || log "Making the seed corpora failed"

    if [ -z "$(find "$FUZZ/last-minimize" -mtime -"$MINIMIZE_DAYS" 2>/dev/null)" ]; then
        for t in $TARGETS; do
            if [ -d "$FUZZ/corpus/$t" ]; then
                log "Minimizing the $t corpus"
                KEEP_OLD=0 bash scripts/fuzzing/minimize_corpus.sh "$t" >> "$LOG" 2>&1 || log "Minimizing $t failed"
            fi
        done
        touch "$FUZZ/last-minimize"
    fi

    total=0
    for t in $TARGETS; do total=$(( total + $(weight "$t") )); done
    for t in $TARGETS; do
        seconds=$(( ROUND_MINUTES * 60 * $(weight "$t") / total ))
        log "Fuzzing $t for ${seconds}s"
        # It keeps its own log, in .tmp/fuzz/logs/<target>/.
        bash scripts/fuzzing/run_fuzzer.sh "$t" "$JOBS" -max_total_time="$seconds" > /dev/null 2>&1 \
            || log "Fuzzing $t failed (see its log in .tmp/fuzz/logs/$t/)"
    done

    if [ "$REPORT" != 0 ]; then
        log "Reporting"
        flags=()
        # Which commit was fuzzed, and when it had every commit of the remote.
        built_commit=
        built_at=
        [ -f "$FUZZ/last-build" ] && read -r built_commit built_at < "$FUZZ/last-build"
        [ -n "$built_commit" ] && flags+=(--commit "$built_commit")
        [ -n "$built_at" ] && flags+=(--built_at "$built_at")
        [ "$REPORT" = dry ] && flags+=(--dry-run)
        uv run python scripts/fuzzing/report_issues.py --targets $TARGETS --repo "$ISSUES_REPO" \
            --build_folder "$BUILD" \
            ${flags[@]+"${flags[@]}"} >> "$LOG" 2>&1 \
            || log "Reporting failed (see above)"
    fi

    # Logs, and inputs that are slow or run out of memory (which aren't reported), pile up.
    find "$FUZZ/logs" "$FUZZ/artifacts" "$FUZZ/artifacts-reported" -mindepth 2 -mtime +30 -delete 2>/dev/null
    find "$FUZZ/logs" -mindepth 2 -type d -empty -delete 2>/dev/null

    log "Round done"
    [ "$ONCE" = 1 ] && break
done
