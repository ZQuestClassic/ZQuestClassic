# ZQuest Classic

ZQuest Classic (ZC) is a game engine for creating 2D zelda-like games.

## Source Code Layout

This describes the layout of code inside `src/`. ZQuest Classic is a game runtime (ZC) and a quest editor (ZQuest).

```
src/
├── core/          Quest data structures & serialization: qst.cpp is top-level .qst file I/O,
│                  qst_*.cpp serialization per domain (combos, maps, items, dmaps, ...)
├── zc/            Game runtime (zplayer): zelda.cpp main game loop, hero.cpp, guys.cpp
│                  (enemy AI), ffscript.cpp (script integration), scripting/jit/ (script JIT;
│                  per-platform backends jit_x64/a64/wasm/none), zasm_* (bytecode optimization
│                  pipeline), saves.cpp, replay.cpp, script_debug.cpp, debugger/ (VM debugger),
│                  dialog/ (player-only dialogs)
├── zq/            Quest editor (zeditor): zq_class.cpp main editor class, render*.cpp,
│                  autocombo/ pattern generators, package.cpp quest packaging, dialog/
│                  (editor-only dialogs)
├── parser/        ZScript compiler (zscript): ffscript.lpp/.ypp flex/bison grammar, AST +
│                  visitors, SemanticAnalyzer, BuildVisitors (codegen), LibrarySymbols
│                  (built-in declarations), DocVisitor/MetadataVisitor (docs/metadata)
├── components/    Reusable subsystems: zasm/ (bytecode VM: eval.cpp interpreter, table.cpp
│                  opcode table), sound/ (midi, zcmusic, zcmixer), worker_pool/
├── dialog/        Dialog boxes used by more than one app, built with gui/ — see dialog/README.md
├── gui/           Low-level widget system + declarative builder API — see gui/README.md
├── base/          General utilities (util, containers, version, http, ints.h)
├── zalleg/        Thin Allegro 5 wrapper (rendering, colors, menus, packfile I/O)
├── launcher/      Launcher app (zlauncher)
└── ...            Other small modules: test_runner, zconsole (logging), zupdater,
                   al5_img (image loading), metadata, standalone
```

Dependencies flow roughly as:

- `zc/` and `zq/` both depend on `core/` for shared quest data structures.
- `dialog/` provides UI shared by the apps, built on top of `gui/`. A dialog only one app
  uses lives in that app instead (`zq/dialog/`, `zc/dialog/`).
- `parser/` compiles ZScript source → bytecode fed into `components/zasm/` and `zc/`'s VM/JIT.
- `base/` and `zalleg/` are low-level helpers used everywhere.

### Notable top-level `src/` files

Large or important files that live directly in `src/` rather than a subdirectory:

| File | Purpose |
|------|---------|
| `subscr.cpp/.h` (~1 MB) | Subscreen/HUD system |
| `new_subscr.cpp/.h` | Rewrite of the subscreen system |
| `tiles.cpp/.h` | Tile graphics and manipulation |
| `sprite.cpp/.h` | Sprite base class and rendering |
| `items.cpp/.h` | Item pickups and inventory |
| `defdata.cpp/.h` (~350 KB) | Default data for all object types |
| `gamedata.cpp/.h` | Player save/game state |
| `ffc.cpp/.h` | Free-form combos (animated tile objects) |
| `slopes.cpp/.h` | Slope geometry and collision |
| `pal.cpp/.h` | Palette management |
| `advanced_music.cpp/.h` | Tracker-style music system |
| `music_playback.cpp/.h` | Music playback coordination |
| `zcsfx.cpp/.h` | Sound effects |

## Building

```bash
# configure build folder (if not already present)
cmake -B build -S . # build within your worktree

# build
cmake --build build --config Release -t all copy_resources
```

Common cmake targets are: zplayer zeditor zscript base_test_runner

## Building (web version)

```sh
# setup emsdk tools
source ~/tools/emsdk/emsdk_env.sh
# configure build_emscripten folder
bash scripts/configure_emscripten.sh
# build
cmake --build build_emscripten --config Release -t web
```

## Replays

You can run a small, quick set of replays like this:

```bash
python tests/run_replay_tests.py --filter playground --filter auto/ --filter z3 --filter misc --build_folder build/Release
```

where the builder folder is a path to where the zplayer executable is.

You can run other replays too, but they take awhile. So it's best to run these shorter ones.

