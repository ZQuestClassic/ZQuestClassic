#!/bin/bash

# You should first run something like:
#   cmake -S . -B build -G 'Ninja Multi-Config'
#
# Then clear results from a previous run:
#   find build/ -name '*.gcov' -delete
#   find build/ -name '*.gcda' -delete
#   find build/ -name '*.gcno' -delete
#
# Then run instrumented binaries:
#   cmake --build build --config Coverage --clean-first
#   uv run python tests/run_replay_tests.py --build_folder build/Coverage --replay --ci

set -e

DIR=$( cd -- "$( dirname -- "${BASH_SOURCE[0]}" )" &> /dev/null && pwd )
ROOT=$( dirname "$DIR" )

cd "$DIR"
rm -rf .coverage || true
mkdir -p .coverage/report

cd "$ROOT"

# --merge-lines: without it, a line of a template counts once for each instantiation. The
# JSON report has them apart anyway.
#
# --gcov-suspicious-hits-threshold: gcovr takes a line that ran billions of times for a bug
# of gcov, but the replays really do that.
gcovr \
  -v \
  --json tests/.coverage/coverage.json \
  --json-summary tests/.coverage/summary.json \
  --merge-lines \
  --gcov-suspicious-hits-threshold 0 \
  -r . \
  -f src \
  -d \
  "$@"

# For CI, which merges the JSON reports of many jobs.
if [[ -n "$COVERAGE_JSON_ONLY" ]]; then
  exit
fi

python scripts/merge_coverage_functions.py \
  tests/.coverage/coverage.json tests/.coverage/coverage_merged_functions.json

gcovr \
  --add-tracefile tests/.coverage/coverage_merged_functions.json \
  --html-nested tests/.coverage/report/index.html \
  --html-title "ZQuest Classic Coverage" \
  --html-theme boost.blue \
  --merge-lines \
  -r . \
  -f src

python scripts/customize_coverage_report.py tests/.coverage/report

echo "Open $DIR/.coverage/report/index.html in your browser to view the coverage report."
