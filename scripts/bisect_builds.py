# To run a bisect:
#   uv run python scripts/bisect_builds.py --good 2.55-alpha-108 --bad 2.55-alpha-109
#   uv run python scripts/bisect_builds.py --bad 2.55-alpha-108 --good 2.55-alpha-109
#
# You can automate running a command on each bisect script by giving the command after `--`, like this:
#   uv run python scripts/bisect_builds.py ... -- %zq
#   uv run python scripts/bisect_builds.py ... -- %zc -test "/absolute/path/to/quest.qst" 0 119
#
# The auto tests quest (tests/replays/auto/auto_tests.qst) is not checked in. To bisect with
# it or its replays, generate it once with a local build first (uv run python tests/lib/auto_tests_qst.py):
# every revision then plays that same quest.
#
# Use the '--local_builds' flag to build additional commits locally. This will take much longer, so
# run without first to get a more narrow range.

import argparse
import subprocess
import sys

import archives
import common

from archives import Revision

def AskIsGoodBuild():
    while True:
        prompt = 'Revision is ' '[(g)ood/(b)ad/(u)nknown/(q)uit]: '
        response = input(prompt)
        if response in ('g', 'b', 'u', 'q'):
            return response


def check_revision(revision: Revision):
    print(f'checking {revision}')
    try:
        binaries = revision.binaries(args.platform)
    except Exception as e:
        print(e)
        print('could not find binaries, skipping')
        return 'u'

    if not binaries:
        answer = 'u'
    elif args.command:
        try:
            p = common.run_zc_command(binaries, args.command)
        except Exception as e:
            print(e)
            print('skipping this revision')
            return 'u'
        if args.check_return_code:
            try:
                retcode = p.wait(timeout=args.timeout)
            except subprocess.TimeoutExpired:
                p.kill()
                p.wait()
                print(f'command timed out after {args.timeout}s, answer: b')
                return 'b'
            answer = 'g' if retcode == 0 else 'b'
            print(f'code: {retcode}, answer: {answer}')
        else:
            answer = AskIsGoodBuild()
            p.terminate()
    else:
        answer = AskIsGoodBuild()

    return answer