When running `zplayer` or `zeditor` directly (e.g. to run a single replay outside the
test harness), always pass `-headless`, and give replay paths as absolute paths.

## Changing gameplay

Before changing gameplay in `zplayer`, read `docs/compatibility.md`. It explains when a
change needs a compat rule, a replay version check, a section version change, or nothing,
so that old quests and replays keep working.

## Inspecting quest data

`zplayer` has commands that dump quest data, and one that draws a screen.

`-dump-screen <qst> <map> <screen>` prints one screen as JSON: every non-empty position
with its combo, combo type, screen flag and the combo's *own* inherent flag (all with
human-readable names), the same for layers 1 to 6 (`layer_combos`), plus screen flags (and
`flag_names`), the secret combo table, the screen's script, and FFCs.
`<map>` counts from 0 (the editor's map 1 is 0), and both numbers are decimal: the editor's
screen 0x21 is 33 (`0x21` is read as 0).

```bash
build/Release/zplayer -headless -dump-screen /abs/path/quest.qst 6 50 | jq .
```

Each FFC entry also carries its script id, InitD and velocity, so a script placement can
be located by dumping screens and filtering on `script`. It also has the FFC's flags by
name (changers included), and both its `effect_width/height` (the editor's "Combo W./H.",
the pixel area where its combo type acts) and its drawn `tile_width/height` - a mismatch
there is the usual cause of "my FFC doesn't hurt / isn't solid".

`tile_warps` / `side_warps` give each warp's type, destination dmap and screen, and which
of the destination's `warp_returns` squares it arrives on. A destination return square left
at 0,0 is the usual cause of "the warp puts me in the top-left corner". The warp's screen
is relative to the dmap: add the dmap's `xoff` (from `-dump-dmaps`) for non-overworld dmaps.

`walkability` is the screen as the hero walks it on entry, one character per quarter of a
combo (32 across, 22 down), from layers 0 to 2 (bridges and liquid included), solid FFCs,
and the dungeon doors (`doors`) of the dmap the screen is on (`dmap`); `walkability_legend`
says what each character means. The hero collides with the lower half of its 16x16 box, so
one row of `.` is a wide enough corridor left to right, while going up or down takes two
columns.

`reachable_combos` lists the combos that the placed ones can turn into during play (cutting
a bush, opening a chest, a trigger that changes the combo, ...), with the combo each comes
from. A floor switch under a pot is only in here.

`secrets_triggered_by` lists the known things that can trigger the screen's secrets: step
combos (on layer 0 or an FFC, placed or reachable), combo triggers, weapon/whistle flags,
push blocks (block triggers and the "Push ..., Trigger" flags), the enemies-cleared and
item screen flags, enemies with the Trigger Secrets defense, strings with the secrets SCC
(the screen's, signposts', triggers'), scripts whose code can trigger secrets, and
`carryover` from other screens. A flag position marked `changes` is Trigger->Self: hitting
it only changes that position. `notes` say when only flags 16 to 31 change, or when a push
reveals the hidden stairs instead.

`secret_changes` is what every position and FFC becomes when the secrets trigger - each
layer uses its own layer screen's secret combos, and `steps` shows a position that changes
twice in one trigger. `becomes_when_only_16_31` is where a position ends up instead when
only flags 16 to 31 change (a push block triggered the secrets), if that's different; its
own combo means it doesn't change then. The hidden stairs are in here too
(`hidden_stairs`). When "how does this door open?" is the question, start here.

Neither knows what a script does at run time, only whether it can trigger secrets at all,
and a `carryover` from another screen only happens once that screen's secrets are triggered
permanently (or if both are in the same scrolling region). The top-level `carryover` is
the other way: the screen this one's states carry over to.

`combo_triggers` holds a readable summary of the triggers on every combo the screen uses
or can turn into (positions on every layer, FFCs, secret combos, reachable combos), keyed
by combo id. A screen that keeps doing something on its own (say, replaying the secret
sound every frame) is often a trigger that fires without a weapon, like a trigger-group
condition that is always true.

`-dump-region <qst> <map> <screen>` prints the `trigger_graph` of every screen in that
screen's scrolling region, the same as the editor's Combo Triggers diagram with `Whole Region`.
`-dump-screen`'s `trigger_graph` is just its own screen, with an `elsewhere` list of the combos
on the region's other screens that share its copycats and trigger groups.

`-dump-dmaps <qst>` prints one line per dmap (`index map=N level=N type=N xoff=N name=...`),
which is how to find the dmap to start a test-mode replay on for a given map.

`-dump-strings <qst>` prints every string as a line of JSON (`index`, `next`, `text` with
its SCCs), for finding what a sign or NPC says from the string number in its script's InitD.

`-render-screen <qst> <map> <screen> <out.png>` draws the screen's layers and FFCs as the
game would on entry (dungeon doors in place, nothing that only the Lens of Truth shows),
in the palette of the first dmap that shows it (`-render-dmap N` picks another). It uses
the map view's drawing code, so the layer order follows the quest's rules (old draw order,
background layers, ...). `-render-overlay` draws it at twice the size with the walkability
marked over it (solid tinted red, liquid blue, pits black, damaging combos orange, push
blocks yellow, warps magenta) and the positions secrets change outlined green.

To check that a route works, write a test-mode replay and step it through. A cheat step
puts the hero anywhere on the screen, instantly; the arguments are pixels times 10000:

```
X 120 HeroPosition 480000 320000
```

`-dump-qrs <qst>` prints every quest rule as `qr_NAME 0|1`, with the quest's version on
stderr. This is the fastest way to chase a `[compat]` bug report where a quest behaves
differently after being resaved in an older version - dump both files and diff the rule
sets, and the culprit falls out:

```bash
diff <(zplayer -headless -dump-qrs quest.qst) \
     <(zplayer -headless -dump-qrs quest_resaved_in_2.50.2.qst)
```

Build numbers for the legacy versions are in the `getVerStr` switch in
`src/core/zdefs.cpp`. Note that they do not uniquely identify a release - 2.53.0 final
and every 2.53.1 build are all build 33.

## Commit messages

The changelog is built from commit messages, so keep these rules in mind:

* Summarize the issue / feature succintly and without using implementation specifics like variable names
* Wrap the commit body at the conventional 72 columns.
* For any implementation-specific details, first add a line "end changelog" (surrounded by blank lines); then provide the technical details, if relevant. Try not to be too wordy.
* If there are no user-facing changes, you can also add a ! and the entire commit will be hidden from the changelog. Ex: "fix(zc)!: ..."
* Also add a ! when a fix is for a bug that was introduced in a prerelease version (i.e. it never shipped in a final release): users of final releases never saw the bug, so the fix doesn't belong in the changelog. Still include the "Regressed in ..." citation.
* Use the correct scope: `zq` for editor changes, `zc` for player changes, `zscript` for scripting changes (even if in the zplayer runtime scripting engine), and none if it touches multiple components. A commit-msg hook enforces the valid scopes — see `scripts/git_hooks/common.py` for the full list.
* If a commit fixes a bug, the last changelog line of the message should cite when the bug was introduced. Ex: `Regressed in 3.0.0-prerelease.134+2025-09-28 (fae2ad2b).` - where the first part is the first released version that has the bug, and the second part is the short hash of the commit that introduced it. By "last changelog line" that means before any "end changelog" line. If the bug existed with the introduction of the feature (so not really a regression), instead say "Bug introduced when ... was added in 3.0.0-prerelease.134+2025-09-28 (fae2ad2b)."
* If there is a Discord thread associated with the commit, end the commit message with it like this: `Discord: https://discord.com/channels/876899628556091432/1519766866027872347`. There should be an empty line before it.

## Working on releases/2.55

Use a git worktree for releases/2.55 work (like cherry-picks) instead of switching the main checkout, unless explicitly told otherwise:

```bash
# create it if it doesn't exist yet
git worktree add ../ZQuestClassic-2.55 releases/2.55
```

Then run all 2.55 git/build/test commands from that worktree. The `build_255` folder in the main checkout is a build dir configured for the 2.55 branch; a worktree should get its own build folder.

## Misc.

* Never use sub-agents, unless explicitly asked to by the user.

## Discord

Run `scripts/threads.py` to read a Discord thread conversation. The thread id is the last segment of the thread's URL - for example, to read https://discord.com/channels/876899628556091432/1529206920379105291 run:

> python scripts/threads.py show 1529206920379105291

The script needs the `discord.py` package, and a Discord bot token in either the `ZC_DISCORD_API_KEY` env var or a `~/.zc_discord_key` file (just the token).
