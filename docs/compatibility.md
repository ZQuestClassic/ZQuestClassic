# Keeping old quests and replays working

A change to how the player behaves can break two different things:

1. **Published quests** that depend on the old behavior: a puzzle that only works the old way, or a
   quest built around a bug.
2. **Replays** recorded with the old behavior: the replay tests, and the replays players upload. A
   replay that plays differently desyncs and fails.

These are separate questions, answered by separate tools. Ask both for every change to gameplay. A
fix can need a compat rule, a replay check, both, or neither.

This is about the player (`zplayer`). Script compiler options (`#option`, the `qr_PARSER_*` rules)
work differently and aren't covered here.

## Terms

- **Compat rule**: a quest rule on the Compat tab of the editor's Quest Rules dialog, which turns an
  old behavior back on. It is stored in the quest, so it survives a resave, and the author can see
  it and turn it off.
- **Compat rule version** (`compatrule_version`): the version of the rules section stored in a
  quest. It is `V_COMPATRULE` in `src/core/zdefs.h` at the time the quest was saved.
- **Section version** (`V_GUYS`, `V_ITEMS`, ...): the version of each other section of the quest
  file. During play it is read back as `quest_format[vGuys]` and so on.
- **Header version**: the ZC version that last saved the quest (`tempheader.compareVer(...)`).
- **Replay version**: `VERSION` in `src/zc/replay.cpp`, written into each `.zplay` as `M version`.
  It is frozen at 39 on the 2.55 branch, so a replay recorded in 2.55 has a version of 39 or less.

## Deciding

1. **Could a published quest depend on the old behavior?** If not, or you can't tell, fix it for
   everyone and skip to step 3. If it could, go on.
2. **Can the old behavior be written into the quest's data when it loads?** If so, bump that
   section's version and change the data on load. If not, add a compat rule.
3. **Does any test or uploaded replay play differently?** If so, gate the change on the replay
   version. If the fix also goes to 2.55, gate it with `has_bug_fixed_in`. See
   `src/zc/replay_compat.cpp`.

## Could a quest depend on the old behavior?

### A quest could depend on it: add a compat rule

Add one when a published quest, or a quest design that's easy to imagine, depends on the old
behavior:

