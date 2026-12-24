---
name: inspect-quest
description: Inspecting the data inside a quest file (.qst) with zplayer's dump and render commands - -dump-screen, -dump-region, -dump-dmaps, -dump-items, -dump-strings, -dump-qrs, -render-screen. Use to answer questions about a quest's screens (combos, flags, FFCs, warps, walkability, secrets, combo triggers), to find where a script is placed, to draw a screen, to check a route with a test-mode replay, or to diff the quest rules of two quest files for a compat bug report.
---

# Inspecting quest data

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

`-dump-items <qst>` prints every item as a line of JSON: its type, level, power, flags,
attributes, costs, what picking it up gives, and its action, pickup, sprite and weapon
scripts by name with their InitD. Fields that are unset are left out. It is long (often
over 60 KB), so filter it, by number or by name:

```bash
zplayer -headless -dump-items quest.qst | jq -c 'select(.index == 61)'
zplayer -headless -dump-items quest.qst | jq -c 'select(.name | test("frost"; "i"))'
```

InitD values are as stored, so times 10000 for a number. `flag1` to `flag15` and the
attributes mean something different for each item type; they are `Flags[]` and
`Attributes[]` in ZScript, which count from 0 (`flag1` is `Flags[0]`).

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
