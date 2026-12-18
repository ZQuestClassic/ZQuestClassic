# Tests for how scripts/fuzzing/triage.py and report_issues.py make sense of a crash: what kind
# it is, whether it counts as one, and the signature that finds its issue again. Uses made-up
# zplayer output, so it needs no fuzzing build.

import sys
import unittest

from pathlib import Path

from common import main

root_dir = Path(__file__).parent.parent
sys.path.insert(0, str(root_dir / 'scripts/fuzzing'))
import report_issues
import triage


def asan_stack(frames: list[tuple[str, str]]) -> str:
    return '\n'.join(
        f'    #{i} 0x{0x100000 + i:x} in {func} {loc}'
        for i, (func, loc) in enumerate(frames)
    )


# A glibc assert, as libFuzzer reports it: the signal it raises, then the stack.
def glibc_assert_output(line: int, root: str) -> str:
    return '\n'.join(
        [
            'Running: crash-abc',
            f"zplayer: {root}/src/zc/maps.cpp:{line}: void f(): Assertion `x < 5' failed.",
            '==1234== ERROR: libFuzzer: deadly signal',
            asan_stack(
                [
                    (
                        '__sanitizer_print_stack_trace',
                        '(/usr/lib/libclang_rt.asan.so+0x1)',
                    ),
                    ('raise', '(/lib/libc.so.6+0x2)'),
                    ('abort', '(/lib/libc.so.6+0x3)'),
                    ('f()', f'{root}/src/zc/maps.cpp:{line}:5'),
                    ('g()', f'{root}/src/zc/maps.cpp:{line + 40}:3'),
                    ('h()', f'{root}/src/zc/hero.cpp:{line + 90}:7'),
                ]
            ),
            '',
            'SUMMARY: libFuzzer: deadly signal',
        ]
    )


class TestFuzzingTriage(unittest.TestCase):
    def test_asan_error(self):
        out = '\n'.join(
            [
                '==1== ERROR: AddressSanitizer: heap-buffer-overflow on address 0x1',
                asan_stack(
                    [
                        (
                            '__asan_memcpy',
                            '(/x/libclang_rt.asan_osx_dynamic.dylib:arm64+0x1)',
                        ),
                        ('read_thing()', '/home/me/zc/src/core/qst.cpp:10:2'),
                        ('load()', '/home/me/zc/src/core/qst.cpp:20:2'),
                    ]
                ),
            ]
        )
        result = triage.parse_output(out)
        self.assertEqual(result.kind, 'heap-buffer-overflow')
        self.assertTrue(result.reproduced)
        self.assertEqual(
            result.frames,
            [
                ('read_thing()', 'src/core/qst.cpp:10:2'),
                ('load()', 'src/core/qst.cpp:20:2'),
            ],
        )

    def test_assert(self):
        result = triage.parse_output(glibc_assert_output(100, '/home/me/zc'))
        self.assertEqual(
            result.kind,
            "assert [zplayer: src/zc/maps.cpp:100: void f(): Assertion `x < 5' failed.]",
        )
        self.assertTrue(result.reproduced)
        self.assertEqual(result.frames[0], ('f()', 'src/zc/maps.cpp:100:5'))

    def test_check(self):
        out = '\n'.join(
            [
                "CHECK failed at /home/me/zc/src/base/foo.cpp:42 bar: 'n > 0'",
                '==1== ERROR: libFuzzer: deadly signal',
                asan_stack([('bar()', '/home/me/zc/src/base/foo.cpp:42:1')]),
            ]
        )
        result = triage.parse_output(out)
        self.assertEqual(
            result.kind, "assert [CHECK failed at src/base/foo.cpp:42 bar: 'n > 0']"
        )
        self.assertTrue(result.reproduced)

    def test_no_crash(self):
        result = triage.parse_output(
            'Running: crash-abc\nExecuted crash-abc in 12 ms\n'
        )
        self.assertEqual(result.kind, triage.NO_CRASH)
        self.assertFalse(result.reproduced)

    def test_timeout_is_not_a_crash(self):
        # An input that crashed while fuzzing, but is slow enough to time out when run again.
        out = '\n'.join(
            [
                '==1== ERROR: libFuzzer: timeout after 30 seconds',
                asan_stack([('slow()', '/home/me/zc/src/zc/maps.cpp:5:1')]),
                'SUMMARY: libFuzzer: timeout',
            ]
        )
        result = triage.parse_output(out)
        self.assertEqual(result.kind, 'timeout')
        self.assertFalse(result.reproduced)

    def test_out_of_memory_is_not_a_crash(self):
        for line in [
            '==1== ERROR: libFuzzer: out-of-memory (malloc(2147483648))',
            '==1== ERROR: libFuzzer: out-of-memory (used: 4097Mb; exceeds: 4096Mb)',
        ]:
            result = triage.parse_output(line + '\n')
            self.assertEqual(result.kind, 'out-of-memory')
            self.assertFalse(result.reproduced)

    def test_signature_ignores_line_numbers_and_paths(self):
        # The same crash after unrelated changes moved its lines, built in another folder.
        a = triage.parse_output(glibc_assert_output(100, '/home/me/zc'))
        b = triage.parse_output(glibc_assert_output(250, '/Users/other/code/zc'))
        self.assertEqual(
            report_issues.signature('qst', a), report_issues.signature('qst', b)
        )
        self.assertNotEqual(
            report_issues.signature('qst', a), report_issues.signature('sav', a)
        )

    def test_fuzz_env_quiets_the_log(self):
        # Many zplayers writing one allegro.log at once made inputs time out.
        env = triage.fuzz_env('qst')
        self.assertEqual(env['ZC_FUZZ'], 'qst')
        self.assertIn('ALLEGRO_LEGACY_TRACE', env)


if __name__ == '__main__':
    main()
