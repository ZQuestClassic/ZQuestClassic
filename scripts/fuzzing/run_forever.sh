#!/bin/bash
# Fuzzes every target, for good, on a machine set aside for it. Each round pulls the
# latest commits, rebuilds, fuzzes, and then files an issue for each new crash (see
# report_issues.py). See docs/fuzzing.md.
#
#   bash scripts/fuzzing/run_forever.sh
#
# Settings, from the environment:
#   ROUND_MINUTES  How long one round fuzzes for, split between the targets (default 360)
#   TARGETS        Which targets (default "qst zasm sav zplay music")
#   JOBS           Parallel fuzzing processes (default: half the logical cores)
#   WEIGHTS        Each target's share of a round, as target=weight; others get 1
#                  (default "qst=3 zasm=3")
#   BESIDE         Targets that fuzz beside the others for the whole round, rather than taking
#                  a turn (default "music"; "" for none)
#   BESIDE_JOBS    Processes for each of those, taken from JOBS (default 2)
#   PULL           0 to fuzz what is checked out, rather than pulling first (default 1)
#   REPORT         0 to file nothing, dry to print what would be filed (default 1)
#   ISSUES         0 to keep each new crash's details on this machine rather than open an issue,
#                  without using GitHub (default 1)
#   ISSUES_REPO    Where to open issues; keep it private (default ZQuestClassic/fuzzing)
#   MINIMIZE_DAYS  How often to shrink the corpora (default 7)
#   ONCE           1 to stop after one round

set -u

ROOT=$( cd -- "$( dirname -- "${BASH_SOURCE[0]}" )/../.." &> /dev/null && pwd )
BUILD=${BUILD_FOLDER:-$ROOT/build_fuzz}
FUZZ=$ROOT/.tmp/fuzz
ROUND_MINUTES=${ROUND_MINUTES:-360}
TARGETS=${TARGETS:-qst zasm sav zplay music}
# Two processes on one core (hyper-threading) get little more done than one, for a lot more heat
# and power, on a machine that runs this all the time.
JOBS=${JOBS:-$(( $(getconf _NPROCESSORS_ONLN) / 2 ))}
[ "$JOBS" -lt 1 ] && JOBS=1
# The bigger and slower targets get more of each round.
WEIGHTS=${WEIGHTS-qst=3 zasm=3}
# Music's corpus is slow to play (GME emulates seconds of each file), and libFuzzer runs all of it
# again in one process before it starts fuzzing, which takes half an hour while the other cores
# wait. So music fuzzes on a few cores beside the other targets for the whole round.
BESIDE=${BESIDE-music}
BESIDE_JOBS=${BESIDE_JOBS:-2}
PULL=${PULL:-1}
REPORT=${REPORT:-1}
ISSUES=${ISSUES:-1}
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

weight() {
    local w
    for w in $WEIGHTS; do
        if [ "${w%%=*}" = "$1" ]; then
            echo "${w#*=}"
            return
        fi
    done
    echo 1
}

# Each target keeps its own log, in .tmp/fuzz/logs/<target>/.
fuzz() {
    bash scripts/fuzzing/run_fuzzer.sh "$1" "$2" -max_total_time="$3" > /dev/null 2>&1 \
        || log "Fuzzing $1 failed (see its log in .tmp/fuzz/logs/$1/)"
}

for w in $WEIGHTS; do
    if ! [[ "$w" =~ ^[a-z]+=[1-9][0-9]*$ ]]; then
        log "WEIGHTS should be a list of target=weight, each weight 1 or more, ex: \"qst=3 zasm=3\", not \"$WEIGHTS\""
        exit 1
    fi
done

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

    turns=()
    turn_jobs=$JOBS
    pids=()
    for t in $TARGETS; do
        if [[ " $BESIDE " == *" $t "* ]] && [ "$turn_jobs" -gt "$BESIDE_JOBS" ]; then
            log "Fuzzing $t beside the others for $(( ROUND_MINUTES * 60 ))s"
            fuzz "$t" "$BESIDE_JOBS" $(( ROUND_MINUTES * 60 )) &
            pids+=($!)
            turn_jobs=$(( turn_jobs - BESIDE_JOBS ))
        else
            turns+=("$t")
        fi
    done

    total=0
    for t in ${turns[@]+"${turns[@]}"}; do total=$(( total + $(weight "$t") )); done
    for t in ${turns[@]+"${turns[@]}"}; do
        seconds=$(( ROUND_MINUTES * 60 * $(weight "$t") / total ))
        # libFuzzer takes 0 to mean no limit.
        [ "$seconds" -lt 1 ] && seconds=1
        log "Fuzzing $t for ${seconds}s"
        fuzz "$t" "$turn_jobs" "$seconds"
    done
    # Not a bare wait, which would also wait for caffeinate.
    [ ${#pids[@]} -gt 0 ] && wait "${pids[@]}"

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
        [ "$ISSUES" = 0 ] && flags+=(--no-issues)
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
