# Code coverage history

- `totals.csv`: the totals of every coverage report. The code coverage workflow
  (`.github/workflows/coverage.yml` in `main`) adds a row for each new report.
- `files.csv.gz`: the counts for each source file, in every report up to
  2026-12-28. Nothing is added to this one.

Both start in November 2022, and were taken from the reports in the history of
the `gh-pages` branch.

Things to know when comparing reports:

- `non_gui_line_pct` is the line coverage without the editor and the dialogs, which
  hardly any test drives: everything but `src/zq`, `src/gui`, `src/dialog`,
  `src/zc/dialog` and `src/launcher`.
- `commit` is the commit in `main` that was measured. The reports up to
  2026-12-28 did not record it.
- Up to 2023-11-16 only the player was counted. From 2024-05-08 all the apps are,
  so the percentages drop there. The number of functions also goes up about 11
  times, so function coverage can't be compared across those dates.
- There are no reports between those two dates.
