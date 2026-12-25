# Tests ZPlayer.
#
# To run:
#
#   uv run pytest tests/test_zplayer.py

import json
import os
import platform
import shutil
import sys
import tempfile
import unittest

from pathlib import Path

from common import main
from lib import auto_tests_qst, script_quest

script_dir = Path(os.path.dirname(os.path.realpath(__file__)))
root_dir = script_dir.parent

sys.path.append(str((root_dir / 'scripts').absolute()))
import run_target

CI = 'CI' in os.environ
is_mac = platform.system() == 'Darwin'


class TestZPlayer(unittest.TestCase):
    def setUp(self):
        self.maxDiff = None

    def test_zplayer(self):
        # The debugger tests play auto test replays.
        auto_tests_qst.ensure()
        run_target.check_run(
            'zplayer',
            ['-test-zc', str(root_dir / 'tests')],
        )

    def test_compat_rules_survive_junk_rule_wipe(self):
        # readrules zeroes a large range of the rule array for quests saved
        # before compatrule_version 27, so a compat rule set for old quests must
        # be applied after that wipe or it silently never takes effect. Load real
        # pre-2.55 quests and check that such rules are actually on.
        if 'emscripten' in str(run_target.get_build_folder()):
            raise unittest.SkipTest('skipping test because emscripten')
        if platform.system() == 'Windows':
            raise unittest.SkipTest('zplayer does not print to stdout on Windows')

        cases = [
            # 2.50.1 (build 28)
            ('new2013/new2013.qst', ['qr_TURN_WHILE_CHARGING_HAMMER 1', 'qr_OLD_250_ENEMY_SIDEVIEW_PLATFORM_HITBOX 1']),
            # 2.10
            ('hero_of_dreams/hero_of_dreams.qst', ['qr_OLD_210_HAMMER_POUND_REACH 1']),
        ]
        for qst, expected_lines in cases:
            with self.subTest(msg=qst):
                p = run_target.check_run(
                    'zplayer',
                    ['-headless', '-dump-qrs', str(root_dir / 'tests/replays' / qst)],
                )
                lines = p.stdout.splitlines()
                for expected in expected_lines:
                    self.assertIn(expected, lines)

    def test_on_death_script_after_animation(self):
        # 'Instant Reload/Continue On Death' used to skip an onDeath script set to run after the
        # death animation.
        for qr in ['qr_INSTANT_CONTINUE', 'qr_INSTANT_RESPAWN']:
            with self.subTest(msg=qr):
                lines = script_quest.run_script(
                    'on_death',
                    """
                    global script onContGame
                    {
                        void run()
                        {
                            printf("continued\\n");
                            Game->Exit();
                        }
                    }

                    generic script Test
                    {
                        void run()
                        {
                            Game->FFRules[qr_ONDEATH_RUNS_AFTER_DEATH_ANIM] = true;
                            Game->FFRules[INSTANT_QR] = true;
                            Hero->HP = 0;
                        }
                    }

                    hero script onDeath
                    {
                        void run()
                        {
                            Waitframes(10);
                            printf("onDeath\\n");
                            if (Game->FFRules[qr_INSTANT_RESPAWN])
                                Game->Exit();
                        }
                    }
                    """.replace('INSTANT_QR', qr),
                )
                expected = ['onDeath']
                if qr == 'qr_INSTANT_CONTINUE':
                    expected.append('continued')
                self.assertEqual(lines, expected)

    def test_dump_screen_trigger_graph(self):
        # The graph the editor's Combo Triggers diagram draws, from the trigger example quest.
        if 'emscripten' in str(run_target.get_build_folder()):
            raise unittest.SkipTest('skipping test because emscripten')
        if platform.system() == 'Windows':
            raise unittest.SkipTest('zplayer does not print to stdout on Windows')

        qst = root_dir / 'resources/quests/examples/trigger_example.qst'

        def dump(screen):
            p = run_target.check_run(
                'zplayer', ['-headless', '-dump-screen', str(qst), '0', str(screen)]
            )
            return json.loads(p.stdout)['trigger_graph']

        def card(graph, cid):
            return next(c for c in graph['cards'] if c['combo'] == cid)

        def hub_names(graph, trigger):
            return [graph['hubs'][link['hub']] for link in trigger['links']]

        # Screen 02: eight floor switches fire sixteen shooters through copycats 1 to 8. Each
        # setup only differs in its copycat, so they fold into one switch and one shooter.
        graph = dump(2)
        switch = card(graph, 5136)
        shooter = card(graph, 5172)
        self.assertEqual(switch['count'], 8)
        self.assertEqual(shooter['count'], 16)
        self.assertEqual(hub_names(graph, switch['triggers'][0]), ['Copycats 1-8'])
        self.assertEqual(hub_names(graph, shooter['triggers'][0]), ['Copycats 1-8'])
        self.assertTrue(switch['triggers'][0]['links'][0]['writes'])
        self.assertFalse(shooter['triggers'][0]['links'][0]['writes'])
        self.assertIn('Activate Copycats 1-8', switch['triggers'][0]['effects'])
        self.assertTrue(switch['triggers'][0]['keeps_firing'])
        # The pressed switch isn't placed on the screen, only reached by the combo change.
        pressed = graph['cards'][switch['triggers'][0]['changes_to']]
        self.assertEqual(pressed['combo'], 5137)
        self.assertEqual(pressed['placements'], [])
        chain = [graph['cards'].index(switch), graph['cards'].index(pressed)]
        self.assertIn(chain, [c[:2] for c in graph['chains']])
        # The released switches change back into switches labeled "Step -> CopyCat 1" to "8".
        # Folded together, the summary can't name one of them.
        released = graph['cards'][pressed['triggers'][0]['changes_to']]
        self.assertEqual(released['count'], 8)
        self.assertEqual(released['triggers'][0]['effects'], ['Change combo by -2'])
        # The locked door sets the ExDoor that also opens it.
        door = card(graph, 5000)
        self.assertEqual(hub_names(graph, door['triggers'][0]), ['ExDoor Right 1'])
        link = door['triggers'][0]['links'][0]
        self.assertTrue(link['writes'] and link['reads'])

        # Screen 12: the torch puzzle, on layer 1.
        graph = dump(18)
        unlit = card(graph, 5364)
        self.assertEqual(unlit['placements'][0]['layer'], 1)
        self.assertEqual(unlit['triggers'][0]['notes'], ['Contributes to Trigger Group 0'])
        lit = graph['cards'][unlit['triggers'][1]['changes_to']]
        self.assertEqual(lit['combo'], 5365)
        self.assertEqual(hub_names(graph, lit['triggers'][1]), ['Trigger Group 0', 'Secrets'])
        # A crystal block reads the GlobalState through a condition.
        self.assertEqual(hub_names(graph, card(graph, 5344)['triggers'][0]), ['GlobalState 0'])

    def test_dump_screen_reachable_combos(self):
        # Combos a screen doesn't start with, but that its combos turn into during play.
        if 'emscripten' in str(run_target.get_build_folder()):
            raise unittest.SkipTest('skipping test because emscripten')
        if platform.system() == 'Windows':
            raise unittest.SkipTest('zplayer does not print to stdout on Windows')

        qst = root_dir / 'resources/quests/examples/trigger_example.qst'

        def reachable(screen):
            p = run_target.check_run(
                'zplayer', ['-headless', '-dump-screen', str(qst), '0', str(screen)]
            )
            dump = json.loads(p.stdout)
            return dump, {c['combo']: c for c in dump['reachable_combos']}

        # Screen 02: the floor switch's trigger changes it into the pressed switch, which has
        # triggers of its own.
        dump, combos = reachable(2)
        self.assertEqual(
            combos[5137]['from'], [{'combo': 5136, 'how': 'Trigger changes combo by 1'}]
        )
        self.assertIn('5137', dump['combo_triggers'])

        # Screen 18: bushes are cut into the next combo, and leave a combo when lifted. Neither
        # is a combo trigger.
        dump, combos = reachable(0x18)
        self.assertEqual(combos[5633]['from'], [{'combo': 5632, 'how': 'Bush->Next'}])
        self.assertIn({'combo': 5632, 'how': 'Lifting leaves'}, combos[245]['from'])

    def test_dump_screen_secrets(self):
        # What triggers a screen's secrets, and what changes when they do.
        if 'emscripten' in str(run_target.get_build_folder()):
            raise unittest.SkipTest('skipping test because emscripten')
        if platform.system() == 'Windows':
            raise unittest.SkipTest('zplayer does not print to stdout on Windows')

        def dump(qst, map, screen):
            p = run_target.check_run(
                'zplayer', ['-headless', '-dump-screen', str(qst), str(map), str(screen)]
            )
            return json.loads(p.stdout)

        # The first quest's first bombable wall: bombing it opens a cave.
        d = dump(root_dir / 'tests/replays/classic_1st/classic_1st.qst', 0, 1)
        self.assertEqual(
            d['secrets_triggered_by'],
            [
                {
                    'kind': 'flag',
                    'flag': 6,
                    'flag_name': 'Bomb Trigger (Any)',
                    'cause': 'Hitting one with that weapon',
                    'positions': [{'layer': 0, 'pos': 25, 'x': 9, 'y': 1}],
                }
            ],
        )
        [change] = d['secret_changes']
        self.assertEqual(change['pos'], 25)
        self.assertEqual(change['becomes_type_name'], 'Cave (Walk Down) [A]')
        # A pushed block doesn't open it: only flags 16 to 31 change then.
        self.assertEqual(change['becomes_when_only_16_31'], change['combo'])

        # A first-quest dungeon room: pushing the block reveals the hidden stairs.
        d = dump(root_dir / 'tests/replays/classic_1st/classic_1st.qst', 1, 5)
        [source] = d['secrets_triggered_by']
        self.assertEqual(source['flag_name'], 'Push Block (4-Way, Trigger)')
        self.assertEqual(source['positions'], [{'layer': 0, 'pos': 87, 'x': 7, 'y': 5}])
        self.assertEqual(
            source['notes'], ["Reveals the screen's hidden stairs instead of triggering its secrets"]
        )
        [stairs] = d['secret_changes']
        self.assertTrue(stairs['hidden_stairs'])
        self.assertEqual((stairs['x'], stairs['y']), (13, 2))
        self.assertEqual(stairs['becomes_type_name'], 'Stairs [A]')

        # The torch puzzle: lighting the torches (a trigger group) triggers the secrets, which
        # open the way on the right ("Secret Tile 00").
        d = dump(root_dir / 'resources/quests/examples/trigger_example.qst', 0, 0x12)
        [source] = d['secrets_triggered_by']
        self.assertEqual(source['kind'], 'combo_trigger')
        self.assertEqual(source['combo'], 5365)
        self.assertEqual(source['causes'], ['Trigger Group 0 < 1'])
        changes = [c for c in d['secret_changes'] if c['flag_name'] == 'Secret Tile 00']
        self.assertEqual([c['pos'] for c in changes], [31, 47])
        self.assertNotIn('becomes_when_only_16_31', changes[0])

    def test_dump_screen_layers_and_walkability(self):
        if 'emscripten' in str(run_target.get_build_folder()):
            raise unittest.SkipTest('skipping test because emscripten')
        if platform.system() == 'Windows':
            raise unittest.SkipTest('zplayer does not print to stdout on Windows')

        def dump(qst, map, screen):
            p = run_target.check_run(
                'zplayer', ['-headless', '-dump-screen', str(qst), str(map), str(screen)]
            )
            return json.loads(p.stdout)

        # The torch puzzle's torches are on layer 1.
        d = dump(root_dir / 'resources/quests/examples/trigger_example.qst', 0, 0x12)
        torches = [c for c in d['layer_combos'] if c['type_name'] == 'Torch']
        self.assertTrue(torches)
        self.assertTrue(all(c['layer'] == 1 for c in torches))

        # One character per quarter of a combo. The first quest's bombable wall at (9, 1) is
        # solid.
        d = dump(root_dir / 'tests/replays/classic_1st/classic_1st.qst', 0, 1)
        grid = d['walkability']
        self.assertEqual(len(grid), 22)
        self.assertTrue(all(len(row) == 32 for row in grid))
        self.assertEqual(grid[2][18:20], '##')
        self.assertEqual(set(''.join(grid)) - set(d['walkability_legend']), set())

        # A first-quest dungeon room with a locked door at the top: the door is in place, and
        # solid, as when the hero enters the room.
        d = dump(root_dir / 'tests/replays/classic_1st/classic_1st.qst', 1, 115)
        self.assertEqual(d['doors'][0], {'side': 'up', 'door': 2, 'door_name': 'Locked'})
        self.assertEqual(d['walkability'][2][14:18], '####')
        self.assertEqual(d['walkability'][20][14:18], '....')

    def test_dump_screen_names(self):
        # Screen flags and scripts by name, and where secrets carry over to.
        if 'emscripten' in str(run_target.get_build_folder()):
            raise unittest.SkipTest('skipping test because emscripten')
        if platform.system() == 'Windows':
            raise unittest.SkipTest('zplayer does not print to stdout on Windows')

        def dump(qst, map, screen):
            p = run_target.check_run(
                'zplayer', ['-headless', '-dump-screen', str(qst), str(map), str(screen)]
            )
            return json.loads(p.stdout)

        d = dump(root_dir / 'resources/quests/examples/trigger_example.qst', 0, 4)
        self.assertEqual(d['flag_names'], ['wfDOWN'])
        self.assertIsNone(d['carryover'])
        self.assertEqual(d['script_name'], '')

        d = dump(root_dir / 'tests/replays/playground/playground.qst', 0, 0)
        ffc = next(f for f in d['ffcs'] if f['script'])
        self.assertEqual(ffc['script_name'], 'CircularMotion')

    def test_maze_flags_are_not_gravity(self):
        # The custom gravity flag used to be the same bits as the two maze flags. Older quests
        # with just maze flags should still load with no custom gravity.
        if 'emscripten' in str(run_target.get_build_folder()):
            raise unittest.SkipTest('skipping test because emscripten')
        if platform.system() == 'Windows':
            raise unittest.SkipTest('zplayer does not print to stdout on Windows')

        def flag_names(map, screen):
            qst = root_dir / 'tests/replays/z3/z3.qst'
            p = run_target.check_run(
                'zplayer', ['-headless', '-dump-screen', str(qst), str(map), str(screen)]
            )
            return json.loads(p.stdout)['flag_names']

        self.assertEqual(flag_names(19, 58), ['fMAZE', 'fMAZE_CAN_GET_LOST'])
        self.assertEqual(flag_names(19, 110), ['fMAZE', 'fMAZE_CAN_GET_LOST', 'fMAZE_LOOPY'])

    def test_dump_strings(self):
        if 'emscripten' in str(run_target.get_build_folder()):
            raise unittest.SkipTest('skipping test because emscripten')
        if platform.system() == 'Windows':
            raise unittest.SkipTest('zplayer does not print to stdout on Windows')

        qst = root_dir / 'tests/replays/classic_1st/classic_1st.qst'
        p = run_target.check_run('zplayer', ['-headless', '-dump-strings', str(qst)])
        strings = [json.loads(line) for line in p.stdout.splitlines()]
        self.assertEqual(
            strings[0],
            {'index': 1, 'next': 0, 'text': "  IT'S DANGEROUS TO GO      ALONE! TAKE THIS."},
        )

    def test_dump_items(self):
        if 'emscripten' in str(run_target.get_build_folder()):
            raise unittest.SkipTest('skipping test because emscripten')
        if platform.system() == 'Windows':
            raise unittest.SkipTest('zplayer does not print to stdout on Windows')

        qst = root_dir / 'tests/replays/classic_1st/classic_1st.qst'
        p = run_target.check_run('zplayer', ['-headless', '-dump-items', str(qst)])
        items = {item['index']: item for item in map(json.loads, p.stdout.splitlines())}

        bomb = items[3]
        self.assertEqual(bomb['name'], 'Bomb (Normal)')
        self.assertEqual(bomb['type_name'], 'Bombs')
        self.assertEqual(bomb['flags'], ['gamedata'])
        self.assertEqual(
            bomb['costs'], [{'amount': 1, 'counter': 2, 'counter_name': 'Bombs', 'timer': 0}]
        )

        # Rupees are added to the counter gradually, which is packed into the amount.
        self.assertEqual(items[1]['pickup_counter']['amount'], 5)
        self.assertTrue(items[1]['pickup_counter']['gradual'])

    def test_render_screen(self):
        if 'emscripten' in str(run_target.get_build_folder()):
            raise unittest.SkipTest('skipping test because emscripten')

        qst = root_dir / 'tests/replays/classic_1st/classic_1st.qst'

        def png_size(path):
            data = path.read_bytes()
            self.assertEqual(data[:8], b'\x89PNG\r\n\x1a\n')
            return int.from_bytes(data[16:20], 'big'), int.from_bytes(data[20:24], 'big')

        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / 'screen.png'
            run_target.check_run('zplayer', ['-headless', '-render-screen', str(qst), '0', '119', str(out)])
            self.assertEqual(png_size(out), (256, 176))

            # Nothing left uninitialized changes what is drawn from one run to the next.
            again = Path(tmp) / 'again.png'
            run_target.check_run('zplayer', ['-headless', '-render-screen', str(qst), '0', '119', str(again)])
            self.assertEqual(out.read_bytes(), again.read_bytes())

            # The overlay is drawn at twice the size.
            out = Path(tmp) / 'overlay.png'
            run_target.check_run(
                'zplayer',
                ['-headless', '-render-screen', str(qst), '0', '1', str(out), '-render-overlay'],
            )
            self.assertEqual(png_size(out), (512, 352))

    def test_dump_region_trigger_graph(self):
        # How screens are found in a scrolling region. What links them is covered by the
        # trigger_graph tests of -test-zc.
        if 'emscripten' in str(run_target.get_build_folder()):
            raise unittest.SkipTest('skipping test because emscripten')
        if platform.system() == 'Windows':
            raise unittest.SkipTest('zplayer does not print to stdout on Windows')

        qst = root_dir / 'tests/replays/z3/z3.qst'

        def dump(command, screen):
            p = run_target.check_run(
                'zplayer', ['-headless', command, str(qst), '1', str(screen)]
            )
            return json.loads(p.stdout)

        # Map 1's 4x6 region in the top-left corner, with one chest.
        region = [x + y * 16 for y in range(6) for x in range(4)]
        whole = dump('-dump-region', 0x22)
        self.assertEqual(whole['screens'], region)
        chest = whole['trigger_graph']['cards'][0]
        self.assertEqual(chest['combo'], 4032)
        self.assertEqual(chest['screen'], 0x21)
        self.assertEqual(chest['placements'][0]['screen'], 0x21)
        # Of one of its screens, the chest is only there.
        self.assertEqual(dump('-dump-screen', 0x21)['region'], region)
        self.assertEqual(len(dump('-dump-screen', 0x21)['trigger_graph']['cards']), 1)
        self.assertEqual(dump('-dump-screen', 0x22)['trigger_graph']['cards'], [])
        # A screen in no region is its own.
        self.assertEqual(dump('-dump-region', 4)['screens'], [4])
        self.assertNotIn('region', dump('-dump-screen', 4))

    def test_non_ascii_quest_path(self):
        # On Windows, narrow-char APIs (argv, fopen, ...) read paths in the process code
        # page, which src/windows.manifest sets to UTF-8. Without it these fail to load:
        # 'クエスト' isn't in any Western code page.
        if 'emscripten' in str(run_target.get_build_folder()):
            raise unittest.SkipTest('skipping test because emscripten')

        with tempfile.TemporaryDirectory() as tmp:
            for folder in ['Créateur', 'クエスト']:
                with self.subTest(msg=folder):
                    qst = Path(tmp) / folder / 'playground.qst'
                    qst.parent.mkdir()
                    shutil.copy(root_dir / 'tests/replays/playground/playground.qst', qst)
                    run_target.check_run('zplayer', ['-headless', '-dump-qrs', str(qst)])

    def test_base_test_runner(self):
        if 'emscripten' in str(run_target.get_build_folder()):
            raise unittest.SkipTest('skipping test because emscripten')

        run_target.check_run('base_test_runner', [])


if __name__ == '__main__':
    main()
