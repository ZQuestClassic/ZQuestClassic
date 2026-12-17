# Checks that the engine handles every ZASM register that ZScript can read or
# write.
#
# A register is read or written by the `*_get_register` / `*_set_register`
# function of the subsystem it is routed to (getEngineSubsystemForRegister, in
# src/zc/scripting/types.cpp). If that function has no case for the register,
# the script hits NOTREACHED, or (as npcdata->SetSizeFlag() did on 2.55) does
# nothing at all. The bindings say which registers scripts use: every
# `@zasm_var` is read, those of non-const variables are written, and so is
# every register a function's `@zasm` body writes with SETR or SETV.
#
# test_register_routing (src/zc/scripting/types_test.cpp) checks that every
# register is routed to a subsystem, so this only checks the routed ones.
# Array registers are handled by ArrayRegistrar declarations instead.
#
# This reads the source files, so it needs no build.

import re
import unittest

from pathlib import Path

from common import main

root_dir = Path(__file__).parent.parent
bindings_dir = root_dir / 'resources/include/bindings'
types_dir = root_dir / 'src/zc/scripting/types'


def read_routing() -> dict[str, str]:
    src = (root_dir / 'src/zc/scripting/types.cpp').read_text()
    start = src.index('getEngineSubsystemForRegister(')
    body = src[start : src.index('\n}\n', start)]
    routing = {}
    pending = []
    for line in body.splitlines():
        if m := re.match(r'\s*case\s+(\w+)\s*:', line):
            pending.append(m.group(1))
        elif m := re.search(r'return\s+EngineSubsystem::(\w+)', line):
            for reg in pending:
                routing[reg] = m.group(1)
            pending = []
    return routing


def read_handled() -> dict[str, dict[str, set[str]]]:
    """Returns, for 'get' and 'set', the registers each subsystem's function handles."""
    handled = {'get': {}, 'set': {}}
    pattern = re.compile(r'^\S[^\n]*\b(\w+)_(get|set)_register\([^)]*\)\s*\n\{', re.M)
    for path in types_dir.glob('*.cpp'):
        src = path.read_text()
        for m in pattern.finditer(src):
            body = src[m.start() : src.index('\n}\n', m.start())]
            regs = set(re.findall(r'\bcase\s+(\w+)\s*:', body))
            # Some handle a register before their switch.
            regs |= set(re.findall(r'\breg\s*==\s*(\w+)', body))
            handled[m.group(2)][m.group(1)] = regs
    return handled


def read_binding_registers() -> tuple[dict[str, str], dict[str, str]]:
    """Returns the registers ZScript reads and writes, each with where its binding is."""
    reads = {}
    writes = {}
    for path in sorted(bindings_dir.glob('*.zh')):
        lines = path.read_text().splitlines()
        zasm_vars = []
        for i, line in enumerate(lines):
            where = f'{path.name}:{i + 1}'
            if m := re.match(r'\s*//\s*@zasm_var\s+(\w+)', line):
                zasm_vars.append(m.group(1))
                continue
            stripped = line.strip()
            if not stripped or stripped.startswith('//'):
                continue
            m = re.match(r'\s*internal\s+(const\s+)?[\w:]+\s+\w+\s*(\[\])?\s*;', line)
            if m and not m.group(2):
                for reg in zasm_vars:
                    reads.setdefault(reg, where)
                    if not m.group(1):
                        writes.setdefault(reg, where)
            zasm_vars = []
        # A function's @zasm body is in comments.
        for i, line in enumerate(lines):
            if m := re.match(r'\s*//\s+SET[RV]\s+(\w+)', line):
                writes.setdefault(m.group(1), f'{path.name}:{i + 1}')
    return reads, writes


class TestRegisterHandlers(unittest.TestCase):

    def setUp(self):
        self.routing = read_routing()
        self.handled = read_handled()
        self.reads, self.writes = read_binding_registers()

    def check(self, kind: str, regs: dict[str, str]):
        checked = 0
        failures = []
        for reg, where in sorted(regs.items()):
            subsystem = self.routing.get(reg)
            if not subsystem:
                continue
            checked += 1
            fn = f'{subsystem}_{kind}_register'
            cases = self.handled[kind].get(subsystem)
            if cases is None:
                failures.append(f'{reg} ({where}): {fn} not found')
            elif reg not in cases:
                failures.append(f'{reg} ({where}): no case in {fn}')
        # Guards against this test silently checking nothing, should the code it
        # reads change.
        self.assertGreater(checked, 500)
        self.assertEqual(failures, [])

    def test_reads(self):
        self.check('get', self.reads)

    def test_writes(self):
        self.check('set', self.writes)


if __name__ == '__main__':
    main()
