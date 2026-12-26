"""Port-only (the personal build): says in short what a run of the tests (mc_tests' output, kept in a file) came to: its
counts, each failed test's first checks that failed and the last lines it said, and the tests that took longest.

For a run whose output isn't to be shown whole (linux.yml's with the game's files, whose texts the tests quote).

Usage:
    python scripts/ci/failed_tests.py <the output's file>
"""
import re
import sys

PROCESS_MARK = "[ PROC ] "
RUN_MARK = "[ RUN  ] "
PASSED_LINE = re.compile(r"\[   OK \] (.*) \((\d+) ms\)$")
FAILED_LINE = "  FAILED: "
COUNTS_LINE = re.compile(r"\d+ of \d+ tests passed")
CHECK_LINE = re.compile(r"\S+\.(cpp|h)\(\d+\): ")

# What's shown of a failed test: its first failed checks and the last lines it said, each cut; of a run that stopped, more.
MOST_CHECKS = 12
MOST_LINES = 6
MOST_OF_STOPPED = 40
MOST_LETTERS = 300
SLOWEST_SHOWN = 30


def test_named(line):
    """The test a line says is starting, or none."""
    for mark in (PROCESS_MARK, RUN_MARK):
        if line.startswith(mark):
            return line[len(mark):]

    return None


def blocks_of(lines):
    """What each test said, by its name: a test in a process of its own starts with two lines of its name."""
    blocks = {}
    block = None
    current = None

    for line in lines:
        name = test_named(line)

        if name is not None and name != current:
            current = name
            block = blocks.setdefault(name, [])

        if block is not None:
            block.append(line)

    return blocks


def show(lines):
    """Prints some lines, each cut."""
    for line in lines:
        print("    " + line[:MOST_LETTERS])


def show_failed(lines):
    """Prints a failed test's first failed checks, how many more there are, and the last lines it said."""
    checks = [line for line in lines if CHECK_LINE.search(line)]
    show(checks[:MOST_CHECKS])

    if len(checks) > MOST_CHECKS:
        print(f"    ({len(checks) - MOST_CHECKS} more checks failed)")

    show(line for line in lines[-MOST_LINES:] if line not in checks)


def main():
    with open(sys.argv[1], encoding="utf-8", errors="replace") as file:
        lines = file.read().splitlines()

    counts = [line for line in lines if COUNTS_LINE.match(line)]
    failed = dict.fromkeys(line[len(FAILED_LINE):] for line in lines if line.startswith(FAILED_LINE))
    blocks = blocks_of(lines)

    if counts:
        print(counts[-1])
    else:
        print("The run stopped before its end. Its last lines:")
        show(lines[-MOST_OF_STOPPED:])

    for name in failed:
        print(f"\nFAILED: {name}")
        show_failed(blocks.get(name, ["(nothing of it is in the output)"]))

    took = [(int(found[2]), found[1]) for found in map(PASSED_LINE.match, lines) if found]
    print(f"\nThe {SLOWEST_SHOWN} that took longest, of those that passed (ms):")

    for time, name in sorted(took, reverse=True)[:SLOWEST_SHOWN]:
        print(f"{time:>9} {name[:MOST_LETTERS]}")


if __name__ == "__main__":
    main()
