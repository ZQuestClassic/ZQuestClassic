# Checks the command routing table against the commands each file in
# src/zc/scripting/types/ handles.
#
# A ZASM command that run_script_int does not handle itself goes to its default
# case, which looks the command up in command_routing_table (built by
# getEngineSubsystemForCommand, in src/zc/scripting/types.cpp) and calls that
# subsystem's `*_run_command` function. A command handled by a `*_run_command`
# function but missing from the table stops the script with "Invalid ZASM
# command".
#
# This reads the source files, so it needs no build.

import re
import unittest

from pathlib import Path

from common import main

root_dir = Path(__file__).parent.parent
types_dir = root_dir / 'src/zc/scripting/types'


def function_body(src: str, signature_pattern: str, end: str = '\n}\n') -> str:
    """Returns the body of the one function in src whose signature matches."""
    matches = list(re.finditer(signature_pattern + r'\s*\n\{', src))
    assert len(matches) == 1, f'expected one match for {signature_pattern}'
    start = matches[0].end()
    return src[start : src.index(end, start)]


def read_commands() -> set[str]:
    """Returns the names of all ZASM commands (the ASM_DEFINE enum)."""
    src = (root_dir / 'src/components/zasm/defines.h').read_text()
    body = function_body(src, r'enum ASM_DEFINE', end='\n};\n')
    return set(re.findall(r'^\s*([A-Z_][A-Z0-9_]*)\s*(?:=[^,\n]*)?,', body, re.M))


def read_routing() -> dict[str, str]:
    src = (root_dir / 'src/zc/scripting/types.cpp').read_text()
    body = function_body(
        src, r'constexpr EngineSubsystem getEngineSubsystemForCommand\(int command\)'
    )
    routing = {}
    pending = []
    for line in body.splitlines():
        if m := re.match(r'\s*case\s+(\w+)\s*:', line):
            pending.append(m.group(1))
        elif m := re.search(r'return\s+EngineSubsystem::(\w+)', line):
            for command in pending:
                routing[command] = m.group(1)
            pending = []
    return routing


def read_handled(commands: set[str]) -> dict[str, set[str]]:
    """Returns the commands each subsystem's `*_run_command` function handles."""
    handled = {}
    for path in types_dir.glob('*.cpp'):
        src = path.read_text()
        for m in re.finditer(
            r'^std::optional<int32_t> (\w+)_run_command\(word command\)$', src, re.M
        ):
            body = function_body(src, re.escape(m.group(0)))
            # Ignore the cases of a nested switch on something other than the command.
            labels = set(re.findall(r'\bcase\s+(\w+)\s*:', body))
            handled[m.group(1)] = labels & commands
    return handled


def read_dispatched() -> dict[str, str]:
    """Returns the subsystems scripting_engine_run_command dispatches, each with the
    function it calls."""
    src = (root_dir / 'src/zc/scripting/types.cpp').read_text()
    signature = r'std::optional<int32_t> scripting_engine_run_command\(word command\)'
    body = function_body(src, signature)
    return dict(
        re.findall(
            r'case EngineSubsystem::(\w+): return (\w+)_run_command\(command\);', body
        )
    )


def read_run_script_int_commands(commands: set[str]) -> set[str]:
    """Returns the commands run_script_int's own switch handles."""
    src = (root_dir / 'src/zc/ffscript.cpp').read_text()
    body = function_body(
        src, r'int32_t run_script_int\(JittedScriptInstance\* j_instance\)'
    )
    return set(re.findall(r'^\t\t\tcase\s+(\w+)\s*:', body, re.M)) & commands


class TestCommandRouting(unittest.TestCase):
    def setUp(self):
        self.commands = read_commands()
        self.routing = read_routing()
        self.handled = read_handled(self.commands)

    def test_parsing(self):
        # Guards against the parsing above silently finding nothing.
        self.assertGreater(len(self.commands), 1000)
        self.assertGreater(len(self.routing), 100)
        self.assertIn('npc', self.handled)
        self.assertIn('NPCNAME', self.handled['npc'])
        self.assertEqual(self.routing.get('NPCNAME'), 'npc')

    def test_handled_commands_are_routed(self):
        failures = []
        for subsystem, handled in sorted(self.handled.items()):
            for command in sorted(handled):
                routed = self.routing.get(command)
                if routed != subsystem:
                    failures.append(
                        f'{command} is handled by {subsystem}_run_command, but '
                        'getEngineSubsystemForCommand (src/zc/scripting/types.cpp) '
                        f'routes it to {routed or "nothing"}'
                    )
        self.assertEqual(failures, [], '\n' + '\n'.join(failures))

    def test_routed_commands_are_handled(self):
        failures = []
        for command, subsystem in sorted(self.routing.items()):
            if command not in self.commands:
                failures.append(
                    f'{command} in getEngineSubsystemForCommand is not a ZASM command'
                )
            elif command not in self.handled.get(subsystem, set()):
                failures.append(
                    f'{command} is routed to {subsystem}, but '
                    f'{subsystem}_run_command does not handle it'
                )
        self.assertEqual(failures, [], '\n' + '\n'.join(failures))

    def test_every_run_command_is_dispatched(self):
        dispatched = read_dispatched()
        for subsystem, function in dispatched.items():
            self.assertEqual(subsystem, function)
        self.assertEqual(sorted(dispatched), sorted(self.handled))

    def test_routed_commands_reach_the_routing_table(self):
        # run_script_int only consults the routing table for commands its own switch
        # doesn't handle, so a routed command that it handles too never reaches its
        # *_run_command.
        both = sorted(set(self.routing) & read_run_script_int_commands(self.commands))
        self.assertEqual(
            both,
            [],
            'handled by run_script_int and routed to a types/ file: ' + ', '.join(both),
        )


if __name__ == '__main__':
    main()