def run_bisect(revisions: list[Revision]):
    tags = [r.tag for r in revisions]
    if args.bad not in tags:
        raise Exception(f'did not find release {args.bad}')
    if args.good not in tags:
        raise Exception(f'did not find release {args.good}')

    bad_rev = tags.index(args.bad)
    good_rev = tags.index(args.good)
    lower_rev = min(good_rev, bad_rev)
    upper_rev = max(good_rev, bad_rev)
    revs = revisions[lower_rev : upper_rev + 1]
    lower = 0
    upper = len(revs) - 1
    pivot = upper // 2
    rev = revs[pivot]
    skipped = []
    goods = [upper if good_rev > bad_rev else 0]
    bads = [upper if good_rev <= bad_rev else 0]

    if args.validate_range:
        for expected, label, index in [('g', 'good', good_rev), ('b', 'bad', bad_rev)]:
            revision = revisions[index]
            print(f'Validating {label} revision: {revision.tag}')
            answer = check_revision(revision)
            if answer == 'q':
                raise SystemExit(1)
            if answer == 'u':
                raise Exception(
                    f'could not check the expected {label} revision {revision.tag}'
                )
            if answer != expected:
                raise Exception(
                    f'Expected {label} revision {revision.tag} was not {label}. Got: {answer}'
                )

    while upper - lower > 1:
        if pivot in skipped:
            for i in range(0, upper - lower):

                def check(k):
                    if k <= lower or k >= upper:
                        return False
                    return k not in skipped

                if check(pivot - i):
                    pivot = pivot - i
                    rev = revs[pivot]
                    break
                if check(pivot + i):
                    pivot = pivot + i
                    rev = revs[pivot]
                    break
        if pivot in skipped:
            print('skipped all options')
            break

        if bad_rev < good_rev:
            min_str, max_str = 'bad', 'good'
        else:
            min_str, max_str = 'good', 'bad'
        print(
            '=== Bisecting range [%s (%s), %s (%s)], '
            'roughly %d steps left.'
            % (
                revs[lower].tag,
                min_str,
                revs[upper].tag,
                max_str,
                (upper - lower - 1).bit_length(),
            )
        )

        lower_tag = revs[lower].tag
        upper_tag = revs[upper].tag
        print(
            f'changelog of current range: https://github.com/ZQuestClassic/ZQuestClassic/compare/{lower_tag}...{upper_tag}'
        )

        down_pivot = int((pivot - lower) / 2) + lower
        up_pivot = int((upper - pivot) / 2) + pivot

        answer = check_revision(rev)

        if answer == 'q':
            raise SystemExit(1)

        if answer == 'g':
            goods.append(pivot)
        elif answer == 'b':
            bads.append(pivot)
        if (answer == 'g' and good_rev < bad_rev) or (
            answer == 'b' and bad_rev < good_rev
        ):
            lower = pivot
            pivot = up_pivot
        elif (answer == 'b' and good_rev < bad_rev) or (
            answer == 'g' and bad_rev < good_rev
        ):
            upper = pivot
            pivot = down_pivot
        elif answer == 'u':
            skipped.append(pivot)

        rev = revs[pivot]

    DONE_MESSAGE_GOOD_MIN = (
        'You are probably looking for a change made after %s ('
        'known good), but no later than %s (first known bad).'
    )
    DONE_MESSAGE_GOOD_MAX = (
        'You are probably looking for a change made after %s ('
        'known bad), but no later than %s (first known good).'
    )
    print('bisect finished!\n')

    for i in range(lower, upper + 1):
        state = ' ' * 7
        if i in skipped:
            state = 'SKIPPED'
        if i in goods:
            state = 'GOOD   '
        if i in bads:
            state = 'BAD    '
        print(state, revs[i].tag)
    print()

    lower_tag = revs[lower].tag
    upper_tag = revs[upper].tag
    if good_rev > bad_rev:
        print(DONE_MESSAGE_GOOD_MAX % (lower_tag, upper_tag))
    else:
        print(DONE_MESSAGE_GOOD_MIN % (lower_tag, upper_tag))

    print(
        f'changelog: https://github.com/ZQuestClassic/ZQuestClassic/compare/{lower_tag}...{upper_tag}'
    )


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description='Runs a bisect using prebuilt releases.')
    parser.add_argument('--good', required=True)
    parser.add_argument('--bad', required=True)
    parser.add_argument(
        '--validate_range',
        action=argparse.BooleanOptionalAction,
        default=True,
        help='Before starting bisect, validate that the good/bad versions are accurate. Defaults to true.',
    )
    parser.add_argument(
        '--test_builds',
        action=argparse.BooleanOptionalAction,
        default=True,
        help='Includes pre-built builds not associated with official releases',
    )
    parser.add_argument(
        '--local_builds',
        action=argparse.BooleanOptionalAction,
        default=False,
        help='Includes all commits and builds locally if prebuilt binaries are not present. Uses a temporary checkout at .tmp/local_build_working_dir',
    )
    parser.add_argument(
        '--platform',
        default=common.get_release_platform(),
        choices=['windows', 'mac', 'linux'],
    )
    parser.add_argument('--channel', default='main')
    parser.add_argument(
        '--',
        dest='command',
        nargs='+',
        help='command to run on each step. \'%%zc\' is replaced with the path to the player, \'%%zq\' is the editor, and \'%%zl\' is the launcher',
    )
    parser.add_argument(
        '--check_return_code', action=argparse.BooleanOptionalAction, default=False
    )
    parser.add_argument(
        '--timeout',
        type=int,
        help='Seconds to wait for the command in --check_return_code mode before killing it and considering the revision bad. Default is to wait forever.',
    )

    # Grab all the arguments after '--'.
    argv = sys.argv[1:]
    idx = argv.index('--') if '--' in argv else -1
    unparsed = argv[idx + 1 :] if idx >= 0 else None

    # Give argparse the rest.
    argv = argv[:idx] if idx >= 0 else argv
    args = parser.parse_args(argv)

    # Replace the contents of the dummy argument with the unparsed args.
    args.command = unparsed

    if args.good == args.bad:
        parser.error('--good and --bad must be different revisions')

    revisions = archives.get_revisions(
        args.platform,
        args.channel,
        include_test_builds=args.test_builds,
        may_build_locally=args.local_builds,
    )
    run_bisect(revisions)