- **A puzzle needs it.**
  [b9354acc0f](https://github.com/ZQuestClassic/ZQuestClassic/commit/b9354acc0f): in 1.92 and 2.10
  quests the hammer reaches one tile further when facing up, and End of Time DX and Link's Birthday
  Deluxe have post puzzles that need the extra reach.
- **A quest worked around it.**
  [5e80a9f515](https://github.com/ZQuestClassic/ZQuestClassic/commit/5e80a9f515): Panoply of Calatia
  relied on a too-small array cutting off enemy names.
  [e068f74a48](https://github.com/ZQuestClassic/ZQuestClassic/commit/e068f74a48): some quests sell
  Flippers and have solid water the player was never meant to reach.
- **The author saw the old behavior while testing.**
  [6ace403f8e](https://github.com/ZQuestClassic/ZQuestClassic/commit/6ace403f8e): FFCs that wrap
  around the screen looped between the wrong changers in the game, though the editor's preview
  looked right. The bug is as old as FFC wrapping, so a quest with such FFCs was only ever played
  that way.

### No quest could depend on it: fix it for everyone

The usual reasons:

- **The old behavior was erratic.**
  [96814c64c7](https://github.com/ZQuestClassic/ZQuestClassic/commit/96814c64c7): a weapon triggered
  a combo once for each hitbox corner touching the combo, a count that changed as the weapon moved.
  [4985ce2fbf](https://github.com/ZQuestClassic/ZQuestClassic/commit/4985ce2fbf): whether the ladder
  let the player cross a second water tile depended on their subpixel position.
- **The old behavior was useless.**
  [95dd9b2eaf](https://github.com/ZQuestClassic/ZQuestClassic/commit/95dd9b2eaf): no tile layout
  could ever show the old firing frames correctly.
  [8293f57479](https://github.com/ZQuestClassic/ZQuestClassic/commit/8293f57479): a blank string
  froze the game.
- **No quest reaches it.** The same commit,
  [95dd9b2eaf](https://github.com/ZQuestClassic/ZQuestClassic/commit/95dd9b2eaf), also searched the
  quest database and found one quest using that animation style, on an enemy that can't fire. Put
  the search results in the commit message.
- **The existing rule is wrong.**
  [b19952433d](https://github.com/ZQuestClassic/ZQuestClassic/commit/b19952433d) removed 'Scrolling
  Cancels Charge', which was implemented backwards.

If you can't tell, fix it for everyone, without a rule. A rule no quest needs is dead code that
stays forever. The test replays and uploaded replays cover many quests. If a quest that does depend
on the old behavior slips through, the rule can be added then.

### Rules that bring back older behavior

Sometimes a regression broke quests made before it. Then the rule turns the *older* behavior back
on, only for quests made before the regression. Quests made since keep the behavior they were made
with, since their authors may have built around it.

For example, since 2.55-alpha-112 enemies in sideview fell off ledges early. That broke a puzzle
in The Forbidden City, a 2.50 quest, while Terror of Necromancy, made later, was built around the
early fall. [467dc6ad0e](https://github.com/ZQuestClassic/ZQuestClassic/commit/467dc6ad0e) added a
rule that restores the later fall only for quests made before alpha-112.

### Changing the data on load instead of adding a rule

If the old behavior is "this setting did nothing", don't add a rule. Instead bump the section's
version, and when loading data older than that, change it to what the engine actually did. The
editor then shows what really happens, and no rule stays in the list forever. The cost is that
values an author set, which never did anything, are lost.

[88691fe0f5](https://github.com/ZQuestClassic/ZQuestClassic/commit/88691fe0f5) bumped `V_GUYS` from
59 to 60. When loading older quests it clears enemy fire sounds, which never played anyway. An
author opts in by setting the sound again.

## Which quests get the rule

The rule is set on load in `readrules` (`src/core/qst_rules.cpp`).

### If the rule is only on main

Bump `V_COMPATRULE` in `src/core/zdefs.h` to N, and add:

```cpp
if (compatrule_version < N)
	set_qr(qr_YOUR_RULE, 1);
```

### If the rule also goes to 2.55

2.55 can't bump `V_COMPATRULE`, so quests saved by 2.x are told apart by their header version
instead. Bump `V_COMPATRULE` on main as usual, but put the `set_qr` in the
`tempheader.version_major >= 3` block. In its `else` branch, which is for 2.x quests, set the rule
for quests older than 2.55.X, the 2.55 release that will ship it.

```cpp
if (tempheader.version_major >= 3)
{
	if (compatrule_version < N)
		set_qr(qr_YOUR_RULE, 1);
}
else
{
	if (tempheader.compareVer(2, 55, X) < 0)
		set_qr(qr_YOUR_RULE, 1);
}
```

Don't set the rule for every 2.x quest: a quest saved in 2.55.X or later stores its own value.
[c3fc4c0ce0](https://github.com/ZQuestClassic/ZQuestClassic/commit/c3fc4c0ce0) fixed two rules that
were forced on for quests saved in 2.55.15 and later.

### If the rule brings back older behavior

Key it on the first compat rule version that has the regression. If the regression is older than
both branches' current `V_COMPATRULE`, check `compatrule_version` against it directly; no bump is
needed. [467dc6ad0e](https://github.com/ZQuestClassic/ZQuestClassic/commit/467dc6ad0e) uses
`compatrule_version < 34`: the last build without the regression, 2.55-alpha-111, saved version 33,
so `< 34` catches every quest made before it.

### Pitfalls

- **The cutoff can only be as precise as the compat rule version.** A rule for "quests made before
  the regression" also catches quests saved after the regression but before the next bump.
  [5e80a9f515](https://github.com/ZQuestClassic/ZQuestClassic/commit/5e80a9f515)'s regression
  shipped at compat rule version 122, and the rule is set below 123, so quests saved at 122 after
  the regression shipped get the rule too.
- **Quests older than compat rule version 27 have most rules wiped on load.** `readrules` zeroes
  every rule numbered after `qr_POLVIRE_NO_SHADOW` for those quests (except the `qr_PARSER_*`
  block), to clear junk data. Every new compat rule is in that range. A `set_qr` keyed on an older
  version has to come after that wipe, or the rule is silently lost.
  [d44a73baf7](https://github.com/ZQuestClassic/ZQuestClassic/commit/d44a73baf7) fixed a rule that
  was set and then wiped on every load.
- **Build numbers aren't unique.** Don't use a header build number to pick out a release: 2.53.0
  final and every 2.53.1 build are all build 33. A check that excluded build 33 to mean "2.53.1"
  also left out 2.53.0 quests, which lost secrets
  ([60e24cc784](https://github.com/ZQuestClassic/ZQuestClassic/commit/60e24cc784)).

## Version checks during play

Don't pick behavior during play from the header version or a section version (`quest_format[...]`)
in new code. Resaving a quest rewrites both, which silently changes how it plays. A compat rule
survives the resave.

Older code has many such checks. A section version check is still reasonable when old data can't
express the setting at all.
[be276b143d](https://github.com/ZQuestClassic/ZQuestClassic/commit/be276b143d) is an example: enemy
data before version 52 stores no weapon speed. If you add one, say why in the commit, as
[5e80a9f515](https://github.com/ZQuestClassic/ZQuestClassic/commit/5e80a9f515) does for its two
header version checks.

## Does any replay play differently?

### What to run

- **The test replays.** Run the whole suite, not just the quick set:

  ```bash
  uv run python tests/run_replay_tests.py --build_folder build/Release
  ```

- **The uploaded replays.** These are players' own replays, and they find what the tests miss:
  [be276b143d](https://github.com/ZQuestClassic/ZQuestClassic/commit/be276b143d) and
  [ef23e79754](https://github.com/ZQuestClassic/ZQuestClassic/commit/ef23e79754) were both found
  this way. See "Uploaded replays" in `infra/README.md`. Run them with:

  ```bash
  uv run python scripts/replay_uploads.py --assert --only_known_good --full_length --build_folder build/Release
  ```

  Without `--full_length` each replay stops at the frame CI runs it to, and some are skipped.

### If gameplay differs, gate the change

Don't re-record a replay to absorb a gameplay change. Replays are the record of how the quest
played: many were played by hand and can't be recorded again, and uploaded replays come from
players. Instead:

1. Bump `VERSION` in `src/zc/replay.cpp` to N.
2. Use the new behavior when `replay_version_check(N)` is true. Many places call it directly. A
   `replay_compat_...()` function in `src/zc/replay_compat.cpp`, which returns true when the bug
   should be present, keeps the reason in one place, and is needed for fixes that also go to 2.55.

For example [4985ce2fbf](https://github.com/ZQuestClassic/ZQuestClassic/commit/4985ce2fbf) (the
ladder over two water tiles),
[676ea94bf4](https://github.com/ZQuestClassic/ZQuestClassic/commit/676ea94bf4) (the hammer
triggering combos outside its hitbox) and
[fdc12b510d](https://github.com/ZQuestClassic/ZQuestClassic/commit/fdc12b510d) (`Hero->Move()`
advancing pit state).

### If only visuals or comments differ, update the replays

Accept differences that are only visual or only in comments with `--update`, and name the affected
replays in the commit.
[60e24cc784](https://github.com/ZQuestClassic/ZQuestClassic/commit/60e24cc784) updated one replay
for some tall grass drawn differently, and
[96814c64c7](https://github.com/ZQuestClassic/ZQuestClassic/commit/96814c64c7) updated two that lost
duplicate sound comments.

### If nothing differs

If neither the test replays nor the uploaded replays change, no gate is needed.

### Compat rules and replay checks together

A compat rule usually needs no replay check: replays of old quests get the rule, so they keep the
old behavior. Few fixes that add a rule also bump the replay version
([ce0e2a9ddf](https://github.com/ZQuestClassic/ZQuestClassic/commit/ce0e2a9ddf) is one).

The main exception is a rule that brings back older behavior. Replays of those quests recorded while the
regression existed would now play differently.
[b9354acc0f](https://github.com/ZQuestClassic/ZQuestClassic/commit/b9354acc0f) and
[467dc6ad0e](https://github.com/ZQuestClassic/ZQuestClassic/commit/467dc6ad0e) gate the rule on the
replay too:

```cpp
get_qr(qr_YOUR_RULE) && !replay_compat_your_bug()
```

A replay check never replaces a compat rule: it only changes how replays play back, and someone
playing an old quest would still get the new behavior.

### Fixes that also go to 2.55

Use `has_bug_fixed_in(patch, N)` in `src/zc/replay_compat.cpp`, where 2.55.patch is the release that
ships the fix. Since 2.55's replay version is frozen (see Terms), `replay_version_check(N)` alone
would give every 2.55 replay the bug, including ones recorded after the fix. `has_bug_fixed_in`
checks the ZC version that recorded a 2.55 replay instead. It is the main-branch counterpart of
2.55's `check_2_55`.

### Bugs that only some replays were recorded with

When a regression changed old behavior and was only in some prerelease builds, keep the bug only for
replays recorded while it existed: `replay_version_check(min, max)`. Replays from before it get the
fix.

Note the two forms point opposite ways. `replay_version_check(N)` being true means the new behavior,
while the range form being true means keep the bug:

```cpp
bool replay_compat_your_bug()
{
	return replay_version_check(42, 70); // the bug, only for replays 42 to 69
}
```

- `max` is excluded: "versions 42 to 69" is `replay_version_check(42, 70)`
  ([ef23e79754](https://github.com/ZQuestClassic/ZQuestClassic/commit/ef23e79754)).
- Outside a replay, `replay_version_check(min, max)` returns false, while
  `replay_version_check(min)` returns true.
- If the range includes 39, it also includes every 2.55 replay. Exclude those by their ZC version,
  as `replay_compat_derived_enemy_weapon_step_bug` does for
  [be276b143d](https://github.com/ZQuestClassic/ZQuestClassic/commit/be276b143d).

A bug in a new feature doesn't need a range, since no older replay can reach the code: gate it on
one version. For example `!replay_version_check(65)` in
[d422c28272](https://github.com/ZQuestClassic/ZQuestClassic/commit/d422c28272), for regions.

## The 2.55 branch

In `releases/2.55`:

- `readrules` is in `src/qst.cpp`, with the `compareVer` checks at its end, and the rules are in
  `src/base/qrs.h`.
- `V_COMPATRULE` (`src/base/zdefs.h`) can't be bumped. Set the rule under `tempheader.compareVer(2,
  55, X) < 0`.
- Keep each rule at the same number as on main. In 2.55's `qrs.h`, the numbers of rules that only
  exist on main are taken by names ending in `_NOT_IN_255`.
- `VERSION` in `replay.cpp` is frozen (see Terms). Add a `replay_compat_...()` function returning
  `check_2_55(patch)`, which is true for replays recorded before 2.55.patch.
- A local 2.55 build reports the last release, for example 2.55.19 until 2.55.20 is tagged. So a new
  test replay needs `M zc_version_created 2.55.<next>` set by hand, or it plays the old way.

## Checklist for a new compat rule

1. Add the rule to `src/core/qrs.h`.
2. Bump `V_COMPATRULE` in `src/core/zdefs.h`, unless the cutoff is a version both branches are past.
3. Add the `set_qr` to `src/core/qst_rules.cpp`, in the right block (see "Which quests get the
   rule").
4. Add the entry at the end of the Compat list in `src/dialog/quest_rules.cpp`.
5. Regenerate `resources/include/bindings/qrs.zh` with `BUILD_FOLDER=$PWD/build/Release python3
   scripts/generate_qr_constants.py`. Then update `scopes_expected.txt` and `metadata_expected.txt`
   with `uv run python tests/test_zscript.py --update`.
6. Gate the behavior in the gameplay code, adding a replay check if a replay needs one.
7. Write an auto test in `tests/scripts/auto` that sets the rule both ways with `Game->FFRules[]`
   and checks each behavior. Auto tests run in a quest in the current format, where every compat
   rule is off unless the test turns it on.
8. Load a real quest from the version you're targeting with `zplayer -headless -dump-qrs <qst>` and
   confirm the rule is on. If the rule is keyed on an old version, add the quest to
   `test_compat_rules_survive_junk_rule_wipe` in `tests/test_zplayer.py`.
9. Run the whole replay suite and the uploaded replays.

If the fix also goes to 2.55:

- Use the `version_major >= 3` / `compareVer` layout in step 3, and `has_bug_fixed_in` for the
  replay check.
- Add the rule to `QRS_ADDED_IN_2_55_X` in `scripts/lint_zscript_versions.py`. The lint warns (in
  CI, on the run's summary) until the 2.55 pick is pushed.
- On 2.55, follow "The 2.55 branch" above.
