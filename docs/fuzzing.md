# Fuzzing

Quests, saves, replays and music files all come from other people, so zplayer must survive any
bytes in them. These scripts run [libFuzzer](https://llvm.org/docs/LibFuzzer.html) with
AddressSanitizer against the code that reads them, and against the ZASM interpreter and JITs
(quests carry ZASM that is not validated beyond its jump targets).

The targets live in `src/zc/fuzz.cpp`, compiled into zplayer when CMake is configured with
`-DWANT_FUZZ=ON`. They run in process, so each input costs one load, not a process launch.

| Target  | Input                                                                                    |
|---------|------------------------------------------------------------------------------------------|
| `qst`   | A quest file (`loadquest`)                                                               |
| `sav`   | A save file                                                                              |
| `zplay` | A replay file                                                                            |
| `music` | First byte picks the decoder: 0 Ogg, 1 MP3 (both Allegro's acodec), 2 GME (.spc .nsf .gbs .vgm .gym), 3 MIDI |
| `zasm`  | Decoded into a ZASM script, run in a game of `playground.qst` by the interpreter, then by the optimizer and JIT |

## Running

Needs LLVM's clang (on macOS: `brew install llvm`; Apple's clang has no libFuzzer).

```sh
bash scripts/fuzzing/build_fuzzer.sh      # build_fuzz/zplayer
uv run python scripts/fuzzing/create_corpus.py  # seed inputs from tests/, in .tmp/fuzz/seeds
bash scripts/fuzzing/run_fuzzer.sh qst 4  # 4 parallel jobs; extra args go to libFuzzer
```

`run_fuzzer.sh` keeps going after a crash. Crashes are saved in `.tmp/fuzz/artifacts/<target>/`,
and the corpus it grows in `.tmp/fuzz/corpus/<target>/` (so a second run starts from where the
first left off). Add `-max_total_time=<seconds>` to stop on its own.

How fast a target runs depends mostly on how big its inputs are: `qst` takes 100 ms for a 7 MB
quest, and 7 ms for a 5 KB one. Two things help. A corpus that has grown large is worth shrinking
now and then to the smallest inputs that reach the same code:

```sh
bash scripts/fuzzing/minimize_corpus.sh qst
```

And a second run with a low limit on input size gets through many more inputs. It can't keep what
only the long inputs in the corpus reach, so run it next to one at the full limit (they share the
corpus):

```sh
MAX_LEN=262144 bash scripts/fuzzing/run_fuzzer.sh qst 4
```

Then group the crashes by where they happen:

```sh
uv run python scripts/fuzzing/triage.py qst
```

To reproduce one, run zplayer on it from the build folder (the target comes from an env var, as
libFuzzer reads the whole command line as its own):

```sh
cd build_fuzz
ZC_FUZZ=qst ./zplayer ../.tmp/fuzz/artifacts/qst/crash-...
```

For `zasm`, also set `ZC_FUZZ_ZASM_QST` to `tests/replays/playground/playground.qst` (the run and
triage scripts do), and `ZC_FUZZ_PRINT=1` to see the script an input decodes to.

## Running all the time

`run_forever.sh` is for a machine set aside for fuzzing. Each round it pulls, rebuilds, fuzzes
every target, and then runs `report_issues.py`, which opens an issue (labelled `fuzz`) in the
private [ZQuestClassic/fuzzing](https://github.com/ZQuestClassic/fuzzing) repo for each new crash.
Once a week it also shrinks the corpora. See [infra/README.md](../infra/README.md#fuzzing-crashes)
for why the repo is private, and how to close its issues.

Set it up in a clone of its own, on `main`:

```sh
brew install llvm uv gh
gh auth login  # an account that can open issues and labels in ZQuestClassic/fuzzing
bash scripts/fuzzing/run_forever.sh
```

It says what it's doing in `.tmp/fuzz/logs/run_forever.log`. It keeps the machine awake while it
runs (`caffeinate`), but a laptop still sleeps when its lid is closed.

A round is 6 hours by default. `music` fuzzes on two cores for the whole round, because it spends
its first half hour running its corpus again in one process. The other targets take turns on the
rest of the cores, each for its weight's share of the round: 135 minutes each for `qst` and
`zasm` (weight 3), and 45 minutes each for `sav` and `zplay` (weight 1). Each turn includes running
that target's corpus again, which takes a few minutes. These settings, from the environment,
change that:

| Setting | Default | What it does |
|---------|---------|--------------|
| `ROUND_MINUTES` | `360` | How long a round fuzzes for |
| `TARGETS` | `qst zasm sav zplay music` | Which targets to fuzz |
| `JOBS` | half the logical cores | How many fuzzing processes run at once |
| `WEIGHTS` | `qst=3 zasm=3` | Each target's share of a round, as `target=weight`. Targets not listed get 1 |
| `BESIDE` | `music` | Targets that fuzz for the whole round beside the others, rather than taking a turn. `""` for none |
| `BESIDE_JOBS` | `2` | How many of the `JOBS` each `BESIDE` target gets |
| `PULL` | `1` | `0` to fuzz what is checked out, rather than pulling first |
| `REPORT` | `1` | `0` to file nothing, `dry` to print what would be filed |
| `ISSUES` | `1` | `0` to keep each new crash's details on this machine rather than open an issue, without using GitHub |
| `ISSUES_REPO` | `ZQuestClassic/fuzzing` | Where to open issues. Keep it private |
| `MINIMIZE_DAYS` | `7` | How often to shrink the corpora |
| `ONCE` | `0` | `1` to stop after one round |

For example, to spend more time on scripts, and fuzz music in turn like the others:

```sh
WEIGHTS="qst=2 zasm=4 music=1" BESIDE="" bash scripts/fuzzing/run_forever.sh
```

Each issue holds a signature of the crash: its kind, and the functions and files at the top of its
stack. The next time a crash with that signature turns up, an open issue is left as it is, one
closed as completed is reopened, and one closed any other way (not planned, duplicate) is left
closed. So close the ones from asserts that only fire in this build as not planned. An issue closed
during a round isn't reopened by that round's crashes, which are from a build made before the fix:
their inputs are run again after the next round. Crashes that don't happen again when their input is
run alone, or only time out or run out of memory then, are only listed in the log. Small inputs are pasted into the issue; bigger ones stay in
`.tmp/fuzz/reported/<signature>/`. Crashes that have been dealt with move to
`.tmp/fuzz/artifacts-reported/`.

With `ISSUES=0`, nothing goes to GitHub. Each new crash's details and input go in
`.tmp/fuzz/reported/<signature>/` (`details.md` has what the issue would have said), and the log
lists them. A crash with a folder there isn't new: delete the folder to have it reported again.

To start it at login, save this as `~/Library/LaunchAgents/com.zquestclassic.fuzz.plist` (with the
path of your clone), then run `launchctl load ~/Library/LaunchAgents/com.zquestclassic.fuzz.plist`.
To change its settings, add an `EnvironmentVariables` dict of them (ex: `<key>JOBS</key><string>4</string>`):

```xml
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>Label</key><string>com.zquestclassic.fuzz</string>
    <key>ProgramArguments</key>
    <array>
        <string>/bin/bash</string>
        <string>/Users/you/ZQuestClassic/scripts/fuzzing/run_forever.sh</string>
    </array>
    <key>RunAtLoad</key><true/>
    <key>KeepAlive</key><true/>
    <key>StandardOutPath</key><string>/tmp/zc-fuzz.log</string>
    <key>StandardErrorPath</key><string>/tmp/zc-fuzz.log</string>
</dict>
</plist>
```

## Adding inputs

The corpus is stored with compression taken off (mutating compressed bytes rarely gets anywhere).
To add your own quests or saves, unpack them the same way:

```sh
ZC_FUZZ=unpack ./zplayer quest.qst ../.tmp/fuzz/corpus/qst/quest.qst
```

## Notes

- The build uses the `Asan` config, so asserts and DCHECKs are on. Some of those fire on bad input
  where a release build would handle it; check what the code does without the assert before
  calling it a bug.
- The `zasm` target makes ZASM the compiler never emits, and the engine aborts on some of it on
  purpose. Write those checks as `ZASM_CHECK`, `ZASM_DCHECK` or `ZASM_NOTREACHED` (`zc/scripting/zasm_check.h`):
  they are `CHECK`, `assert` and `NOTREACHED` in every other build, but in a fuzzing build they end
  the script run and the input is dropped, rather than reported as a crash. Where ending the run
  isn't possible (ex: after it is over) and the code handles the failure itself, use
  `ZASM_DCHECK_CONTINUE`: it only drops the input.
- Leak detection is off (`detect_leaks=0`): the loaders' globals make it noisy, and it is not what
  these look for.
- Some crashes only happen after earlier inputs in the same process (left over global state) and
  won't reproduce from the artifact alone. Their stacks are in the `-asan` folder next to the
  run's log in `.tmp/fuzz/logs/<target>/`: libFuzzer's own log keeps only the first line of each
  crash (timeouts included). The reports there don't name the input.
- The `zasm` target's jumps only go forward, it limits calls and never writes the `PC` register,
  so every script ends. Commands that touch files or the network, end the game, or run whole
  frames are left out.

## Future work

Fuzz more things: the ZScript compiler, and the ZASM target with quest debug data (the structured
function scopes it carries) and literals for `GOTOTABLE`/`GOTORANGES`.
